/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 */

/** \file
 * border-radius, box-shadow, and gradients in background-image.
 *
 * box-shadow and gradients are lists, kept like the grid track lists: an
 * array of structs (css_box_shadow, css_gradient) interned as one string
 * and referenced from the bytecode.
 */

#include <assert.h>
#include <math.h>
/* Old math.h headers name matherr() codes with words libcss uses */
#undef DOMAIN
#undef SING
#undef OVERFLOW
#undef UNDERFLOW
#undef TLOSS
#undef PLOSS
#include <string.h>
#include <strings.h>

#include <libcss/computed.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"
#include "select/helpers.h"
#include "utils/utils.h"

/** Whether an identifier or function token's name is \a name */
static bool effects_name_is(const css_token *token, const char *name)
{
	size_t len = strlen(name);

	return token != NULL && token->idata != NULL &&
			lwc_string_length(token->idata) == len &&
			strncasecmp(lwc_string_data(token->idata), name,
					len) == 0;
}

/* Add bytes to the sheet's strings and emit them as a value. */
static css_error effects_emit_string(css_language *c, css_style *result,
		opcode_t opcode, uint16_t value, const void *data, size_t len)
{
	lwc_string *string;
	uint32_t index;
	css_error error;

	if (lwc_intern_string((const char *) data, len, &string) !=
			lwc_error_ok)
		return CSS_NOMEM;

	error = css__stylesheet_string_add(c->sheet, string, &index);
	if (error != CSS_OK)
		return error;

	error = css__stylesheet_style_appendOPV(result, opcode, 0, value);
	if (error != CSS_OK)
		return error;

	return css__stylesheet_style_append(result, index);
}

/* Skip to the ')' closing the current function, or the end */
static void effects_skip_function(const parserutils_vector *vector,
		int32_t *ctx)
{
	const css_token *token;
	int depth = 0;

	while ((token = parserutils_vector_iterate(vector, ctx)) != NULL) {
		if (token->type == CSS_TOKEN_FUNCTION)
			depth++;
		else if (tokenIsChar(token, ')')) {
			if (depth == 0)
				return;
			depth--;
		}
	}
}

/* Skip to the next ',' or ')' at this level, not consuming it */
static void effects_skip_to_comma(const parserutils_vector *vector,
		int32_t *ctx)
{
	const css_token *token;
	int depth = 0;

	while ((token = parserutils_vector_peek(vector, *ctx)) != NULL) {
		if (depth == 0 && (tokenIsChar(token, ',') ||
				tokenIsChar(token, ')')))
			return;
		if (token->type == CSS_TOKEN_FUNCTION)
			depth++;
		else if (tokenIsChar(token, ')'))
			depth--;
		parserutils_vector_iterate(vector, ctx);
	}
}

/**
 * Parse border-radius: one to four radii, each corner circular.  Any
 * vertical radii after a '/' are read and dropped.
 */
css_error css__parse_border_radius(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const opcode_t corner_op[4] = {
		CSS_PROP_BORDER_TOP_LEFT_RADIUS,
		CSS_PROP_BORDER_TOP_RIGHT_RADIUS,
		CSS_PROP_BORDER_BOTTOM_RIGHT_RADIUS,
		CSS_PROP_BORDER_BOTTOM_LEFT_RADIUS
	};
	/* Which value each corner takes, by how many were given */
	static const uint8_t pick[4][4] = {
		{ 0, 0, 0, 0 }, { 0, 1, 0, 1 }, { 0, 1, 2, 1 }, { 0, 1, 2, 3 }
	};
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_fixed length[4];
	uint32_t unit[4];
	int count = 0, i;
	enum flag_value flag_value;
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		for (i = 0; i < 4; i++) {
			error = css_stylesheet_style_flag_value(result,
					flag_value, corner_op[i]);
			if (error != CSS_OK)
				return error;
		}
		return CSS_OK;
	}

	while (count < 4) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || tokenIsChar(token, '/') ||
				tokenIsChar(token, '!'))
			break;
		error = css__parse_unit_specifier(c, vector, ctx, UNIT_PX,
				&length[count], &unit[count]);
		if (error != CSS_OK || (unit[count] & (UNIT_ANGLE |
				UNIT_TIME | UNIT_FREQ)) || length[count] < 0) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		count++;
	}
	if (count == 0) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	/* Elliptical radii: drop the vertical ones */
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && tokenIsChar(token, '/')) {
		css_fixed l;
		uint32_t u;

		parserutils_vector_iterate(vector, ctx);
		for (i = 0; i < 4; i++) {
			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			if (token == NULL || tokenIsChar(token, '!'))
				break;
			if (css__parse_unit_specifier(c, vector, ctx,
					UNIT_PX, &l, &u) != CSS_OK) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}
		}
	}

	for (i = 0; i < 4; i++) {
		int k = pick[count - 1][i];

		error = css__stylesheet_style_appendOPV(result, corner_op[i],
				0, BORDER_RADIUS_SET);
		if (error == CSS_OK)
			error = css__stylesheet_style_append(result, length[k]);
		if (error == CSS_OK)
			error = css__stylesheet_style_append(result, unit[k]);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}
	}

	return CSS_OK;
}

/* A colour, as the struct keeps it */
static css_error effects_parse_colour(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_color *colour, uint8_t *current)
{
	uint16_t value = 0;
	uint32_t col = 0;
	css_error error;

	error = css__parse_colour_specifier(c, vector, ctx, &value, &col);
	if (error != CSS_OK)
		return error;

	*current = 0;
	if (value == COLOR_CURRENT_COLOR)
		*current = 1;
	else if (value == COLOR_TRANSPARENT)
		col = 0;
	*colour = col;
	return CSS_OK;
}

