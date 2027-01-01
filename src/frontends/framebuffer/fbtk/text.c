/*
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

#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <libnsfb.h>
#include <libnsfb_plot.h>
#include <libnsfb_event.h>

#include "utils/utf8.h"
#include "utils/utils.h"
#include "tinysurf/browser_window.h"
#include "tinysurf/clipboard.h"
#include "tinysurf/plotters.h"
#include "desktop/gui_internal.h"

#include "framebuffer/gui.h"
#include "framebuffer/fbtk.h"
#include "framebuffer/font.h"
#include "framebuffer/framebuffer.h"
#include "framebuffer/image_data.h"

#include "widget.h"

#define PADDING 5

static int text_destroy(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	free(widget->u.text.text);
	widget->u.text.text = NULL;
	return 0;
}

static int button_redraw(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	nsfb_t *nsfb = fbtk_get_nsfb(widget);
	colour bg = widget->hover ? fbtk_theme.hover : fbtk_theme.field;
	nsfb_bbox_t box;
	int width;

	fbtk_get_bbox(widget, &box);
	nsfb_claim(nsfb, &box);
	nsfb_plot_rectangle_fill(nsfb, &box, fbtk_theme.bg);
	fbtk_draw_box(nsfb, &box, 3, bg, fbtk_theme.border);
	width = fbtk_text_width(widget->u.text.text, widget->u.text.len);
	fbtk_draw_text(&box,
		       box.x0 + (widget->width - width) / 2,
		       widget->u.text.text,
		       widget->u.text.len,
		       fbtk_theme.fg,
		       bg);
	nsfb_update(nsfb, &box);
	return 0;
}

static int button_hover(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	widget->hover = cbi->type == FBTK_CBT_POINTERENTER;
	framebuffer_set_cursor(&pointer_image);
	fbtk_request_redraw(widget);
	return 0;
}

fbtk_widget_t *fbtk_create_text_button(fbtk_widget_t *parent,
				       const char *text,
				       fbtk_callback click,
				       void *pw)
{
	fbtk_widget_t *neww;

	neww = fbtk_widget_new(parent, FB_WIDGET_TYPE_TEXT, 0, 0, 0, 0);
	if (neww == NULL)
		return NULL;

	neww->mapped = true;
	fbtk_set_handler(neww, FBTK_CBT_REDRAW, button_redraw, NULL);
	fbtk_set_handler(neww, FBTK_CBT_DESTROY, text_destroy, NULL);
	fbtk_set_handler(neww, FBTK_CBT_CLICK, click, pw);
	fbtk_set_handler(neww, FBTK_CBT_POINTERENTER, button_hover, NULL);
	fbtk_set_handler(neww, FBTK_CBT_POINTERLEAVE, button_hover, NULL);
	fbtk_set_text(neww, text);
	return neww;
}

static bool shows_icon(const fbtk_widget_t *widget)
{
	return widget->u.text.icon != NULL &&
	       widget->height >= widget->u.text.icon->height + 2;
}

static int text_left(const fbtk_widget_t *widget)
{
	if (shows_icon(widget))
		return 2 * PADDING + widget->u.text.icon->width;
	return PADDING;
}

static int text_room(const fbtk_widget_t *widget)
{
	return max(widget->width - text_left(widget) - PADDING, 1);
}

static void show_caret(fbtk_widget_t *widget)
{
	const char *text = widget->u.text.text;
	int room = text_room(widget) - 1;
	int caret = fbtk_text_width(text, widget->u.text.idx);
	int width = fbtk_text_width(text, widget->u.text.len);

	if (caret - widget->u.text.scroll > room)
		widget->u.text.scroll = caret - room;
	if (caret < widget->u.text.scroll)
		widget->u.text.scroll = caret;
	widget->u.text.scroll = max(min(widget->u.text.scroll, width - room),
				    0);
	fbtk_request_redraw(widget);
}

static int entry_redraw(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	nsfb_t *nsfb = fbtk_get_nsfb(widget);
	const char *text = widget->u.text.text;
	bool focus = fbtk_has_focus(widget);
	colour selected = fbtk_mix(fbtk_theme.field, fbtk_theme.accent, 80);
	nsfb_bbox_t box, inner, r;
	int from = min(widget->u.text.idx, widget->u.text.anchor);
	int to = max(widget->u.text.idx, widget->u.text.anchor);
	int x;

	fbtk_get_bbox(widget, &box);
	nsfb_claim(nsfb, &box);
	nsfb_plot_rectangle_fill(nsfb, &box, fbtk_theme.bg);
	fbtk_draw_box(nsfb,
		      &box,
		      4,
		      fbtk_theme.field,
		      focus ? fbtk_theme.accent : fbtk_theme.border);

	if (shows_icon(widget))
		fbtk_draw_icon(nsfb,
			       widget->u.text.icon,
			       box.x0 + PADDING,
			       box.y0 + (widget->height -
					 widget->u.text.icon->height) /
						2,
			       fbtk_theme.field,
			       FBTK_ICON_TEXT,
			       true);

	inner.x0 = box.x0 + text_left(widget);
	inner.x1 = inner.x0 + text_room(widget);
	inner.y0 = box.y0 + 1;
	inner.y1 = box.y1 - 1;
	x = inner.x0 - widget->u.text.scroll;

	r = inner;
	if (inner.x0 < inner.x1 && inner.y0 < inner.y1 &&
	    nsfb_plot_set_clip(nsfb, &r)) {
		if (widget->u.text.len == 0 &&
		    widget->u.text.placeholder != NULL)
			fbtk_draw_label(
				&inner,
				widget->u.text.placeholder,
				fbtk_mix(fbtk_theme.field, fbtk_theme.fg, 50),
				fbtk_theme.field);

		if (focus && from != to) {
			r.x0 = x + fbtk_text_width(text, from);
			r.x1 = x + fbtk_text_width(text, to);
			r.y0 = inner.y0 + 2;
			r.y1 = inner.y1 - 2;
			nsfb_plot_rectangle_fill(nsfb, &r, selected);
		}

		fbtk_draw_text(&box,
			       x,
			       text,
			       widget->u.text.len,
			       widget->fg,
			       fbtk_theme.field);

		if (focus && from == to) {
			r.x0 = x + fbtk_text_width(text, widget->u.text.idx);
			r.x1 = r.x0 + 1;
			r.y0 = inner.y0 + 2;
			r.y1 = inner.y1 - 2;
			nsfb_plot_rectangle_fill(nsfb, &r, fbtk_theme.fg);
		}
	}

	nsfb_update(nsfb, &box);
	return 0;
}

static void entry_changed(fbtk_widget_t *widget)
{
	show_caret(widget);
	if (widget->u.text.changed != NULL)
		widget->u.text.changed(widget->u.text.pw, widget->u.text.text);
}

static bool entry_replace(fbtk_widget_t *widget, const char *new, int len)
{
	int from = min(widget->u.text.idx, widget->u.text.anchor);
	int to = max(widget->u.text.idx, widget->u.text.anchor);
	char *text = malloc(widget->u.text.len - (to - from) + len + 1);
	int used = from;
	int i;

	if (text == NULL)
		return false;

	memcpy(text, widget->u.text.text, from);
	for (i = 0; i < len; i++) {
		if ((unsigned char)new[i] >= ' ')
			text[used++] = new[i];
	}
	widget->u.text.idx = widget->u.text.anchor = used;
	memcpy(text + used,
	       widget->u.text.text + to,
	       widget->u.text.len - to + 1);
	widget->u.text.len = used + widget->u.text.len - to;
	free(widget->u.text.text);
	widget->u.text.text = text;
	entry_changed(widget);
	return true;
}

static void entry_copy(fbtk_widget_t *widget)
{
	int from = min(widget->u.text.idx, widget->u.text.anchor);
	int to = max(widget->u.text.idx, widget->u.text.anchor);

	if (from != to)
		guit->clipboard->set(
			widget->u.text.text + from, to - from, NULL, 0);
}

static void entry_paste(fbtk_widget_t *widget)
{
	char *text;
	size_t len;

	guit->clipboard->get(&text, &len);
	if (text != NULL)
		entry_replace(widget, text, len);
	free(text);
}

static int step(fbtk_widget_t *widget, int direction, bool word)
{
	const char *text = widget->u.text.text;
	int len = widget->u.text.len;
	int idx = widget->u.text.idx;
	bool seen = false;

	while (direction < 0 ? idx > 0 : idx < len) {
		int next = direction < 0 ? (int)utf8_prev(text, idx)
					 : (int)utf8_next(text, len, idx);
		unsigned char c = text[direction < 0 ? next : idx];
		bool letter = c >= 0x80 || isalnum(c);

		if (word && seen && !letter)
			break;
		seen |= letter;
		idx = next;
		if (!word)
			break;
	}
	return idx;
}

static void move_caret(fbtk_widget_t *widget, int idx)
{
	widget->u.text.idx = idx;
	if ((fbtk_modifiers() & FBTK_MOD_SHIFT) == 0)
		widget->u.text.anchor = idx;
	show_caret(widget);
}

static int entry_input(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	int mods = fbtk_modifiers();
	bool word = (mods & FBTK_MOD_CTRL) != 0;
	bool selection = widget->u.text.idx != widget->u.text.anchor;
	int key, ucs4, direction;
	char utf8[6];

	if (cbi->event->type != NSFB_EVENT_KEY_DOWN)
		return 0;

	widget->u.text.fresh = false;
	key = cbi->event->value.keycode;

	switch (key) {
	case NSFB_KEY_BACKSPACE:
	case NSFB_KEY_DELETE:
		direction = key == NSFB_KEY_DELETE ? 1 : -1;
		if (!selection)
			widget->u.text.idx = step(widget, direction, word);
		if (widget->u.text.idx != widget->u.text.anchor)
			entry_replace(widget, "", 0);
		return 1;

	case NSFB_KEY_RETURN:
		widget->u.text.enter(widget->u.text.pw, widget->u.text.text);
		return 1;

	case NSFB_KEY_LEFT:
	case NSFB_KEY_RIGHT:
		direction = key == NSFB_KEY_RIGHT ? 1 : -1;
		if (selection && (mods & FBTK_MOD_SHIFT) == 0) {
			int from = min(widget->u.text.idx,
				       widget->u.text.anchor);
			int to = max(widget->u.text.idx, widget->u.text.anchor);
			move_caret(widget, direction < 0 ? from : to);
		} else {
			move_caret(widget, step(widget, direction, word));
		}
		return 1;

	case NSFB_KEY_HOME:
		move_caret(widget, 0);
		return 1;

	case NSFB_KEY_END:
		move_caret(widget, widget->u.text.len);
		return 1;
	}

	if (key & NSFB_KEY_UNICODE) {
		ucs4 = key & ~NSFB_KEY_UNICODE;
	} else if (mods & FBTK_MOD_CTRL) {
		switch (key) {
		case NSFB_KEY_a:
			fbtk_select_all(widget);
			break;
		case NSFB_KEY_c:
			entry_copy(widget);
			break;
		case NSFB_KEY_x:
			entry_copy(widget);
			if (selection)
				entry_replace(widget, "", 0);
			break;
		case NSFB_KEY_v:
			entry_paste(widget);
			break;
		case NSFB_KEY_u:
			fbtk_select_all(widget);
			entry_replace(widget, "", 0);
			break;
		}
		return 1;
	} else if (mods & FBTK_MOD_ALT) {
		return 1;
	} else {
		ucs4 = fbtk_keycode_to_ucs4(key, mods);
	}

	if (ucs4 >= ' ')
		entry_replace(widget, utf8, utf8_from_ucs4(ucs4, utf8));
	return 1;
}

static int index_at(fbtk_widget_t *widget, int x)
{
	plot_font_style_t style;
	size_t idx = 0;
	int actual;

	x += widget->u.text.scroll - text_left(widget);
	if (x <= 0 || widget->u.text.len == 0)
		return 0;
	fbtk_font_style(&style, 0, 0);
	fb_font_position(&style,
			 widget->u.text.text,
			 widget->u.text.len,
			 x,
			 &idx,
			 &actual);
	return idx;
}

static int entry_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	if (cbi->event->value.keycode != NSFB_KEY_MOUSE_1)
		return 0;

	if (cbi->event->type == NSFB_EVENT_KEY_DOWN) {
		widget->u.text.dragging = fbtk_tgrab_pointer(widget);
		move_caret(widget, index_at(widget, cbi->x));
	} else if (widget->u.text.dragging) {
		widget->u.text.dragging = false;
		fbtk_tgrab_pointer(widget);
		if (widget->u.text.fresh)
			fbtk_select_all(widget);
	}
	return 1;
}

static int entry_move(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	int idx;

	if (!widget->u.text.dragging)
		return 0;

	idx = index_at(widget, cbi->x);
	if (idx != widget->u.text.idx) {
		widget->u.text.idx = idx;
		widget->u.text.fresh = false;
		show_caret(widget);
	}
	return 0;
}

static int entry_enter(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	framebuffer_set_cursor(&caret_image);
	return 0;
}

static int entry_strip_focus(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	widget->u.text.anchor = widget->u.text.idx;
	widget->u.text.scroll = 0;
	widget->u.text.fresh = false;
	fbtk_request_redraw(widget);
	return 0;
}

fbtk_widget_t *fbtk_create_entry(fbtk_widget_t *parent,
				 const char *placeholder,
				 fbtk_enter_t enter,
				 fbtk_enter_t changed,
				 void *pw)
{
	fbtk_widget_t *neww;

	neww = fbtk_widget_new(parent, FB_WIDGET_TYPE_ENTRY, 0, 0, 0, 0);
	if (neww == NULL)
		return NULL;

	neww->mapped = true;
	neww->fg = fbtk_theme.fg;
	neww->u.text.placeholder = placeholder;
	neww->u.text.enter = enter;
	neww->u.text.changed = changed;
	neww->u.text.pw = pw;
	fbtk_set_text(neww, "");

	fbtk_set_handler(neww, FBTK_CBT_REDRAW, entry_redraw, NULL);
	fbtk_set_handler(neww, FBTK_CBT_DESTROY, text_destroy, NULL);
	fbtk_set_handler(neww, FBTK_CBT_CLICK, entry_click, NULL);
	fbtk_set_handler(neww, FBTK_CBT_POINTERMOVE, entry_move, NULL);
	fbtk_set_handler(neww, FBTK_CBT_POINTERENTER, entry_enter, NULL);
	fbtk_set_handler(neww, FBTK_CBT_STRIP_FOCUS, entry_strip_focus, NULL);
	fbtk_set_handler(neww, FBTK_CBT_INPUT, entry_input, NULL);

	return neww;
}

/* exported function documented in fbtk.h */
void fbtk_set_text(fbtk_widget_t *widget, const char *text)
{
	char *copy;

	if (widget == NULL || (widget->u.text.text != NULL &&
			       strcmp(widget->u.text.text, text) == 0))
		return;

	copy = strdup(text);
	if (copy == NULL)
		return;

	free(widget->u.text.text);
	widget->u.text.text = copy;
	widget->u.text.len = strlen(copy);
	widget->u.text.idx = widget->u.text.anchor = widget->u.text.len;
	widget->u.text.scroll = 0;
	fbtk_request_redraw(widget);
}

const char *fbtk_get_text(fbtk_widget_t *widget)
{
	return widget->u.text.text;
}

void fbtk_select_all(fbtk_widget_t *widget)
{
	widget->u.text.anchor = 0;
	widget->u.text.idx = widget->u.text.len;
	widget->u.text.fresh = false;
	fbtk_request_redraw(widget);
}

void fbtk_set_entry_icon(fbtk_widget_t *widget, struct fbtk_bitmap *icon)
{
	if (widget == NULL || widget->u.text.icon == icon)
		return;
	widget->u.text.icon = icon;
	fbtk_request_redraw(widget);
}

void fbtk_set_entry_colour(fbtk_widget_t *widget, colour fg)
{
	if (widget->fg != fg) {
		widget->fg = fg;
		fbtk_request_redraw(widget);
	}
}
