/*
 * This file is part of libdom.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2007 John-Mark Bell <jmb@netsurf-browser.org>
 * Copyright 2009 Bo Yang <struggleyb.nku@gmail.com>
 */

#include <assert.h>
#include <stdlib.h>

#include <libwapcaplet/libwapcaplet.h>

#include <dom/core/node.h>
#include <dom/core/document.h>
#include <dom/core/element.h>
#include <dom/core/nodelist.h>
#include <dom/core/string.h>

#include "core/document.h"
#include "core/node.h"
#include "core/nodelist.h"

#include "utils/utils.h"

/**
 * DOM node list
 */
struct dom_nodelist {
	dom_document *owner; /**< Owning document */

	dom_node_internal *root;
	/**< Root of applicable subtree */

	nodelist_type type; /**< Type of this list */

	union {
		struct {
			dom_string *name;
			/**< Tag name to match */
			bool any_name; /**< The name is '*' */
		} n;
		struct {
			bool any_namespace; /**< The namespace is '*' */
			bool any_localname; /**< The localname is '*' */
			dom_string *namespace; /**< Namespace */
			dom_string *localname; /**< Localname */
		} ns; /**< Data for namespace matching */
		struct {
			dom_string *names;
			lwc_string **classes;
			uint32_t n_classes;
		} c;
	} data;

	uint64_t version;
	dom_node_internal *cursor;
	uint32_t cursor_index;
	uint32_t length;
	bool length_known;

	uint32_t refcnt; /**< Reference count */
};

static uint64_t tree_version = 1;

void _dom_nodelist_tree_changed(void)
{
	tree_version++;
}

static void _dom_nodelist_free_classes(dom_nodelist *l)
{
	for (uint32_t i = 0; i < l->data.c.n_classes; i++)
		lwc_string_unref(l->data.c.classes[i]);
	free(l->data.c.classes);
	dom_string_unref(l->data.c.names);
}

static bool _dom_nodelist_is_space(char c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r';
}

static dom_exception
_dom_nodelist_parse_classes(dom_nodelist *l, dom_string *names)
{
	const char *data = dom_string_data(names);
	size_t len = dom_string_byte_length(names);
	size_t pos = 0;

	l->data.c.names = dom_string_ref(names);
	l->data.c.classes = NULL;
	l->data.c.n_classes = 0;

	while (pos < len) {
		size_t start;
		lwc_string **classes;

		while (pos < len && _dom_nodelist_is_space(data[pos]))
			pos++;
		if (pos == len)
			break;
		start = pos;
		while (pos < len && !_dom_nodelist_is_space(data[pos]))
			pos++;

		classes = realloc(l->data.c.classes,
				  (l->data.c.n_classes + 1) * sizeof(*classes));
		if (classes == NULL) {
			_dom_nodelist_free_classes(l);
			return DOM_NO_MEM_ERR;
		}
		l->data.c.classes = classes;
		if (lwc_intern_string(data + start,
				      pos - start,
				      &classes[l->data.c.n_classes]) !=
		    lwc_error_ok) {
			_dom_nodelist_free_classes(l);
			return DOM_NO_MEM_ERR;
		}
		l->data.c.n_classes++;
	}

	return DOM_NO_ERR;
}

static bool
_dom_nodelist_class_match(dom_nodelist *list, dom_node_internal *cur)
{
	if (cur->type != DOM_ELEMENT_NODE || list->data.c.n_classes == 0)
		return false;

	for (uint32_t i = 0; i < list->data.c.n_classes; i++) {
		bool match = false;
		if (dom_element_has_class((dom_element *)cur,
					  list->data.c.classes[i],
					  &match) != DOM_NO_ERR ||
		    match == false)
			return false;
	}

	return true;
}

static bool _dom_nodelist_name_match(dom_string *wanted,
				     dom_string *name,
				     bool any,
				     bool caseless)
{
	if (any) {
		return true;
	}
	if (wanted == NULL || name == NULL) {
		return wanted == name;
	}
	return caseless ? dom_string_caseless_isequal(name, wanted)
			: dom_string_isequal(name, wanted);
}

