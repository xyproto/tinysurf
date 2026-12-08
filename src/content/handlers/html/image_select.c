/*
 * This file is part of TinySurf, https://github.com/xyproto/tinysurf
 * Licensed under the MIT License.
 */

#include <math.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>

#include "utils/ascii.h"
#include "html/image_select.h"

static bool image_number(const char **cursor, const char *end, double *number)
{
	const char *p = *cursor;
	double value = 0, fraction = 0.1;
	bool digits = false;

	while (p < end && ascii_is_digit(*p)) {
		value = value * 10 + (*p++ - '0');
		digits = true;
	}
	if (p < end && *p == '.') {
		p++;
		while (p < end && ascii_is_digit(*p)) {
			value += (*p++ - '0') * fraction;
			fraction *= 0.1;
			digits = true;
		}
	}
	if (digits && p < end && (*p == 'e' || *p == 'E')) {
		const char *exponent_start = p++;
		int sign = 1, exponent = 0;
		if (p < end && (*p == '+' || *p == '-'))
			sign = *p++ == '-' ? -1 : 1;
		if (p == end || !ascii_is_digit(*p)) {
			p = exponent_start;
		} else {
			while (p < end && ascii_is_digit(*p)) {
				exponent = exponent < 400
						   ? exponent * 10 + (*p - '0')
						   : 400;
				p++;
			}
			value *= pow(10, sign * exponent);
		}
	}
	if (!digits || !isfinite(value))
		return false;
	*cursor = p;
	*number = value;
	return true;
}

static void image_consider(struct html_image_candidate option,
			   double target,
			   struct html_image_candidate *best)
{
	if (best->url == NULL ||
	    (option.density >= target &&
	     (best->density < target || option.density < best->density)) ||
	    (best->density < target && option.density > best->density))
		*best = option;
}

bool html_image_srcset_select(const char *srcset,
			      double source_size,
			      double density,
			      const char *fallback,
			      struct html_image_candidate *candidate)
{
	const char *p = srcset;
	bool widths = false, has_one = false;

	*candidate = (struct html_image_candidate){0};
	while (p != NULL && *p != '\0') {
		const char *url, *url_end, *descriptor, *descriptor_start, *end;
		double value = 1;
		bool width = false, valid = true;
		size_t descriptors = 0;

		while (*p == ',' || ascii_is_space(*p))
			p++;
		if (*p == '\0')
			break;
		url = p;
		while (*p != '\0' && !ascii_is_space(*p))
			p++;
		url_end = p;
		if (url_end[-1] == ',') {
			while (url_end > url && url_end[-1] == ',')
				url_end--;
		} else {
			while (*p != '\0' && *p != ',') {
				while (ascii_is_space(*p))
					p++;
				if (*p == '\0' || *p == ',')
					break;
				descriptor = p;
				descriptor_start = p;
				while (*p != '\0' && *p != ',' &&
				       !ascii_is_space(*p))
					p++;
				end = p;
				descriptors++;
				if (!image_number(&descriptor, end, &value) ||
				    end - descriptor != 1 || value <= 0 ||
				    (*descriptor != 'w' &&
				     *descriptor != 'x')) {
					valid = false;
				} else {
					width = *descriptor == 'w';
					if (width) {
						const char *digit;
						for (digit = descriptor_start;
						     digit < descriptor;
						     digit++)
							if (!ascii_is_digit(
								    *digit))
								valid = false;
					}
				}
			}
		}
		if (*p == ',')
			p++;
		if (!valid || descriptors > 1 || url_end == url)
			continue;
		if (width)
			widths = true;
		else if (value == 1)
			has_one = true;
		image_consider(
			(struct html_image_candidate){
				.url = url,
				.length = (size_t)(url_end - url),
				.density = width ? value / fmax(source_size, 1)
						 : value},
			density,
			candidate);
	}
	if (!widths && !has_one && fallback != NULL && *fallback != '\0')
		image_consider((struct html_image_candidate){.url = fallback,
							     .length = strlen(
								     fallback),
							     .density = 1},
			       density,
			       candidate);
	return candidate->url != NULL;
}

