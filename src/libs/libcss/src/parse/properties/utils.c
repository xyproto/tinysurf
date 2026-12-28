/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#include <math.h>
#include <assert.h>
#include <string.h>
#include <strings.h>

#include "stylesheet.h"
#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"
#include "utils/parserutilserror.h"


/**
 * Parse list-style-type value
 *
 * \param c	 Parsing context
 * \param ident	 Identifier to consider
 * \param value	 Pointer to location to receive value
 * \return CSS_OK on success,
 *	   CSS_INVALID if the input is not valid
 */
css_error css__parse_list_style_type_value(css_language *c,
					   const css_token *ident,
					   uint16_t *value)
{
/* IDENT (disc, circle, square, decimal, decimal-leading-zero,
 *	  lower-roman, upper-roman, lower-greek, lower-latin,
 *	  upper-latin, armenian, georgian, lower-alpha, upper-alpha,
 *	  none)
 */
#define MAP_ENTRIES 52
	bool match;
	int midx;
	const struct {
		int stringid;
		int value;
	} mapping[MAP_ENTRIES] = {
		{DISC, LIST_STYLE_TYPE_DISC},
		{CIRCLE, LIST_STYLE_TYPE_CIRCLE},
		{SQUARE, LIST_STYLE_TYPE_SQUARE},
		{DECIMAL, LIST_STYLE_TYPE_DECIMAL},
		{DECIMAL_LEADING_ZERO, LIST_STYLE_TYPE_DECIMAL_LEADING_ZERO},
		{LOWER_ROMAN, LIST_STYLE_TYPE_LOWER_ROMAN},
		{UPPER_ROMAN, LIST_STYLE_TYPE_UPPER_ROMAN},
		{LOWER_GREEK, LIST_STYLE_TYPE_LOWER_GREEK},
		{LOWER_LATIN, LIST_STYLE_TYPE_LOWER_LATIN},
		{UPPER_LATIN, LIST_STYLE_TYPE_UPPER_LATIN},
		{ARMENIAN, LIST_STYLE_TYPE_ARMENIAN},
		{GEORGIAN, LIST_STYLE_TYPE_GEORGIAN},
		{LOWER_ALPHA, LIST_STYLE_TYPE_LOWER_ALPHA},
		{UPPER_ALPHA, LIST_STYLE_TYPE_UPPER_ALPHA},
		{NONE, LIST_STYLE_TYPE_NONE},
		{BINARY, LIST_STYLE_TYPE_BINARY},
		{OCTAL, LIST_STYLE_TYPE_OCTAL},
		{LOWER_HEXADECIMAL, LIST_STYLE_TYPE_LOWER_HEXADECIMAL},
		{UPPER_HEXADECIMAL, LIST_STYLE_TYPE_UPPER_HEXADECIMAL},
		{ARABIC_INDIC, LIST_STYLE_TYPE_ARABIC_INDIC},
		{LOWER_ARMENIAN, LIST_STYLE_TYPE_LOWER_ARMENIAN},
		{UPPER_ARMENIAN, LIST_STYLE_TYPE_UPPER_ARMENIAN},
		{BENGALI, LIST_STYLE_TYPE_BENGALI},
		{CAMBODIAN, LIST_STYLE_TYPE_CAMBODIAN},
		{KHMER, LIST_STYLE_TYPE_KHMER},
		{CJK_DECIMAL, LIST_STYLE_TYPE_CJK_DECIMAL},
		{DEVANAGARI, LIST_STYLE_TYPE_DEVANAGARI},
		{GUJARATI, LIST_STYLE_TYPE_GUJARATI},
		{GURMUKHI, LIST_STYLE_TYPE_GURMUKHI},
		{HEBREW, LIST_STYLE_TYPE_HEBREW},
		{KANNADA, LIST_STYLE_TYPE_KANNADA},
		{LAO, LIST_STYLE_TYPE_LAO},
		{MALAYALAM, LIST_STYLE_TYPE_MALAYALAM},
		{MONGOLIAN, LIST_STYLE_TYPE_MONGOLIAN},
		{MYANMAR, LIST_STYLE_TYPE_MYANMAR},
		{ORIYA, LIST_STYLE_TYPE_ORIYA},
		{PERSIAN, LIST_STYLE_TYPE_PERSIAN},
		{TAMIL, LIST_STYLE_TYPE_TAMIL},
		{TELUGU, LIST_STYLE_TYPE_TELUGU},
		{THAI, LIST_STYLE_TYPE_THAI},
		{TIBETAN, LIST_STYLE_TYPE_TIBETAN},
		{CJK_EARTHLY_BRANCH, LIST_STYLE_TYPE_CJK_EARTHLY_BRANCH},
		{CJK_HEAVENLY_STEM, LIST_STYLE_TYPE_CJK_HEAVENLY_STEM},
		{HIAGANA, LIST_STYLE_TYPE_HIAGANA},
		{HIAGANA_IROHA, LIST_STYLE_TYPE_HIAGANA_IROHA},
		{KATAKANA, LIST_STYLE_TYPE_KATAKANA},
		{KATAKANA_IROHA, LIST_STYLE_TYPE_KATAKANA_IROHA},
		{JAPANESE_INFORMAL, LIST_STYLE_TYPE_JAPANESE_INFORMAL},
		{JAPANESE_FORMAL, LIST_STYLE_TYPE_JAPANESE_FORMAL},
		{KOREAN_HANGUL_FORMAL, LIST_STYLE_TYPE_KOREAN_HANGUL_FORMAL},
		{KOREAN_HANJA_INFORMAL, LIST_STYLE_TYPE_KOREAN_HANJA_INFORMAL},
		{KOREAN_HANJA_FORMAL, LIST_STYLE_TYPE_KOREAN_HANJA_FORMAL}};

	for (midx = 0; midx < MAP_ENTRIES; midx++) {
		if ((lwc_string_caseless_isequal(
			     ident->idata,
			     c->strings[mapping[midx].stringid],
			     &match) == lwc_error_ok &&
		     match)) {
			*value = mapping[midx].value;
			return CSS_OK;
		}
	}

	return CSS_INVALID;
}


/**
 * Parse border-{top,right,bottom,left} shorthand
 *
 * \param c	  Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx	  Pointer to vector iteration context
 * \param side	  The side we're parsing for
 * \param result  Pointer to location to receive resulting style
 * \return CSS_OK on success,
 *	   CSS_NOMEM on memory exhaustion,
 *	   CSS_INVALID if the input is not valid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *		   If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__parse_border_side(css_language *c,
				 const parserutils_vector *vector,
				 int32_t *ctx,
				 css_style *result,
				 enum border_side_e side)
{
	int32_t orig_ctx = *ctx;
	int prev_ctx;
	const css_token *token;
	css_error error = CSS_OK;
	bool color = true;
	bool style = true;
	bool width = true;
	css_style *color_style;
	css_style *style_style;
	css_style *width_style;

	/* Firstly, handle inherit */
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	if (is_css_inherit(c, token)) {
		error = css_stylesheet_style_inherit(
			result, CSS_PROP_BORDER_TOP_COLOR + side);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_inherit(
			result, CSS_PROP_BORDER_TOP_STYLE + side);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_inherit(
			result, CSS_PROP_BORDER_TOP_WIDTH + side);
		if (error == CSS_OK)
			parserutils_vector_iterate(vector, ctx);

		return error;
	}

	/* allocate styles */
	error = css__stylesheet_style_create(c->sheet, &color_style);
	if (error != CSS_OK)
		return error;

	error = css__stylesheet_style_create(c->sheet, &style_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(color_style);
		return error;
	}

	error = css__stylesheet_style_create(c->sheet, &width_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(color_style);
		css__stylesheet_style_destroy(style_style);
		return error;
	}

	/* Attempt to parse the various longhand properties */
	do {
		prev_ctx = *ctx;
		error = CSS_OK;

		/* Ensure that we're not about to parse another inherit */
		token = parserutils_vector_peek(vector, *ctx);
		if (token != NULL && is_css_inherit(c, token)) {
			error = CSS_INVALID;
			goto css__parse_border_side_cleanup;
		}

		/* Try each property parser in turn, but only if we
		 * haven't already got a value for this property.
		 */
		if ((color) &&
		    (error = css__parse_border_side_color(
			     c,
			     vector,
			     ctx,
			     color_style,
			     CSS_PROP_BORDER_TOP_COLOR + side)) == CSS_OK) {
			color = false;
		} else if ((style) && (error = css__parse_border_side_style(
					       c,
					       vector,
					       ctx,
					       style_style,
					       CSS_PROP_BORDER_TOP_STYLE +
						       side)) == CSS_OK) {
			style = false;
		} else if ((width) && (error = css__parse_border_side_width(
					       c,
					       vector,
					       ctx,
					       width_style,
					       CSS_PROP_BORDER_TOP_WIDTH +
						       side)) == CSS_OK) {
			width = false;
		}

		if (error == CSS_OK) {
			consumeWhitespace(vector, ctx);

			token = parserutils_vector_peek(vector, *ctx);
		} else {
			/* Forcibly cause loop to exit */
			token = NULL;
		}
	} while (*ctx != prev_ctx && token != NULL);

	if (style) {
		error = css__stylesheet_style_appendOPV(
			style_style,
			CSS_PROP_BORDER_TOP_STYLE + side,
			0,
			BORDER_STYLE_NONE);
		if (error != CSS_OK)
			goto css__parse_border_side_cleanup;
	}

	if (width) {
		error = css__stylesheet_style_appendOPV(
			width_style,
			CSS_PROP_BORDER_TOP_WIDTH + side,
			0,
			BORDER_WIDTH_MEDIUM);
		if (error != CSS_OK)
			goto css__parse_border_side_cleanup;
	}

	if (color) {
		error = css__stylesheet_style_appendOPV(
			color_style,
			CSS_PROP_BORDER_TOP_COLOR + side,
			0,
			BORDER_COLOR_CURRENT_COLOR);
		if (error != CSS_OK)
			goto css__parse_border_side_cleanup;
	}

	error = css__stylesheet_merge_style(result, color_style);
	if (error != CSS_OK)
		goto css__parse_border_side_cleanup;

	error = css__stylesheet_merge_style(result, style_style);
	if (error != CSS_OK)
		goto css__parse_border_side_cleanup;

	error = css__stylesheet_merge_style(result, width_style);

