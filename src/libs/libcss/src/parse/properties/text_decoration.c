/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#include <assert.h>
#include <string.h>
#include <strings.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

/**
 * Parse text-decoration
 *
 * \param c       Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Pointer to location to receive resulting style
 * \return CSS_OK on success,
 *         CSS_NOMEM on memory exhaustion,
 *         CSS_INVALID if the input is not valid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 */
static bool ident_in(const css_token *token,
		     const char *const *names,
		     size_t count,
		     size_t *index)
{
	size_t len = lwc_string_length(token->idata);
	const char *data = lwc_string_data(token->idata);

	for (size_t i = 0; i < count; i++) {
		if (strlen(names[i]) == len &&
		    strncasecmp(names[i], data, len) == 0) {
			*index = i;
			return true;
		}
	}
	return false;
}

css_error css__parse_text_decoration(css_language *c,
				     const parserutils_vector *vector,
				     int32_t *ctx,
				     css_style *result)
{
	static const char *const lines[] = {
		"underline", "overline", "line-through", "blink"};
	static const uint16_t line_values[] = {TEXT_DECORATION_UNDERLINE,
					       TEXT_DECORATION_OVERLINE,
					       TEXT_DECORATION_LINE_THROUGH,
					       TEXT_DECORATION_BLINK};
	static const char *const styles[] = {
		"solid", "double", "dotted", "dashed", "wavy"};
	static const char *const thicknesses[] = {"auto", "from-font"};
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_error error;
	uint16_t value = TEXT_DECORATION_NONE;
	bool none = false, style = false, thickness = false, colour = false;
	bool any = false;

	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && token->type == CSS_TOKEN_IDENT) {
		enum flag_value flag_value = get_css_flag_value(c, token);

		if (flag_value != FLAG_VALUE__NONE) {
			error = css_stylesheet_style_flag_value(
				result, flag_value, CSS_PROP_TEXT_DECORATION);
			if (error == CSS_OK) {
				parserutils_vector_iterate(vector, ctx);
			}
			return error;
		}
	}

	while ((token = parserutils_vector_peek(vector, *ctx)) != NULL &&
	       !tokenIsChar(token, '!') && !tokenIsChar(token, ';')) {
		size_t index;

		if (token->type == CSS_TOKEN_IDENT &&
		    ident_in(token, lines, 4, &index)) {
			if (none || (value & line_values[index]) != 0) {
				goto invalid;
			}
			value |= line_values[index];
			parserutils_vector_iterate(vector, ctx);
		} else if (token->type == CSS_TOKEN_IDENT &&
			   ident_in(token,
				    (const char *const[]){"none"},
				    1,
				    &index)) {
			if (none || value != 0) {
				goto invalid;
			}
			none = true;
			parserutils_vector_iterate(vector, ctx);
		} else if (token->type == CSS_TOKEN_IDENT &&
			   ident_in(token, styles, 5, &index)) {
			if (style) {
				goto invalid;
			}
			style = true;
			parserutils_vector_iterate(vector, ctx);
		} else if (token->type == CSS_TOKEN_IDENT &&
			   ident_in(token, thicknesses, 2, &index)) {
			if (thickness) {
				goto invalid;
			}
			thickness = true;
			parserutils_vector_iterate(vector, ctx);
		} else if (token->type == CSS_TOKEN_DIMENSION ||
			   token->type == CSS_TOKEN_PERCENTAGE ||
			   token->type == CSS_TOKEN_NUMBER) {
			css_fixed length;
			uint32_t unit;

			if (thickness ||
			    css__parse_unit_specifier(
				    c, vector, ctx, UNIT_PX, &length, &unit) !=
				    CSS_OK ||
			    (unit != UNIT_PCT && (unit & UNIT_LENGTH) == 0)) {
				goto invalid;
			}
			thickness = true;
		} else {
			uint16_t colour_type;
			uint32_t colour_value;

			if (colour ||
			    css__parse_colour_specifier(c,
							vector,
							ctx,
							&colour_type,
							&colour_value) !=
				    CSS_OK) {
				goto invalid;
			}
			colour = true;
		}
		any = true;
		consumeWhitespace(vector, ctx);
	}
	if (!any) {
		goto invalid;
	}

	error = css__stylesheet_style_appendOPV(
		result, CSS_PROP_TEXT_DECORATION, 0, value);
	if (error != CSS_OK) {
		*ctx = orig_ctx;
	}
	return error;

invalid:
	*ctx = orig_ctx;
	return CSS_INVALID;
}
