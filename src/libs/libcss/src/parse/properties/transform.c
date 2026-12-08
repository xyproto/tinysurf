#include <string.h>
#include <strings.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

enum transform_function {
	TRANSFORM_FN_OTHER,
	TRANSFORM_FN_TRANSLATE,
	TRANSFORM_FN_TRANSLATE_X,
	TRANSFORM_FN_TRANSLATE_Y,
	TRANSFORM_FN_TRANSLATE_3D,
	TRANSFORM_FN_MATRIX,
	TRANSFORM_FN_MATRIX_3D
};

#define TRANSFORM_MAX_ARGS 16

static enum transform_function transform_function_kind(const css_token *token)
{
	static const struct {
		const char *name;
		enum transform_function kind;
	} names[] = {
		{"translate", TRANSFORM_FN_TRANSLATE},
		{"translatex", TRANSFORM_FN_TRANSLATE_X},
		{"translatey", TRANSFORM_FN_TRANSLATE_Y},
		{"translate3d", TRANSFORM_FN_TRANSLATE_3D},
		{"matrix", TRANSFORM_FN_MATRIX},
		{"matrix3d", TRANSFORM_FN_MATRIX_3D},
	};
	const char *data = lwc_string_data(token->idata);
	size_t len = lwc_string_length(token->idata);
	size_t i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if (strlen(names[i].name) == len &&
		    strncasecmp(data, names[i].name, len) == 0) {
			return names[i].kind;
		}
	}
	return TRANSFORM_FN_OTHER;
}

static bool
skip_function_arguments(const parserutils_vector *vector, int32_t *ctx)
{
	const css_token *token;
	int depth = 1;

	while ((token = parserutils_vector_iterate(vector, ctx)) != NULL) {
		if (token->type == CSS_TOKEN_FUNCTION ||
		    tokenIsChar(token, '(')) {
			depth++;
		} else if (tokenIsChar(token, ')')) {
			if (--depth == 0) {
				return true;
			}
		}
	}
	return false;
}

static void add_translation(css_fixed *total,
			    uint32_t *total_unit,
			    css_fixed value,
			    uint32_t unit)
{
	if (value == 0) {
		return;
	}
	if (*total == 0 || *total_unit != unit) {
		*total = value;
		*total_unit = unit;
	} else {
		*total += value;
	}
}

static bool translation_unit_valid(uint32_t unit)
{
	return unit == UNIT_PCT || (unit & UNIT_LENGTH) != 0;
}

static css_error parse_transform_function(css_language *c,
					  const parserutils_vector *vector,
					  int32_t *ctx,
					  enum transform_function kind,
					  css_fixed *tx,
					  uint32_t *txu,
					  css_fixed *ty,
					  uint32_t *tyu)
{
	css_fixed value[TRANSFORM_MAX_ARGS];
	uint32_t unit[TRANSFORM_MAX_ARGS];
	const css_token *token;
	int count = 0;
	css_error error;

	while (true) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			return CSS_INVALID;
		}
		if (tokenIsChar(token, ')')) {
			parserutils_vector_iterate(vector, ctx);
			break;
		}
		if (tokenIsChar(token, ',')) {
			parserutils_vector_iterate(vector, ctx);
			continue;
		}
		if (count < TRANSFORM_MAX_ARGS &&
		    (token->type == CSS_TOKEN_NUMBER ||
		     token->type == CSS_TOKEN_DIMENSION ||
		     token->type == CSS_TOKEN_PERCENTAGE)) {
			error = css__parse_unit_specifier(c,
							  vector,
							  ctx,
							  UNIT_PX,
							  &value[count],
							  &unit[count]);
			if (error != CSS_OK) {
				return error;
			}
			count++;
			continue;
		}
		parserutils_vector_iterate(vector, ctx);
		if (token->type == CSS_TOKEN_FUNCTION &&
		    !skip_function_arguments(vector, ctx)) {
			return CSS_INVALID;
		}
	}

	switch (kind) {
	case TRANSFORM_FN_TRANSLATE:
	case TRANSFORM_FN_TRANSLATE_3D:
		if (count < 1 || !translation_unit_valid(unit[0]) ||
		    (count > 1 && !translation_unit_valid(unit[1]))) {
			return CSS_INVALID;
		}
		add_translation(tx, txu, value[0], unit[0]);
		if (count > 1) {
			add_translation(ty, tyu, value[1], unit[1]);
		}
		break;
	case TRANSFORM_FN_TRANSLATE_X:
	case TRANSFORM_FN_TRANSLATE_Y:
		if (count != 1 || !translation_unit_valid(unit[0])) {
			return CSS_INVALID;
		}
		if (kind == TRANSFORM_FN_TRANSLATE_X) {
			add_translation(tx, txu, value[0], unit[0]);
		} else {
			add_translation(ty, tyu, value[0], unit[0]);
		}
		break;
	case TRANSFORM_FN_MATRIX:
		if (count != 6) {
			return CSS_INVALID;
		}
		add_translation(tx, txu, value[4], UNIT_PX);
		add_translation(ty, tyu, value[5], UNIT_PX);
		break;
	case TRANSFORM_FN_MATRIX_3D:
		if (count != 16) {
			return CSS_INVALID;
		}
		add_translation(tx, txu, value[12], UNIT_PX);
		add_translation(ty, tyu, value[13], UNIT_PX);
		break;
	case TRANSFORM_FN_OTHER:
		break;
	}
	return CSS_OK;
}

css_error css__parse_transform(css_language *c,
			       const parserutils_vector *vector,
			       int32_t *ctx,
			       css_style *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag;
	css_fixed tx = 0, ty = 0;
	uint32_t txu = UNIT_PX, tyu = UNIT_PX;
	bool any = false;
	bool match;
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		return CSS_INVALID;
	}

	flag = get_css_flag_value(c, token);
	if (flag != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result,
						       flag,
						       CSS_PROP_TRANSFORM);
	}

	if (token->type == CSS_TOKEN_IDENT &&
	    lwc_string_caseless_isequal(
		    token->idata, c->strings[NONE], &match) == lwc_error_ok &&
	    match) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(
			result, CSS_PROP_TRANSFORM, 0, TRANSFORM_NONE);
	}

	while ((token = parserutils_vector_peek(vector, *ctx)) != NULL) {
		if (token->type == CSS_TOKEN_S) {
			parserutils_vector_iterate(vector, ctx);
			continue;
		}
		if (token->type != CSS_TOKEN_FUNCTION) {
			break;
		}
		parserutils_vector_iterate(vector, ctx);
		error = parse_transform_function(c,
						 vector,
						 ctx,
						 transform_function_kind(token),
						 &tx,
						 &txu,
						 &ty,
						 &tyu);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}
		any = true;
	}

	if (!any) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	error = css__stylesheet_style_appendOPV(
		result, CSS_PROP_TRANSFORM, 0, TRANSFORM_TRANSLATE);
	if (error == CSS_OK) {
		error = css__stylesheet_style_vappend(
			result, 4, tx, txu, ty, tyu);
	}
	if (error != CSS_OK) {
		*ctx = orig_ctx;
	}
	return error;
}
