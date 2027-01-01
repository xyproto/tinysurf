/*
 * Copyright 2017 Vincent Sanders <vince@netsurf-browser.org>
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

/**
 * \file
 * framebuffer generic core window interface.
 *
 * Provides interface for core renderers to the framebufefr toolkit
 * drawable area.
 *
 * This module is an object that must be encapsulated. Client users
 * should embed a struct fb_corewindow at the beginning of their
 * context for this display surface, fill in relevant data and then
 * call fb_corewindow_init()
 *
 * The fb core window structure requires the callback for draw, key and
 * mouse operations.
 */

#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <limits.h>

#include <libnsfb.h>
#include <libnsfb_plot.h>
#include <libnsfb_event.h>

#include "utils/log.h"
#include "utils/utils.h"
#include "utils/messages.h"
#include "utils/utf8.h"
#include "utils/nsoption.h"
#include "tinysurf/keypress.h"
#include "tinysurf/mouse.h"
#include "tinysurf/plot_style.h"

#include "framebuffer/gui.h"
#include "framebuffer/fbtk.h"
#include "framebuffer/corewindow.h"


/* toolkit event handlers that do generic things and call internal callbacks */


static void scroll_to(struct fb_corewindow *fb_cw, int x, int y)
{
	x = max(min(x, fb_cw->width - fbtk_get_width(fb_cw->drawable)), 0);
	y = max(min(y, fb_cw->height - fbtk_get_height(fb_cw->drawable)), 0);

	if (x == fb_cw->scrollx && y == fb_cw->scrolly)
		return;

	fb_cw->scrollx = x;
	fb_cw->scrolly = y;
	fbtk_set_scroll_position(fb_cw->hscroll, x);
	fbtk_set_scroll_position(fb_cw->vscroll, y);
	fbtk_request_redraw(fb_cw->drawable);
}

static int fb_cw_scroll_event(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct fb_corewindow *fb_cw = cbi->context;

	if (cbi->type == FBTK_CBT_SCROLLY)
		scroll_to(fb_cw, fb_cw->scrollx, cbi->y);
	else
		scroll_to(fb_cw, cbi->x, fb_cw->scrolly);
	return 0;
}

static int
fb_cw_mouse_press_event(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct fb_corewindow *fb_cw = cbi->context;
	browser_mouse_state state = BROWSER_MOUSE_PRESS_1;

	switch (cbi->event->value.keycode) {
	case NSFB_KEY_MOUSE_4:
		scroll_to(fb_cw, fb_cw->scrollx, fb_cw->scrolly - 60);
		return 1;
	case NSFB_KEY_MOUSE_5:
		scroll_to(fb_cw, fb_cw->scrollx, fb_cw->scrolly + 60);
		return 1;
	case NSFB_KEY_MOUSE_2:
		state = BROWSER_MOUSE_PRESS_2;
		break;
	default:
		break;
	}

	if (cbi->event->type == NSFB_EVENT_KEY_UP)
		fb_cw->mouse(fb_cw,
			     state,
			     cbi->x + fb_cw->scrollx,
			     cbi->y + fb_cw->scrolly);
	return 1;
}

static int fb_cw_draw_event(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	struct fb_corewindow *fb_cw = cbi->context;
	nsfb_bbox_t rbox;
	struct rect clip;

	fbtk_get_bbox(widget, &rbox);
	nsfb_claim(fbtk_get_nsfb(widget), &rbox);

	clip.x0 = fb_cw->scrollx;
	clip.y0 = fb_cw->scrolly;
	clip.x1 = fbtk_get_width(widget) + fb_cw->scrollx;
	clip.y1 = fbtk_get_height(widget) + fb_cw->scrolly;

	fb_cw->draw(fb_cw, &clip);

	nsfb_update(fbtk_get_nsfb(widget), &rbox);

	return 0;
}

static nserror fb_cw_invalidate(struct core_window *cw, const struct rect *r)
{
	fbtk_request_redraw(((struct fb_corewindow *)cw)->drawable);
	return NSERROR_OK;
}

static nserror fb_cw_update_size(struct core_window *cw, int width, int height)
{
	struct fb_corewindow *fb_cw = (struct fb_corewindow *)cw;

	fb_cw->width = width;
	fb_cw->height = height;
	fbtk_set_scroll_parameters(
		fb_cw->hscroll, 0, width, fbtk_get_width(fb_cw->drawable), 60);
	fbtk_set_scroll_parameters(fb_cw->vscroll,
				   0,
				   height,
				   fbtk_get_height(fb_cw->drawable),
				   60);
	return NSERROR_OK;
}