/**
 * Parse box-shadow: none, or a list of shadows, of which the first
 * CSS_BOX_SHADOW_MAX are kept.
 */
static css_error effects_parse_shadows(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, opcode_t op, bool text);

css_error css__parse_box_shadow(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return effects_parse_shadows(c, vector, ctx, result,
			CSS_PROP_BOX_SHADOW, false);
}

/** text-shadow: like box-shadow, with no spread or inset */
css_error css__parse_text_shadow(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return effects_parse_shadows(c, vector, ctx, result,
			CSS_PROP_TEXT_SHADOW, true);
}

static css_error effects_parse_shadows(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, opcode_t op, bool text)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_box_shadow list[CSS_BOX_SHADOW_MAX];
	int count = 0;
	enum flag_value flag_value;
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				op);
	}

	if (token->type == CSS_TOKEN_IDENT && effects_name_is(token, "none")) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result,
				op, 0, BOX_SHADOW_NONE);
	}

	memset(list, 0, sizeof(list));

	for (;;) {
		css_box_shadow s;
		css_fixed len[4];
		uint32_t unit[4];
		int nlen = 0;
		bool have_colour = false;

		memset(&s, 0, sizeof(s));
		s.color = 0xff000000;
		s.current_color = 1;

		for (;;) {
			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			if (token == NULL || tokenIsChar(token, ',') ||
					tokenIsChar(token, '!'))
				break;

			if (!text && token->type == CSS_TOKEN_IDENT &&
					effects_name_is(token, "inset")) {
				parserutils_vector_iterate(vector, ctx);
				s.inset = 1;
				continue;
			}

			if (nlen < (text ? 3 : 4) &&
					(token->type == CSS_TOKEN_DIMENSION ||
					token->type == CSS_TOKEN_NUMBER)) {
				if (css__parse_unit_specifier(c, vector, ctx,
						UNIT_PX, &len[nlen],
						&unit[nlen]) != CSS_OK ||
						(unit[nlen] & (UNIT_ANGLE |
						UNIT_TIME | UNIT_FREQ |
						UNIT_PCT))) {
					*ctx = orig_ctx;
					return CSS_INVALID;
				}
				nlen++;
				continue;
			}

			if (!have_colour && effects_parse_colour(c, vector,
					ctx, &s.color,
					&s.current_color) == CSS_OK) {
				have_colour = true;
				continue;
			}

			*ctx = orig_ctx;
			return CSS_INVALID;
		}

		if (nlen < 2 || (nlen > 2 && len[2] < 0)) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}

		s.x = len[0];
		s.ux = (uint8_t) css__to_css_unit(unit[0]);
		s.y = len[1];
		s.uy = (uint8_t) css__to_css_unit(unit[1]);
		s.ublur = s.uspread = CSS_UNIT_PX;
		if (nlen > 2) {
			s.blur = len[2];
			s.ublur = (uint8_t) css__to_css_unit(unit[2]);
		}
		if (nlen > 3) {
			s.spread = len[3];
			s.uspread = (uint8_t) css__to_css_unit(unit[3]);
		}

		if (count < CSS_BOX_SHADOW_MAX)
			list[count++] = s;

		if (token == NULL || !tokenIsChar(token, ','))
			break;
		parserutils_vector_iterate(vector, ctx);
	}

	error = effects_emit_string(c, result, op,
			BOX_SHADOW_SET, list, count * sizeof(css_box_shadow));
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/* A number, as fixed point */
static bool effects_number(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_fixed *out)
{
	const css_token *token;
	size_t consumed = 0;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL || token->type != CSS_TOKEN_NUMBER)
		return false;
	*out = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata))
		return false;
	parserutils_vector_iterate(vector, ctx);
	return true;
}

/* A length or percentage, as kept in a css_transform_op */
static bool effects_length(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_fixed *len, uint8_t *unit)
{
	uint32_t u;

	consumeWhitespace(vector, ctx);
	if (css__parse_unit_specifier(c, vector, ctx, UNIT_PX, len, &u) !=
			CSS_OK || (u & (UNIT_ANGLE | UNIT_TIME | UNIT_FREQ)))
		return false;
	*unit = (uint8_t) css__to_css_unit(u);
	return true;
}

/* An optional comma */
static bool effects_comma(const parserutils_vector *vector, int32_t *ctx)
{
	const css_token *token;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && tokenIsChar(token, ',')) {
		parserutils_vector_iterate(vector, ctx);
		return true;
	}
	return false;
}

static bool effects_close(const parserutils_vector *vector, int32_t *ctx)
{
	const css_token *token;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	return token != NULL && tokenIsChar(token, ')');
}

/* An angle, in degrees (a bare 0 too) */
static bool effects_angle(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_fixed *deg)
{
	const css_token *token;
	css_fixed v;
	uint32_t u;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && token->type == CSS_TOKEN_NUMBER) {
		size_t consumed = 0;
		v = css__number_from_lwc_string(token->idata, false, &consumed);
		if (v != 0 || consumed != lwc_string_length(token->idata))
			return false;
		parserutils_vector_iterate(vector, ctx);
		*deg = 0;
		return true;
	}
	if (css__parse_unit_specifier(c, vector, ctx, UNIT_DEG, &v, &u) !=
			CSS_OK || (u & UNIT_ANGLE) == 0)
		return false;
	switch (u) {
	case UNIT_RAD:
		v = FDIV(FMUL(v, F_180), F_PI);
		break;
	case UNIT_GRAD:
		v = FMUL(v, FLTTOFIX(0.9));
		break;
	case UNIT_TURN:
		v = FMUL(v, INTTOFIX(360));
		break;
	default:
		break;
	}
	*deg = v;
	return true;
}

