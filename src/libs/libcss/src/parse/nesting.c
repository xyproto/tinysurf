#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "parse/nesting.h"

#define MAX_SELECTOR_PRODUCT 256

typedef struct {
	char *data;
	size_t len;
	size_t alloc;
	bool failed;
} buf;

typedef struct {
	char **items;
	size_t count;
} sel_list;

typedef struct {
	const char *src;
	size_t len;
	size_t pos;
	bool nested;
	bool failed;
} scanner;

static void buf_add(buf *b, const char *data, size_t len)
{
	if (b->failed || len == 0) {
		return;
	}
	if (b->len + len + 1 > b->alloc) {
		size_t alloc = b->alloc == 0 ? 256 : b->alloc;
		char *data2;

		while (b->len + len + 1 > alloc) {
			alloc *= 2;
		}
		data2 = realloc(b->data, alloc);
		if (data2 == NULL) {
			b->failed = true;
			return;
		}
		b->data = data2;
		b->alloc = alloc;
	}
	memcpy(b->data + b->len, data, len);
	b->len += len;
	b->data[b->len] = '\0';
}

static void buf_str(buf *b, const char *s)
{
	buf_add(b, s, strlen(s));
}

static void buf_buf(buf *b, const buf *other)
{
	if (other->failed) {
		b->failed = true;
	}
	buf_add(b, other->data, other->len);
}

static void buf_free(buf *b)
{
	free(b->data);
	b->data = NULL;
	b->len = b->alloc = 0;
}

static void sel_list_free(sel_list *list)
{
	size_t i;

	for (i = 0; i < list->count; i++) {
		free(list->items[i]);
	}
	free(list->items);
	list->items = NULL;
	list->count = 0;
}

static bool sel_list_add(sel_list *list, const char *s, size_t len)
{
	char **items;
	char *copy;

	while (len > 0 && (*s == ' ' || *s == '\t' || *s == '\n' ||
			   *s == '\r' || *s == '\f')) {
		s++;
		len--;
	}
	while (len > 0 &&
	       (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\n' ||
		s[len - 1] == '\r' || s[len - 1] == '\f')) {
		len--;
	}
	if (len == 0) {
		return true;
	}
	copy = malloc(len + 1);
	if (copy == NULL) {
		return false;
	}
	memcpy(copy, s, len);
	copy[len] = '\0';
	items = realloc(list->items, (list->count + 1) * sizeof(*items));
	if (items == NULL) {
		free(copy);
		return false;
	}
	items[list->count++] = copy;
	list->items = items;
	return true;
}

static size_t skip_string(const char *s, size_t len, size_t pos)
{
	char quote = s[pos++];

	while (pos < len && s[pos] != quote && s[pos] != '\n') {
		if (s[pos] == '\\' && pos + 1 < len) {
			pos++;
		}
		pos++;
	}
	return pos < len ? pos + 1 : pos;
}

static size_t skip_comment(const char *s, size_t len, size_t pos)
{
	pos += 2;
	while (pos + 1 < len && !(s[pos] == '*' && s[pos + 1] == '/')) {
		pos++;
	}
	return pos + 1 < len ? pos + 2 : len;
}

static bool is_comment(const char *s, size_t len, size_t pos)
{
	return pos + 1 < len && s[pos] == '/' && s[pos + 1] == '*';
}

static bool split_selectors(const char *s, size_t len, sel_list *list)
{
	size_t pos = 0, start = 0;
	int depth = 0;

	while (pos < len) {
		char c = s[pos];

		if (c == '"' || c == '\'') {
			pos = skip_string(s, len, pos);
			continue;
		}
		if (c == '\\' && pos + 1 < len) {
			pos += 2;
			continue;
		}
		if (c == '(' || c == '[') {
			depth++;
		} else if ((c == ')' || c == ']') && depth > 0) {
			depth--;
		} else if (c == ',' && depth == 0) {
			if (!sel_list_add(list, s + start, pos - start)) {
				return false;
			}
			start = pos + 1;
		}
		pos++;
	}
	return sel_list_add(list, s + start, len - start);
}

