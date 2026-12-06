/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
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

#include "stylesheet.h"
#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"
#include "utils/parserutilserror.h"


/**
 * Parse list-style-type value
 *
 * \param c	 Parsing context
 * \param ident	 Identifier to consider
 * \param value	 Pointer to location to receive value
 * \return CSS_OK on success,
 *	   CSS_INVALID if the input is not valid
 */
css_error css__parse_list_style_type_value(css_language *c, const css_token *ident,
		uint16_t *value)
{
	/* IDENT (disc, circle, square, decimal, decimal-leading-zero,
	 *	  lower-roman, upper-roman, lower-greek, lower-latin,
	 *	  upper-latin, armenian, georgian, lower-alpha, upper-alpha,
	 *	  none)
	 */
	#define MAP_ENTRIES 52
	bool match;
	int midx;
	const struct {
		int stringid;
		int value;
	} mapping[MAP_ENTRIES] = {
		{ DISC, LIST_STYLE_TYPE_DISC },
		{ CIRCLE, LIST_STYLE_TYPE_CIRCLE },
		{ SQUARE, LIST_STYLE_TYPE_SQUARE },
		{ DECIMAL, LIST_STYLE_TYPE_DECIMAL },
		{ DECIMAL_LEADING_ZERO, LIST_STYLE_TYPE_DECIMAL_LEADING_ZERO },
		{ LOWER_ROMAN, LIST_STYLE_TYPE_LOWER_ROMAN },
		{ UPPER_ROMAN, LIST_STYLE_TYPE_UPPER_ROMAN },
		{ LOWER_GREEK, LIST_STYLE_TYPE_LOWER_GREEK },
		{ LOWER_LATIN, LIST_STYLE_TYPE_LOWER_LATIN },
		{ UPPER_LATIN, LIST_STYLE_TYPE_UPPER_LATIN },
		{ ARMENIAN, LIST_STYLE_TYPE_ARMENIAN },
		{ GEORGIAN, LIST_STYLE_TYPE_GEORGIAN },
		{ LOWER_ALPHA, LIST_STYLE_TYPE_LOWER_ALPHA },
		{ UPPER_ALPHA, LIST_STYLE_TYPE_UPPER_ALPHA },
		{ NONE, LIST_STYLE_TYPE_NONE },
		{ BINARY, LIST_STYLE_TYPE_BINARY },
		{ OCTAL, LIST_STYLE_TYPE_OCTAL},
		{ LOWER_HEXADECIMAL, LIST_STYLE_TYPE_LOWER_HEXADECIMAL },
		{ UPPER_HEXADECIMAL, LIST_STYLE_TYPE_UPPER_HEXADECIMAL },
		{ ARABIC_INDIC, LIST_STYLE_TYPE_ARABIC_INDIC },
		{ LOWER_ARMENIAN, LIST_STYLE_TYPE_LOWER_ARMENIAN },
		{ UPPER_ARMENIAN, LIST_STYLE_TYPE_UPPER_ARMENIAN },
		{ BENGALI, LIST_STYLE_TYPE_BENGALI },
		{ CAMBODIAN, LIST_STYLE_TYPE_CAMBODIAN },
		{ KHMER, LIST_STYLE_TYPE_KHMER },
		{ CJK_DECIMAL, LIST_STYLE_TYPE_CJK_DECIMAL },
		{ DEVANAGARI, LIST_STYLE_TYPE_DEVANAGARI },
		{ GUJARATI, LIST_STYLE_TYPE_GUJARATI },
		{ GURMUKHI, LIST_STYLE_TYPE_GURMUKHI },
		{ HEBREW, LIST_STYLE_TYPE_HEBREW },
		{ KANNADA, LIST_STYLE_TYPE_KANNADA },
		{ LAO, LIST_STYLE_TYPE_LAO },
		{ MALAYALAM, LIST_STYLE_TYPE_MALAYALAM },
		{ MONGOLIAN, LIST_STYLE_TYPE_MONGOLIAN },
		{ MYANMAR, LIST_STYLE_TYPE_MYANMAR },
		{ ORIYA, LIST_STYLE_TYPE_ORIYA },
		{ PERSIAN, LIST_STYLE_TYPE_PERSIAN },
		{ TAMIL, LIST_STYLE_TYPE_TAMIL },
		{ TELUGU, LIST_STYLE_TYPE_TELUGU },
		{ THAI, LIST_STYLE_TYPE_THAI },
		{ TIBETAN, LIST_STYLE_TYPE_TIBETAN },
		{ CJK_EARTHLY_BRANCH, LIST_STYLE_TYPE_CJK_EARTHLY_BRANCH },
		{ CJK_HEAVENLY_STEM, LIST_STYLE_TYPE_CJK_HEAVENLY_STEM },
		{ HIAGANA, LIST_STYLE_TYPE_HIAGANA },
		{ HIAGANA_IROHA, LIST_STYLE_TYPE_HIAGANA_IROHA },
		{ KATAKANA, LIST_STYLE_TYPE_KATAKANA },
		{ KATAKANA_IROHA, LIST_STYLE_TYPE_KATAKANA_IROHA },
		{ JAPANESE_INFORMAL, LIST_STYLE_TYPE_JAPANESE_INFORMAL },
		{ JAPANESE_FORMAL, LIST_STYLE_TYPE_JAPANESE_FORMAL },
		{ KOREAN_HANGUL_FORMAL, LIST_STYLE_TYPE_KOREAN_HANGUL_FORMAL },
		{ KOREAN_HANJA_INFORMAL, LIST_STYLE_TYPE_KOREAN_HANJA_INFORMAL },
		{ KOREAN_HANJA_FORMAL, LIST_STYLE_TYPE_KOREAN_HANJA_FORMAL }
	};

	for (midx = 0; midx < MAP_ENTRIES; midx++) {
		if ((lwc_string_caseless_isequal(
				ident->idata,
				c->strings[mapping[midx].stringid],
				&match) == lwc_error_ok && match)) {
			*value = mapping[midx].value;
			return CSS_OK;
		}
	}

	return CSS_INVALID;
}



/**
 * Parse border-{top,right,bottom,left} shorthand
 *
 * \param c	  Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx	  Pointer to vector iteration context
 * \param side	  The side we're parsing for
 * \param result  Pointer to location to receive resulting style
 * \return CSS_OK on success,
 *	   CSS_NOMEM on memory exhaustion,
 *	   CSS_INVALID if the input is not valid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *		   If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__parse_border_side(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, enum border_side_e side)
{
	int32_t orig_ctx = *ctx;
	int prev_ctx;
	const css_token *token;
	css_error error = CSS_OK;
	bool color = true;
	bool style = true;
	bool width = true;
	css_style *color_style;
	css_style *style_style;
	css_style *width_style;

	/* Firstly, handle inherit */
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	if (is_css_inherit(c, token)) {
		error = css_stylesheet_style_inherit(result, CSS_PROP_BORDER_TOP_COLOR + side);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_inherit(result, CSS_PROP_BORDER_TOP_STYLE + side);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_inherit(result, CSS_PROP_BORDER_TOP_WIDTH + side);
		if (error == CSS_OK)
			parserutils_vector_iterate(vector, ctx);

		return error;
	}

	/* allocate styles */
	error = css__stylesheet_style_create(c->sheet, &color_style);
	if (error != CSS_OK)
		return error;

	error = css__stylesheet_style_create(c->sheet, &style_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(color_style);
		return error;
	}

	error = css__stylesheet_style_create(c->sheet, &width_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(color_style);
		css__stylesheet_style_destroy(style_style);
		return error;
	}

	/* Attempt to parse the various longhand properties */
	do {
		prev_ctx = *ctx;
		error = CSS_OK;

		/* Ensure that we're not about to parse another inherit */
		token = parserutils_vector_peek(vector, *ctx);
		if (token != NULL && is_css_inherit(c, token)) {
			error = CSS_INVALID;
			goto css__parse_border_side_cleanup;
		}

		/* Try each property parser in turn, but only if we
		 * haven't already got a value for this property.
		 */
		if ((color) &&
		    (error = css__parse_border_side_color(c, vector, ctx,
			     color_style, CSS_PROP_BORDER_TOP_COLOR + side)) == CSS_OK) {
			color = false;
		} else if ((style) &&
			   (error = css__parse_border_side_style(c, vector, ctx,
				    style_style, CSS_PROP_BORDER_TOP_STYLE + side)) == CSS_OK) {
			style = false;
		} else if ((width) &&
			   (error = css__parse_border_side_width(c, vector, ctx,
				    width_style, CSS_PROP_BORDER_TOP_WIDTH + side)) == CSS_OK) {
			width = false;
		}

		if (error == CSS_OK) {
			consumeWhitespace(vector, ctx);

			token = parserutils_vector_peek(vector, *ctx);
		} else {
			/* Forcibly cause loop to exit */
			token = NULL;
		}
	} while (*ctx != prev_ctx && token != NULL);

	if (style) {
		error = css__stylesheet_style_appendOPV(style_style,
				CSS_PROP_BORDER_TOP_STYLE + side, 0,
				BORDER_STYLE_NONE);
		if (error != CSS_OK)
			goto css__parse_border_side_cleanup;
	}

	if (width) {
		error = css__stylesheet_style_appendOPV(width_style,
				CSS_PROP_BORDER_TOP_WIDTH + side, 0,
				BORDER_WIDTH_MEDIUM);
		if (error != CSS_OK)
			goto css__parse_border_side_cleanup;
	}

	if (color) {
		error = css__stylesheet_style_appendOPV(color_style,
				CSS_PROP_BORDER_TOP_COLOR + side, 0,
				BORDER_COLOR_CURRENT_COLOR);
		if (error != CSS_OK)
			goto css__parse_border_side_cleanup;
	}

	error = css__stylesheet_merge_style(result, color_style);
	if (error != CSS_OK)
		goto css__parse_border_side_cleanup;

	error = css__stylesheet_merge_style(result, style_style);
	if (error != CSS_OK)
		goto css__parse_border_side_cleanup;

	error = css__stylesheet_merge_style(result, width_style);

css__parse_border_side_cleanup:
	css__stylesheet_style_destroy(color_style);
	css__stylesheet_style_destroy(style_style);
	css__stylesheet_style_destroy(width_style);

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

/**
 * Convert Hue Saturation Lightness value to RGB.
 *
 * \param[in]  hue Hue in degrees 0..360
 * \param[in]  sat Saturation value in percent 0..100
 * \param[in]  lit Lightness value in percent 0..100
 * \param[out] r   red component (0..25500)
 * \param[out] g   green component (0..25500)
 * \param[out] b   blue component (0..25500)
 */
