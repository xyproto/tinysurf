/*
 * Copyright 2012 Michael Drake <tlsa@netsurf-browser.org>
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

/** \file
 * nsfb internal clipboard handling
 */

#include <SDL3/SDL.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#include "tinysurf/browser_window.h"
#include "tinysurf/clipboard.h"

#include "framebuffer/gui.h"
#include "framebuffer/clipboard.h"


/**
 * Core asks front end for clipboard contents.
 *
 * \param  buffer  UTF-8 text, allocated by front end, ownership yeilded to core
 * \param  length  Byte length of UTF-8 text in buffer
 */
static void gui_get_clipboard(char **buffer, size_t *length)
{
	char *text = SDL_GetClipboardText();

	*buffer = NULL;
	*length = 0;

	if (text != NULL && *text != '\0') {
		*buffer = strdup(text);
		if (*buffer != NULL)
			*length = strlen(text);
	}
	SDL_free(text);
}


/**
 * Core tells front end to put given text in clipboard
 *
 * \param  buffer    UTF-8 text, owned by core
 * \param  length    Byte length of UTF-8 text in buffer
 * \param  styles    Array of styles given to text runs, owned by core, or NULL
 * \param  n_styles  Number of text run styles in array
 */
static void gui_set_clipboard(const char *buffer,
			      size_t length,
			      nsclipboard_styles styles[],
			      int n_styles)
{
	char *text = strndup(buffer, length);

	if (text != NULL)
		SDL_SetClipboardText(text);
	free(text);
}

static struct gui_clipboard_table clipboard_table = {
	.get = gui_get_clipboard,
	.set = gui_set_clipboard,
};

struct gui_clipboard_table *framebuffer_clipboard_table = &clipboard_table;
