/*
 * Copyright 2008, 2014 Vincent Sanders <vince@netsurf-browser.org>
 *
 * This file is part of TinySurf, https://github.com/xyproto/tinysurf
 *
 * TinySurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * TinySurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <stdint.h>
#include <limits.h>
#include <getopt.h>
#include <stddef.h>
#include <assert.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h>
#include <nsutils/time.h>

#include <SDL3/SDL.h>

#include <libnsfb.h>
#include <libnsfb_plot.h>
#include <libnsfb_event.h>

#include "utils/utils.h"
#include "utils/nsoption.h"
#include "utils/filepath.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/utf8.h"
#include "tinysurf/browser_window.h"
#include "tinysurf/keypress.h"
#include "desktop/browser_history.h"
#include "tinysurf/plotters.h"
#include "tinysurf/window.h"
#include "tinysurf/misc.h"
#include "tinysurf/tinysurf.h"
#include "tinysurf/cookie_db.h"
#include "tinysurf/clipboard.h"
#include "tinysurf/search.h"
#include "content/fetch.h"
#include "desktop/gui_internal.h"
#include "desktop/search.h"
#include "desktop/searchweb.h"

#include "framebuffer/gui.h"
#include "framebuffer/fbtk.h"
#include "framebuffer/framebuffer.h"
#include "framebuffer/schedule.h"
#include "framebuffer/findfile.h"
#include "framebuffer/image_data.h"
#include "framebuffer/font.h"
#include "framebuffer/clipboard.h"
#include "framebuffer/fetch.h"
#include "framebuffer/bitmap.h"
#include "framebuffer/local_history.h"
#include "framebuffer/corewindow.h"
#include "framebuffer/menu.h"


#define DEFAULT_TOOLBAR_LAYOUT "bfrlum"

fbtk_widget_t *fbtk;

static bool fb_complete = false;

struct gui_window *window_list = NULL;
static struct gui_window *current_window;

/* private data for browser user widget */
struct browser_widget_s {
	struct browser_window
		*bw; /**< The browser window connected to this gui window */
	int scrollx, scrolly; /**< scroll offsets. */

	/* Pending window redraw state. */
	bool redraw_required; /**< flag indicating the foreground loop
			       * needs to redraw the browser widget.
			       */
	bbox_t redraw_box; /**< Area requiring redraw. */
	bool pan_required; /**< flag indicating the foreground loop
			    * needs to pan the window.
			    */
	int panx, pany; /**< Panning required. */
};

static struct gui_drag {
	enum state { GUI_DRAG_NONE, GUI_DRAG_PRESSED, GUI_DRAG_DRAG } state;
	int button;
	int x;
	int y;
	bool grabbed_pointer;
} gui_drag;


/**
 * Cause an abnormal program termination.
 *
 * \note This never returns and is intended to terminate without any cleanup.
 *
 * \param error The message to display to the user.
 */
static void die(const char *error)
{
	fprintf(stderr, "%s\n", error);
	exit(1);
}


/**
 * Warn the user of an event.
 *
 * \param[in] warning A warning looked up in the message translation table
 * \param[in] detail Additional text to be displayed or NULL.
 * \return NSERROR_OK on success or error code if there was a
 *           faliure displaying the message to the user.
 */
static nserror fb_warn_user(const char *warning, const char *detail)
{
	NSLOG(tinysurf, INFO, "%s %s", warning, detail);
	return NSERROR_OK;
}

/* queue a redraw operation, co-ordinates are relative to the window */
static void
fb_queue_redraw(struct fbtk_widget_s *widget, int x0, int y0, int x1, int y1)
{
	struct browser_widget_s *bwidget = fbtk_get_userpw(widget);

	bwidget->redraw_box.x0 = min(bwidget->redraw_box.x0, x0);
	bwidget->redraw_box.y0 = min(bwidget->redraw_box.y0, y0);
	bwidget->redraw_box.x1 = max(bwidget->redraw_box.x1, x1);
	bwidget->redraw_box.y1 = max(bwidget->redraw_box.y1, y1);

	if (fbtk_clip_to_widget(widget, &bwidget->redraw_box)) {
		bwidget->redraw_required = true;
		fbtk_request_redraw(widget);
	} else {
		bwidget->redraw_box.y0 = bwidget->redraw_box.x0 = INT_MAX;
		bwidget->redraw_box.y1 = bwidget->redraw_box.x1 = -(INT_MAX);
		bwidget->redraw_required = false;
	}
}

void fb_refresh_window(struct gui_window *gw)
{
	if (gw == NULL)
		gw = current_window;
	if (gw == NULL)
		return;
	fb_queue_redraw(gw->browser,
			0,
			0,
			fbtk_get_width(gw->browser),
			fbtk_get_height(gw->browser));
	fbtk_request_redraw(gw->window);
}

static void hide_status(struct gui_window *gw)
{
	nsfb_bbox_t status, page;

	if (!fbtk_is_mapped(gw->status))
		return;

	fbtk_get_bbox(gw->status, &status);
	fbtk_get_bbox(gw->browser, &page);
	fbtk_unmap(gw->status);
	fb_queue_redraw(gw->browser,
			status.x0 - page.x0,
			status.y0 - page.y0,
			status.x1 - page.x0,
			status.y1 - page.y0);
}

static void prepare_pan(struct gui_window *gw)
{
	hide_status(gw);
	if (gw == current_window)
		fb_menu_hide();
}

/* queue a window scroll */
static void widget_scroll_y(struct gui_window *gw, int y, bool abs)
{
	struct browser_widget_s *bwidget = fbtk_get_userpw(gw->browser);
	int content_width, content_height;
	int height;

	NSLOG(tinysurf, DEEPDEBUG, "window scroll");
	if (abs) {
		bwidget->pany = y - bwidget->scrolly;
	} else {
		bwidget->pany += y;
	}

	browser_window_get_extents(
		gw->bw, true, &content_width, &content_height);

	height = fbtk_get_height(gw->browser);

	/* dont pan off the top */
	if ((bwidget->scrolly + bwidget->pany) < 0)
		bwidget->pany = -bwidget->scrolly;

	/* do not pan off the bottom of the content */
	if ((bwidget->scrolly + bwidget->pany) > (content_height - height))
		bwidget->pany = (content_height - height) - bwidget->scrolly;

	if (bwidget->pany == 0)
		return;

	prepare_pan(gw);

	bwidget->pan_required = true;

	fbtk_request_redraw(gw->browser);

	fbtk_set_scroll_position(gw->vscroll, bwidget->scrolly + bwidget->pany);
}

/* queue a window scroll */
static void widget_scroll_x(struct gui_window *gw, int x, bool abs)
{
	struct browser_widget_s *bwidget = fbtk_get_userpw(gw->browser);
	int content_width, content_height;
	int width;

	if (abs) {
		bwidget->panx = x - bwidget->scrollx;
	} else {
		bwidget->panx += x;
	}

	browser_window_get_extents(
		gw->bw, true, &content_width, &content_height);

	width = fbtk_get_width(gw->browser);

	/* dont pan off the left */
	if ((bwidget->scrollx + bwidget->panx) < 0)
		bwidget->panx = -bwidget->scrollx;

	/* do not pan off the right of the content */
	if ((bwidget->scrollx + bwidget->panx) > (content_width - width))
		bwidget->panx = (content_width - width) - bwidget->scrollx;

	if (bwidget->panx == 0)
		return;

	prepare_pan(gw);

	bwidget->pan_required = true;

	fbtk_request_redraw(gw->browser);

	fbtk_set_scroll_position(gw->hscroll, bwidget->scrollx + bwidget->panx);
}

static void fb_pan(fbtk_widget_t *widget,
		   struct browser_widget_s *bwidget,
		   struct browser_window *bw)
{
	int x;
	int y;
	int width;
	int height;
	nsfb_bbox_t srcbox;
	nsfb_bbox_t dstbox;

	nsfb_t *nsfb = fbtk_get_nsfb(widget);

	height = fbtk_get_height(widget);
	width = fbtk_get_width(widget);

	if (bwidget->redraw_required) {
		bbox_t *box = &bwidget->redraw_box;

		box->x0 = min(box->x0, box->x0 - bwidget->panx);
		box->y0 = min(box->y0, box->y0 - bwidget->pany);
		box->x1 = max(box->x1, box->x1 - bwidget->panx);
		box->y1 = max(box->y1, box->y1 - bwidget->pany);
	}

	NSLOG(tinysurf,
	      DEEPDEBUG,
	      "panning %d, %d",
	      bwidget->panx,
	      bwidget->pany);

	x = fbtk_get_absx(widget);
	y = fbtk_get_absy(widget);

	/* if the pan exceeds the viewport size just redraw the whole area */
	if (bwidget->pany >= height || bwidget->pany <= -height ||
	    bwidget->panx >= width || bwidget->panx <= -width) {

		bwidget->scrolly += bwidget->pany;
		bwidget->scrollx += bwidget->panx;
		fb_queue_redraw(widget, 0, 0, width, height);

		/* ensure we don't try to scroll again */
		bwidget->panx = 0;
		bwidget->pany = 0;
		bwidget->pan_required = false;
		return;
	}

