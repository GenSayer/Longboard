/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 *
 * Logical properties (margin-inline, inset-block, inline-size and the rest),
 * as their physical properties.  Only horizontal-tb left-to-right writing
 * is supported, so the mapping is fixed: inline is left and right, block is
 * top and bottom.  No new opcodes: each emits the physical property's.
 *
 * After Wisp, which has the same properties as real ones.
 */

#include <assert.h>
#include <string.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

/* Flag values (inherit and so on) apply to every side */
static css_error logical_flag(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_style *result, const opcode_t *ops, int n,
		bool *done)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	enum flag_value flag_value;
	css_error error = CSS_OK;
	int i;

	*done = false;
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value == FLAG_VALUE__NONE)
		return CSS_OK;

	for (i = 0; i < n && error == CSS_OK; i++)
		error = css_stylesheet_style_flag_value(result, flag_value, ops[i]);
	if (error == CSS_OK)
		parserutils_vector_iterate(vector, ctx);

	*done = true;
	return error;
}

/**
 * Parse a two value logical shorthand: <start> <end>?
 *
 * \param c        Parsing context
 * \param vector   Vector of tokens to process
 * \param ctx      Pointer to vector iteration context
 * \param result   Resulting style
 * \param first    Parser of the start side's physical property
 * \param second   Parser of the end side's physical property
 * \param ops      The two physical opcodes, for flag values
 */
static css_error logical_pair(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, css_prop_handler first,
		css_prop_handler second, const opcode_t ops[2])
{
	int32_t orig_ctx = *ctx;
	int32_t end_ctx;
	css_style *a = NULL, *b = NULL;
	const css_token *token;
	css_error error;
	bool done;

	error = logical_flag(c, vector, ctx, result, ops, 2, &done);
	if (error != CSS_OK || done)
		return error;

	error = css__stylesheet_style_create(c->sheet, &a);
	if (error != CSS_OK)
		return error;
	error = css__stylesheet_style_create(c->sheet, &b);
	if (error != CSS_OK)
		goto cleanup;

	error = first(c, vector, ctx, a);
	if (error != CSS_OK)
		goto cleanup;

	end_ctx = *ctx;
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && tokenIsChar(token, '!') == false &&
			second(c, vector, ctx, b) == CSS_OK) {
		end_ctx = *ctx;
	} else {
		/* One value: it is the end side's too */
		css__stylesheet_style_destroy(b);
		b = NULL;
		error = css__stylesheet_style_create(c->sheet, &b);
		if (error != CSS_OK)
			goto cleanup;
		*ctx = orig_ctx;
		error = second(c, vector, ctx, b);
		if (error != CSS_OK)
			goto cleanup;
	}
	*ctx = end_ctx;

	error = css__stylesheet_merge_style(result, a);
	if (error == CSS_OK)
		error = css__stylesheet_merge_style(result, b);

cleanup:
	if (a != NULL)
		css__stylesheet_style_destroy(a);
	if (b != NULL)
		css__stylesheet_style_destroy(b);
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

static const opcode_t margin_inline[2] = {
	CSS_PROP_MARGIN_LEFT, CSS_PROP_MARGIN_RIGHT };
static const opcode_t margin_block[2] = {
	CSS_PROP_MARGIN_TOP, CSS_PROP_MARGIN_BOTTOM };
static const opcode_t padding_inline[2] = {
	CSS_PROP_PADDING_LEFT, CSS_PROP_PADDING_RIGHT };
static const opcode_t padding_block[2] = {
	CSS_PROP_PADDING_TOP, CSS_PROP_PADDING_BOTTOM };
static const opcode_t inset_inline[2] = { CSS_PROP_LEFT, CSS_PROP_RIGHT };
static const opcode_t inset_block[2] = { CSS_PROP_TOP, CSS_PROP_BOTTOM };

#define LOGICAL_PAIR(name, first, second, ops)				\
css_error css__parse_##name(css_language *c,				\
		const parserutils_vector *vector, int32_t *ctx,		\
		css_style *result)					\
{									\
	return logical_pair(c, vector, ctx, result, first, second, ops); \
}