static bool has_nesting_selector(const char *s)
{
	size_t len = strlen(s), pos = 0;

	while (pos < len) {
		if (s[pos] == '"' || s[pos] == '\'') {
			pos = skip_string(s, len, pos);
			continue;
		}
		if (s[pos] == '\\' && pos + 1 < len) {
			pos += 2;
			continue;
		}
		if (s[pos] == '&') {
			return true;
		}
		pos++;
	}
	return false;
}

static void
replace_nesting_selector(buf *out, const char *s, const char *parent)
{
	size_t len = strlen(s), pos = 0, start = 0;

	while (pos < len) {
		if (s[pos] == '"' || s[pos] == '\'') {
			pos = skip_string(s, len, pos);
			continue;
		}
		if (s[pos] == '\\' && pos + 1 < len) {
			pos += 2;
			continue;
		}
		if (s[pos] == '&') {
			buf_add(out, s + start, pos - start);
			buf_str(out, parent);
			start = pos + 1;
		}
		pos++;
	}
	buf_add(out, s + start, len - start);
}

static bool resolve_selectors(const sel_list *parents,
			      const char *prelude,
			      size_t prelude_len,
			      sel_list *result)
{
	sel_list children = {NULL, 0};
	buf joined = {NULL, 0, 0, false};
	sel_list single = {NULL, 0};
	const sel_list *ctx = parents;
	size_t i, j;
	bool ok = true;

	if (!split_selectors(prelude, prelude_len, &children)) {
		sel_list_free(&children);
		return false;
	}

	if (parents != NULL && parents->count > 1 &&
	    parents->count * children.count > MAX_SELECTOR_PRODUCT) {
		buf_str(&joined, ":is(");
		for (i = 0; i < parents->count; i++) {
			if (i > 0) {
				buf_str(&joined, ",");
			}
			buf_str(&joined, parents->items[i]);
		}
		buf_str(&joined, ")");
		if (joined.failed ||
		    !sel_list_add(&single, joined.data, joined.len)) {
			ok = false;
		}
		ctx = &single;
	}

	for (j = 0; ok && j < children.count; j++) {
		const char *child = children.items[j];
		size_t count = (ctx != NULL && ctx->count > 0) ? ctx->count : 1;

		for (i = 0; ok && i < count; i++) {
			const char *parent = (ctx != NULL && ctx->count > 0)
						     ? ctx->items[i]
						     : NULL;
			buf b = {NULL, 0, 0, false};

			if (parent == NULL) {
				replace_nesting_selector(&b, child, ":root");
			} else if (has_nesting_selector(child)) {
				replace_nesting_selector(&b, child, parent);
			} else {
				buf_str(&b, parent);
				buf_str(&b, " ");
				buf_str(&b, child);
			}
			if (b.failed || !sel_list_add(result, b.data, b.len)) {
				ok = false;
			}
			buf_free(&b);
		}
	}

	buf_free(&joined);
	sel_list_free(&single);
	sel_list_free(&children);
	return ok;
}

static void skip_space_and_comments(scanner *sc)
{
	while (sc->pos < sc->len) {
		char c = sc->src[sc->pos];

		if (c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
		    c == '\f') {
			sc->pos++;
		} else if (is_comment(sc->src, sc->len, sc->pos)) {
			sc->pos = skip_comment(sc->src, sc->len, sc->pos);
		} else {
			break;
		}
	}
}

static char scan_prelude(scanner *sc, bool stop_at_close)
{
	int depth = 0;

	while (sc->pos < sc->len) {
		char c = sc->src[sc->pos];

		if (c == '"' || c == '\'') {
			sc->pos = skip_string(sc->src, sc->len, sc->pos);
			continue;
		}
		if (is_comment(sc->src, sc->len, sc->pos)) {
			sc->pos = skip_comment(sc->src, sc->len, sc->pos);
			continue;
		}
		if (c == '\\' && sc->pos + 1 < sc->len) {
			sc->pos += 2;
			continue;
		}
		if (c == '(' || c == '[') {
			depth++;
		} else if ((c == ')' || c == ']') && depth > 0) {
			depth--;
		} else if (depth == 0 && (c == '{' || c == ';' ||
					  (stop_at_close && c == '}'))) {
			return c;
		}
		sc->pos++;
	}
	return '\0';
}