css__parse_border_side_cleanup:
	css__stylesheet_style_destroy(color_style);
	css__stylesheet_style_destroy(style_style);
	css__stylesheet_style_destroy(width_style);

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

/**
 * Convert Hue Saturation Lightness value to RGB.
 *
 * \param[in]  hue Hue in degrees 0..360
 * \param[in]  sat Saturation value in percent 0..100
 * \param[in]  lit Lightness value in percent 0..100
 * \param[out] r   red component (0..25500)
 * \param[out] g   green component (0..25500)
 * \param[out] b   blue component (0..25500)
 */
static void HSL_to_RGB_fixed(css_fixed hue,
			     css_fixed sat,
			     css_fixed lit,
			     css_fixed *r,
			     css_fixed *g,
			     css_fixed *b)
{
	css_fixed min_rgb, max_rgb, chroma;
	css_fixed relative_hue, scaled_hue, mid1, mid2;
	int sextant;

#define ORGB(R, G, B)                                                          \
	*r = FMUL((R), F_255);                                                 \
	*g = FMUL((G), F_255);                                                 \
	*b = FMUL((B), F_255)

	/* If saturation is zero there is no hue and r = g = b = lit */
	if (sat == INTTOFIX(0)) {
		ORGB(lit, lit, lit);
		return;
	}

	/* Compute max(r,g,b) */
	if (lit <= INTTOFIX(50)) {
		max_rgb = FDIV(FMUL(lit, FADD(sat, F_100)), F_100);
	} else {
		max_rgb = FDIV(FSUB(FMUL(FADD(lit, sat), F_100),
				    FMUL(lit, sat)),
			       F_100);
	}

	/* Compute min(r,g,b) */
	min_rgb = FSUB(FMUL(lit, INTTOFIX(2)), max_rgb);

	/* We know that the value of at least one of the components is
	 * max(r,g,b) and that the value of at least one of the other
	 * components is min(r,g,b).
	 *
	 * We can determine which components have these values by
	 * considering which the sextant of the hexcone the hue lies
	 * in:
	 *
	 * Sextant:	max(r,g,b):	min(r,g,b):
	 *
	 * 0		r		b
	 * 1		g		b
	 * 2		g		r
	 * 3		b		r
	 * 4		b		g
	 * 5		r		g
	 *
	 * Thus, we need only compute the value of the third component
	 */

	/* Chroma is the difference between min and max */
	chroma = FSUB(max_rgb, min_rgb);

	/* Compute which sextant the hue lies in (truncates result) */
	hue = FDIV(FMUL(hue, INTTOFIX(6)), F_360);
	sextant = FIXTOINT(hue);

	/* Compute offset of hue from start of sextant */
	relative_hue = FSUB(hue, INTTOFIX(sextant));

	/* Scale offset by chroma */
	scaled_hue = FMUL(relative_hue, chroma);

	/* Compute potential values of the third colour component */
	mid1 = FADD(min_rgb, scaled_hue);
	mid2 = FSUB(max_rgb, scaled_hue);

	/* Populate result */
	switch (sextant) {
	case 0:
		ORGB(max_rgb, mid1, min_rgb);
		break;
	case 1:
		ORGB(mid2, max_rgb, min_rgb);
		break;
	case 2:
		ORGB(min_rgb, max_rgb, mid1);
		break;
	case 3:
		ORGB(min_rgb, mid2, max_rgb);
		break;
	case 4:
		ORGB(mid1, min_rgb, max_rgb);
		break;
	case 5:
		ORGB(max_rgb, min_rgb, mid2);
		break;
	}

#undef ORGB
}

/**
 * Convert Hue Saturation Lightness value to RGB.
 *
 * \param hue Hue in degrees 0..360
 * \param sat Saturation value in percent 0..100
 * \param lit Lightness value in percent 0..100
 * \param r red component
 * \param g green component
 * \param b blue component
 */
static void HSL_to_RGB(css_fixed hue,
		       css_fixed sat,
		       css_fixed lit,
		       uint8_t *r,
		       uint8_t *g,
		       uint8_t *b)
{
	css_fixed rf, gf, bf;

	HSL_to_RGB_fixed(hue, sat, lit, &rf, &gf, &bf);

	*r = FIXTOINT(FDIV(rf, F_100));
	*g = FIXTOINT(FDIV(gf, F_100));
	*b = FIXTOINT(FDIV(bf, F_100));
}

/**
 * Convert Hue Saturation Lightness value to RGB.
 *
 * \param hue   Hue in degrees 0..360
 * \param white Whiteness value in percent 0..100
 * \param black Blackness value in percent 0..100
 * \param r     red component
 * \param g     green component
 * \param b     blue component
 */
static void HWB_to_RGB(css_fixed hue,
		       css_fixed white,
		       css_fixed black,
		       uint8_t *r,
		       uint8_t *g,
		       uint8_t *b)
{
	if (FADD(white, black) >= F_100) {
		css_fixed grey = (FDIV(FMUL(white, F_255), FADD(white, black)));
		uint8_t grey_int = FIXTOINT(grey);

		*r = grey_int;
		*g = grey_int;
		*b = grey_int;
	} else {
		css_fixed rf, gf, bf; // 0..25500
		css_fixed val = FSUB(F_100, FADD(white, black)); // 0..100

		HSL_to_RGB_fixed(
			hue, INTTOFIX(100), INTTOFIX(50), &rf, &gf, &bf);

		*r = FIXTOINT(FDIV(FADD(FMUL(FDIV(rf, F_100), val),
					FMUL(white, F_255)),
				   F_100));
		*g = FIXTOINT(FDIV(FADD(FMUL(FDIV(gf, F_100), val),
					FMUL(white, F_255)),
				   F_100));
		*b = FIXTOINT(FDIV(FADD(FMUL(FDIV(bf, F_100), val),
					FMUL(white, F_255)),
				   F_100));
	}
}

/**
 * Parse a RGB(A) colour specifier
 *
 * It's up to the caller to reset the ctx if this fails.
 *
 * \param c       Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return true on success, false on error.
 */
static bool parse_rgb(css_language *c,
		      const parserutils_vector *vector,
		      int32_t *ctx,
		      uint32_t *result)
{
	const css_token *token;
	css_token_type valid = CSS_TOKEN_NUMBER;
	uint8_t r = 0, g = 0, b = 0, a = 0xff;
	uint8_t *components[4] = {&r, &g, &b, &a};
	bool legacy = false;
	bool had_none = false;

	for (int i = 0; i < 4; i++) {
		uint8_t *component;
		css_fixed num;
		size_t consumed = 0;
		int32_t intval;
		bool int_only;
		bool match;

		component = components[i];

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			return false;
		} else if (!legacy && token->type == CSS_TOKEN_IDENT &&
			   lwc_string_caseless_isequal(
				   token->idata, c->strings[NONE], &match) ==
				   lwc_error_ok &&
			   match) {
			had_none = true;
		} else {
			if (token->type != CSS_TOKEN_NUMBER &&
			    token->type != CSS_TOKEN_PERCENTAGE) {
				return false;
			}

			if (i == 0) {
				valid = token->type;
			} else if (legacy && i < 3 && token->type != valid) {
				return false;
			} else {
				valid = token->type;
			}

			/* The alpha channel may be a float */
			if (i < 3) {
				int_only = (valid == CSS_TOKEN_NUMBER);
			} else {
				int_only = false;
			}

			num = css__number_from_lwc_string(token->idata,
							  int_only,
							  &consumed);
			if (consumed != lwc_string_length(token->idata)) {
				return false;
			}

			if (valid == CSS_TOKEN_NUMBER) {
				if (i == 3) {
					/* alpha channel */
					intval = FIXTOINT(FMUL(num, F_255));
				} else {
					/* colour channels */
					intval = FIXTOINT(num);
				}
			} else {
				intval = FIXTOINT(
					FDIV(FMUL(num, F_255), F_100));
			}

			if (intval > 255) {
				*component = 255;
			} else if (intval < 0) {
				*component = 0;
			} else {
				*component = intval;
			}
		}

		parserutils_vector_iterate(vector, ctx);

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			return false;
		}

		if (i == 0 && tokenIsChar(token, ',') && !had_none) {
			legacy = true;
		}

		if (i >= 2 && tokenIsChar(token, ')')) {
			parserutils_vector_iterate(vector, ctx);
			break;

		} else if (legacy) {
			if (!tokenIsChar(token, ',')) {
				return false;
			}
			parserutils_vector_iterate(vector, ctx);

		} else if (i == 2) {
			if (!tokenIsChar(token, '/')) {
				return false;
			}
			parserutils_vector_iterate(vector, ctx);
		}
	}

	*result = ((unsigned)a << 24) | (r << 16) | (g << 8) | b;

	return true;
}

/**
 * Parse a HSL(A) colour specifier (hue, saturation, lightness)
 *
 * It's up to the caller to reset the ctx if this fails.
 *
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return true on success, false on error.
 */
