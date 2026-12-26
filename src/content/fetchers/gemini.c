/*
 * Copyright 2026 Alexander F. Rødseth
 *
 * This file is part of TinySurf.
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

#include "utils/inet.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include <curl/curl.h>
#include <libwapcaplet/libwapcaplet.h>
#include <nsutils/time.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>

#include "tinysurf/inttypes.h"
#include "utils/corestrings.h"
#include "utils/errors.h"
#include "utils/log.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/ring.h"
#include "utils/string.h"
#include "utils/utils.h"
#include "tinysurf/ssl_certs.h"

#include "content/fetch.h"
#include "content/fetchers.h"
#include "content/fetchers/curl.h"
#include "content/fetchers/gemini.h"
#include "content/urldb.h"

#ifdef _WIN32
#define timegm _mkgmtime
#endif

#define GEMINI_PORT "1965"
#define GEMINI_MAX_REQUEST 1024
#define GEMINI_MAX_HEADER 1029
#define GEMINI_IDLE_MS 60000
#define GEMINI_READS_PER_POLL 16
#define GEMINI_TITLE_WINDOW 4096
#define GEMINI_INPUT "gemini-input="
#define GEMINI_FINGERPRINT 32

struct buffer {
	char *data;
	size_t len;
	size_t size;
	bool failed;
};

struct known_host {
	struct known_host *next;
	char *name;
	unsigned char fingerprint[GEMINI_FINGERPRINT];
	time_t expires;
};

enum gemini_state {
	GEMINI_WAITING,
	GEMINI_QUEUED,
	GEMINI_CONNECTING,
	GEMINI_SENDING,
	GEMINI_HEADER,
	GEMINI_BODY
};

struct gemini_fetch {
	struct fetch *parent;
	nsurl *url;
	bool only_2xx;
	bool aborted;
	bool locked;
	enum gemini_state state;
	CURL *curl;
	char *host;
	char *request;
	size_t request_len;
	size_t request_sent;
	uint64_t last_activity;

	X509 *cert;
	bool cert_refused;

	char header[GEMINI_MAX_HEADER + 1];
	size_t header_len;

	bool gemtext;
	bool preformatted;
	bool list;
	bool started;
	struct buffer line;
	struct buffer html;
	char *title;

	struct gemini_fetch *r_next, *r_prev;
};

static struct gemini_fetch *ring;
static CURLM *gemini_multi;
static struct known_host *known_hosts;
static bool known_hosts_loaded;

static void buffer_add(struct buffer *b, const char *data, size_t len)
{
	if (b->failed) {
		return;
	}
	if (b->len + len + 1 > b->size) {
		size_t size = (b->len + len + 1) * 2;
		char *grown = realloc(b->data, size);
		if (grown == NULL) {
			b->failed = true;
			return;
		}
		b->data = grown;
		b->size = size;
	}
	memcpy(b->data + b->len, data, len);
	b->len += len;
	b->data[b->len] = '\0';
}

static void buffer_str(struct buffer *b, const char *s)
{
	buffer_add(b, s, strlen(s));
}

static void buffer_escaped(struct buffer *b, const char *s)
{
	for (; *s != '\0'; s++) {
		switch (*s) {
		case '&':
			buffer_str(b, "&amp;");
			break;
		case '<':
			buffer_str(b, "&lt;");
			break;
		case '>':
			buffer_str(b, "&gt;");
			break;
		case '"':
			buffer_str(b, "&quot;");
			break;
		default:
			buffer_add(b, s, 1);
		}
	}
}

static char *known_hosts_path(void)
{
	const char *jar = nsoption_charp(cookie_jar);
	const char *slash;
	char *path;
	size_t len;

	if (jar == NULL || (slash = strrchr(jar, '/')) == NULL) {
		return NULL;
	}
	len = slash - jar + 1;
	path = malloc(len + sizeof("GeminiHosts"));
	if (path != NULL) {
		memcpy(path, jar, len);
		strcpy(path + len, "GeminiHosts");
	}
	return path;
}

static struct known_host *known_host_find(const char *name)
{
	struct known_host *h;

	for (h = known_hosts; h != NULL; h = h->next) {
		if (strcmp(h->name, name) == 0) {
			break;
		}
	}
	return h;
}

static struct known_host *known_host_add(const char *name)
{
	struct known_host *h = calloc(1, sizeof(*h));

	if (h == NULL || (h->name = strdup(name)) == NULL) {
		free(h);
		return NULL;
	}
	h->next = known_hosts;
	known_hosts = h;
	return h;
}

static void known_hosts_load(void)
{
	char name[300], hex[2 * GEMINI_FINGERPRINT + 1];
	long long expires;
	char *path;
	FILE *fp;

	if (known_hosts_loaded) {
		return;
	}
	known_hosts_loaded = true;
	path = known_hosts_path();
	if (path == NULL) {
		return;
	}
	fp = fopen(path, "r");
	free(path);
	if (fp == NULL) {
		return;
	}
	while (fscanf(fp, "%299s %64s %lld", name, hex, &expires) == 3) {
		struct known_host *h;
		unsigned char fingerprint[GEMINI_FINGERPRINT];
		int i;

		for (i = 0; i < GEMINI_FINGERPRINT; i++) {
			if (sscanf(hex + 2 * i, "%2hhx", &fingerprint[i]) !=
			    1) {
				break;
			}
		}
		if (i < GEMINI_FINGERPRINT || known_host_find(name) != NULL ||
		    (h = known_host_add(name)) == NULL) {
			continue;
		}
		memcpy(h->fingerprint, fingerprint, sizeof(fingerprint));
		h->expires = expires;
	}
	fclose(fp);
}

static void known_hosts_save(void)
{
	char *path = known_hosts_path();
	char *temp;
	struct known_host *h;
	FILE *fp;
	bool ok;

	if (path == NULL) {
		return;
	}
	temp = malloc(strlen(path) + sizeof(".new"));
	if (temp == NULL) {
		free(path);
		return;
	}
	sprintf(temp, "%s.new", path);
	fp = fopen(temp, "w");
	if (fp != NULL) {
		for (h = known_hosts; h != NULL; h = h->next) {
			fprintf(fp, "%s ", h->name);
			for (int i = 0; i < GEMINI_FINGERPRINT; i++) {
				fprintf(fp, "%02x", h->fingerprint[i]);
			}
			fprintf(fp, " %lld\n", (long long)h->expires);
		}
		ok = ferror(fp) == 0;
		ok = fclose(fp) == 0 && ok;
		if (!ok || rename(temp, path) != 0) {
			NSLOG(tinysurf, WARNING, "Could not save %s", path);
			remove(temp);
		}
	}
	free(temp);
	free(path);
}

static time_t cert_expires(X509 *cert)
{
	struct tm tm;

	if (ASN1_TIME_to_tm(X509_get0_notAfter(cert), &tm) != 1) {
		return (time_t)INT32_MAX;
	}
	return timegm(&tm);
}

static int gemini_verify(X509_STORE_CTX *ctx, void *pw)
{
	struct gemini_fetch *f = pw;
	X509 *cert = X509_STORE_CTX_get0_cert(ctx);
	unsigned char fingerprint[EVP_MAX_MD_SIZE];
	unsigned int len;
	struct known_host *h;

	if (cert == NULL ||
	    X509_pubkey_digest(cert, EVP_sha256(), fingerprint, &len) != 1 ||
	    len != GEMINI_FINGERPRINT) {
		return 0;
	}
	if (f->cert == NULL && X509_up_ref(cert) == 1) {
		f->cert = cert;
	}

	known_hosts_load();
	h = known_host_find(f->host);
	if (h != NULL && memcmp(h->fingerprint, fingerprint, len) == 0) {
		if (h->expires != cert_expires(cert)) {
			h->expires = cert_expires(cert);
			known_hosts_save();
		}
		return 1;
	}
	if (h != NULL && h->expires > time(NULL)) {
		if (!urldb_get_cert_permissions(f->url)) {
			f->cert_refused = true;
			X509_STORE_CTX_set_error(ctx, X509_V_ERR_CERT_REJECTED);
			return 0;
		}
		urldb_set_cert_permissions(f->url, false);
	}
	if (h == NULL && (h = known_host_add(f->host)) == NULL) {
		return 0;
	}
	memcpy(h->fingerprint, fingerprint, len);
	h->expires = cert_expires(cert);
	known_hosts_save();
	return 1;
}

static CURLcode gemini_sslctx(CURL *curl, void *ctx, void *pw)
{
	SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
	SSL_CTX_set_cert_verify_callback(ctx, gemini_verify, pw);
	return CURLE_OK;
}

static void gemini_send(struct gemini_fetch *f, const fetch_msg *msg)
{
	f->locked = true;
	fetch_send_callback(msg, f->parent);
	f->locked = false;
}

static void gemini_error(struct gemini_fetch *f, const char *error)
{
	fetch_msg msg = {.type = FETCH_ERROR};

	msg.data.error = error;
	gemini_send(f, &msg);
}

static void gemini_data(struct gemini_fetch *f, const char *data, size_t len)
{
	fetch_msg msg = {.type = FETCH_DATA};

	if (f->aborted || len == 0) {
		return;
	}
	msg.data.header_or_data.buf = (const uint8_t *)data;
	msg.data.header_or_data.len = len;
	gemini_send(f, &msg);
}

static void
gemini_content_type(struct gemini_fetch *f, const char *type, const char *extra)
{
	char header[GEMINI_MAX_HEADER + 64];
	fetch_msg msg = {.type = FETCH_HEADER};

	if (f->aborted) {
		return;
	}
	snprintf(header, sizeof(header), "Content-Type: %s%s", type, extra);
	msg.data.header_or_data.buf = (const uint8_t *)header;
	msg.data.header_or_data.len = strlen(header);
	gemini_send(f, &msg);
}

static void gemini_page_top(struct buffer *b, const char *title)
{
	buffer_str(b,
		   "<!DOCTYPE html>\n<html><head><style>"
		   "body{max-width:44em;margin:1em auto;padding:0 1em;"
		   "line-height:1.5}"
		   "p{margin:0}pre{overflow:auto;line-height:1.2}"
		   "blockquote{margin:0 0 0 .5em;padding-left:1em;"
		   "border-left:3px solid #888}"
		   "</style><title>");
	buffer_escaped(b, title);
	buffer_str(b, "</title></head><body>\n");
}

static void gemini_flush(struct gemini_fetch *f, bool end)
{
	struct buffer top = {0};

	if (f->html.failed) {
		return;
	}
	if (!f->started) {
		if (!end && f->title == NULL &&
		    f->html.len < GEMINI_TITLE_WINDOW) {
			return;
		}
		f->started = true;
		gemini_page_top(&top,
				f->title != NULL ? f->title
						 : nsurl_access(f->url));
		if (!top.failed) {
			gemini_data(f, top.data, top.len);
		}
		free(top.data);
	}
	gemini_data(f, f->html.data, f->html.len);
	f->html.len = 0;
}

static bool gemini_scheme_is(const nsurl *url, const char *name)
{
	lwc_string *scheme = nsurl_get_component(url, NSURL_SCHEME);
	bool match;

	if (scheme == NULL) {
		return false;
	}
	match = strcmp(lwc_string_data(scheme), name) == 0;
	lwc_string_unref(scheme);
	return match;
}

static bool gemini_link_allowed(const nsurl *url)
{
	static const char *const internal[] = {
		"about", "data", "file", "javascript", "resource", "x-ns-css"};

	for (size_t i = 0; i < NOF_ELEMENTS(internal); i++) {
		if (gemini_scheme_is(url, internal[i])) {
			return false;
		}
	}
	return true;
}

static void gemini_link(struct buffer *b,
			nsurl *base,
			const char *target,
			const char *label)
{
	nsurl *url;

	if (label == NULL || *label == '\0') {
		label = target;
	}
	buffer_str(b, "<p>");
	if (nsurl_join(base, target, &url) == NSERROR_OK) {
		if (gemini_link_allowed(url)) {
			buffer_str(b, "&rarr; <a href=\"");
			buffer_escaped(b, nsurl_access(url));
			buffer_str(b, "\">");
			buffer_escaped(b, label);
			buffer_str(b, "</a></p>\n");
			nsurl_unref(url);
			return;
		}
		nsurl_unref(url);
	}
	buffer_escaped(b, label);
	buffer_str(b, "</p>\n");
}

static char *skip_space(char *s)
{
	while (*s == ' ' || *s == '\t') {
		s++;
	}
	return s;
}

static void
gemini_element(struct buffer *b, const char *tag, const char *content)
{
	buffer_str(b, "<");
	buffer_str(b, tag);
	buffer_str(b, ">");
	buffer_escaped(b, content);
	buffer_str(b, "</");
	buffer_str(b, tag);
	buffer_str(b, ">\n");
}

static void gemini_line(struct gemini_fetch *f, char *line)
{
	struct buffer *b = &f->html;
	size_t len = strlen(line);

	if (len > 0 && line[len - 1] == '\r') {
		line[len - 1] = '\0';
	}
	if (strncmp(line, "```", 3) != 0 && f->preformatted) {
		buffer_escaped(b, line);
		buffer_str(b, "\n");
		return;
	}
	if (f->list && strncmp(line, "* ", 2) != 0) {
		buffer_str(b, "</ul>\n");
		f->list = false;
	}
	if (strncmp(line, "```", 3) == 0) {
		f->preformatted = !f->preformatted;
		buffer_str(b, f->preformatted ? "<pre>\n" : "</pre>\n");
	} else if (strncmp(line, "=>", 2) == 0) {
		char *target = skip_space(line + 2);
		char *label = target + strcspn(target, " \t");

		if (*label != '\0') {
			*label++ = '\0';
			label = skip_space(label);
		}
		if (*target != '\0') {
			gemini_link(b, f->url, target, label);
		}
	} else if (strncmp(line, "###", 3) == 0) {
		gemini_element(b, "h3", skip_space(line + 3));
	} else if (strncmp(line, "##", 2) == 0) {
		gemini_element(b, "h2", skip_space(line + 2));
	} else if (line[0] == '#') {
		char *heading = skip_space(line + 1);

		if (f->title == NULL && !f->started) {
			f->title = strdup(heading);
		}
		gemini_element(b, "h1", heading);
	} else if (strncmp(line, "* ", 2) == 0) {
		if (!f->list) {
			buffer_str(b, "<ul>\n");
			f->list = true;
		}
		gemini_element(b, "li", line + 2);
	} else if (line[0] == '>') {
		gemini_element(b, "blockquote", skip_space(line + 1));
	} else if (*skip_space(line) == '\0') {
		buffer_str(b, "<br>\n");
	} else {
		gemini_element(b, "p", line);
	}
}

static void gemini_gemtext(struct gemini_fetch *f, const char *data, size_t len)
{
	while (len > 0) {
		const char *end = memchr(data, '\n', len);
		size_t part = end != NULL ? (size_t)(end - data) : len;

		buffer_add(&f->line, data, part);
		if (end == NULL) {
			break;
		}
		if (f->line.data != NULL && !f->line.failed) {
			gemini_line(f, f->line.data);
		}
		f->line.len = 0;
		data += part + 1;
		len -= part + 1;
	}
	gemini_flush(f, false);
}

static void gemini_finish(struct gemini_fetch *f)
{
	fetch_msg msg = {.type = FETCH_FINISHED};

	if (f->gemtext) {
		if (f->line.len > 0 && !f->line.failed) {
			gemini_line(f, f->line.data);
		}
		if (f->preformatted) {
			buffer_str(&f->html, "</pre>\n");
		}
		if (f->list) {
			buffer_str(&f->html, "</ul>\n");
		}
		buffer_str(&f->html, "</body></html>\n");
		gemini_flush(f, true);
	}
	if (!f->aborted && (f->line.failed || f->html.failed)) {
		gemini_error(f, "Not enough memory for this page");
	} else if (!f->aborted) {
		gemini_send(f, &msg);
	}
}

static void gemini_page(struct gemini_fetch *f, long code, struct buffer *page)
{
	fetch_msg msg = {.type = FETCH_FINISHED};

	buffer_str(page, "</body></html>\n");
	if (page->failed) {
		gemini_error(f, "Not enough memory for this page");
		return;
	}
	fetch_set_http_code(f->parent, code);
	gemini_content_type(f, "text/html; charset=utf-8", "");
	gemini_data(f, page->data, page->len);
	if (!f->aborted) {
		gemini_send(f, &msg);
	}
}

static void
gemini_input_page(struct gemini_fetch *f, const char *prompt, bool secret)
{
	struct buffer page = {0};
	const char *url = nsurl_access(f->url);

	gemini_page_top(&page, prompt);
	gemini_element(&page, "h1", prompt);
	buffer_str(&page, "<form method=\"get\" action=\"");
	{
		char *action = strndup(url, strcspn(url, "?#"));
		buffer_escaped(&page, action != NULL ? action : "");
		free(action);
	}
	buffer_str(&page, "\"><input type=\"");
	buffer_str(&page, secret ? "password" : "text");
	buffer_str(&page,
		   "\" name=\"gemini-input\" size=\"40\" autofocus> "
		   "<input type=\"submit\" value=\"Send\"></form>\n");
	gemini_page(f, 200, &page);
	free(page.data);
}

static void gemini_message_page(struct gemini_fetch *f,
				long code,
				const char *title,
				const char *text)
{
	struct buffer page = {0};

	if (f->only_2xx) {
		gemini_error(f, title);
		return;
	}
	gemini_page_top(&page, title);
	gemini_element(&page, "h1", title);
	gemini_element(&page, "p", text);
	gemini_page(f, code, &page);
	free(page.data);
}

static void gemini_redirect(struct gemini_fetch *f, const char *target)
{
	struct buffer page = {0};
	fetch_msg msg = {.type = FETCH_REDIRECT};
	nsurl *url;

	if (nsurl_join(f->url, target, &url) != NSERROR_OK) {
		gemini_error(f, "The redirect is not a valid address");
		return;
	}
	if (gemini_scheme_is(url, "gemini")) {
		fetch_set_http_code(f->parent, 302);
		msg.data.redirect = nsurl_access(url);
		gemini_send(f, &msg);
	} else if (f->only_2xx) {
		gemini_error(f, "Redirect away from Gemini");
	} else {
		gemini_page_top(&page, "This page has moved");
		gemini_element(&page, "h1", "This page has moved");
		gemini_element(&page,
			       "p",
			       "The new address is outside Gemini:");
		gemini_link(&page, f->url, target, NULL);
		gemini_page(f, 200, &page);
		free(page.data);
	}
	nsurl_unref(url);
}

static bool gemini_header(struct gemini_fetch *f)
{
	char *meta = f->header + 2;
	const char *charset;

	if (!isdigit((unsigned char)f->header[0]) ||
	    !isdigit((unsigned char)f->header[1]) ||
	    (*meta != '\0' && *meta != ' ')) {
		gemini_error(f, "The server did not reply with Gemini");
		return false;
	}
	meta = skip_space(meta);
	for (char *c = meta; *c != '\0'; c++) {
		if (iscntrl((unsigned char)*c)) {
			*c = ' ';
		}
	}

	switch (f->header[0]) {
	case '1':
		gemini_input_page(f, meta, f->header[1] == '1');
		return false;
	case '2':
		break;
	case '3':
		gemini_redirect(f, meta);
		return false;
	case '4':
		gemini_message_page(f, 503, "Try again later", meta);
		return false;
	case '5':
		if (f->header[1] == '1') {
			gemini_message_page(f, 404, "Page not found", meta);
		} else {
			gemini_message_page(
				f, 500, "The page could not be shown", meta);
		}
		return false;
	case '6':
		gemini_message_page(
			f,
			403,
			"This page needs a client certificate",
			"TinySurf does not support client certificates for "
			"Gemini yet.");
		return false;
	default:
		gemini_error(f, "Unknown Gemini status");
		return false;
	}

	fetch_set_http_code(f->parent, 200);
	if (*meta == '\0' ||
	    (strncasecmp(meta, "text/gemini", 11) == 0 &&
	     (meta[11] == '\0' || meta[11] == ';' || meta[11] == ' '))) {
		charset = strcasestr(meta, "charset=");
		f->gemtext = true;
		gemini_content_type(f,
				    "text/html; ",
				    charset != NULL ? charset
						    : "charset=utf-8");
	} else if (strncasecmp(meta, "text/", 5) == 0 &&
		   strcasestr(meta, "charset=") == NULL) {
		gemini_content_type(f, meta, "; charset=utf-8");
	} else {
		gemini_content_type(f, meta, "");
	}
	return !f->aborted;
}

static bool
gemini_received(struct gemini_fetch *f, const char *data, size_t len)
{
	if (f->state == GEMINI_HEADER) {
		while (len > 0 && f->state == GEMINI_HEADER) {
			if (*data == '\n') {
				if (f->header_len > 0 &&
				    f->header[f->header_len - 1] == '\r') {
					f->header_len--;
				}
				f->header[f->header_len] = '\0';
				if (!gemini_header(f)) {
					return false;
				}
				f->state = GEMINI_BODY;
			} else if (f->header_len == GEMINI_MAX_HEADER) {
				gemini_error(
					f,
					"The server did not reply with Gemini");
				return false;
			} else {
				f->header[f->header_len++] = *data;
			}
			data++;
			len--;
		}
	}
	if (f->state == GEMINI_BODY && len > 0) {
		if (f->gemtext) {
			gemini_gemtext(f, data, len);
		} else {
			gemini_data(f, data, len);
		}
	}
	return !f->aborted;
}

static bool gemini_transfer(struct gemini_fetch *f, uint64_t now)
{
	static char data[16384];
	CURLcode code;
	size_t n;

	while (f->state == GEMINI_SENDING) {
		code = curl_easy_send(f->curl,
				      f->request + f->request_sent,
				      f->request_len - f->request_sent,
				      &n);
		if (code == CURLE_AGAIN) {
			break;
		}
		if (code != CURLE_OK) {
			gemini_error(f, curl_easy_strerror(code));
			return false;
		}
		f->last_activity = now;
		f->request_sent += n;
		if (f->request_sent == f->request_len) {
			f->state = GEMINI_HEADER;
		}
	}
	for (int i = 0; i < GEMINI_READS_PER_POLL && f->state >= GEMINI_HEADER;
	     i++) {
		code = curl_easy_recv(f->curl, data, sizeof(data), &n);
		if (code == CURLE_AGAIN) {
			break;
		}
		if (code != CURLE_OK || n == 0) {
			if (f->state == GEMINI_BODY) {
				gemini_finish(f);
			} else {
				gemini_error(f,
					     "The server closed the "
					     "connection without a reply");
			}
			return false;
		}
		f->last_activity = now;
		if (!gemini_received(f, data, n)) {
			return false;
		}
	}
	if (now - f->last_activity > GEMINI_IDLE_MS) {
		fetch_msg msg = {.type = FETCH_TIMEDOUT};
		msg.data.error = curl_easy_strerror(CURLE_OPERATION_TIMEDOUT);
		gemini_send(f, &msg);
		return false;
	}
	return true;
}

static void gemini_report_cert(struct gemini_fetch *f)
{
	struct cert_chain chain = {0};
	fetch_msg msg = {.type = FETCH_CERTS};
	unsigned char *der = NULL;
	int len = i2d_X509(f->cert, &der);

	if (len > 0) {
		chain.depth = 1;
		chain.certs[0].err = f->cert_refused ? SSL_CERT_ERR_UNKNOWN
						     : SSL_CERT_ERR_OK;
		chain.certs[0].der = der;
		chain.certs[0].der_length = len;
		msg.data.chain = &chain;
		gemini_send(f, &msg);
		OPENSSL_free(der);
	}
}

static bool gemini_connected(struct gemini_fetch *f, CURLcode code)
{
	fetch_msg msg = {0};

	if (f->cert != NULL) {
		gemini_report_cert(f);
		if (f->aborted) {
			return false;
		}
	}
	if (code == CURLE_OK) {
		f->state = GEMINI_SENDING;
		return true;
	}
	if (f->cert_refused) {
		msg.type = FETCH_CERT_ERR;
	} else if (code == CURLE_COULDNT_RESOLVE_HOST) {
		msg.type = FETCH_DNS_ERROR;
		msg.data.error = curl_easy_strerror(code);
	} else if (code == CURLE_OPERATION_TIMEDOUT) {
		msg.type = FETCH_TIMEDOUT;
		msg.data.error = curl_easy_strerror(code);
	} else {
		msg.type = FETCH_ERROR;
		msg.data.error = curl_easy_strerror(code);
	}
	gemini_send(f, &msg);
	return false;
}

static bool gemini_submit(struct gemini_fetch *f)
{
	const char *url = nsurl_access(f->url);
	const char *query = strchr(url, '?');
	struct buffer target = {0};
	fetch_msg msg = {.type = FETCH_REDIRECT};

	if (query == NULL ||
	    strncmp(query + 1, GEMINI_INPUT, SLEN(GEMINI_INPUT)) != 0) {
		return false;
	}
	buffer_add(&target, url, query + 1 - url);
	for (query += 1 + SLEN(GEMINI_INPUT); *query != '\0' && *query != '#';
	     query++) {
		if (*query == '+') {
			buffer_str(&target, "%20");
		} else {
			buffer_add(&target, query, 1);
		}
	}
	if (target.failed) {
		gemini_error(f, "Not enough memory for this page");
	} else {
		fetch_set_http_code(f->parent, 302);
		msg.data.redirect = target.data;
		gemini_send(f, &msg);
	}
	free(target.data);
	return true;
}

static bool gemini_open(struct gemini_fetch *f)
{
	char *address;
	nsurl *web;
	bool ok = false;

	if (gemini_submit(f)) {
		return false;
	}
	for (size_t i = 0; i + 2 < f->request_len; i++) {
		if ((unsigned char)f->request[i] <= ' ' ||
		    (unsigned char)f->request[i] >= 0x7f) {
			gemini_error(f, "This is not a valid Gemini address");
			return false;
		}
	}
	if (f->request_len > GEMINI_MAX_REQUEST + 2) {
		gemini_error(f, "This Gemini address is too long");
		return false;
	}
	address = malloc(strlen(f->host) + sizeof("https:///"));
	if (address != NULL) {
		sprintf(address, "https://%s/", f->host);
		if (nsurl_create(address, &web) == NSERROR_OK) {
			f->curl = fetch_curl_connection(web);
			nsurl_unref(web);
		}
		free(address);
	}
	if (f->curl != NULL) {
#define SETOPT(o, v) (curl_easy_setopt(f->curl, o, v) == CURLE_OK)
		ok = SETOPT(CURLOPT_PRIVATE, f) &&
		     SETOPT(CURLOPT_SSLVERSION,
			    (long)CURL_SSLVERSION_TLSv1_2) &&
		     SETOPT(CURLOPT_SSL_ENABLE_ALPN, 0L) &&
		     SETOPT(CURLOPT_SSL_SESSIONID_CACHE, 0L) &&
		     SETOPT(CURLOPT_SSL_VERIFYPEER, 0L) &&
		     SETOPT(CURLOPT_SSL_VERIFYHOST, 0L) &&
		     SETOPT(CURLOPT_SSL_CTX_FUNCTION, gemini_sslctx) &&
		     SETOPT(CURLOPT_SSL_CTX_DATA, f) &&
		     curl_multi_add_handle(gemini_multi, f->curl) == CURLM_OK;
#undef SETOPT
	}
	if (!ok) {
		if (f->curl != NULL) {
			curl_easy_cleanup(f->curl);
			f->curl = NULL;
		}
		gemini_error(f, "Could not start the connection");
		return false;
	}
	f->state = GEMINI_CONNECTING;
	return true;
}

static void fetch_gemini_poll(lwc_string *scheme)
{
	struct gemini_fetch *f, *kept = NULL;
	int running, queued;
	CURLMsg *done;
	uint64_t now;
	static bool polling;

	if (polling || ring == NULL) {
		return;
	}
	polling = true;
	nsu_getmonotonic_ms(&now);
	curl_multi_perform(gemini_multi, &running);

	while (ring != NULL) {
		bool more;

		f = ring;
		RING_REMOVE(ring, f);
		RING_INSERT(kept, f);

		if (f->aborted) {
			more = false;
		} else if (f->state == GEMINI_WAITING) {
			more = true;
		} else if (f->state == GEMINI_QUEUED) {
			more = gemini_open(f);
			f->last_activity = now;
		} else if (f->state == GEMINI_CONNECTING) {
			more = true;
		} else {
			more = gemini_transfer(f, now);
		}
		if (!more) {
			RING_REMOVE(kept, f);
			fetch_remove_from_queues(f->parent);
			fetch_free(f->parent);
		}
	}
	ring = kept;

	while ((done = curl_multi_info_read(gemini_multi, &queued)) != NULL) {
		CURLcode result = done->data.result;

		if (done->msg != CURLMSG_DONE) {
			continue;
		}
		curl_easy_getinfo(done->easy_handle,
				  CURLINFO_PRIVATE,
				  (char **)(void *)&f);
		f->last_activity = now;
		if (f->aborted || !gemini_connected(f, result)) {
			RING_REMOVE(ring, f);
			fetch_remove_from_queues(f->parent);
			fetch_free(f->parent);
		}
	}
	polling = false;
}

static bool fetch_gemini_initialise(lwc_string *scheme)
{
	return true;
}

static bool fetch_gemini_can_fetch(const nsurl *url)
{
	return nsurl_has_component(url, NSURL_HOST);
}

static void fetch_gemini_free(void *ctx)
{
	struct gemini_fetch *f = ctx;

	if (f->curl != NULL) {
		curl_multi_remove_handle(gemini_multi, f->curl);
		curl_easy_cleanup(f->curl);
	}
	if (f->cert != NULL) {
		X509_free(f->cert);
	}
	if (f->url != NULL) {
		nsurl_unref(f->url);
	}
	free(f->host);
	free(f->request);
	free(f->line.data);
	free(f->html.data);
	free(f->title);
	free(f);
}

static void *
fetch_gemini_setup(struct fetch *parent,
		   nsurl *url,
		   bool only_2xx,
		   bool downgrade_tls,
		   const char *post_urlenc,
		   const struct fetch_multipart_data *post_multipart,
		   const char **headers)
{
	struct gemini_fetch *f = calloc(1, sizeof(*f));
	lwc_string *host, *port;
	char *plain = NULL;
	size_t len;

	if (f == NULL) {
		return NULL;
	}
	f->parent = parent;
	f->url = nsurl_ref(url);
	f->only_2xx = only_2xx;

	host = nsurl_get_component(url, NSURL_HOST);
	port = nsurl_get_component(url, NSURL_PORT);
	if (host != NULL) {
		const char *p = port != NULL ? lwc_string_data(port)
					     : GEMINI_PORT;
		len = lwc_string_length(host) + strlen(p) + 2;
		f->host = malloc(len);
		if (f->host != NULL) {
			snprintf(f->host,
				 len,
				 "%s:%s",
				 lwc_string_data(host),
				 p);
		}
		lwc_string_unref(host);
	}
	if (port != NULL) {
		lwc_string_unref(port);
	}
	if (nsurl_get(url,
		      NSURL_SCHEME | NSURL_HOST | NSURL_PORT | NSURL_PATH |
			      NSURL_QUERY,
		      &plain,
		      &len) == NSERROR_OK) {
		f->request = malloc(len + 3);
		if (f->request != NULL) {
			memcpy(f->request, plain, len);
			memcpy(f->request + len, "\r\n", 3);
			f->request_len = len + 2;
		}
		free(plain);
	}
	if (f->host == NULL || f->request == NULL) {
		fetch_gemini_free(f);
		return NULL;
	}
	RING_INSERT(ring, f);
	return f;
}

static bool fetch_gemini_start(void *ctx)
{
	struct gemini_fetch *f = ctx;

	f->state = GEMINI_QUEUED;
	return true;
}

static void fetch_gemini_abort(void *ctx)
{
	struct gemini_fetch *f = ctx;

	f->aborted = true;
}

static int fetch_gemini_fdset(lwc_string *scheme,
			      fd_set *read_set,
			      fd_set *write_set,
			      fd_set *error_set)
{
	struct gemini_fetch *f = ring;
	int max = -1;

	curl_multi_fdset(gemini_multi, read_set, write_set, error_set, &max);
	if (f != NULL) {
		do {
			curl_socket_t s = CURL_SOCKET_BAD;

			if (f->state > GEMINI_CONNECTING &&
			    curl_easy_getinfo(f->curl,
					      CURLINFO_ACTIVESOCKET,
					      &s) == CURLE_OK &&
			    s != CURL_SOCKET_BAD) {
				FD_SET(s,
				       f->state == GEMINI_SENDING ? write_set
								  : read_set);
				max = (int)s > max ? (int)s : max;
			}
			f = f->r_next;
		} while (f != ring);
	}
	return max;
}

static void fetch_gemini_finalise(lwc_string *scheme)
{
	while (known_hosts != NULL) {
		struct known_host *next = known_hosts->next;

		free(known_hosts->name);
		free(known_hosts);
		known_hosts = next;
	}
	known_hosts_loaded = false;
	curl_multi_cleanup(gemini_multi);
	gemini_multi = NULL;
	curl_global_cleanup();
}

nserror fetch_gemini_register(void)
{
	const struct fetcher_operation_table ops = {
		.initialise = fetch_gemini_initialise,
		.acceptable = fetch_gemini_can_fetch,
		.setup = fetch_gemini_setup,
		.start = fetch_gemini_start,
		.abort = fetch_gemini_abort,
		.free = fetch_gemini_free,
		.poll = fetch_gemini_poll,
		.fdset = fetch_gemini_fdset,
		.finalise = fetch_gemini_finalise};

	if (curl_global_init(CURL_GLOBAL_ALL) != CURLE_OK) {
		return NSERROR_INIT_FAILED;
	}
	gemini_multi = curl_multi_init();
	if (gemini_multi == NULL) {
		return NSERROR_INIT_FAILED;
	}
	return fetcher_add(lwc_string_ref(corestring_lwc_gemini), &ops);
}
