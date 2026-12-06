/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 *
 * background-size and aspect-ratio.  The keyword properties that came with
 * them are generated, from properties.gen.
 */

#include <assert.h>
#include <string.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

static bool fit_ident_is(css_language *c, const css_token *token, int string)
{
	bool match = false;

	return token != NULL && token->type == CSS_TOKEN_IDENT &&
			lwc_string_caseless_isequal(token->idata,
			c->strings[string], &match) == lwc_error_ok && match;
}

/* auto | <length-percentage>.  Auto is held as a negative length. */
static css_error fit_parse_size(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_fixed *length, uint32_t *unit)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	css_error error;

	if (fit_ident_is(c, token, AUTO)) {
		parserutils_vector_iterate(vector, ctx);
		*length = INTTOFIX(-1);
		*unit = UNIT_PX;
		return CSS_OK;
	}

	error = css__parse_unit_specifier(c, vector, ctx, UNIT_PX,
			length, unit);
	if (error != CSS_OK)
		return error;

	if ((*unit & (UNIT_LENGTH | UNIT_PCT)) == 0 || *length < 0)
		return CSS_INVALID;

	return CSS_OK;
}

/**
 * Parse background-size: cover | contain | <size> <size>?
 *
 * Only the first layer of a list is kept, as for the other background
 * properties.
 *
 * \param c	  Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx	  Pointer to vector iteration context
 * \param result  Resulting style
 * \return CSS_OK on success,
 *	   CSS_NOMEM on memory exhaustion,
 *	   CSS_INVALID if the input is not valid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *		   If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__parse_background_size(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	int32_t after_first;
	const css_token *token;
	enum flag_value flag_value;
	css_fixed length[2];
	uint32_t unit[2];
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_BACKGROUND_SIZE);
	}

	if (fit_ident_is(c, token, COVER)) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result,
				CSS_PROP_BACKGROUND_SIZE, 0,
				BACKGROUND_SIZE_COVER);
	}

	if (fit_ident_is(c, token, CONTAIN)) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result,
				CSS_PROP_BACKGROUND_SIZE, 0,
				BACKGROUND_SIZE_CONTAIN);
	}

	error = fit_parse_size(c, vector, ctx, &length[0], &unit[0]);
	if (error != CSS_OK) {
		*ctx = orig_ctx;
		return error;
	}

	after_first = *ctx;
	consumeWhitespace(vector, ctx);

	length[1] = INTTOFIX(-1);
	unit[1] = UNIT_PX;
	if (fit_parse_size(c, vector, ctx, &length[1], &unit[1]) != CSS_OK) {
		/* What follows is for the shorthand to look at */
		length[1] = INTTOFIX(-1);
		unit[1] = UNIT_PX;
		*ctx = after_first;
	}

	if (length[0] < 0 && length[1] < 0) {
		return css__stylesheet_style_appendOPV(result,
				CSS_PROP_BACKGROUND_SIZE, 0,
				BACKGROUND_SIZE_AUTO);
	}

	error = css__stylesheet_style_appendOPV(result,
			CSS_PROP_BACKGROUND_SIZE, 0, BACKGROUND_SIZE_SET);
	if (error != CSS_OK)
		return error;

	error = css__stylesheet_style_vappend(result, 4, length[0], unit[0],
			length[1], unit[1]);
	return error;
}

/**
 * Parse aspect-ratio: auto || <number> [ / <number> ]
 */
css_error css__parse_aspect_ratio(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	css_fixed ratio = 0;
	bool have_number = false;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_ASPECT_RATIO);
	}

	for (;;) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || tokenIsChar(token, '!'))
			break;

		if (fit_ident_is(c, token, AUTO)) {
			parserutils_vector_iterate(vector, ctx);
		} else if (token->type == CSS_TOKEN_NUMBER &&
				have_number == false) {
			size_t consumed = 0;

			ratio = css__number_from_lwc_string(token->idata,
					false, &consumed);
			if (consumed != lwc_string_length(token->idata))
				goto invalid;
			parserutils_vector_iterate(vector, ctx);
			have_number = true;

			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			if (token != NULL && tokenIsChar(token, '/')) {
				css_fixed below;

				parserutils_vector_iterate(vector, ctx);
				consumeWhitespace(vector, ctx);
				token = parserutils_vector_iterate(vector, ctx);
				if (token == NULL ||
						token->type != CSS_TOKEN_NUMBER)
					goto invalid;

				below = css__number_from_lwc_string(
						token->idata, false, &consumed);
				if (consumed !=
						lwc_string_length(token->idata))
					goto invalid;
				if (below <= 0)
					goto invalid;
				ratio = FDIV(ratio, below);
			}
		} else {
			goto invalid;
		}
	}

	if (have_number == false || ratio <= 0) {
		return css__stylesheet_style_appendOPV(result,
				CSS_PROP_ASPECT_RATIO, 0, ASPECT_RATIO_AUTO);
	}

	{
		css_error error = css__stylesheet_style_appendOPV(result,
				CSS_PROP_ASPECT_RATIO, 0, ASPECT_RATIO_SET);
		if (error != CSS_OK)
			return error;
		return css__stylesheet_style_append(result, ratio);
	}

invalid:
	*ctx = orig_ctx;
	return CSS_INVALID;
}
