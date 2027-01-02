/*
 * Copyright 2011 Daniel Silverstone <dsilvers@digital-scurf.org>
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
 * headless implementation of font layout.
 */

#include <stddef.h>

#include "utils/utf8.h"
#include "tinysurf/plot_style.h"
#include "tinysurf/layout.h"

#include "headless/layout.h"

static nserror nsfont_width(const plot_font_style_t *fstyle,
			    const char *string,
			    size_t length,
			    int *width)
{
	*width = (fstyle->size * utf8_bounded_length(string, length)) /
		 PLOT_STYLE_SCALE;
	return NSERROR_OK;
}

static size_t nsfont_fit(const plot_font_style_t *fstyle,
			 const char *string,
			 size_t length,
			 int x)
{
	size_t offset = 0;
	int chars = 0;

	while (offset < length) {
		size_t next = utf8_next(string, length, offset);

		chars++;
		if ((fstyle->size * chars) / PLOT_STYLE_SCALE > x) {
			break;
		}
		offset = next;
	}
	return offset;
}

/**
 * Find the position in a string where an x coordinate falls.
 *
 * \param  fstyle       style for this text
 * \param  string       UTF-8 string to measure
 * \param  length       length of string
 * \param  x            x coordinate to search for
 * \param  char_offset  updated to offset in string of actual_x, [0..length]
 * \param  actual_x     updated to x coordinate of character closest to x
 * \return  true on success, false on error and error reported
 */

static nserror nsfont_position_in_string(const plot_font_style_t *fstyle,
					 const char *string,
					 size_t length,
					 int x,
					 size_t *char_offset,
					 int *actual_x)
{
	*char_offset = nsfont_fit(fstyle, string, length, x);
	return nsfont_width(fstyle, string, *char_offset, actual_x);
}


/**
 * Find where to split a string to make it fit a width.
 *
 * \param  fstyle       style for this text
 * \param  string       UTF-8 string to measure
 * \param  length       length of string, in bytes
 * \param  x            width available
 * \param  char_offset  updated to offset in string of actual_x, [1..length]
 * \param  actual_x     updated to x coordinate of character closest to x
 * \return  true on success, false on error and error reported
 *
 * On exit, char_offset indicates first character after split point.
 *
 * Note: char_offset of 0 should never be returned.
 *
 *   Returns:
 *     char_offset giving split point closest to x, where actual_x <= x
 *   else
 *     char_offset giving split point closest to x, where actual_x > x
 *
 * Returning char_offset == length means no split possible
 */

static nserror nsfont_split(const plot_font_style_t *fstyle,
			    const char *string,
			    size_t length,
			    int x,
			    size_t *char_offset,
			    int *actual_x)
{
	size_t fit = nsfont_fit(fstyle, string, length, x);
	size_t split = fit;

	if (fit < length) {
		while (split > 0 && string[split] != ' ') {
			split--;
		}
		if (split == 0) {
			split = fit;
			while (split < length && string[split] != ' ') {
				split++;
			}
		}
	}
	*char_offset = split;
	return nsfont_width(fstyle, string, split, actual_x);
}

static struct gui_layout_table layout_table = {
	.width = nsfont_width,
	.position = nsfont_position_in_string,
	.split = nsfont_split,
};

struct gui_layout_table *headless_layout_table = &layout_table;