	if (bwidget->pany < 0) {
		/* pan up by less then viewport height */
		srcbox.x0 = x;
		srcbox.y0 = y;
		srcbox.x1 = srcbox.x0 + width;
		srcbox.y1 = srcbox.y0 + height + bwidget->pany;

		dstbox.x0 = x;
		dstbox.y0 = y - bwidget->pany;
		dstbox.x1 = dstbox.x0 + width;
		dstbox.y1 = dstbox.y0 + height + bwidget->pany;

		/* move part that remains visible up */
		nsfb_plot_copy(nsfb, &srcbox, nsfb, &dstbox);

		/* redraw newly exposed area */
		bwidget->scrolly += bwidget->pany;
		fb_queue_redraw(widget, 0, 0, width, -bwidget->pany);

	} else if (bwidget->pany > 0) {
		/* pan down by less then viewport height */
		srcbox.x0 = x;
		srcbox.y0 = y + bwidget->pany;
		srcbox.x1 = srcbox.x0 + width;
		srcbox.y1 = srcbox.y0 + height - bwidget->pany;

		dstbox.x0 = x;
		dstbox.y0 = y;
		dstbox.x1 = dstbox.x0 + width;
		dstbox.y1 = dstbox.y0 + height - bwidget->pany;

		/* move part that remains visible down */
		nsfb_plot_copy(nsfb, &srcbox, nsfb, &dstbox);

		/* redraw newly exposed area */
		bwidget->scrolly += bwidget->pany;
		fb_queue_redraw(
			widget, 0, height - bwidget->pany, width, height);
	}

	if (bwidget->panx < 0) {
		/* pan left by less then viewport width */
		srcbox.x0 = x;
		srcbox.y0 = y;
		srcbox.x1 = srcbox.x0 + width + bwidget->panx;
		srcbox.y1 = srcbox.y0 + height;

		dstbox.x0 = x - bwidget->panx;
		dstbox.y0 = y;
		dstbox.x1 = dstbox.x0 + width + bwidget->panx;
		dstbox.y1 = dstbox.y0 + height;

		/* move part that remains visible left */
		nsfb_plot_copy(nsfb, &srcbox, nsfb, &dstbox);

		/* redraw newly exposed area */
		bwidget->scrollx += bwidget->panx;
		fb_queue_redraw(widget, 0, 0, -bwidget->panx, height);

	} else if (bwidget->panx > 0) {
		/* pan right by less then viewport width */
		srcbox.x0 = x + bwidget->panx;
		srcbox.y0 = y;
		srcbox.x1 = srcbox.x0 + width - bwidget->panx;
		srcbox.y1 = srcbox.y0 + height;

		dstbox.x0 = x;
		dstbox.y0 = y;
		dstbox.x1 = dstbox.x0 + width - bwidget->panx;
		dstbox.y1 = dstbox.y0 + height;

		/* move part that remains visible right */
		nsfb_plot_copy(nsfb, &srcbox, nsfb, &dstbox);

		/* redraw newly exposed area */
		bwidget->scrollx += bwidget->panx;
		fb_queue_redraw(
			widget, width - bwidget->panx, 0, width, height);
	}

	bwidget->pan_required = false;
	bwidget->panx = 0;
	bwidget->pany = 0;
}

static void fb_redraw(fbtk_widget_t *widget,
		      struct browser_widget_s *bwidget,
		      struct browser_window *bw)
{
	int x;
	int y;
	int caret_x, caret_y, caret_h;
	struct rect clip;
	struct redraw_context ctx = {.interactive = true,
				     .background_images = true,
				     .plot = &fb_plotters};
	nsfb_t *nsfb = fbtk_get_nsfb(widget);

	x = fbtk_get_absx(widget);
	y = fbtk_get_absy(widget);

	/* adjust clipping co-ordinates according to window location */
	bwidget->redraw_box.y0 += y;
	bwidget->redraw_box.y1 += y;
	bwidget->redraw_box.x0 += x;
	bwidget->redraw_box.x1 += x;

	nsfb_claim(nsfb, &bwidget->redraw_box);

	/* redraw bounding box is relative to window */
	clip.x0 = bwidget->redraw_box.x0;
	clip.y0 = bwidget->redraw_box.y0;
	clip.x1 = bwidget->redraw_box.x1;
	clip.y1 = bwidget->redraw_box.y1;

	browser_window_redraw(
		bw, x - bwidget->scrollx, y - bwidget->scrolly, &clip, &ctx);

	if (fbtk_get_caret(widget, &caret_x, &caret_y, &caret_h)) {
		/* This widget has caret, so render it */
		nsfb_bbox_t line;
		nsfb_plot_pen_t pen;

		line.x0 = x - bwidget->scrollx + caret_x;
		line.y0 = y - bwidget->scrolly + caret_y;
		line.x1 = x - bwidget->scrollx + caret_x;
		line.y1 = y - bwidget->scrolly + caret_y + caret_h;

		pen.stroke_type = NFSB_PLOT_OPTYPE_SOLID;
		pen.stroke_width = 1;
		pen.stroke_colour = 0xFF0000FF;

		nsfb_plot_line(nsfb, &line, &pen);
	}

	nsfb_update(fbtk_get_nsfb(widget), &bwidget->redraw_box);

	bwidget->redraw_box.y0 = bwidget->redraw_box.x0 = INT_MAX;
	bwidget->redraw_box.y1 = bwidget->redraw_box.x1 = INT_MIN;
	bwidget->redraw_required = false;
}

static int
fb_browser_window_redraw(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct gui_window *gw = cbi->context;
	struct browser_widget_s *bwidget;

	bwidget = fbtk_get_userpw(widget);
	if (bwidget == NULL) {
		NSLOG(tinysurf,
		      INFO,
		      "browser widget from widget %p was null",
		      widget);
		return -1;
	}

	if (bwidget->pan_required) {
		fb_pan(widget, bwidget, gw->bw);
	}

	if (bwidget->redraw_required) {
		fb_redraw(widget, bwidget, gw->bw);
	} else {
		bwidget->redraw_box.x0 = 0;
		bwidget->redraw_box.y0 = 0;
		bwidget->redraw_box.x1 = fbtk_get_width(widget);
		bwidget->redraw_box.y1 = fbtk_get_height(widget);
		fb_redraw(widget, bwidget, gw->bw);
	}
	return 0;
}

static int
fb_browser_window_destroy(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct browser_widget_s *browser_widget;

	if (widget == NULL) {
		return 0;
	}

	/* Free private data */
	browser_widget = fbtk_get_userpw(widget);
	free(browser_widget);

	return 0;
}

static void
framebuffer_surface_iterator(void *ctx, const char *name, enum nsfb_type_e type)
{
	const char *arg0 = ctx;

	fprintf(stderr, "%s: %s\n", arg0, name);
}

static enum nsfb_type_e fetype = NSFB_SURFACE_COUNT;
static const char *fename;
static int febpp;
static int fewidth;
static int feheight;
static const char *feurl;
static const char *homeurl;

static void framebuffer_pick_default_fename(void *ctx,
					    const char *name,
					    enum nsfb_type_e type)
{
	if (type < fetype) {
		fename = name;
		fetype = type;
	}
}

static bool process_cmdline(int argc, char **argv)
{
	int opt;
	int option_index;
	static struct option long_options[] = {
		{0, 0, 0, 0}}; /* no long options */

	NSLOG(tinysurf, INFO, "argc %d, argv %p", argc, argv);

	nsfb_enumerate_surface_types(framebuffer_pick_default_fename, NULL);

	febpp = 32;

	fewidth = nsoption_int(window_width);
	if (fewidth <= 0) {
		fewidth = 800;
	}
	feheight = nsoption_int(window_height);
	if (feheight <= 0) {
		feheight = 600;
	}

	if ((nsoption_charp(homepage_url) != NULL) &&
	    (nsoption_charp(homepage_url)[0] != '\0')) {
		feurl = nsoption_charp(homepage_url);
	} else {
		feurl = TINYSURF_HOMEPAGE;
	}
	homeurl = feurl;

	while ((opt = getopt_long(
			argc, argv, "f:b:w:h:", long_options, &option_index)) !=
	       -1) {
		switch (opt) {
		case 'f':
			fename = optarg;
			break;

		case 'b':
			febpp = atoi(optarg);
			break;

		case 'w':
			fewidth = atoi(optarg);
			break;

		case 'h':
			feheight = atoi(optarg);
			break;

		default:
			fprintf(stderr,
				"Usage: %s [-f frontend] [-b bpp] [-w width] [-h height] <url>\n",
				argv[0]);
			return false;
		}
	}

	if (optind < argc) {
		feurl = argv[optind];
	}

	if (nsfb_type_from_name(fename) == NSFB_SURFACE_NONE) {
		if (strcmp(fename, "?") != 0) {
			fprintf(stderr,
				"%s: Unknown surface `%s`\n",
				argv[0],
				fename);
		}
		fprintf(stderr, "%s: Valid surface names are:\n", argv[0]);
		nsfb_enumerate_surface_types(framebuffer_surface_iterator,
					     argv[0]);
		return false;
	}

	return true;
}

/**
 * Set option defaults for framebuffer frontend
 *
 * @param defaults The option table to update.
 * @return error status.
 */