static bool image_length(const char *text,
			 const char *end,
			 const css_unit_ctx *units,
			 double *length,
			 unsigned int depth)
{
	static const struct {
		const char *name;
		css_unit unit;
	} unit_names[] = {{"px", CSS_UNIT_PX},
			  {"vw", CSS_UNIT_VW},
			  {"vh", CSS_UNIT_VH},
			  {"vi", CSS_UNIT_VI},
			  {"vb", CSS_UNIT_VB},
			  {"vmin", CSS_UNIT_VMIN},
			  {"vmax", CSS_UNIT_VMAX},
			  {"em", CSS_UNIT_EM},
			  {"rem", CSS_UNIT_REM},
			  {"ex", CSS_UNIT_EX},
			  {"ch", CSS_UNIT_CH},
			  {"in", CSS_UNIT_IN},
			  {"cm", CSS_UNIT_CM},
			  {"mm", CSS_UNIT_MM},
			  {"q", CSS_UNIT_Q},
			  {"pt", CSS_UNIT_PT},
			  {"pc", CSS_UNIT_PC}};
	double value, factor = 1;
	const char *p = text;
	unsigned int i;

	while (p < end && ascii_is_space(*p))
		p++;
	while (end > p && ascii_is_space(end[-1]))
		end--;
	if (depth > 16)
		return false;
	if (end - p > 5 && end[-1] == ')' &&
	    (strncasecmp(p, "min(", 4) == 0 || strncasecmp(p, "max(", 4) == 0 ||
	     strncasecmp(p, "clamp(", 6) == 0)) {
		bool clamp = strncasecmp(p, "clamp(", 6) == 0;
		bool minimum = strncasecmp(p, "min(", 4) == 0;
		const char *term = p + (clamp ? 6 : 4), *q;
		double values[3], aggregate = 0, part;
		size_t count = 0;
		int nesting = 0;

		for (q = term; q < end; q++) {
			if (q == end - 1 || (*q == ',' && nesting == 0)) {
				if (!image_length(
					    term, q, units, &part, depth + 1))
					return false;
				if (clamp) {
					if (count >= 3)
						return false;
					values[count] = part;
				} else if (count == 0) {
					aggregate = part;
				} else {
					aggregate = minimum ? fmin(aggregate,
								   part)
							    : fmax(aggregate,
								   part);
				}
				count++;
				term = q + 1;
			} else if (*q == '(') {
				nesting++;
			} else if (*q == ')') {
				if (--nesting < 0)
					return false;
			}
		}
		if (nesting != 0 || count == 0 || (clamp && count != 3))
			return false;
		*length = clamp ? fmax(values[0], fmin(values[1], values[2]))
				: aggregate;
		return true;
	}
	if (depth > 0 || (end - p > 6 && strncasecmp(p, "calc(", 5) == 0 &&
			  end[-1] == ')')) {
		bool calc = end - p > 6 && strncasecmp(p, "calc(", 5) == 0 &&
			    end[-1] == ')';
		const char *term = calc ? p + 5 : p;
		const char *term_end = calc ? end - 1 : end;
		const char *q;
		int nesting = 0;
		double total = 0, part;
		int sign = 1;
		bool has_operator = false;
		for (q = term; q < term_end; q++) {
			if (*q == '(')
				nesting++;
			else if (*q == ')')
				nesting--;
			else if (nesting == 0 && (*q == '+' || *q == '-') &&
				 q > term && ascii_is_space(q[-1]) &&
				 q + 1 < term_end && ascii_is_space(q[1])) {
				if (!image_length(
					    term, q, units, &part, depth + 1))
					return false;
				total += sign * part;
				sign = *q == '-' ? -1 : 1;
				term = q + 1;
				has_operator = true;
			}
		}
		if (calc || has_operator) {
			if (nesting != 0 ||
			    !image_length(
				    term, term_end, units, &part, depth + 1))
				return false;
			*length = total + sign * part;
			return isfinite(*length);
		}
	}
	if (depth > 0 && p < end && (*p == '-' || *p == '+'))
		factor = *p++ == '-' ? -1 : 1;
	if (!image_number(&p, end, &value) || value > 1000000)
		return false;
	value *= factor;
	if (p == end && value == 0) {
		*length = 0;
		return true;
	}
	for (i = 0; i < sizeof(unit_names) / sizeof(unit_names[0]); i++) {
		if ((size_t)(end - p) == strlen(unit_names[i].name) &&
		    strncasecmp(p, unit_names[i].name, end - p) == 0) {
			double width = FIXTOFLT(units->viewport_width);
			double height = FIXTOFLT(units->viewport_height);

			switch (unit_names[i].unit) {
			case CSS_UNIT_VW:
			case CSS_UNIT_VI:
				*length = value * width / 100;
				return true;
			case CSS_UNIT_VH:
			case CSS_UNIT_VB:
				*length = value * height / 100;
				return true;
			case CSS_UNIT_VMIN:
				*length = value * fmin(width, height) / 100;
				return true;
			case CSS_UNIT_VMAX:
				*length = value * fmax(width, height) / 100;
				return true;
			case CSS_UNIT_Q:
				*length = value * 96 / 101.6;
				return true;
			case CSS_UNIT_CM:
				*length = value * 96 / 2.54;
				return true;
			case CSS_UNIT_MM:
				*length = value * 96 / 25.4;
				return true;
			case CSS_UNIT_PT:
				*length = value * 96 / 72;
				return true;
			default:
				break;
			}
			*length = FIXTOFLT(
				css_unit_len2css_px(NULL,
						    units,
						    FLTTOFIX(value),
						    unit_names[i].unit));
			return true;
		}
	}
	return false;
}

css_error html_image_source_size(const char *sizes,
				 css_select_ctx *ctx,
				 const css_unit_ctx *units,
				 const css_media *media,
				 double auto_size,
				 double *size)
{
	const char *p = sizes, *start;
	bool first = true;

	*size = FIXTOFLT(units->viewport_width);
	while (p != NULL && *p != '\0') {
		const char *end, *length;
		int nesting = 0;
		double value;
		bool matches, is_first = first;
		css_error error;

		first = false;
		while (ascii_is_space(*p) || *p == ',')
			p++;
		start = p;
		while (*p != '\0') {
			if (*p == '(')
				nesting++;
			else if (*p == ')')
				nesting--;
			else if (*p == ',' && nesting == 0)
				break;
			p++;
		}
		end = p;
		while (end > start && ascii_is_space(end[-1]))
			end--;
		length = end;
		nesting = 0;
		while (length > start) {
			if (length[-1] == ')')
				nesting++;
			else if (length[-1] == '(')
				nesting--;
			else if (ascii_is_space(length[-1]) && nesting == 0)
				break;
			length--;
		}
		if (end - length == 4 && strncasecmp(length, "auto", 4) == 0 &&
		    is_first && length == start && auto_size > 0) {
			value = auto_size;
		} else if (!image_length(length, end, units, &value, 0) ||
			   value < 0) {
			continue;
		}
		while (length > start && ascii_is_space(length[-1]))
			length--;
		error = css_select_ctx_match_media(
			ctx, start, length - start, units, media, &matches);
		if (error == CSS_NOMEM)
			return error;
		if (error == CSS_OK && matches) {
			*size = value;
			break;
		}
	}
	return CSS_OK;
}