static void copy_block(scanner *sc, buf *out)
{
	size_t start = sc->pos;
	int depth = 0;

	while (sc->pos < sc->len) {
		char c = sc->src[sc->pos];

		if (c == '"' || c == '\'') {
			sc->pos = skip_string(sc->src, sc->len, sc->pos);
			continue;
		}
		if (is_comment(sc->src, sc->len, sc->pos)) {
			sc->pos = skip_comment(sc->src, sc->len, sc->pos);
			continue;
		}
		if (c == '\\' && sc->pos + 1 < sc->len) {
			sc->pos += 2;
			continue;
		}
		sc->pos++;
		if (c == '{') {
			depth++;
		} else if (c == '}') {
			depth--;
			if (depth == 0) {
				break;
			}
		}
	}
	buf_add(out, sc->src + start, sc->pos - start);
	if (depth > 0) {
		buf_str(out, "}");
	}
}

static bool is_group_rule(const char *s, size_t len)
{
	static const char *const names[] = {"@media",
					    "@supports",
					    "@layer",
					    "@container",
					    "@document",
					    "@-moz-document",
					    "@scope",
					    "@starting-style"};
	size_t i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		size_t n = strlen(names[i]);

		if (len >= n && strncasecmp(s, names[i], n) == 0 &&
		    (len == n || !((s[n] >= 'a' && s[n] <= 'z') ||
				   (s[n] >= 'A' && s[n] <= 'Z') ||
				   (s[n] >= '0' && s[n] <= '9') ||
				   s[n] == '-' || s[n] == '_'))) {
			return true;
		}
	}
	return false;
}

static void parse_rule_list(scanner *sc,
			    const sel_list *parents,
			    buf *out,
			    bool nested_body);

static void parse_style_block(scanner *sc,
			      const sel_list *selectors,
			      buf *decls,
			      buf *rules)
{
	while (sc->pos < sc->len) {
		size_t start;
		char stop;

		skip_space_and_comments(sc);
		if (sc->pos >= sc->len) {
			return;
		}
		if (sc->src[sc->pos] == '}') {
			sc->pos++;
			return;
		}
		if (sc->src[sc->pos] == ';') {
			sc->pos++;
			continue;
		}

		start = sc->pos;
		if (sc->pos + 1 < sc->len && sc->src[sc->pos] == '-' &&
		    sc->src[sc->pos + 1] == '-') {
			int depth = 0;

			while (sc->pos < sc->len) {
				char c = sc->src[sc->pos];

				if (c == '"' || c == '\'') {
					sc->pos = skip_string(sc->src,
							      sc->len,
							      sc->pos);
					continue;
				}
				if (c == '{' || c == '(' || c == '[') {
					depth++;
				} else if ((c == '}' || c == ')' || c == ']') &&
					   depth > 0) {
					depth--;
				} else if (depth == 0 &&
					   (c == ';' || c == '}')) {
					break;
				}
				sc->pos++;
			}
			buf_add(decls, sc->src + start, sc->pos - start);
			buf_str(decls, ";");
			continue;
		}

		stop = scan_prelude(sc, true);
		if (stop != '{') {
			buf_add(decls, sc->src + start, sc->pos - start);
			buf_str(decls, ";");
			if (stop == ';') {
				sc->pos++;
			}
			continue;
		}

		sc->nested = true;
		if (sc->src[start] == '@') {
			if (is_group_rule(sc->src + start, sc->pos - start)) {
				buf inner_decls = {NULL, 0, 0, false};
				buf inner_rules = {NULL, 0, 0, false};
				size_t i;

				buf_add(rules,
					sc->src + start,
					sc->pos - start);
				buf_str(rules, "{");
				sc->pos++;
				parse_style_block(sc,
						  selectors,
						  &inner_decls,
						  &inner_rules);
				if (inner_decls.len > 0) {
					for (i = 0; i < selectors->count; i++) {
						if (i > 0) {
							buf_str(rules, ",");
						}
						buf_str(rules,
							selectors->items[i]);
					}
					buf_str(rules, "{");
					buf_buf(rules, &inner_decls);
					buf_str(rules, "}");
				}
				buf_buf(rules, &inner_rules);
				buf_str(rules, "}");
				buf_free(&inner_decls);
				buf_free(&inner_rules);
			} else {
				buf ignored = {NULL, 0, 0, false};

				copy_block(sc, &ignored);
				buf_free(&ignored);
			}
			continue;
		} else {
			sel_list resolved = {NULL, 0};
			buf inner_decls = {NULL, 0, 0, false};
			buf inner_rules = {NULL, 0, 0, false};
			size_t i;

			if (!resolve_selectors(selectors,
					       sc->src + start,
					       sc->pos - start,
					       &resolved)) {
				sc->failed = true;
			}
			sc->pos++;
			parse_style_block(
				sc, &resolved, &inner_decls, &inner_rules);
			if (inner_decls.len > 0 && resolved.count > 0) {
				for (i = 0; i < resolved.count; i++) {
					if (i > 0) {
						buf_str(rules, ",");
					}
					buf_str(rules, resolved.items[i]);
				}
				buf_str(rules, "{");
				buf_buf(rules, &inner_decls);
				buf_str(rules, "}");
			}
			buf_buf(rules, &inner_rules);
			buf_free(&inner_decls);
			buf_free(&inner_rules);
			sel_list_free(&resolved);
		}
	}
}

