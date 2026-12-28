/*
 * Copyright 2012 Vincent Sanders <vince@netsurf-browser.org>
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
 * implementation of content handling for text/html scripts.
 */

#include <assert.h>
#include <ctype.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

#include "utils/config.h"
#include "utils/utils.h"
#include "utils/corestrings.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "tinysurf/content.h"
#include "tinysurf/misc.h"
#include "javascript/js.h"
#include "content/content_protected.h"
#include "content/content_factory.h"
#include "content/fetch.h"
#include "content/hlcache.h"
#include "desktop/gui_internal.h"

#include "html/html.h"
#include "html/private.h"

typedef bool(script_handler_t)(struct jsthread *jsthread,
			       const uint8_t *data,
			       size_t size,
			       const char *name);


static void html_script_run(html_content *c,
			    struct dom_node *node,
			    script_handler_t *script_handler,
			    const uint8_t *data,
			    size_t size,
			    const char *name)
{
	struct jsthread *thread = c->jsthread;

	if (node != NULL) {
		dom_node_ref(node);
	}
	js_set_current_script(thread, node);
	script_handler(thread, data, size, name);
	js_set_current_script(thread, NULL);
	if (node != NULL) {
		dom_node_unref(node);
	}
}

static script_handler_t *select_script_handler(content_type ctype)
{
	if (ctype == CONTENT_JS) {
		return js_exec;
	}
	return NULL;
}


static void
html_script_fire_event(html_content *c, struct dom_node *node, bool success)
{
	if (node == NULL || c->jsthread == NULL || c->aborted) {
		return;
	}
	dom_node_ref(node);
	fire_generic_dom_event(success ? corestring_dom_load
				       : corestring_dom_error,
			       node,
			       false,
			       false);
	dom_node_unref(node);
}

static bool html_script_ready(const struct html_script *s)
{
	return s->fetched && s->data.handle != NULL &&
	       content_get_status(s->data.handle) == CONTENT_STATUS_DONE;
}

static void html_script_run_external(html_content *c, unsigned int i)
{
	struct html_script *s = &c->scripts[i];
	script_handler_t *script_handler;
	struct dom_node *node = s->node;
	const uint8_t *data;
	size_t size;

	s->already_started = true;
	script_handler = select_script_handler(
		content_get_type(s->data.handle));
	if (script_handler != NULL && c->jsthread != NULL) {
		data = content_get_source_data(s->data.handle, &size);
		html_script_run(c,
				node,
				script_handler,
				data,
				size,
				nsurl_access(hlcache_handle_get_url(
					s->data.handle)));
	}
	html_script_fire_event(c, node, script_handler != NULL);
}

static void html_script_async_finished(html_content *c)
{
	c->base.active--;
	c->active_async_scripts--;
	NSLOG(tinysurf, INFO, "%d fetches active", c->base.active);
}

static bool html_script_next_async(html_content *c, unsigned int *index)
{
	bool order_blocked = false;
	unsigned int i;
	struct html_script *s;

	for (i = 0, s = c->scripts; i != c->scripts_count; i++, s++) {
		if (s->type != HTML_SCRIPT_ASYNC || s->already_started) {
			continue;
		}
		if (html_script_ready(s) && (s->force_async || !order_blocked)) {
			*index = i;
			return true;
		}
		if (!s->force_async) {
			order_blocked = true;
		}
	}
	return false;
}

static void html_script_run_async(void *pw)
{
	html_content *c = pw;
	unsigned int i;

	c->async_run_pending = false;
	if (c->aborted || !html_script_next_async(c, &i)) {
		return;
	}
	html_script_run_external(c, i);
	html_script_async_finished(c);
	html_script_schedule_async(c);
	html_proceed_to_done(c);
}

/* exported internal interface documented in html/html_internal.h */
void html_script_schedule_async(html_content *c)
{
	unsigned int i;

	if (c->async_run_pending || c->active_async_scripts == 0 ||
	    content__get_status(&c->base) == CONTENT_STATUS_LOADING ||
	    !html_script_next_async(c, &i)) {
		return;
	}
	c->async_run_pending = true;
	guit->misc->schedule(0, html_script_run_async, c);
}

