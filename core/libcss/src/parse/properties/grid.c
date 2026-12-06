/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 *
 * CSS grid properties: grid-template-*, grid-auto-flow, the line placement
 * properties and shorthands, and place-*.
 *
 * Track lists and area lists are built here into a single interned string,
 * so that a computed style holds one pointer for each and identical lists
 * in different rules compare equal.  See css_grid_tracks_read() for the
 * form of a track list.
 *
 * Grammar is after MacSurf's parsers, but real properties are parsed here
 * rather than by rewriting the stylesheet text, so var() can reach them.
 */

#include <assert.h>
#include <string.h>

#include <libcss/computed.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"
#include "select/helpers.h"

/* Enough for "repeat(12, 1fr)", which 8 tracks is not. */
#define GRID_TRACKS_MAX 16

/* Most bytes kept for grid-template-areas, after whitespace is dropped. */
#define GRID_AREAS_MAX 1024

struct grid_track_list {
	css_grid_track track[GRID_TRACKS_MAX];
	int count;
};

static bool grid_ident_is(css_language *c, const css_token *token,
		int string)
{
	bool match = false;

	return token != NULL && token->type == CSS_TOKEN_IDENT &&
			lwc_string_caseless_isequal(token->idata,
			c->strings[string], &match) == lwc_error_ok && match;
}

static bool grid_function_is(css_language *c, const css_token *token,
		int string)
{
	bool match = false;

	return token != NULL && token->type == CSS_TOKEN_FUNCTION &&
			lwc_string_caseless_isequal(token->idata,
			c->strings[string], &match) == lwc_error_ok && match;
}

/* Skip the rest of a function, its name token already read. */
static void grid_skip_function(const parserutils_vector *vector,
		int32_t *ctx)
{
	const css_token *token;
	int depth = 1;

	while (depth > 0) {
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL)
			return;

		if (token->type == CSS_TOKEN_FUNCTION || tokenIsChar(token, '('))
			depth++;
		else if (tokenIsChar(token, ')'))
			depth--;
	}
}

/* Skip a [line-name] list, if there is one here. */
static css_error grid_skip_line_names(const parserutils_vector *vector,
		int32_t *ctx)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);

	if (token == NULL || tokenIsChar(token, '[') == false)
		return CSS_OK;

	do {
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL)
			return CSS_INVALID;
	} while (tokenIsChar(token, ']') == false);

	return CSS_OK;
}

/* True, with the value, if the token is a dimension in fr. */
static bool grid_token_fr(const css_token *token, css_fixed *value)
{
	const char *data;
	size_t consumed = 0;
	css_fixed number;

	if (token == NULL || token->type != CSS_TOKEN_DIMENSION)
		return false;

	number = css__number_from_lwc_string(token->idata, false, &consumed);
	data = lwc_string_data(token->idata);

	if (lwc_string_length(token->idata) != consumed + 2 ||
			(data[consumed] != 'f' && data[consumed] != 'F') ||
			(data[consumed + 1] != 'r' &&
			data[consumed + 1] != 'R'))
		return false;

	*value = number;
	return true;
}

static css_error grid_parse_track(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_grid_track *track);

/* minmax(<min>, <max>), its name token already read.  What layout can do
 * is keep a floor under a flexible track; every other form becomes the
 * nearest single track. */