static void HSL_to_RGB_fixed(
		css_fixed hue, css_fixed sat, css_fixed lit,
		css_fixed *r, css_fixed *g, css_fixed *b)
{
	css_fixed min_rgb, max_rgb, chroma;
	css_fixed relative_hue, scaled_hue, mid1, mid2;
	int sextant;

#define ORGB(R, G, B) \
	*r = FMUL((R), F_255); \
	*g = FMUL((G), F_255); \
	*b = FMUL((B), F_255)

	/* If saturation is zero there is no hue and r = g = b = lit */
	if (sat == INTTOFIX(0)) {
		ORGB(lit, lit, lit);
		return;
	}

	/* Compute max(r,g,b) */
	if (lit <= INTTOFIX(50)) {
		max_rgb = FDIV(FMUL(lit, FADD(sat, F_100)), F_100);
	} else {
		max_rgb = FDIV(FSUB(FMUL(FADD(lit, sat), F_100), FMUL(lit, sat)), F_100);
	}

	/* Compute min(r,g,b) */
	min_rgb = FSUB(FMUL(lit, INTTOFIX(2)), max_rgb);

	/* We know that the value of at least one of the components is
	 * max(r,g,b) and that the value of at least one of the other
	 * components is min(r,g,b).
	 *
	 * We can determine which components have these values by
	 * considering which the sextant of the hexcone the hue lies
	 * in:
	 *
	 * Sextant:	max(r,g,b):	min(r,g,b):
	 *
	 * 0		r		b
	 * 1		g		b
	 * 2		g		r
	 * 3		b		r
	 * 4		b		g
	 * 5		r		g
	 *
	 * Thus, we need only compute the value of the third component
	 */

	/* Chroma is the difference between min and max */
	chroma = FSUB(max_rgb, min_rgb);

	/* Compute which sextant the hue lies in (truncates result) */
	hue = FDIV(FMUL(hue, INTTOFIX(6)), F_360);
	sextant = FIXTOINT(hue);

	/* Compute offset of hue from start of sextant */
	relative_hue = FSUB(hue, INTTOFIX(sextant));

	/* Scale offset by chroma */
	scaled_hue = FMUL(relative_hue, chroma);

	/* Compute potential values of the third colour component */
	mid1 = FADD(min_rgb, scaled_hue);
	mid2 = FSUB(max_rgb, scaled_hue);

	/* Populate result */
	switch (sextant) {
	case 0: ORGB(max_rgb,   mid1,      min_rgb); break;
	case 1: ORGB(mid2,      max_rgb,   min_rgb); break;
	case 2: ORGB(min_rgb,   max_rgb,   mid1); break;
	case 3: ORGB(min_rgb,   mid2,      max_rgb); break;
	case 4: ORGB(mid1,      min_rgb,   max_rgb); break;
	case 5: ORGB(max_rgb,   min_rgb,   mid2); break;
	}

#undef ORGB
}

/**
 * Convert Hue Saturation Lightness value to RGB.
 *
 * \param hue Hue in degrees 0..360
 * \param sat Saturation value in percent 0..100
 * \param lit Lightness value in percent 0..100
 * \param r red component
 * \param g green component
 * \param b blue component
 */
static void HSL_to_RGB(
		css_fixed hue, css_fixed sat, css_fixed lit,
		uint8_t *r, uint8_t *g, uint8_t *b)
{
	css_fixed rf, gf, bf;

	HSL_to_RGB_fixed(hue, sat, lit, &rf, &gf, &bf);

	/* rounded, as browsers do (hsl(0, 100%, 25%) is 128, not 127) */
	*r = FIXTOINT(FDIV(rf, F_100) + F_0_5);
	*g = FIXTOINT(FDIV(gf, F_100) + F_0_5);
	*b = FIXTOINT(FDIV(bf, F_100) + F_0_5);
	if (FDIV(rf, F_100) + F_0_5 >= INTTOFIX(256)) *r = 255;
	if (FDIV(gf, F_100) + F_0_5 >= INTTOFIX(256)) *g = 255;
	if (FDIV(bf, F_100) + F_0_5 >= INTTOFIX(256)) *b = 255;
}

/**
 * Convert Hue Saturation Lightness value to RGB.
 *
 * \param hue   Hue in degrees 0..360
 * \param white Whiteness value in percent 0..100
 * \param black Blackness value in percent 0..100
 * \param r     red component
 * \param g     green component
 * \param b     blue component
 */
static void HWB_to_RGB(
		css_fixed hue, css_fixed white, css_fixed black,
		uint8_t *r, uint8_t *g, uint8_t *b)
{
	if (FADD(white, black) >= F_100) {
		css_fixed grey = (FDIV(FMUL(white, F_255), FADD(white, black)));
		uint8_t grey_int = FIXTOINT(grey);

		*r = grey_int;
		*g = grey_int;
		*b = grey_int;
	} else {
		css_fixed rf, gf, bf; /* 0..25500 */
		css_fixed val = FSUB(F_100, FADD(white, black)); /* 0..100 */

		HSL_to_RGB_fixed(hue, INTTOFIX(100), INTTOFIX(50),
				&rf, &gf, &bf);

		*r = FIXTOINT(FDIV(FADD(FMUL(FDIV(rf, F_100), val), FMUL(white, F_255)), F_100));
		*g = FIXTOINT(FDIV(FADD(FMUL(FDIV(gf, F_100), val), FMUL(white, F_255)), F_100));
		*b = FIXTOINT(FDIV(FADD(FMUL(FDIV(bf, F_100), val), FMUL(white, F_255)), F_100));
	}
}

/**
 * Parse a RGB(A) colour specifier
 *
 * It's up to the caller to reset the ctx if this fails.
 *
 * \param c       Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return true on success, false on error.
 */
static bool parse_rgb(
		css_language *c,
		const parserutils_vector *vector,
		int32_t *ctx,
		uint32_t *result)
{
	int i;
	const css_token *token;
	css_token_type valid = CSS_TOKEN_NUMBER;
	uint8_t r = 0, g = 0, b = 0, a = 0xff;
	uint8_t *components[4];
	bool legacy = false;
	bool had_none = false;

	/* C89: addresses of locals are not constant initializers */
	components[0] = &r;
	components[1] = &g;
	components[2] = &b;
	components[3] = &a;

	for (i = 0; i < 4; i++) {
		uint8_t *component;
		css_fixed num;
		size_t consumed = 0;
		int32_t intval;
		bool int_only;
		bool match;

		component = components[i];

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			return false;
		} else if (!legacy && token->type == CSS_TOKEN_IDENT &&
			   lwc_string_caseless_isequal(
				token->idata, c->strings[NONE],
				&match) == lwc_error_ok && match) {
			had_none = true;
		} else {
			if (token->type != CSS_TOKEN_NUMBER &&
			    token->type != CSS_TOKEN_PERCENTAGE) {
				return false;
			}

			if (i == 0) {
				valid = token->type;
			} else if (legacy && i < 3 && token->type != valid) {
				return false;
			} else {
				valid = token->type;
			}

			/* The alpha channel may be a float */
			if (i < 3) {
				int_only = (valid == CSS_TOKEN_NUMBER);
			} else {
				int_only = false;
			}

			num = css__number_from_lwc_string(token->idata,
					int_only, &consumed);
			if (consumed != lwc_string_length(token->idata)) {
				return false;
			}

			if (valid == CSS_TOKEN_NUMBER) {
				if (i == 3) {
					/* alpha channel */
					intval = FIXTOINT(FMUL(num, F_255) + F_0_5);
				} else {
					/* colour channels */
					intval = FIXTOINT(num);
				}
			} else {
				intval = FIXTOINT(
					FDIV(FMUL(num, F_255), F_100) + F_0_5);
			}

			if (intval > 255) {
				*component = 255;
			} else if (intval < 0) {
				*component = 0;
			} else {
				*component = intval;
			}
		}

		parserutils_vector_iterate(vector, ctx);

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			return false;
		}

		if (i == 0 && tokenIsChar(token, ',') && !had_none) {
			legacy = true;
		}

		if (i >= 2 && tokenIsChar(token, ')')) {
			parserutils_vector_iterate(vector, ctx);
			break;

		} else if (legacy) {
			if (!tokenIsChar(token, ',')) {
				return false;
			}
			parserutils_vector_iterate(vector, ctx);

		} else if (i == 2) {
			if (!tokenIsChar(token, '/')) {
				return false;
			}
			parserutils_vector_iterate(vector, ctx);
		}
	}

	*result = ((unsigned)a << 24) | (r << 16) | (g << 8) | b;

	return true;
}

/**
 * Parse a HSL(A) colour specifier (hue, saturation, lightness)
 *
 * It's up to the caller to reset the ctx if this fails.
 *
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return true on success, false on error.
 */
static bool parse_hsl(
		const parserutils_vector *vector,
		int32_t *ctx,
		uint32_t *result)
{
	const css_token *token;
	size_t consumed = 0;
	css_fixed hue, sat, lit;
	int32_t alpha = 255;
	bool legacy = false;
	css_error error;
	uint8_t r = 0, g = 0, b = 0, a = 0xff;

	/* hue is a number without a unit representing an
	 * angle (0-360) degrees, or it can be an angle dimension.
	 */
	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if ((token == NULL) ||
			(token->type != CSS_TOKEN_NUMBER &&
			 token->type != CSS_TOKEN_DIMENSION)) {
		return false;
	}

	hue = css__number_from_lwc_string(token->idata, false, &consumed);

	switch (token->type) {
	case CSS_TOKEN_NUMBER:
		if (consumed != lwc_string_length(token->idata)) {
			return false; /* failed to consume the whole string as a number */
		}
		break;
	case CSS_TOKEN_DIMENSION: {
		size_t len = lwc_string_length(token->idata);
		const char *data = lwc_string_data(token->idata);
		uint32_t unit = UNIT_DEG;

		error = css__parse_unit_keyword(
				data + consumed,
				len - consumed,
				&unit);
		if (error != CSS_OK) {
			return false;
		}

		switch (unit) {
		case UNIT_DEG:
			break;
		case UNIT_RAD:
			hue = FDIV(FMUL(hue, F_180), F_PI);
			break;
		case UNIT_GRAD:
			hue = FMUL(hue, FLTTOFIX(0.9));
			break;
		case UNIT_TURN:
			hue = FMUL(hue, F_360);
			break;
		default:
			return false;
		}
	}
		break;
	default:
		return false; /* unexpected token type */
	}

	/* Normalise hue to the range [0, 360) */
	while (hue < 0)
		hue += F_360;
	while (hue >= F_360)
		hue -= F_360;

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		return false;
	}

	if (tokenIsChar(token, ',')) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		legacy = true;
	}

	/* saturation */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return false;

	if ((token->type != CSS_TOKEN_PERCENTAGE) &&
	    (token->type != CSS_TOKEN_NUMBER || legacy)) {
		return false;
	}

	sat = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata)) {
		/* failed to consume the whole string as a number */
		return false;
	}

	/* Normalise saturation to the range [0, 100] */
	if (sat < INTTOFIX(0))
		sat = INTTOFIX(0);
	else if (sat > INTTOFIX(100))
		sat = INTTOFIX(100);

	consumeWhitespace(vector, ctx);

	if (legacy) {
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || !tokenIsChar(token, ',')) {
			return false;
		}

		consumeWhitespace(vector, ctx);
	}

	/* lightness */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return false;

	if ((token->type != CSS_TOKEN_PERCENTAGE) &&
	    (token->type != CSS_TOKEN_NUMBER || legacy)) {
		return false;
	}

	lit = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata)) {
		/* failed to consume the whole string as a number */
		return false;
	}

	/* Normalise lightness to the range [0, 100] */
	if (lit < INTTOFIX(0))
		lit = INTTOFIX(0);
	else if (lit > INTTOFIX(100))
		lit = INTTOFIX(100);

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);

	if (( legacy && tokenIsChar(token, ',')) ||
	    (!legacy && tokenIsChar(token, '/'))) {
		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
		if ((token == NULL) ||
				(token->type != CSS_TOKEN_NUMBER &&
				 token->type != CSS_TOKEN_PERCENTAGE)) {
			return false;
		}

		alpha = css__number_from_lwc_string(token->idata, false, &consumed);
		if (consumed != lwc_string_length(token->idata)) {
			/* failed to consume the whole string as a number */
			return false;
		}

		if (token->type == CSS_TOKEN_NUMBER) {
			alpha = FIXTOINT(FMUL(alpha, F_255) + F_0_5);
		} else {
			alpha = FIXTOINT(FDIV(FMUL(alpha, F_255), F_100) + F_0_5);
		}

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
	}

	if (!tokenIsChar(token, ')'))
		return false;

	/* have a valid HSV entry, convert to RGB */
	HSL_to_RGB(hue, sat, lit, &r, &g, &b);

	/* apply alpha */
	if (alpha > 255) {
		a = 255;
	} else if (alpha < 0) {
		a = 0;
	} else {
		a = alpha;
	}

	*result = ((unsigned)a << 24) | (r << 16) | (g << 8) | b;
	return true;
}

