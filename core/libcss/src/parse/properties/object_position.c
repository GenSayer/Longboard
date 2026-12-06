/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 *
 * object-position has background-position's grammar and bytecode.
 */

#include <assert.h>
#include <string.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

css_error css__parse_object_position(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	css_style *style = NULL;
	css_code_t opv;
	css_error error;

	error = css__stylesheet_style_create(c->sheet, &style);
	if (error != CSS_OK)
		return error;

	error = css__parse_background_position(c, vector, ctx, style);
	if (error == CSS_OK && style->used > 0) {
		opv = style->bytecode[0];
		style->bytecode[0] = buildOPV(CSS_PROP_OBJECT_POSITION,
				getFlags(opv), getValue(opv));
		error = css__stylesheet_merge_style(result, style);
	}

	css__stylesheet_style_destroy(style);
	return error;
}

/**
 * Parse mask-image: background-image's parser and bytecode under its own
 * opcode, as object-position above. Kept in this file so the build's
 * generated source lists needn't change. Gradient masks are dropped:
 * only url() and none are kept.
 */
css_error css__parse_mask_image(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	css_style *style = NULL;
	css_code_t opv;
	css_error error;

	error = css__stylesheet_style_create(c->sheet, &style);
	if (error != CSS_OK)
		return error;

	error = css__parse_background_image(c, vector, ctx, style);
	if (error == CSS_OK && style->used > 0) {
		opv = style->bytecode[0];
		if (isInherit(opv) == false &&
				getValue(opv) == BACKGROUND_IMAGE_GRADIENT) {
			error = CSS_INVALID;
		} else {
			style->bytecode[0] = buildOPV(CSS_PROP_MASK_IMAGE,
					getFlags(opv), getValue(opv));
			error = css__stylesheet_merge_style(result, style);
		}
	}

	css__stylesheet_style_destroy(style);
	return error;
}
