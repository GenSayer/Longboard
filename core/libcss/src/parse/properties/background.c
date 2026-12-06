/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *		  http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#include <assert.h>
#include <string.h>
#include <strings.h>

#include "bytecode/bytecode.h"
#include "bytecode/opcodes.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"

/**
 * Parse background
 *
 * \param c	  Parsing context
 * \param vector  Vector of tokens to process
 * \param ctx	  Pointer to vector iteration context
 * \param result  Pointer to location to receive resulting style
 * \return CSS_OK on success,
 *	   CSS_NOMEM on memory exhaustion,
 *	   CSS_INVALID if the input is not valid
 *
 * Post condition: \a *ctx is updated with the next token to process
 *		   If the input is invalid, then \a *ctx remains unchanged.
 */
/* legacy-Windows port: background-clip and background-origin */

/* A box keyword's bytecode value, or -1; "text" only if allowed */
static int bg_box_value(const css_token *t, bool allow_text)
{
	const char *s;
	size_t len;

	if (t == NULL || t->type != CSS_TOKEN_IDENT)
		return -1;
	s = lwc_string_data(t->idata);
	len = lwc_string_length(t->idata);
	if (len == 10 && strncasecmp(s, "border-box", 10) == 0)
		return BACKGROUND_CLIP_BORDER_BOX;
	if (len == 11 && strncasecmp(s, "padding-box", 11) == 0)
		return BACKGROUND_CLIP_PADDING_BOX;
	if (len == 11 && strncasecmp(s, "content-box", 11) == 0)
		return BACKGROUND_CLIP_CONTENT_BOX;
	if (allow_text && len == 4 && strncasecmp(s, "text", 4) == 0)
		return BACKGROUND_CLIP_TEXT;
	return -1;
}

/* box# : only the first layer is kept, as for the other properties */
static css_error parse_bg_box(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result, opcode_t op, bool allow_text)
{
	int32_t orig_ctx = *ctx;
	const css_token *token;
	enum flag_value flag_value;
	css_error error;
	int v;

	token = parserutils_vector_iterate(vector, ctx);
	if (token == NULL)
		return CSS_INVALID;
	flag_value = get_css_flag_value(c, token);
	if (flag_value != FLAG_VALUE__NONE)
		return css_stylesheet_style_flag_value(result, flag_value, op);

	v = bg_box_value(token, allow_text);
	if (v < 0) {
		*ctx = orig_ctx;
		return CSS_INVALID;
	}
	for (;;) {
		int32_t save = *ctx;
		consumeWhitespace(vector, ctx);
		token = parserutils_vector_peek(vector, *ctx);
		if (token == NULL || !tokenIsChar(token, ',')) {
			*ctx = save;
			break;
		}
		parserutils_vector_iterate(vector, ctx);
		consumeWhitespace(vector, ctx);
		if (bg_box_value(parserutils_vector_iterate(vector, ctx),
				allow_text) < 0) {
			*ctx = orig_ctx;
			return CSS_INVALID;
		}
	}
	error = css__stylesheet_style_appendOPV(result, op, 0, (uint16_t) v);
	if (error != CSS_OK)
		*ctx = orig_ctx;
	return error;
}

css_error css__parse_background_clip(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return parse_bg_box(c, vector, ctx, result, CSS_PROP_BACKGROUND_CLIP,
			true);
}

css_error css__parse_background_origin(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	return parse_bg_box(c, vector, ctx, result,
			CSS_PROP_BACKGROUND_ORIGIN, false);
}