/**
 * Parse a HWB colour specifier (hue, whiteness, blackness)
 *
 * It's up to the caller to reset the ctx if this fails.
 *
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return true on success, false on error.
 */
static bool parse_hwb(
		const parserutils_vector *vector,
		int32_t *ctx,
		uint32_t *result)
{
	const css_token *token;
	size_t consumed = 0;
	css_fixed hue, white, black;
	int32_t alpha = 255;
	css_error error;
	uint8_t r = 0, g = 0, b = 0, a = 0xff;

	/* hue is a number without a unit representing an
	 * angle (0-360) degrees, or it can be an angle dimension.
	 */
	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if ((token == NULL) ||
			(token->type != CSS_TOKEN_NUMBER &&
			 token->type != CSS_TOKEN_DIMENSION)) {
		return false;
	}

	hue = css__number_from_lwc_string(token->idata, false, &consumed);

	switch (token->type) {
	case CSS_TOKEN_NUMBER:
		if (consumed != lwc_string_length(token->idata)) {
			return false; /* failed to consume the whole string as a number */
		}
		break;
	case CSS_TOKEN_DIMENSION: {
		size_t len = lwc_string_length(token->idata);
		const char *data = lwc_string_data(token->idata);
		uint32_t unit = UNIT_DEG;

		error = css__parse_unit_keyword(
				data + consumed,
				len - consumed,
				&unit);
		if (error != CSS_OK) {
			return false;
		}

		switch (unit) {
		case UNIT_DEG:
			break;
		case UNIT_RAD:
			hue = FDIV(FMUL(hue, F_180), F_PI);
			break;
		case UNIT_GRAD:
			hue = FMUL(hue, FLTTOFIX(0.9));
			break;
		case UNIT_TURN:
			hue = FMUL(hue, F_360);
			break;
		default:
			return false;
		}
	}
		break;
	default:
		return false; /* unexpected token type */
	}

	/* Normalise hue to the range [0, 360) */
	while (hue < 0)
		hue += F_360;
	while (hue >= F_360)
		hue -= F_360;

	consumeWhitespace(vector, ctx);

	/* whiteness */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return false;

	if ((token->type != CSS_TOKEN_PERCENTAGE) &&
	    (token->type != CSS_TOKEN_NUMBER)) {
		return false;
	}

	white = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata)) {
		/* failed to consume the whole string as a number */
		return false;
	}

	/* Normalise whiteness to the range [0, 100] */
	if (white < INTTOFIX(0))
		white = INTTOFIX(0);
	else if (white > INTTOFIX(100))
		white = INTTOFIX(100);

	consumeWhitespace(vector, ctx);

	/* blackness */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return false;

	if ((token->type != CSS_TOKEN_PERCENTAGE) &&
	    (token->type != CSS_TOKEN_NUMBER)) {
		return false;
	}

	black = css__number_from_lwc_string(token->idata, false, &consumed);
	if (consumed != lwc_string_length(token->idata)) {
		/* failed to consume the whole string as a number */
		return false;
	}

	/* Normalise blackness to the range [0, 100] */
	if (black < INTTOFIX(0))
		black = INTTOFIX(0);
	else if (black > INTTOFIX(100))
		black = INTTOFIX(100);

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);

	if (tokenIsChar(token, '/')) {
		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
		if ((token == NULL) ||
				(token->type != CSS_TOKEN_NUMBER &&
				 token->type != CSS_TOKEN_PERCENTAGE)) {
			return false;
		}

		alpha = css__number_from_lwc_string(token->idata, false, &consumed);
		if (consumed != lwc_string_length(token->idata)) {
			/* failed to consume the whole string as a number */
			return false;
		}

		if (token->type == CSS_TOKEN_NUMBER) {
			alpha = FIXTOINT(FMUL(alpha, F_255) + F_0_5);
		} else {
			alpha = FIXTOINT(FDIV(FMUL(alpha, F_255), F_100) + F_0_5);
		}

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_iterate(vector, ctx);
	}

	if (!tokenIsChar(token, ')'))
		return false;

	/* have a valid HSV entry, convert to RGB */
	HWB_to_RGB(hue, white, black, &r, &g, &b);

	/* apply alpha */
	if (alpha > 255) {
		a = 255;
	} else if (alpha < 0) {
		a = 0;
	} else {
		a = alpha;
	}

	*result = ((unsigned)a << 24) | (r << 16) | (g << 8) | b;
	return true;
}

static uint8_t lab_linear_to_srgb8(double linear);
static uint32_t lab_to_rgb(int ok, double L, double a, double b);

/* legacy-Windows port: color(), color-mix() and light-dark() (css-color-4
 * and 5), worked out once at parse time in double precision. */

/* A NUMBER or PERCENTAGE token's value; *pct set for a percentage */
static bool col_number(const css_token *t, double *out, int *pct)
{
	size_t consumed = 0;
	css_fixed num;

	if (t == NULL || (t->type != CSS_TOKEN_NUMBER &&
			t->type != CSS_TOKEN_PERCENTAGE))
		return false;
	num = css__number_from_lwc_string(t->idata, false, &consumed);
	if (consumed != lwc_string_length(t->idata))
		return false;
	*out = (double) num / (double) (1 << CSS_RADIX_POINT);
	*pct = (t->type == CSS_TOKEN_PERCENTAGE);
	return true;
}

static bool col_is_ident(const css_token *t, const char *name)
{
	size_t len = strlen(name);

	return t != NULL && t->type == CSS_TOKEN_IDENT &&
			lwc_string_length(t->idata) == len &&
			strncasecmp(lwc_string_data(t->idata), name, len) == 0;
}

static double col_srgb_to_linear(double v)
{
	double a = v < 0.0 ? -v : v;
	double r = (a <= 0.04045) ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4);

	return v < 0.0 ? -r : r;
}

static uint32_t col_pack_linear(double r, double g, double b, double alpha)
{
	if (alpha < 0.0)
		alpha = 0.0;
	if (alpha > 1.0)
		alpha = 1.0;
	return ((uint32_t) (alpha * 255.0 + 0.5) << 24) |
			((uint32_t) lab_linear_to_srgb8(r) << 16) |
			((uint32_t) lab_linear_to_srgb8(g) << 8) |
			lab_linear_to_srgb8(b);
}

static void col_mat(const double m[9], double *r, double *g, double *b)
{
	double x = *r, y = *g, z = *b;

	*r = m[0] * x + m[1] * y + m[2] * z;
	*g = m[3] * x + m[4] * y + m[5] * z;
	*b = m[6] * x + m[7] * y + m[8] * z;
}

/* color( space c1 c2 c3 [ / alpha ]? ) */
static bool parse_color_fn(const parserutils_vector *vector, int32_t *ctx,
		uint32_t *result)
{
	static const double p3[9] = { 1.2249401, -0.2249404, 0.0,
		-0.0420569, 1.0420571, 0.0, -0.0196376, -0.0786361, 1.0982735 };
	static const double r2020[9] = { 1.6604910, -0.5876411, -0.0728499,
		-0.1245505, 1.1328999, -0.0083494,
		-0.0181508, -0.1005789, 1.1187297 };
	static const double a98[9] = { 1.3982832, -0.3982831, 0.0,
		0.0, 1.0, 0.0, 0.0, -0.0429383, 1.0429383 };
	static const double xyz65[9] = { 3.2404542, -1.5371385, -0.4985314,
		-0.9692660, 1.8760108, 0.0415560,
		0.0556434, -0.2040259, 1.0572252 };
	static const double d50to65[9] = { 0.956456, -0.022641, 0.045987,
		-0.027050, 1.0, 0.029864, 0.003920, -0.015690, 1.096894 };
	static const char *const spaces[] = { "srgb", "srgb-linear",
		"display-p3", "rec2020", "a98-rgb", "prophoto-rgb", "xyz",
		"xyz-d65", "xyz-d50", NULL };
	const css_token *t;
	double v[3], alpha = 1.0;
	int i, pct, space;

	consumeWhitespace(vector, ctx);
	t = parserutils_vector_iterate(vector, ctx);
	for (space = 0; spaces[space] != NULL; space++) {
		if (col_is_ident(t, spaces[space]))
			break;
	}
	if (spaces[space] == NULL)
		return false;

	for (i = 0; i < 3; i++) {
		consumeWhitespace(vector, ctx);
		t = parserutils_vector_iterate(vector, ctx);
		if (col_is_ident(t, "none")) {
			v[i] = 0.0;
			continue;
		}
		if (!col_number(t, &v[i], &pct))
			return false;
		if (pct)
			v[i] /= 100.0;
	}
	consumeWhitespace(vector, ctx);
	t = parserutils_vector_iterate(vector, ctx);
	if (t != NULL && tokenIsChar(t, '/')) {
		consumeWhitespace(vector, ctx);
		t = parserutils_vector_iterate(vector, ctx);
		if (col_is_ident(t, "none")) {
			alpha = 0.0;
		} else {
			if (!col_number(t, &alpha, &pct))
				return false;
			if (pct)
				alpha /= 100.0;
		}
		consumeWhitespace(vector, ctx);
		t = parserutils_vector_iterate(vector, ctx);
	}
	if (t == NULL || !tokenIsChar(t, ')'))
		return false;

	switch (space) {
	case 0: case 5: /* srgb; prophoto-rgb taken as sRGB (rare) */
		for (i = 0; i < 3; i++)
			v[i] = col_srgb_to_linear(v[i]);
		break;
	case 1:
		break;
	case 2:
		for (i = 0; i < 3; i++)
			v[i] = col_srgb_to_linear(v[i]);
		col_mat(p3, &v[0], &v[1], &v[2]);
		break;
	case 3:
		for (i = 0; i < 3; i++)
			v[i] = (v[i] < 0.08124) ? v[i] / 4.5 :
					pow((v[i] + 0.0993) / 1.0993, 1.0 / 0.45);
		col_mat(r2020, &v[0], &v[1], &v[2]);
		break;
	case 4:
		for (i = 0; i < 3; i++)
			v[i] = (v[i] < 0.0) ? -pow(-v[i], 563.0 / 256.0) :
					pow(v[i], 563.0 / 256.0);
		col_mat(a98, &v[0], &v[1], &v[2]);
		break;
	case 8:
		col_mat(d50to65, &v[0], &v[1], &v[2]);
		col_mat(xyz65, &v[0], &v[1], &v[2]);
		break;
	default: /* xyz, xyz-d65 */
		col_mat(xyz65, &v[0], &v[1], &v[2]);
		break;
	}

	*result = col_pack_linear(v[0], v[1], v[2], alpha);
	return true;
}

/* AARRGGBB to linear sRGB components, or to OK Lab; out[3] is alpha */
static void col_unpack(uint32_t c, int oklab, double out[4])
{
	double r = col_srgb_to_linear(((c >> 16) & 0xff) / 255.0);
	double g = col_srgb_to_linear(((c >> 8) & 0xff) / 255.0);
	double b = col_srgb_to_linear((c & 0xff) / 255.0);

	out[3] = ((c >> 24) & 0xff) / 255.0;
	if (oklab) {
		double l = 0.4122214708 * r + 0.5363325363 * g +
				0.0514459929 * b;
		double m = 0.2119034982 * r + 0.6806995451 * g +
				0.1073969566 * b;
		double s = 0.0883024619 * r + 0.2817188376 * g +
				0.6299787005 * b;

		l = l < 0.0 ? -pow(-l, 1.0 / 3.0) : pow(l, 1.0 / 3.0);
		m = m < 0.0 ? -pow(-m, 1.0 / 3.0) : pow(m, 1.0 / 3.0);
		s = s < 0.0 ? -pow(-s, 1.0 / 3.0) : pow(s, 1.0 / 3.0);
		out[0] = 0.2104542553 * l + 0.7936177850 * m -
				0.0040720468 * s;
		out[1] = 1.9779984951 * l - 2.4285922050 * m +
				0.4505937099 * s;
		out[2] = 0.0259040371 * l + 0.7827717662 * m -
				0.8086757660 * s;
	} else {
		out[0] = r;
		out[1] = g;
		out[2] = b;
	}
}