/* n numbers separated by commas, then ')' */
static bool effects_numbers(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, css_fixed *m, int n)
{
	int i;
	bool ok = true;

	for (i = 0; ok && i < n; i++) {
		ok = effects_number(c, vector, ctx, &m[i]);
		if (ok && i < n - 1)
			ok = effects_comma(vector, ctx);
	}
	return ok && effects_close(vector, ctx);
}

/* cos of an angle in degrees, as a fixed point number */
static css_fixed effects_cos(css_fixed deg)
{
	return FLTTOFIX(cos(FIXTOFLT(deg) * 3.14159265358979 / 180.0));
}

/**
 * Parse transform: none, or a list of functions.  Translations, scales,
 * rotations, skews and matrices are kept; the 3D functions are kept as
 * what they look like face on (see css_transform_op).
 */
css_error css__parse_transform(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_transform_op ops[CSS_TRANSFORM_MAX];
	int count = 0;
	enum flag_value flag_value;
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_TRANSFORM);
	}
	if (token->type == CSS_TOKEN_IDENT && effects_name_is(token, "none")) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result,
				CSS_PROP_TRANSFORM, 0, TRANSFORM_NONE);
	}

	memset(ops, 0, sizeof(ops));
	for (;;) {
		css_transform_op op;
		bool ok = true;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || tokenIsChar(token, '!'))
			break;
		if (token->type != CSS_TOKEN_FUNCTION) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		parserutils_vector_iterate(vector, ctx);

		memset(&op, 0, sizeof(op));
		op.ux = op.uy = CSS_UNIT_PX;
		if (effects_name_is(token, "translate")) {
			op.kind = CSS_TRANSFORM_TRANSLATE;
			ok = effects_length(c, vector, ctx, &op.x, &op.ux);
			if (ok && effects_comma(vector, ctx))
				ok = effects_length(c, vector, ctx, &op.y,
						&op.uy);
			ok = ok && effects_close(vector, ctx);
		} else if (effects_name_is(token, "translatex")) {
			op.kind = CSS_TRANSFORM_TRANSLATE;
			ok = effects_length(c, vector, ctx, &op.x, &op.ux) &&
					effects_close(vector, ctx);
		} else if (effects_name_is(token, "translatey")) {
			op.kind = CSS_TRANSFORM_TRANSLATE;
			ok = effects_length(c, vector, ctx, &op.y, &op.uy) &&
					effects_close(vector, ctx);
		} else if (effects_name_is(token, "scale")) {
			op.kind = CSS_TRANSFORM_SCALE;
			ok = effects_number(c, vector, ctx, &op.x);
			op.y = op.x;
			if (ok && effects_comma(vector, ctx))
				ok = effects_number(c, vector, ctx, &op.y);
			ok = ok && effects_close(vector, ctx);
		} else if (effects_name_is(token, "scalex")) {
			op.kind = CSS_TRANSFORM_SCALE;
			op.y = INTTOFIX(1);
			ok = effects_number(c, vector, ctx, &op.x) &&
					effects_close(vector, ctx);
		} else if (effects_name_is(token, "scaley")) {
			op.kind = CSS_TRANSFORM_SCALE;
			op.x = INTTOFIX(1);
			ok = effects_number(c, vector, ctx, &op.y) &&
					effects_close(vector, ctx);
		} else if (effects_name_is(token, "matrix") ||
				effects_name_is(token, "matrix3d")) {
			css_fixed m[16];
			bool three = effects_name_is(token, "matrix3d");

			ok = effects_numbers(c, vector, ctx, m, three ? 16 : 6);
			if (ok && three) {
				/* column-major 4x4: the 2D part */
				m[2] = m[4];
				m[3] = m[5];
				m[4] = m[12];
				m[5] = m[13];
			}
			if (ok && m[1] == 0 && m[2] == 0) {
				/* translate(e, f) scale(a, d) */
				op.kind = CSS_TRANSFORM_TRANSLATE;
				op.x = m[4];
				op.y = m[5];
				if (count < CSS_TRANSFORM_MAX)
					ops[count++] = op;
				op.kind = CSS_TRANSFORM_SCALE;
				op.x = m[0];
				op.y = m[3];
			} else if (ok && count + 3 <= CSS_TRANSFORM_MAX) {
				op.kind = CSS_TRANSFORM_TRANSLATE;
				op.x = m[4];
				op.y = m[5];
				ops[count++] = op;
				op.kind = CSS_TRANSFORM_MATRIX_AB;
				op.x = m[0];
				op.y = m[1];
				ops[count++] = op;
				op.kind = CSS_TRANSFORM_MATRIX_CD;
				op.x = m[2];
				op.y = m[3];
			} else {
				op.kind = CSS_TRANSFORM_OTHER;
			}
		} else if (effects_name_is(token, "rotate") ||
				effects_name_is(token, "rotatez")) {
			op.kind = CSS_TRANSFORM_ROTATE;
			ok = effects_angle(c, vector, ctx, &op.x) &&
					effects_close(vector, ctx);
		} else if (effects_name_is(token, "rotatex") ||
				effects_name_is(token, "rotatey")) {
			/* seen face on: a squash along the other axis */
			css_fixed a = 0;
			bool x = effects_name_is(token, "rotatex");

			ok = effects_angle(c, vector, ctx, &a) &&
					effects_close(vector, ctx);
			op.kind = CSS_TRANSFORM_SCALE;
			op.x = x ? INTTOFIX(1) : effects_cos(a);
			op.y = x ? effects_cos(a) : INTTOFIX(1);
		} else if (effects_name_is(token, "skew")) {
			op.kind = CSS_TRANSFORM_SKEW;
			ok = effects_angle(c, vector, ctx, &op.x);
			if (ok && effects_comma(vector, ctx))
				ok = effects_angle(c, vector, ctx, &op.y);
			ok = ok && effects_close(vector, ctx);
		} else if (effects_name_is(token, "skewx")) {
			op.kind = CSS_TRANSFORM_SKEW;
			ok = effects_angle(c, vector, ctx, &op.x) &&
					effects_close(vector, ctx);
		} else if (effects_name_is(token, "skewy")) {
			op.kind = CSS_TRANSFORM_SKEW;
			ok = effects_angle(c, vector, ctx, &op.y) &&
					effects_close(vector, ctx);
		} else if (effects_name_is(token, "translate3d")) {
			css_fixed z;
			uint8_t uz;

			op.kind = CSS_TRANSFORM_TRANSLATE;
			ok = effects_length(c, vector, ctx, &op.x, &op.ux) &&
					effects_comma(vector, ctx) &&
					effects_length(c, vector, ctx, &op.y,
					&op.uy) && effects_comma(vector, ctx) &&
					effects_length(c, vector, ctx, &z, &uz) &&
					effects_close(vector, ctx);
		} else if (effects_name_is(token, "scale3d")) {
			css_fixed m[3];

			op.kind = CSS_TRANSFORM_SCALE;
			ok = effects_numbers(c, vector, ctx, m, 3);
			op.x = m[0];
			op.y = m[1];
		} else if (effects_name_is(token, "translatez") ||
				effects_name_is(token, "scalez") ||
				effects_name_is(token, "perspective")) {
			/* nothing to see face on: scale(1) */
			op.kind = CSS_TRANSFORM_SCALE;
			op.x = op.y = INTTOFIX(1);
			effects_skip_function(vector, ctx);
		} else {
			/* rotate3d and anything else: kept, not applied */
			op.kind = CSS_TRANSFORM_OTHER;
			effects_skip_function(vector, ctx);
		}
		if (!ok) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		if (count < CSS_TRANSFORM_MAX)
			ops[count++] = op;
	}
	if (count == 0) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	error = effects_emit_string(c, result, CSS_PROP_TRANSFORM,
			TRANSFORM_SET, ops, count * sizeof(css_transform_op));
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/* The flags and none of an individual transform property: true if done */
static bool effects_individual_start(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, opcode_t op, css_error *error)
{
	const css_token *token = parserutils_vector_peek(vector, *ctx);
	enum flag_value flag_value;

	if (token == NULL) {
		*error = CSS_INVALID;
		return true;
	}
	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		*error = css_stylesheet_style_flag_value(result, flag_value,
				op);
		return true;
	}
	if (token->type == CSS_TOKEN_IDENT && effects_name_is(token, "none")) {
		parserutils_vector_iterate(vector, ctx);
		*error = css__stylesheet_style_appendOPV(result, op, 0,
				TRANSFORM_NONE);
		return true;
	}
	return false;
}