static bool
parse_hsl(const parserutils_vector *vector, int32_t *ctx, uint32_t *result)
{
	const css_token *token;
	size_t consumed = 0;
	css_fixed hue, sat, lit;
	int32_t alpha = 255;
	bool legacy = false;
	css_error error;
	uint8_t r = 0, g = 0, b = 0, a = 0xff;

	/* hue is a number without a unit representing an
	 * angle (0-360) degrees, or it can be an angle dimension.
	 */
	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if ((token == NULL) || (token->type != CSS_TOKEN_NUMBER &&
				token->type != CSS_TOKEN_DIMENSION)) {
		return false;
	}

	hue = css__number_from_lwc_string(token->idata, false, &consumed);

	switch (token->type) {
	case CSS_TOKEN_NUMBER:
		if (consumed != lwc_string_length(token->idata)) {
			return false; /* failed to consume the whole string as a
					 number */
		}
		break;
	case CSS_TOKEN_DIMENSION: {
		size_t len = lwc_string_length(token->idata);
		const char *data = lwc_string_data(token->idata);
		uint32_t unit = UNIT_DEG;

		error = css__parse_unit_keyword(data + consumed,
						len - consumed,
						&unit);
		if (error != CSS_OK) {
			return false;
		}

		switch (unit) {
		case UNIT_DEG:
			break;
		case UNIT_RAD:
			hue = FDIV(FMUL(hue, F_180), F_PI);
			break;
		case UNIT_GRAD:
			hue = FMUL(hue, FLTTOFIX(0.9));
			break;
		case UNIT_TURN:
			hue = FMUL(hue, F_360);
			break;
		default:
			return false;
		}
	} break;
	default:
		return false; /* unexpected token type */
	}

	/* Normalise hue to the range [0, 360) */
	while (hue < 0)
		hue += F_360;
	while (hue >= F_360)
		hue -= F_360;

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		return false;
	}

	if (tokenIsChar(token, ',')) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		legacy = true;
	}

	/* saturation */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return false;

	if ((token->type != CSS_TOKEN_PERCENTAGE) &&
	    (token->type != CSS_TOKEN_NUMBER || legacy)) {
		return false;
	}

	sat = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata)) {
		/* failed to consume the whole string as a number */
		return false;
	}

	/* Normalise saturation to the range [0, 100] */
	if (sat < INTTOFIX(0))
		sat = INTTOFIX(0);
	else if (sat > INTTOFIX(100))
		sat = INTTOFIX(100);

	consumeWhitespace(vector, ctx);

	if (legacy) {
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || !tokenIsChar(token, ',')) {
			return false;
		}

		consumeWhitespace(vector, ctx);
	}

	/* lightness */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return false;

	if ((token->type != CSS_TOKEN_PERCENTAGE) &&
	    (token->type != CSS_TOKEN_NUMBER || legacy)) {
		return false;
	}

	lit = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata)) {
		/* failed to consume the whole string as a number */
		return false;
	}

	/* Normalise lightness to the range [0, 100] */
	if (lit < INTTOFIX(0))
		lit = INTTOFIX(0);
	else if (lit > INTTOFIX(100))
		lit = INTTOFIX(100);

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);

	if ((legacy && tokenIsChar(token, ',')) ||
	    (!legacy && tokenIsChar(token, '/'))) {
		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
		if ((token == NULL) || (token->type != CSS_TOKEN_NUMBER &&
					token->type != CSS_TOKEN_PERCENTAGE)) {
			return false;
		}

		alpha = css__number_from_lwc_string(token->idata,
						    false,
						    &consumed);
		if (consumed != lwc_string_length(token->idata)) {
			/* failed to consume the whole string as a number */
			return false;
		}

		if (token->type == CSS_TOKEN_NUMBER) {
			alpha = FIXTOINT(FMUL(alpha, F_255));
		} else {
			alpha = FIXTOINT(FDIV(FMUL(alpha, F_255), F_100));
		}

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
	}

	if (!tokenIsChar(token, ')'))
		return false;

	/* have a valid HSV entry, convert to RGB */
	HSL_to_RGB(hue, sat, lit, &r, &g, &b);

	/* apply alpha */
	if (alpha > 255) {
		a = 255;
	} else if (alpha < 0) {
		a = 0;
	} else {
		a = alpha;
	}

	*result = ((unsigned)a << 24) | (r << 16) | (g << 8) | b;
	return true;
}

static bool parse_ok_component(const parserutils_vector *vector,
			       int32_t *ctx,
			       bool is_hue,
			       double pct_scale,
			       double *value)
{
	const css_token *token;
	const char *data;
	size_t len, consumed = 0;
	uint32_t unit = UNIT_DEG;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || token->idata == NULL) {
		return false;
	}
	data = lwc_string_data(token->idata);
	len = lwc_string_length(token->idata);

	if (token->type == CSS_TOKEN_IDENT) {
		*value = 0;
		return len == 4 && strncasecmp(data, "none", 4) == 0;
	}
	if (token->type != CSS_TOKEN_NUMBER &&
	    !(token->type == CSS_TOKEN_PERCENTAGE && !is_hue) &&
	    !(token->type == CSS_TOKEN_DIMENSION && is_hue)) {
		return false;
	}

	*value = FIXTOFLT(
		css__number_from_lwc_string(token->idata, false, &consumed));
	if (token->type == CSS_TOKEN_PERCENTAGE) {
		*value *= pct_scale / 100;
	} else if (token->type == CSS_TOKEN_DIMENSION) {
		if (css__parse_unit_keyword(
			    data + consumed, len - consumed, &unit) != CSS_OK) {
			return false;
		}
		consumed = len;
		switch (unit) {
		case UNIT_DEG:
			break;
		case UNIT_RAD:
			*value *= 180 / M_PI;
			break;
		case UNIT_GRAD:
			*value *= 0.9;
			break;
		case UNIT_TURN:
			*value *= 360;
			break;
		default:
			return false;
		}
	}
	return consumed == len;
}

static uint32_t linear_to_srgb8(double v)
{
	v = v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - 0.055;
	return (uint32_t)(fmin(fmax(v, 0), 1) * 255 + 0.5);
}

static double srgb8_to_linear(uint32_t v)
{
	double c = (v & 0xff) / 255.0;

	return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static uint32_t oklab_to_argb(const double lab[3], double alpha)
{
	double l = lab[0] + 0.3963377774 * lab[1] + 0.2158037573 * lab[2];
	double m = lab[0] - 0.1055613458 * lab[1] - 0.0638541728 * lab[2];
	double s = lab[0] - 0.0894841775 * lab[1] - 1.2914855480 * lab[2];

	l = l * l * l;
	m = m * m * m;
	s = s * s * s;

	return ((uint32_t)(alpha * 255 + 0.5) << 24) |
	       (linear_to_srgb8(4.0767416621 * l - 3.3077115913 * m +
				0.2309699292 * s)
		<< 16) |
	       (linear_to_srgb8(-1.2684380046 * l + 2.6097574011 * m -
				0.3413193965 * s)
		<< 8) |
	       linear_to_srgb8(-0.0041960863 * l - 0.7034186147 * m +
			       1.7076147010 * s);
}

static void argb_to_oklab(uint32_t argb, double lab[3])
{
	double r = srgb8_to_linear(argb >> 16);
	double g = srgb8_to_linear(argb >> 8);
	double b = srgb8_to_linear(argb);
	double l = cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
	double m = cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
	double s = cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);

	lab[0] = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
	lab[1] = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
	lab[2] = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
}

static bool token_is(const css_token *token, const char *name)
{
	size_t len = strlen(name);

	return token != NULL && token->idata != NULL &&
	       lwc_string_length(token->idata) == len &&
	       strncasecmp(lwc_string_data(token->idata), name, len) == 0;
}

static bool parse_mix_percentage(const parserutils_vector *vector,
				 int32_t *ctx,
				 double *percentage)
{
	const css_token *token;
	size_t consumed = 0;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL || token->type != CSS_TOKEN_PERCENTAGE) {
		return true;
	}
	if (*percentage >= 0) {
		return false;
	}
	*percentage = FIXTOFLT(
		css__number_from_lwc_string(token->idata, false, &consumed));
	parserutils_vector_iterate(vector, ctx);
	consumeWhitespace(vector, ctx);
	return *percentage >= 0 && *percentage <= 100;
}

static double mix_hue(double from, double to, double weight, const char *method)
{
	double delta = to - from;

	if (method[0] == 's') {
		if (delta > 180) {
			from += 360;
		} else if (delta < -180) {
			to += 360;
		}
	} else if (method[0] == 'l') {
		if (delta > 0 && delta < 180) {
			from += 360;
		} else if (delta > -180 && delta <= 0) {
			to += 360;
		}
	} else if (method[0] == 'i') {
		if (delta < 0) {
			to += 360;
		}
	} else if (delta > 0) {
		from += 360;
	}
	return from * (1 - weight) + to * weight;
}

static bool parse_color_mix(css_language *c,
			    const parserutils_vector *vector,
			    int32_t *ctx,
			    uint32_t *result)
{
	static const char *const spaces[] = {
		"srgb", "srgb-linear", "oklab", "oklch"};
	static const char *const methods[] = {
		"shorter", "longer", "increasing", "decreasing"};
	const char *method = methods[0];
	const css_token *token;
	uint32_t colours[2];
	double weights[2] = {-1, -1}, v[2][3], alpha[2], mixed[3];
	double sum, weight, a;
	int space;

	consumeWhitespace(vector, ctx);
	if (!token_is(parserutils_vector_iterate(vector, ctx), "in")) {
		return false;
	}
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	for (space = 0; space < 4 && !token_is(token, spaces[space]); space++)
		;
	if (space == 4) {
		return false;
	}
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (space == 3 && token != NULL && token->type == CSS_TOKEN_IDENT) {
		int i;

		for (i = 0; i < 4 && !token_is(token, methods[i]); i++)
			;
		if (i == 4) {
			return false;
		}
		method = methods[i];
		consumeWhitespace(vector, ctx);
		if (!token_is(parserutils_vector_iterate(vector, ctx), "hue")) {
			return false;
		}
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
	}

	for (int i = 0; i < 2; i++) {
		uint16_t type;

		if (!tokenIsChar(token, ',') ||
		    !parse_mix_percentage(vector, ctx, &weights[i]) ||
		    css__parse_colour_specifier(
			    c, vector, ctx, &type, &colours[i]) != CSS_OK ||
		    type == COLOR_CURRENT_COLOR ||
		    !parse_mix_percentage(vector, ctx, &weights[i])) {
			return false;
		}
		token = parserutils_vector_iterate(vector, ctx);
	}
	if (!tokenIsChar(token, ')')) {
		return false;
	}

	if (weights[0] < 0 && weights[1] < 0) {
		weights[0] = weights[1] = 50;
	} else if (weights[0] < 0) {
		weights[0] = 100 - weights[1];
	} else if (weights[1] < 0) {
		weights[1] = 100 - weights[0];
	}
	sum = weights[0] + weights[1];
	if (sum <= 0) {
		return false;
	}
	weight = weights[1] / sum;

	for (int i = 0; i < 2; i++) {
		alpha[i] = (colours[i] >> 24) / 255.0;
		for (int j = 0; j < 3; j++) {
			uint32_t channel = colours[i] >> (16 - 8 * j);

			v[i][j] = space == 0 ? (channel & 0xff) / 255.0
					     : srgb8_to_linear(channel);
		}
		if (space >= 2) {
			argb_to_oklab(colours[i], v[i]);
		}
		if (space == 3) {
			double chroma = hypot(v[i][1], v[i][2]);
			double hue = atan2(v[i][2], v[i][1]) * 180 / M_PI;

			v[i][1] = chroma;
			v[i][2] = hue < 0 ? hue + 360 : hue;
		}
	}
	if (space == 3) {
		if (v[0][1] < 0.0004) {
			v[0][2] = v[1][2];
		} else if (v[1][1] < 0.0004) {
			v[1][2] = v[0][2];
		}
	}

	a = alpha[0] * (1 - weight) + alpha[1] * weight;
	for (int j = 0; j < 3; j++) {
		if (space == 3 && j == 2) {
			mixed[j] = mix_hue(v[0][j], v[1][j], weight, method);
		} else {
			mixed[j] = a <= 0 ? 0
					  : (v[0][j] * alpha[0] * (1 - weight) +
					     v[1][j] * alpha[1] * weight) /
						    a;
		}
	}
	a *= fmin(sum / 100, 1);

	if (space == 3) {
		double chroma = mixed[1], hue = mixed[2] * M_PI / 180;

		mixed[1] = chroma * cos(hue);
		mixed[2] = chroma * sin(hue);
	}
	if (space >= 2) {
		*result = oklab_to_argb(mixed, a);
	} else {
		*result = (uint32_t)(a * 255 + 0.5) << 24;
		for (int j = 0; j < 3; j++) {
			*result |= (space == 0
					    ? (uint32_t)(mixed[j] * 255 + 0.5)
					    : linear_to_srgb8(mixed[j]))
				   << (16 - 8 * j);
		}
	}
	return true;
}