/* One "<color> && <percentage>?" of color-mix(); *p < 0 if no percentage */
static bool col_mix_item(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, uint32_t *colour, double *p)
{
	const css_token *t;
	uint16_t value;
	int pct;

	*p = -1.0;
	consumeWhitespace(vector, ctx);
	t = parserutils_vector_peek(vector, *ctx);
	if (t != NULL && t->type == CSS_TOKEN_PERCENTAGE) {
		parserutils_vector_iterate(vector, ctx);
		if (!col_number(t, p, &pct))
			return false;
		consumeWhitespace(vector, ctx);
	}
	if (css__parse_colour_specifier(c, vector, ctx, &value,
			colour) != CSS_OK)
		return false;
	/* currentColor can only be mixed once it is known */
	if (value != COLOR_SET && value != COLOR_TRANSPARENT)
		return false;
	if (value == COLOR_TRANSPARENT)
		*colour = 0;
	consumeWhitespace(vector, ctx);
	t = parserutils_vector_peek(vector, *ctx);
	if (*p < 0 && t != NULL && t->type == CSS_TOKEN_PERCENTAGE) {
		parserutils_vector_iterate(vector, ctx);
		if (!col_number(t, p, &pct))
			return false;
	}
	return true;
}

/* color-mix( [ in <space> [ <hue-method> hue ]? , ]? c1 p1?, c2 p2? ) */
static bool parse_color_mix(css_language *c, const parserutils_vector *vector,
		int32_t *ctx, uint32_t *result)
{
	const css_token *t;
	uint32_t c1, c2;
	double p1, p2, a[4], b[4], m[4], sum, scale = 1.0;
	int oklab = 0, linear = 0, i;

	consumeWhitespace(vector, ctx);
	t = parserutils_vector_peek(vector, *ctx);
	if (col_is_ident(t, "in")) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		t = parserutils_vector_iterate(vector, ctx);
		if (t == NULL || t->type != CSS_TOKEN_IDENT)
			return false;
		if (col_is_ident(t, "oklab") || col_is_ident(t, "oklch") ||
				col_is_ident(t, "lab") ||
				col_is_ident(t, "lch"))
			oklab = 1;
		else if (!col_is_ident(t, "srgb") &&
				!col_is_ident(t, "hsl") &&
				!col_is_ident(t, "hwb"))
			linear = 1;
		/* skip a hue interpolation method */
		for (;;) {
			consumeWhitespace(vector, ctx);
			t = parserutils_vector_iterate(vector, ctx);
			if (t == NULL)
				return false;
			if (tokenIsChar(t, ','))
				break;
			if (t->type != CSS_TOKEN_IDENT)
				return false;
		}
	}

	if (!col_mix_item(c, vector, ctx, &c1, &p1))
		return false;
	consumeWhitespace(vector, ctx);
	t = parserutils_vector_iterate(vector, ctx);
	if (t == NULL || !tokenIsChar(t, ','))
		return false;
	if (!col_mix_item(c, vector, ctx, &c2, &p2))
		return false;
	consumeWhitespace(vector, ctx);
	t = parserutils_vector_iterate(vector, ctx);
	if (t == NULL || !tokenIsChar(t, ')'))
		return false;

	if (p1 < 0 && p2 < 0) {
		p1 = p2 = 50.0;
	} else if (p1 < 0) {
		p1 = 100.0 - p2;
	} else if (p2 < 0) {
		p2 = 100.0 - p1;
	}
	if (p1 < 0 || p2 < 0)
		return false;
	sum = p1 + p2;
	if (sum <= 0.0)
		return false;
	if (sum < 100.0)
		scale = sum / 100.0;
	p1 /= sum;
	p2 /= sum;

	col_unpack(c1, oklab, a);
	col_unpack(c2, oklab, b);
	if (!oklab && !linear) {
		/* sRGB: mix the gamma-encoded values */
		a[0] = ((c1 >> 16) & 0xff) / 255.0;
		a[1] = ((c1 >> 8) & 0xff) / 255.0;
		a[2] = (c1 & 0xff) / 255.0;
		b[0] = ((c2 >> 16) & 0xff) / 255.0;
		b[1] = ((c2 >> 8) & 0xff) / 255.0;
		b[2] = (c2 & 0xff) / 255.0;
	}
	/* premultiplied alpha */
	m[3] = a[3] * p1 + b[3] * p2;
	for (i = 0; i < 3; i++) {
		m[i] = a[i] * a[3] * p1 + b[i] * b[3] * p2;
		if (m[3] > 0.0)
			m[i] /= m[3];
	}
	m[3] *= scale;

	if (oklab) {
		*result = ((uint32_t) ((m[3] > 1.0 ? 1.0 : m[3]) * 255.0 +
				0.5) << 24) | lab_to_rgb(1, m[0], m[1], m[2]);
	} else if (linear) {
		*result = col_pack_linear(m[0], m[1], m[2], m[3]);
	} else {
		*result = col_pack_linear(col_srgb_to_linear(m[0]),
				col_srgb_to_linear(m[1]),
				col_srgb_to_linear(m[2]), m[3]);
	}
	return true;
}

/**
 * Parse a colour specifier
 *
 * \param c       Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param value   Pointer to location to receive value
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return CSS_OK      on success,
 *         CSS_INVALID if the input is invalid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 */
/* CIE Lab, OK Lab and their polar forms, after Wisp.  Values are kept in
 * double between parse and conversion: the fixed point type has 10 bits of
 * fraction, too few for OK Lab's 0..0.4 axes. */

static uint8_t lab_linear_to_srgb8(double linear)
{
	double srgb;
	int val;

	if (linear <= 0.0)
		srgb = 0.0;
	else if (linear >= 1.0)
		srgb = 1.0;
	else if (linear <= 0.0031308)
		srgb = 12.92 * linear;
	else
		srgb = 1.055 * pow(linear, 1.0 / 2.4) - 0.055;

	val = (int)(srgb * 255.0 + 0.5);
	return (uint8_t)(val < 0 ? 0 : val > 255 ? 255 : val);
}

static uint32_t lab_to_rgb(int ok, double L, double a, double b)
{
	double r, g, bl;

	if (ok) {
		double l_ = L + 0.3963377774 * a + 0.2158037573 * b;
		double m_ = L - 0.1055613458 * a - 0.0638541728 * b;
		double s_ = L - 0.0894841775 * a - 1.2914855480 * b;

		l_ = l_ * l_ * l_;
		m_ = m_ * m_ * m_;
		s_ = s_ * s_ * s_;

		r = 4.0767416621 * l_ - 3.3077115913 * m_ + 0.2309699292 * s_;
		g = -1.2684380046 * l_ + 2.6097574011 * m_ - 0.3413193965 * s_;
		bl = -0.0041960863 * l_ - 0.7034186147 * m_ + 1.7076147010 * s_;
	} else {
		/* Lab to D50 XYZ, to D65 by Bradford, to linear sRGB */
		double fy = (L + 16.0) / 116.0;
		double fx = a / 500.0 + fy;
		double fz = fy - b / 200.0;
		double x, y, z, x65, y65, z65;

		x = (fx * fx * fx > 0.008856) ? fx * fx * fx :
				(fx - 16.0 / 116.0) / 7.787;
		y = (L > 8.0) ? fy * fy * fy : L / 903.3;
		z = (fz * fz * fz > 0.008856) ? fz * fz * fz :
				(fz - 16.0 / 116.0) / 7.787;
		x *= 0.96422;
		z *= 0.82521;

		x65 = 0.956456 * x - 0.022641 * y + 0.045987 * z;
		y65 = -0.027050 * x + 1.000000 * y + 0.029864 * z;
		z65 = 0.003920 * x - 0.015690 * y + 1.096894 * z;

		r = 3.2404542 * x65 - 1.5371385 * y65 - 0.4985314 * z65;
		g = -0.9692660 * x65 + 1.8760108 * y65 + 0.0415560 * z65;
		bl = 0.0556434 * x65 - 0.2040259 * y65 + 1.0572252 * z65;
	}

	return ((uint32_t)lab_linear_to_srgb8(r) << 16) |
			((uint32_t)lab_linear_to_srgb8(g) << 8) |
			lab_linear_to_srgb8(bl);
}

/**
 * Parse the arguments of lab(), oklab(), lch() or oklch()
 *
 * \param vector  Vector of tokens to process
 * \param ctx     Pointer to vector iteration context
 * \param result  Receives the colour, AARRGGBB
 * \param ok      True for the OK forms
 * \param polar   True for lch and oklch
 * \return true on success
 */
static bool parse_lab(const parserutils_vector *vector, int32_t *ctx,
		uint32_t *result, int ok, int polar)
{
	/* What 100% is, for each of the three values */
	static const double full[2][2][3] = {
		{ { 100.0, 125.0, 125.0 }, { 100.0, 150.0, 360.0 } },
		{ { 1.0, 0.4, 0.4 }, { 1.0, 0.4, 360.0 } } };
	const css_token *token;
	double v[3];
	double alpha = 1.0;
	int i;

	for (i = 0; i < 3; i++) {
		size_t consumed = 0;
		css_fixed num;
		double d;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL)
			return false;

		if (token->type == CSS_TOKEN_IDENT &&
				lwc_string_length(token->idata) == 4 &&
				strncasecmp(lwc_string_data(token->idata),
						"none", 4) == 0) {
			v[i] = 0.0;
			continue;
		}

		if (token->type != CSS_TOKEN_NUMBER &&
				token->type != CSS_TOKEN_PERCENTAGE &&
				!(polar && i == 2 &&
				token->type == CSS_TOKEN_DIMENSION))
			return false;

		num = css__number_from_lwc_string(token->idata, false,
				&consumed);
		d = (double)num / (double)(1 << CSS_RADIX_POINT);

		if (token->type == CSS_TOKEN_DIMENSION) {
			uint32_t unit = UNIT_DEG;

			if (css__parse_unit_keyword(
					lwc_string_data(token->idata) + consumed,
					lwc_string_length(token->idata) -
							consumed, &unit) != CSS_OK)
				return false;
			if (unit == UNIT_RAD)
				d = d * 180.0 / 3.14159265358979;
			else if (unit == UNIT_GRAD)
				d = d * 0.9;
			else if (unit == UNIT_TURN)
				d = d * 360.0;
			else if (unit != UNIT_DEG)
				return false;
		} else if (consumed != lwc_string_length(token->idata)) {
			return false;
		}

		if (token->type == CSS_TOKEN_PERCENTAGE)
			d = d * full[ok][polar][i] / 100.0;
		v[i] = d;
	}

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_iterate(vector, ctx);
	if (token != NULL && tokenIsChar(token, '/')) {
		size_t consumed = 0;
		css_fixed num;

		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
		if (token == NULL || (token->type != CSS_TOKEN_NUMBER &&
				token->type != CSS_TOKEN_PERCENTAGE))
			return false;
		num = css__number_from_lwc_string(token->idata, false,
				&consumed);
		if (consumed != lwc_string_length(token->idata))
			return false;
		alpha = (double)num / (double)(1 << CSS_RADIX_POINT);
		if (token->type == CSS_TOKEN_PERCENTAGE)
			alpha /= 100.0;
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_iterate(vector, ctx);
	}

	if (token == NULL || !tokenIsChar(token, ')'))
		return false;

	if (polar) {
		/* chroma and hue to the a and b axes */
		double h = v[2] * 3.14159265358979 / 180.0;
		double chroma = v[1] < 0.0 ? 0.0 : v[1];

		v[1] = chroma * cos(h);
		v[2] = chroma * sin(h);
	}

	if (alpha < 0.0)
		alpha = 0.0;
	if (alpha > 1.0)
		alpha = 1.0;

	*result = ((uint32_t)(alpha * 255.0 + 0.5) << 24) |
			lab_to_rgb(ok, v[0], v[1], v[2]);
	return true;
}