/* exported internal interface documented in html/html_internal.h */
nserror html_script_exec_deferred(html_content *c)
{
	unsigned int i;

	if (c->jsthread == NULL) {
		return NSERROR_BAD_PARAMETER;
	}

	for (i = 0; i != c->scripts_count; i++) {
		if (c->scripts[i].type == HTML_SCRIPT_DEFER &&
		    !c->scripts[i].already_started &&
		    html_script_ready(&c->scripts[i])) {
			html_script_run_external(c, i);
		}
	}

	return NSERROR_OK;
}

/* create new html script entry */
static struct html_script *html_process_new_script(html_content *c,
						   dom_node *node,
						   dom_string *mimetype,
						   enum html_script_type type)
{
	struct html_script *nscript;
	/* add space for new script entry */
	nscript = realloc(c->scripts,
			  sizeof(struct html_script) * (c->scripts_count + 1));
	if (nscript == NULL) {
		return NULL;
	}

	c->scripts = nscript;

	/* increment script entry count */
	nscript = &c->scripts[c->scripts_count];
	c->scripts_count++;

	memset(nscript, 0, sizeof(*nscript));
	nscript->force_async = true;

	nscript->type = type;

	nscript->mimetype = dom_string_ref(mimetype); /* reference mimetype */
	nscript->node = node != NULL ? dom_node_ref(node) : NULL;

	return nscript;
}

#define SCRIPT_WAIT_MS 5000

static void html_script_wait_expired(void *pw)
{
	html_content *c = pw;
	unsigned int i;
	struct html_script *s;
	bool gave_up = false;

	c->script_wait_pending = false;
	for (i = 0, s = c->scripts; i != c->scripts_count; i++, s++) {
		if (s->type != HTML_SCRIPT_DEFER || s->data.handle == NULL ||
		    s->fetched) {
			continue;
		}
		NSLOG(tinysurf,
		      INFO,
		      "giving up on slow script '%s'",
		      nsurl_access(hlcache_handle_get_url(s->data.handle)));
		hlcache_handle_release(s->data.handle);
		s->data.handle = NULL;
		c->base.active--;
		gave_up = true;
	}
	if (gave_up && html_can_begin_conversion(c)) {
		html_begin_conversion(c);
	}
}

void html_script_cancel_wait(html_content *c)
{
	if (c->script_wait_pending) {
		guit->misc->schedule(-1, html_script_wait_expired, c);
		c->script_wait_pending = false;
	}
	if (c->async_run_pending) {
		guit->misc->schedule(-1, html_script_run_async, c);
		c->async_run_pending = false;
	}
}

/**
 * Callback for asyncronous scripts
 */
static nserror convert_script_async_cb(hlcache_handle *script,
				       const hlcache_event *event,
				       void *pw)
{
	html_content *parent = pw;
	unsigned int i;
	struct html_script *s;
	struct dom_node *node;

	/* Find script */
	for (i = 0, s = parent->scripts; i != parent->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_ASYNC && s->data.handle == script)
			break;
	}

	assert(i != parent->scripts_count);

	switch (event->type) {
	case CONTENT_MSG_LOADING:
		break;

	case CONTENT_MSG_READY:
		break;

	case CONTENT_MSG_DONE:
		NSLOG(tinysurf,
		      INFO,
		      "script %d done '%s'",
		      i,
		      nsurl_access(hlcache_handle_get_url(script)));
		s->fetched = true;
		html_script_schedule_async(parent);

		break;

	case CONTENT_MSG_ERROR:
		NSLOG(tinysurf,
		      INFO,
		      "script %s failed: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg);

		hlcache_handle_release(script);
		s->data.handle = NULL;
		s->already_started = true;
		node = s->node;
		html_script_async_finished(parent);
		html_script_fire_event(parent, node, false);
		html_script_schedule_async(parent);
		html_proceed_to_done(parent);

		break;

	default:
		break;
	}

	return NSERROR_OK;
}

/**
 * Callback for defer scripts
 */