#define LOGICAL_ALIAS(name, physical)					\
css_error css__parse_##name(css_language *c,				\
		const parserutils_vector *vector, int32_t *ctx,		\
		css_style *result)					\
{									\
	return physical(c, vector, ctx, result);			\
}

LOGICAL_PAIR(margin_inline, css__parse_margin_left, css__parse_margin_right,
		margin_inline)
LOGICAL_PAIR(margin_block, css__parse_margin_top, css__parse_margin_bottom,
		margin_block)
LOGICAL_PAIR(padding_inline, css__parse_padding_left,
		css__parse_padding_right, padding_inline)
LOGICAL_PAIR(padding_block, css__parse_padding_top,
		css__parse_padding_bottom, padding_block)
LOGICAL_PAIR(inset_inline, css__parse_left, css__parse_right, inset_inline)
LOGICAL_PAIR(inset_block, css__parse_top, css__parse_bottom, inset_block)

LOGICAL_ALIAS(margin_inline_start, css__parse_margin_left)
LOGICAL_ALIAS(margin_inline_end, css__parse_margin_right)
LOGICAL_ALIAS(margin_block_start, css__parse_margin_top)
LOGICAL_ALIAS(margin_block_end, css__parse_margin_bottom)
LOGICAL_ALIAS(padding_inline_start, css__parse_padding_left)
LOGICAL_ALIAS(padding_inline_end, css__parse_padding_right)
LOGICAL_ALIAS(padding_block_start, css__parse_padding_top)
LOGICAL_ALIAS(padding_block_end, css__parse_padding_bottom)
LOGICAL_ALIAS(inset_inline_start, css__parse_left)
LOGICAL_ALIAS(inset_inline_end, css__parse_right)
LOGICAL_ALIAS(inset_block_start, css__parse_top)
LOGICAL_ALIAS(inset_block_end, css__parse_bottom)
LOGICAL_ALIAS(inline_size, css__parse_width)
LOGICAL_ALIAS(block_size, css__parse_height)
LOGICAL_ALIAS(min_inline_size, css__parse_min_width)
LOGICAL_ALIAS(min_block_size, css__parse_min_height)
LOGICAL_ALIAS(max_inline_size, css__parse_max_width)
LOGICAL_ALIAS(max_block_size, css__parse_max_height)

/**
 * Parse inset: <top> [ <right> [ <bottom> [ <left> ]]], as margin is
 */
css_error css__parse_inset(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const opcode_t ops[4] = {
		CSS_PROP_TOP, CSS_PROP_RIGHT, CSS_PROP_BOTTOM, CSS_PROP_LEFT };
	static const css_prop_handler parse[4] = {
		css__parse_top, css__parse_right, css__parse_bottom,
		css__parse_left };
	/* Which value each side takes, by how many values there are */
	static const int side_value[4][4] = {
		{ 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 } };
	int32_t orig_ctx = *ctx;
	int32_t starts[4];
	int32_t end_ctx = *ctx;
	css_style *scratch = NULL;
	const css_token *token;
	css_error error;
	bool done;
	int n = 0;
	int i;

	error = logical_flag(c, vector, ctx, result, ops, 4, &done);
	if (error != CSS_OK || done)
		return error;

	/* Find where each value starts, checking each as a length */
	while (n < 4) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || tokenIsChar(token, '!'))
			break;

		error = css__stylesheet_style_create(c->sheet, &scratch);
		if (error != CSS_OK)
			return error;
		starts[n] = *ctx;
		error = css__parse_top(c, vector, ctx, scratch);
		css__stylesheet_style_destroy(scratch);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}
		end_ctx = *ctx;
		n++;
	}

	if (n == 0) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	for (i = 0; i < 4; i++) {
		*ctx = starts[side_value[n - 1][i]];
		error = parse[i](c, vector, ctx, result);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}
	}

	*ctx = end_ctx;
	return CSS_OK;
}