static nserror set_defaults(struct nsoption_s *defaults)
{
	int idx;
	char cookies[PATH_MAX];
	static const struct {
		enum nsoption_e nsc;
		colour c;
	} sys_colour_defaults[] = {
		{NSOPTION_sys_colour_AccentColor, 0x00666666},
		{NSOPTION_sys_colour_AccentColorText, 0x00ffffff},
		{NSOPTION_sys_colour_ActiveText, 0x000000ee},
		{NSOPTION_sys_colour_ButtonBorder, 0x00aaaaaa},
		{NSOPTION_sys_colour_ButtonFace, 0x00dddddd},
		{NSOPTION_sys_colour_ButtonText, 0x00000000},
		{NSOPTION_sys_colour_Canvas, 0x00ffffff},
		{NSOPTION_sys_colour_CanvasText, 0x00000000},
		{NSOPTION_sys_colour_Field, 0x00ffffff},
		{NSOPTION_sys_colour_FieldText, 0x00000000},
		{NSOPTION_sys_colour_GrayText, 0x00777777},
		{NSOPTION_sys_colour_Highlight, 0x00ee0000},
		{NSOPTION_sys_colour_HighlightText, 0x00000000},
		{NSOPTION_sys_colour_LinkText, 0x00ee0000},
		{NSOPTION_sys_colour_Mark, 0x0000ffff},
		{NSOPTION_sys_colour_MarkText, 0x00000000},
		{NSOPTION_sys_colour_SelectedItem, 0x00e48435},
		{NSOPTION_sys_colour_SelectedItemText, 0x00ffffff},
		{NSOPTION_sys_colour_VisitedText, 0x008b1a55},
		{NSOPTION_LISTEND, 0},
	};

	/* Set defaults for absent option strings */
	snprintf(cookies,
		 sizeof(cookies),
		 "%s/.config/tinysurf/Cookies",
		 getenv("HOME") != NULL ? getenv("HOME") : "");
	tinysurf_mkdir_all(cookies);
	nsoption_setnull_charp(cookie_file, strdup(cookies));
	nsoption_setnull_charp(cookie_jar, strdup(cookies));

	if (nsoption_charp(cookie_file) == NULL ||
	    nsoption_charp(cookie_jar) == NULL) {
		NSLOG(tinysurf, INFO, "Failed initialising cookie options");
		return NSERROR_BAD_PARAMETER;
	}

	/* set system colours for framebuffer ui */
	for (idx = 0; sys_colour_defaults[idx].nsc != NSOPTION_LISTEND; idx++) {
		defaults[sys_colour_defaults[idx].nsc].value.c =
			sys_colour_defaults[idx].c;
	}
	return NSERROR_OK;
}


/**
 * Ensures output logging stream is correctly configured
 */
static bool nslog_stream_configure(FILE *fptr)
{
	/* set log stream to be non-buffering */
	setbuf(fptr, NULL);

	return true;
}

static void framebuffer_run(void)
{
	nsfb_event_t event;
	int timeout; /* timeout in miliseconds */

	while (fb_complete != true) {
		/* run the scheduler and discover how long to wait for
		 * the next event.
		 */
		timeout = schedule_run();

		/* if redraws are pending do not wait for event,
		 * return immediately
		 */
		if (fbtk_get_redraw_pending(fbtk))
			timeout = 0;

		if (fbtk_event(fbtk, &event, timeout)) {
			if ((event.type == NSFB_EVENT_CONTROL) &&
			    (event.value.controlcode == NSFB_CONTROL_QUIT))
				fb_complete = true;
		}

		fbtk_redraw(fbtk);
	}
}

static void gui_quit(void)
{
	NSLOG(tinysurf, INFO, "gui_quit");

	urldb_save_cookies(nsoption_charp(cookie_jar));

	framebuffer_finalise();
}

static void layout_window(struct gui_window *gw);
static void switch_to(struct gui_window *gw);

static void update_toolbar(struct gui_window *gw)
{
	static struct fbtk_bitmap *const icons[PAGE_STATE__COUNT] = {
		[PAGE_STATE_UNKNOWN] = &icon_internal,
		[PAGE_STATE_INTERNAL] = &icon_internal,
		[PAGE_STATE_LOCAL] = &icon_local,
		[PAGE_STATE_INSECURE] = &icon_insecure,
		[PAGE_STATE_SECURE_OVERRIDE] = &icon_warning,
		[PAGE_STATE_SECURE_ISSUES] = &icon_warning,
		[PAGE_STATE_SECURE] = &icon_secure,
	};
	bool stop = browser_window_stop_available(gw->bw);

	fbtk_set_button(gw->back,
			&icon_back,
			browser_window_back_available(gw->bw));
	fbtk_set_button(gw->forward,
			&icon_forward,
			browser_window_forward_available(gw->bw));
	fbtk_set_button(gw->reload,
			stop ? &icon_close : &icon_reload,
			stop || browser_window_reload_available(gw->bw));
	fbtk_set_entry_icon(gw->url,
			    icons[browser_window_get_page_info_state(gw->bw)]);
}

static void show_title(struct gui_window *gw)
{
	char title[256];
	size_t len;

	if (gw->title == NULL || gw->title[0] == '\0') {
		nsfb_set_parameters(fbtk_get_nsfb(fbtk), "TinySurf");
		return;
	}
	len = strlen(gw->title);
	while (len > 200)
		len = utf8_prev(gw->title, len);
	snprintf(title, sizeof(title), "%.*s - TinySurf", (int)len, gw->title);
	nsfb_set_parameters(fbtk_get_nsfb(fbtk), title);
}