/* Nothing but whitespace (or !important) left */
static bool effects_at_end(const parserutils_vector *vector, int32_t *ctx)
{
	const css_token *token;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	return token == NULL || tokenIsChar(token, '!');
}

/**
 * Parse translate: none | <length-percentage> [<length-percentage>
 * <length>?]?  Kept as a transform list of one translate.
 */
css_error css__parse_translate(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	css_transform_op op;
	css_error error;
	css_fixed z;
	uint8_t uz;

	if (effects_individual_start(c, vector, ctx, result,
			CSS_PROP_TRANSLATE, &error))
		return error;

	memset(&op, 0, sizeof(op));
	op.kind = CSS_TRANSFORM_TRANSLATE;
	op.ux = op.uy = CSS_UNIT_PX;
	if (!effects_length(c, vector, ctx, &op.x, &op.ux)) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}
	if (!effects_at_end(vector, ctx)) {
		if (!effects_length(c, vector, ctx, &op.y, &op.uy) ||
				(!effects_at_end(vector, ctx) &&
				(!effects_length(c, vector, ctx, &z, &uz) ||
				!effects_at_end(vector, ctx)))) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
	}
	error = effects_emit_string(c, result, CSS_PROP_TRANSLATE,
			TRANSFORM_SET, &op, sizeof(op));
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/* One transform-origin component: a keyword (axis 1 x, 2 y, 0 either for
 * center) or a length-percentage (axis 0) */
static bool effects_origin_calc(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_fixed *pct, css_fixed *px);

