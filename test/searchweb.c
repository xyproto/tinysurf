#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <check.h>

#include "utils/utils.h"
#include "utils/corestrings.h"
#include "utils/nsoption.h"
#include "utils/log.h"
#include "tinysurf/content.h"
#include "content/hlcache.h"
#include "desktop/searchweb.h"
#include "desktop/gui_internal.h"

struct tinysurf_table *guit;

nserror nslog_set_filter_by_options(void)
{
	return NSERROR_OK;
}

/* Search URL generation does not need favicon fetching or a frontend. */
nserror hlcache_handle_retrieve(nsurl *url,
				uint32_t flags,
				nsurl *referer,
				llcache_post_data *post,
				hlcache_handle_callback cb,
				void *pw,
				hlcache_child_context *child,
				content_type accepted_types,
				hlcache_handle **result)
{
	*result = NULL;
	return NSERROR_OK;
}

nserror hlcache_handle_release(hlcache_handle *handle)
{
	return NSERROR_OK;
}

nsurl *hlcache_handle_get_url(const hlcache_handle *handle)
{
	ck_abort_msg("Unexpected favicon callback");
	return NULL;
}

struct bitmap *content_get_bitmap(struct hlcache_handle *handle)
{
	ck_abort_msg("Unexpected favicon callback");
	return NULL;
}

static const struct {
	const char *input;
	const char *expected;
} cases[] = {
	{"acid3", "https://www.duckduckgo.com/html/?q=acid3"},
	{"acid3 test", "https://www.duckduckgo.com/html/?q=acid3+test"},
	{"  acid3 \t", "https://www.duckduckgo.com/html/?q=acid3"},
	{"what is somewhere.com",
	 "https://www.duckduckgo.com/html/?q=what+is+somewhere.com"},
	{"ikke.no", "https://ikke.no/"},
	{"somewhere.com", "https://somewhere.com/"},
	{"  somewhere.com  ", "https://somewhere.com/"},
	{"somewhere.com:8443/path?q=1#part",
	 "https://somewhere.com:8443/path?q=1#part"},
	{"localhost", "https://localhost/"},
	{"LOCALHOST:8080/path", "https://localhost:8080/path"},
	{"127.0.0.1:8080", "https://127.0.0.1:8080/"},
	{"[::1]:8080/path", "https://[::1]:8080/path"},
	{"//somewhere.com/path", "https://somewhere.com/path"},
	{"http://acid3/", "http://acid3/"},
	{"https://somewhere.com/", "https://somewhere.com/"},
	{"about:blank", "about:blank"},
	{"data:text/plain,hello", "data:text/plain,hello"},
	{"file:///tmp/test.html", "file:///tmp/test.html"},
	{"https://somewhere.com/path with spaces",
	 "https://somewhere.com/path%20with%20spaces"},
	{"look/path.txt", "https://www.duckduckgo.com/html/?q=look%2Fpath.txt"},
};

START_TEST(address_or_search)
{
	nsurl *url = NULL;
	ck_assert_int_eq(
		search_web_omni(cases[_i].input, SEARCH_WEB_OMNI_NONE, &url),
		NSERROR_OK);
	ck_assert_str_eq(nsurl_access(url), cases[_i].expected);
	nsurl_unref(url);
}
END_TEST

START_TEST(search_only_and_disabled)
{
	nsurl *url = NULL;
	ck_assert_int_eq(
		search_web_omni("ikke.no", SEARCH_WEB_OMNI_SEARCHONLY, &url),
		NSERROR_OK);
	ck_assert_str_eq(nsurl_access(url),
			 "https://www.duckduckgo.com/html/?q=ikke.no");
	nsurl_unref(url);
	nsoption_set_bool(search_url_bar, false);
	ck_assert_int_eq(search_web_omni("acid3", SEARCH_WEB_OMNI_NONE, &url),
			 NSERROR_BAD_URL);
	ck_assert_int_eq(search_web_omni("ikke.no", SEARCH_WEB_OMNI_NONE, &url),
			 NSERROR_OK);
	nsurl_unref(url);
	ck_assert_int_eq(search_web_omni(" \t ", SEARCH_WEB_OMNI_NONE, &url),
			 NSERROR_BAD_URL);
	nsoption_set_bool(search_url_bar, true);
}
END_TEST

int main(void)
{
	int failed;
	Suite *suite = suite_create("searchweb");
	TCase *tc = tcase_create("address bar");
	SRunner *runner;

	if (corestrings_init() != NSERROR_OK ||
	    nsoption_init(NULL, &nsoptions, &nsoptions_default) != NSERROR_OK ||
	    search_web_init(NULL) != NSERROR_OK)
		return EXIT_FAILURE;
	nsoption_set_bool(search_url_bar, true);
	tcase_add_loop_test(
		tc, address_or_search, 0, sizeof(cases) / sizeof(cases[0]));
	tcase_add_test(tc, search_only_and_disabled);
	suite_add_tcase(suite, tc);
	runner = srunner_create(suite);
	srunner_set_fork_status(runner, CK_NOFORK);
	srunner_run_all(runner, CK_NORMAL);
	failed = srunner_ntests_failed(runner);
	srunner_free(runner);
	search_web_finalise();
	nsoption_finalise(nsoptions, nsoptions_default);
	corestrings_fini();
	return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