static void navigate(struct gui_window *gw, const char *text)
{
	nsurl *url;
	nserror error = search_web_omni(text, SEARCH_WEB_OMNI_NONE, &url);

	if (error != NSERROR_OK) {
		fb_warn_user("Errorcode:", messages_get_errorcode(error));
		return;
	}
	fbtk_set_focus(gw->browser);
	browser_window_navigate(
		gw->bw, url, NULL, BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
	nsurl_unref(url);
}

static void go_back(struct gui_window *gw)
{
	if (browser_window_back_available(gw->bw))
		browser_window_history_back(gw->bw, false);
	update_toolbar(gw);
}

static void go_forward(struct gui_window *gw)
{
	if (browser_window_forward_available(gw->bw))
		browser_window_history_forward(gw->bw, false);
	update_toolbar(gw);
}

static void go_home(struct gui_window *gw)
{
	navigate(gw, homeurl);
}

static void reload(struct gui_window *gw)
{
	browser_window_reload(gw->bw, true);
	update_toolbar(gw);
}

static void stop(struct gui_window *gw)
{
	browser_window_stop(gw->bw);
	update_toolbar(gw);
}

static void reload_or_stop(struct gui_window *gw)
{
	if (browser_window_stop_available(gw->bw))
		stop(gw);
	else
		reload(gw);
}

static void toggle_history(struct gui_window *gw)
{
	if (fb_local_history_visible())
		fb_local_history_hide();
	else
		fb_local_history_present(fbtk,
					 fbtk_get_absy(gw->browser),
					 gw->bw);
}

static void focus_url(struct gui_window *gw)
{
	if (gw->url != NULL) {
		fbtk_set_focus(gw->url);
		fbtk_select_all(gw->url);
	}
}

static void open_tab(struct gui_window *gw, nsurl *url, int flags)
{
	browser_window_create(BW_CREATE_HISTORY | BW_CREATE_TAB | flags,
			      url,
			      NULL,
			      gw->bw,
			      NULL);
}

static void new_tab(struct gui_window *gw)
{
	open_tab(gw, NULL, BW_CREATE_FOREGROUND | BW_CREATE_FOCUS_LOCATION);
}

static void close_tab(struct gui_window *gw)
{
	if (window_list->next == NULL)
		fb_complete = true;
	else
		browser_window_destroy(gw->bw);
}

static void step_tab(struct gui_window *gw, int direction)
{
	struct gui_window *last;

	if (direction > 0) {
		switch_to(gw->next != NULL ? gw->next : window_list);
		return;
	}
	for (last = window_list; last->next != NULL; last = last->next)
		;
	switch_to(gw->prev != NULL ? gw->prev : last);
}

static void quit(struct gui_window *gw)
{
	fb_complete = true;
}

static void zoom_in(struct gui_window *gw)
{
	browser_window_set_scale(gw->bw, 0.1, false);
}

static void zoom_out(struct gui_window *gw)
{
	browser_window_set_scale(gw->bw, -0.1, false);
}

static void zoom_normal(struct gui_window *gw)
{
	browser_window_set_scale(gw->bw, 1.0, true);
}

static void toggle_fullscreen(struct gui_window *gw)
{
	SDL_Window *window = SDL_GetKeyboardFocus();

	if (window != NULL)
		SDL_SetWindowFullscreen(window,
					(SDL_GetWindowFlags(window) &
					 SDL_WINDOW_FULLSCREEN) == 0);
}

static void find(struct gui_window *gw, search_flags_t direction)
{
	fbtk_set_entry_colour(gw->find_text, fbtk_theme.fg);
	browser_window_search(
		gw->bw, gw, direction, fbtk_get_text(gw->find_text));
}

static void find_status(bool found, void *p)
{
	struct gui_window *gw = p;

	fbtk_set_entry_colour(gw->find_text,
			      found ? fbtk_theme.fg : 0xFF4DB3FF);
}

static void find_forward_state(bool active, void *p)
{
	fbtk_set_button(((struct gui_window *)p)->find_next,
			&icon_down,
			active);
}

static void find_back_state(bool active, void *p)
{
	fbtk_set_button(((struct gui_window *)p)->find_prev, &icon_up, active);
}

static void show_find(struct gui_window *gw)
{
	gw->finding = true;
	layout_window(gw);
	fb_refresh_window(gw);
	fbtk_set_focus(gw->find_text);
	fbtk_select_all(gw->find_text);
}

static void hide_find(struct gui_window *gw)
{
	browser_window_search_clear(gw->bw);
	gw->finding = false;
	fbtk_set_focus(gw->browser);
	layout_window(gw);
	fb_refresh_window(gw);
}

static int find_entered(void *pw, char *text)
{
	find(pw,
	     fbtk_modifiers() & FBTK_MOD_SHIFT ? SEARCH_FLAG_BACKWARDS
					       : SEARCH_FLAG_FORWARDS);
	return 0;
}

static int find_changed(void *pw, char *text)
{
	struct gui_window *gw = pw;

	if (text[0] != '\0')
		find(gw, SEARCH_FLAG_FORWARDS);
	else
		browser_window_search_clear(gw->bw);
	return 0;
}

static nsurl *menu_link;

static void open_link(struct gui_window *gw)
{
	open_tab(gw,
		 menu_link,
		 nsoption_bool(foreground_new) ? BW_CREATE_FOREGROUND : 0);
}

static void copy_link(struct gui_window *gw)
{
	guit->clipboard->set(
		nsurl_access(menu_link), nsurl_length(menu_link), NULL, 0);
}

static void cut_text(struct gui_window *gw)
{
	browser_window_key_press(gw->bw, NS_KEY_CUT_SELECTION);
}

static void copy_text(struct gui_window *gw)
{
	browser_window_key_press(gw->bw, NS_KEY_COPY_SELECTION);
}

static void paste_text(struct gui_window *gw)
{
	browser_window_key_press(gw->bw, NS_KEY_PASTE);
}

static void select_all(struct gui_window *gw)
{
	browser_window_key_press(gw->bw, NS_KEY_SELECT_ALL);
}

static void
show_context_menu(struct gui_window *gw, int wx, int wy, int x, int y)
{
	struct browser_window_features features = {0};
	browser_editor_flags editor = browser_window_get_editor_flags(gw->bw);

	browser_window_get_features(gw->bw, x, y, &features);
	if (menu_link != NULL)
		nsurl_unref(menu_link);
	menu_link = features.link != NULL ? nsurl_ref(features.link) : NULL;

	fb_menu_begin();
	if (menu_link != NULL) {
		fb_menu_add("gtkOpentab", NULL, open_link, true);
		fb_menu_add("gtkCopylink", NULL, copy_link, true);
		fb_menu_separator();
	}
	if (editor & BW_EDITOR_CAN_CUT)
		fb_menu_add("gtkCut", "Ctrl+X", cut_text, true);
	if (editor & BW_EDITOR_CAN_COPY)
		fb_menu_add("gtkCopy", "Ctrl+C", copy_text, true);
	if (editor & BW_EDITOR_CAN_PASTE)
		fb_menu_add("gtkPaste", "Ctrl+V", paste_text, true);
	fb_menu_separator();
	fb_menu_add("gtkBack",
		    "Alt+Left",
		    go_back,
		    browser_window_back_available(gw->bw));
	fb_menu_add("gtkForward",
		    "Alt+Right",
		    go_forward,
		    browser_window_forward_available(gw->bw));
	if (browser_window_stop_available(gw->bw))
		fb_menu_add("gtkStop", "Esc", stop, true);
	else
		fb_menu_add("gtkReload", "F5", reload, true);
	fb_menu_separator();
	fb_menu_add("gtkSelectAll", "Ctrl+A", select_all, true);
	fb_menu_show(gw, wx, wy + fbtk_get_absy(gw->browser));
}

static int escape(struct gui_window *gw)
{
	if (gw->finding) {
		hide_find(gw);
	} else if (gw->url != NULL && fbtk_has_focus(gw->url)) {
		fbtk_set_text(gw->url,
			      nsurl_access(browser_window_access_url(gw->bw)));
		fbtk_set_focus(gw->browser);
	} else if (browser_window_stop_available(gw->bw)) {
		stop(gw);
	} else {
		return 0;
	}
	return 1;
}

static int global_key(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	static const struct {
		int mods;
		int key;
		fb_menu_action action;
	} shortcuts[] = {
		{0, NSFB_KEY_F5, reload},
		{0, NSFB_KEY_F6, focus_url},
		{0, NSFB_KEY_F11, toggle_fullscreen},
		{FBTK_MOD_ALT, NSFB_KEY_LEFT, go_back},
		{FBTK_MOD_ALT, NSFB_KEY_RIGHT, go_forward},
		{FBTK_MOD_ALT, NSFB_KEY_HOME, go_home},
		{FBTK_MOD_ALT, NSFB_KEY_DOWN, go_home},
		{FBTK_MOD_ALT, NSFB_KEY_d, focus_url},
		{FBTK_MOD_CTRL, NSFB_KEY_l, focus_url},
		{FBTK_MOD_CTRL, NSFB_KEY_r, reload},
		{FBTK_MOD_CTRL, NSFB_KEY_t, new_tab},
		{FBTK_MOD_CTRL, NSFB_KEY_n, new_tab},
		{FBTK_MOD_CTRL, NSFB_KEY_w, close_tab},
		{FBTK_MOD_CTRL, NSFB_KEY_q, quit},
		{FBTK_MOD_CTRL, NSFB_KEY_f, show_find},
		{FBTK_MOD_CTRL, NSFB_KEY_h, toggle_history},
		{FBTK_MOD_CTRL, NSFB_KEY_PLUS, zoom_in},
		{FBTK_MOD_CTRL, NSFB_KEY_EQUALS, zoom_in},
		{FBTK_MOD_CTRL, NSFB_KEY_MINUS, zoom_out},
		{FBTK_MOD_CTRL, NSFB_KEY_0, zoom_normal},
	};
	struct gui_window *gw = current_window;
	int mods = fbtk_modifiers();
	int held = 0;
	int key = cbi->event->value.keycode;
	size_t i;

	if (cbi->event->type != NSFB_EVENT_KEY_DOWN || gw == NULL)
		return 0;

	if (fb_menu_visible()) {
		fb_menu_key(key);
		return 1;
	}
	if (fb_local_history_visible() && mods == 0 &&
	    fb_local_history_keypress(key))
		return 1;

	if (mods & FBTK_MOD_CTRL)
		held |= FBTK_MOD_CTRL;
	if (mods & FBTK_MOD_ALT)
		held |= FBTK_MOD_ALT;

	if (held == FBTK_MOD_CTRL) {
		bool back = (mods & FBTK_MOD_SHIFT) != 0;

		if (key == NSFB_KEY_TAB) {
			step_tab(gw, back ? -1 : 1);
			return 1;
		}
		if (key == NSFB_KEY_PAGEUP || key == NSFB_KEY_PAGEDOWN) {
			step_tab(gw, key == NSFB_KEY_PAGEUP ? -1 : 1);
			return 1;
		}
	}

	if (held == 0 && key == NSFB_KEY_ESCAPE)
		return escape(gw);

	for (i = 0; i < NOF_ELEMENTS(shortcuts); i++) {
		if (shortcuts[i].key == key && shortcuts[i].mods == held) {
			shortcuts[i].action(gw);
			return 1;
		}
	}
	return 0;
}

static int
fb_browser_window_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct gui_window *gw = cbi->context;
	struct browser_widget_s *bwidget = fbtk_get_userpw(widget);
	browser_mouse_state mouse = 0;
	int x = cbi->x + bwidget->scrollx;
	int y = cbi->y + bwidget->scrolly;
	int mods = fbtk_modifiers();
	int button;
	int direction;
	uint64_t time_now;
	static struct {
		enum { CLICK_SINGLE, CLICK_DOUBLE, CLICK_TRIPLE } type;
		uint64_t time;
	} last_click;

	switch (cbi->event->value.keycode) {
	case NSFB_KEY_MOUSE_1:
		button = 1;
		break;

	case NSFB_KEY_MOUSE_2:
		button = 2;
		break;

	case NSFB_KEY_MOUSE_3:
		if (cbi->event->type == NSFB_EVENT_KEY_DOWN)
			show_context_menu(gw, cbi->x, cbi->y, x, y);
		return 1;

	case NSFB_KEY_MOUSE_4:
	case NSFB_KEY_MOUSE_5:
		if (cbi->event->type != NSFB_EVENT_KEY_DOWN)
			return 1;
		direction = cbi->event->value.keycode == NSFB_KEY_MOUSE_4 ? -1
									  : 1;
		if (mods & FBTK_MOD_CTRL)
			browser_window_set_scale(gw->bw,
						 direction * -0.1,
						 false);
		else if (mods & FBTK_MOD_SHIFT)
			widget_scroll_x(gw, direction * 100, false);
		else if (!browser_window_scroll_at_point(
				 gw->bw, x, y, 0, direction * 100))
			widget_scroll_y(gw, direction * 100, false);
		return 1;

	default:
		return 0;
	}

	if (mods & FBTK_MOD_CTRL)
		mouse |= BROWSER_MOUSE_MOD_2;

	if (cbi->event->type == NSFB_EVENT_KEY_DOWN) {
		browser_window_mouse_click(
			gw->bw,
			mouse | (button == 1 ? BROWSER_MOUSE_PRESS_1
					     : BROWSER_MOUSE_PRESS_2),
			x,
			y);
		gui_drag.state = GUI_DRAG_PRESSED;
		gui_drag.button = button;
		gui_drag.x = x;
		gui_drag.y = y;
		return 1;
	}

	if (gui_drag.state == GUI_DRAG_NONE)
		return 1;

	if (gui_drag.state == GUI_DRAG_DRAG) {
		/* End of a drag, rather than click */
		gui_drag.state = GUI_DRAG_NONE;
		if (gui_drag.grabbed_pointer) {
			fbtk_tgrab_pointer(widget);
			gui_drag.grabbed_pointer = false;
		}
		browser_window_mouse_track(gw->bw, 0, x, y);
		return 1;
	}
	gui_drag.state = GUI_DRAG_NONE;

	mouse |= button == 1 ? BROWSER_MOUSE_CLICK_1 : BROWSER_MOUSE_CLICK_2;

	/* Determine if it's a double or triple click, allowing
	 * 0.5 seconds (500ms) between clicks
	 */
	nsu_getmonotonic_ms(&time_now);
	if (time_now >= last_click.time + 500 ||
	    last_click.type == CLICK_TRIPLE) {
		last_click.type = CLICK_SINGLE;
	} else if (last_click.type == CLICK_SINGLE) {
		mouse |= BROWSER_MOUSE_DOUBLE_CLICK;
		last_click.type = CLICK_DOUBLE;
	} else {
		mouse |= BROWSER_MOUSE_TRIPLE_CLICK;
		last_click.type = CLICK_TRIPLE;
	}
	last_click.time = time_now;

	browser_window_mouse_click(gw->bw, mouse, x, y);
	return 1;
}