css_error css__parse_colour_specifier(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		uint16_t *value, uint32_t *result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	bool match;
	css_error error;

	consumeWhitespace(vector, ctx);

	/* IDENT(<colour name>) |
	 * HASH(rgb | rgba | rrggbb | rrggbbaa) |
	 * FUNCTION(rgb) [ [ NUMBER | PERCENTAGE ] ',' ] {3} ')'
	 * FUNCTION(rgba) [ [ NUMBER | PERCENTAGE ] ',' ] {4} ')'
	 * FUNCTION(hsl) ANGLE ',' PERCENTAGE ',' PERCENTAGE  ')'
	 * FUNCTION(hsla) ANGLE ',' PERCENTAGE ',' PERCENTAGE ',' NUMBER ')'
	 *
	 * For quirks, NUMBER | DIMENSION | IDENT, too
	 * I.E. "123456" -> NUMBER, "1234f0" -> DIMENSION, "f00000" -> IDENT
	 */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || (token->type != CSS_TOKEN_IDENT &&
			token->type != CSS_TOKEN_HASH &&
			token->type != CSS_TOKEN_FUNCTION)) {
		if (c->sheet->quirks_allowed == false ||
				token == NULL ||
				(token->type != CSS_TOKEN_NUMBER &&
				token->type != CSS_TOKEN_DIMENSION))
			goto invalid;
	}

	if (token->type == CSS_TOKEN_IDENT) {
		if ((lwc_string_caseless_isequal(
				token->idata, c->strings[TRANSPARENT],
				&match) == lwc_error_ok && match)) {
			*value = COLOR_TRANSPARENT;
			*result = 0; /* black transparent */
			return CSS_OK;
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[CURRENTCOLOR],
				&match) == lwc_error_ok && match)) {
			*value = COLOR_CURRENT_COLOR;
			*result = 0;
			return CSS_OK;
		}

		error = css__parse_named_colour(c, token->idata, result);
		if (error != CSS_OK &&
				lwc_string_length(token->idata) == 13 &&
				strncasecmp(lwc_string_data(token->idata),
					"rebeccapurple", 13) == 0) {
			*result = 0xff663399;
			error = CSS_OK;
		}
		if (error != CSS_OK && c->sheet->quirks_allowed) {
			error = css__parse_hash_colour(token->idata, result);
			if (error == CSS_OK)
				c->sheet->quirks_used = true;
		}

		if (error != CSS_OK)
			goto invalid;
	} else if (token->type == CSS_TOKEN_HASH) {
		error = css__parse_hash_colour(token->idata, result);
		if (error != CSS_OK)
			goto invalid;
	} else if (c->sheet->quirks_allowed &&
			token->type == CSS_TOKEN_NUMBER) {
		error = css__parse_hash_colour(token->idata, result);
		if (error == CSS_OK)
			c->sheet->quirks_used = true;
		else
			goto invalid;
	} else if (c->sheet->quirks_allowed &&
			token->type == CSS_TOKEN_DIMENSION) {
		error = css__parse_hash_colour(token->idata, result);
		if (error == CSS_OK)
			c->sheet->quirks_used = true;
		else
			goto invalid;
	} else if (token->type == CSS_TOKEN_FUNCTION) {
		if ((lwc_string_caseless_isequal(
				token->idata, c->strings[RGB],
				&match) == lwc_error_ok && match)) {
			if (!parse_rgb(c, vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[RGBA],
				&match) == lwc_error_ok && match)) {
			if (!parse_rgb(c, vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[HSL],
				&match) == lwc_error_ok && match)) {
			if (!parse_hsl(vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[HSLA],
				&match) == lwc_error_ok && match)) {
			if (!parse_hsl(vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[HWB],
				&match) == lwc_error_ok && match)) {
			if (!parse_hwb(vector, ctx, result)) {
				goto invalid;
			}
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[LAB],
				&match) == lwc_error_ok && match)) {
			if (!parse_lab(vector, ctx, result, 0, 0))
				goto invalid;
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[OKLAB],
				&match) == lwc_error_ok && match)) {
			if (!parse_lab(vector, ctx, result, 1, 0))
				goto invalid;
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[LCH],
				&match) == lwc_error_ok && match)) {
			if (!parse_lab(vector, ctx, result, 0, 1))
				goto invalid;
		} else if ((lwc_string_caseless_isequal(
				token->idata, c->strings[OKLCH],
				&match) == lwc_error_ok && match)) {
			if (!parse_lab(vector, ctx, result, 1, 1))
				goto invalid;
		} else if (lwc_string_length(token->idata) == 5 &&
				strncasecmp(lwc_string_data(token->idata),
					"color", 5) == 0) {
			if (!parse_color_fn(vector, ctx, result))
				goto invalid;
		} else if (lwc_string_length(token->idata) == 9 &&
				strncasecmp(lwc_string_data(token->idata),
					"color-mix", 9) == 0) {
			if (!parse_color_mix(c, vector, ctx, result))
				goto invalid;
		} else if (lwc_string_length(token->idata) == 10 &&
				strncasecmp(lwc_string_data(token->idata),
					"light-dark", 10) == 0) {
			/* The light colour: no dark scheme here */
			uint16_t v2;
			uint32_t r2;
			const css_token *t2;

			if (css__parse_colour_specifier(c, vector, ctx,
					value, result) != CSS_OK)
				goto invalid;
			consumeWhitespace(vector, ctx);
			t2 = parserutils_vector_iterate(vector, ctx);
			if (t2 == NULL || !tokenIsChar(t2, ','))
				goto invalid;
			if (css__parse_colour_specifier(c, vector, ctx,
					&v2, &r2) != CSS_OK)
				goto invalid;
			consumeWhitespace(vector, ctx);
			t2 = parserutils_vector_iterate(vector, ctx);
			if (t2 == NULL || !tokenIsChar(t2, ')'))
				goto invalid;
			return CSS_OK;
		} else {
			goto invalid;
		}
	}

	*value = COLOR_SET;

	return CSS_OK;

invalid:
	*ctx = orig_ctx;
	return CSS_INVALID;
}

/**
 * Parse a named colour
 *
 * \param c       Parsing context
 * \param data    Colour name string
 * \param result  Pointer to location to receive result
 * \return CSS_OK      on success,
 *         CSS_INVALID if the colour name is unknown
 */
css_error css__parse_named_colour(css_language *c, lwc_string *data,
		uint32_t *result)
{
	static const uint32_t colourmap[LAST_COLOUR + 1 - FIRST_COLOUR] = {
		0xfff0f8ff, /* ALICEBLUE */
		0xfffaebd7, /* ANTIQUEWHITE */
		0xff00ffff, /* AQUA */
		0xff7fffd4, /* AQUAMARINE */
		0xfff0ffff, /* AZURE */
		0xfff5f5dc, /* BEIGE */
		0xffffe4c4, /* BISQUE */
		0xff000000, /* BLACK */
		0xffffebcd, /* BLANCHEDALMOND */
		0xff0000ff, /* BLUE */
		0xff8a2be2, /* BLUEVIOLET */
		0xffa52a2a, /* BROWN */
		0xffdeb887, /* BURLYWOOD */
		0xff5f9ea0, /* CADETBLUE */
		0xff7fff00, /* CHARTREUSE */
		0xffd2691e, /* CHOCOLATE */
		0xffff7f50, /* CORAL */
		0xff6495ed, /* CORNFLOWERBLUE */
		0xfffff8dc, /* CORNSILK */
		0xffdc143c, /* CRIMSON */
		0xff00ffff, /* CYAN */
		0xff00008b, /* DARKBLUE */
		0xff008b8b, /* DARKCYAN */
		0xffb8860b, /* DARKGOLDENROD */
		0xffa9a9a9, /* DARKGRAY */
		0xff006400, /* DARKGREEN */
		0xffa9a9a9, /* DARKGREY */
		0xffbdb76b, /* DARKKHAKI */
		0xff8b008b, /* DARKMAGENTA */
		0xff556b2f, /* DARKOLIVEGREEN */
		0xffff8c00, /* DARKORANGE */
		0xff9932cc, /* DARKORCHID */
		0xff8b0000, /* DARKRED */
		0xffe9967a, /* DARKSALMON */
		0xff8fbc8f, /* DARKSEAGREEN */
		0xff483d8b, /* DARKSLATEBLUE */
		0xff2f4f4f, /* DARKSLATEGRAY */
		0xff2f4f4f, /* DARKSLATEGREY */
		0xff00ced1, /* DARKTURQUOISE */
		0xff9400d3, /* DARKVIOLET */
		0xffff1493, /* DEEPPINK */
		0xff00bfff, /* DEEPSKYBLUE */
		0xff696969, /* DIMGRAY */
		0xff696969, /* DIMGREY */
		0xff1e90ff, /* DODGERBLUE */
		0xffd19275, /* FELDSPAR */
		0xffb22222, /* FIREBRICK */
		0xfffffaf0, /* FLORALWHITE */
		0xff228b22, /* FORESTGREEN */
		0xffff00ff, /* FUCHSIA */
		0xffdcdcdc, /* GAINSBORO */
		0xfff8f8ff, /* GHOSTWHITE */
		0xffffd700, /* GOLD */
		0xffdaa520, /* GOLDENROD */
		0xff808080, /* GRAY */
		0xff008000, /* GREEN */
		0xffadff2f, /* GREENYELLOW */
		0xff808080, /* GREY */
		0xfff0fff0, /* HONEYDEW */
		0xffff69b4, /* HOTPINK */
		0xffcd5c5c, /* INDIANRED */
		0xff4b0082, /* INDIGO */
		0xfffffff0, /* IVORY */
		0xfff0e68c, /* KHAKI */
		0xffe6e6fa, /* LAVENDER */
		0xfffff0f5, /* LAVENDERBLUSH */
		0xff7cfc00, /* LAWNGREEN */
		0xfffffacd, /* LEMONCHIFFON */
		0xffadd8e6, /* LIGHTBLUE */
		0xfff08080, /* LIGHTCORAL */
		0xffe0ffff, /* LIGHTCYAN */
		0xfffafad2, /* LIGHTGOLDENRODYELLOW */
		0xffd3d3d3, /* LIGHTGRAY */
		0xff90ee90, /* LIGHTGREEN */
		0xffd3d3d3, /* LIGHTGREY */
		0xffffb6c1, /* LIGHTPINK */
		0xffffa07a, /* LIGHTSALMON */
		0xff20b2aa, /* LIGHTSEAGREEN */
		0xff87cefa, /* LIGHTSKYBLUE */
		0xff8470ff, /* LIGHTSLATEBLUE */
		0xff778899, /* LIGHTSLATEGRAY */
		0xff778899, /* LIGHTSLATEGREY */
		0xffb0c4de, /* LIGHTSTEELBLUE */
		0xffffffe0, /* LIGHTYELLOW */
		0xff00ff00, /* LIME */
		0xff32cd32, /* LIMEGREEN */
		0xfffaf0e6, /* LINEN */
		0xffff00ff, /* MAGENTA */
		0xff800000, /* MAROON */
		0xff66cdaa, /* MEDIUMAQUAMARINE */
		0xff0000cd, /* MEDIUMBLUE */
		0xffba55d3, /* MEDIUMORCHID */
		0xff9370db, /* MEDIUMPURPLE */
		0xff3cb371, /* MEDIUMSEAGREEN */
		0xff7b68ee, /* MEDIUMSLATEBLUE */
		0xff00fa9a, /* MEDIUMSPRINGGREEN */
		0xff48d1cc, /* MEDIUMTURQUOISE */
		0xffc71585, /* MEDIUMVIOLETRED */
		0xff191970, /* MIDNIGHTBLUE */
		0xfff5fffa, /* MINTCREAM */
		0xffffe4e1, /* MISTYROSE */
		0xffffe4b5, /* MOCCASIN */
		0xffffdead, /* NAVAJOWHITE */
		0xff000080, /* NAVY */
		0xfffdf5e6, /* OLDLACE */
		0xff808000, /* OLIVE */
		0xff6b8e23, /* OLIVEDRAB */
		0xffffa500, /* ORANGE */
		0xffff4500, /* ORANGERED */
		0xffda70d6, /* ORCHID */
		0xffeee8aa, /* PALEGOLDENROD */
		0xff98fb98, /* PALEGREEN */
		0xffafeeee, /* PALETURQUOISE */
		0xffdb7093, /* PALEVIOLETRED */
		0xffffefd5, /* PAPAYAWHIP */
		0xffffdab9, /* PEACHPUFF */
		0xffcd853f, /* PERU */
		0xffffc0cb, /* PINK */
		0xffdda0dd, /* PLUM */
		0xffb0e0e6, /* POWDERBLUE */
		0xff800080, /* PURPLE */
		0xffff0000, /* RED */
		0xffbc8f8f, /* ROSYBROWN */
		0xff4169e1, /* ROYALBLUE */
		0xff8b4513, /* SADDLEBROWN */
		0xfffa8072, /* SALMON */
		0xfff4a460, /* SANDYBROWN */
		0xff2e8b57, /* SEAGREEN */
		0xfffff5ee, /* SEASHELL */
		0xffa0522d, /* SIENNA */
		0xffc0c0c0, /* SILVER */
		0xff87ceeb, /* SKYBLUE */
		0xff6a5acd, /* SLATEBLUE */
		0xff708090, /* SLATEGRAY */
		0xff708090, /* SLATEGREY */
		0xfffffafa, /* SNOW */
		0xff00ff7f, /* SPRINGGREEN */
		0xff4682b4, /* STEELBLUE */
		0xffd2b48c, /* TAN */
		0xff008080, /* TEAL */
		0xffd8bfd8, /* THISTLE */
		0xffff6347, /* TOMATO */
		0xff40e0d0, /* TURQUOISE */
		0xffee82ee, /* VIOLET */
		0xffd02090, /* VIOLETRED */
		0xfff5deb3, /* WHEAT */
		0xffffffff, /* WHITE */
		0xfff5f5f5, /* WHITESMOKE */
		0xffffff00, /* YELLOW */
		0xff9acd32  /* YELLOWGREEN */
	};
	/** Legacy system colour mapping */
	static const int deprecatedmap[LAST_DEPRECATEDCOLOUR + 1 - FIRST_DEPRECATEDCOLOUR] = {
		BUTTONBORDER, /* ACTIVEBORDER */
		CANVAS, /* ACTIVECAPTION */
		CANVAS, /* APPWORKSPACE */
		CANVAS, /* BACKGROUND */
		BUTTONFACE, /* BUTTONHIGHLIGHT */
		BUTTONFACE, /* BUTTONSHADOW */
		CANVASTEXT, /* CAPTIONTEXT */
		BUTTONBORDER, /* INACTIVEBORDER */
		CANVAS, /* INACTIVECAPTION */
		GRAYTEXT, /* INACTIVECAPTIONTEXT */
		CANVAS, /* INFOBACKGROUND */
		CANVASTEXT, /* INFOTEXT */
		CANVAS, /* MENU */
		CANVASTEXT, /* MENUTEXT */
		CANVAS, /* SCROLLBAR */
		BUTTONBORDER, /* THREEDDARKSHADOW */
		BUTTONFACE, /* THREEDFACE */
		BUTTONBORDER, /* THREEDHIGHLIGHT */
		BUTTONBORDER, /* THREEDLIGHTSHADOW */
		BUTTONBORDER, /* THREEDSHADOW */
		CANVAS, /* WINDOW */
		BUTTONBORDER, /* WINDOWFRAME */
		CANVASTEXT, /* WINDOWTEXT */
	};
	int i;
	bool match;

	/* try to match a named colour */
	for (i = FIRST_COLOUR; i <= LAST_COLOUR; i++) {
		if (lwc_string_caseless_isequal(data, c->strings[i], &match) ==
		    lwc_error_ok &&
		    match) {
			/* Known named colour */
			*result = colourmap[i - FIRST_COLOUR];
			return CSS_OK;
		}
	}

	/* map deprecated system colours to current system colours */
	for (i = FIRST_DEPRECATEDCOLOUR; i <= LAST_DEPRECATEDCOLOUR; i++) {
		if (lwc_string_caseless_isequal(data, c->strings[i], &match) ==
		    lwc_error_ok &&
		    match) {
			/* Known legacy system named colour */
			data = c->strings[deprecatedmap[i - FIRST_DEPRECATEDCOLOUR]];
			break;
		}
	}

	/* attempt to get client to map colour */
	if (c->sheet->color != NULL)
		return c->sheet->color(c->sheet->color_pw, data, result);

	/* Invalid colour name */
	return CSS_INVALID;
}