static bool _dom_nodelist_includes(dom_nodelist *list, dom_node_internal *cur)
{
	bool caseless = list->type == DOM_NODELIST_BY_NAME_CASELESS ||
			list->type == DOM_NODELIST_BY_NAMESPACE_CASELESS;

	switch (list->type) {
	case DOM_NODELIST_CHILDREN:
		return true;
	case DOM_NODELIST_BY_NAME:
	case DOM_NODELIST_BY_NAME_CASELESS:
		return cur->type == DOM_ELEMENT_NODE &&
		       _dom_nodelist_name_match(list->data.n.name,
						cur->name,
						list->data.n.any_name,
						caseless);
	case DOM_NODELIST_BY_NAMESPACE:
	case DOM_NODELIST_BY_NAMESPACE_CASELESS:
		return cur->type == DOM_ELEMENT_NODE &&
		       _dom_nodelist_name_match(list->data.ns.namespace,
						cur->namespace,
						list->data.ns.any_namespace,
						caseless) &&
		       _dom_nodelist_name_match(list->data.ns.localname,
						cur->name,
						list->data.ns.any_localname,
						caseless);
	case DOM_NODELIST_BY_CLASS:
		return _dom_nodelist_class_match(list, cur);
	}

	return false;
}

static dom_node_internal *
_dom_nodelist_following(dom_nodelist *list, dom_node_internal *cur)
{
	if (list->type == DOM_NODELIST_CHILDREN) {
		return cur->next;
	}
	if (cur->first_child != NULL) {
		return cur->first_child;
	}
	while (cur->next == NULL) {
		cur = cur->parent;
		if (cur == NULL || cur == list->root) {
			return NULL;
		}
	}
	return cur->next;
}

static dom_node_internal *
_dom_nodelist_preceding(dom_nodelist *list, dom_node_internal *cur)
{
	if (list->type == DOM_NODELIST_CHILDREN) {
		return cur->previous;
	}
	if (cur->previous == NULL) {
		return cur->parent == list->root ? NULL : cur->parent;
	}
	cur = cur->previous;
	while (cur->last_child != NULL) {
		cur = cur->last_child;
	}
	return cur;
}

static void _dom_nodelist_validate(dom_nodelist *list)
{
	if (list->version != tree_version) {
		list->version = tree_version;
		list->cursor = NULL;
		list->length_known = false;
	}
}

/**
 * Create a nodelist
 *
 * \param doc        Owning document
 * \param type	     The type of the NodeList
 * \param root       Root node of subtree that list applies to
 * \param tagname    Name of nodes in list (or NULL)
 * \param namespace  Namespace part of nodes in list (or NULL)
 * \param localname  Local part of nodes in list (or NULL)
 * \param list       Pointer to location to receive list
 * \return DOM_NO_ERR on success, DOM_NO_MEM_ERR on memory exhaustion
 *
 * ::root must be a node owned by ::doc
 *
 * The returned list will already be referenced, so the client need not
 * do so explicitly. The client must unref the list once finished with it.
 */