static bool parse_ok_colour(const parserutils_vector *vector,
			    int32_t *ctx,
			    bool polar,
			    uint32_t *result)
{
	const css_token *token;
	double lightness, a, b, alpha = 1;

	if (!parse_ok_component(vector, ctx, false, 1, &lightness) ||
	    !parse_ok_component(vector, ctx, false, 0.4, &a) ||
	    !parse_ok_component(vector, ctx, polar, 0.4, &b)) {
		return false;
	}
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (tokenIsChar(token, '/')) {
		if (!parse_ok_component(vector, ctx, false, 1, &alpha)) {
			return false;
		}
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
	}
	if (!tokenIsChar(token, ')')) {
		return false;
	}

	lightness = fmin(fmax(lightness, 0), 1);
	alpha = fmin(fmax(alpha, 0), 1);
	if (polar) {
		double chroma = fmax(a, 0), hue = b * M_PI / 180;

		a = chroma * cos(hue);
		b = chroma * sin(hue);
	}

	*result = oklab_to_argb((const double[3]){lightness, a, b}, alpha);
	return true;
}

/**
 * Parse a HWB colour specifier (hue, whiteness, blackness)
 *
 * It's up to the caller to reset the ctx if this fails.
 *
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return true on success, false on error.
 */
static bool
parse_hwb(const parserutils_vector *vector, int32_t *ctx, uint32_t *result)
{
	const css_token *token;
	size_t consumed = 0;
	css_fixed hue, white, black;
	int32_t alpha = 255;
	css_error error;
	uint8_t r = 0, g = 0, b = 0, a = 0xff;

	/* hue is a number without a unit representing an
	 * angle (0-360) degrees, or it can be an angle dimension.
	 */
	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if ((token == NULL) || (token->type != CSS_TOKEN_NUMBER &&
				token->type != CSS_TOKEN_DIMENSION)) {
		return false;
	}

	hue = css__number_from_lwc_string(token->idata, false, &consumed);

	switch (token->type) {
	case CSS_TOKEN_NUMBER:
		if (consumed != lwc_string_length(token->idata)) {
			return false; /* failed to consume the whole string as a
					 number */
		}
		break;
	case CSS_TOKEN_DIMENSION: {
		size_t len = lwc_string_length(token->idata);
		const char *data = lwc_string_data(token->idata);
		uint32_t unit = UNIT_DEG;

		error = css__parse_unit_keyword(data + consumed,
						len - consumed,
						&unit);
		if (error != CSS_OK) {
			return false;
		}

		switch (unit) {
		case UNIT_DEG:
			break;
		case UNIT_RAD:
			hue = FDIV(FMUL(hue, F_180), F_PI);
			break;
		case UNIT_GRAD:
			hue = FMUL(hue, FLTTOFIX(0.9));
			break;
		case UNIT_TURN:
			hue = FMUL(hue, F_360);
			break;
		default:
			return false;
		}
	} break;
	default:
		return false; /* unexpected token type */
	}

	/* Normalise hue to the range [0, 360) */
	while (hue < 0)
		hue += F_360;
	while (hue >= F_360)
		hue -= F_360;

	consumeWhitespace(vector, ctx);

	/* whiteness */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return false;

	if ((token->type != CSS_TOKEN_PERCENTAGE) &&
	    (token->type != CSS_TOKEN_NUMBER)) {
		return false;
	}

	white = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata)) {
		/* failed to consume the whole string as a number */
		return false;
	}

	/* Normalise whiteness to the range [0, 100] */
	if (white < INTTOFIX(0))
		white = INTTOFIX(0);
	else if (white > INTTOFIX(100))
		white = INTTOFIX(100);

	consumeWhitespace(vector, ctx);

	/* blackness */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return false;

	if ((token->type != CSS_TOKEN_PERCENTAGE) &&
	    (token->type != CSS_TOKEN_NUMBER)) {
		return false;
	}

	black = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata)) {
		/* failed to consume the whole string as a number */
		return false;
	}

	/* Normalise blackness to the range [0, 100] */
	if (black < INTTOFIX(0))
		black = INTTOFIX(0);
	else if (black > INTTOFIX(100))
		black = INTTOFIX(100);

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);

	if (tokenIsChar(token, '/')) {
		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
		if ((token == NULL) || (token->type != CSS_TOKEN_NUMBER &&
					token->type != CSS_TOKEN_PERCENTAGE)) {
			return false;
		}

		alpha = css__number_from_lwc_string(token->idata,
						    false,
						    &consumed);
		if (consumed != lwc_string_length(token->idata)) {
			/* failed to consume the whole string as a number */
			return false;
		}

		if (token->type == CSS_TOKEN_NUMBER) {
			alpha = FIXTOINT(FMUL(alpha, F_255));
		} else {
			alpha = FIXTOINT(FDIV(FMUL(alpha, F_255), F_100));
		}

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
	}

	if (!tokenIsChar(token, ')'))
		return false;

	/* have a valid HSV entry, convert to RGB */
	HWB_to_RGB(hue, white, black, &r, &g, &b);

	/* apply alpha */
	if (alpha > 255) {
		a = 255;
	} else if (alpha < 0) {
		a = 0;
	} else {
		a = alpha;
	}

	*result = ((unsigned)a << 24) | (r << 16) | (g << 8) | b;
	return true;
}

/**
 * Parse a colour specifier
 *
 * \param c       Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param value   Pointer to location to receive value
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return CSS_OK      on success,
 *         CSS_INVALID if the input is invalid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__parse_colour_specifier(css_language *c,
				      const parserutils_vector *vector,
				      int32_t *ctx,
				      uint16_t *value,
				      uint32_t *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	bool match;
	css_error error;

	consumeWhitespace(vector, ctx);

	/* IDENT(<colour name>) |
	 * HASH(rgb | rgba | rrggbb | rrggbbaa) |
	 * FUNCTION(rgb) [ [ NUMBER | PERCENTAGE ] ',' ] {3} ')'
	 * FUNCTION(rgba) [ [ NUMBER | PERCENTAGE ] ',' ] {4} ')'
	 * FUNCTION(hsl) ANGLE ',' PERCENTAGE ',' PERCENTAGE  ')'
	 * FUNCTION(hsla) ANGLE ',' PERCENTAGE ',' PERCENTAGE ',' NUMBER ')'
	 *
	 * For quirks, NUMBER | DIMENSION | IDENT, too
	 * I.E. "123456" -> NUMBER, "1234f0" -> DIMENSION, "f00000" -> IDENT
	 */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL ||
	    (token->type != CSS_TOKEN_IDENT && token->type != CSS_TOKEN_HASH &&
	     token->type != CSS_TOKEN_FUNCTION)) {
		if (c->sheet->quirks_allowed == false || token == NULL ||
		    (token->type != CSS_TOKEN_NUMBER &&
		     token->type != CSS_TOKEN_DIMENSION))
			goto invalid;
	}

	if (token->type == CSS_TOKEN_IDENT) {
		if ((lwc_string_caseless_isequal(token->idata,
						 c->strings[TRANSPARENT],
						 &match) == lwc_error_ok &&
		     match)) {
			*value = COLOR_TRANSPARENT;
			*result = 0; /* black transparent */
			return CSS_OK;
		} else if ((lwc_string_caseless_isequal(
				    token->idata,
				    c->strings[CURRENTCOLOR],
				    &match) == lwc_error_ok &&
			    match)) {
			*value = COLOR_CURRENT_COLOR;
			*result = 0;
			return CSS_OK;
		}

		error = css__parse_named_colour(c, token->idata, result);
		if (error != CSS_OK && c->sheet->quirks_allowed) {
			error = css__parse_hash_colour(token->idata, result);
			if (error == CSS_OK)
				c->sheet->quirks_used = true;
		}

		if (error != CSS_OK)
			goto invalid;
	} else if (token->type == CSS_TOKEN_HASH) {
		error = css__parse_hash_colour(token->idata, result);
		if (error != CSS_OK)
			goto invalid;
	} else if (c->sheet->quirks_allowed &&
		   token->type == CSS_TOKEN_NUMBER) {
		error = css__parse_hash_colour(token->idata, result);
		if (error == CSS_OK)
			c->sheet->quirks_used = true;
		else
			goto invalid;
	} else if (c->sheet->quirks_allowed &&
		   token->type == CSS_TOKEN_DIMENSION) {
		error = css__parse_hash_colour(token->idata, result);
		if (error == CSS_OK)
			c->sheet->quirks_used = true;
		else
			goto invalid;
	} else if (token->type == CSS_TOKEN_FUNCTION) {
		if ((lwc_string_caseless_isequal(token->idata,
						 c->strings[RGB],
						 &match) == lwc_error_ok &&
		     match)) {
			if (!parse_rgb(c, vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				    token->idata, c->strings[RGBA], &match) ==
				    lwc_error_ok &&
			    match)) {
			if (!parse_rgb(c, vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				    token->idata, c->strings[HSL], &match) ==
				    lwc_error_ok &&
			    match)) {
			if (!parse_hsl(vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				    token->idata, c->strings[HSLA], &match) ==
				    lwc_error_ok &&
			    match)) {
			if (!parse_hsl(vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				    token->idata, c->strings[HWB], &match) ==
				    lwc_error_ok &&
			    match)) {
			if (!parse_hwb(vector, ctx, result)) {
				goto invalid;
			}
		} else if (lwc_string_length(token->idata) == 5 &&
			   (strncasecmp(lwc_string_data(token->idata),
					"oklch",
					5) == 0 ||
			    strncasecmp(lwc_string_data(token->idata),
					"oklab",
					5) == 0)) {
			const char *name = lwc_string_data(token->idata);

			if (!parse_ok_colour(vector,
					     ctx,
					     name[3] == 'c' || name[3] == 'C',
					     result)) {
				goto invalid;
			}
		} else if (token_is(token, "color-mix")) {
			if (!parse_color_mix(c, vector, ctx, result)) {
				goto invalid;
			}
		} else {
			goto invalid;
		}
	}

	*value = COLOR_SET;

	return CSS_OK;