static nserror fb_cw_set_scroll(struct core_window *cw, int x, int y)
{
	scroll_to((struct fb_corewindow *)cw, x, y);
	return NSERROR_OK;
}

static nserror fb_cw_get_scroll(const struct core_window *cw, int *x, int *y)
{
	const struct fb_corewindow *fb_cw = (const struct fb_corewindow *)cw;

	*x = fb_cw->scrollx;
	*y = fb_cw->scrolly;
	return NSERROR_OK;
}


static nserror fb_cw_get_window_dimensions(const struct core_window *cw,
					   int *width,
					   int *height)
{
	struct fb_corewindow *fb_cw = (struct fb_corewindow *)cw;

	*width = fbtk_get_width(fb_cw->drawable);
	*height = fbtk_get_height(fb_cw->drawable);
	return NSERROR_OK;
}


static nserror
fb_cw_drag_status(struct core_window *cw, core_window_drag_status ds)
{
	struct fb_corewindow *fb_cw = (struct fb_corewindow *)cw;
	fb_cw->drag_status = ds;

	return NSERROR_OK;
}


struct core_window_table fb_cw_cb_table = {
	.invalidate = fb_cw_invalidate,
	.set_extent = fb_cw_update_size,
	.set_scroll = fb_cw_set_scroll,
	.get_scroll = fb_cw_get_scroll,
	.get_dimensions = fb_cw_get_window_dimensions,
	.drag_status = fb_cw_drag_status};

struct core_window_table *framebuffer_core_window_table = &fb_cw_cb_table;

/* exported function documented fb/corewindow.h */
nserror fb_corewindow_init(fbtk_widget_t *parent, struct fb_corewindow *fb_cw)
{
	fb_cw->drag_status = CORE_WINDOW_DRAG_NONE;
	fb_cw->wnd = fbtk_create_window(parent, 0, 0, 0, 0, fbtk_theme.bg);
	fb_cw->drawable = fbtk_create_user(fb_cw->wnd, 0, 0, 0, 0, fb_cw);
	fb_cw->hscroll = fbtk_create_scroll(
		fb_cw->wnd, false, fb_cw_scroll_event, fb_cw);
	fb_cw->vscroll = fbtk_create_scroll(
		fb_cw->wnd, true, fb_cw_scroll_event, fb_cw);

	fbtk_set_handler(
		fb_cw->drawable, FBTK_CBT_REDRAW, fb_cw_draw_event, fb_cw);
	fbtk_set_handler(fb_cw->drawable,
			 FBTK_CBT_CLICK,
			 fb_cw_mouse_press_event,
			 fb_cw);
	return NSERROR_OK;
}

void fb_corewindow_show(struct fb_corewindow *fb_cw,
			int y,
			int content_width,
			int content_height)
{
	int size = nsoption_int(fb_furniture_size);
	int width, height;

	fbtk_set_pos_and_size(fb_cw->wnd, 0, y, 0, 0);
	width = max(fbtk_get_width(fb_cw->wnd) - size, 1);
	height = max(fbtk_get_height(fb_cw->wnd) - size, 1);
	fbtk_set_pos_and_size(fb_cw->drawable, 0, 0, width, height);
	fbtk_set_pos_and_size(fb_cw->hscroll, 0, height, width, size);
	fbtk_set_pos_and_size(fb_cw->vscroll, width, 0, size, height);
	fb_cw_update_size((struct core_window *)fb_cw,
			  content_width,
			  content_height);
	scroll_to(fb_cw, fb_cw->scrollx, fb_cw->scrolly);
	fbtk_set_zorder(fb_cw->wnd, INT_MIN);
	fbtk_set_mapping(fb_cw->wnd, true);
}

bool fb_corewindow_key(struct fb_corewindow *fb_cw, int keycode)
{
	static const struct {
		int keycode;
		uint32_t nskey;
	} keys[] = {
		{NSFB_KEY_LEFT, NS_KEY_LEFT},
		{NSFB_KEY_RIGHT, NS_KEY_RIGHT},
		{NSFB_KEY_UP, NS_KEY_UP},
		{NSFB_KEY_DOWN, NS_KEY_DOWN},
		{NSFB_KEY_RETURN, NS_KEY_CR},
	};
	size_t i;

	for (i = 0; i < NOF_ELEMENTS(keys); i++) {
		if (keys[i].keycode == keycode)
			return fb_cw->key(fb_cw, keys[i].nskey) == NSERROR_OK;
	}
	return false;
}

/* exported interface documented in fb/corewindow.h */
nserror fb_corewindow_fini(struct fb_corewindow *fb_cw)
{
	return NSERROR_OK;
}