static css_error grid_parse_minmax(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_grid_track *track)
{
	const css_token *token;
	css_grid_track min, max;
	css_error error;

	consumeWhitespace(vector, ctx);
	error = grid_parse_track(c, vector, ctx, &min);
	if (error != CSS_OK)
		return error;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || tokenIsChar(token, ',') == false)
		return CSS_INVALID;

	consumeWhitespace(vector, ctx);
	error = grid_parse_track(c, vector, ctx, &max);
	if (error != CSS_OK)
		return error;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || tokenIsChar(token, ')') == false)
		return CSS_INVALID;

	if (min.kind == CSS_GRID_TRACK_FR)
		return CSS_INVALID;

	if (max.kind == CSS_GRID_TRACK_FR &&
			min.kind == CSS_GRID_TRACK_LENGTH && min.value != 0) {
		/* the flex factor rides in pad, 8.8 fixed point (see
		 * css_grid_track in computed.h) */
		uint32_t flex = (uint32_t) max.value >> 2;

		if (flex > 0xffff)
			flex = 0xffff;
		*track = min;
		track->kind = CSS_GRID_TRACK_MINMAX_FR;
		track->pad[0] = (uint8_t) (flex & 0xff);
		track->pad[1] = (uint8_t) (flex >> 8);
	} else {
		*track = max;
	}

	return CSS_OK;
}

/* One <track-size>. */
static css_error grid_parse_track(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_grid_track *track)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	css_fixed length = 0;
	uint32_t unit = 0;
	css_error error;

	if (token == NULL)
		return CSS_INVALID;

	memset(track, 0, sizeof(*track));

	if (grid_token_fr(token, &length)) {
		parserutils_vector_iterate(vector, ctx);
		track->kind = CSS_GRID_TRACK_FR;
		track->value = length;
		return CSS_OK;
	}

	if (grid_ident_is(c, token, AUTO) ||
			grid_ident_is(c, token, MIN_CONTENT) ||
			grid_ident_is(c, token, MAX_CONTENT)) {
		parserutils_vector_iterate(vector, ctx);
		track->kind = CSS_GRID_TRACK_AUTO;
		return CSS_OK;
	}

	if (grid_function_is(c, token, MINMAX)) {
		parserutils_vector_iterate(vector, ctx);
		return grid_parse_minmax(c, vector, ctx, track);
	}

	if (grid_function_is(c, token, FIT_CONTENT)) {
		parserutils_vector_iterate(vector, ctx);
		grid_skip_function(vector, ctx);
		track->kind = CSS_GRID_TRACK_AUTO;
		return CSS_OK;
	}

	error = css__parse_unit_specifier(c, vector, ctx, UNIT_PX,
			&length, &unit);
	if (error != CSS_OK)
		return error;

	if ((unit & (UNIT_LENGTH | UNIT_PCT)) == 0 || length < 0)
		return CSS_INVALID;

	track->kind = CSS_GRID_TRACK_LENGTH;
	track->value = length;
	track->unit = (uint8_t)css__to_css_unit(unit);

	return CSS_OK;
}

static css_error grid_track_add(struct grid_track_list *list,
		const css_grid_track *track)
{
	/* More tracks than layout can hold are dropped, not an error: the
	 * page is better with the first 16 columns than with none. */
	if (list->count < GRID_TRACKS_MAX)
		list->track[list->count++] = *track;

	return CSS_OK;
}

/* repeat(<count>, <track>+), its name token already read. */
static css_error grid_parse_repeat(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		struct grid_track_list *list)
{
	const css_token *token;
	struct grid_track_list inner;
	css_grid_track marker;
	css_error error;
	int repeat = 0;
	bool auto_repeat = false;
	int i;

	inner.count = 0;
	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return CSS_INVALID;

	if (grid_ident_is(c, token, AUTO_FILL) ||
			grid_ident_is(c, token, AUTO_FIT)) {
		auto_repeat = true;
	} else if (token->type == CSS_TOKEN_NUMBER) {
		size_t consumed = 0;
		css_fixed num = css__number_from_lwc_string(token->idata,
				true, &consumed);

		if (consumed != lwc_string_length(token->idata))
			return CSS_INVALID;

		repeat = FIXTOINT(num);
		if (repeat < 1)
			return CSS_INVALID;
	} else {
		return CSS_INVALID;
	}

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || tokenIsChar(token, ',') == false)
		return CSS_INVALID;

	for (;;) {
		css_grid_track track;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL)
			return CSS_INVALID;

		if (tokenIsChar(token, ')')) {
			parserutils_vector_iterate(vector, ctx);
			break;
		}

		if (tokenIsChar(token, '[')) {
			error = grid_skip_line_names(vector, ctx);
			if (error != CSS_OK)
				return error;
			continue;
		}

		error = grid_parse_track(c, vector, ctx, &track);
		if (error != CSS_OK)
			return error;

		grid_track_add(&inner, &track);
	}

	if (inner.count == 0)
		return CSS_INVALID;

	if (auto_repeat) {
		memset(&marker, 0, sizeof(marker));
		marker.kind = CSS_GRID_TRACK_AUTO_REPEAT;
		marker.value = inner.count;
		grid_track_add(list, &marker);
		repeat = 1;
	}

	/* A repeat that would overflow stops at the limit by itself. */
	for (; repeat > 0 && list->count < GRID_TRACKS_MAX; repeat--) {
		for (i = 0; i < inner.count; i++)
			grid_track_add(list, &inner.track[i]);
	}

	return CSS_OK;
}