static bool effects_origin_part(css_language *c,
		const parserutils_vector *vector, int32_t *ctx, css_fixed *v,
		uint8_t *unit, int *axis, css_fixed *extra_px)
{
	const css_token *token;

	*extra_px = 0;
	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return false;
	if (token->type == CSS_TOKEN_FUNCTION &&
			effects_name_is(token, "calc")) {
		parserutils_vector_iterate(vector, ctx);
		*axis = -1;
		*unit = CSS_UNIT_PCT;
		return effects_origin_calc(c, vector, ctx, v, extra_px);
	}
	if (token->type == CSS_TOKEN_IDENT) {
		*unit = CSS_UNIT_PCT;
		if (effects_name_is(token, "left")) {
			*v = 0; *axis = 1;
		} else if (effects_name_is(token, "right")) {
			*v = INTTOFIX(100); *axis = 1;
		} else if (effects_name_is(token, "top")) {
			*v = 0; *axis = 2;
		} else if (effects_name_is(token, "bottom")) {
			*v = INTTOFIX(100); *axis = 2;
		} else if (effects_name_is(token, "center")) {
			*v = INTTOFIX(50); *axis = 0;
		} else {
			return false;
		}
		parserutils_vector_iterate(vector, ctx);
		return true;
	}
	*axis = -1;	/* a length */
	return effects_length(c, vector, ctx, v, unit);
}

/* calc() of px and % terms added and taken away, as a percentage and a
 * px part; anything else (other units, * and /) is refused */
static bool effects_origin_calc(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_fixed *pct, css_fixed *px)
{
	const css_token *token;
	int sign = 1;
	bool want_term = true;

	*pct = 0;
	*px = 0;
	for (;;) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL)
			return false;
		if (tokenIsChar(token, ')')) {
			parserutils_vector_iterate(vector, ctx);
			return !want_term;
		}
		if (!want_term) {
			if (tokenIsChar(token, '+'))
				sign = 1;
			else if (tokenIsChar(token, '-'))
				sign = -1;
			else
				return false;
			parserutils_vector_iterate(vector, ctx);
			want_term = true;
			continue;
		}
		{
			css_fixed v;
			uint8_t u;

			if (!effects_length(c, vector, ctx, &v, &u))
				return false;
			if (u == CSS_UNIT_PCT)
				*pct += sign * v;
			else if (u == CSS_UNIT_PX)
				*px += sign * v;
			else
				return false;
		}
		want_term = false;
	}
}

/**
 * Parse transform-origin: one to three components (the third, z, is seen
 * face on as nothing).  Kept as a transform list of one translate op
 * holding the origin.
 */
css_error css__parse_transform_origin(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	css_transform_op op, ops[2];
	css_fixed v[2], z, ex[2];
	uint8_t u[2], uz;
	int axis[2], n = 0;
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;
	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_TRANSFORM_ORIGIN);
	}

	while (n < 2 && !effects_at_end(vector, ctx)) {
		if (!effects_origin_part(c, vector, ctx, &v[n], &u[n],
				&axis[n], &ex[n])) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		n++;
	}
	if (n == 0 || (n == 2 && !effects_at_end(vector, ctx) &&
			(!effects_length(c, vector, ctx, &z, &uz) ||
			uz == CSS_UNIT_PCT || !effects_at_end(vector, ctx)))) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}
	/* a length first, then an x keyword; or a y keyword, then a
	 * length: both invalid */
	if (n == 2 && ((axis[1] == 1 && axis[0] == -1) ||
			(axis[0] == 2 && axis[1] == -1))) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	memset(ops, 0, sizeof(ops));
	op = ops[0];
	op.kind = CSS_TRANSFORM_TRANSLATE;
	op.x = op.y = INTTOFIX(50);
	op.ux = op.uy = CSS_UNIT_PCT;
	/* a second translate op holds px parts of calc()s */
	ops[1].kind = CSS_TRANSFORM_TRANSLATE;
	ops[1].ux = ops[1].uy = CSS_UNIT_PX;
	if (n == 1) {
		if (axis[0] == 2) {
			op.y = v[0]; op.uy = u[0]; ops[1].y = ex[0];
		} else {
			op.x = v[0]; op.ux = u[0]; ops[1].x = ex[0];
		}
	} else {
		/* "top left" and the like come either way round */
		if (axis[0] == 2 || axis[1] == 1) {
			if (axis[0] == 1 || axis[1] == 2) {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}
			op.x = v[1]; op.ux = u[1]; ops[1].x = ex[1];
			op.y = v[0]; op.uy = u[0]; ops[1].y = ex[0];
		} else {
			op.x = v[0]; op.ux = u[0]; ops[1].x = ex[0];
			op.y = v[1]; op.uy = u[1]; ops[1].y = ex[1];
		}
	}
	ops[0] = op;
	error = effects_emit_string(c, result, CSS_PROP_TRANSFORM_ORIGIN,
			TRANSFORM_SET, ops, ((ops[1].x != 0 || ops[1].y != 0) ?
			2 : 1) * sizeof(css_transform_op));
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/* A number, or a percentage as a number (50% = 0.5) */
static bool effects_number_pct(css_language *c,
		const parserutils_vector *vector, int32_t *ctx, css_fixed *out)
{
	const css_token *token;
	size_t consumed = 0;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token != NULL && token->type == CSS_TOKEN_PERCENTAGE) {
		*out = css__number_from_lwc_string(token->idata, false,
				&consumed) / 100;
		if (consumed != lwc_string_length(token->idata))
			return false;
		parserutils_vector_iterate(vector, ctx);
		return true;
	}
	return effects_number(c, vector, ctx, out);
}

/**
 * Parse scale: none | [<number> | <percentage>]{1,3}.  The third (z)
 * changes nothing seen face on.
 */