static int
fb_browser_window_move(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	browser_mouse_state mouse = 0;
	struct gui_window *gw = cbi->context;
	struct browser_widget_s *bwidget = fbtk_get_userpw(widget);
	int x = cbi->x + bwidget->scrollx;
	int y = cbi->y + bwidget->scrolly;

	if (gui_drag.state == GUI_DRAG_PRESSED &&
	    (abs(x - gui_drag.x) > 5 || abs(y - gui_drag.y) > 5)) {
		/* Drag started */
		if (gui_drag.button == 1) {
			browser_window_mouse_click(gw->bw,
						   BROWSER_MOUSE_DRAG_1,
						   gui_drag.x,
						   gui_drag.y);
		} else {
			browser_window_mouse_click(gw->bw,
						   BROWSER_MOUSE_DRAG_2,
						   gui_drag.x,
						   gui_drag.y);
		}
		gui_drag.grabbed_pointer = fbtk_tgrab_pointer(widget);
		gui_drag.state = GUI_DRAG_DRAG;
	}

	if (gui_drag.state == GUI_DRAG_DRAG) {
		/* set up mouse state */
		mouse |= BROWSER_MOUSE_DRAG_ON;

		if (gui_drag.button == 1)
			mouse |= BROWSER_MOUSE_HOLDING_1;
		else
			mouse |= BROWSER_MOUSE_HOLDING_2;
	}

	browser_window_mouse_track(gw->bw, mouse, x, y);

	return 0;
}


static int
fb_browser_window_input(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	static const struct {
		int keycode;
		uint32_t plain, shift, ctrl;
	} keys[] = {
		{NSFB_KEY_BACKSPACE,
		 NS_KEY_DELETE_LEFT,
		 NS_KEY_DELETE_LEFT,
		 NS_KEY_DELETE_WORD_LEFT},
		{NSFB_KEY_DELETE,
		 NS_KEY_DELETE_RIGHT,
		 NS_KEY_DELETE_RIGHT,
		 NS_KEY_DELETE_WORD_RIGHT},
		{NSFB_KEY_TAB, NS_KEY_TAB, NS_KEY_SHIFT_TAB, 0},
		{NSFB_KEY_RETURN, NS_KEY_CR, NS_KEY_CR, NS_KEY_CR},
		{NSFB_KEY_ESCAPE, NS_KEY_ESCAPE, NS_KEY_ESCAPE, NS_KEY_ESCAPE},
		{NSFB_KEY_LEFT,
		 NS_KEY_LEFT,
		 NS_KEY_WORD_LEFT,
		 NS_KEY_WORD_LEFT},
		{NSFB_KEY_RIGHT,
		 NS_KEY_RIGHT,
		 NS_KEY_WORD_RIGHT,
		 NS_KEY_WORD_RIGHT},
		{NSFB_KEY_UP, NS_KEY_UP, NS_KEY_UP, NS_KEY_UP},
		{NSFB_KEY_DOWN, NS_KEY_DOWN, NS_KEY_DOWN, NS_KEY_DOWN},
		{NSFB_KEY_HOME,
		 NS_KEY_LINE_START,
		 NS_KEY_LINE_START,
		 NS_KEY_TEXT_START},
		{NSFB_KEY_END,
		 NS_KEY_LINE_END,
		 NS_KEY_LINE_END,
		 NS_KEY_TEXT_END},
		{NSFB_KEY_PAGEUP, NS_KEY_PAGE_UP, NS_KEY_PAGE_UP, 0},
		{NSFB_KEY_PAGEDOWN, NS_KEY_PAGE_DOWN, NS_KEY_PAGE_DOWN, 0},
		{NSFB_KEY_a, 0, 0, NS_KEY_SELECT_ALL},
		{NSFB_KEY_c, 0, 0, NS_KEY_COPY_SELECTION},
		{NSFB_KEY_u, 0, 0, NS_KEY_DELETE_LINE},
		{NSFB_KEY_v, 0, 0, NS_KEY_PASTE},
		{NSFB_KEY_x, 0, 0, NS_KEY_CUT_SELECTION},
		{NSFB_KEY_y, 0, 0, NS_KEY_REDO},
		{NSFB_KEY_z, 0, 0, NS_KEY_UNDO},
	};
	struct gui_window *gw = cbi->context;
	int mods = fbtk_modifiers();
	int height = fbtk_get_height(gw->browser);
	uint32_t nskey = 0;
	int key;
	size_t i;

	if (cbi->event->type != NSFB_EVENT_KEY_DOWN)
		return 0;

	key = cbi->event->value.keycode;

	for (i = 0; i < NOF_ELEMENTS(keys); i++) {
		if (keys[i].keycode != key)
			continue;
		if (mods & FBTK_MOD_CTRL)
			nskey = keys[i].ctrl;
		else if (mods & FBTK_MOD_SHIFT)
			nskey = keys[i].shift;
		else
			nskey = keys[i].plain;
		break;
	}
	if (key == NSFB_KEY_z && (mods & FBTK_MOD_CTRL) &&
	    (mods & FBTK_MOD_SHIFT))
		nskey = NS_KEY_REDO;

	if (nskey == 0) {
		int ucs4 = -1;

		if ((key & NSFB_KEY_UNICODE) ||
		    (mods & (FBTK_MOD_CTRL | FBTK_MOD_ALT)) == 0)
			ucs4 = fbtk_keycode_to_ucs4(key, mods);
		if (ucs4 < ' ')
			return 0;
		nskey = ucs4;
	}

	if (browser_window_key_press(gw->bw, nskey))
		return 1;

	if (nskey == ' ') {
		widget_scroll_y(gw,
				mods & FBTK_MOD_SHIFT ? -height : height,
				false);
		return 1;
	}

	switch (key) {
	case NSFB_KEY_LEFT:
		widget_scroll_x(gw, -100, false);
		break;
	case NSFB_KEY_RIGHT:
		widget_scroll_x(gw, 100, false);
		break;
	case NSFB_KEY_UP:
		widget_scroll_y(gw, -100, false);
		break;
	case NSFB_KEY_DOWN:
		widget_scroll_y(gw, 100, false);
		break;
	case NSFB_KEY_PAGEUP:
		widget_scroll_y(gw, -height, false);
		break;
	case NSFB_KEY_PAGEDOWN:
		widget_scroll_y(gw, height, false);
		break;
	case NSFB_KEY_HOME:
		widget_scroll_y(gw, 0, true);
		break;
	case NSFB_KEY_END:
		widget_scroll_y(gw, INT_MAX / 2, true);
		break;
	}
	return 1;
}

static int fb_back_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	go_back(cbi->context);
	return 1;
}

static int fb_forward_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	go_forward(cbi->context);
	return 1;
}

static int fb_reload_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	reload_or_stop(cbi->context);
	return 1;
}

static int fb_history_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	toggle_history(cbi->context);
	return 1;
}

static int fb_menu_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct gui_window *gw = cbi->context;
	bool many = window_list->next != NULL;

	fb_menu_begin();
	fb_menu_add("gtkNewTab", "Ctrl+T", new_tab, true);
	fb_menu_add("gtkCloseTab", "Ctrl+W", close_tab, many);
	fb_menu_separator();
	fb_menu_add("gtkFind", "Ctrl+F", show_find, true);
	fb_menu_add("gtkZoomPlus", "Ctrl++", zoom_in, true);
	fb_menu_add("gtkZoomMinus", "Ctrl+-", zoom_out, true);
	fb_menu_add("gtkZoomNormal", "Ctrl+0", zoom_normal, true);
	fb_menu_add("gtkFullScreen", "F11", toggle_fullscreen, true);
	fb_menu_separator();
	fb_menu_add("gtkHome", "Alt+Home", go_home, true);
	fb_menu_add("gtkQuitMenu", "Ctrl+Q", quit, true);
	fb_menu_show(gw, INT_MAX / 2, fbtk_get_height(gw->toolbar));
	return 1;
}

static int fb_osk_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	map_osk();
	return 1;
}

static int fb_scroll_callback(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct gui_window *gw = cbi->context;

	switch (cbi->type) {
	case FBTK_CBT_SCROLLY:
		widget_scroll_y(gw, cbi->y, true);
		break;

	case FBTK_CBT_SCROLLX:
		widget_scroll_x(gw, cbi->x, true);
		break;

	default:
		break;
	}
	return 0;
}

static int fb_url_enter(void *pw, char *text)
{
	navigate(pw, text);
	return 0;
}

static int fb_find_prev_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	find(cbi->context, SEARCH_FLAG_BACKWARDS);
	return 1;
}

static int fb_find_next_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	find(cbi->context, SEARCH_FLAG_FORWARDS);
	return 1;
}

static int fb_find_close_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	hide_find(cbi->context);
	return 1;
}

static const struct toolbar_item {
	char type;
	size_t slot;
	struct fbtk_bitmap *image;
	fbtk_callback click;
} toolbar_items[] = {
	{'b', offsetof(struct gui_window, back), &icon_back, fb_back_click},
	{'f',
	 offsetof(struct gui_window, forward),
	 &icon_forward,
	 fb_forward_click},
	{'r',
	 offsetof(struct gui_window, reload),
	 &icon_reload,
	 fb_reload_click},
	{'l',
	 offsetof(struct gui_window, history),
	 &icon_history,
	 fb_history_click},
	{'m', offsetof(struct gui_window, menu), NULL, fb_menu_click},
	{'k', offsetof(struct gui_window, osk), &osk_image, fb_osk_click},
	{'u', offsetof(struct gui_window, url), NULL, NULL},
};

