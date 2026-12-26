/*
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

#include <string.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

css_error css__parse_aspect_ratio(css_language *c,
				  const parserutils_vector *vector,
				  int32_t *ctx,
				  css_style *result)
{
	int32_t orig_ctx = *ctx;
	css_error error;
	const css_token *token;
	enum flag_value flag_value;
	css_fixed num, den, ratio;
	size_t consumed;
	bool match;

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		error = css_stylesheet_style_flag_value(result,
							flag_value,
							CSS_PROP_ASPECT_RATIO);
		if (error != CSS_OK)
			*ctx = orig_ctx;
		return error;
	}

	if (token->type == CSS_TOKEN_IDENT &&
	    lwc_string_caseless_isequal(
		    token->idata, c->strings[AUTO], &match) == lwc_error_ok &&
	    match) {
		error = css__stylesheet_style_appendOPV(
			result, CSS_PROP_ASPECT_RATIO, 0, ASPECT_RATIO_AUTO);
		if (error != CSS_OK)
			*ctx = orig_ctx;
		return error;
	}

	if (token->type != CSS_TOKEN_NUMBER) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	num = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata) || num <= 0) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	den = INTTOFIX(1);
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && tokenIsChar(token, '/')) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || token->type != CSS_TOKEN_NUMBER) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		den = css__number_from_lwc_string(token->idata,
						  false,
						  &consumed);
		if (consumed != lwc_string_length(token->idata) || den <= 0) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
	}

	ratio = FDIV(num, den);
	error = css__stylesheet_style_appendOPV(
		result, CSS_PROP_ASPECT_RATIO, 0, ASPECT_RATIO_SET);
	if (error == CSS_OK)
		error = css__stylesheet_style_append(result, ratio);
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}