css_error css__parse_scale(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	css_transform_op op;
	css_error error;
	css_fixed z;

	if (effects_individual_start(c, vector, ctx, result,
			CSS_PROP_SCALE, &error))
		return error;

	memset(&op, 0, sizeof(op));
	op.kind = CSS_TRANSFORM_SCALE;
	if (!effects_number_pct(c, vector, ctx, &op.x)) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}
	op.y = op.x;
	if (!effects_at_end(vector, ctx)) {
		if (!effects_number_pct(c, vector, ctx, &op.y) ||
				(!effects_at_end(vector, ctx) &&
				(!effects_number_pct(c, vector, ctx, &z) ||
				!effects_at_end(vector, ctx)))) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
	}
	error = effects_emit_string(c, result, CSS_PROP_SCALE,
			TRANSFORM_SET, &op, sizeof(op));
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/**
 * Parse rotate: none | <angle> | [x | y | z | <number>{3}] && <angle>.
 * About z (or the axis 0 0 1) it is a rotation; about x or y, what that
 * looks like face on (a squash); about other axes it is kept, not
 * applied.
 */
css_error css__parse_rotate(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	css_transform_op op;
	css_error error;
	const css_token *token;
	css_fixed angle = 0;
	bool have_angle = false;
	int axis = 3;	/* 1 x, 2 y, 3 z, 0 other */
	int i;

	if (effects_individual_start(c, vector, ctx, result,
			CSS_PROP_ROTATE, &error))
		return error;

	for (i = 0; i < 2 && !effects_at_end(vector, ctx); i++) {
		token = parserutils_vector_peek(vector, *ctx);
		if (token->type == CSS_TOKEN_IDENT) {
			if (effects_name_is(token, "x"))
				axis = 1;
			else if (effects_name_is(token, "y"))
				axis = 2;
			else if (effects_name_is(token, "z"))
				axis = 3;
			else
				break;
			parserutils_vector_iterate(vector, ctx);
		} else if (!have_angle && effects_angle(c, vector, ctx,
				&angle)) {
			have_angle = true;
		} else if (token->type == CSS_TOKEN_NUMBER) {
			css_fixed v[3];

			if (!effects_number(c, vector, ctx, &v[0]) ||
					!effects_number(c, vector, ctx, &v[1]) ||
					!effects_number(c, vector, ctx, &v[2]))
				break;
			if (v[0] == 0 && v[1] == 0 && v[2] > 0)
				axis = 3;
			else if (v[1] == 0 && v[2] == 0 && v[0] > 0)
				axis = 1;
			else if (v[0] == 0 && v[2] == 0 && v[1] > 0)
				axis = 2;
			else
				axis = 0;
		} else {
			break;
		}
	}
	if (!have_angle || !effects_at_end(vector, ctx)) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	memset(&op, 0, sizeof(op));
	if (axis == 3) {
		op.kind = CSS_TRANSFORM_ROTATE;
		op.x = angle;
	} else if (axis == 1 || axis == 2) {
		op.kind = CSS_TRANSFORM_SCALE;
		op.x = (axis == 2) ? effects_cos(angle) : INTTOFIX(1);
		op.y = (axis == 1) ? effects_cos(angle) : INTTOFIX(1);
	} else {
		op.kind = CSS_TRANSFORM_OTHER;
	}
	error = effects_emit_string(c, result, CSS_PROP_ROTATE,
			TRANSFORM_SET, &op, sizeof(op));
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/* A number or percentage for a filter function, as a number (50% = 0.5);
 * missing (the next token is ')'): def */
static bool effects_filter_amount(css_language *c,
		const parserutils_vector *vector, int32_t *ctx, css_fixed def,
		css_fixed *out)
{
	const css_token *token;
	size_t consumed = 0;
	css_fixed v;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return false;
	if (tokenIsChar(token, ')')) {
		*out = def;
		return true;
	}
	if (token->type != CSS_TOKEN_NUMBER &&
			token->type != CSS_TOKEN_PERCENTAGE)
		return false;
	v = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata) || v < 0)
		return false;
	if (token->type == CSS_TOKEN_PERCENTAGE)
		v = FDIV(v, INTTOFIX(100));
	parserutils_vector_iterate(vector, ctx);
	*out = v;
	return true;
}

/**
 * legacy-Windows port: parse filter: none, or a list of filter functions
 * (url() and drop-shadow() are kept but not applied).
 */
