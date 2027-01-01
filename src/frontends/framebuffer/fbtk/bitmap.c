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

static int button_redraw(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	const struct fbtk_bitmap *image = widget->u.bitmap.bitmap;
	nsfb_t *nsfb = fbtk_get_nsfb(widget);
	colour bg = fbtk_theme.bg;
	nsfb_bbox_t box, r;
	int i;

	fbtk_get_bbox(widget, &box);
	nsfb_claim(nsfb, &box);
	nsfb_plot_rectangle_fill(nsfb, &box, bg);

	if (widget->hover && widget->u.bitmap.enabled) {
		bg = fbtk_theme.hover;
		r = (nsfb_bbox_t){
			box.x0 + 1, box.y0 + 1, box.x1 - 1, box.y1 - 1};
		fbtk_draw_box(nsfb, &r, 4, bg, bg);
	}

	if (image != NULL) {
		fbtk_draw_icon(nsfb,
			       image,
			       box.x0 + (widget->width - image->width) / 2,
			       box.y0 + (widget->height - image->height) / 2,
			       bg,
			       image == &icon_history ? FBTK_ICON_COLOUR
						      : FBTK_ICON_TEXT,
			       widget->u.bitmap.enabled);
	} else {
		int x = box.x0 + widget->width / 2;
		int y = box.y0 + widget->height / 2;

		for (i = -4; i <= 4; i += 4) {
			r = (nsfb_bbox_t){x - 6, y + i - 1, x + 6, y + i + 1};
			nsfb_plot_rectangle_fill(nsfb, &r, fbtk_theme.fg);
		}
	}

	nsfb_update(nsfb, &box);
	return 0;
}

static int button_hover(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	widget->hover = cbi->type == FBTK_CBT_POINTERENTER;
	framebuffer_set_cursor(&pointer_image);
	if (widget->u.bitmap.enabled)
		fbtk_request_redraw(widget);
	return 0;
}

static int button_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	if (!widget->u.bitmap.enabled ||
	    cbi->event->type != NSFB_EVENT_KEY_UP ||
	    cbi->event->value.keycode != NSFB_KEY_MOUSE_1)
		return 0;
	return widget->u.bitmap.click(widget, cbi);
}

void fbtk_set_button(fbtk_widget_t *widget,
		     struct fbtk_bitmap *image,
		     bool enabled)
{
	if (widget == NULL || (widget->u.bitmap.bitmap == image &&
			       widget->u.bitmap.enabled == enabled))
		return;
	widget->u.bitmap.bitmap = image;
	widget->u.bitmap.enabled = enabled;
	fbtk_request_redraw(widget);
}

fbtk_widget_t *fbtk_create_button(fbtk_widget_t *parent,
				  struct fbtk_bitmap *image,
				  fbtk_callback click,
				  void *pw)
{
	fbtk_widget_t *neww;

	neww = fbtk_widget_new(parent, FB_WIDGET_TYPE_BITMAP, 0, 0, 0, 0);
	if (neww == NULL)
		return NULL;

	neww->mapped = true;
	neww->u.bitmap.bitmap = image;
	neww->u.bitmap.enabled = true;
	neww->u.bitmap.click = click;

	fbtk_set_handler(neww, FBTK_CBT_REDRAW, button_redraw, NULL);
	fbtk_set_handler(neww, FBTK_CBT_CLICK, button_click, pw);
	fbtk_set_handler(neww, FBTK_CBT_POINTERENTER, button_hover, NULL);
	fbtk_set_handler(neww, FBTK_CBT_POINTERLEAVE, button_hover, NULL);

	return neww;
}