invalid:
	*ctx = orig_ctx;
	return CSS_INVALID;
}

/**
 * Parse a named colour
 *
 * \param c       Parsing context
 * \param data    Colour name string
 * \param result  Pointer to location to receive result
 * \return CSS_OK      on success,
 *         CSS_INVALID if the colour name is unknown
 */
css_error
css__parse_named_colour(css_language *c, lwc_string *data, uint32_t *result)
{
	static const uint32_t colourmap[LAST_COLOUR + 1 - FIRST_COLOUR] = {
		0xfff0f8ff, /* ALICEBLUE */
		0xfffaebd7, /* ANTIQUEWHITE */
		0xff00ffff, /* AQUA */
		0xff7fffd4, /* AQUAMARINE */
		0xfff0ffff, /* AZURE */
		0xfff5f5dc, /* BEIGE */
		0xffffe4c4, /* BISQUE */
		0xff000000, /* BLACK */
		0xffffebcd, /* BLANCHEDALMOND */
		0xff0000ff, /* BLUE */
		0xff8a2be2, /* BLUEVIOLET */
		0xffa52a2a, /* BROWN */
		0xffdeb887, /* BURLYWOOD */
		0xff5f9ea0, /* CADETBLUE */
		0xff7fff00, /* CHARTREUSE */
		0xffd2691e, /* CHOCOLATE */
		0xffff7f50, /* CORAL */
		0xff6495ed, /* CORNFLOWERBLUE */
		0xfffff8dc, /* CORNSILK */
		0xffdc143c, /* CRIMSON */
		0xff00ffff, /* CYAN */
		0xff00008b, /* DARKBLUE */
		0xff008b8b, /* DARKCYAN */
		0xffb8860b, /* DARKGOLDENROD */
		0xffa9a9a9, /* DARKGRAY */
		0xff006400, /* DARKGREEN */
		0xffa9a9a9, /* DARKGREY */
		0xffbdb76b, /* DARKKHAKI */
		0xff8b008b, /* DARKMAGENTA */
		0xff556b2f, /* DARKOLIVEGREEN */
		0xffff8c00, /* DARKORANGE */
		0xff9932cc, /* DARKORCHID */
		0xff8b0000, /* DARKRED */
		0xffe9967a, /* DARKSALMON */
		0xff8fbc8f, /* DARKSEAGREEN */
		0xff483d8b, /* DARKSLATEBLUE */
		0xff2f4f4f, /* DARKSLATEGRAY */
		0xff2f4f4f, /* DARKSLATEGREY */
		0xff00ced1, /* DARKTURQUOISE */
		0xff9400d3, /* DARKVIOLET */
		0xffff1493, /* DEEPPINK */
		0xff00bfff, /* DEEPSKYBLUE */
		0xff696969, /* DIMGRAY */
		0xff696969, /* DIMGREY */
		0xff1e90ff, /* DODGERBLUE */
		0xffd19275, /* FELDSPAR */
		0xffb22222, /* FIREBRICK */
		0xfffffaf0, /* FLORALWHITE */
		0xff228b22, /* FORESTGREEN */
		0xffff00ff, /* FUCHSIA */
		0xffdcdcdc, /* GAINSBORO */
		0xfff8f8ff, /* GHOSTWHITE */
		0xffffd700, /* GOLD */
		0xffdaa520, /* GOLDENROD */
		0xff808080, /* GRAY */
		0xff008000, /* GREEN */
		0xffadff2f, /* GREENYELLOW */
		0xff808080, /* GREY */
		0xfff0fff0, /* HONEYDEW */
		0xffff69b4, /* HOTPINK */
		0xffcd5c5c, /* INDIANRED */
		0xff4b0082, /* INDIGO */
		0xfffffff0, /* IVORY */
		0xfff0e68c, /* KHAKI */
		0xffe6e6fa, /* LAVENDER */
		0xfffff0f5, /* LAVENDERBLUSH */
		0xff7cfc00, /* LAWNGREEN */
		0xfffffacd, /* LEMONCHIFFON */
		0xffadd8e6, /* LIGHTBLUE */
		0xfff08080, /* LIGHTCORAL */
		0xffe0ffff, /* LIGHTCYAN */
		0xfffafad2, /* LIGHTGOLDENRODYELLOW */
		0xffd3d3d3, /* LIGHTGRAY */
		0xff90ee90, /* LIGHTGREEN */
		0xffd3d3d3, /* LIGHTGREY */
		0xffffb6c1, /* LIGHTPINK */
		0xffffa07a, /* LIGHTSALMON */
		0xff20b2aa, /* LIGHTSEAGREEN */
		0xff87cefa, /* LIGHTSKYBLUE */
		0xff8470ff, /* LIGHTSLATEBLUE */
		0xff778899, /* LIGHTSLATEGRAY */
		0xff778899, /* LIGHTSLATEGREY */
		0xffb0c4de, /* LIGHTSTEELBLUE */
		0xffffffe0, /* LIGHTYELLOW */
		0xff00ff00, /* LIME */
		0xff32cd32, /* LIMEGREEN */
		0xfffaf0e6, /* LINEN */
		0xffff00ff, /* MAGENTA */
		0xff800000, /* MAROON */
		0xff66cdaa, /* MEDIUMAQUAMARINE */
		0xff0000cd, /* MEDIUMBLUE */
		0xffba55d3, /* MEDIUMORCHID */
		0xff9370db, /* MEDIUMPURPLE */
		0xff3cb371, /* MEDIUMSEAGREEN */
		0xff7b68ee, /* MEDIUMSLATEBLUE */
		0xff00fa9a, /* MEDIUMSPRINGGREEN */
		0xff48d1cc, /* MEDIUMTURQUOISE */
		0xffc71585, /* MEDIUMVIOLETRED */
		0xff191970, /* MIDNIGHTBLUE */
		0xfff5fffa, /* MINTCREAM */
		0xffffe4e1, /* MISTYROSE */
		0xffffe4b5, /* MOCCASIN */
		0xffffdead, /* NAVAJOWHITE */
		0xff000080, /* NAVY */
		0xfffdf5e6, /* OLDLACE */
		0xff808000, /* OLIVE */
		0xff6b8e23, /* OLIVEDRAB */
		0xffffa500, /* ORANGE */
		0xffff4500, /* ORANGERED */
		0xffda70d6, /* ORCHID */
		0xffeee8aa, /* PALEGOLDENROD */
		0xff98fb98, /* PALEGREEN */
		0xffafeeee, /* PALETURQUOISE */
		0xffdb7093, /* PALEVIOLETRED */
		0xffffefd5, /* PAPAYAWHIP */
		0xffffdab9, /* PEACHPUFF */
		0xffcd853f, /* PERU */
		0xffffc0cb, /* PINK */
		0xffdda0dd, /* PLUM */
		0xffb0e0e6, /* POWDERBLUE */
		0xff800080, /* PURPLE */
		0xffff0000, /* RED */
		0xffbc8f8f, /* ROSYBROWN */
		0xff4169e1, /* ROYALBLUE */
		0xff8b4513, /* SADDLEBROWN */
		0xfffa8072, /* SALMON */
		0xfff4a460, /* SANDYBROWN */
		0xff2e8b57, /* SEAGREEN */
		0xfffff5ee, /* SEASHELL */
		0xffa0522d, /* SIENNA */
		0xffc0c0c0, /* SILVER */
		0xff87ceeb, /* SKYBLUE */
		0xff6a5acd, /* SLATEBLUE */
		0xff708090, /* SLATEGRAY */
		0xff708090, /* SLATEGREY */
		0xfffffafa, /* SNOW */
		0xff00ff7f, /* SPRINGGREEN */
		0xff4682b4, /* STEELBLUE */
		0xffd2b48c, /* TAN */
		0xff008080, /* TEAL */
		0xffd8bfd8, /* THISTLE */
		0xffff6347, /* TOMATO */
		0xff40e0d0, /* TURQUOISE */
		0xffee82ee, /* VIOLET */
		0xffd02090, /* VIOLETRED */
		0xfff5deb3, /* WHEAT */
		0xffffffff, /* WHITE */
		0xfff5f5f5, /* WHITESMOKE */
		0xffffff00, /* YELLOW */
		0xff9acd32 /* YELLOWGREEN */
	};
	/** Legacy system colour mapping */
	static const int deprecatedmap[LAST_DEPRECATEDCOLOUR + 1 -
				       FIRST_DEPRECATEDCOLOUR] = {
		BUTTONBORDER, /* ACTIVEBORDER */
		CANVAS, /* ACTIVECAPTION */
		CANVAS, /* APPWORKSPACE */
		CANVAS, /* BACKGROUND */
		BUTTONFACE, /* BUTTONHIGHLIGHT */
		BUTTONFACE, /* BUTTONSHADOW */
		CANVASTEXT, /* CAPTIONTEXT */
		BUTTONBORDER, /* INACTIVEBORDER */
		CANVAS, /* INACTIVECAPTION */
		GRAYTEXT, /* INACTIVECAPTIONTEXT */
		CANVAS, /* INFOBACKGROUND */
		CANVASTEXT, /* INFOTEXT */
		CANVAS, /* MENU */
		CANVASTEXT, /* MENUTEXT */
		CANVAS, /* SCROLLBAR */
		BUTTONBORDER, /* THREEDDARKSHADOW */
		BUTTONFACE, /* THREEDFACE */
		BUTTONBORDER, /* THREEDHIGHLIGHT */
		BUTTONBORDER, /* THREEDLIGHTSHADOW */
		BUTTONBORDER, /* THREEDSHADOW */
		CANVAS, /* WINDOW */
		BUTTONBORDER, /* WINDOWFRAME */
		CANVASTEXT, /* WINDOWTEXT */
	};
	int i;
	bool match;

	/* try to match a named colour */
	for (i = FIRST_COLOUR; i <= LAST_COLOUR; i++) {
		if (lwc_string_caseless_isequal(data, c->strings[i], &match) ==
			    lwc_error_ok &&
		    match) {
			/* Known named colour */
			*result = colourmap[i - FIRST_COLOUR];
			return CSS_OK;
		}
	}

	/* map deprecated system colours to current system colours */
	for (i = FIRST_DEPRECATEDCOLOUR; i <= LAST_DEPRECATEDCOLOUR; i++) {
		if (lwc_string_caseless_isequal(data, c->strings[i], &match) ==
			    lwc_error_ok &&
		    match) {
			/* Known legacy system named colour */
			data = c->strings[deprecatedmap
						  [i - FIRST_DEPRECATEDCOLOUR]];
			break;
		}
	}

	/* attempt to get client to map colour */
	if (c->sheet->color != NULL)
		return c->sheet->color(c->sheet->color_pw, data, result);

	/* Invalid colour name */
	return CSS_INVALID;
}

