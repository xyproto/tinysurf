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

#include <limits.h>
#include <stdbool.h>
#include <string.h>

#include <libnsfb.h>
#include <libnsfb_plot.h>
#include <libnsfb_event.h>

#include "utils/messages.h"
#include "utils/utils.h"
#include "tinysurf/browser_window.h"

#include "framebuffer/gui.h"
#include "framebuffer/fbtk.h"
#include "framebuffer/menu.h"

#define MAX_ITEMS 16
#define MARGIN 10
#define GAP 5

static struct item {
	char label[64];
	const char *shortcut;
	fb_menu_action action;
	bool enabled;
	int y;
	int height;
} items[MAX_ITEMS];

static int count;
static int selected;
static struct fbtk_widget_s *menu;
static struct gui_window *owner;
static nsfb_bbox_t area;

void fb_menu_begin(void)
{
	fb_menu_hide();
	count = 0;
}

void fb_menu_add(const char *message,
		 const char *shortcut,
		 fb_menu_action action,
		 bool enabled)
{
	struct item *item = &items[count];
	const char *text = messages_get(message);
	size_t used = 0;

	if (count == MAX_ITEMS)
		return;

	for (; *text != '\0' && used < sizeof(item->label) - 1; text++) {
		if (*text != '_')
			item->label[used++] = *text;
	}
	item->label[used] = '\0';
	item->shortcut = shortcut;
	item->action = action;
	item->enabled = enabled;
	count++;
}

void fb_menu_separator(void)
{
	if (count == 0 || count == MAX_ITEMS || items[count - 1].action == NULL)
		return;
	memset(&items[count], 0, sizeof(items[count]));
	count++;
}

static int item_at(int x, int y)
{
	int i;

	if (x < area.x0 || x >= area.x1)
		return -1;
	for (i = 0; i < count; i++) {
		if (items[i].enabled && y >= area.y0 + items[i].y &&
		    y < area.y0 + items[i].y + items[i].height)
			return i;
	}
	return -1;
}

static int menu_redraw(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	nsfb_t *nsfb = fbtk_get_nsfb(widget);
	int x = fbtk_get_absx(widget);
	int y = fbtk_get_absy(widget);
	nsfb_bbox_t box = {area.x0 + x, area.y0 + y, area.x1 + x, area.y1 + y};
	colour dim = fbtk_mix(fbtk_theme.bg, fbtk_theme.fg, 45);
	int i;

	nsfb_claim(nsfb, &box);
	fbtk_draw_box(nsfb, &box, 0, fbtk_theme.bg, fbtk_theme.border);

	for (i = 0; i < count; i++) {
		struct item *item = &items[i];
		colour bg = i == selected ? fbtk_theme.hover : fbtk_theme.bg;
		nsfb_bbox_t r = {box.x0 + 2,
				 box.y0 + item->y,
				 box.x1 - 2,
				 box.y0 + item->y + item->height};

		if (item->action == NULL) {
			r.y0 += item->height / 2;
			r.y1 = r.y0 + 1;
			nsfb_plot_rectangle_fill(nsfb, &r, fbtk_theme.border);
			continue;
		}
		nsfb_plot_rectangle_fill(nsfb, &r, bg);
		r.x0 += MARGIN - 2;
		r.x1 -= MARGIN - 2;
		fbtk_draw_label(&r,
				item->label,
				item->enabled ? fbtk_theme.fg : dim,
				bg);
		if (item->shortcut != NULL) {
			size_t len = strlen(item->shortcut);
			fbtk_draw_text(&r,
				       r.x1 - fbtk_text_width(item->shortcut,
							      len),
				       item->shortcut,
				       len,
				       dim,
				       bg);
		}
	}

	nsfb_update(nsfb, &box);
	return 0;
}

static void menu_select(int i)
{
	if (i != selected) {
		selected = i;
		fbtk_request_redraw(menu);
	}
}