static nserror convert_script_defer_cb(hlcache_handle *script,
				       const hlcache_event *event,
				       void *pw)
{
	html_content *parent = pw;
	unsigned int i;
	struct html_script *s;

	/* Find script */
	for (i = 0, s = parent->scripts; i != parent->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_DEFER && s->data.handle == script)
			break;
	}

	assert(i != parent->scripts_count);

	switch (event->type) {

	case CONTENT_MSG_DONE:
		NSLOG(tinysurf,
		      INFO,
		      "script %d done '%s'",
		      i,
		      nsurl_access(hlcache_handle_get_url(script)));
		s->fetched = true;
		parent->base.active--;
		NSLOG(tinysurf, INFO, "%d fetches active", parent->base.active);

		break;

	case CONTENT_MSG_ERROR:
		NSLOG(tinysurf,
		      INFO,
		      "script %s failed: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg);

		hlcache_handle_release(script);
		s->data.handle = NULL;
		parent->base.active--;
		NSLOG(tinysurf, INFO, "%d fetches active", parent->base.active);
		html_script_fire_event(parent, s->node, false);

		break;

	default:
		break;
	}

	/* if there are no active fetches remaining begin post parse
	 * conversion
	 */
	if (html_can_begin_conversion(parent)) {
		html_begin_conversion(parent);
	}

	return NSERROR_OK;
}

/**
 * Callback for syncronous scripts
 */
static nserror convert_script_sync_cb(hlcache_handle *script,
				      const hlcache_event *event,
				      void *pw)
{
	html_content *parent = pw;
	unsigned int i;
	struct html_script *s;
	dom_hubbub_error err;
	unsigned int active_sync_scripts = 0;

	/* Count sync scripts which have yet to complete (other than us) */
	for (i = 0, s = parent->scripts; i != parent->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_SYNC && s->data.handle != script &&
		    s->already_started == false) {
			active_sync_scripts++;
		}
	}

	/* Find script */
	for (i = 0, s = parent->scripts; i != parent->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_SYNC && s->data.handle == script)
			break;
	}

	assert(i != parent->scripts_count);

	switch (event->type) {
	case CONTENT_MSG_DONE:
		NSLOG(tinysurf,
		      INFO,
		      "script %d done '%s'",
		      i,
		      nsurl_access(hlcache_handle_get_url(script)));
		s->fetched = true;
		parent->base.active--;
		NSLOG(tinysurf, INFO, "%d fetches active", parent->base.active);

		html_script_run_external(parent, i);

		/* continue parse */
		if (parent->parser != NULL && active_sync_scripts == 0) {
			err = dom_hubbub_parser_pause(parent->parser, false);
			if (err != DOM_HUBBUB_OK) {
				NSLOG(tinysurf,
				      INFO,
				      "unpause returned 0x%x",
				      err);
			}
		}

		break;

	case CONTENT_MSG_ERROR:
		NSLOG(tinysurf,
		      INFO,
		      "script %s failed: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg);

		hlcache_handle_release(script);
		s->data.handle = NULL;
		parent->base.active--;

		NSLOG(tinysurf, INFO, "%d fetches active", parent->base.active);

		s->already_started = true;
		html_script_fire_event(parent, s->node, false);

		/* continue parse */
		if (parent->parser != NULL && active_sync_scripts == 0) {
			err = dom_hubbub_parser_pause(parent->parser, false);
			if (err != DOM_HUBBUB_OK) {
				NSLOG(tinysurf,
				      INFO,
				      "unpause returned 0x%x",
				      err);
			}
		}

		break;

	default:
		break;
	}

	/* if there are no active fetches remaining begin post parse
	 * conversion
	 */
	if (html_can_begin_conversion(parent)) {
		html_begin_conversion(parent);
	}

	return NSERROR_OK;
}

/**
 * process a script with a src tag
 */