dom_exception _dom_nodelist_create(dom_document *doc,
				   nodelist_type type,
				   dom_node_internal *root,
				   dom_string *tagname,
				   dom_string *namespace,
				   dom_string *localname,
				   dom_nodelist **list)
{
	dom_nodelist *l;

	l = malloc(sizeof(dom_nodelist));
	if (l == NULL)
		return DOM_NO_MEM_ERR;

	dom_node_ref(doc);
	l->owner = doc;

	dom_node_ref(root);
	l->root = root;

	l->type = type;

	if (type == DOM_NODELIST_BY_NAME ||
	    type == DOM_NODELIST_BY_NAME_CASELESS) {
		assert(tagname != NULL);
		l->data.n.any_name = false;
		if (dom_string_byte_length(tagname) == 1) {
			const char *ch = dom_string_data(tagname);
			if (*ch == '*') {
				l->data.n.any_name = true;
			}
		}

		l->data.n.name = dom_string_ref(tagname);
	} else if (type == DOM_NODELIST_BY_NAMESPACE ||
		   type == DOM_NODELIST_BY_NAMESPACE_CASELESS) {
		l->data.ns.any_localname = false;
		l->data.ns.any_namespace = false;
		if (localname != NULL) {
			if (dom_string_byte_length(localname) == 1) {
				const char *ch = dom_string_data(localname);
				if (*ch == '*') {
					l->data.ns.any_localname = true;
				}
			}
			dom_string_ref(localname);
		}
		if (namespace != NULL) {
			if (dom_string_byte_length(namespace) == 1) {
				const char *ch = dom_string_data(namespace);
				if (*ch == '*') {
					l->data.ns.any_namespace = true;
				}
			}
			dom_string_ref(namespace);
		}

		l->data.ns.namespace = namespace;
		l->data.ns.localname = localname;
	}

	if (type == DOM_NODELIST_BY_CLASS) {
		assert(tagname != NULL);
		if (_dom_nodelist_parse_classes(l, tagname) != DOM_NO_ERR) {
			dom_node_unref(root);
			dom_node_unref(doc);
			free(l);
			return DOM_NO_MEM_ERR;
		}
	}

	l->version = 0;
	l->cursor = NULL;
	l->cursor_index = 0;
	l->length = 0;
	l->length_known = false;
	l->refcnt = 1;

	*list = l;

	return DOM_NO_ERR;
}

/**
 * Claim a reference on a DOM node list
 *
 * \param list  The list to claim a reference on
 */
void dom_nodelist_ref(dom_nodelist *list)
{
	assert(list != NULL);
	list->refcnt++;
}

/**
 * Release a reference on a DOM node list
 *
 * \param list  The list to release the reference from
 *
 * If the reference count reaches zero, any memory claimed by the
 * list will be released
 */
void dom_nodelist_unref(dom_nodelist *list)
{
	if (list == NULL)
		return;

	if (--list->refcnt == 0) {
		dom_node_internal *owner = (dom_node_internal *)list->owner;
		switch (list->type) {
		case DOM_NODELIST_CHILDREN:
			/* Nothing to do */
			break;
		case DOM_NODELIST_BY_NAMESPACE:
		case DOM_NODELIST_BY_NAMESPACE_CASELESS:
			if (list->data.ns.namespace != NULL)
				dom_string_unref(list->data.ns.namespace);
			if (list->data.ns.localname != NULL)
				dom_string_unref(list->data.ns.localname);
			break;
		case DOM_NODELIST_BY_NAME:
		case DOM_NODELIST_BY_NAME_CASELESS:
			assert(list->data.n.name != NULL);
			dom_string_unref(list->data.n.name);
			break;
		case DOM_NODELIST_BY_CLASS:
			_dom_nodelist_free_classes(list);
			break;
		}

		dom_node_unref(list->root);

		/* Remove list from document */
		_dom_document_remove_nodelist(list->owner, list);

		/* Destroy the list object */
		free(list);

		/* And release our reference on the owning document
		 * This must be last as, otherwise, it's possible that
		 * the document is destroyed before we are */
		dom_node_unref(owner);
	}
}

/**
 * Retrieve the length of a node list
 *
 * \param list    List to retrieve length of
 * \param length  Pointer to location to receive length
 * \return DOM_NO_ERR.
 */
dom_exception dom_nodelist_get_length(dom_nodelist *list, uint32_t *length)
{
	dom_node_internal *cur;
	uint32_t len = 0;

	_dom_nodelist_validate(list);

	if (!list->length_known) {
		cur = list->root->first_child;
		if (list->cursor != NULL) {
			len = list->cursor_index + 1;
			cur = _dom_nodelist_following(list, list->cursor);
		}
		while (cur != NULL) {
			if (_dom_nodelist_includes(list, cur)) {
				len++;
			}
			cur = _dom_nodelist_following(list, cur);
		}
		list->length = len;
		list->length_known = true;
	}

	*length = list->length;

	return DOM_NO_ERR;
}