static css_error grid_parse_track_list(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		struct grid_track_list *list)
{
	const css_token *token;
	css_grid_track track;
	css_error error;

	list->count = 0;

	for (;;) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || tokenIsChar(token, '!') ||
				tokenIsChar(token, '/'))
			break;

		if (tokenIsChar(token, '[')) {
			error = grid_skip_line_names(vector, ctx);
		} else if (grid_function_is(c, token, REPEAT)) {
			parserutils_vector_iterate(vector, ctx);
			error = grid_parse_repeat(c, vector, ctx, list);
		} else {
			error = grid_parse_track(c, vector, ctx, &track);
			if (error == CSS_OK)
				error = grid_track_add(list, &track);
		}

		if (error != CSS_OK)
			return error;
	}

	return (list->count > 0) ? CSS_OK : CSS_INVALID;
}

/* Add bytes to the sheet's strings and emit them as a value. */
static css_error grid_emit_string(css_language *c, css_style *result,
		opcode_t opcode, uint16_t value, const char *data, size_t len)
{
	lwc_string *string;
	uint32_t index;
	css_error error;

	if (lwc_intern_string(data, len, &string) != lwc_error_ok)
		return CSS_NOMEM;

	error = css__stylesheet_string_add(c->sheet, string, &index);
	if (error != CSS_OK)
		return error;

	error = css__stylesheet_style_appendOPV(result, opcode, 0, value);
	if (error != CSS_OK)
		return error;

	return css__stylesheet_style_append(result, index);
}

/**
 * Parse grid-template-columns and grid-template-rows
 *
 * \param c	  Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx	  Pointer to vector iteration context
 * \param result  Resulting style
 * \param op	  Opcode to parse for
 * \return CSS_OK on success,
 *	   CSS_NOMEM on memory exhaustion,
 *	   CSS_INVALID if the input is not valid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *		   If the input is invalid, then \a *ctx remains unchanged.
 */
static css_error grid_parse_template(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, opcode_t op)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	struct grid_track_list list;
	css_error error;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value, op);
	}

	if (grid_ident_is(c, token, NONE)) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result, op, 0,
				GRID_TEMPLATE_NONE);
	}

	memset(&list, 0, sizeof(list));
	error = grid_parse_track_list(c, vector, ctx, &list);
	if (error != CSS_OK) {
		*ctx = orig_ctx;
		return error;
	}

	return grid_emit_string(c, result, op, GRID_TEMPLATE_SET,
			(const char *)list.track,
			list.count * sizeof(list.track[0]));
}

css_error css__parse_grid_template_columns(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_template(c, vector, ctx, result,
			CSS_PROP_GRID_TEMPLATE_COLUMNS);
}

css_error css__parse_grid_template_rows(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_template(c, vector, ctx, result,
			CSS_PROP_GRID_TEMPLATE_ROWS);
}

