/*
 * This file is part of TinySurf, https://github.com/xyproto/tinysurf
 * Licensed under the MIT License.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include <check.h>
#include <svgtiny.h>

static const struct {
	const char *smooth;
	const char *expanded;
} cubic_paths[] = {
	{"M10 20 C15 25 25 40 30 50 S45 65 50 70 65 85 70 90",
	 "M10 20 C15 25 25 40 30 50 C35 60 45 65 50 70 "
	 "C55 75 65 85 70 90"},
	{"M10 20 c5 5 15 20 20 30 s15 15 20 20 15 15 20 20",
	 "M10 20 C15 25 25 40 30 50 C35 60 45 65 50 70 "
	 "C55 75 65 85 70 90"},
	{"M10 20 C15 25 25 40 30 50 S45 65 50 70 S65 85 70 90",
	 "M10 20 C15 25 25 40 30 50 C35 60 45 65 50 70 "
	 "C55 75 65 85 70 90"},
	{"M10 20 C15 25 25 40 30 50 A10 10 0 0 1 50 50 S65 65 70 70",
	 "M10 20 C15 25 25 40 30 50 A10 10 0 0 1 50 50 C50 50 65 65 70 70"},
	{"M10 20 C15 25 25 40 30 50 a10 10 0 0 1 20 0 s15 15 20 20",
	 "M10 20 C15 25 25 40 30 50 a10 10 0 0 1 20 0 C50 50 65 65 70 70"},
	{"M10 20 C15 25 25 40 30 50 H40 V60 S65 65 70 70",
	 "M10 20 C15 25 25 40 30 50 H40 V60 C40 60 65 65 70 70"}};

static struct svgtiny_diagram *parse_path(const char *path)
{
	char source[512];
	int length;
	struct svgtiny_diagram *diagram = svgtiny_create();

	ck_assert_ptr_nonnull(diagram);
	length = snprintf(source,
			  sizeof(source),
			  "<svg xmlns=\"http://www.w3.org/2000/svg\" "
			  "width=\"100\" height=\"100\"><path d=\"%s\"/></svg>",
			  path);
	ck_assert_int_gt(length, 0);
	ck_assert_int_lt(length, (int)sizeof(source));
	ck_assert_int_eq(svgtiny_parse(diagram,
				       source,
				       (size_t)length,
				       "file:///svgpath.svg",
				       100,
				       100),
			 svgtiny_OK);
	ck_assert_uint_eq(diagram->shape_count, 1);
	ck_assert_int_eq(diagram->shape[0].fill_rule, svgtiny_FILL_NONZERO);
	return diagram;
}

START_TEST(smooth_cubic_matches_expanded_path)
{
	struct svgtiny_diagram *smooth = parse_path(cubic_paths[_i].smooth);
	struct svgtiny_diagram *expanded = parse_path(cubic_paths[_i].expanded);
	unsigned int i;

	ck_assert_uint_eq(smooth->shape[0].path_length,
			  expanded->shape[0].path_length);
	for (i = 0; i < smooth->shape[0].path_length; i++) {
		ck_assert_float_eq_tol(smooth->shape[0].path[i],
				       expanded->shape[0].path[i],
				       0.0001f);
	}
	svgtiny_free(smooth);
	svgtiny_free(expanded);
}
END_TEST

static const struct {
	const char *aspect;
	const char *viewbox;
	float x, y, width, height;
} viewboxes[] = {
	{"", "0 0 32 16", 0, 8, 32, 16},
	{"preserveAspectRatio=\"none\"", "0 0 32 16", 0, 0, 32, 32},
	{"preserveAspectRatio=\"xMinYMin meet\"", "0 0 32 16", 0, 0, 32, 16},
	{"preserveAspectRatio=\"xMaxYMax\"", "0 0 32 16", 0, 16, 32, 16},
	{"preserveAspectRatio=\"xMidYMid slice\"", "0 0 32 16", -16, 0, 64, 32},
	{"preserveAspectRatio=\"xMinYMin slice\"", "0 0 32 16", 0, 0, 64, 32},
	{"preserveAspectRatio=\"xMaxYMax slice\"", "0 0 32 16", -32, 0, 64, 32},
	{"", "0 0 16 32", 8, 0, 16, 32},
	{"preserveAspectRatio=\"xMinYMin\"", "0 0 16 32", 0, 0, 16, 32},
	{"preserveAspectRatio=\"xMaxYMax\"", "0 0 16 32", 16, 0, 16, 32},
	{"", "4 6 32 16", 0, 8, 32, 16},
	{"preserveAspectRatio=\"invalid\"", "0 0 32 16", 0, 8, 32, 16},
	{"preserveAspectRatio=\"xMaxYMax junk\"", "0 0 32 16", 0, 8, 32, 16},
	{"preserveAspectRatio=\" defer xMidYMin meet \"",
	 "0 0 32 16",
	 0,
	 0,
	 32,
	 16}};

START_TEST(viewbox_preserves_aspect_ratio)
{
	char source[512];
	float vx, vy, vw, vh;
	const unsigned int i = _i;
	int length;
	struct svgtiny_diagram *diagram = svgtiny_create();
	float *path;

	ck_assert_ptr_nonnull(diagram);
	ck_assert_int_eq(
		sscanf(viewboxes[i].viewbox, "%f %f %f %f", &vx, &vy, &vw, &vh),
		4);
	length = snprintf(source,
			  sizeof(source),
			  "<svg xmlns=\"http://www.w3.org/2000/svg\" "
			  "width=\"32\" height=\"32\" viewBox=\"%s\" %s>"
			  "<path d=\"M%g %gL%g %g\"/></svg>",
			  viewboxes[i].viewbox,
			  viewboxes[i].aspect,
			  vx,
			  vy,
			  vx + vw,
			  vy + vh);
	ck_assert_int_gt(length, 0);
	ck_assert_int_lt(length, (int)sizeof(source));
	ck_assert_int_eq(svgtiny_parse(diagram,
				       source,
				       (size_t)length,
				       "file:///viewbox.svg",
				       32,
				       32),
			 svgtiny_OK);
	ck_assert_int_eq(diagram->width, 32);
	ck_assert_int_eq(diagram->height, 32);
	ck_assert_uint_eq(diagram->shape_count, 1);
	ck_assert_uint_eq(diagram->shape[0].path_length, 6);
	path = diagram->shape[0].path;
	ck_assert_float_eq_tol(path[1], viewboxes[i].x, 0.0001f);
	ck_assert_float_eq_tol(path[2], viewboxes[i].y, 0.0001f);
	ck_assert_float_eq_tol(path[4] - path[1], viewboxes[i].width, 0.0001f);
	ck_assert_float_eq_tol(path[5] - path[2], viewboxes[i].height, 0.0001f);
	svgtiny_free(diagram);
}
END_TEST

START_TEST(fill_rule_inheritance_and_styles)
{
	const char source[] =
		"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" "
		"height=\"100\" fill-rule=\"evenodd\">"
		"<path d=\"M0 0h10v10z\"/>"
		"<g fill-rule=\"nonzero\">"
		"<path d=\"M0 0h10v10z\"/>"
		"<path fill-rule=\"evenodd\" style=\"fill-rule: nonzero \" "
		"d=\"M0 0h10v10z\"/>"
		"<path fill-rule=\"evenodd\" style=\"fill-rule:inherit\" "
		"d=\"M0 0h10v10z\"/>"
		"</g>"
		"<g style=\"fill-rule:nonzero\"><path d=\"M0 0h10v10z\"/></g>"
		"<path d=\"M0 0h10v10z\"/>"
		"<path fill-rule=\"nonzero\" style=\"fill-rule:invalid\" "
		"d=\"M0 0h10v10z\"/>"
		"<path fill-rule=\"nonzero junk\" d=\"M0 0h10v10z\"/>"
		"</svg>";
	const svgtiny_fill_rule expected[] = {svgtiny_FILL_EVENODD,
					      svgtiny_FILL_NONZERO,
					      svgtiny_FILL_NONZERO,
					      svgtiny_FILL_NONZERO,
					      svgtiny_FILL_NONZERO,
					      svgtiny_FILL_EVENODD,
					      svgtiny_FILL_NONZERO,
					      svgtiny_FILL_EVENODD};
	struct svgtiny_diagram *diagram = svgtiny_create();
	unsigned int i;

	ck_assert_ptr_nonnull(diagram);
	ck_assert_int_eq(svgtiny_parse(diagram,
				       source,
				       sizeof(source) - 1,
				       "file:///fill-rule.svg",
				       100,
				       100),
			 svgtiny_OK);
	ck_assert_uint_eq(diagram->shape_count,
			  sizeof(expected) / sizeof(expected[0]));
	for (i = 0; i < diagram->shape_count; i++) {
		ck_assert_msg(diagram->shape[i].fill_rule == expected[i],
			      "shape %u: fill-rule %d, expected %d",
			      i,
			      diagram->shape[i].fill_rule,
			      expected[i]);
	}
	svgtiny_free(diagram);
}
END_TEST

START_TEST(stroke_width_presentation_and_style)
{
	const char source[] =
		"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" "
		"height=\"100\" stroke=\"black\" stroke-width=\"4\">"
		"<path d=\"M0 0h10\"/>"
		"<path style=\"stroke-width:7\" d=\"M0 0h10\"/>"
		"</svg>";
	struct svgtiny_diagram *diagram = svgtiny_create();

	ck_assert_ptr_nonnull(diagram);
	ck_assert_int_eq(svgtiny_parse(diagram,
				       source,
				       sizeof(source) - 1,
				       "file:///stroke.svg",
				       100,
				       100),
			 svgtiny_OK);
	ck_assert_uint_eq(diagram->shape_count, 2);
	ck_assert_int_eq(diagram->shape[0].stroke_width, 4);
	ck_assert_int_eq(diagram->shape[1].stroke_width, 7);
	svgtiny_free(diagram);
}
END_TEST

START_TEST(gradient_stop_colors)
{
	const char source[] =
		"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" "
		"height=\"100\"><defs><linearGradient id=\"g\">"
		"<stop offset=\"0%\" stop-color=\"#ff0000\"/>"
		"<stop offset=\"100%\" style=\"stop-color:#0000ff\"/>"
		"</linearGradient></defs>"
		"<path fill=\"url(#g)\" d=\"M0 0h100v100H0z\"/></svg>";
	struct svgtiny_diagram *diagram = svgtiny_create();
	unsigned int i;
	bool red = false, blue = false;

	ck_assert_ptr_nonnull(diagram);
	ck_assert_int_eq(svgtiny_parse(diagram,
				       source,
				       sizeof(source) - 1,
				       "file:///gradient.svg",
				       100,
				       100),
			 svgtiny_OK);
	for (i = 0; i < diagram->shape_count; i++) {
		svgtiny_colour fill = diagram->shape[i].fill;
		if (fill == svgtiny_TRANSPARENT)
			continue;
		red |= svgtiny_RED(fill) > svgtiny_BLUE(fill);
		blue |= svgtiny_BLUE(fill) > svgtiny_RED(fill);
	}
	ck_assert(red);
	ck_assert(blue);
	svgtiny_free(diagram);
}
END_TEST

START_TEST(rectangles_with_missing_or_nonpositive_dimensions_do_not_render)
{
	const char source[] =
		"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" "
		"height=\"100\">"
		"<rect/><rect width=\"10\"/><rect height=\"10\"/>"
		"<rect width=\"0\" height=\"10\"/>"
		"<rect width=\"10\" height=\"0\"/>"
		"<rect width=\"-10\" height=\"10\"/>"
		"<rect width=\"10\" height=\"-10\"/>"
		"<rect x=\"5\" y=\"6\" width=\"10\" height=\"20\"/>"
		"</svg>";
	struct svgtiny_diagram *diagram = svgtiny_create();

	ck_assert_ptr_nonnull(diagram);
	ck_assert_int_eq(svgtiny_parse(diagram,
				       source,
				       sizeof(source) - 1,
				       "file:///rect.svg",
				       100,
				       100),
			 svgtiny_OK);
	ck_assert_uint_eq(diagram->shape_count, 1);
	ck_assert_float_eq_tol(diagram->shape[0].path[1], 5, 0.0001f);
	ck_assert_float_eq_tol(diagram->shape[0].path[2], 6, 0.0001f);
	ck_assert_float_eq_tol(diagram->shape[0].path[4], 15, 0.0001f);
	ck_assert_float_eq_tol(diagram->shape[0].path[8], 26, 0.0001f);
	svgtiny_free(diagram);
}
END_TEST

START_TEST(lines_are_open_paths)
{
	const char source[] =
		"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" "
		"height=\"100\"><line x1=\"2\" y1=\"3\" x2=\"8\" y2=\"9\" "
		"stroke=\"black\"/></svg>";
	struct svgtiny_diagram *diagram = svgtiny_create();

	ck_assert_ptr_nonnull(diagram);
	ck_assert_int_eq(svgtiny_parse(diagram,
				       source,
				       sizeof(source) - 1,
				       "file:///line.svg",
				       100,
				       100),
			 svgtiny_OK);
	ck_assert_uint_eq(diagram->shape_count, 1);
	ck_assert_uint_eq(diagram->shape[0].path_length, 6);
	ck_assert_int_eq(diagram->shape[0].path[0], svgtiny_PATH_MOVE);
	ck_assert_float_eq_tol(diagram->shape[0].path[1], 2, 0.0001f);
	ck_assert_float_eq_tol(diagram->shape[0].path[2], 3, 0.0001f);
	ck_assert_int_eq(diagram->shape[0].path[3], svgtiny_PATH_LINE);
	ck_assert_float_eq_tol(diagram->shape[0].path[4], 8, 0.0001f);
	ck_assert_float_eq_tol(diagram->shape[0].path[5], 9, 0.0001f);
	svgtiny_free(diagram);
}
END_TEST

int main(void)
{
	Suite *suite = suite_create("SVG paths");
	TCase *tc = tcase_create("Smooth cubic control points");
	SRunner *runner;
	int failed;

	tcase_add_loop_test(tc,
			    smooth_cubic_matches_expanded_path,
			    0,
			    sizeof(cubic_paths) / sizeof(cubic_paths[0]));
	tcase_add_test(tc, fill_rule_inheritance_and_styles);
	tcase_add_test(tc, stroke_width_presentation_and_style);
	tcase_add_test(tc, gradient_stop_colors);
	tcase_add_test(
		tc,
		rectangles_with_missing_or_nonpositive_dimensions_do_not_render);
	tcase_add_test(tc, lines_are_open_paths);
	tcase_add_loop_test(tc,
			    viewbox_preserves_aspect_ratio,
			    0,
			    sizeof(viewboxes) / sizeof(viewboxes[0]));
	suite_add_tcase(suite, tc);
	runner = srunner_create(suite);
	srunner_run_all(runner, CK_ENV);
	failed = srunner_ntests_failed(runner);
	srunner_free(runner);
	return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
