/*
 * This file is part of TinySurf, https://github.com/xyproto/tinysurf
 * Licensed under the MIT License.
 */

#include <stdlib.h>
#include <string.h>

#include <check.h>

#include "html/image_select.h"

static const struct {
	const char *srcset;
	double size, density;
	const char *fallback;
	const char *expected;
} candidates[] = {
	{"small 80w, medium 400w, large 800w", 350, 1, "fallback", "medium"},
	{"small 80w, medium 400w, large 800w", 350, 2, "fallback", "large"},
	{"small 80w, medium 400w, large 800w", 900, 2, "fallback", "large"},
	{"large 800w, small 80w, medium 400w", 350, 1, NULL, "medium"},
	{"small 1x, large 2x", 350, 2, "fallback", "large"},
	{"small 1x, medium 1.5x, large 2x", 350, 1.25, NULL, "medium"},
	{"large 2x", 350, 1, "fallback", "fallback"},
	{"large 2x", 350, 2, "fallback", "large"},
	{"normal, large 2x", 350, 1, "fallback", "normal"},
	{"small, medium, large", 350, 1, NULL, "small"},
	{"data:image/svg+xml;base64,AAAA 1x, large 2x",
	 350,
	 1,
	 NULL,
	 "data:image/svg+xml;base64,AAAA"},
	{"bad 80q, small 80w, bad 200w 2x, large 800w", 350, 1, NULL, "large"},
	{"bad 80.5w, bad 1e2w, large 800w", 90, 1, NULL, "large"},
	{"bad -1x, bad 0w, large 2x", 350, 1, NULL, "large"},
	{"bad 80, bad 0x, bad 1e400x, bad NaNx, good 2x", 350, 1, NULL, "good"},
	{"small .5x, large 1e0x", 350, 1, NULL, "large"},
	{" , , small 80w, ", 0, 1, NULL, "small"},
	{"", 350, 1, "fallback", "fallback"},
	{NULL, 350, 1, "fallback", "fallback"}};

START_TEST(selects_candidate_for_size_and_density)
{
	struct html_image_candidate candidate;
	const unsigned int i = _i;

	ck_assert(html_image_srcset_select(candidates[i].srcset,
					   candidates[i].size,
					   candidates[i].density,
					   candidates[i].fallback,
					   &candidate));
	ck_assert_uint_eq(candidate.length, strlen(candidates[i].expected));
	ck_assert_int_eq(strncmp(candidate.url,
				 candidates[i].expected,
				 candidate.length),
			 0);
}
END_TEST

static const struct {
	const char *sizes;
	double expected;
} sizes[] = {{NULL, 800},
	     {"", 800},
	     {"(min-width: 720px) 430px, 230px", 430},
	     {"(min-width: 1140px) 1140px, (min-width: 720px) 100vw, 100vw",
	      800},
	     {"(min-width: 1140px) 570px, (min-width: 720px) 50vw, 100vw", 400},
	     {"(max-width: 719px) 230px, 430px", 430},
	     {"screen and (orientation: landscape) 25vw, 100vw", 200},
	     {"(width >= 700px) 20vw, 100vw", 160},
	     {"(min-width: 200em) 10px, 20em", 320},
	     {"10vh", 60},
	     {"10vmin", 60},
	     {"10vmax", 80},
	     {"10vi", 80},
	     {"10vb", 60},
	     {"40q", 37.8},
	     {"2in", 192},
	     {"1cm", 96.0 / 2.54},
	     {"10mm", 96.0 / 2.54},
	     {"24pt", 32},
	     {"2pc", 32},
	     {"auto, 100vw", 250},
	     {"(min-width: 720px) auto, 50vw", 400},
	     {"(min-width: 900px) 100px, auto, 50vw", 400},
	     {"calc(50vw - 20px)", 380},
	     {"(min-width: 720px) calc(100vw - 2em), 100vw", 768},
	     {"calc(50vw - calc(20px + 10px))", 370},
	     {"min(50vw, 300px)", 300},
	     {"max(50vw, 300px)", 400},
	     {"clamp(200px, 50vw, 350px)", 350},
	     {"clamp(500px, 50vw, 350px)", 500},
	     {"clamp(10px, calc(20px - 30px), 40px)", 10},
	     {"max(-10px, 20px)", 20},
	     {"min(calc(50vw - 20px), max(300px, 350px))", 350},
	     {"min(50vw - 20px, 500px)", 380},
	     {"clamp(10px, 50vw - 20px, 500px)", 380},
	     {"(min-width: 720px) clamp(200px, 50vw, 350px), 20px",
	      350},
	     {"min(100px,), 50vw", 400},
	     {"clamp(10px, 20px), 50vw", 400},
	     {"clamp(10px, 20px, 30px, 40px), 50vw", 400},
	     {"-10px, 50vw", 400},
	     {"50%, 50vw", 400},
	     {"bad, 50vw", 400},
	     {"(invalid-feature: 1) 100px, 50vw", 400},
	     {"(min-width: 900px) 100px", 800},
	     {"(max-width: 900px) 0px, 50vw", 0}};