/**
 * Parse a hash colour (#rgb, #rgba, #rrggbb or #rrggbbaa)
 *
 * \param data    Pointer to colour string
 * \param result  Pointer to location to receive result (AARRGGBB)
 * \return CSS_OK      on success,
 *         CSS_INVALID if the input is invalid
 */
css_error css__parse_hash_colour(lwc_string *data, uint32_t *result)
{
	uint8_t r = 0, g = 0, b = 0, a = 0xff;
	size_t len = lwc_string_length(data);
	const char *input = lwc_string_data(data);

	switch (len) {
	case 4:
		if (!isHex(input[3])) {
			return CSS_INVALID;
		}
		a = charToHex(input[3]);
		a |= (a << 4);
		/* Fall through */
	case 3:
		if (!isHex(input[0]) || !isHex(input[1]) || !isHex(input[2])) {
			return CSS_INVALID;
		}
		r = charToHex(input[0]);
		g = charToHex(input[1]);
		b = charToHex(input[2]);

		r |= (r << 4);
		g |= (g << 4);
		b |= (b << 4);
		break;
	case 8:
		if (!isHex(input[6]) || !isHex(input[7])) {
			return CSS_INVALID;
		}
		a = (charToHex(input[6]) << 4);
		a |= charToHex(input[7]);
		/* Fall through */
	case 6:
		if (!isHex(input[0]) || !isHex(input[1]) ||
		    !isHex(input[2]) || !isHex(input[3]) ||
		    !isHex(input[4]) || !isHex(input[5])) {
			return CSS_INVALID;
		}
		r = (charToHex(input[0]) << 4);
		r |= charToHex(input[1]);
		g = (charToHex(input[2]) << 4);
		g |= charToHex(input[3]);
		b = (charToHex(input[4]) << 4);
		b |= charToHex(input[5]);
		break;
	default:
		return CSS_INVALID;
	}

	*result = ((unsigned)a << 24) | (r << 16) | (g << 8) | b;

	return CSS_OK;
}

/**
 * Parse a unit specifier
 *
 * \param c             Parsing context
 * \param vector        Vector of tokens to process
 * \param ctx           Pointer to current vector iteration context
 * \param default_unit  The default unit to use if none specified
 * \param length        Pointer to location to receive length
 * \param unit          Pointer to location to receive unit
 * \return CSS_OK      on success,
 *         CSS_INVALID if the tokens do not form a valid unit
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__parse_unit_specifier(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		uint32_t default_unit,
		css_fixed *length, uint32_t *unit)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_fixed num;
	size_t consumed = 0;
	css_error error;

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || (token->type != CSS_TOKEN_DIMENSION &&
			token->type != CSS_TOKEN_NUMBER &&
			token->type != CSS_TOKEN_PERCENTAGE)) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	num = css__number_from_lwc_string(token->idata, false, &consumed);

	if (token->type == CSS_TOKEN_DIMENSION) {
		size_t len = lwc_string_length(token->idata);
		const char *data = lwc_string_data(token->idata);
		uint32_t temp_unit = CSS_UNIT_PX;

		error = css__parse_unit_keyword(data + consumed, len - consumed,
				&temp_unit);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}

		*unit = temp_unit;
	} else if (token->type == CSS_TOKEN_NUMBER) {
		/* Non-zero values are permitted in quirks mode */
		if (num != 0) {
			if (c->sheet->quirks_allowed) {
				c->sheet->quirks_used = true;
			} else {
				*ctx = orig_ctx;
				return CSS_INVALID;
			}
		}

		*unit = default_unit;

		if (c->sheet->quirks_allowed) {
			/* Also, in quirks mode, we need to cater for
			 * dimensions separated from their units by whitespace
			 * (e.g. "0 px")
			 */
			int32_t temp_ctx = *ctx;
			uint32_t temp_unit;

			consumeWhitespace(vector, &temp_ctx);

			/* Try to parse the unit keyword, ignoring errors */
			token = parserutils_vector_iterate(vector, &temp_ctx);
			if (token != NULL && token->type == CSS_TOKEN_IDENT) {
				error = css__parse_unit_keyword(
						lwc_string_data(token->idata),
						lwc_string_length(token->idata),
						&temp_unit);
				if (error == CSS_OK) {
					c->sheet->quirks_used = true;
					*ctx = temp_ctx;
					*unit = temp_unit;
				}
			}
		}
	} else {
		/* Percentage -- number must be entire token data */
		if (consumed != lwc_string_length(token->idata)) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
		*unit = UNIT_PCT;
	}

	*length = num;

	return CSS_OK;
}

/**
 * Parse a unit keyword
 *
 * \param ptr   Pointer to keyword string
 * \param len   Length, in bytes, of string
 * \param unit  Pointer to location to receive computed unit
 * \return CSS_OK      on success,
 *         CSS_INVALID on encountering an unknown keyword
 */
