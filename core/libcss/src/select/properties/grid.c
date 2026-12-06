/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 *
 * Selection handlers for the CSS grid properties.  They come in three
 * shapes, and each property below is one line that names its shape.
 */

#include <assert.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"

#include "select/properties/properties.h"
#include "select/properties/helpers.h"

/* The grid-template-* properties and grid-area: none, or one string */
static css_error grid_cascade_string(uint32_t opv, css_style *style,
		css_select_state *state,
		css_error (*set)(css_computed_style *, uint8_t, lwc_string *))
{
	uint16_t value = CSS_GRID_TEMPLATE_INHERIT;
	lwc_string *string = NULL;

	if (hasFlagValue(opv) == false) {
		value = CSS_GRID_TEMPLATE_NONE;
		if (getValue(opv) == GRID_TEMPLATE_SET) {
			value = CSS_GRID_TEMPLATE_SET;
			css__stylesheet_string_get(style->sheet,
					*((css_code_t *) style->bytecode),
					&string);
			advance_bytecode(style, sizeof(css_code_t));
		}
	}

	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv))) {
		return set(state->computed, value, string);
	}

	return CSS_OK;
}

#define GRID_STRING_FUNCS(pname)					\
css_error css__cascade_##pname(uint32_t opv, css_style *style,		\
		css_select_state *state)				\
{									\
	return grid_cascade_string(opv, style, state, set_##pname);	\
}									\
									\
css_error css__set_##pname##_from_hint(const css_hint *hint,		\
		css_computed_style *style)				\
{									\
	css_error error = set_##pname(style, hint->status,		\
			hint->data.string);				\
	lwc_string_unref(hint->data.string);				\
	return error;							\
}									\
									\
css_error css__initial_##pname(css_select_state *state)			\
{									\
	return set_##pname(state->computed, CSS_GRID_TEMPLATE_NONE, NULL); \
}									\
									\
css_error css__copy_##pname(const css_computed_style *from,		\
		css_computed_style *to)					\
{									\
	lwc_string *string = NULL;					\
	uint8_t type = get_##pname(from, &string);			\
									\
	if (from == to) {						\
		return CSS_OK;						\
	}								\
									\
	return set_##pname(to, type, string);				\
}									\
									\
css_error css__compose_##pname(const css_computed_style *parent,	\
		const css_computed_style *child,			\
		css_computed_style *result)				\
{									\
	lwc_string *string = NULL;					\
	uint8_t type = get_##pname(child, &string);			\
									\
	return css__copy_##pname(					\
			type == CSS_GRID_TEMPLATE_INHERIT ? parent : child, \
			result);					\
}

GRID_STRING_FUNCS(grid_template_columns)
GRID_STRING_FUNCS(grid_template_rows)
GRID_STRING_FUNCS(grid_template_areas)
GRID_STRING_FUNCS(grid_area)
/* Same values as the grid strings: none, or one string */
GRID_STRING_FUNCS(box_shadow)
GRID_STRING_FUNCS(transform)
GRID_STRING_FUNCS(filter)
GRID_STRING_FUNCS(grid_auto_columns)
GRID_STRING_FUNCS(grid_auto_rows)
/* individual transforms: none, or a transform list of one */
GRID_STRING_FUNCS(rotate)
GRID_STRING_FUNCS(scale)
GRID_STRING_FUNCS(translate)
GRID_STRING_FUNCS(transform_origin)
GRID_STRING_FUNCS(text_shadow)

/* The four line properties: auto, or a line number or span */
#define GRID_LINE_FUNCS(pname)						\
css_error css__cascade_##pname(uint32_t opv, css_style *style,		\
		css_select_state *state)				\
{									\
	uint16_t value = CSS_GRID_LINE_INHERIT;				\
	int32_t number = 0;						\
									\
	if (hasFlagValue(opv) == false) {				\
		value = CSS_GRID_LINE_AUTO;				\
		if (getValue(opv) != GRID_LINE_AUTO) {			\
			value = (getValue(opv) == GRID_LINE_SPAN) ?	\
					CSS_GRID_LINE_SPAN :		\
					CSS_GRID_LINE_SET;		\
			number = *((int32_t *) style->bytecode);	\
			advance_bytecode(style, sizeof(css_code_t));	\
		}							\
	}								\
									\
	if (css__outranks_existing(getOpcode(opv), isImportant(opv),	\
			state, getFlagValue(opv))) {			\
		return set_##pname(state->computed, value, number);	\
	}								\
									\
	return CSS_OK;							\
}									\
									\