css_error css__parse_background(css_language *c,
		const parserutils_vector *vector, int32_t *ctx,
		css_style *result)
{
	int32_t orig_ctx = *ctx;
	int prev_ctx;
	const css_token *token;
	css_error error = CSS_OK;
	bool attachment = true;
	bool color = true;
	bool image = true;
	bool position = true;
	bool repeat = true;
	bool size = true;
	int nbox = 0, origin_v = BACKGROUND_ORIGIN_PADDING_BOX;
	int clip_v = BACKGROUND_CLIP_BORDER_BOX;
	css_style * attachment_style;
	css_style * color_style;
	css_style * image_style;
	css_style * position_style;
	css_style * repeat_style;
	css_style * size_style;
	enum flag_value flag_value;

	/* Firstly, handle inherit */
	token = parserutils_vector_peek(vector, *ctx);
	if (token == NULL)
		return CSS_INVALID;

	flag_value = get_css_flag_value(c, token);

	if (flag_value != FLAG_VALUE__NONE) {
		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_BACKGROUND_ATTACHMENT);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_BACKGROUND_COLOR);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_BACKGROUND_IMAGE);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_BACKGROUND_POSITION);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_BACKGROUND_REPEAT);
		if (error != CSS_OK)
			return error;

		error = css_stylesheet_style_flag_value(result, flag_value,
				CSS_PROP_BACKGROUND_SIZE);
		if (error == CSS_OK)
			error = css_stylesheet_style_flag_value(result,
					flag_value, CSS_PROP_BACKGROUND_CLIP);
		if (error == CSS_OK)
			error = css_stylesheet_style_flag_value(result,
					flag_value, CSS_PROP_BACKGROUND_ORIGIN);
		if (error == CSS_OK)
			parserutils_vector_iterate(vector, ctx);

		return error;
	}

	/* allocate styles */
	error = css__stylesheet_style_create(c->sheet, &attachment_style);
	if (error != CSS_OK)
		return error;

	error = css__stylesheet_style_create(c->sheet, &color_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(attachment_style);
		return error;
	}

	error = css__stylesheet_style_create(c->sheet, &image_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(attachment_style);
		css__stylesheet_style_destroy(color_style);
		return error;
	}

	error = css__stylesheet_style_create(c->sheet, &position_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(attachment_style);
		css__stylesheet_style_destroy(color_style);
		css__stylesheet_style_destroy(image_style);
		return error;
	}

	error = css__stylesheet_style_create(c->sheet, &repeat_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(attachment_style);
		css__stylesheet_style_destroy(color_style);
		css__stylesheet_style_destroy(image_style);
		css__stylesheet_style_destroy(position_style);
		return error;
	}

	error = css__stylesheet_style_create(c->sheet, &size_style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(attachment_style);
		css__stylesheet_style_destroy(color_style);
		css__stylesheet_style_destroy(image_style);
		css__stylesheet_style_destroy(position_style);
		css__stylesheet_style_destroy(repeat_style);
		return error;
	}

	/* Attempt to parse the various longhand properties */
	do {
		prev_ctx = *ctx;
		error = CSS_OK;

		if (is_css_inherit(c, token)) {
			error = CSS_INVALID;
			goto css__parse_background_cleanup;
		}

		/* Try each property parser in turn, but only if we
		 * haven't already got a value for this property.
		 * A box keyword is the origin and the clip; a second one
		 * is the clip.
		 */
		token = parserutils_vector_peek(vector, *ctx);
		if (nbox < 2 && bg_box_value(token, true) >= 0) {
			int v = bg_box_value(token, true);
			parserutils_vector_iterate(vector, ctx);
			if (v == BACKGROUND_CLIP_TEXT) {
				clip_v = v;
				nbox = 2;
			} else {
				if (nbox == 0)
					origin_v = v;
				clip_v = v;
				nbox++;
			}
		} else if ((attachment) &&
		    (error = css__parse_background_attachment(c, vector, ctx,
					    attachment_style)) == CSS_OK) {
			attachment = false;
		} else if ((color) &&
			   (error = css__parse_background_color(c, vector, ctx,
					    color_style)) == CSS_OK) {
			color = false;
		} else if ((image) &&
			   (error = css__parse_background_image(c, vector, ctx,
					    image_style)) == CSS_OK) {
			image = false;
		} else if ((position) &&
			   (error = css__parse_background_position(c, vector, ctx,
					position_style)) == CSS_OK) {
			position = false;

			/* position / size */
			consumeWhitespace(vector, ctx);
			token = parserutils_vector_peek(vector, *ctx);
			if (token != NULL && tokenIsChar(token, '/')) {
				parserutils_vector_iterate(vector, ctx);
				consumeWhitespace(vector, ctx);
				error = css__parse_background_size(c, vector,
						ctx, size_style);
				size = false;
			}
		} else if ((repeat) &&
			   (error = css__parse_background_repeat(c, vector, ctx,
					repeat_style)) == CSS_OK) {
			repeat = false;
		}

		if (error == CSS_OK) {
			consumeWhitespace(vector, ctx);

			token = parserutils_vector_peek(vector, *ctx);

			/* Only the first of several layers is kept */
			if (token != NULL && tokenIsChar(token, ',')) {
				do {
					parserutils_vector_iterate(vector, ctx);
					token = parserutils_vector_peek(
							vector, *ctx);
				} while (token != NULL &&
						tokenIsChar(token, '!') == false);
				token = NULL;
			}
		} else {
			/* Forcibly cause loop to exit */
			token = NULL;
		}
	} while (*ctx != prev_ctx && token != NULL);

	if (size) {
		error = css__stylesheet_style_appendOPV(size_style,
				CSS_PROP_BACKGROUND_SIZE, 0,
				BACKGROUND_SIZE_AUTO);
		if (error != CSS_OK)
			goto css__parse_background_cleanup;
	}

	if (attachment) {
		error = css__stylesheet_style_appendOPV(attachment_style,
				CSS_PROP_BACKGROUND_ATTACHMENT, 0,
				BACKGROUND_ATTACHMENT_SCROLL);
		if (error != CSS_OK)
			goto css__parse_background_cleanup;
	}

	if (color) {
		error = css__stylesheet_style_appendOPV(color_style,
				CSS_PROP_BACKGROUND_COLOR, 0,
				BACKGROUND_COLOR_TRANSPARENT);
		if (error != CSS_OK)
			goto css__parse_background_cleanup;
	}

	if (image) {
		error = css__stylesheet_style_appendOPV(image_style,
				CSS_PROP_BACKGROUND_IMAGE,
				0, BACKGROUND_IMAGE_NONE);
		if (error != CSS_OK)
			goto css__parse_background_cleanup;
	}

	if (position) {
		error = css__stylesheet_style_appendOPV(position_style,
				CSS_PROP_BACKGROUND_POSITION,
				0, BACKGROUND_POSITION_HORZ_LEFT |
				BACKGROUND_POSITION_VERT_TOP);
		if (error != CSS_OK)
			goto css__parse_background_cleanup;
	}

	if (repeat) {
		error = css__stylesheet_style_appendOPV(repeat_style,
				CSS_PROP_BACKGROUND_REPEAT,
				0, BACKGROUND_REPEAT_REPEAT);
		if (error != CSS_OK)
			goto css__parse_background_cleanup;
	}

	error = css__stylesheet_style_appendOPV(attachment_style,
			CSS_PROP_BACKGROUND_ORIGIN, 0, (uint16_t) origin_v);
	if (error == CSS_OK)
		error = css__stylesheet_style_appendOPV(attachment_style,
				CSS_PROP_BACKGROUND_CLIP, 0, (uint16_t) clip_v);
	if (error != CSS_OK)
		goto css__parse_background_cleanup;

	error = css__stylesheet_merge_style(result, attachment_style);
	if (error != CSS_OK)
		goto css__parse_background_cleanup;

	error = css__stylesheet_merge_style(result, color_style);
	if (error != CSS_OK)
		goto css__parse_background_cleanup;

	error = css__stylesheet_merge_style(result, image_style);
	if (error != CSS_OK)
		goto css__parse_background_cleanup;

	error = css__stylesheet_merge_style(result, position_style);
	if (error != CSS_OK)
		goto css__parse_background_cleanup;

	error = css__stylesheet_merge_style(result, repeat_style);
	if (error != CSS_OK)
		goto css__parse_background_cleanup;

	error = css__stylesheet_merge_style(result, size_style);

css__parse_background_cleanup:
	css__stylesheet_style_destroy(attachment_style);
	css__stylesheet_style_destroy(color_style);
	css__stylesheet_style_destroy(image_style);
	css__stylesheet_style_destroy(position_style);
	css__stylesheet_style_destroy(repeat_style);
	css__stylesheet_style_destroy(size_style);

	if (error != CSS_OK)
		*ctx = orig_ctx;

	return error;


}






