/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 *
 * Selection handlers for background-size, aspect-ratio and a group of
 * simple keyword properties.
 */

#include <assert.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"

#include "select/properties/properties.h"
#include "select/properties/helpers.h"

static const uint8_t overflow_wrap_map[] = {
	CSS_OVERFLOW_WRAP_NORMAL,	/* OVERFLOW_WRAP_NORMAL */
	CSS_OVERFLOW_WRAP_BREAK_WORD,	/* OVERFLOW_WRAP_BREAK_WORD */
	CSS_OVERFLOW_WRAP_ANYWHERE	/* OVERFLOW_WRAP_ANYWHERE */
};

static const uint8_t word_break_map[] = {
	CSS_WORD_BREAK_NORMAL,		/* WORD_BREAK_NORMAL */
	CSS_WORD_BREAK_BREAK_ALL,	/* WORD_BREAK_BREAK_ALL */
	CSS_WORD_BREAK_KEEP_ALL		/* WORD_BREAK_KEEP_ALL */
};

static const uint8_t text_overflow_map[] = {
	CSS_TEXT_OVERFLOW_CLIP,		/* TEXT_OVERFLOW_CLIP */
	CSS_TEXT_OVERFLOW_ELLIPSIS	/* TEXT_OVERFLOW_ELLIPSIS */
};

static const uint8_t object_fit_map[] = {
	CSS_OBJECT_FIT_FILL,		/* OBJECT_FIT_FILL */
	CSS_OBJECT_FIT_CONTAIN,		/* OBJECT_FIT_CONTAIN */
	CSS_OBJECT_FIT_COVER,		/* OBJECT_FIT_COVER */
	CSS_OBJECT_FIT_NONE,		/* OBJECT_FIT_NONE */
	CSS_OBJECT_FIT_SCALE_DOWN	/* OBJECT_FIT_SCALE_DOWN */
};

static const uint8_t pointer_events_map[] = {
	CSS_POINTER_EVENTS_AUTO,	/* POINTER_EVENTS_AUTO */
	CSS_POINTER_EVENTS_NONE		/* POINTER_EVENTS_NONE */
};

KEYWORD_PROPERTY_FUNCS(overflow_wrap, CSS_OVERFLOW_WRAP_INHERIT,
		CSS_OVERFLOW_WRAP_NORMAL, overflow_wrap_map)
KEYWORD_PROPERTY_FUNCS(word_break, CSS_WORD_BREAK_INHERIT,
		CSS_WORD_BREAK_NORMAL, word_break_map)
KEYWORD_PROPERTY_FUNCS(text_overflow, CSS_TEXT_OVERFLOW_INHERIT,
		CSS_TEXT_OVERFLOW_CLIP, text_overflow_map)
KEYWORD_PROPERTY_FUNCS(object_fit, CSS_OBJECT_FIT_INHERIT,
		CSS_OBJECT_FIT_FILL, object_fit_map)
static const uint8_t appearance_map[] = {
	CSS_APPEARANCE_AUTO,		/* APPEARANCE_AUTO */
	CSS_APPEARANCE_NONE		/* APPEARANCE_NONE */
};

KEYWORD_PROPERTY_FUNCS(appearance, CSS_APPEARANCE_INHERIT,
		CSS_APPEARANCE_AUTO, appearance_map)
KEYWORD_PROPERTY_FUNCS(pointer_events, CSS_POINTER_EVENTS_INHERIT,
		CSS_POINTER_EVENTS_AUTO, pointer_events_map)

