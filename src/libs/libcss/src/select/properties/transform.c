#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"
#include "select/properties/properties.h"
#include "select/properties/helpers.h"

css_error css__cascade_transform(uint32_t opv,
				 css_style *style,
				 css_select_state *state)
{
	uint8_t type = CSS_TRANSFORM_INHERIT;
	css_fixed x = 0, y = 0;
	uint32_t xu = UNIT_PX, yu = UNIT_PX;

	if (!hasFlagValue(opv)) {
		switch (getValue(opv)) {
		case TRANSFORM_TRANSLATE:
			type = CSS_TRANSFORM_TRANSLATE;
			x = *((css_fixed *)style->bytecode);
			advance_bytecode(style, sizeof(x));
			xu = *((uint32_t *)style->bytecode);
			advance_bytecode(style, sizeof(xu));
			y = *((css_fixed *)style->bytecode);
			advance_bytecode(style, sizeof(y));
			yu = *((uint32_t *)style->bytecode);
			advance_bytecode(style, sizeof(yu));
			break;
		case TRANSFORM_NONE:
			type = CSS_TRANSFORM_NONE;
			break;
		}
	}
	if (css__outranks_existing(getOpcode(opv),
				   isImportant(opv),
				   state,
				   getFlagValue(opv))) {
		return set_transform(state->computed,
				     type,
				     x,
				     css__to_css_unit(xu),
				     y,
				     css__to_css_unit(yu));
	}
	return CSS_OK;
}

css_error css__set_transform_from_hint(const css_hint *hint,
				       css_computed_style *style)
{
	return set_transform(style,
			     hint->status,
			     hint->data.position.h.value,
			     hint->data.position.h.unit,
			     hint->data.position.v.value,
			     hint->data.position.v.unit);
}

css_error css__initial_transform(css_select_state *state)
{
	return set_transform(state->computed,
			     CSS_TRANSFORM_NONE,
			     0,
			     CSS_UNIT_PX,
			     0,
			     CSS_UNIT_PX);
}

css_error css__copy_transform(const css_computed_style *from,
			      css_computed_style *to)
{
	css_fixed x = 0, y = 0;
	css_unit xu = CSS_UNIT_PX, yu = CSS_UNIT_PX;
	uint8_t type = get_transform(from, &x, &xu, &y, &yu);

	if (from == to)
		return CSS_OK;
	return set_transform(to, type, x, xu, y, yu);
}

css_error css__compose_transform(const css_computed_style *parent,
				 const css_computed_style *child,
				 css_computed_style *result)
{
	css_fixed x = 0, y = 0;
	css_unit xu = CSS_UNIT_PX, yu = CSS_UNIT_PX;
	uint8_t type = get_transform(child, &x, &xu, &y, &yu);

	return css__copy_transform(type == CSS_TRANSFORM_INHERIT ? parent
								  : child,
				   result);
}