/* grid-auto-columns and grid-auto-rows: a track list, stored as the
 * template ones are; none is not valid here */
css_error css__parse_grid_auto_columns(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t look = *ctx;
	const css_token *token;

	consumeWhitespace(vector, &look);
	token = parserutils_vector_peek(vector, look);
	if (token != NULL && grid_ident_is(c, token, NONE))
		return CSS_INVALID;

	return grid_parse_template(c, vector, ctx, result,
			CSS_PROP_GRID_AUTO_COLUMNS);
}

css_error css__parse_grid_auto_rows(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t look = *ctx;
	const css_token *token;

	consumeWhitespace(vector, &look);
	token = parserutils_vector_peek(vector, look);
	if (token != NULL && grid_ident_is(c, token, NONE))
		return CSS_INVALID;

	return grid_parse_template(c, vector, ctx, result,
			CSS_PROP_GRID_AUTO_ROWS);
}

/**
 * Parse grid-template: none, or <rows> / <columns>.  The form with area
 * strings is not taken.  (Wikipedia's Vector skin uses the track form at
 * its wide widths; without it the narrow layout stayed.)
 */
/**
 * Parse the grid shorthand.  Its grid-template forms only: the auto-flow
 * forms are not supported yet, so a value using them is invalid.
 */
css_error css__parse_grid(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t i = *ctx;
	const css_token *token;

	while ((token = parserutils_vector_peek(vector, i)) != NULL) {
		if (token->type == CSS_TOKEN_IDENT &&
				lwc_string_length(token->idata) == 9) {
			const char *s = lwc_string_data(token->idata);
			const char *want = "auto-flow";
			int k;

			for (k = 0; k < 9; k++) {
				char ch = s[k];

				if (ch >= 'A' && ch <= 'Z')
					ch = ch - 'A' + 'a';
				if (ch != want[k])
					break;
			}
			if (k == 9)
				return CSS_INVALID;
		}
		i++;
	}

	return css__parse_grid_template(c, vector, ctx, result);
}

css_error css__parse_grid_template(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	css_error error;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE || grid_ident_is(c, token, NONE)) {
		opcode_t ops[3];
		int i;

		ops[0] = CSS_PROP_GRID_TEMPLATE_ROWS;
		ops[1] = CSS_PROP_GRID_TEMPLATE_COLUMNS;
		ops[2] = CSS_PROP_GRID_TEMPLATE_AREAS;
		parserutils_vector_iterate(vector, ctx);
		for (i = 0; i < 3; i++) {
			if (flag_value != FLAG_VALUE__NONE)
				error = css_stylesheet_style_flag_value(result,
						flag_value, ops[i]);
			else
				error = css__stylesheet_style_appendOPV(result,
						ops[i], 0, GRID_TEMPLATE_NONE);
			if (error != CSS_OK)
				return error;
		}
		return CSS_OK;
	}

	error = grid_parse_template(c, vector, ctx, result,
			CSS_PROP_GRID_TEMPLATE_ROWS);
	if (error != CSS_OK) {
		*ctx = orig_ctx;
		return error;
	}
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || !tokenIsChar(token, '/')) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}
	error = grid_parse_template(c, vector, ctx, result,
			CSS_PROP_GRID_TEMPLATE_COLUMNS);
	if (error != CSS_OK) {
		*ctx = orig_ctx;
		return error;
	}
	return css__stylesheet_style_appendOPV(result,
			CSS_PROP_GRID_TEMPLATE_AREAS, 0, GRID_TEMPLATE_NONE);
}