static const char *toolbar_layout(void)
{
	const char *layout = nsoption_charp(fb_toolbar_layout);

	if (layout != NULL)
		return layout;
	return nsoption_bool(fb_osk) ? "bfrlukm" : DEFAULT_TOOLBAR_LAYOUT;
}

static fbtk_widget_t **
toolbar_slot(struct gui_window *gw, char type, const struct toolbar_item **item)
{
	size_t i;

	for (i = 0; i < NOF_ELEMENTS(toolbar_items); i++) {
		if (toolbar_items[i].type == type) {
			*item = &toolbar_items[i];
			return (fbtk_widget_t **)((char *)gw +
						  toolbar_items[i].slot);
		}
	}
	return NULL;
}

static void create_toolbar(struct gui_window *gw)
{
	const struct toolbar_item *item;
	const char *type;

	gw->toolbar = fbtk_create_window(gw->window, 0, 0, 0, 0, fbtk_theme.bg);

	for (type = toolbar_layout(); *type != '\0'; type++) {
		fbtk_widget_t **slot = toolbar_slot(gw, *type, &item);

		if (slot == NULL || *slot != NULL)
			continue;
		if (*type == 'u')
			*slot = fbtk_create_entry(
				gw->toolbar, NULL, fb_url_enter, NULL, gw);
		else
			*slot = fbtk_create_button(
				gw->toolbar, item->image, item->click, gw);
	}
	fbtk_set_mapping(gw->toolbar, true);
}

static void layout_toolbar(struct gui_window *gw, int size)
{
	const struct toolbar_item *item;
	const char *layout = toolbar_layout();
	const char *type;
	int left = 0;
	int right = fbtk_get_width(gw->toolbar);
	int gap = max(size / 9, 2);

	for (type = layout; *type != '\0' && *type != 'u'; type++) {
		fbtk_widget_t **slot = toolbar_slot(gw, *type, &item);

		if (slot != NULL) {
			fbtk_set_pos_and_size(*slot, left, 0, size, size);
			left += size;
		}
	}
	if (*type == '\0')
		return;

	for (type = layout + strlen(layout) - 1; *type != 'u'; type--) {
		fbtk_widget_t **slot = toolbar_slot(gw, *type, &item);

		if (slot != NULL) {
			right -= size;
			fbtk_set_pos_and_size(*slot, right, 0, size, size);
		}
	}
	fbtk_set_pos_and_size(gw->url,
			      left + gap,
			      gap,
			      max(right - left - 2 * gap, 1),
			      size - 2 * gap);
}

static void create_find_bar(struct gui_window *gw)
{
	gw->find = fbtk_create_window(gw->window, 0, 0, 0, 0, fbtk_theme.bg);
	gw->find_text = fbtk_create_entry(gw->find,
					  messages_get("gtkFindPlaceholder"),
					  find_entered,
					  find_changed,
					  gw);
	gw->find_prev = fbtk_create_button(
		gw->find, &icon_up, fb_find_prev_click, gw);
	gw->find_next = fbtk_create_button(
		gw->find, &icon_down, fb_find_next_click, gw);
	gw->find_close = fbtk_create_button(
		gw->find, &icon_close, fb_find_close_click, gw);
}

static void layout_find_bar(struct gui_window *gw, int size)
{
	int gap = max(size / 9, 2);
	int width = fbtk_get_width(gw->find);

	fbtk_set_pos_and_size(gw->find_text,
			      gap,
			      gap,
			      max(width - 3 * size - 2 * gap, 1),
			      size - 2 * gap);
	fbtk_set_pos_and_size(gw->find_prev, width - 3 * size, 0, size, size);
	fbtk_set_pos_and_size(gw->find_next, width - 2 * size, 0, size, size);
	fbtk_set_pos_and_size(gw->find_close, width - size, 0, size, size);
}

static int tab_width(fbtk_widget_t *tabs)
{
	struct gui_window *gw;
	int count = 0;

	for (gw = window_list; gw != NULL; gw = gw->next)
		count++;
	return max(min((fbtk_get_width(tabs) - fbtk_get_height(tabs)) / count,
		       fbtk_theme.font_size * 15),
		   1);
}

static bool has_close(struct gui_window *gw, int width)
{
	return width > icon_close.width + 10 &&
	       (gw == current_window || width > icon_close.width * 5);
}

static int fb_tabs_redraw(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	nsfb_t *nsfb = fbtk_get_nsfb(widget);
	int width = tab_width(widget);
	struct gui_window *gw;
	nsfb_bbox_t box, tab, r;

	fbtk_get_bbox(widget, &box);
	nsfb_claim(nsfb, &box);
	nsfb_plot_rectangle_fill(nsfb, &box, fbtk_theme.bg);

	tab = box;
	tab.x1 = tab.x0 + width;
	for (gw = window_list; gw != NULL; gw = gw->next) {
		bool active = gw == current_window;
		colour bg = active ? fbtk_theme.hover : fbtk_theme.bg;
		colour fg = active ? fbtk_theme.fg
				   : fbtk_mix(fbtk_theme.bg, fbtk_theme.fg, 65);
		const char *title = gw->title;

		if (title == NULL || title[0] == '\0')
			title = messages_get("NewTab");

		nsfb_plot_rectangle_fill(nsfb, &tab, bg);
		r = tab;
		if (active) {
			r.y0 = r.y1 - 2;
			nsfb_plot_rectangle_fill(nsfb, &r, fbtk_theme.accent);
		} else {
			r.x0 = r.x1 - 1;
			nsfb_plot_rectangle_fill(nsfb, &r, fbtk_theme.border);
		}

		r = tab;
		r.x0 += 6;
		r.x1 -= has_close(gw, width) ? icon_close.width + 4 : 4;
		if (r.x1 > r.x0)
			fbtk_draw_label(&r, title, fg, bg);
		if (has_close(gw, width)) {
			fbtk_draw_icon(
				nsfb,
				&icon_close,
				r.x1,
				r.y0 + (r.y1 - r.y0 - icon_close.height) / 2,
				bg,
				FBTK_ICON_TEXT,
				active);
		}
		tab.x0 += width;
		tab.x1 += width;
	}

	fbtk_draw_icon(nsfb,
		       &icon_add,
		       tab.x0 + (fbtk_get_height(widget) - icon_add.width) / 2,
		       tab.y0 + (fbtk_get_height(widget) - icon_add.height) / 2,
		       fbtk_theme.bg,
		       FBTK_ICON_TEXT,
		       true);
	nsfb_update(nsfb, &box);
	return 0;
}

static int fb_tabs_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	int key = cbi->event->value.keycode;
	bool down = cbi->event->type == NSFB_EVENT_KEY_DOWN;
	int width = tab_width(widget);
	int index = cbi->x / width;
	struct gui_window *gw = window_list;

	if (key == NSFB_KEY_MOUSE_4 || key == NSFB_KEY_MOUSE_5) {
		if (down)
			step_tab(current_window,
				 key == NSFB_KEY_MOUSE_4 ? -1 : 1);
		return 1;
	}

	while (gw != NULL && index > 0) {
		gw = gw->next;
		index--;
	}

	if (gw == NULL) {
		if (!down && key == NSFB_KEY_MOUSE_1)
			new_tab(current_window);
	} else if (key == NSFB_KEY_MOUSE_2) {
		if (!down)
			close_tab(gw);
	} else if (key == NSFB_KEY_MOUSE_1) {
		bool on_close = has_close(gw, width) &&
				cbi->x % width >= width - icon_close.width - 4;
		if (on_close && !down)
			close_tab(gw);
		else if (!on_close && down)
			switch_to(gw);
	}
	return 1;
}

static int fb_status_redraw(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct gui_window *gw = cbi->context;
	nsfb_t *nsfb = fbtk_get_nsfb(widget);
	nsfb_bbox_t box, r;

	fbtk_get_bbox(widget, &box);
	nsfb_claim(nsfb, &box);
	r = (nsfb_bbox_t){box.x0 - 8, box.y0, box.x1, box.y1 + 8};
	fbtk_draw_box(nsfb, &r, 6, fbtk_theme.bg, fbtk_theme.border);
	r = (nsfb_bbox_t){box.x0 + 5, box.y0, box.x1 - 6, box.y1};
	fbtk_draw_label(&r, gw->status_text, fbtk_theme.fg, fbtk_theme.bg);
	nsfb_update(nsfb, &box);
	return 0;
}

static int fb_status_enter(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	hide_status(cbi->context);
	return 0;
}

static int
fb_browser_window_strip_focus(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	fbtk_set_caret(widget, false, 0, 0, 0, NULL);

	return 0;
}