/**
 * Retrieve an item from a node list
 *
 * \param list   The list to retrieve the item from
 * \param index  The list index to retrieve
 * \param node   Pointer to location to receive item
 * \return DOM_NO_ERR.
 *
 * ::index is a zero-based index into ::list.
 * ::index lies in the range [0, length-1]
 *
 * The returned node will have had its reference count increased. The client
 * should unref the node once it has finished with it.
 *
 * NOTE: If \ref node contains a node pointer already, it will *NOT* be
 * unreffed.  Managing the lifetime of that is up to the caller.
 */
dom_exception
_dom_nodelist_item(dom_nodelist *list, uint32_t index, dom_node **node)
{
	dom_node_internal *cur;
	uint32_t at = 0;

	_dom_nodelist_validate(list);

	*node = NULL;
	if (list->length_known && index >= list->length) {
		return DOM_NO_ERR;
	}

	cur = list->cursor;
	if (cur != NULL && index < list->cursor_index &&
	    list->cursor_index - index <= index) {
		at = list->cursor_index;
		while (cur != NULL && at > index) {
			cur = _dom_nodelist_preceding(list, cur);
			if (cur != NULL && _dom_nodelist_includes(list, cur)) {
				at--;
			}
		}
	} else {
		if (cur != NULL && index >= list->cursor_index) {
			at = list->cursor_index;
		} else {
			cur = list->root->first_child;
			while (cur != NULL &&
			       !_dom_nodelist_includes(list, cur)) {
				cur = _dom_nodelist_following(list, cur);
			}
		}
		while (cur != NULL && at < index) {
			cur = _dom_nodelist_following(list, cur);
			if (cur != NULL && _dom_nodelist_includes(list, cur)) {
				at++;
			}
		}
	}

	if (cur != NULL) {
		list->cursor = cur;
		list->cursor_index = index;
		dom_node_ref(cur);
	}
	*node = (dom_node *)cur;

	return DOM_NO_ERR;
}

/**
 * Match a nodelist instance against a set of nodelist creation parameters
 *
 * \param list       List to match
 * \param type	     The type of the NodeList
 * \param root       Root node of subtree that list applies to
 * \param tagname    Name of nodes in list (or NULL)
 * \param namespace  Namespace part of nodes in list (or NULL)
 * \param localname  Local part of nodes in list (or NULL)
 * \return true if list matches, false otherwise
 */
bool _dom_nodelist_match(dom_nodelist *list,
			 nodelist_type type,
			 dom_node_internal *root,
			 dom_string *tagname,
			 dom_string *namespace,
			 dom_string *localname)
{
	if (list->root != root)
		return false;

	if (list->type != type)
		return false;

	switch (list->type) {
	case DOM_NODELIST_CHILDREN:
		return true;
	case DOM_NODELIST_BY_NAME:
		return dom_string_isequal(list->data.n.name, tagname);
	case DOM_NODELIST_BY_NAMESPACE:
		return dom_string_isequal(list->data.ns.namespace, namespace) &&
		       dom_string_isequal(list->data.ns.localname, localname);
	case DOM_NODELIST_BY_NAME_CASELESS:
		return dom_string_caseless_isequal(list->data.n.name, tagname);
	case DOM_NODELIST_BY_NAMESPACE_CASELESS:
		return dom_string_caseless_isequal(list->data.ns.namespace,
						   namespace) &&
		       dom_string_caseless_isequal(list->data.ns.localname,
						   localname);
	case DOM_NODELIST_BY_CLASS:
		return dom_string_isequal(list->data.c.names, tagname);
	}

	return false;
}

/**
 * Test whether the two NodeList are equal
 *
 * \param l1  One list
 * \param l2  The other list
 * \reutrn true for equal, false otherwise.
 */
bool _dom_nodelist_equal(dom_nodelist *l1, dom_nodelist *l2)
{
	return _dom_nodelist_match(l1,
				   l1->type,
				   l2->root,
				   l2->data.n.name,
				   l2->data.ns.namespace,
				   l2->data.ns.localname);
}