/* Copy one row of grid-template-areas in, one space between names. */
static bool grid_areas_add_row(lwc_string *row, char *areas, size_t *len)
{
	const char *data = lwc_string_data(row);
	size_t row_len = lwc_string_length(row);
	size_t i = 0;
	bool first = true;

	if (*len + 1 >= GRID_AREAS_MAX)
		return false;

	if (*len > 0)
		areas[(*len)++] = '/';

	while (i < row_len) {
		size_t start;

		if (data[i] == ' ' || data[i] == '\t' ||
				data[i] == '\n' || data[i] == '\r') {
			i++;
			continue;
		}

		start = i;
		while (i < row_len && data[i] != ' ' && data[i] != '\t' &&
				data[i] != '\n' && data[i] != '\r') {
			if (data[i] == '/')
				return false;
			i++;
		}

		if (*len + (i - start) + 2 >= GRID_AREAS_MAX)
			return false;

		if (first == false)
			areas[(*len)++] = ' ';
		first = false;

		/* A run of dots is one null cell. */
		if (data[start] == '.') {
			areas[(*len)++] = '.';
		} else {
			memcpy(areas + *len, data + start, i - start);
			*len += i - start;
		}
	}

	return first == false;
}

/**
 * Parse grid-template-areas
 *
 * Kept as "a a b/c . b": one space between names and / between rows.
 */
css_error css__parse_grid_template_areas(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	char areas[GRID_AREAS_MAX];
	size_t len = 0;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_GRID_TEMPLATE_AREAS);
	}

	if (grid_ident_is(c, token, NONE)) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result,
				CSS_PROP_GRID_TEMPLATE_AREAS, 0,
				GRID_TEMPLATE_NONE);
	}

	for (;;) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || tokenIsChar(token, '!'))
			break;

		if (token->type != CSS_TOKEN_STRING ||
				grid_areas_add_row(token->idata,
						areas, &len) == false) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}

		parserutils_vector_iterate(vector, ctx);
	}

	if (len == 0) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	return grid_emit_string(c, result, CSS_PROP_GRID_TEMPLATE_AREAS,
			GRID_TEMPLATE_SET, areas, len);
}

/**
 * Parse grid-auto-flow: [ row | column ] || dense
 */
css_error css__parse_grid_auto_flow(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	bool column = false;
	bool have_axis = false;
	bool dense = false;
	uint16_t value;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_GRID_AUTO_FLOW);
	}

	for (;;) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || tokenIsChar(token, '!'))
			break;

		if (grid_ident_is(c, token, ROW) && have_axis == false) {
			have_axis = true;
		} else if (grid_ident_is(c, token, COLUMN) &&
				have_axis == false) {
			have_axis = true;
			column = true;
		} else if (grid_ident_is(c, token, DENSE) && dense == false) {
			dense = true;
		} else {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}

		parserutils_vector_iterate(vector, ctx);
	}

	if (have_axis == false && dense == false) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	if (column)
		value = dense ? GRID_AUTO_FLOW_COLUMN_DENSE :
				GRID_AUTO_FLOW_COLUMN;
	else
		value = dense ? GRID_AUTO_FLOW_ROW_DENSE : GRID_AUTO_FLOW_ROW;

	return css__stylesheet_style_appendOPV(result,
			CSS_PROP_GRID_AUTO_FLOW, 0, value);
}

/* auto | <integer> | span <integer> | <integer> span */
static css_error grid_parse_line(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		uint16_t *value, int32_t *number)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	bool span = false;
	bool have_number = false;
	int count;

	*value = GRID_LINE_AUTO;
	*number = 0;

	if (grid_ident_is(c, token, AUTO)) {
		parserutils_vector_iterate(vector, ctx);
		return CSS_OK;
	}

	for (count = 0; count < 2; count++) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);

		if (grid_ident_is(c, token, SPAN) && span == false) {
			span = true;
		} else if (token != NULL &&
				token->type == CSS_TOKEN_NUMBER &&
				have_number == false) {
			size_t consumed = 0;
			css_fixed num = css__number_from_lwc_string(
					token->idata, true, &consumed);

			if (consumed != lwc_string_length(token->idata))
				return CSS_INVALID;

			*number = FIXTOINT(num);
			have_number = true;
		} else {
			break;
		}

		parserutils_vector_iterate(vector, ctx);
	}

	if (have_number == false && span == false)
		return CSS_INVALID;

	if (span) {
		if (have_number == false)
			*number = 1;
		if (*number < 1)
			return CSS_INVALID;
		*value = GRID_LINE_SPAN;
	} else {
		/* Line 0 does not exist. */
		if (*number == 0)
			return CSS_INVALID;
		*value = GRID_LINE_SET;
	}

	return CSS_OK;
}