static dom_hubbub_error exec_src_script(html_content *c,
					dom_node *node,
					dom_string *mimetype,
					dom_string *src)
{
	nserror ns_error;
	nsurl *joined;
	hlcache_child_context child;
	struct html_script *nscript;
	bool async;
	bool defer;
	bool ordered = false;
	dom_html_script_element_flags flags;
	enum html_script_type script_type;
	hlcache_handle_callback script_cb;
	dom_hubbub_error ret = DOM_HUBBUB_OK;
	dom_exception exc; /* returned by libdom functions */

	/* src url */
	ns_error = nsurl_join(c->base_url, dom_string_data(src), &joined);
	if (ns_error != NSERROR_OK) {
		content_broadcast_error(&c->base, NSERROR_NOMEM, NULL);
		return DOM_HUBBUB_NOMEM;
	}

	NSLOG(tinysurf,
	      INFO,
	      "script %i '%s'",
	      c->scripts_count,
	      nsurl_access(joined));

	/* there are three ways to process the script tag at this point:
	 *
	 * Syncronously  pause the parent parse and continue after
	 *                 the script has downloaded and executed. (default)
	 * Async         Start the script downloading and execute it when it
	 *                 becomes available.
	 * Defered       Start the script downloading and execute it when
	 *                 the page has completed parsing, may be set along
	 *                 with async where it is ignored.
	 */

	/* we interpret the presence of the async and defer attribute
	 * as true and ignore its value, technically only the empty
	 * value or the attribute name itself are valid. However
	 * various browsers interpret this in various ways the most
	 * compatible approach is to be liberal and accept any
	 * value. Note setting the values to "false" still makes them true!
	 */
	exc = dom_element_has_attribute(node, corestring_dom_async, &async);
	if (exc != DOM_NO_ERR) {
		return DOM_HUBBUB_OK; /* dom error */
	}

	exc = dom_html_script_element_get_flags((dom_html_script_element *)node,
						&flags);
	if (exc != DOM_NO_ERR) {
		nsurl_unref(joined);
		return DOM_HUBBUB_OK;
	}

	if ((flags & DOM_HTML_SCRIPT_ELEMENT_FLAG_PARSER_INSERTED) == 0) {
		ordered = !async &&
			  (flags & DOM_HTML_SCRIPT_ELEMENT_FLAG_NON_BLOCKING) ==
				  0;
		async = true;
	}

	if (c->parse_completed) {
		/* After parse completed, all scripts are essentially async */
		async = true;
		defer = false;
	}

	if (async) {
		/* asyncronous script */
		script_type = HTML_SCRIPT_ASYNC;
		script_cb = convert_script_async_cb;

	} else {
		exc = dom_element_has_attribute(node,
						corestring_dom_defer,
						&defer);
		if (exc != DOM_NO_ERR) {
			return DOM_HUBBUB_OK; /* dom error */
		}

		if (defer) {
			/* defered script */
			script_type = HTML_SCRIPT_DEFER;
			script_cb = convert_script_defer_cb;
		} else {
			/* syncronous script */
			script_type = HTML_SCRIPT_SYNC;
			script_cb = convert_script_sync_cb;
		}
	}

	nscript = html_process_new_script(c, node, mimetype, script_type);
	if (nscript == NULL) {
		nsurl_unref(joined);
		content_broadcast_error(&c->base, NSERROR_NOMEM, NULL);
		return DOM_HUBBUB_NOMEM;
	}
	nscript->force_async = !ordered;

	/* set up child fetch encoding and quirks */
	child.charset = c->encoding;
	child.quirks = c->base.quirks;

	ns_error = hlcache_handle_retrieve(joined,
					   0,
					   content_get_url(&c->base),
					   NULL,
					   script_cb,
					   c,
					   &child,
					   CONTENT_SCRIPT,
					   &nscript->data.handle);


	nsurl_unref(joined);

	if (ns_error != NSERROR_OK) {
		/* @todo Deal with fetch error better. currently assume
		 * fetch never became active
		 */
		/* mark duff script fetch as already started */
		nscript->already_started = true;
		NSLOG(tinysurf, INFO, "Fetch failed with error %d", ns_error);
	} else {
		/* update base content active fetch count */
		c->base.active++;
		NSLOG(tinysurf, INFO, "%d fetches active", c->base.active);

		switch (script_type) {
		case HTML_SCRIPT_SYNC:
			ret = DOM_HUBBUB_HUBBUB_ERR | HUBBUB_PAUSED;
			break;

		case HTML_SCRIPT_ASYNC:
			c->active_async_scripts++;
			break;

		case HTML_SCRIPT_DEFER:
			if (!c->script_wait_pending) {
				c->script_wait_pending = true;
				guit->misc->schedule(SCRIPT_WAIT_MS,
						     html_script_wait_expired,
						     c);
			}
			break;

		default:
			assert(0);
		}
	}

	return ret;
}

