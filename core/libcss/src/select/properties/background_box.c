/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 *
 * legacy-Windows port: background-clip and background-origin (first layer
 * only, as for the other background properties).  Paint only.
 */

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "select/propset.h"
#include "select/propget.h"
#include "utils/utils.h"

#include "select/properties/properties.h"
#include "select/properties/helpers.h"

/* ---- background-clip: border-box | padding-box | content-box | text ---- */

css_error css__cascade_background_clip(uint32_t opv, css_style *style,
		css_select_state *state)
{
	uint16_t value = CSS_BACKGROUND_CLIP_INHERIT;

	(void) style;
	if (hasFlagValue(opv) == false) {
		switch (getValue(opv)) {
		case BACKGROUND_CLIP_PADDING_BOX:
			value = CSS_BACKGROUND_CLIP_PADDING_BOX;
			break;
		case BACKGROUND_CLIP_CONTENT_BOX:
			value = CSS_BACKGROUND_CLIP_CONTENT_BOX;
			break;
		case BACKGROUND_CLIP_TEXT:
			value = CSS_BACKGROUND_CLIP_TEXT;
			break;
		default:
			value = CSS_BACKGROUND_CLIP_BORDER_BOX;
			break;
		}
	}

	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv))) {
		return set_background_clip(state->computed, value);
	}
	return CSS_OK;
}

css_error css__set_background_clip_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_background_clip(style, hint->status);
}

css_error css__initial_background_clip(css_select_state *state)
{
	return set_background_clip(state->computed,
			CSS_BACKGROUND_CLIP_BORDER_BOX);
}

css_error css__copy_background_clip(const css_computed_style *from,
		css_computed_style *to)
{
	if (from == to)
		return CSS_OK;
	return set_background_clip(to, get_background_clip(from));
}

css_error css__compose_background_clip(const css_computed_style *parent,
		const css_computed_style *child, css_computed_style *result)
{
	uint8_t type = get_background_clip(child);

	return css__copy_background_clip(
			type == CSS_BACKGROUND_CLIP_INHERIT ? parent : child,
			result);
}

/* ---- background-origin: border-box | padding-box | content-box ---- */

css_error css__cascade_background_origin(uint32_t opv, css_style *style,
		css_select_state *state)
{
	uint16_t value = CSS_BACKGROUND_ORIGIN_INHERIT;

	(void) style;
	if (hasFlagValue(opv) == false) {
		switch (getValue(opv)) {
		case BACKGROUND_ORIGIN_BORDER_BOX:
			value = CSS_BACKGROUND_ORIGIN_BORDER_BOX;
			break;
		case BACKGROUND_ORIGIN_CONTENT_BOX:
			value = CSS_BACKGROUND_ORIGIN_CONTENT_BOX;
			break;
		default:
			value = CSS_BACKGROUND_ORIGIN_PADDING_BOX;
			break;
		}
	}

	if (css__outranks_existing(getOpcode(opv), isImportant(opv), state,
			getFlagValue(opv))) {
		return set_background_origin(state->computed, value);
	}
	return CSS_OK;
}

css_error css__set_background_origin_from_hint(const css_hint *hint,
		css_computed_style *style)
{
	return set_background_origin(style, hint->status);
}

css_error css__initial_background_origin(css_select_state *state)
{
	return set_background_origin(state->computed,
			CSS_BACKGROUND_ORIGIN_PADDING_BOX);
}

css_error css__copy_background_origin(const css_computed_style *from,
		css_computed_style *to)
{
	if (from == to)
		return CSS_OK;
	return set_background_origin(to, get_background_origin(from));
}

css_error css__compose_background_origin(const css_computed_style *parent,
		const css_computed_style *child, css_computed_style *result)
{
	uint8_t type = get_background_origin(child);

	return css__copy_background_origin(
			type == CSS_BACKGROUND_ORIGIN_INHERIT ? parent : child,
			result);
}