static css_error grid_emit_line(css_style *result, opcode_t op,
		uint16_t value, int32_t number)
{
	css_error error;

	error = css__stylesheet_style_appendOPV(result, op, 0, value);
	if (error != CSS_OK || value == GRID_LINE_AUTO)
		return error;

	return css__stylesheet_style_append(result, (css_code_t)number);
}

static css_error grid_parse_longhand(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, opcode_t op)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	uint16_t value;
	int32_t number;
	css_error error;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value, op);
	}

	error = grid_parse_line(c, vector, ctx, &value, &number);
	if (error != CSS_OK) {
		*ctx = orig_ctx;
		return error;
	}

	return grid_emit_line(result, op, value, number);
}

css_error css__parse_grid_column_start(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_longhand(c, vector, ctx, result,
			CSS_PROP_GRID_COLUMN_START);
}

css_error css__parse_grid_column_end(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_longhand(c, vector, ctx, result,
			CSS_PROP_GRID_COLUMN_END);
}

css_error css__parse_grid_row_start(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_longhand(c, vector, ctx, result,
			CSS_PROP_GRID_ROW_START);
}

css_error css__parse_grid_row_end(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_longhand(c, vector, ctx, result,
			CSS_PROP_GRID_ROW_END);
}

/* <line> [ / <line> ] */
static css_error grid_parse_pair(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, opcode_t start_op, opcode_t end_op)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	uint16_t start, end = GRID_LINE_AUTO;
	int32_t start_number, end_number = 0;
	css_error error;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		error = css_stylesheet_style_flag_value(result, flag_value,
				start_op);
		if (error != CSS_OK)
			return error;
		return css_stylesheet_style_flag_value(result, flag_value,
				end_op);
	}

	error = grid_parse_line(c, vector, ctx, &start, &start_number);
	if (error != CSS_OK) {
		*ctx = orig_ctx;
		return error;
	}

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && tokenIsChar(token, '/')) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = grid_parse_line(c, vector, ctx, &end, &end_number);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}
	}

	error = grid_emit_line(result, start_op, start, start_number);
	if (error != CSS_OK)
		return error;

	return grid_emit_line(result, end_op, end, end_number);
}

css_error css__parse_grid_column(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_pair(c, vector, ctx, result,
			CSS_PROP_GRID_COLUMN_START, CSS_PROP_GRID_COLUMN_END);
}

css_error css__parse_grid_row(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_pair(c, vector, ctx, result,
			CSS_PROP_GRID_ROW_START, CSS_PROP_GRID_ROW_END);
}

/**
 * Parse grid-area: <name> | <line> [ / <line> ]{0,3}
 *
 * The lines are row-start / column-start / row-end / column-end.  A name
 * is looked up at layout, in the grid container's grid-template-areas.
 */