css_error css__set_##pname##_from_hint(const css_hint *hint,		\
		css_computed_style *style)				\
{									\
	return set_##pname(style, hint->status, hint->data.integer);	\
}									\
									\
css_error css__initial_##pname(css_select_state *state)			\
{									\
	return set_##pname(state->computed, CSS_GRID_LINE_AUTO, 0);	\
}									\
									\
css_error css__copy_##pname(const css_computed_style *from,		\
		css_computed_style *to)					\
{									\
	int32_t number = 0;						\
	uint8_t type = get_##pname(from, &number);			\
									\
	if (from == to) {						\
		return CSS_OK;						\
	}								\
									\
	return set_##pname(to, type, number);				\
}									\
									\
css_error css__compose_##pname(const css_computed_style *parent,	\
		const css_computed_style *child,			\
		css_computed_style *result)				\
{									\
	int32_t number = 0;						\
	uint8_t type = get_##pname(child, &number);			\
									\
	return css__copy_##pname(					\
			type == CSS_GRID_LINE_INHERIT ? parent : child,	\
			result);					\
}

GRID_LINE_FUNCS(grid_column_start)
GRID_LINE_FUNCS(grid_column_end)
GRID_LINE_FUNCS(grid_row_start)
GRID_LINE_FUNCS(grid_row_end)

static const uint8_t grid_auto_flow_map[] = {
	CSS_GRID_AUTO_FLOW_ROW,		/* GRID_AUTO_FLOW_ROW */
	CSS_GRID_AUTO_FLOW_COLUMN,	/* GRID_AUTO_FLOW_COLUMN */
	CSS_GRID_AUTO_FLOW_ROW_DENSE,	/* GRID_AUTO_FLOW_ROW_DENSE */
	CSS_GRID_AUTO_FLOW_COLUMN_DENSE	/* GRID_AUTO_FLOW_COLUMN_DENSE */
};

static const uint8_t justify_items_map[] = {
	CSS_JUSTIFY_ITEMS_STRETCH,	/* JUSTIFY_ITEMS_STRETCH */
	CSS_JUSTIFY_ITEMS_START,	/* JUSTIFY_ITEMS_START */
	CSS_JUSTIFY_ITEMS_END,		/* JUSTIFY_ITEMS_END */
	CSS_JUSTIFY_ITEMS_CENTER	/* JUSTIFY_ITEMS_CENTER */
};

static const uint8_t justify_self_map[] = {
	CSS_JUSTIFY_SELF_AUTO,		/* JUSTIFY_SELF_AUTO */
	CSS_JUSTIFY_SELF_STRETCH,	/* JUSTIFY_SELF_STRETCH */
	CSS_JUSTIFY_SELF_START,		/* JUSTIFY_SELF_START */
	CSS_JUSTIFY_SELF_END,		/* JUSTIFY_SELF_END */
	CSS_JUSTIFY_SELF_CENTER		/* JUSTIFY_SELF_CENTER */
};

KEYWORD_PROPERTY_FUNCS(grid_auto_flow, CSS_GRID_AUTO_FLOW_INHERIT,
		CSS_GRID_AUTO_FLOW_ROW, grid_auto_flow_map)
KEYWORD_PROPERTY_FUNCS(justify_items, CSS_JUSTIFY_ITEMS_INHERIT,
		CSS_JUSTIFY_ITEMS_STRETCH, justify_items_map)
KEYWORD_PROPERTY_FUNCS(justify_self, CSS_JUSTIFY_SELF_INHERIT,
		CSS_JUSTIFY_SELF_AUTO, justify_self_map)
