/*
 * Copyright 2009 Vincent Sanders <vince@simtec.co.uk>
 *
 * This file is part of libnsfb, https://github.com/xyproto/tinysurf
 * Licenced under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <SDL3/SDL.h>

#include "libnsfb.h"
#include "libnsfb_event.h"
#include "libnsfb_plot.h"
#include "libnsfb_plot_util.h"

#include "nsfb.h"
#include "surface.h"
#include "plot.h"
#include "cursor.h"

#define QUEUE_SIZE 64

struct sdl_priv {
	SDL_Window *window;
	SDL_Surface *screen;
	SDL_Cursor *cursor;
	const nsfb_colour_t *cursor_pixel;
	SDL_Rect dirty;
	float wheel;
	nsfb_event_t queue[QUEUE_SIZE];
	unsigned int head, tail;
};

static bool (*software_copy)(nsfb_t *nsfb,
			     nsfb_bbox_t *srcbox,
			     nsfb_bbox_t *dstbox);

static const struct {
	SDL_Keycode sdl;
	enum nsfb_key_code_e nsfb;
} keys[] = {
	{SDLK_BACKSPACE, NSFB_KEY_BACKSPACE},
	{SDLK_TAB, NSFB_KEY_TAB},
	{SDLK_RETURN, NSFB_KEY_RETURN},
	{SDLK_KP_ENTER, NSFB_KEY_RETURN},
	{SDLK_ESCAPE, NSFB_KEY_ESCAPE},
	{SDLK_DELETE, NSFB_KEY_DELETE},
	{SDLK_UP, NSFB_KEY_UP},
	{SDLK_DOWN, NSFB_KEY_DOWN},
	{SDLK_RIGHT, NSFB_KEY_RIGHT},
	{SDLK_LEFT, NSFB_KEY_LEFT},
	{SDLK_HOME, NSFB_KEY_HOME},
	{SDLK_END, NSFB_KEY_END},
	{SDLK_PAGEUP, NSFB_KEY_PAGEUP},
	{SDLK_PAGEDOWN, NSFB_KEY_PAGEDOWN},
	{SDLK_F5, NSFB_KEY_F5},
	{SDLK_F6, NSFB_KEY_F6},
	{SDLK_F11, NSFB_KEY_F11},
	{SDLK_RSHIFT, NSFB_KEY_RSHIFT},
	{SDLK_LSHIFT, NSFB_KEY_LSHIFT},
	{SDLK_RCTRL, NSFB_KEY_RCTRL},
	{SDLK_LCTRL, NSFB_KEY_LCTRL},
	{SDLK_LALT, NSFB_KEY_LALT},
};

static void add_dirty(struct sdl_priv *priv, int x0, int y0, int x1, int y1)
{
	SDL_Rect r = {x0, y0, x1 - x0, y1 - y0};

	if (r.w <= 0 || r.h <= 0)
		return;
	if (priv->dirty.w == 0)
		priv->dirty = r;
	else
		SDL_GetRectUnion(&priv->dirty, &r, &priv->dirty);
}

static void present(struct sdl_priv *priv)
{
	SDL_Surface *surface;
	SDL_Rect all, r;

	if (priv->dirty.w == 0)
		return;

	surface = SDL_GetWindowSurface(priv->window);
	if (surface == NULL)
		return;

	all = (SDL_Rect){0, 0, surface->w, surface->h};
	if (SDL_GetRectIntersection(&all, &priv->dirty, &r) &&
	    SDL_BlitSurface(priv->screen, &r, surface, &r))
		SDL_UpdateWindowSurfaceRects(priv->window, &r, 1);
	priv->dirty.w = 0;
}

static bool sdl_copy(nsfb_t *nsfb, nsfb_bbox_t *srcbox, nsfb_bbox_t *dstbox)
{
	add_dirty(nsfb->surface_priv,
		  dstbox->x0,
		  dstbox->y0,
		  dstbox->x1,
		  dstbox->y1);
	return software_copy(nsfb, srcbox, dstbox);
}

static int create_screen(nsfb_t *nsfb)
{
	struct sdl_priv *priv = nsfb->surface_priv;
	SDL_Surface *screen;

	screen = SDL_CreateSurface(nsfb->width,
				   nsfb->height,
				   SDL_PIXELFORMAT_XRGB8888);
	if (screen == NULL) {
		fprintf(stderr, "Unable to set video: %s\n", SDL_GetError());
		return -1;
	}
	SDL_SetSurfaceBlendMode(screen, SDL_BLENDMODE_NONE);
	SDL_DestroySurface(priv->screen);
	priv->screen = screen;
	nsfb->ptr = screen->pixels;
	nsfb->linelen = screen->pitch;
	add_dirty(priv, 0, 0, nsfb->width, nsfb->height);
	return 0;
}

static int
sdl_set_geometry(nsfb_t *nsfb, int width, int height, enum nsfb_format_e format)
{
	(void)format;
	nsfb->width = width;
	nsfb->height = height;
	nsfb->format = NSFB_FMT_XRGB8888;

	select_plotters(nsfb);
	if (nsfb->plotter_fns->copy != sdl_copy)
		software_copy = nsfb->plotter_fns->copy;
	nsfb->plotter_fns->copy = sdl_copy;

	return nsfb->surface_priv != NULL ? create_screen(nsfb) : 0;
}

static int sdl_initialise(nsfb_t *nsfb)
{
	struct sdl_priv *priv;
	SDL_Rect bounds;

	if (nsfb->surface_priv != NULL)
		return -1;

	SDL_SetAppMetadata("TinySurf", NULL, "tinysurf");
	if (!SDL_Init(SDL_INIT_VIDEO)) {
		fprintf(stderr, "Unable to init SDL: %s\n", SDL_GetError());
		return -1;
	}

	priv = calloc(1, sizeof(*priv));
	if (priv == NULL)
		return -1;

	if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &bounds)) {
		nsfb->width = SDL_min(nsfb->width, bounds.w - 4);
		nsfb->height = SDL_min(nsfb->height, bounds.h - 24);
	}

	priv->window = SDL_CreateWindow(
		"TinySurf", nsfb->width, nsfb->height, SDL_WINDOW_RESIZABLE);
	if (priv->window == NULL) {
		fprintf(stderr, "Unable to set video: %s\n", SDL_GetError());
		free(priv);
		return -1;
	}
	nsfb->surface_priv = priv;
	SDL_StartTextInput(priv->window);
	return create_screen(nsfb);
}

static int sdl_finalise(nsfb_t *nsfb)
{
	struct sdl_priv *priv = nsfb->surface_priv;

	if (priv != NULL) {
		SDL_DestroyCursor(priv->cursor);
		SDL_DestroySurface(priv->screen);
		SDL_DestroyWindow(priv->window);
		free(priv);
	}
	SDL_Quit();
	return 0;
}

static int sdl_parameters(nsfb_t *nsfb, const char *parameters)
{
	struct sdl_priv *priv = nsfb->surface_priv;

	if (priv != NULL)
		SDL_SetWindowTitle(priv->window, parameters);
	return 0;
}

static void
push_key(struct sdl_priv *priv, enum nsfb_event_type_e type, int keycode)
{
	nsfb_event_t *event = &priv->queue[priv->head % QUEUE_SIZE];

	if (priv->head - priv->tail == QUEUE_SIZE)
		return;
	event->type = type;
	event->value.keycode = keycode;
	priv->head++;
}

static void push_keyboard(struct sdl_priv *priv, const SDL_KeyboardEvent *key)
{
	enum nsfb_event_type_e type = key->down ? NSFB_EVENT_KEY_DOWN
						: NSFB_EVENT_KEY_UP;
	size_t i;

	for (i = 0; i < SDL_arraysize(keys); i++) {
		if (keys[i].sdl == key->key) {
			push_key(priv, type, keys[i].nsfb);
			return;
		}
	}
	if ((key->mod & (SDL_KMOD_CTRL | SDL_KMOD_LALT)) && key->key >= 32 &&
	    key->key < 127)
		push_key(priv, type, (int)key->key);
}

static void
push_button(struct sdl_priv *priv, const SDL_MouseButtonEvent *button)
{
	enum nsfb_event_type_e type = button->down ? NSFB_EVENT_KEY_DOWN
						   : NSFB_EVENT_KEY_UP;

	switch (button->button) {
	case SDL_BUTTON_LEFT:
		push_key(priv, type, NSFB_KEY_MOUSE_1);
		break;
	case SDL_BUTTON_MIDDLE:
		push_key(priv, type, NSFB_KEY_MOUSE_2);
		break;
	case SDL_BUTTON_RIGHT:
		push_key(priv, type, NSFB_KEY_MOUSE_3);
		break;
	}
}

static void push_wheel(struct sdl_priv *priv, const SDL_MouseWheelEvent *wheel)
{
	priv->wheel += wheel->y;
	while (priv->wheel >= 1) {
		push_key(priv, NSFB_EVENT_KEY_DOWN, NSFB_KEY_MOUSE_4);
		priv->wheel -= 1;
	}
	while (priv->wheel <= -1) {
		push_key(priv, NSFB_EVENT_KEY_DOWN, NSFB_KEY_MOUSE_5);
		priv->wheel += 1;
	}
}

static bool sdl_input(nsfb_t *nsfb, nsfb_event_t *event, int timeout)
{
	struct sdl_priv *priv = nsfb->surface_priv;
	SDL_Event sdlevent;
	const char *text;
	Uint32 ucs4;

	if (priv->head == priv->tail) {
		if (timeout != 0)
			present(priv);
		if (!(timeout == 0
			      ? SDL_PollEvent(&sdlevent)
			      : SDL_WaitEventTimeout(&sdlevent, timeout))) {
			present(priv);
			return false;
		}

		event->type = NSFB_EVENT_NONE;

		switch (sdlevent.type) {
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
			push_keyboard(priv, &sdlevent.key);
			break;

		case SDL_EVENT_TEXT_INPUT:
			text = sdlevent.text.text;
			while ((ucs4 = SDL_StepUTF8(&text, NULL)) != 0)
				push_key(priv,
					 NSFB_EVENT_KEY_DOWN,
					 NSFB_KEY_UNICODE | (int)ucs4);
			break;

		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
			push_button(priv, &sdlevent.button);
			break;

		case SDL_EVENT_MOUSE_WHEEL:
			push_wheel(priv, &sdlevent.wheel);
			break;

		case SDL_EVENT_MOUSE_MOTION:
			event->type = NSFB_EVENT_MOVE_ABSOLUTE;
			event->value.vector.x = (int)sdlevent.motion.x;
			event->value.vector.y = (int)sdlevent.motion.y;
			event->value.vector.z = 0;
			return true;

		case SDL_EVENT_WINDOW_RESIZED:
			event->type = NSFB_EVENT_RESIZE;
			event->value.resize.w = sdlevent.window.data1;
			event->value.resize.h = sdlevent.window.data2;
			return true;

		case SDL_EVENT_WINDOW_EXPOSED:
			add_dirty(priv, 0, 0, nsfb->width, nsfb->height);
			break;

		case SDL_EVENT_QUIT:
			event->type = NSFB_EVENT_CONTROL;
			event->value.controlcode = NSFB_CONTROL_QUIT;
			return true;
		}
	}

	if (priv->head != priv->tail)
		*event = priv->queue[priv->tail++ % QUEUE_SIZE];

	return true;
}

static int sdl_cursor(nsfb_t *nsfb, struct nsfb_cursor_s *cursor)
{
	struct sdl_priv *priv = nsfb->surface_priv;
	SDL_Surface *image;
	SDL_Cursor *new_cursor;

	if (priv == NULL || cursor == NULL || cursor->pixel == NULL ||
	    cursor->pixel == priv->cursor_pixel)
		return true;

	image = SDL_CreateSurfaceFrom(cursor->bmp_width,
				      cursor->bmp_height,
				      SDL_PIXELFORMAT_RGBA32,
				      (void *)cursor->pixel,
				      cursor->bmp_stride * 4);
	new_cursor = SDL_CreateColorCursor(image,
					   cursor->hotspot_x,
					   cursor->hotspot_y);
	SDL_DestroySurface(image);
	if (new_cursor != NULL) {
		SDL_SetCursor(new_cursor);
		SDL_DestroyCursor(priv->cursor);
		priv->cursor = new_cursor;
	}
	priv->cursor_pixel = cursor->pixel;
	return true;
}

static int sdl_update(nsfb_t *nsfb, nsfb_bbox_t *box)
{
	add_dirty(nsfb->surface_priv, box->x0, box->y0, box->x1, box->y1);
	return 0;
}

const nsfb_surface_rtns_t sdl_rtns = {
	.initialise = sdl_initialise,
	.finalise = sdl_finalise,
	.input = sdl_input,
	.update = sdl_update,
	.cursor = sdl_cursor,
	.geometry = sdl_set_geometry,
	.parameters = sdl_parameters,
};

NSFB_SURFACE_DEF(sdl, NSFB_SURFACE_SDL, &sdl_rtns)