static void create_window(struct gui_window *gw)
{
	gw->window = fbtk_create_window(fbtk, 0, 0, 0, 0, fbtk_theme.bg);

	create_toolbar(gw);

	gw->tabs = fbtk_create_user(gw->window, 0, 0, 0, 0, NULL);
	fbtk_unmap(gw->tabs);
	fbtk_set_handler(gw->tabs, FBTK_CBT_REDRAW, fb_tabs_redraw, gw);
	fbtk_set_handler(gw->tabs, FBTK_CBT_CLICK, fb_tabs_click, gw);

	create_find_bar(gw);

	gw->hscroll = fbtk_create_scroll(
		gw->window, false, fb_scroll_callback, gw);
	gw->vscroll = fbtk_create_scroll(
		gw->window, true, fb_scroll_callback, gw);

	gw->browser = fbtk_create_user(gw->window,
				       0,
				       0,
				       0,
				       0,
				       calloc(1,
					      sizeof(struct browser_widget_s)));
	fbtk_set_handler(
		gw->browser, FBTK_CBT_REDRAW, fb_browser_window_redraw, gw);
	fbtk_set_handler(
		gw->browser, FBTK_CBT_DESTROY, fb_browser_window_destroy, gw);
	fbtk_set_handler(
		gw->browser, FBTK_CBT_INPUT, fb_browser_window_input, gw);
	fbtk_set_handler(
		gw->browser, FBTK_CBT_CLICK, fb_browser_window_click, gw);
	fbtk_set_handler(gw->browser,
			 FBTK_CBT_STRIP_FOCUS,
			 fb_browser_window_strip_focus,
			 gw);
	fbtk_set_handler(
		gw->browser, FBTK_CBT_POINTERMOVE, fb_browser_window_move, gw);

	gw->status = fbtk_create_user(gw->window, 0, 0, 0, 0, NULL);
	fbtk_unmap(gw->status);
	fbtk_set_handler(gw->status, FBTK_CBT_REDRAW, fb_status_redraw, gw);
	fbtk_set_handler(
		gw->status, FBTK_CBT_POINTERENTER, fb_status_enter, gw);
}

static int
place_bar(fbtk_widget_t *widget, bool visible, int y, int width, int height)
{
	if (!visible) {
		fbtk_unmap(widget);
		return y;
	}
	fbtk_set_pos_and_size(widget, 0, y, width, height);
	if (!fbtk_is_mapped(widget))
		fbtk_set_mapping(widget, true);
	return y + height;
}

static bool needs_hscroll(struct gui_window *gw)
{
	int width = 0, height = 0;

	browser_window_get_extents(gw->bw, true, &width, &height);
	return width > fbtk_get_width(gw->browser);
}

static void layout_window(struct gui_window *gw)
{
	int size = nsoption_int(fb_toolbar_size);
	int slim = nsoption_int(fb_furniture_size);
	bool hscroll;
	int width, height, page_width;
	int y = 0;

	fbtk_set_pos_and_size(gw->window, 0, 0, 0, 0);
	width = fbtk_get_width(gw->window);
	height = fbtk_get_height(gw->window);
	page_width = max(width - slim, 1);

	hide_status(gw);

	y = place_bar(gw->toolbar, toolbar_layout()[0] != '\0', y, width, size);
	layout_toolbar(gw, size);
	y = place_bar(gw->tabs,
		      window_list != NULL && window_list->next != NULL,
		      y,
		      width,
		      max(size * 3 / 4, icon_close.height + 2));
	y = place_bar(gw->find, gw->finding, y, width, size);
	layout_find_bar(gw, size);

	hscroll = fbtk_is_mapped(gw->hscroll);
	if (hscroll) {
		height -= slim;
		fbtk_set_pos_and_size(gw->hscroll, 0, height, page_width, slim);
	}
	fbtk_set_pos_and_size(
		gw->vscroll, page_width, y, slim, max(height - y, 1));
	if (fbtk_set_pos_and_size(
		    gw->browser, 0, y, page_width, max(height - y, 1)) &&
	    browser_window_has_content(gw->bw))
		browser_window_schedule_reformat(gw->bw);
}

static void switch_to(struct gui_window *gw)
{
	if (gw == current_window)
		return;

	if (current_window != NULL) {
		fb_menu_hide();
		fb_local_history_hide();
		fbtk_unmap(current_window->window);
	}
	gui_drag.state = GUI_DRAG_NONE;
	current_window = gw;
	layout_window(gw);
	fbtk_set_mapping(gw->window, true);
	fb_refresh_window(gw);
	fbtk_set_focus(gw->browser);
	update_toolbar(gw);
	show_title(gw);
}

static void gui_window_add_to_window_list(struct gui_window *gw)
{
	struct gui_window *last = window_list;

	gw->next = NULL;
	gw->prev = NULL;

	if (last == NULL) {
		window_list = gw;
		return;
	}
	while (last->next != NULL)
		last = last->next;
	last->next = gw;
	gw->prev = last;
}

static void gui_window_remove_from_window_list(struct gui_window *gw)
{
	struct gui_window *list;

	for (list = window_list; list != NULL; list = list->next) {
		if (list != gw)
			continue;

		if (list == window_list) {
			window_list = list->next;
			if (window_list != NULL)
				window_list->prev = NULL;
		} else {
			list->prev->next = list->next;
			if (list->next != NULL) {
				list->next->prev = list->prev;
			}
		}
		break;
	}
}


static struct gui_window *gui_window_create(struct browser_window *bw,
					    struct gui_window *existing,
					    gui_window_create_flags flags)
{
	struct gui_window *gw;

	gw = calloc(1, sizeof(struct gui_window));

	if (gw == NULL)
		return NULL;

	/* associate the gui window with the underlying browser window
	 */
	gw->bw = bw;

	create_window(gw);
	fbtk_unmap(gw->hscroll);

	/* Add it to the window list */
	gui_window_add_to_window_list(gw);

	if (current_window == NULL || (flags & GW_CREATE_TAB) == 0 ||
	    (flags & GW_CREATE_FOREGROUND) != 0) {
		switch_to(gw);
		if (flags & GW_CREATE_FOCUS_LOCATION)
			focus_url(gw);
	} else {
		layout_window(gw);
		layout_window(current_window);
		fb_refresh_window(current_window);
	}

	return gw;
}

static void gui_window_destroy(struct gui_window *gw)
{
	struct gui_window *neighbour = gw->next != NULL ? gw->next : gw->prev;

	fb_menu_hide();
	fb_local_history_hide();
	gui_window_remove_from_window_list(gw);

	if (gw == current_window) {
		current_window = NULL;
		if (neighbour != NULL && !fb_complete)
			switch_to(neighbour);
	} else if (current_window != NULL) {
		layout_window(current_window);
		fb_refresh_window(current_window);
	}

	fbtk_destroy_widget(gw->window);

	free(gw->title);
	free(gw->status_text);
	free(gw->idle_status);
	free(gw);
}


/**
 * Invalidates an area of a framebuffer browser window
 *
 * \param g The tinysurf window being invalidated.
 * \param rect area to redraw or NULL for the entire window area
 * \return NSERROR_OK on success or appropriate error code
 */
static nserror
fb_window_invalidate_area(struct gui_window *g, const struct rect *rect)
{
	struct browser_widget_s *bwidget = fbtk_get_userpw(g->browser);

	if (rect != NULL) {
		fb_queue_redraw(g->browser,
				rect->x0 - bwidget->scrollx,
				rect->y0 - bwidget->scrolly,
				rect->x1 - bwidget->scrollx,
				rect->y1 - bwidget->scrolly);
	} else {
		fb_queue_redraw(g->browser,
				0,
				0,
				fbtk_get_width(g->browser),
				fbtk_get_height(g->browser));
	}
	return NSERROR_OK;
}

static bool gui_window_get_scroll(struct gui_window *g, int *sx, int *sy)
{
	struct browser_widget_s *bwidget = fbtk_get_userpw(g->browser);

	*sx = bwidget->scrollx;
	*sy = bwidget->scrolly;

	return true;
}

/**
 * Set the scroll position of a framebuffer browser window.
 *
 * Scrolls the viewport to ensure the specified rectangle of the
 *   content is shown. The framebuffer implementation scrolls the contents so
 *   the specified point in the content is at the top of the viewport.
 *
 * \param gw gui_window to scroll
 * \param rect The rectangle to ensure is shown.
 * \return NSERROR_OK on success or apropriate error code.
 */
static nserror
gui_window_set_scroll(struct gui_window *gw, const struct rect *rect)
{
	struct browser_widget_s *bwidget = fbtk_get_userpw(gw->browser);

	assert(bwidget);

	widget_scroll_x(gw, rect->x0, true);
	widget_scroll_y(gw, rect->y0, true);

	return NSERROR_OK;
}


/**
 * Find the current dimensions of a framebuffer browser window content area.
 *
 * \param gw The gui window to measure content area of.
 * \param width receives width of window
 * \param height receives height of window
 * \return NSERROR_OK on sucess and width and height updated.
 */
static nserror
gui_window_get_dimensions(struct gui_window *gw, int *width, int *height)
{
	*width = fbtk_get_width(gw->browser);
	*height = fbtk_get_height(gw->browser);

	return NSERROR_OK;
}

static void gui_window_update_extent(struct gui_window *gw)
{
	int w, h;
	bool hscroll = needs_hscroll(gw);

	if (hscroll != fbtk_is_mapped(gw->hscroll)) {
		if (hscroll)
			fbtk_set_mapping(gw->hscroll, true);
		else
			fbtk_unmap(gw->hscroll);
		layout_window(gw);
		fb_refresh_window(gw);
	}

	browser_window_get_extents(gw->bw, true, &w, &h);

	fbtk_set_scroll_parameters(
		gw->hscroll, 0, w, fbtk_get_width(gw->browser), 100);

	fbtk_set_scroll_parameters(
		gw->vscroll, 0, h, fbtk_get_height(gw->browser), 100);
}

static void gui_window_set_status(struct gui_window *gw, const char *text)
{
	int width = fbtk_get_width(gw->browser);
	int height = fbtk_theme.font_size + 6;
	char *copy;

	if (text == NULL)
		text = "";
	if (gw->status_text != NULL && strcmp(gw->status_text, text) == 0 &&
	    fbtk_is_mapped(gw->status))
		return;

	copy = strdup(text);
	if (copy == NULL)
		return;
	hide_status(gw);
	free(gw->status_text);
	gw->status_text = copy;

	if (copy[0] == '\0' || (!gw->loading && gw->idle_status != NULL &&
				strcmp(copy, gw->idle_status) == 0))
		return;

	fbtk_set_pos_and_size(gw->status,
			      0,
			      fbtk_get_absy(gw->browser) +
				      fbtk_get_height(gw->browser) - height,
			      min(fbtk_text_width(copy, strlen(copy)) + 12,
				  width * 3 / 4),
			      height);
	fbtk_set_mapping(gw->status, true);
}

