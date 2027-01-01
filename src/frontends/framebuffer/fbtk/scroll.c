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

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include <libnsfb.h>
#include <libnsfb_plot.h>
#include <libnsfb_event.h>

#include "utils/utils.h"
#include "tinysurf/browser_window.h"

#include "framebuffer/gui.h"
#include "framebuffer/fbtk.h"
#include "framebuffer/framebuffer.h"
#include "framebuffer/image_data.h"

#include "widget.h"

#define MIN_SLIDER 16

static bool vertical(const fbtk_widget_t *widget)
{
	return widget->type == FB_WIDGET_TYPE_VSCROLL;
}

static int span(const fbtk_widget_t *widget)
{
	return vertical(widget) ? widget->height : widget->width;
}

static int hidden_part(const fbtk_widget_t *widget)
{
	return widget->u.scroll.maximum - widget->u.scroll.minimum -
	       widget->u.scroll.thumb;
}

static int slider(const fbtk_widget_t *widget, int *pos)
{
	int64_t range = widget->u.scroll.maximum - widget->u.scroll.minimum;
	int length;

	*pos = 0;
	if (hidden_part(widget) <= 0 || span(widget) <= MIN_SLIDER)
		return 0;

	length = max(span(widget) * (int64_t)widget->u.scroll.thumb / range,
		     MIN_SLIDER);
	*pos = (int64_t)(span(widget) - length) *
	       (widget->u.scroll.position - widget->u.scroll.minimum) /
	       hidden_part(widget);
	*pos = min(max(*pos, 0), span(widget) - length);
	return length;
}

static int scroll_redraw(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	nsfb_t *nsfb = fbtk_get_nsfb(widget);
	nsfb_bbox_t box, bar;
	bool active = widget->hover || widget->u.scroll.dragging;
	colour c = fbtk_mix(fbtk_theme.bg, fbtk_theme.fg, active ? 60 : 38);
	int pos, length;

	fbtk_get_bbox(widget, &box);
	nsfb_claim(nsfb, &box);
	nsfb_plot_rectangle_fill(nsfb, &box, fbtk_theme.bg);

	length = slider(widget, &pos);
	if (length > 0) {
		bar = (nsfb_bbox_t){
			box.x0 + 1, box.y0 + 1, box.x1 - 1, box.y1 - 1};
		if (vertical(widget)) {
			bar.y0 = box.y0 + pos;
			bar.y1 = bar.y0 + length;
		} else {
			bar.x0 = box.x0 + pos;
			bar.x1 = bar.x0 + length;
		}
		fbtk_draw_box(nsfb, &bar, 3, c, c);
	}

	nsfb_update(nsfb, &box);
	return 0;
}

static int scroll_to(fbtk_widget_t *widget, int64_t position)
{
	position = min(position,
		       (int64_t)widget->u.scroll.maximum -
			       widget->u.scroll.thumb);
	position = max(position, widget->u.scroll.minimum);

	if (position == widget->u.scroll.position)
		return 0;

	return fbtk_post_callback(widget,
				  vertical(widget) ? FBTK_CBT_SCROLLY
						   : FBTK_CBT_SCROLLX,
				  (int)position);
}

static int scroll_move(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	int pos, length;
	int moved;

	if (!widget->u.scroll.dragging)
		return 0;

	length = slider(widget, &pos);
	if (length == 0 || length >= span(widget))
		return 0;

	moved = (vertical(widget) ? cbi->y : cbi->x) - widget->u.scroll.drag;
	return scroll_to(
		widget,
		widget->u.scroll.minimum +
			(int64_t)(widget->u.scroll.drag_position + moved) *
				hidden_part(widget) / (span(widget) - length));
}

static int scroll_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	int at = vertical(widget) ? cbi->y : cbi->x;
	int position = widget->u.scroll.position;
	int pos, length;

	if (cbi->event->type != NSFB_EVENT_KEY_DOWN) {
		if (widget->u.scroll.dragging) {
			widget->u.scroll.dragging = false;
			fbtk_tgrab_pointer(widget);
			fbtk_request_redraw(widget);
		}
		return 0;
	}

	switch (cbi->event->value.keycode) {
	case NSFB_KEY_MOUSE_4:
		return scroll_to(widget, position - widget->u.scroll.page);

	case NSFB_KEY_MOUSE_5:
		return scroll_to(widget, position + widget->u.scroll.page);

	case NSFB_KEY_MOUSE_1:
		length = slider(widget, &pos);
		if (length == 0)
			break;
		if (at < pos)
			return scroll_to(widget,
					 position - widget->u.scroll.thumb);
		if (at >= pos + length)
			return scroll_to(widget,
					 position + widget->u.scroll.thumb);
		if (fbtk_tgrab_pointer(widget)) {
			widget->u.scroll.dragging = true;
			widget->u.scroll.drag = at;
			widget->u.scroll.drag_position = pos;
		}
		break;

	default:
		break;
	}
	return 0;
}

static int scroll_hover(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	widget->hover = cbi->type == FBTK_CBT_POINTERENTER;
	framebuffer_set_cursor(&pointer_image);
	fbtk_request_redraw(widget);
	return 0;
}

fbtk_widget_t *fbtk_create_scroll(fbtk_widget_t *parent,
				  bool is_vertical,
				  fbtk_callback callback,
				  void *context)
{
	fbtk_widget_t *neww;

	neww = fbtk_widget_new(parent,
			       is_vertical ? FB_WIDGET_TYPE_VSCROLL
					   : FB_WIDGET_TYPE_HSCROLL,
			       0,
			       0,
			       0,
			       0);
	if (neww == NULL)
		return NULL;

	neww->mapped = true;
	fbtk_set_handler(neww, FBTK_CBT_REDRAW, scroll_redraw, NULL);
	fbtk_set_handler(neww, FBTK_CBT_CLICK, scroll_click, NULL);
	fbtk_set_handler(neww, FBTK_CBT_POINTERMOVE, scroll_move, NULL);
	fbtk_set_handler(neww, FBTK_CBT_POINTERENTER, scroll_hover, NULL);
	fbtk_set_handler(neww, FBTK_CBT_POINTERLEAVE, scroll_hover, NULL);
	fbtk_set_handler(neww,
			 is_vertical ? FBTK_CBT_SCROLLY : FBTK_CBT_SCROLLX,
			 callback,
			 context);
	return neww;
}

/* exported function documented in fbtk.h */
bool fbtk_set_scroll_parameters(fbtk_widget_t *widget,
				int minimum,
				int maximum,
				int thumb,
				int page)
{
	if (widget == NULL)
		return false;

	if (widget->u.scroll.minimum == minimum &&
	    widget->u.scroll.maximum == maximum &&
	    widget->u.scroll.thumb == thumb && widget->u.scroll.page == page)
		return true;

	widget->u.scroll.minimum = minimum;
	widget->u.scroll.maximum = maximum;
	widget->u.scroll.thumb = thumb;
	widget->u.scroll.page = page;
	widget->u.scroll.position = max(min(widget->u.scroll.position, maximum),
					minimum);

	fbtk_request_redraw(widget);
	return true;
}

/* exported function documented in fbtk.h */
bool fbtk_set_scroll_position(fbtk_widget_t *widget, int position)
{
	if (widget == NULL || position < widget->u.scroll.minimum ||
	    position > widget->u.scroll.maximum)
		return false;

	if (widget->u.scroll.position != position) {
		widget->u.scroll.position = position;
		fbtk_request_redraw(widget);
	}
	return true;
}
