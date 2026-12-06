/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#include <assert.h>
#include <string.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

/* Is token one of text-decoration-line's keywords? Its bit, or 0 */
static uint16_t td_line_bit(css_language *c, const css_token *token)
{
	bool match = false;

	if (token == NULL || token->type != CSS_TOKEN_IDENT)
		return 0;
	if (lwc_string_caseless_isequal(token->idata, c->strings[UNDERLINE],
			&match) == lwc_error_ok && match)
		return TEXT_DECORATION_UNDERLINE;
	if (lwc_string_caseless_isequal(token->idata, c->strings[OVERLINE],
			&match) == lwc_error_ok && match)
		return TEXT_DECORATION_OVERLINE;
	if (lwc_string_caseless_isequal(token->idata,
			c->strings[LINE_THROUGH], &match) == lwc_error_ok &&
			match)
		return TEXT_DECORATION_LINE_THROUGH;
	if (lwc_string_caseless_isequal(token->idata, c->strings[BLINK],
			&match) == lwc_error_ok && match)
		return TEXT_DECORATION_BLINK;
	return 0;
}

static bool td_is(css_language *c, const css_token *token, int str)
{
	bool match = false;

	return token != NULL && token->type == CSS_TOKEN_IDENT &&
			lwc_string_caseless_isequal(token->idata,
				c->strings[str], &match) == lwc_error_ok &&
			match;
}

/**
 * Parse text-decoration
 *
 * legacy-Windows port: the css-text-decor-3 shorthand,
 *   <line> || <style> || <color> || <thickness>
 * setting text-decoration-color, -style and -thickness too (to their
 * initial values when not given).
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
css_error css__parse_text_decoration(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	css_error error = CSS_OK;
	const css_token *token;
	enum flag_value flag_value;
	uint16_t value = 0;
	bool have_line = false, have_style = false, have_color = false;
	bool have_thick = false;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_TEXT_DECORATION);
		if (error == CSS_OK)
			error = css_stylesheet_style_flag_value(result,
					flag_value,
					CSS_PROP_TEXT_DECORATION_COLOR);
		if (error == CSS_OK)
			error = css_stylesheet_style_flag_value(result,
					flag_value,
					CSS_PROP_TEXT_DECORATION_STYLE);
		if (error == CSS_OK)
			error = css_stylesheet_style_flag_value(result,
					flag_value,
					CSS_PROP_TEXT_DECORATION_THICKNESS);
		if (error != CSS_OK)
			*ctx = orig_ctx;
		return error;
	}

	while (token != NULL && !tokenIsChar(token, '!') && error == CSS_OK) {
		uint16_t bit = td_line_bit(c, token);

		if (bit != 0 || td_is(c, token, NONE)) {
			/* line: none, or any of the line keywords once */
			if (have_line) {
				error = CSS_INVALID;
				break;
			}
			parserutils_vector_iterate(vector, ctx);
			value |= bit;
			have_line = true;
			/* the other line keywords follow straight on */
			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			while (bit != 0 && (bit = td_line_bit(c, token)) != 0) {
				if (value & bit) {
					error = CSS_INVALID;
					break;
				}
				value |= bit;
				parserutils_vector_iterate(vector, ctx);
				consumeWhitespace(vector, ctx);
				token = parserutils_vector_peek(vector, *ctx);
			}
			continue;
		} else if (td_is(c, token, SOLID) ||
				td_is(c, token, LIBCSS_DOUBLE) ||
				td_is(c, token, DOTTED) ||
				td_is(c, token, DASHED) ||
				td_is(c, token, WAVY)) {
			if (have_style) {
				error = CSS_INVALID;
				break;
			}
			have_style = true;
			error = css__parse_text_decoration_style(c, vector,
					ctx, result);
		} else if (td_is(c, token, AUTO) ||
				td_is(c, token, FROM_FONT) ||
				token->type == CSS_TOKEN_DIMENSION ||
				token->type == CSS_TOKEN_PERCENTAGE ||
				token->type == CSS_TOKEN_NUMBER ||
				(token->type == CSS_TOKEN_FUNCTION &&
				css__is_calc_function(c, token))) {
			if (have_thick) {
				error = CSS_INVALID;
				break;
			}
			have_thick = true;
			error = css__parse_text_decoration_thickness(c,
					vector, ctx, result);
		} else {
			if (have_color) {
				error = CSS_INVALID;
				break;
			}
			have_color = true;
			error = css__parse_text_decoration_color(c, vector,
					ctx, result);
		}
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
	}

	if (error == CSS_OK && !have_line && !have_style && !have_color &&
			!have_thick)
		error = CSS_INVALID;

	/* What the shorthand leaves out goes back to its initial value */
	if (error == CSS_OK)
		error = css__stylesheet_style_appendOPV(result,
				CSS_PROP_TEXT_DECORATION, 0,
				have_line ? value : TEXT_DECORATION_NONE);
	if (error == CSS_OK && !have_style)
		error = css__stylesheet_style_appendOPV(result,
				CSS_PROP_TEXT_DECORATION_STYLE, 0,
				TEXT_DECORATION_STYLE_SOLID);
	if (error == CSS_OK && !have_color)
		error = css__stylesheet_style_appendOPV(result,
				CSS_PROP_TEXT_DECORATION_COLOR, 0,
				TEXT_DECORATION_COLOR_CURRENT_COLOR);
	if (error == CSS_OK && !have_thick)
		error = css__stylesheet_style_appendOPV(result,
				CSS_PROP_TEXT_DECORATION_THICKNESS, 0,
				TEXT_DECORATION_THICKNESS_AUTO);

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

/**
 * netsurf-win9x port: text-decoration-line, the line part of the shorthand
 * alone: none | [ underline || overline || line-through || blink ]
 */
css_error css__parse_text_decoration_line(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	uint16_t value = 0, bit;
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_TEXT_DECORATION);
	}

	if (td_is(c, token, NONE)) {
		parserutils_vector_iterate(vector, ctx);
	} else {
		while ((bit = td_line_bit(c, token)) != 0) {
			if (value & bit) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}
			value |= bit;
			parserutils_vector_iterate(vector, ctx);
			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
		}
		if (value == 0) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
	}

	error = css__stylesheet_style_appendOPV(result,
			CSS_PROP_TEXT_DECORATION, 0,
			value != 0 ? value : TEXT_DECORATION_NONE);
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}