static dom_hubbub_error
exec_inline_script(html_content *c, dom_node *node, dom_string *mimetype)
{
	dom_string *script;
	dom_exception exc; /* returned by libdom functions */
	struct lwc_string_s *lwcmimetype;
	script_handler_t *script_handler;
	struct html_script *nscript;

	/* does not appear to be a src so script is inline content */
	exc = dom_node_get_text_content(node, &script);
	if ((exc != DOM_NO_ERR) || (script == NULL)) {
		return DOM_HUBBUB_OK; /* no contents, skip */
	}

	nscript = html_process_new_script(
		c, node, mimetype, HTML_SCRIPT_INLINE);
	if (nscript == NULL) {
		dom_string_unref(script);

		content_broadcast_error(&c->base, NSERROR_NOMEM, NULL);
		return DOM_HUBBUB_NOMEM;
	}

	nscript->data.string = script;
	nscript->already_started = true;

	/* ensure script handler for content type */
	exc = dom_string_intern(mimetype, &lwcmimetype);
	if (exc != DOM_NO_ERR) {
		return DOM_HUBBUB_DOM;
	}

	script_handler = select_script_handler(
		content_factory_type_from_mime_type(lwcmimetype));
	lwc_string_unref(lwcmimetype);

	if (script_handler != NULL) {
		html_script_run(c,
				node,
				script_handler,
				(const uint8_t *)dom_string_data(script),
				dom_string_byte_length(script),
				"?inline script?");
	}
	return DOM_HUBBUB_OK;
}


/**
 * process script node parser callback
 *
 *
 */
static void html_module_loaded(void *pw)
{
	html_content *c = pw;

	c->base.active--;
	NSLOG(tinysurf, INFO, "%d fetches active", c->base.active);
	if (c->conversion_begun == false && html_can_begin_conversion(c)) {
		html_begin_conversion(c);
	} else if (c->conversion_begun) {
		if (content__get_status(&c->base) == CONTENT_STATUS_LOADING) {
			if (c->base.active == c->active_async_scripts) {
				html_finish_conversion(c);
			}
		} else {
			html_proceed_to_done(c);
		}
	}
}

static dom_hubbub_error
html_process_module(html_content *c, dom_node *node, bool import_map)
{
	dom_exception exc;
	dom_string *src = NULL, *text = NULL;
	nsurl *url = NULL;

	exc = dom_element_get_attribute(node, corestring_dom_src, &src);
	if (exc != DOM_NO_ERR) {
		src = NULL;
	}
	if (src == NULL || import_map) {
		exc = dom_node_get_text_content(node, &text);
		if (exc != DOM_NO_ERR) {
			text = NULL;
		}
	}
	if (import_map) {
		if (text != NULL) {
			js_import_map(c->jsthread,
				      dom_string_data(text),
				      dom_string_byte_length(text));
		}
	} else if (src == NULL ||
		   nsurl_join(c->base_url, dom_string_data(src), &url) ==
			   NSERROR_OK) {
		if (js_module_script(c->jsthread,
				     node,
				     url != NULL ? nsurl_access(url) : NULL,
				     text != NULL ? dom_string_data(text) : "",
				     text != NULL ? dom_string_byte_length(text)
						  : 0,
				     html_module_loaded,
				     c)) {
			c->base.active++;
			NSLOG(tinysurf,
			      INFO,
			      "%d fetches active",
			      c->base.active);
		}
	}
	if (url != NULL) {
		nsurl_unref(url);
	}
	if (src != NULL) {
		dom_string_unref(src);
	}
	if (text != NULL) {
		dom_string_unref(text);
	}
	return DOM_HUBBUB_OK;
}

static bool script_in_template(dom_node *node)
{
	dom_node *parent = NULL;
	bool found = false;

	if (dom_node_get_parent_node(node, &parent) != DOM_NO_ERR) {
		return false;
	}
	while (parent != NULL && !found) {
		dom_node *next = NULL;
		dom_string *name = NULL;

		if (dom_node_get_node_name(parent, &name) == DOM_NO_ERR &&
		    name != NULL) {
			found = dom_string_byte_length(name) ==
					SLEN("template") &&
				strncasecmp(dom_string_data(name),
					    "template",
					    SLEN("template")) == 0;
			dom_string_unref(name);
		}
		if (dom_node_get_parent_node(parent, &next) != DOM_NO_ERR) {
			next = NULL;
		}
		dom_node_unref(parent);
		parent = next;
	}
	if (parent != NULL) {
		dom_node_unref(parent);
	}
	return found;
}