css_error css__cascade_background_size(uint32_t opv, css_style *style,
		css_select_state *state)
{
	uint16_t value = CSS_BACKGROUND_SIZE_INHERIT;
	css_fixed length[2] = { 0, 0 };
	uint32_t unit[2] = { UNIT_PX, UNIT_PX };

	if (hasFlagValue(opv) == false) {
		switch (getValue(opv)) {
		case BACKGROUND_SIZE_COVER:
			value = CSS_BACKGROUND_SIZE_COVER;
			break;
		case BACKGROUND_SIZE_CONTAIN:
			value = CSS_BACKGROUND_SIZE_CONTAIN;
			break;
		case BACKGROUND_SIZE_SET:
			value = CSS_BACKGROUND_SIZE_SET;
			length[0] = *((css_fixed *) style->bytecode);
			advance_bytecode(style, sizeof(css_fixed));
			unit[0] = *((uint32_t *) style->bytecode);
			advance_bytecode(style, sizeof(uint32_t));
			length[1] = *((css_fixed *) style->bytecode);
			advance_bytecode(style, sizeof(css_fixed));
			unit[1] = *((uint32_t *) style->bytecode);
			advance_bytecode(style, sizeof(uint32_t));
			break;
		default:
			value = CSS_BACKGROUND_SIZE_AUTO;
			break;
		}
	}

	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv))) {
		return set_background_size(state->computed, value,
				length[0], css__to_css_unit(unit[0]),
				length[1], css__to_css_unit(unit[1]));
	}

	return CSS_OK;
}

css_error css__set_background_size_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_background_size(style, hint->status,
			0, CSS_UNIT_PX, 0, CSS_UNIT_PX);
}

css_error css__initial_background_size(css_select_state *state)
{
	return set_background_size(state->computed, CSS_BACKGROUND_SIZE_AUTO,
			0, CSS_UNIT_PX, 0, CSS_UNIT_PX);
}

css_error css__copy_background_size(const css_computed_style *from,
		css_computed_style *to)
{
	css_fixed a = 0, b = 0;
	css_unit au = CSS_UNIT_PX, bu = CSS_UNIT_PX;
	uint8_t type = get_background_size(from, &a, &au, &b, &bu);

	if (from == to) {
		return CSS_OK;
	}

	return set_background_size(to, type, a, au, b, bu);
}

css_error css__compose_background_size(const css_computed_style *parent,
		const css_computed_style *child,
		css_computed_style *result)
{
	css_fixed a = 0, b = 0;
	css_unit au = CSS_UNIT_PX, bu = CSS_UNIT_PX;
	uint8_t type = get_background_size(child, &a, &au, &b, &bu);

	return css__copy_background_size(
			type == CSS_BACKGROUND_SIZE_INHERIT ? parent : child,
			result);
}

css_error css__cascade_aspect_ratio(uint32_t opv, css_style *style,
		css_select_state *state)
{
	uint16_t value = CSS_ASPECT_RATIO_INHERIT;
	css_fixed ratio = 0;

	if (hasFlagValue(opv) == false) {
		value = CSS_ASPECT_RATIO_AUTO;
		if (getValue(opv) == ASPECT_RATIO_SET) {
			value = CSS_ASPECT_RATIO_SET;
			ratio = *((css_fixed *) style->bytecode);
			advance_bytecode(style, sizeof(css_fixed));
		}
	}

	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv))) {
		return set_aspect_ratio(state->computed, value, ratio);
	}

	return CSS_OK;
}

css_error css__set_aspect_ratio_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_aspect_ratio(style, hint->status, 0);
}

css_error css__initial_aspect_ratio(css_select_state *state)
{
	return set_aspect_ratio(state->computed, CSS_ASPECT_RATIO_AUTO, 0);
}

css_error css__copy_aspect_ratio(const css_computed_style *from,
		css_computed_style *to)
{
	css_fixed ratio = 0;
	uint8_t type = get_aspect_ratio(from, &ratio);

	if (from == to) {
		return CSS_OK;
	}

	return set_aspect_ratio(to, type, ratio);
}

css_error css__compose_aspect_ratio(const css_computed_style *parent,
		const css_computed_style *child,
		css_computed_style *result)
{
	css_fixed ratio = 0;
	uint8_t type = get_aspect_ratio(child, &ratio);

	return css__copy_aspect_ratio(
			type == CSS_ASPECT_RATIO_INHERIT ? parent : child,
			result);
}
