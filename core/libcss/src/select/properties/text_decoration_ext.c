/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 *
 * legacy-Windows port: outline-offset, text-decoration-color,
 * text-decoration-style, text-decoration-thickness and
 * text-underline-offset.  All paint only.
 */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"

#include "select/properties/properties.h"
#include "select/properties/helpers.h"

/* ---- outline-offset: <length>, initially 0 ---- */

css_error css__cascade_outline_offset(uint32_t opv, css_style *style,
		css_select_state *state)
{
	return css__cascade_length(opv, style, state, set_outline_offset);
}

css_error css__set_outline_offset_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_outline_offset(style, hint->status,
			hint->data.length.value, hint->data.length.unit);
}

css_error css__initial_outline_offset(css_select_state *state)
{
	return set_outline_offset(state->computed, CSS_OUTLINE_OFFSET_SET,
			0, CSS_UNIT_PX);
}

css_error css__copy_outline_offset(const css_computed_style *from,
		css_computed_style *to)
{
	css_fixed length = 0;
	css_unit unit = CSS_UNIT_PX;
	uint8_t type = get_outline_offset(from, &length, &unit);

	if (from == to)
		return CSS_OK;
	return set_outline_offset(to, type, length, unit);
}

css_error css__compose_outline_offset(const css_computed_style *parent,
		const css_computed_style *child, css_computed_style *result)
{
	css_fixed length = 0;
	css_unit unit = CSS_UNIT_PX;
	uint8_t type = get_outline_offset(child, &length, &unit);

	return css__copy_outline_offset(
			type == CSS_OUTLINE_OFFSET_INHERIT ? parent : child,
			result);
}

/* ---- text-decoration-color: <color>, initially currentColor ---- */

css_error css__cascade_text_decoration_color(uint32_t opv, css_style *style,
		css_select_state *state)
{
	return css__cascade_bg_border_color(opv, style, state,
			set_text_decoration_color);
}

css_error css__set_text_decoration_color_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_text_decoration_color(style, hint->status,
			hint->data.color);
}

css_error css__initial_text_decoration_color(css_select_state *state)
{
	return set_text_decoration_color(state->computed,
			CSS_TEXT_DECORATION_COLOR_CURRENT_COLOR, 0);
}

css_error css__copy_text_decoration_color(const css_computed_style *from,
		css_computed_style *to)
{
	css_color color = 0;
	uint8_t type = get_text_decoration_color(from, &color);

	if (from == to)
		return CSS_OK;
	return set_text_decoration_color(to, type, color);
}

css_error css__compose_text_decoration_color(const css_computed_style *parent,
		const css_computed_style *child, css_computed_style *result)
{
	css_color color = 0;
	uint8_t type = get_text_decoration_color(child, &color);

	return css__copy_text_decoration_color(
			type == CSS_TEXT_DECORATION_COLOR_INHERIT ?
			parent : child, result);
}

/* ---- text-decoration-style: solid | double | dotted | dashed | wavy ---- */

css_error css__cascade_text_decoration_style(uint32_t opv, css_style *style,
		css_select_state *state)
{
	uint16_t value = CSS_TEXT_DECORATION_STYLE_INHERIT;

	(void) style;
	if (hasFlagValue(opv) == false) {
		switch (getValue(opv)) {
		case TEXT_DECORATION_STYLE_DOUBLE:
			value = CSS_TEXT_DECORATION_STYLE_DOUBLE;
			break;
		case TEXT_DECORATION_STYLE_DOTTED:
			value = CSS_TEXT_DECORATION_STYLE_DOTTED;
			break;
		case TEXT_DECORATION_STYLE_DASHED:
			value = CSS_TEXT_DECORATION_STYLE_DASHED;
			break;
		case TEXT_DECORATION_STYLE_WAVY:
			value = CSS_TEXT_DECORATION_STYLE_WAVY;
			break;
		default:
			value = CSS_TEXT_DECORATION_STYLE_SOLID;
			break;
		}
	}

	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv))) {
		return set_text_decoration_style(state->computed, value);
	}
	return CSS_OK;
}