/**
 * Parse a hash colour (#rgb, #rgba, #rrggbb or #rrggbbaa)
 *
 * \param data    Pointer to colour string
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return CSS_OK      on success,
 *         CSS_INVALID if the input is invalid
 */
css_error css__parse_hash_colour(lwc_string *data, uint32_t *result)
{
	uint8_t r = 0, g = 0, b = 0, a = 0xff;
	size_t len = lwc_string_length(data);
	const char *input = lwc_string_data(data);

	switch (len) {
	case 4:
		if (!isHex(input[3])) {
			return CSS_INVALID;
		}
		a = charToHex(input[3]);
		a |= (a << 4);
		/* Fall through */
	case 3:
		if (!isHex(input[0]) || !isHex(input[1]) || !isHex(input[2])) {
			return CSS_INVALID;
		}
		r = charToHex(input[0]);
		g = charToHex(input[1]);
		b = charToHex(input[2]);

		r |= (r << 4);
		g |= (g << 4);
		b |= (b << 4);
		break;
	case 8:
		if (!isHex(input[6]) || !isHex(input[7])) {
			return CSS_INVALID;
		}
		a = (charToHex(input[6]) << 4);
		a |= charToHex(input[7]);
		/* Fall through */
	case 6:
		if (!isHex(input[0]) || !isHex(input[1]) || !isHex(input[2]) ||
		    !isHex(input[3]) || !isHex(input[4]) || !isHex(input[5])) {
			return CSS_INVALID;
		}
		r = (charToHex(input[0]) << 4);
		r |= charToHex(input[1]);
		g = (charToHex(input[2]) << 4);
		g |= charToHex(input[3]);
		b = (charToHex(input[4]) << 4);
		b |= charToHex(input[5]);
		break;
	default:
		return CSS_INVALID;
	}

	*result = ((unsigned)a << 24) | (r << 16) | (g << 8) | b;

	return CSS_OK;
}

/**
 * Parse a unit specifier
 *
 * \param c             Parsing context
 * \param vector        Vector of tokens to process
 * \param ctx           Pointer to current vector iteration context
 * \param default_unit  The default unit to use if none specified
 * \param length        Pointer to location to receive length
 * \param unit          Pointer to location to receive unit
 * \return CSS_OK      on success,
 *         CSS_INVALID if the tokens do not form a valid unit
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__parse_unit_specifier(css_language *c,
				    const parserutils_vector *vector,
				    int32_t *ctx,
				    uint32_t default_unit,
				    css_fixed *length,
				    uint32_t *unit)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_fixed num;
	size_t consumed = 0;
	css_error error;

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || (token->type != CSS_TOKEN_DIMENSION &&
			      token->type != CSS_TOKEN_NUMBER &&
			      token->type != CSS_TOKEN_PERCENTAGE)) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	num = css__number_from_lwc_string(token->idata, false, &consumed);

	if (token->type == CSS_TOKEN_DIMENSION) {
		size_t len = lwc_string_length(token->idata);
		const char *data = lwc_string_data(token->idata);
		uint32_t temp_unit = CSS_UNIT_PX;

		error = css__parse_unit_keyword(data + consumed,
						len - consumed,
						&temp_unit);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}

		*unit = temp_unit;
	} else if (token->type == CSS_TOKEN_NUMBER) {
		/* Non-zero values are permitted in quirks mode */
		if (num != 0) {
			if (c->sheet->quirks_allowed) {
				c->sheet->quirks_used = true;
			} else {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}
		}

		*unit = default_unit;

		if (c->sheet->quirks_allowed) {
			/* Also, in quirks mode, we need to cater for
			 * dimensions separated from their units by whitespace
			 * (e.g. "0 px")
			 */
			int32_t temp_ctx = *ctx;
			uint32_t temp_unit;

			consumeWhitespace(vector, &temp_ctx);

			/* Try to parse the unit keyword, ignoring errors */
			token = parserutils_vector_iterate(vector, &temp_ctx);
			if (token != NULL && token->type == CSS_TOKEN_IDENT) {
				error = css__parse_unit_keyword(
					lwc_string_data(token->idata),
					lwc_string_length(token->idata),
					&temp_unit);
				if (error == CSS_OK) {
					c->sheet->quirks_used = true;
					*ctx = temp_ctx;
					*unit = temp_unit;
				}
			}
		}
	} else {
		/* Percentage -- number must be entire token data */
		if (consumed != lwc_string_length(token->idata)) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		*unit = UNIT_PCT;
	}

	*length = num;

	return CSS_OK;
}

/**
 * Parse a unit keyword
 *
 * \param ptr   Pointer to keyword string
 * \param len   Length, in bytes, of string
 * \param unit  Pointer to location to receive computed unit
 * \return CSS_OK      on success,
 *         CSS_INVALID on encountering an unknown keyword
 */
css_error css__parse_unit_keyword(const char *ptr, size_t len, uint32_t *unit)
{
	if (len > 2 && (ptr[1] == 'v' || ptr[1] == 'V') &&
	    strchr("dlsDLS", ptr[0]) != NULL) {
		ptr++;
		len--;
	}

	if (len == 4) {
		if (strncasecmp(ptr, "grad", 4) == 0)
			*unit = UNIT_GRAD;
		else if (strncasecmp(ptr, "turn", 4) == 0)
			*unit = UNIT_TURN;
		else if (strncasecmp(ptr, "dppx", 4) == 0)
			*unit = UNIT_DPPX;
		else if (strncasecmp(ptr, "dpcm", 4) == 0)
			*unit = UNIT_DPCM;
		else if (strncasecmp(ptr, "vmin", 4) == 0)
			*unit = UNIT_VMIN;
		else if (strncasecmp(ptr, "vmax", 4) == 0)
			*unit = UNIT_VMAX;
		else
			return CSS_INVALID;
	} else if (len == 3) {
		if (strncasecmp(ptr, "kHz", 3) == 0)
			*unit = UNIT_KHZ;
		else if (strncasecmp(ptr, "deg", 3) == 0)
			*unit = UNIT_DEG;
		else if (strncasecmp(ptr, "rad", 3) == 0)
			*unit = UNIT_RAD;
		else if (strncasecmp(ptr, "rem", 3) == 0)
			*unit = UNIT_REM;
		else if (strncasecmp(ptr, "dpi", 3) == 0)
			*unit = UNIT_DPI;
		else
			return CSS_INVALID;
	} else if (len == 2) {
		if (strncasecmp(ptr, "Hz", 2) == 0)
			*unit = UNIT_HZ;
		else if (strncasecmp(ptr, "ms", 2) == 0)
			*unit = UNIT_MS;
		else if (strncasecmp(ptr, "px", 2) == 0)
			*unit = UNIT_PX;
		else if (strncasecmp(ptr, "ex", 2) == 0)
			*unit = UNIT_EX;
		else if (strncasecmp(ptr, "em", 2) == 0)
			*unit = UNIT_EM;
		else if (strncasecmp(ptr, "in", 2) == 0)
			*unit = UNIT_IN;
		else if (strncasecmp(ptr, "cm", 2) == 0)
			*unit = UNIT_CM;
		else if (strncasecmp(ptr, "mm", 2) == 0)
			*unit = UNIT_MM;
		else if (strncasecmp(ptr, "pt", 2) == 0)
			*unit = UNIT_PT;
		else if (strncasecmp(ptr, "pc", 2) == 0)
			*unit = UNIT_PC;
		else if (strncasecmp(ptr, "ch", 2) == 0)
			*unit = UNIT_CH;
		else if (strncasecmp(ptr, "lh", 2) == 0)
			*unit = UNIT_LH;
		else if (strncasecmp(ptr, "vh", 2) == 0)
			*unit = UNIT_VH;
		else if (strncasecmp(ptr, "vw", 2) == 0)
			*unit = UNIT_VW;
		else if (strncasecmp(ptr, "vi", 2) == 0)
			*unit = UNIT_VI;
		else if (strncasecmp(ptr, "vb", 2) == 0)
			*unit = UNIT_VB;
		else
			return CSS_INVALID;
	} else if (len == 1) {
		if (strncasecmp(ptr, "s", 1) == 0)
			*unit = UNIT_S;
		else if (strncasecmp(ptr, "q", 1) == 0)
			*unit = UNIT_Q;
		else
			return CSS_INVALID;
	} else
		return CSS_INVALID;

	return CSS_OK;
}