css_error css__parse_filter(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	static const struct {
		const char *name;
		uint8_t kind;
	} fns[] = {
		{ "brightness", CSS_FILTER_OP_BRIGHTNESS },
		{ "contrast", CSS_FILTER_OP_CONTRAST },
		{ "grayscale", CSS_FILTER_OP_GRAYSCALE },
		{ "invert", CSS_FILTER_OP_INVERT },
		{ "opacity", CSS_FILTER_OP_OPACITY },
		{ "saturate", CSS_FILTER_OP_SATURATE },
		{ "sepia", CSS_FILTER_OP_SEPIA }
	};
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_filter_op ops[CSS_FILTER_MAX];
	int count = 0;
	enum flag_value flag_value;
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_FILTER);
	}
	if (token->type == CSS_TOKEN_IDENT && effects_name_is(token, "none")) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result,
				CSS_PROP_FILTER, 0, FILTER_NONE);
	}

	memset(ops, 0, sizeof(ops));
	for (;;) {
		css_filter_op op;
		bool ok = true;
		size_t k;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || tokenIsChar(token, '!'))
			break;
		memset(&op, 0, sizeof(op));
		op.unit = CSS_UNIT_PX;
		if (token->type == CSS_TOKEN_URI) {
			parserutils_vector_iterate(vector, ctx);
			op.kind = CSS_FILTER_OP_OTHER;
			if (count < CSS_FILTER_MAX)
				ops[count++] = op;
			continue;
		}
		if (token->type != CSS_TOKEN_FUNCTION) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		parserutils_vector_iterate(vector, ctx);

		for (k = 0; k < sizeof(fns) / sizeof(fns[0]); k++)
			if (effects_name_is(token, fns[k].name))
				break;
		if (k < sizeof(fns) / sizeof(fns[0])) {
			op.kind = fns[k].kind;
			ok = effects_filter_amount(c, vector, ctx,
					INTTOFIX(1), &op.amount) &&
					effects_close(vector, ctx);
			/* these four stop at 100% */
			if (op.amount > INTTOFIX(1) &&
					(op.kind == CSS_FILTER_OP_GRAYSCALE ||
					op.kind == CSS_FILTER_OP_INVERT ||
					op.kind == CSS_FILTER_OP_OPACITY ||
					op.kind == CSS_FILTER_OP_SEPIA))
				op.amount = INTTOFIX(1);
		} else if (effects_name_is(token, "blur")) {
			op.kind = CSS_FILTER_OP_BLUR;
			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			if (token != NULL && !tokenIsChar(token, ')'))
				ok = effects_length(c, vector, ctx,
						&op.amount, &op.unit) &&
						op.amount >= 0 &&
						op.unit != CSS_UNIT_PCT;
			ok = ok && effects_close(vector, ctx);
		} else if (effects_name_is(token, "hue-rotate")) {
			op.kind = CSS_FILTER_OP_HUE_ROTATE;
			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			if (token != NULL && !tokenIsChar(token, ')'))
				ok = effects_angle(c, vector, ctx, &op.amount);
			ok = ok && effects_close(vector, ctx);
		} else if (effects_name_is(token, "drop-shadow")) {
			op.kind = CSS_FILTER_OP_OTHER;
			effects_skip_function(vector, ctx);
		} else {
			ok = false;
		}
		if (!ok) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		if (count < CSS_FILTER_MAX)
			ops[count++] = op;
	}
	if (count == 0) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	error = effects_emit_string(c, result, CSS_PROP_FILTER,
			FILTER_SET, ops, count * sizeof(css_filter_op));
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

/* "to" side or corner, as an angle in degrees, 0 = to top */
static bool effects_parse_to(const parserutils_vector *vector, int32_t *ctx,
		int *angle)
{
	const css_token *token;
	int h = 0, v = 0;	/* -1 left/top, 1 right/bottom */
	int i;

	for (i = 0; i < 2; i++) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || token->type != CSS_TOKEN_IDENT)
			break;
		if (effects_name_is(token, "left"))
			h = -1;
		else if (effects_name_is(token, "right"))
			h = 1;
		else if (effects_name_is(token, "top"))
			v = -1;
		else if (effects_name_is(token, "bottom"))
			v = 1;
		else
			break;
		parserutils_vector_iterate(vector, ctx);
	}
	if (h == 0 && v == 0)
		return false;

	if (h == 0)
		*angle = (v < 0) ? 0 : 180;
	else if (v == 0)
		*angle = (h < 0) ? 270 : 90;
	else if (v < 0)
		*angle = (h < 0) ? 315 : 45;
	else
		*angle = (h < 0) ? 225 : 135;
	return true;
}

/**
 * Parse the inside of a gradient function, after its name, up to and
 * including the ')'.
 *
 * \param legacy  -webkit- syntax: a bare side names where it starts
 */