static void
gui_window_set_pointer(struct gui_window *g, gui_pointer_shape shape)
{
	if (g != current_window || fb_menu_visible())
		return;

	switch (shape) {
	case GUI_POINTER_POINT:
		framebuffer_set_cursor(&hand_image);
		break;

	case GUI_POINTER_CARET:
		framebuffer_set_cursor(&caret_image);
		break;

	case GUI_POINTER_MENU:
		framebuffer_set_cursor(&menu_image);
		break;

	case GUI_POINTER_PROGRESS:
		framebuffer_set_cursor(&progress_image);
		break;

	case GUI_POINTER_MOVE:
		framebuffer_set_cursor(&move_image);
		break;

	default:
		framebuffer_set_cursor(&pointer_image);
		break;
	}
}

static nserror gui_window_set_url(struct gui_window *g, nsurl *url)
{
	if (g->url != NULL && !fbtk_has_focus(g->url))
		fbtk_set_text(g->url, nsurl_access(url));
	update_toolbar(g);
	return NSERROR_OK;
}

static void set_loading(struct gui_window *gw, bool loading)
{
	gw->loading = loading;
	if (!loading) {
		free(gw->idle_status);
		gw->idle_status = strdup(
			gw->status_text != NULL ? gw->status_text : "");
		hide_status(gw);
	}
	update_toolbar(gw);
}

static void gui_window_remove_caret_cb(fbtk_widget_t *widget)
{
	struct browser_widget_s *bwidget = fbtk_get_userpw(widget);
	int c_x, c_y, c_h;

	if (fbtk_get_caret(widget, &c_x, &c_y, &c_h)) {
		/* browser window already had caret:
		 * redraw its area to remove it first */
		fb_queue_redraw(widget,
				c_x - bwidget->scrollx,
				c_y - bwidget->scrolly,
				c_x + 1 - bwidget->scrollx,
				c_y + c_h - bwidget->scrolly);
	}
}

static void gui_window_place_caret(struct gui_window *g,
				   int x,
				   int y,
				   int height,
				   const struct rect *clip)
{
	struct browser_widget_s *bwidget = fbtk_get_userpw(g->browser);

	if (g != current_window || !fbtk_has_focus(g->browser))
		return;

	/* set new pos */
	fbtk_set_caret(
		g->browser, true, x, y, height, gui_window_remove_caret_cb);

	/* redraw new caret pos */
	fb_queue_redraw(g->browser,
			x - bwidget->scrollx,
			y - bwidget->scrolly,
			x + 1 - bwidget->scrollx,
			y + height - bwidget->scrolly);
}

static void gui_window_remove_caret(struct gui_window *g)
{
	int c_x, c_y, c_h;

	if (fbtk_get_caret(g->browser, &c_x, &c_y, &c_h)) {
		/* browser window owns the caret, so can remove it */
		fbtk_set_caret(g->browser, false, 0, 0, 0, NULL);
	}
}

/**
 * process miscellaneous window events
 *
 * \param gw The window receiving the event.
 * \param event The event code.
 * \return NSERROR_OK when processed ok
 */
static nserror
gui_window_event(struct gui_window *gw, enum gui_window_event event)
{
	switch (event) {
	case GW_EVENT_UPDATE_EXTENT:
		gui_window_update_extent(gw);
		break;

	case GW_EVENT_REMOVE_CARET:
		gui_window_remove_caret(gw);
		break;

	case GW_EVENT_START_THROBBER:
		set_loading(gw, true);
		break;

	case GW_EVENT_STOP_THROBBER:
		set_loading(gw, false);
		break;

	case GW_EVENT_NEW_CONTENT:
	case GW_EVENT_PAGE_INFO_CHANGE:
		update_toolbar(gw);
		break;

	default:
		break;
	}
	return NSERROR_OK;
}

static void gui_window_set_title(struct gui_window *gw, const char *title)
{
	char *copy = strdup(title);

	if (copy == NULL)
		return;
	free(gw->title);
	gw->title = copy;
	if (gw == current_window)
		show_title(gw);
	fbtk_request_redraw(current_window->tabs);
}

static struct gui_window_table framebuffer_window_table = {
	.create = gui_window_create,
	.destroy = gui_window_destroy,
	.invalidate = fb_window_invalidate_area,
	.get_scroll = gui_window_get_scroll,
	.set_scroll = gui_window_set_scroll,
	.get_dimensions = gui_window_get_dimensions,
	.event = gui_window_event,

	.set_title = gui_window_set_title,
	.set_url = gui_window_set_url,
	.set_status = gui_window_set_status,
	.set_pointer = gui_window_set_pointer,
	.place_caret = gui_window_place_caret,
};


static struct gui_search_table framebuffer_search_table = {
	.status = find_status,
	.forward_state = find_forward_state,
	.back_state = find_back_state,
};


static struct gui_misc_table framebuffer_misc_table = {
	.schedule = framebuffer_schedule,

	.quit = gui_quit,
};

/**
 * Entry point from OS.
 *
 * /param argc The number of arguments in the string vector.
 * /param argv The argument string vector.
 * /return The return code to the OS
 */
int main(int argc, char **argv)
{
	char *options;
	char *messages;
	nsurl *url;
	nserror ret;
	nsfb_t *nsfb;
	struct tinysurf_table framebuffer_table = {
		.misc = &framebuffer_misc_table,
		.window = &framebuffer_window_table,
		.corewindow = framebuffer_core_window_table,
		.clipboard = framebuffer_clipboard_table,
		.fetch = framebuffer_fetch_table,
		.search = &framebuffer_search_table,
		.utf8 = framebuffer_utf8_table,
		.bitmap = framebuffer_bitmap_table,
		.layout = framebuffer_layout_table,
	};

	ret = tinysurf_register(&framebuffer_table);
	if (ret != NSERROR_OK) {
		die("TinySurf operation table failed registration");
	}

	respaths = fb_init_resource_path(TINYSURF_FB_RESPATH
					 ":" TINYSURF_FB_FONTPATH);

	/* initialise logging. Not fatal if it fails but not much we
	 * can do about it either.
	 */
	nslog_init(nslog_stream_configure, &argc, argv);

	/* user options setup */
	ret = nsoption_init(set_defaults, &nsoptions, &nsoptions_default);
	if (ret != NSERROR_OK) {
		die("Options failed to initialise");
	}
	options = filepath_find(respaths, "Choices");
	nsoption_read(options, nsoptions);
	free(options);
	nsoption_commandline(&argc, argv, nsoptions);

	/* message init */
	messages = filepath_find(respaths, "Messages");
	ret = messages_add_from_file(messages);
	free(messages);
	if (ret != NSERROR_OK) {
		fprintf(stderr, "Message translations failed to load\n");
	}

	/* common initialisation */
	ret = tinysurf_init(NULL);
	if (ret != NSERROR_OK) {
		die("TinySurf failed to initialise");
	}

	/* Override, since we have no support for non-core SELECT menu */
	nsoption_set_bool(core_select_menu, true);

	if (process_cmdline(argc, argv) != true)
		die("unable to process command line.\n");

	nsfb = framebuffer_initialise(fename, fewidth, feheight, febpp);
	if (nsfb == NULL)
		die("Unable to initialise framebuffer");

	framebuffer_set_cursor(&pointer_image);

	if (fb_font_init() == false)
		die("Unable to initialise the font system");

	fbtk_theme_init();
	fbtk = fbtk_init(nsfb);
	fbtk_set_handler(fbtk, FBTK_CBT_INPUT, global_key, NULL);

	fbtk_enable_oskb(fbtk);

	urldb_load_cookies(nsoption_charp(cookie_file));

	/* create an initial browser window */

	NSLOG(tinysurf, INFO, "calling browser_window_create");

	char *path = realpath(feurl, NULL);
	if (path != NULL)
		ret = tinysurf_path_to_nsurl(path, &url);
	else
		ret = search_web_omni(feurl, SEARCH_WEB_OMNI_NONE, &url);
	free(path);
	if (ret == NSERROR_OK) {
		ret = browser_window_create(
			BW_CREATE_HISTORY, url, NULL, NULL, NULL);
		nsurl_unref(url);
	}
	if (ret != NSERROR_OK) {
		fb_warn_user("Errorcode:", messages_get_errorcode(ret));
	} else {
		framebuffer_run();

		fb_local_history_destroy();
		while (window_list != NULL)
			browser_window_destroy(window_list->bw);
	}

	tinysurf_exit();

	if (fb_font_finalise() == false)
		NSLOG(tinysurf, INFO, "Font finalisation failed.");

	/* finalise options */
	nsoption_finalise(nsoptions, nsoptions_default);

	/* finalise logging */
	nslog_finalise();

	return 0;
}

void gui_resize(fbtk_widget_t *root, int width, int height)
{
	struct gui_window *gw;
	nsfb_t *nsfb = fbtk_get_nsfb(root);

	/* Enforce a minimum */
	if (width < 160)
		width = 160;
	if (height < 100)
		height = 100;

	if (framebuffer_resize(nsfb, width, height, febpp) == false) {
		return;
	}

	fbtk_set_pos_and_size(root, 0, 0, width, height);

	fewidth = width;
	feheight = height;

	fb_menu_hide();
	fb_local_history_hide();

	for (gw = window_list; gw != NULL; gw = gw->next) {
		layout_window(gw);
		fb_refresh_window(gw);
	}

	fbtk_request_redraw(root);
}


/*
 * Local Variables:
 * c-basic-offset:8
 * End:
 */