static css_unit_ctx units;
static css_media media;

START_TEST(evaluates_responsive_sizes)
{
	css_select_ctx *ctx;
	double actual;

	ck_assert_int_eq(css_select_ctx_create(&ctx), CSS_OK);
	ck_assert_int_eq(
		html_image_source_size(
			sizes[_i].sizes, ctx, &units, &media, 250, &actual),
		CSS_OK);
	ck_assert_float_eq_tol(actual, sizes[_i].expected, 0.1);
	ck_assert_int_eq(css_select_ctx_destroy(ctx), CSS_OK);
}
END_TEST

START_TEST(viewport_lengths_preserve_fractional_pixels)
{
	css_select_ctx *ctx;
	css_unit_ctx fractional_units = units;
	struct html_image_candidate candidate;
	double actual;

	fractional_units.viewport_width = INTTOFIX(801);
	fractional_units.viewport_height = INTTOFIX(603);
	ck_assert_int_eq(css_select_ctx_create(&ctx), CSS_OK);
	ck_assert_int_eq(html_image_source_size("100vw", ctx, &fractional_units,
						&media, 250, &actual), CSS_OK);
	ck_assert_float_eq_tol(actual, 801, 0.01);
	ck_assert(html_image_srcset_select("small 800w, large 802w", actual, 1,
					   NULL, &candidate));
	ck_assert_uint_eq(candidate.length, strlen("large"));
	ck_assert_int_eq(strncmp(candidate.url, "large", candidate.length), 0);
	ck_assert_int_eq(html_image_source_size("10vb", ctx, &fractional_units,
						&media, 250, &actual), CSS_OK);
	ck_assert_float_eq_tol(actual, 60.3, 0.01);
	ck_assert_int_eq(css_select_ctx_destroy(ctx), CSS_OK);
}
END_TEST

START_TEST(matches_picture_media)
{
	css_select_ctx *ctx;
	bool match;
	const char *query = "(min-width: 720px)";

	ck_assert_int_eq(css_select_ctx_create(&ctx), CSS_OK);
	ck_assert_int_eq(
		css_select_ctx_match_media(
			ctx, query, strlen(query), &units, &media, &match),
		CSS_OK);
	ck_assert(match);
	query = "(max-width: 719px)";
	ck_assert_int_eq(
		css_select_ctx_match_media(
			ctx, query, strlen(query), &units, &media, &match),
		CSS_OK);
	ck_assert(!match);
	query = "print, screen and (min-width: 720px)";
	ck_assert_int_eq(
		css_select_ctx_match_media(
			ctx, query, strlen(query), &units, &media, &match),
		CSS_OK);
	ck_assert(match);
	query = "not screen";
	ck_assert_int_eq(
		css_select_ctx_match_media(
			ctx, query, strlen(query), &units, &media, &match),
		CSS_OK);
	ck_assert(!match);
	ck_assert_int_eq(css_select_ctx_destroy(ctx), CSS_OK);
}
END_TEST

int main(void)
{
	Suite *suite = suite_create("Responsive images");
	TCase *tc = tcase_create("Selection");
	SRunner *runner;
	int failed;

	units.viewport_width = INTTOFIX(800);
	units.viewport_height = INTTOFIX(600);
	units.font_size_default = INTTOFIX(16);
	units.device_dpi = INTTOFIX(192);
	media.type = CSS_MEDIA_SCREEN;
	media.width = units.viewport_width;
	media.height = units.viewport_height;
	media.aspect_ratio = FDIV(media.width, media.height);
	media.orientation = CSS_MEDIA_ORIENTATION_LANDSCAPE;
	tcase_add_loop_test(tc,
			    selects_candidate_for_size_and_density,
			    0,
			    sizeof(candidates) / sizeof(candidates[0]));
	tcase_add_loop_test(tc,
			    evaluates_responsive_sizes,
			    0,
			    sizeof(sizes) / sizeof(sizes[0]));
	tcase_add_test(tc, matches_picture_media);
	tcase_add_test(tc, viewport_lengths_preserve_fractional_pixels);
	suite_add_tcase(suite, tc);
	runner = srunner_create(suite);
	srunner_run_all(runner, CK_ENV);
	failed = srunner_ntests_failed(runner);
	srunner_free(runner);
	return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