static void parse_rule_list(scanner *sc,
			    const sel_list *parents,
			    buf *out,
			    bool nested_body)
{
	while (sc->pos < sc->len) {
		size_t start;
		char stop;

		skip_space_and_comments(sc);
		if (sc->pos >= sc->len) {
			return;
		}
		if (sc->src[sc->pos] == '}') {
			sc->pos++;
			if (nested_body) {
				return;
			}
			continue;
		}

		start = sc->pos;
		stop = scan_prelude(sc, false);
		if (stop != '{') {
			buf_add(out, sc->src + start, sc->pos - start);
			if (stop == ';') {
				buf_str(out, ";");
				sc->pos++;
			}
			continue;
		}

		if (sc->src[start] == '@') {
			if (is_group_rule(sc->src + start, sc->pos - start)) {
				buf_add(out, sc->src + start, sc->pos - start);
				buf_str(out, "{");
				sc->pos++;
				parse_rule_list(sc, parents, out, true);
				buf_str(out, "}");
			} else {
				sc->pos = start;
				copy_block(sc, out);
			}
		} else {
			sel_list resolved = {NULL, 0};
			buf decls = {NULL, 0, 0, false};
			buf rules = {NULL, 0, 0, false};

			if (!split_selectors(sc->src + start,
					     sc->pos - start,
					     &resolved)) {
				sc->failed = true;
			}
			buf_add(out, sc->src + start, sc->pos - start);
			sc->pos++;
			parse_style_block(sc, &resolved, &decls, &rules);
			buf_str(out, "{");
			buf_buf(out, &decls);
			buf_str(out, "}");
			buf_buf(out, &rules);
			buf_free(&decls);
			buf_free(&rules);
			sel_list_free(&resolved);
		}
	}
}

css_error css__nesting_flatten(const uint8_t *data,
			       size_t len,
			       uint8_t **out,
			       size_t *out_len)
{
	scanner sc = {(const char *)data, len, 0, false, false};
	buf result = {NULL, 0, 0, false};

	*out = NULL;
	*out_len = 0;

	if (memchr(data, '\0', len) != NULL) {
		return CSS_OK;
	}

	parse_rule_list(&sc, NULL, &result, false);

	if (result.failed || sc.failed) {
		buf_free(&result);
		return CSS_NOMEM;
	}
	if (!sc.nested) {
		buf_free(&result);
		return CSS_OK;
	}

	*out = (uint8_t *)result.data;
	*out_len = result.len;
	return CSS_OK;
}
