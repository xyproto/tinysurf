/*
 * Copyright 2006-2007 Daniel Silverstone <dsilvers@digital-scurf.org>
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

#include <glib.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdint.h>

#include "utils/errors.h"
#include "utils/log.h"

#include "gtk/schedule.h"


/** Killable callback closure embodiment. */
typedef struct {
	void (*callback)(void *); /**< The callback function. */
	void *context; /**< The context for the callback. */
	bool callback_killed; /**< Whether or not this was killed. */
	guint source;
} _nsgtk_callback_t;

/** List of callbacks which have occurred and are pending running. */
static GList *pending_callbacks = NULL;
static GHashTable *queued_callbacks = NULL;
/** List of callbacks which are about to be run in this ::schedule_run. */
static GList *this_run = NULL;

static guint nsgtk_schedule_hash(gconstpointer data)
{
	const _nsgtk_callback_t *cb = data;

	return g_direct_hash(cb->context) * 31 +
	       (guint)((uintptr_t)cb->callback >> 4);
}

static gboolean nsgtk_schedule_equal(gconstpointer a, gconstpointer b)
{
	const _nsgtk_callback_t *cb1 = a;
	const _nsgtk_callback_t *cb2 = b;

	return cb1->callback == cb2->callback && cb1->context == cb2->context;
}

static gboolean nsgtk_schedule_generic_callback(gpointer data)
{
	_nsgtk_callback_t *cb = (_nsgtk_callback_t *)(data);

	g_hash_table_remove(queued_callbacks, cb);
	pending_callbacks = g_list_append(pending_callbacks, cb);
	return FALSE;
}

static void nsgtk_schedule_kill_callback(void *_target, void *_match)
{
	_nsgtk_callback_t *target = (_nsgtk_callback_t *)_target;
	_nsgtk_callback_t *match = (_nsgtk_callback_t *)_match;
	if ((target->callback == match->callback) &&
	    (target->context == match->context)) {
		NSLOG(schedule,
		      DEBUG,
		      "Found match for %p(%p), killing.",
		      target->callback,
		      target->context);
		target->callback = NULL;
		target->context = NULL;
		target->callback_killed = true;
		match->callback_killed = true;
	}
}

/**
 * remove a matching callback and context tuple from all lists
 *
 * \param callback The callback to match
 * \param cbctx The callback context to match
 * \return NSERROR_OK if the tuple was removed from at least one list else
 * NSERROR_NOT_FOUND
 */
static nserror schedule_remove(void (*callback)(void *p), void *cbctx)
{
	_nsgtk_callback_t cb_match = {
		.callback = callback,
		.context = cbctx,
		.callback_killed = false,
	};
	_nsgtk_callback_t *queued = NULL;

	if (queued_callbacks != NULL) {
		queued = g_hash_table_lookup(queued_callbacks, &cb_match);
	}
	if (queued != NULL) {
		g_hash_table_remove(queued_callbacks, queued);
		g_source_remove(queued->source);
		free(queued);
		return NSERROR_OK;
	}

	g_list_foreach(pending_callbacks,
		       nsgtk_schedule_kill_callback,
		       &cb_match);
	g_list_foreach(this_run, nsgtk_schedule_kill_callback, &cb_match);

	if (cb_match.callback_killed == false) {
		return NSERROR_NOT_FOUND;
	}
	return NSERROR_OK;
}

/* exported interface documented in gtk/schedule.h */
nserror nsgtk_schedule(int t, void (*callback)(void *p), void *cbctx)
{
	_nsgtk_callback_t *cb;
	nserror res;

	/* Kill any pending schedule of this kind. */
	res = schedule_remove(callback, cbctx);

	/* only removal */
	if (t < 0) {
		return res;
	}

	cb = malloc(sizeof(_nsgtk_callback_t));
	if (cb == NULL) {
		return NSERROR_NOMEM;
	}
	cb->callback = callback;
	cb->context = cbctx;
	cb->callback_killed = false;
	if (queued_callbacks == NULL) {
		queued_callbacks = g_hash_table_new(nsgtk_schedule_hash,
						    nsgtk_schedule_equal);
	}
	g_hash_table_add(queued_callbacks, cb);
	cb->source = g_timeout_add(t, nsgtk_schedule_generic_callback, cb);

	return NSERROR_OK;
}

bool schedule_run(void)
{
	/* Capture this run of pending callbacks into the list. */
	this_run = pending_callbacks;

	if (this_run == NULL)
		return false; /* Nothing to do */

	/* Clear the pending list. */
	pending_callbacks = NULL;

	NSLOG(schedule,
	      DEBUG,
	      "Captured a run of %d callbacks to fire.",
	      g_list_length(this_run));

	/* Run all the callbacks which made it this far. */
	while (this_run != NULL) {
		_nsgtk_callback_t *cb = (_nsgtk_callback_t *)(this_run->data);
		this_run = g_list_remove(this_run, this_run->data);
		if (!cb->callback_killed)
			cb->callback(cb->context);
		free(cb);
	}
	return true;
}