static void menu_activate(int i)
{
	struct gui_window *gw = owner;
	fb_menu_action action = i < 0 ? NULL : items[i].action;

	fb_menu_hide();
	if (action != NULL)
		action(gw);
}

static int menu_move(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	menu_select(item_at(cbi->x, cbi->y));
	return 0;
}

static int menu_click(fbtk_widget_t *widget, fbtk_callback_info *cbi)
{
	int key = cbi->event->value.keycode;
	int i = item_at(cbi->x, cbi->y);
	bool inside = cbi->x >= area.x0 && cbi->x < area.x1 &&
		      cbi->y >= area.y0 && cbi->y < area.y1;

	if (cbi->event->type != NSFB_EVENT_KEY_UP)
		return 0;
	if (key == NSFB_KEY_MOUSE_1 && (i >= 0 || !inside))
		menu_activate(i);
	else if (key == NSFB_KEY_MOUSE_3 && i >= 0)
		menu_activate(i);
	return 0;
}

void fb_menu_show(struct gui_window *gw, int x, int y)
{
	int width = fbtk_get_width(gw->window);
	int height = fbtk_get_height(gw->window);
	int row = fbtk_theme.font_size * 2;
	int labels = 0;
	int shortcuts = 0;
	int separators = 0;
	int used = 2;
	int i;

	if (count > 0 && items[count - 1].action == NULL)
		count--;
	if (count == 0)
		return;

	for (i = 0; i < count; i++) {
		if (items[i].action == NULL) {
			separators++;
			continue;
		}
		labels = max(labels,
			     fbtk_text_width(items[i].label,
					     strlen(items[i].label)));
		if (items[i].shortcut != NULL)
			shortcuts = max(
				shortcuts,
				fbtk_text_width(items[i].shortcut,
						strlen(items[i].shortcut)) +
					2 * MARGIN);
	}
	row = min(row, (height - 4 - separators * GAP) / (count - separators));
	row = max(row, fbtk_theme.font_size + 1);

	for (i = 0; i < count; i++) {
		items[i].y = used;
		items[i].height = items[i].action == NULL ? GAP : row;
		used += items[i].height;
	}
	used += 2;

	area.x1 = min(labels + shortcuts + 2 * MARGIN, width);
	area.x0 = max(min(x, width - area.x1), 0);
	area.x1 += area.x0;
	area.y0 = max(min(y, height - used), 0);
	area.y1 = area.y0 + used;

	owner = gw;
	selected = -1;
	menu = fbtk_create_user(gw->window, 0, 0, 0, 0, NULL);
	fbtk_set_handler(menu, FBTK_CBT_REDRAW, menu_redraw, NULL);
	fbtk_set_handler(menu, FBTK_CBT_CLICK, menu_click, NULL);
	fbtk_set_handler(menu, FBTK_CBT_POINTERMOVE, menu_move, NULL);
	fbtk_request_redraw(menu);
}

void fb_menu_hide(void)
{
	if (menu != NULL) {
		fbtk_destroy_widget(menu);
		menu = NULL;
		fb_refresh_window(owner);
	}
}

bool fb_menu_visible(void)
{
	return menu != NULL;
}

void fb_menu_key(int keycode)
{
	int direction = 1;
	int i = selected;
	int tries;

	switch (keycode) {
	case NSFB_KEY_ESCAPE:
		fb_menu_hide();
		break;

	case NSFB_KEY_RETURN:
	case NSFB_KEY_UNICODE | ' ':
		if (selected >= 0)
			menu_activate(selected);
		break;

	case NSFB_KEY_UP:
		direction = -1;
		if (i < 0)
			i = count;
		fallthrough;
	case NSFB_KEY_DOWN:
		for (tries = 0; tries < count; tries++) {
			i = (i + direction + count) % count;
			if (items[i].enabled) {
				menu_select(i);
				break;
			}
		}
		break;
	}
}
