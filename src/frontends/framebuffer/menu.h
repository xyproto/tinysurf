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

#ifndef TINYSURF_FB_MENU_H
#define TINYSURF_FB_MENU_H

#include <stdbool.h>

struct gui_window;

typedef void (*fb_menu_action)(struct gui_window *gw);

void fb_menu_begin(void);
void fb_menu_add(const char *message,
		 const char *shortcut,
		 fb_menu_action action,
		 bool enabled);
void fb_menu_separator(void);
void fb_menu_show(struct gui_window *gw, int x, int y);
void fb_menu_hide(void);
bool fb_menu_visible(void);
void fb_menu_key(int keycode);

#endif