/**
 * Create a string from a list of IDENT/S tokens if the next token is IDENT
 * or references the next token's string if it is a STRING
 *
 * \param c          Parsing context
 * \param vector     Vector containing tokens
 * \param ctx        Vector iteration context
 * \param reserved   Callback to determine if an identifier is reserved
 * \param result     Pointer to location to receive resulting string
 * \return CSS_OK on success, appropriate error otherwise.
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 *
 *                 The resulting string's reference is passed to the caller
 */
css_error
css__ident_list_or_string_to_string(css_language *c,
				    const parserutils_vector *vector,
				    int32_t *ctx,
				    bool (*reserved)(css_language *c,
						     const css_token *ident),
				    lwc_string **result)
{
	const css_token *token;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	if (token->type == CSS_TOKEN_STRING) {
		token = parserutils_vector_iterate(vector, ctx);
		*result = lwc_string_ref(token->idata);
		return CSS_OK;
	} else if (token->type == CSS_TOKEN_IDENT) {
		return css__ident_list_to_string(
			c, vector, ctx, reserved, result);
	}

	return CSS_INVALID;
}

/**
 * Create a string from a list of IDENT/S tokens
 *
 * \param c          Parsing context
 * \param vector     Vector containing tokens
 * \param ctx        Vector iteration context
 * \param reserved   Callback to determine if an identifier is reserved
 * \param result     Pointer to location to receive resulting string
 * \return CSS_OK on success, appropriate error otherwise.
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 *
 *                 The resulting string's reference is passed to the caller
 */
css_error css__ident_list_to_string(css_language *c,
				    const parserutils_vector *vector,
				    int32_t *ctx,
				    bool (*reserved)(css_language *c,
						     const css_token *ident),
				    lwc_string **result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_error error = CSS_OK;
	parserutils_buffer *buffer;
	parserutils_error perror;
	lwc_string *interned;
	lwc_error lerror;

	perror = parserutils_buffer_create(&buffer);
	if (perror != PARSERUTILS_OK)
		return css_error_from_parserutils_error(perror);

	/* We know this token exists, and is an IDENT */
	token = parserutils_vector_iterate(vector, ctx);

	/* Consume all subsequent IDENT or S tokens */
	while (token != NULL &&
	       (token->type == CSS_TOKEN_IDENT || token->type == CSS_TOKEN_S)) {
		if (token->type == CSS_TOKEN_IDENT) {
			/* IDENT -- if reserved and alone, reject style */
			if (reserved != NULL && buffer->length == 0 &&
			    reserved(c, token)) {
				error = CSS_INVALID;
				goto cleanup;
			}

			perror = parserutils_buffer_append(
				buffer,
				(const uint8_t *)lwc_string_data(token->idata),
				lwc_string_length(token->idata));
		} else {
			/* S */
			perror = parserutils_buffer_append(buffer,
							   (const uint8_t *)" ",
							   1);
		}

		if (perror != PARSERUTILS_OK) {
			error = css_error_from_parserutils_error(perror);
			goto cleanup;
		}

		token = parserutils_vector_iterate(vector, ctx);
	}

	/* Rewind context by one step if we consumed an unacceptable token */
	if (token != NULL)
		*ctx = *ctx - 1;

	/* Strip trailing whitespace */
	while (buffer->length > 0 && buffer->data[buffer->length - 1] == ' ')
		buffer->length--;

	/* Intern the buffer contents */
	lerror = lwc_intern_string((char *)buffer->data,
				   buffer->length,
				   &interned);
	if (lerror != lwc_error_ok) {
		error = css_error_from_lwc_error(lerror);
		goto cleanup;
	}

	*result = interned;

cleanup:
	parserutils_buffer_destroy(buffer);

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

/**
 * Parse a comma separated list, converting to bytecode
 *
 * \param c          Parsing context
 * \param vector     Vector of tokens to process
 * \param ctx        Pointer to vector iteration context
 * \param reserved   Callback to determine if an identifier is reserved
 * \param get_value  Callback to retrieve bytecode value for a token
 * \param style      Pointer to output style
 * \return CSS_OK      on success,
 *         CSS_INVALID if the input is invalid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 */
css_error
css__comma_list_to_style(css_language *c,
			 const parserutils_vector *vector,
			 int32_t *ctx,
			 bool (*reserved)(css_language *c,
					  const css_token *ident),
			 css_code_t (*get_value)(css_language *c,
						 const css_token *token,
						 bool first),
			 css_style *result)
{
	int32_t orig_ctx = *ctx;
	int prev_ctx = orig_ctx;
	const css_token *token;
	bool first = true;
	css_error error = CSS_OK;

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	while (token != NULL) {
		if (token->type == CSS_TOKEN_IDENT) {
			css_code_t value = get_value(c, token, first);

			if (reserved(c, token) == false) {
				lwc_string *str = NULL;
				uint32_t snumber;

				*ctx = prev_ctx;

				error = css__ident_list_to_string(
					c, vector, ctx, reserved, &str);
				if (error != CSS_OK)
					goto cleanup;

				error = css__stylesheet_string_add(c->sheet,
								   str,
								   &snumber);
				if (error != CSS_OK)
					goto cleanup;

				error = css__stylesheet_style_append(result,
								     value);
				if (error != CSS_OK)
					goto cleanup;

				error = css__stylesheet_style_append(result,
								     snumber);
				if (error != CSS_OK)
					goto cleanup;
			} else {
				error = css__stylesheet_style_append(result,
								     value);
				if (error != CSS_OK)
					goto cleanup;
			}
		} else if (token->type == CSS_TOKEN_STRING) {
			css_code_t value = get_value(c, token, first);
			uint32_t snumber;

			error = css__stylesheet_string_add(
				c->sheet,
				lwc_string_ref(token->idata),
				&snumber);
			if (error != CSS_OK)
				goto cleanup;

			error = css__stylesheet_style_append(result, value);
			if (error != CSS_OK)
				goto cleanup;

			error = css__stylesheet_style_append(result, snumber);
			if (error != CSS_OK)
				goto cleanup;
		} else {
			error = CSS_INVALID;
			goto cleanup;
		}

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token != NULL && tokenIsChar(token, ',')) {
			parserutils_vector_iterate(vector, ctx);

			consumeWhitespace(vector, ctx);

			token = parserutils_vector_peek(vector, *ctx);
			if (token == NULL ||
			    (token->type != CSS_TOKEN_IDENT &&
			     token->type != CSS_TOKEN_STRING)) {
				error = CSS_INVALID;
				goto cleanup;
			}
		} else {
			break;
		}

		first = false;

		prev_ctx = *ctx;

		token = parserutils_vector_iterate(vector, ctx);
	}

cleanup:
	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

/******************************************************************************/

/* CALC
 *
 * calc( <calc-sum> )
 *
 * where
 * <calc-sum> = <calc-product> [ [ '+' | '-' ] <calc-product> ]*
 *
 * where
 * <calc-product> = <calc-value> [ '*' <calc-value> | '/' <number> ]*
 *
 * where
 * <calc-value> = <number> | <dimension> | <percentage> | ( <calc-sum> )
 *
 *
 * Once a calc() expression is parsed, it generates into the bytecode as
 * an opV where the V is VALUE_IS_CALC, then a unit kind which is the
 * expected resolved type for the calc, and a string index.  The string is
 * another kind of bytecode, essentially it's a sequence of stack machine
 * operations which are one of the calc_opcodes enum.  They are:
 *
 * * CALC_PUSH_NUMBER (N)
 *   - takes a css_fixed and pushes it onto the operand stack
 * * CALC_PUSH_VALUE (V)
 *   - takes a css_fixed and a unit, and pushes them
 * * CALC_{ADD,SUBTRACT,MULTIPLY,DIVIDE} (+ - * /)
 *   - pop two values, perform the operation, push the result
 * * CALC_FINISH (=)
 *   - pop the top value from the stack and return it.
 *
 * As an example:
 *
 * calc(10px + (4rem / 2)) =>
 *   V 10 px
 *   V 4 rem
 *   N 2
 *   /
 *   +
 *   =
 */

static css_error css__parse_calc_sum(css_language *c,
				     enum css_properties_e property,
				     const parserutils_vector *vector,
				     int *ctx,
				     parserutils_buffer *result);

static int calc_function_kind(const css_token *token)
{
	static const char *const names[] = {"calc", "min", "max", "clamp"};
	const char *data;
	size_t len;

	if (token == NULL || token->type != CSS_TOKEN_FUNCTION ||
	    token->idata == NULL) {
		return -1;
	}
	data = lwc_string_data(token->idata);
	len = lwc_string_length(token->idata);
	for (int i = 0; i < 4; i++) {
		if (strlen(names[i]) == len &&
		    strncasecmp(names[i], data, len) == 0) {
			return i;
		}
	}
	return -1;
}

bool css__is_calc_function(const css_token *token)
{
	return calc_function_kind(token) >= 0;
}

static css_error css__parse_calc_function(css_language *c,
					  enum css_properties_e property,
					  int kind,
					  const parserutils_vector *vector,
					  int *ctx,
					  parserutils_buffer *result)
{
	const css_token *token;
	css_code_t op = kind == 2 ? CALC_MAX : CALC_MIN;
	int args = 0;
	css_error error;

	if (kind < 0) {
		return CSS_INVALID;
	}
	do {
		if (args > 0) {
			parserutils_vector_iterate(vector, ctx);
		}
		consumeWhitespace(vector, ctx);
		error = css__parse_calc_sum(c, property, vector, ctx, result);
		if (error != CSS_OK) {
			return error;
		}
		args++;
		if (args > 1 && (kind == 1 || kind == 2)) {
			error = css_error_from_parserutils_error(
				parserutils_buffer_append(result,
							  (const uint8_t *)&op,
							  sizeof(op)));
			if (error != CSS_OK) {
				return error;
			}
		}
		token = parserutils_vector_peek(vector, *ctx);
	} while (kind != 0 && tokenIsChar(token, ','));

	if (!tokenIsChar(token, ')') || (kind == 3 && args != 3)) {
		return CSS_INVALID;
	}
	parserutils_vector_iterate(vector, ctx);

	if (kind == 3) {
		css_code_t ops[2] = {CALC_MIN, CALC_MAX};
		error = css_error_from_parserutils_error(
			parserutils_buffer_append(
				result, (const uint8_t *)ops, sizeof(ops)));
	}
	return error;
}

static css_error css__parse_calc_number(const parserutils_vector *vector,
					int *ctx,
					parserutils_buffer *result)
{
	const css_token *token;
	css_fixed num;
	size_t consumed;
	css_code_t push = CALC_PUSH_NUMBER;

	/* Consume the number token */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || token->type != CSS_TOKEN_NUMBER) {
		return CSS_INVALID;
	}

	num = css__number_from_string((const uint8_t *)lwc_string_data(
					      token->idata),
				      lwc_string_length(token->idata),
				      false,
				      &consumed);

	if (consumed != lwc_string_length(token->idata)) {
		return CSS_INVALID;
	}

	return css_error_from_parserutils_error(parserutils_buffer_appendv(
		result, 2, &push, sizeof(push), &num, sizeof(num)));
}