css_error css__set_text_decoration_style_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_text_decoration_style(style, hint->status);
}

css_error css__initial_text_decoration_style(css_select_state *state)
{
	return set_text_decoration_style(state->computed,
			CSS_TEXT_DECORATION_STYLE_SOLID);
}

css_error css__copy_text_decoration_style(const css_computed_style *from,
		css_computed_style *to)
{
	if (from == to)
		return CSS_OK;
	return set_text_decoration_style(to, get_text_decoration_style(from));
}

css_error css__compose_text_decoration_style(const css_computed_style *parent,
		const css_computed_style *child, css_computed_style *result)
{
	uint8_t type = get_text_decoration_style(child);

	return css__copy_text_decoration_style(
			type == CSS_TEXT_DECORATION_STYLE_INHERIT ?
			parent : child, result);
}

/* ---- text-decoration-thickness: auto | from-font | <length-percentage> */

css_error css__cascade_text_decoration_thickness(uint32_t opv,
		css_style *style, css_select_state *state)
{
	return css__cascade_length_auto(opv, style, state,
			set_text_decoration_thickness);
}

css_error css__set_text_decoration_thickness_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_text_decoration_thickness(style, hint->status,
			hint->data.length.value, hint->data.length.unit);
}

css_error css__initial_text_decoration_thickness(css_select_state *state)
{
	return set_text_decoration_thickness(state->computed,
			CSS_TEXT_DECORATION_THICKNESS_AUTO, 0, CSS_UNIT_PX);
}

css_error css__copy_text_decoration_thickness(const css_computed_style *from,
		css_computed_style *to)
{
	css_fixed length = 0;
	css_unit unit = CSS_UNIT_PX;
	uint8_t type = get_text_decoration_thickness(from, &length, &unit);

	if (from == to)
		return CSS_OK;
	return set_text_decoration_thickness(to, type, length, unit);
}

css_error css__compose_text_decoration_thickness(
		const css_computed_style *parent,
		const css_computed_style *child, css_computed_style *result)
{
	css_fixed length = 0;
	css_unit unit = CSS_UNIT_PX;
	uint8_t type = get_text_decoration_thickness(child, &length, &unit);

	return css__copy_text_decoration_thickness(
			type == CSS_TEXT_DECORATION_THICKNESS_INHERIT ?
			parent : child, result);
}

/* ---- text-underline-offset: auto | <length-percentage> (inherited) ---- */

css_error css__cascade_text_underline_offset(uint32_t opv, css_style *style,
		css_select_state *state)
{
	return css__cascade_length_auto(opv, style, state,
			set_text_underline_offset);
}

css_error css__set_text_underline_offset_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_text_underline_offset(style, hint->status,
			hint->data.length.value, hint->data.length.unit);
}

css_error css__initial_text_underline_offset(css_select_state *state)
{
	return set_text_underline_offset(state->computed,
			CSS_TEXT_UNDERLINE_OFFSET_AUTO, 0, CSS_UNIT_PX);
}

css_error css__copy_text_underline_offset(const css_computed_style *from,
		css_computed_style *to)
{
	css_fixed length = 0;
	css_unit unit = CSS_UNIT_PX;
	uint8_t type = get_text_underline_offset(from, &length, &unit);

	if (from == to)
		return CSS_OK;
	return set_text_underline_offset(to, type, length, unit);
}

css_error css__compose_text_underline_offset(const css_computed_style *parent,
		const css_computed_style *child, css_computed_style *result)
{
	css_fixed length = 0;
	css_unit unit = CSS_UNIT_PX;
	uint8_t type = get_text_underline_offset(child, &length, &unit);

	return css__copy_text_underline_offset(
			type == CSS_TEXT_UNDERLINE_OFFSET_INHERIT ?
			parent : child, result);
}