css_error css__parse_grid_area(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const opcode_t ops[4] = {
		CSS_PROP_GRID_ROW_START, CSS_PROP_GRID_COLUMN_START,
		CSS_PROP_GRID_ROW_END, CSS_PROP_GRID_COLUMN_END
	};
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	uint16_t value[4];
	int32_t number[4];
	css_error error;
	int count = 0;
	int i;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_GRID_AREA);
		for (i = 0; i < 4 && error == CSS_OK; i++) {
			error = css_stylesheet_style_flag_value(result,
					flag_value, ops[i]);
		}
		return error;
	}

	for (i = 0; i < 4; i++) {
		value[i] = GRID_LINE_AUTO;
		number[i] = 0;
	}

	if (token->type == CSS_TOKEN_IDENT &&
			grid_ident_is(c, token, AUTO) == false &&
			grid_ident_is(c, token, SPAN) == false) {
		parserutils_vector_iterate(vector, ctx);
		error = grid_emit_string(c, result, CSS_PROP_GRID_AREA,
				GRID_TEMPLATE_SET,
				lwc_string_data(token->idata),
				lwc_string_length(token->idata));
	} else {
		while (count < 4) {
			error = grid_parse_line(c, vector, ctx, &value[count],
					&number[count]);
			if (error != CSS_OK) {
				*ctx = orig_ctx;
				return error;
			}
			count++;

			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			if (token == NULL || tokenIsChar(token, '/') == false)
				break;
			parserutils_vector_iterate(vector, ctx);
			consumeWhitespace(vector, ctx);
		}

		error = css__stylesheet_style_appendOPV(result,
				CSS_PROP_GRID_AREA, 0, GRID_TEMPLATE_NONE);
	}

	for (i = 0; i < 4 && error == CSS_OK; i++)
		error = grid_emit_line(result, ops[i], value[i], number[i]);

	return error;
}

/**
 * Parse a place-* shorthand: <align> <justify>?
 *
 * With one value it is parsed again for the second property, which also
 * catches a value that only the first property knows.
 */
static css_error grid_parse_place(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, css_prop_handler align_parse,
		css_prop_handler justify_parse,
		opcode_t align_op, opcode_t justify_op)
{
	int32_t orig_ctx = *ctx;
	int32_t second_ctx;
	const css_token *token;
	enum flag_value flag_value;
	css_style *align_style = NULL;
	css_style *justify_style = NULL;
	css_error error;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		error = css_stylesheet_style_flag_value(result, flag_value,
				align_op);
		if (error != CSS_OK)
			return error;
		return css_stylesheet_style_flag_value(result, flag_value,
				justify_op);
	}

	orig_ctx = *ctx;

	error = css__stylesheet_style_create(c->sheet, &align_style);
	if (error != CSS_OK)
		return error;

	error = css__stylesheet_style_create(c->sheet, &justify_style);
	if (error != CSS_OK)
		goto cleanup;

	error = align_parse(c, vector, ctx, align_style);
	if (error != CSS_OK)
		goto cleanup;

	second_ctx = *ctx;
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL || tokenIsChar(token, '!')) {
		int32_t after = second_ctx;

		second_ctx = orig_ctx;
		error = justify_parse(c, vector, &second_ctx, justify_style);
		*ctx = after;
	} else {
		error = justify_parse(c, vector, ctx, justify_style);
	}
	if (error != CSS_OK)
		goto cleanup;

	error = css__stylesheet_merge_style(result, align_style);
	if (error == CSS_OK)
		error = css__stylesheet_merge_style(result, justify_style);

cleanup:
	if (align_style != NULL)
		css__stylesheet_style_destroy(align_style);
	if (justify_style != NULL)
		css__stylesheet_style_destroy(justify_style);

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

css_error css__parse_place_content(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_place(c, vector, ctx, result,
			css__parse_align_content, css__parse_justify_content,
			CSS_PROP_ALIGN_CONTENT, CSS_PROP_JUSTIFY_CONTENT);
}

css_error css__parse_place_items(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_place(c, vector, ctx, result,
			css__parse_align_items, css__parse_justify_items,
			CSS_PROP_ALIGN_ITEMS, CSS_PROP_JUSTIFY_ITEMS);
}

css_error css__parse_place_self(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return grid_parse_place(c, vector, ctx, result,
			css__parse_align_self, css__parse_justify_self,
			CSS_PROP_ALIGN_SELF, CSS_PROP_JUSTIFY_SELF);
}