static css_error css__parse_calc_value(css_language *c,
				       enum css_properties_e property,
				       const parserutils_vector *vector,
				       int *ctx,
				       parserutils_buffer *result)
{
	css_error error;
	int orig_ctx = *ctx;
	const css_token *token;

	/* On entry, we are already pointing at the value to parse, so peek it
	 */
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		return CSS_INVALID;
	}

	if (tokenIsChar(token, '(')) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = css__parse_calc_sum(c, property, vector, ctx, result);
		if (error != CSS_OK) {
			return error;
		}

		token = parserutils_vector_peek(vector, *ctx);
		if (!tokenIsChar(token, ')')) {
			return CSS_INVALID;
		}
		/* Consume the close-paren to complete this value */
		parserutils_vector_iterate(vector, ctx);
	} else if (calc_function_kind(token) >= 0) {
		int kind = calc_function_kind(token);
		parserutils_vector_iterate(vector, ctx);
		error = css__parse_calc_function(
			c, property, kind, vector, ctx, result);
		if (error != CSS_OK) {
			return error;
		}
	} else
		switch (token->type) {
		case CSS_TOKEN_NUMBER:
			error = css__parse_calc_number(vector, ctx, result);
			if (error != CSS_OK) {
				return error;
			}
			break;
		case CSS_TOKEN_DIMENSION: /* Fall through */
		case CSS_TOKEN_PERCENTAGE: {
			css_fixed length = 0;
			uint32_t unit = 0;
			css_code_t push = CALC_PUSH_VALUE;
			*ctx = orig_ctx;

			error = css__parse_unit_specifier(c,
							  vector,
							  ctx,
							  UNIT_CALC_NUMBER,
							  &length,
							  &unit);
			if (error != CSS_OK) {
				*ctx = orig_ctx;
				return error;
			}

			if (!(unit & property_unit_mask[property])) {
				/* This unit is not valid for this property. */
				return CSS_INVALID;
			}

			error = css_error_from_parserutils_error(
				parserutils_buffer_appendv(result,
							   3,
							   &push,
							   sizeof(push),
							   &length,
							   sizeof(length),
							   &unit,
							   sizeof(unit)));

		} break;

		default:
			error = CSS_INVALID;
			break;
		}

	consumeWhitespace(vector, ctx);
	return error;
}

/* Both this, and css_parse_calc_sum must stop when it encounters a close-paren.
 * If it hasn't had any useful tokens before that, it's an error.  It does not
 * need to restore ctx before returning an error but it does need to ensure that
 * the close paren has not been consumed
 */
static css_error css__parse_calc_product(css_language *c,
					 enum css_properties_e property,
					 const parserutils_vector *vector,
					 int *ctx,
					 parserutils_buffer *result)
{
	css_error error = CSS_OK;
	const css_token *token;
	css_code_t operator;

	/* First parse a value */
	error = css__parse_calc_value(c, property, vector, ctx, result);
	if (error != CSS_OK) {
		return error;
	}

	do {
		/* What is our next token? */
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			error = CSS_INVALID;
			break;
		} else if (tokenIsChar(token, ')') || tokenIsChar(token, '+') ||
			   tokenIsChar(token, '-') || tokenIsChar(token, ','))
			break;
		else if (tokenIsChar(token, '*'))
			operator= CALC_MULTIPLY;
		else if (tokenIsChar(token, '/'))
			operator= CALC_DIVIDE;
		else {
			error = CSS_INVALID;
			break;
		}
		/* Consume that * or / now */
		parserutils_vector_iterate(vector, ctx);

		consumeWhitespace(vector, ctx);

		if (operator== CALC_MULTIPLY) {
			/* parse another value */
			error = css__parse_calc_value(
				c, property, vector, ctx, result);
		} else {
			error = css__parse_calc_number(vector, ctx, result);
		}
		if (error != CSS_OK)
			break;

		/* emit the multiplication/division operator */
		error = css_error_from_parserutils_error(
			parserutils_buffer_append(result,
						  (const uint8_t *)&operator,
						  sizeof(operator)));
	} while (1);
	/* We've fallen off, either we had an error or we're left with ')' */
	return error;
}


css_error css__parse_calc_sum(css_language *c,
			      enum css_properties_e property,
			      const parserutils_vector *vector,
			      int *ctx,
			      parserutils_buffer *result)
{
	css_error error = CSS_OK;
	const css_token *token;
	css_code_t operator;

	/* First parse a product */
	error = css__parse_calc_product(c, property, vector, ctx, result);
	if (error != CSS_OK) {
		return error;
	}

	do {
		/* What is our next token? */
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			error = CSS_INVALID;
			break;
		} else if (tokenIsChar(token, ')') || tokenIsChar(token, ','))
			break;
		else if (tokenIsChar(token, '+'))
			operator= CALC_ADD;
		else if (tokenIsChar(token, '-'))
			operator= CALC_SUBTRACT;
		else {
			error = CSS_INVALID;
			break;
		}
		/* Consume that + or - now */
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);

		/* parse another product */
		error = css__parse_calc_product(
			c, property, vector, ctx, result);
		if (error != CSS_OK)
			break;

		/* emit the addition/subtraction operator */
		error = css_error_from_parserutils_error(
			parserutils_buffer_append(result,
						  (const uint8_t *)&operator,
						  sizeof(operator)));
	} while (1);
	/* We've fallen off, either we had an error or we're left with ')' */
	return error;
}

/* Documented in utils.h */
css_error css__parse_calc(css_language *c,
			  const parserutils_vector *vector,
			  int *ctx,
			  css_style *result,
			  css_code_t OPV,
			  uint32_t unit)
{
	int orig_ctx = *ctx;
	const css_token *token;
	css_error error = CSS_OK;
	css_style *calc_style = NULL;
	parserutils_buffer *calc_buffer = NULL;
	lwc_string *calc_expr = NULL;
	uint32_t expr_index = 0;
	css_code_t finish = CALC_FINISH;
	enum css_properties_e property = getOpcode(OPV);

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	if (parserutils_buffer_create(&calc_buffer) != PARSERUTILS_OK) {
		/* Since &calc_buffer is valid, the only error case is NONMEM */
		*ctx = orig_ctx;
		return CSS_NOMEM;
	}

	error = css__stylesheet_style_create(c->sheet, &calc_style);
	if (error != CSS_OK)
		goto cleanup;

	error = css__stylesheet_style_append(calc_style, OPV);
	if (error != CSS_OK)
		goto cleanup;

	error = css__stylesheet_style_append(calc_style, (css_code_t)unit);
	if (error != CSS_OK)
		goto cleanup;

	error = css__parse_calc_function(
		c,
		property,
		calc_function_kind(
			parserutils_vector_peek(vector, orig_ctx - 1)),
		vector,
		ctx,
		calc_buffer);
	if (error != CSS_OK)
		goto cleanup;

	/* Append the indicator that the calc is finished */
	error = css_error_from_parserutils_error(parserutils_buffer_append(
		calc_buffer, (const uint8_t *)&finish, sizeof(finish)));
	if (error != CSS_OK)
		goto cleanup;

	/* Create the lwc string representing the calculation and store it in */
	error = css_error_from_lwc_error(
		lwc_intern_string((const char *)calc_buffer->data,
				  calc_buffer->length,
				  &calc_expr));
	if (error != CSS_OK)
		goto cleanup;

	/* This always takes ownership of calc_expr, so we should not use after
	 * this */
	error = css__stylesheet_string_add(calc_style->sheet,
					   calc_expr,
					   &expr_index);
	if (error != CSS_OK)
		goto cleanup;

	error = css__stylesheet_style_append(calc_style,
					     (css_code_t)expr_index);
	if (error != CSS_OK) {
		goto cleanup;
	}

	error = css__stylesheet_merge_style(result, calc_style);
cleanup:
	css__stylesheet_style_destroy(calc_style);
	parserutils_buffer_destroy(calc_buffer);
	/* We do not need to clean up calc_expr, it will never leak */
	if (error != CSS_OK) {
		*ctx = orig_ctx;
	}

	return error;
}