dom_hubbub_error html_process_script(void *ctx, dom_node *node)
{
	html_content *c = (html_content *)ctx;
	dom_exception exc; /* returned by libdom functions */
	dom_string *src, *mimetype;
	dom_hubbub_error err = DOM_HUBBUB_OK;

	/* ensure javascript context is available */
	/* We should only ever be here if scripting was enabled for this
	 * content so it's correct to make a javascript context if there
	 * isn't one already. */
	if (c->jsthread == NULL) {
		union content_msg_data msg_data;

		msg_data.jsthread = &c->jsthread;
		content_broadcast(&c->base, CONTENT_MSG_GETTHREAD, &msg_data);
		NSLOG(tinysurf, INFO, "javascript context %p ", c->jsthread);
		if (c->jsthread == NULL) {
			/* no context and it could not be created, abort */
			return DOM_HUBBUB_OK;
		}
	}

	NSLOG(tinysurf,
	      INFO,
	      "content %p parser %p node %p",
	      c,
	      c->parser,
	      node);

	if (script_in_template(node)) {
		return DOM_HUBBUB_OK;
	}

	{
		bool nomodule = false;
		dom_string *attr = NULL;
		if (dom_string_create((const uint8_t *)"nomodule",
				      SLEN("nomodule"),
				      &attr) == DOM_NO_ERR) {
			if (dom_element_has_attribute(node, attr, &nomodule) !=
			    DOM_NO_ERR) {
				nomodule = false;
			}
			dom_string_unref(attr);
		}
		if (nomodule) {
			return DOM_HUBBUB_OK;
		}
	}

	exc = dom_element_get_attribute(node, corestring_dom_type, &mimetype);
	if (exc != DOM_NO_ERR || mimetype == NULL) {
		mimetype = dom_string_ref(corestring_dom_text_javascript);
	}

	if (dom_string_byte_length(mimetype) == SLEN("module") &&
	    strncasecmp(dom_string_data(mimetype), "module", SLEN("module")) ==
		    0) {
		dom_string_unref(mimetype);
		return html_process_module(c, node, false);
	}
	if (dom_string_byte_length(mimetype) == SLEN("importmap") &&
	    strncasecmp(dom_string_data(mimetype),
			"importmap",
			SLEN("importmap")) == 0) {
		dom_string_unref(mimetype);
		return html_process_module(c, node, true);
	}

	exc = dom_element_get_attribute(node, corestring_dom_src, &src);
	if (exc != DOM_NO_ERR || src == NULL) {
		err = exec_inline_script(c, node, mimetype);
	} else {
		err = exec_src_script(c, node, mimetype, src);
		dom_string_unref(src);
	}

	dom_string_unref(mimetype);

	return err;
}

/* exported internal interface documented in html/html_internal.h */
bool html_saw_insecure_scripts(html_content *htmlc)
{
	struct html_script *s;
	unsigned int i;

	for (i = 0, s = htmlc->scripts; i != htmlc->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_INLINE) {
			/* Inline scripts are no less secure than their
			 * containing HTML content
			 */
			continue;
		}
		if (s->data.handle == NULL) {
			/* We've not begun loading this? */
			continue;
		}
		if (content_saw_insecure_objects(s->data.handle)) {
			return true;
		}
	}

	return false;
}

/* exported internal interface documented in html/html_internal.h */
nserror html_script_free(html_content *html)
{
	unsigned int i;

	for (i = 0; i != html->scripts_count; i++) {
		if (html->scripts[i].mimetype != NULL) {
			dom_string_unref(html->scripts[i].mimetype);
		}
		if (html->scripts[i].node != NULL) {
			dom_node_unref(html->scripts[i].node);
		}

		switch (html->scripts[i].type) {
		case HTML_SCRIPT_INLINE:
			if (html->scripts[i].data.string != NULL) {
				dom_string_unref(html->scripts[i].data.string);
			}
			break;
		case HTML_SCRIPT_SYNC:
			/* fallthrough */
		case HTML_SCRIPT_ASYNC:
			/* fallthrough */
		case HTML_SCRIPT_DEFER:
			if (html->scripts[i].data.handle != NULL) {
				hlcache_handle_release(
					html->scripts[i].data.handle);
			}
			break;
		}
	}
	free(html->scripts);

	return NSERROR_OK;
}