static css_error effects_parse_gradient(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_gradient *g, bool legacy)
{
	const css_token *token;
	int angle = 180;
	bool first = true;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	/* The direction, shape or position, before the first comma */
	if (g->kind == CSS_GRADIENT_LINEAR) {
		if (token->type == CSS_TOKEN_DIMENSION ||
				token->type == CSS_TOKEN_NUMBER) {
			css_fixed len;
			uint32_t unit;

			if (css__parse_unit_specifier(c, vector, ctx, UNIT_DEG,
					&len, &unit) == CSS_OK &&
					(unit & UNIT_ANGLE)) {
				if (unit == UNIT_RAD)
					len = FMUL(len, FLTTOFIX(57.29578));
				else if (unit == UNIT_GRAD)
					len = FDIV(FMUL(len, INTTOFIX(9)),
							INTTOFIX(10));
				else if (unit == UNIT_TURN)
					len = FMUL(len, INTTOFIX(360));
				angle = FIXTOINT(len);
				first = false;
			} else if (len != 0) {
				return CSS_INVALID;
			}
		} else if (token->type == CSS_TOKEN_IDENT &&
				effects_name_is(token, "to")) {
			parserutils_vector_iterate(vector, ctx);
			if (!effects_parse_to(vector, ctx, &angle))
				return CSS_INVALID;
			first = false;
		} else if (legacy && token->type == CSS_TOKEN_IDENT) {
			int32_t save = *ctx;

			/* -webkit-linear-gradient(top, ...) starts at the
			 * top: "to bottom" */
			if (effects_parse_to(vector, ctx, &angle)) {
				angle = (angle + 180) % 360;
				first = false;
			} else {
				*ctx = save;
			}
		}
	} else {
		/* Radial: circle or ellipse; the size and position are
		 * read and dropped, so it is centred and fills the box */
		int32_t save = *ctx;
		bool any = false;

		while ((token = parserutils_vector_peek(vector, *ctx)) !=
				NULL && token->type == CSS_TOKEN_IDENT &&
				!tokenIsChar(token, ',')) {
			int32_t before = *ctx;
			uint16_t v;
			uint32_t col;

			if (effects_name_is(token, "circle")) {
				g->shape = CSS_GRADIENT_CIRCLE;
			} else if (!effects_name_is(token, "ellipse") &&
					!effects_name_is(token, "at") &&
					!effects_name_is(token,
						"closest-side") &&
					!effects_name_is(token,
						"closest-corner") &&
					!effects_name_is(token,
						"farthest-side") &&
					!effects_name_is(token,
						"farthest-corner")) {
				/* a colour name begins the stops */
				if (css__parse_colour_specifier(c, vector,
						ctx, &v, &col) == CSS_OK) {
					*ctx = before;
					break;
				}
			}
			any = true;
			effects_skip_to_comma(vector, ctx);
			break;
		}
		if (any)
			first = false;
		else
			*ctx = save;
	}

	if (!first) {
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || !tokenIsChar(token, ','))
			return CSS_INVALID;
	}
	g->angle = (int16_t) (((angle % 360) + 360) % 360);

	/* The colour stops */
	for (;;) {
		css_gradient_stop *stop;
		uint8_t current;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL)
			return CSS_INVALID;

		if (g->count >= CSS_GRADIENT_MAX_STOPS) {
			effects_skip_function(vector, ctx);
			break;
		}
		stop = &g->stops[g->count];
		memset(stop, 0, sizeof(*stop));

		if (effects_parse_colour(c, vector, ctx, &stop->color,
				&current) != CSS_OK)
			return CSS_INVALID;
		if (current)
			stop->color = 0xff000000;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token != NULL && (token->type == CSS_TOKEN_DIMENSION ||
				token->type == CSS_TOKEN_NUMBER ||
				token->type == CSS_TOKEN_PERCENTAGE)) {
			css_fixed len;
			uint32_t unit;

			if (css__parse_unit_specifier(c, vector, ctx, UNIT_PX,
					&len, &unit) != CSS_OK)
				return CSS_INVALID;
			stop->pos = len;
			stop->unit = (uint8_t) css__to_css_unit(unit);
			stop->has_pos = 1;
			/* a second position makes a hard band: dropped */
			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			if (token != NULL && (token->type ==
					CSS_TOKEN_DIMENSION ||
					token->type == CSS_TOKEN_PERCENTAGE))
				parserutils_vector_iterate(vector, ctx);
		}
		g->count++;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL)
			return CSS_INVALID;
		if (tokenIsChar(token, ')'))
			break;
		if (!tokenIsChar(token, ','))
			return CSS_INVALID;
	}

	return (g->count >= 2) ? CSS_OK : CSS_INVALID;
}

/**
 * Parse background-image: none, a url, or a gradient.  The background
 * shorthand comes here too.
 */
css_error css__parse_bg_image(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, enum css_properties_e op)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	css_gradient g;
	bool legacy;
	const char *name;
	size_t nlen;
	css_error error;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE) {
		parserutils_vector_iterate(vector, ctx);
		return css_stylesheet_style_flag_value(result, flag_value, op);
	}

	if (token->type == CSS_TOKEN_IDENT && effects_name_is(token, "none")) {
		parserutils_vector_iterate(vector, ctx);
		return css__stylesheet_style_appendOPV(result, op, 0,
				BACKGROUND_IMAGE_NONE);
	}

	if (token->type == CSS_TOKEN_URI) {
		lwc_string *uri = NULL;
		uint32_t index;

		parserutils_vector_iterate(vector, ctx);
		error = c->sheet->resolve(c->sheet->resolve_pw,
				c->sheet->url, token->idata, &uri);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}
		error = css__stylesheet_string_add(c->sheet, uri, &index);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}
		error = css__stylesheet_style_appendOPV(result, op, 0,
				BACKGROUND_IMAGE_URI);
		if (error == CSS_OK)
			error = css__stylesheet_style_append(result, index);
		return error;
	}

	if (token->type != CSS_TOKEN_FUNCTION)
		return CSS_INVALID;

	memset(&g, 0, sizeof(g));
	name = lwc_string_data(token->idata);
	nlen = lwc_string_length(token->idata);
	legacy = false;
	if (nlen > 8 && strncasecmp(name, "-webkit-", 8) == 0) {
		name += 8;
		nlen -= 8;
		legacy = true;
	} else if (nlen > 5 && strncasecmp(name, "-moz-", 5) == 0) {
		name += 5;
		nlen -= 5;
		legacy = true;
	}
	if (nlen > 10 && strncasecmp(name, "repeating-", 10) == 0) {
		name += 10;
		nlen -= 10;
		g.repeating = 1;
	}
	if (nlen == 15 && strncasecmp(name, "linear-gradient", 15) == 0)
		g.kind = CSS_GRADIENT_LINEAR;
	else if (nlen == 15 && strncasecmp(name, "radial-gradient", 15) == 0)
		g.kind = CSS_GRADIENT_RADIAL;
	else
		return CSS_INVALID;

	parserutils_vector_iterate(vector, ctx);
	if (effects_parse_gradient(c, vector, ctx, &g, legacy) != CSS_OK) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	/* Only what is used of the stops is kept */
	error = effects_emit_string(c, result, op, BACKGROUND_IMAGE_GRADIENT,
			&g, sizeof(g) - sizeof(g.stops) +
			g.count * sizeof(css_gradient_stop));
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}