css_error css__parse_unit_keyword(const char *ptr, size_t len, uint32_t *unit)
{
	if (len == 4) {
		if (strncasecmp(ptr, "grad", 4) == 0)
			*unit = UNIT_GRAD;
		else if (strncasecmp(ptr, "turn", 4) == 0)
			*unit = UNIT_TURN;
		else if (strncasecmp(ptr, "dppx", 4) == 0)
			*unit = UNIT_DPPX;
		else if (strncasecmp(ptr, "dpcm", 4) == 0)
			*unit = UNIT_DPCM;
		else if (strncasecmp(ptr, "vmin", 4) == 0)
			*unit = UNIT_VMIN;
		else if (strncasecmp(ptr, "vmax", 4) == 0)
			*unit = UNIT_VMAX;
		else
			return CSS_INVALID;
	} else if ((len == 3 || len == 5) && (ptr[0] == 's' || ptr[0] == 'S' ||
			ptr[0] == 'l' || ptr[0] == 'L' ||
			ptr[0] == 'd' || ptr[0] == 'D') &&
			(ptr[1] == 'v' || ptr[1] == 'V') &&
			css__parse_unit_keyword(ptr + 1, len - 1, unit) ==
				CSS_OK && (*unit == UNIT_VH || *unit == UNIT_VW ||
				*unit == UNIT_VI || *unit == UNIT_VB ||
				*unit == UNIT_VMIN || *unit == UNIT_VMAX)) {
		/* Small, large and dynamic viewport units (svh, lvw, dvmin,
		 * ...): with no toolbars that come and go, all the viewport */
	} else if (len == 5 && strncasecmp(ptr, "cqmin", 5) == 0) {
		/* Container query units.  Nothing is a size container, so
		 * the spec's fallback is the small viewport: the viewport. */
		*unit = UNIT_VMIN;
	} else if (len == 5 && strncasecmp(ptr, "cqmax", 5) == 0) {
		*unit = UNIT_VMAX;
	} else if (len == 3 && (strncasecmp(ptr, "cqw", 3) == 0 ||
			strncasecmp(ptr, "cqi", 3) == 0)) {
		*unit = UNIT_VW;
	} else if (len == 3 && (strncasecmp(ptr, "cqh", 3) == 0 ||
			strncasecmp(ptr, "cqb", 3) == 0)) {
		*unit = UNIT_VH;
	} else if (len == 3) {
		if (strncasecmp(ptr, "kHz", 3) == 0)
			*unit = UNIT_KHZ;
		else if (strncasecmp(ptr, "deg", 3) == 0)
			*unit = UNIT_DEG;
		else if (strncasecmp(ptr, "rad", 3) == 0)
			*unit = UNIT_RAD;
		else if (strncasecmp(ptr, "rem", 3) == 0)
			*unit = UNIT_REM;
		else if (strncasecmp(ptr, "dpi", 3) == 0)
			*unit = UNIT_DPI;
		else
			return CSS_INVALID;
	} else if (len == 2) {
		if (strncasecmp(ptr, "Hz", 2) == 0)
			*unit = UNIT_HZ;
		else if (strncasecmp(ptr, "ms", 2) == 0)
			*unit = UNIT_MS;
		else if (strncasecmp(ptr, "px", 2) == 0)
			*unit = UNIT_PX;
		else if (strncasecmp(ptr, "ex", 2) == 0)
			*unit = UNIT_EX;
		else if (strncasecmp(ptr, "em", 2) == 0)
			*unit = UNIT_EM;
		else if (strncasecmp(ptr, "in", 2) == 0)
			*unit = UNIT_IN;
		else if (strncasecmp(ptr, "cm", 2) == 0)
			*unit = UNIT_CM;
		else if (strncasecmp(ptr, "mm", 2) == 0)
			*unit = UNIT_MM;
		else if (strncasecmp(ptr, "pt", 2) == 0)
			*unit = UNIT_PT;
		else if (strncasecmp(ptr, "pc", 2) == 0)
			*unit = UNIT_PC;
		else if (strncasecmp(ptr, "ch", 2) == 0)
			*unit = UNIT_CH;
		else if (strncasecmp(ptr, "lh", 2) == 0)
			*unit = UNIT_LH;
		else if (strncasecmp(ptr, "vh", 2) == 0)
			*unit = UNIT_VH;
		else if (strncasecmp(ptr, "vw", 2) == 0)
			*unit = UNIT_VW;
		else if (strncasecmp(ptr, "vi", 2) == 0)
			*unit = UNIT_VI;
		else if (strncasecmp(ptr, "vb", 2) == 0)
			*unit = UNIT_VB;
		else
			return CSS_INVALID;
	} else if (len == 1) {
		if (strncasecmp(ptr, "s", 1) == 0)
			*unit = UNIT_S;
		else if (strncasecmp(ptr, "q", 1) == 0)
			*unit = UNIT_Q;
		else
			return CSS_INVALID;
	} else
		return CSS_INVALID;

	return CSS_OK;
}

/**
 * Create a string from a list of IDENT/S tokens if the next token is IDENT
 * or references the next token's string if it is a STRING
 *
 * \param c          Parsing context
 * \param vector     Vector containing tokens
 * \param ctx        Vector iteration context
 * \param reserved   Callback to determine if an identifier is reserved
 * \param result     Pointer to location to receive resulting string
 * \return CSS_OK on success, appropriate error otherwise.
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 *
 *                 The resulting string's reference is passed to the caller
 */
css_error css__ident_list_or_string_to_string(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		bool (*reserved)(css_language *c, const css_token *ident),
		lwc_string **result)
{
	const css_token *token;

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	if (token->type == CSS_TOKEN_STRING) {
		token = parserutils_vector_iterate(vector, ctx);
		*result = lwc_string_ref(token->idata);
		return CSS_OK;
	} else	if(token->type == CSS_TOKEN_IDENT) {
		return css__ident_list_to_string(c, vector, ctx, reserved,
				result);
	}

	return CSS_INVALID;
}

/**
 * Create a string from a list of IDENT/S tokens
 *
 * \param c          Parsing context
 * \param vector     Vector containing tokens
 * \param ctx        Vector iteration context
 * \param reserved   Callback to determine if an identifier is reserved
 * \param result     Pointer to location to receive resulting string
 * \return CSS_OK on success, appropriate error otherwise.
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 *
 *                 The resulting string's reference is passed to the caller
 */
css_error css__ident_list_to_string(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		bool (*reserved)(css_language *c, const css_token *ident),
		lwc_string **result)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	css_error error = CSS_OK;
	parserutils_buffer *buffer;
	parserutils_error perror;
	lwc_string *interned;
	lwc_error lerror;

	perror = parserutils_buffer_create(&buffer);
	if (perror != PARSERUTILS_OK)
		return css_error_from_parserutils_error(perror);

	/* We know this token exists, and is an IDENT */
	token = parserutils_vector_iterate(vector, ctx);

	/* Consume all subsequent IDENT or S tokens */
	while (token != NULL && (token->type == CSS_TOKEN_IDENT ||
			token->type == CSS_TOKEN_S)) {
		if (token->type == CSS_TOKEN_IDENT) {
			/* IDENT -- if reserved, reject style */
			if (reserved != NULL && reserved(c, token)) {
				error = CSS_INVALID;
				goto cleanup;
			}

			perror = parserutils_buffer_append(buffer,
					(const uint8_t *) lwc_string_data(token->idata),
					lwc_string_length(token->idata));
		} else {
			/* S */
			perror = parserutils_buffer_append(buffer,
					(const uint8_t *) " ", 1);
		}

		if (perror != PARSERUTILS_OK) {
			error = css_error_from_parserutils_error(perror);
			goto cleanup;
		}

		token = parserutils_vector_iterate(vector, ctx);
	}

	/* Rewind context by one step if we consumed an unacceptable token */
	if (token != NULL)
		*ctx = *ctx - 1;

	/* Strip trailing whitespace */
	while (buffer->length > 0 && buffer->data[buffer->length - 1] == ' ')
		buffer->length--;

	/* Intern the buffer contents */
	lerror = lwc_intern_string((char *) buffer->data, buffer->length, &interned);
	if (lerror != lwc_error_ok) {
		error = css_error_from_lwc_error(lerror);
		goto cleanup;
	}

	*result = interned;

cleanup:
	parserutils_buffer_destroy(buffer);

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

/**
 * Parse a comma separated list, converting to bytecode
 *
 * \param c          Parsing context
 * \param vector     Vector of tokens to process
 * \param ctx        Pointer to vector iteration context
 * \param reserved   Callback to determine if an identifier is reserved
 * \param get_value  Callback to retrieve bytecode value for a token
 * \param style      Pointer to output style
 * \return CSS_OK      on success,
 *         CSS_INVALID if the input is invalid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *                 If the input is invalid, then \a *ctx remains unchanged.
 */
css_error css__comma_list_to_style(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		bool (*reserved)(css_language *c, const css_token *ident),
		css_code_t (*get_value)(css_language *c, const css_token *token, bool first),
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	int prev_ctx = orig_ctx;
	const css_token *token;
	bool first = true;
	css_error error = CSS_OK;

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	while (token != NULL) {
		if (token->type == CSS_TOKEN_IDENT) {
			css_code_t value = get_value(c, token, first);

			if (reserved(c, token) == false) {
				lwc_string *str = NULL;
				uint32_t snumber;

				*ctx = prev_ctx;

				error = css__ident_list_to_string(c, vector, ctx,
						reserved, &str);
				if (error != CSS_OK)
					goto cleanup;

				error = css__stylesheet_string_add(c->sheet,
						str, &snumber);
				if (error != CSS_OK)
					goto cleanup;

				error = css__stylesheet_style_append(result,
						value);
				if (error != CSS_OK)
					goto cleanup;

				error = css__stylesheet_style_append(result,
						snumber);
				if (error != CSS_OK)
					goto cleanup;
			} else {
				error = css__stylesheet_style_append(result,
						value);
				if (error != CSS_OK)
					goto cleanup;
			}
		} else if (token->type == CSS_TOKEN_STRING) {
			css_code_t value = get_value(c, token, first);
			uint32_t snumber;

			error = css__stylesheet_string_add(c->sheet,
					lwc_string_ref(token->idata), &snumber);
			if (error != CSS_OK)
				goto cleanup;

			error = css__stylesheet_style_append(result, value);
			if (error != CSS_OK)
				goto cleanup;

			error = css__stylesheet_style_append(result, snumber);
			if (error != CSS_OK)
				goto cleanup;
		} else {
			error = CSS_INVALID;
			goto cleanup;
		}

		consumeWhitespace(vector, ctx);

		token = parserutils_vector_peek(vector, *ctx);
		if (token != NULL && tokenIsChar(token, ',')) {
			parserutils_vector_iterate(vector, ctx);

			consumeWhitespace(vector, ctx);

			token = parserutils_vector_peek(vector, *ctx);
			if (token == NULL || (token->type != CSS_TOKEN_IDENT &&
					token->type != CSS_TOKEN_STRING)) {
				error = CSS_INVALID;
				goto cleanup;
			}
		} else {
			break;
		}

		first = false;

		prev_ctx = *ctx;

		token = parserutils_vector_iterate(vector, ctx);
	}

cleanup:
	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;
}

/******************************************************************************/

/* CALC
 *
 * calc( <calc-sum> )
 *
 * where
 * <calc-sum> = <calc-product> [ [ '+' | '-' ] <calc-product> ]*
 *
 * where
 * <calc-product> = <calc-value> [ '*' <calc-value> | '/' <number> ]*
 *
 * where
 * <calc-value> = <number> | <dimension> | <percentage> | ( <calc-sum> )
 *
 *
 * Once a calc() expression is parsed, it generates into the bytecode as
 * an opV where the V is VALUE_IS_CALC, then a unit kind which is the
 * expected resolved type for the calc, and a string index.  The string is
 * another kind of bytecode, essentially it's a sequence of stack machine
 * operations which are one of the calc_opcodes enum.  They are:
 *
 * * CALC_PUSH_NUMBER (N)
 *   - takes a css_fixed and pushes it onto the operand stack
 * * CALC_PUSH_VALUE (V)
 *   - takes a css_fixed and a unit, and pushes them
 * * CALC_{ADD,SUBTRACT,MULTIPLY,DIVIDE} (+ - * /)
 *   - pop two values, perform the operation, push the result
 * * CALC_FINISH (=)
 *   - pop the top value from the stack and return it.
 *
 * As an example:
 *
 * calc(10px + (4rem / 2)) =>
 *   V 10 px
 *   V 4 rem
 *   N 2
 *   /
 *   +
 *   =
 */

static css_error
css__parse_calc_sum(css_language *c,
		enum css_properties_e property,
		const parserutils_vector *vector, int *ctx,
		parserutils_buffer *result);

static css_error
css__parse_calc_function(css_language *c,
		enum css_properties_e property, const css_token *fn,
		const parserutils_vector *vector, int *ctx,
		parserutils_buffer *result);

static css_error
css__parse_calc_number(
		const parserutils_vector *vector, int *ctx,
		parserutils_buffer *result)
{
	const css_token *token;
	css_fixed num;
	size_t consumed;
	css_code_t push = CALC_PUSH_NUMBER;

	/* Consume the number token */
	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL || token->type != CSS_TOKEN_NUMBER) {
		return CSS_INVALID;
	}

	num = css__number_from_string((const uint8_t *)lwc_string_data(token->idata),
				lwc_string_length(token->idata), false, &consumed);

	if (consumed != lwc_string_length(token->idata)) {
		return CSS_INVALID;
	}

	return css_error_from_parserutils_error(
		parserutils_buffer_appendv(result, 2,
			&push, sizeof(push),
			&num, sizeof(num)
		)
	);
}

