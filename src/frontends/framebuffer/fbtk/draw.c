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
#include <string.h>

#include <libnsfb.h>
#include <libnsfb_plot.h>

#include "utils/nsoption.h"
#include "utils/utf8.h"
#include "utils/utils.h"
#include "tinysurf/browser_window.h"
#include "tinysurf/plotters.h"

#include "framebuffer/gui.h"
#include "framebuffer/fbtk.h"
#include "framebuffer/font.h"
#include "framebuffer/framebuffer.h"

#include "widget.h"

#define OPAQUE 0xFF000000
#define ELLIPSIS "\xe2\x80\xa6"

struct fbtk_theme fbtk_theme;

colour fbtk_mix(colour a, colour b, int percent)
{
	colour c = OPAQUE;
	int shift;

	for (shift = 0; shift < 24; shift += 8) {
		int x = (a >> shift) & 0xff;
		int y = (b >> shift) & 0xff;
		c |= (colour)(x + (y - x) * percent / 100) << shift;
	}
	return c;
}

void fbtk_theme_init(void)
{
	struct fbtk_theme *t = &fbtk_theme;
	int size = nsoption_int(fb_toolbar_size) / 2;

	t->bg = nsoption_colour(fb_colour_background) | OPAQUE;
	t->fg = nsoption_colour(fb_colour_text) | OPAQUE;
	t->field = nsoption_colour(fb_colour_field) | OPAQUE;
	t->accent = nsoption_colour(fb_colour_accent) | OPAQUE;
	t->border = fbtk_mix(t->bg, t->fg, 25);
	t->hover = fbtk_mix(t->bg, t->fg, 15);
	t->font_size = min(max(size, 10), 14);
}

static void fill(nsfb_t *nsfb, int x0, int y0, int x1, int y1, colour c)
{
	nsfb_bbox_t r = {x0, y0, x1, y1};

	if (x0 < x1 && y0 < y1)
		nsfb_plot_rectangle_fill(nsfb, &r, c);
}

static int coverage(int x, int y, int radius, int size)
{
	int hits = 0;
	int i;

	for (i = 0; i < 16; i++) {
		int dx = 8 * (size - x) - 2 * (i % 4) - 1;
		int dy = 8 * (size - y) - 2 * (i / 4) - 1;
		if (dx * dx + dy * dy <= 64 * radius * radius)
			hits++;
	}
	return hits;
}

void fbtk_draw_box(nsfb_t *nsfb,
		   const bbox_t *box,
		   int radius,
		   colour inside,
		   colour border)
{
	int x0 = box->x0, y0 = box->y0, x1 = box->x1, y1 = box->y1;
	int x, y;

	radius = min(radius, min(x1 - x0, y1 - y0) / 2);
	if (radius < 0)
		return;

	fill(nsfb, x0 + 1, y0 + radius, x1 - 1, y1 - radius, inside);
	fill(nsfb, x0 + radius, y0 + 1, x1 - radius, y0 + radius, inside);
	fill(nsfb, x0 + radius, y1 - radius, x1 - radius, y1 - 1, inside);
	fill(nsfb, x0 + radius, y0, x1 - radius, y0 + 1, border);
	fill(nsfb, x0 + radius, y1 - 1, x1 - radius, y1, border);
	fill(nsfb, x0, y0 + radius, x0 + 1, y1 - radius, border);
	fill(nsfb, x1 - 1, y0 + radius, x1, y1 - radius, border);

	for (y = 0; y < radius; y++) {
		for (x = 0; x < radius; x++) {
			int outer = coverage(x, y, radius, radius);
			int inner = coverage(x, y, radius - 1, radius);
			colour c;

			if (outer == 0)
				continue;
			c = fbtk_mix(border, inside, inner * 100 / outer);
			if (outer < 16)
				c = (c & ~OPAQUE) | (colour)outer << 28;
			nsfb_plot_point(nsfb, x0 + x, y0 + y, c);
			nsfb_plot_point(nsfb, x1 - 1 - x, y0 + y, c);
			nsfb_plot_point(nsfb, x0 + x, y1 - 1 - y, c);
			nsfb_plot_point(nsfb, x1 - 1 - x, y1 - 1 - y, c);
		}
	}
}

void fbtk_draw_icon(nsfb_t *nsfb,
		    const struct fbtk_bitmap *image,
		    int x,
		    int y,
		    colour bg,
		    fbtk_icon_style style,
		    bool enabled)
{
	int px, py;

	for (py = 0; py < image->height; py++) {
		for (px = 0; px < image->width; px++) {
			const uint8_t *p = image->pixdata +
					   (py * image->width + px) * 4;
			colour c = p[0] | p[1] << 8 | (colour)p[2] << 16;

			if (p[3] == 0)
				continue;
			if (style == FBTK_ICON_TEXT && p[0] == p[1] &&
			    p[1] == p[2])
				c = fbtk_mix(fbtk_theme.fg,
					     bg,
					     p[0] * 100 / 255);
			if (!enabled)
				c = fbtk_mix(bg, c, 35);
			c = (c & ~OPAQUE) | (colour)p[3] << 24;
			nsfb_plot_point(nsfb, x + px, y + py, c);
		}
	}
}

void fbtk_font_style(plot_font_style_t *style, colour fg, colour bg)
{
	style->families = NULL;
	style->family = PLOT_FONT_FAMILY_SANS_SERIF;
	style->size = fbtk_theme.font_size * PLOT_STYLE_SCALE * 72 / FBTK_DPI;
	style->weight = 400;
	style->flags = FONTF_NONE;
	style->background = bg;
	style->foreground = fg;
}

int fbtk_text_width(const char *text, size_t len)
{
	plot_font_style_t style;
	int width = 0;

	fbtk_font_style(&style, 0, 0);
	fb_font_width(&style, text, len, &width);
	return width;
}

void fbtk_draw_text(const bbox_t *box,
		    int x,
		    const char *text,
		    size_t len,
		    colour fg,
		    colour bg)
{
	struct redraw_context ctx = {.interactive = true,
				     .background_images = true,
				     .plot = &fb_plotters};
	plot_font_style_t style;
	int cap = (fbtk_theme.font_size * 3 + 2) / 4;

	fbtk_font_style(&style, fg, bg);
	ctx.plot->text(&ctx,
		       &style,
		       x,
		       box->y0 + (box->y1 - box->y0 + cap) / 2,
		       text,
		       len);
}

int fbtk_draw_label(const bbox_t *box, const char *text, colour fg, colour bg)
{
	size_t len = strlen(text);
	int room = box->x1 - box->x0;
	int width = fbtk_text_width(text, len);
	int dots = 0;

	if (width > room) {
		if (room > fbtk_theme.font_size * 5)
			dots = fbtk_text_width(ELLIPSIS, strlen(ELLIPSIS));
		while (len > 0 && width + dots > room) {
			len = utf8_prev(text, len);
			width = fbtk_text_width(text, len);
		}
		if (dots > 0)
			fbtk_draw_text(box,
				       box->x0 + width,
				       ELLIPSIS,
				       strlen(ELLIPSIS),
				       fg,
				       bg);
		width += dots;
	}
	fbtk_draw_text(box, box->x0, text, len, fg, bg);
	return width;
}