static css_error
css__parse_calc_value(css_language *c,
		enum css_properties_e property,
		const parserutils_vector *vector, int *ctx,
		parserutils_buffer *result)
{
	css_error error;
	int orig_ctx = *ctx;
	const css_token *token;

	/* On entry, we are already pointing at the value to parse, so peek it */
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		return CSS_INVALID;
	}

	if (tokenIsChar(token, '(')) {
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = css__parse_calc_sum(c, property, vector, ctx, result);
		if (error != CSS_OK) {
			return error;
		}

		token = parserutils_vector_peek(vector, *ctx);
		if (!tokenIsChar(token, ')')) {
			return CSS_INVALID;
		}
		/* Consume the close-paren to complete this value */
		parserutils_vector_iterate(vector, ctx);
	} else if (token->type == CSS_TOKEN_FUNCTION &&
			css__is_calc_function(c, token)) {
		/* calc(), min(), max(), clamp() inside an expression */
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		error = css__parse_calc_function(c, property, token, vector,
				ctx, result);
		if (error != CSS_OK)
			return error;
		token = parserutils_vector_peek(vector, *ctx);
		if (!tokenIsChar(token, ')'))
			return CSS_INVALID;
		parserutils_vector_iterate(vector, ctx);
	} else switch (token->type) {
	case CSS_TOKEN_NUMBER:
		error = css__parse_calc_number(vector, ctx, result);
		if (error != CSS_OK) {
			return error;
		}
		break;
	case CSS_TOKEN_DIMENSION: /* Fall through */
	case CSS_TOKEN_PERCENTAGE:
	{
		css_fixed length = 0;
		uint32_t unit = 0;
		css_code_t push = CALC_PUSH_VALUE;
		*ctx = orig_ctx;

		error = css__parse_unit_specifier(c, vector, ctx, UNIT_CALC_NUMBER, &length, &unit);
		if (error != CSS_OK) {
			*ctx = orig_ctx;
			return error;
		}

		if (!(unit & property_unit_mask[property])) {
			/* This unit is not valid for this property. */
			return CSS_INVALID;
		}

		error = css_error_from_parserutils_error(
			parserutils_buffer_appendv(result, 3,
				&push, sizeof(push),
				&length, sizeof(length),
				&unit, sizeof(unit)
			)
		);

	}
		break;

	default:
		error = CSS_INVALID;
		break;
	}

	consumeWhitespace(vector, ctx);
	return error;
}

/* Both this, and css_parse_calc_sum must stop when it encounters a close-paren.
 * If it hasn't had any useful tokens before that, it's an error.  It does not
 * need to restore ctx before returning an error but it does need to ensure that
 * the close paren has not been consumed
 */
static css_error
css__parse_calc_product(css_language *c,
		enum css_properties_e property,
		const parserutils_vector *vector, int *ctx,
		parserutils_buffer *result)
{
	css_error error = CSS_OK;
	const css_token *token;
	css_code_t operator;

	/* First parse a value */
	error = css__parse_calc_value(c, property, vector, ctx, result);
	if (error != CSS_OK) {
		return error;
	}

	do {
		/* What is our next token? */
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			error = CSS_INVALID;
			break;
		} else if (
				tokenIsChar(token, ')') ||
				tokenIsChar(token, ',') ||
				tokenIsChar(token, '+') ||
				tokenIsChar(token, '-'))
			break;
		else if (tokenIsChar(token, '*'))
			operator = CALC_MULTIPLY;
		else if (tokenIsChar(token, '/'))
			operator = CALC_DIVIDE;
		else {
			error = CSS_INVALID;
			break;
		}
		/* Consume that * or / now */
		parserutils_vector_iterate(vector, ctx);

		consumeWhitespace(vector, ctx);

		if (operator == CALC_MULTIPLY) {
			/* parse another value */
			error = css__parse_calc_value(c, property, vector,
					ctx, result);
		} else {
			error = css__parse_calc_number(vector, ctx, result);
		}
		if (error != CSS_OK)
			break;

		/* emit the multiplication/division operator */
		error = css_error_from_parserutils_error(
			parserutils_buffer_append(result, (const uint8_t *)&operator, sizeof(operator))
		);
	} while (1);
	/* We've fallen off, either we had an error or we're left with ')' */
	return error;
}


css_error
css__parse_calc_sum(css_language *c,
		enum css_properties_e property,
		const parserutils_vector *vector, int *ctx,
		parserutils_buffer *result)
{
	css_error error = CSS_OK;
	const css_token *token;
	css_code_t operator;

	/* First parse a product */
	error = css__parse_calc_product(c, property, vector, ctx, result);
	if (error != CSS_OK) {
		return error;
	}

	do {
		/* What is our next token? */
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL) {
			error = CSS_INVALID;
			break;
		} else if (tokenIsChar(token, ')') || tokenIsChar(token, ','))
			break;
		else if (tokenIsChar(token, '+'))
			operator = CALC_ADD;
		else if (tokenIsChar(token, '-'))
			operator = CALC_SUBTRACT;
		else {
			error = CSS_INVALID;
			break;
		}
		/* Consume that + or - now */
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);

		/* parse another product */
		error = css__parse_calc_product(c, property, vector, ctx, result);
		if (error != CSS_OK)
			break;

		/* emit the addition/subtraction operator */
		error = css_error_from_parserutils_error(
			parserutils_buffer_append(result, (const uint8_t *)&operator, sizeof(operator))
		);
	} while (1);
	/* We've fallen off, either we had an error or we're left with ')' */
	return error;
}

/* legacy-Windows port: is this token calc(), min(), max() or clamp()? */
bool css__is_calc_function(css_language *c, const css_token *token)
{
	bool match;
	const char *n;
	size_t len;

	if (token == NULL || token->type != CSS_TOKEN_FUNCTION)
		return false;
	if (lwc_string_caseless_isequal(token->idata, c->strings[CALC],
			&match) == lwc_error_ok && match)
		return true;
	n = lwc_string_data(token->idata);
	len = lwc_string_length(token->idata);
	return (len == 3 && (strncasecmp(n, "min", 3) == 0 ||
			strncasecmp(n, "max", 3) == 0)) ||
			(len == 5 && strncasecmp(n, "clamp", 5) == 0) ||
			(len == 12 && strncasecmp(n, "-webkit-calc", 12) == 0);
}

/* The arguments of fn, up to (not past) its ')'.  min(a, b, c) is
 * a b m c m; clamp(lo, v, hi) is max(lo, min(v, hi)): lo v hi m M. */
static css_error
css__parse_calc_function(css_language *c,
		enum css_properties_e property, const css_token *fn,
		const parserutils_vector *vector, int *ctx,
		parserutils_buffer *result)
{
	const char *n = lwc_string_data(fn->idata);
	size_t len = lwc_string_length(fn->idata);
	css_code_t op = CALC_MIN;
	css_error error;
	const css_token *token;
	int args = 0, want = 0;

	if (len == 3 && strncasecmp(n, "max", 3) == 0)
		op = CALC_MAX;
	else if (len == 5 && strncasecmp(n, "clamp", 5) == 0)
		want = 3;
	else if (!(len == 3 && strncasecmp(n, "min", 3) == 0))
		return css__parse_calc_sum(c, property, vector, ctx, result);

	for (;;) {
		error = css__parse_calc_sum(c, property, vector, ctx, result);
		if (error != CSS_OK)
			return error;
		args++;
		if (want == 0 && args > 1) {
			error = css_error_from_parserutils_error(
				parserutils_buffer_append(result,
					(const uint8_t *) &op, sizeof(op)));
			if (error != CSS_OK)
				return error;
		}
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (!tokenIsChar(token, ','))
			break;
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
	}
	if (want != 0) {
		css_code_t ops[2];
		if (args != want)
			return CSS_INVALID;
		ops[0] = CALC_MIN;
		ops[1] = CALC_MAX;
		return css_error_from_parserutils_error(
			parserutils_buffer_append(result,
				(const uint8_t *) ops, sizeof(ops)));
	}
	return CSS_OK;
}

/* Documented in utils.h */
css_error css__parse_calc(css_language *c,
		const parserutils_vector *vector, int *ctx,
		css_style *result,
		css_code_t OPV,
		uint32_t unit)
{
	int orig_ctx = *ctx;
	const css_token *token;
	css_error error = CSS_OK;
	css_style *calc_style = NULL;
	parserutils_buffer *calc_buffer = NULL;
	lwc_string *calc_expr = NULL;
	uint32_t expr_index = 0;
	css_code_t finish = CALC_FINISH;
	enum css_properties_e property = getOpcode(OPV);

	consumeWhitespace(vector, ctx);

	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}

	if (parserutils_buffer_create(&calc_buffer) != PARSERUTILS_OK) {
		/* Since &calc_buffer is valid, the only error case is NONMEM */
		*ctx = orig_ctx;
		return CSS_NOMEM;
	}

	error = css__stylesheet_style_create(c->sheet, &calc_style);
	if (error != CSS_OK)
		goto cleanup;

	error = css__stylesheet_style_append(calc_style, OPV);
	if (error != CSS_OK)
		goto cleanup;

	error = css__stylesheet_style_append(calc_style, (css_code_t) unit);
	if (error != CSS_OK)
		goto cleanup;

	/* The function token has been read already: calc(), min()... */
	{
		const css_token *fn = parserutils_vector_peek(vector,
				orig_ctx - 1);
		if (fn != NULL && fn->type == CSS_TOKEN_FUNCTION)
			error = css__parse_calc_function(c, property, fn,
					vector, ctx, calc_buffer);
		else
			error = css__parse_calc_sum(c, property, vector, ctx,
					calc_buffer);
	}
	if (error != CSS_OK)
		goto cleanup;

	consumeWhitespace(vector, ctx);
	token = parserutils_vector_peek(vector, *ctx);
	if (!tokenIsChar(token, ')')) {
		/* If we don't get a close-paren, give up now */
		error = CSS_INVALID;
		goto cleanup;
	}

	/* Append the indicator that the calc is finished */
	error = css_error_from_parserutils_error(
		parserutils_buffer_append(calc_buffer, (const uint8_t *)&finish, sizeof(finish))
	);
	if (error != CSS_OK)
		goto cleanup;

	/* Swallow that close paren */
	parserutils_vector_iterate(vector, ctx);

	/* netsurf-win9x port: a box size or flex-basis calc() of numbers
	 * alone ("calc(0)", "calc(3 - 3)") is a <number>, not a length, and
	 * so invalid (CSS Values 4 10.9; flex-invalid.html) */
	switch (property) {
	case CSS_PROP_FLEX_BASIS:
	case CSS_PROP_WIDTH: case CSS_PROP_HEIGHT:
	case CSS_PROP_MIN_WIDTH: case CSS_PROP_MIN_HEIGHT:
	case CSS_PROP_MAX_WIDTH: case CSS_PROP_MAX_HEIGHT:
	{
		int i;
		bool dim = false;

		for (i = orig_ctx; i < *ctx && !dim; i++) {
			const css_token *t = parserutils_vector_peek(vector, i);
			if (t != NULL && (t->type == CSS_TOKEN_DIMENSION ||
					t->type == CSS_TOKEN_PERCENTAGE))
				dim = true;
		}
		if (!dim) {
			error = CSS_INVALID;
			goto cleanup;
		}
		break;
	}
	default:
		break;
	}

	/* Create the lwc string representing the calculation and store it in */
	error = css_error_from_lwc_error(
		lwc_intern_string((const char *)calc_buffer->data, calc_buffer->length, &calc_expr)
	);
	if (error != CSS_OK)
		goto cleanup;

	/* This always takes ownership of calc_expr, so we should not use after this */
	error = css__stylesheet_string_add(calc_style->sheet, calc_expr, &expr_index);
	if (error != CSS_OK)
		goto cleanup;

	error = css__stylesheet_style_append(calc_style,
			(css_code_t) expr_index);
	if (error != CSS_OK) {
		goto cleanup;
	}

	error = css__stylesheet_merge_style(result, calc_style);
cleanup:
	css__stylesheet_style_destroy(calc_style);
	parserutils_buffer_destroy(calc_buffer);
	/* We do not need to clean up calc_expr, it will never leak */
	if (error != CSS_OK) {
		*ctx = orig_ctx;
	}

	return error;
}
