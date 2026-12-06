/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#ifndef libcss_computed_h_
#define libcss_computed_h_

#ifdef __cplusplus
extern "C"
{
#endif

#include <libwapcaplet/libwapcaplet.h>

#include <libcss/errors.h>
#include <libcss/functypes.h>
#include <libcss/properties.h>
#include <libcss/types.h>
#include <libcss/unit.h>

struct css_hint;
struct css_select_handler;

typedef struct css_computed_counter {
	lwc_string *name;
	css_fixed value;
} css_computed_counter;

typedef struct css_computed_clip_rect {
	css_fixed top;
	css_fixed right;
	css_fixed bottom;
	css_fixed left;

	css_unit tunit;
	css_unit runit;
	css_unit bunit;
	css_unit lunit;

	bool top_auto;
	bool right_auto;
	bool bottom_auto;
	bool left_auto;
} css_computed_clip_rect;

enum css_computed_content_type {
	CSS_COMPUTED_CONTENT_NONE		= 0,
	CSS_COMPUTED_CONTENT_STRING		= 1,
	CSS_COMPUTED_CONTENT_URI		= 2,
	CSS_COMPUTED_CONTENT_COUNTER		= 3,
	CSS_COMPUTED_CONTENT_COUNTERS		= 4,
	CSS_COMPUTED_CONTENT_ATTR		= 5,
	CSS_COMPUTED_CONTENT_OPEN_QUOTE		= 6,
	CSS_COMPUTED_CONTENT_CLOSE_QUOTE	= 7,
	CSS_COMPUTED_CONTENT_NO_OPEN_QUOTE	= 8,
	CSS_COMPUTED_CONTENT_NO_CLOSE_QUOTE	= 9
};

typedef struct css_computed_content_item {
	uint8_t type;
	union {
		lwc_string *string;
		lwc_string *uri;
		lwc_string *attr;
		struct {
			lwc_string *name;
			uint8_t style;
		} counter;
		struct {
			lwc_string *name;
			lwc_string *sep;
			uint8_t style;
		} counters;
	} data;
} css_computed_content_item;

css_error css_computed_style_destroy(css_computed_style *style);

/**
 * Whether two computed styles are equal apart from properties that only
 * change how boxes are painted (colours, outline, text decoration,
 * shadows, opacity, visibility, cursor, background position and repeat),
 * so a box tree built for one can be repainted with the other without
 * layout. (Added by the legacy-Windows port.)
 */
bool css_computed_style_equal_but_paint(const css_computed_style *a,
		const css_computed_style *b);

css_error css_computed_style_compose(
		const css_computed_style *restrict parent,
		const css_computed_style *restrict child,
		const css_unit_ctx *unit_ctx,
		css_computed_style **restrict result);

/******************************************************************************
 * speciality formatters                                                      *
 ******************************************************************************/

/**
 * Format a value into a text string controled by a list style
 *
 * \param[in] style The computed style to use for formatting
 * \param[in] value The value to format
 * \param[out] buffer The buffer to recive the formatted result
 * \param[in] buffer_length The length of the buffer
 * \param[out] format_length The complete length of the formatted result which
 *                             may exceed buffer_length in which case the
 *                             buffer data will not be complete.
 * \return CSS_OK on success and the buffer and format_length updated
 */
css_error css_computed_format_list_style(
		const css_computed_style *style,
		int value,
		char *buffer,
		size_t buffer_length,
		size_t *format_length);

/**
 * Format a counter value in the given list style type (CSS_LIST_STYLE_TYPE_*),
 * as css_computed_format_list_style does with a style's list-style-type.
 */
css_error css_format_counter(
		uint8_t list_style_type,
		int value,
		char *buffer,
		size_t buffer_length,
		size_t *format_length);

/******************************************************************************
 * Property accessors                                                         *
 ******************************************************************************/

uint8_t css_computed_letter_spacing(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_outline_color(
		const css_computed_style *style, css_color *color);

uint8_t css_computed_outline_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_spacing(
		const css_computed_style *style,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit);

uint8_t css_computed_word_spacing(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_counter_increment(
		const css_computed_style *style,
		const css_computed_counter **counters);

uint8_t css_computed_counter_reset(
		const css_computed_style *style,
		const css_computed_counter **counters);

uint8_t css_computed_cursor(
		const css_computed_style *style,
		lwc_string ***urls);

uint8_t css_computed_clip(
		const css_computed_style *style,
		css_computed_clip_rect *rect);

uint8_t css_computed_content(
		const css_computed_style *style,
		const css_computed_content_item **content);

uint8_t css_computed_vertical_align(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_font_size(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_top_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_right_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_bottom_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_left_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_background_image(
		const css_computed_style *style,
		lwc_string **url);

uint8_t css_computed_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_list_style_image(
		const css_computed_style *style,
		lwc_string **url);

uint8_t css_computed_quotes(
		const css_computed_style *style,
		lwc_string ***quotes);

uint8_t css_computed_top(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_right(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_bottom(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_left(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_border_top_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_border_right_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_border_bottom_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_border_left_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_box_sizing(
		const css_computed_style *style);

uint8_t css_computed_height(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_line_height(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_background_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_z_index(
		const css_computed_style *style,
		int32_t *z_index);

uint8_t css_computed_margin_top(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_margin_right(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_margin_bottom(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_margin_left(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_background_attachment(
		const css_computed_style *style);

uint8_t css_computed_border_collapse(
		const css_computed_style *style);

uint8_t css_computed_caption_side(
		const css_computed_style *style);

uint8_t css_computed_direction(
		const css_computed_style *style);

uint8_t css_computed_max_height(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_max_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

/**
 * Get the width property value in device pixels.
 *
 * \note  If available_px is set to a negative number (invalid) then,
 *        if the computation would have required a valid available
 *        width, it will return CSS_WIDTH_AUTO.
 *
 * This will resolve `calc()` expressions to used values.
 *
 * \param[in]  style         A computed style.
 * \param[in]  unit_ctx      Unit conversion context.
 * \param[in]  available_px  The available width in pixels.
 * \param[out] px_out        Returns width in pixels if and only if the
 *                           call returns CSS_WIDTH_SET.
 * \return CSS_WIDTH_SET or CSS_WIDTH_AUTO.
 */
/**
 * Resolve a calc() returned by a length getter (top, right, bottom, left,
 * height, min-/max-width/height, margin-*, padding-*) as unit
 * CSS_UNIT_CALC, whose length is then this code, against the size its
 * percentages refer to.
 *
 * \param[in]  style         The computed style the value came from.
 * \param[in]  unit_ctx      Unit conversion context.
 * \param[in]  available_px  What 100% is, in pixels (0 for the absolute
 *                           part only).
 * \param[in]  code          The length the getter returned.
 * \param[out] px_out        The value in pixels, on CSS_OK.
 * \return CSS_OK, or an error if the code or expression is unusable.
 */
css_error css_computed_calc_px(const css_computed_style *style,
		const css_unit_ctx *unit_ctx, int available_px,
		css_fixed code, int *px_out);

uint8_t css_computed_width_px(
		const css_computed_style *style,
		const css_unit_ctx *unit_ctx,
		int available_px,
		int *px_out);

/**
 * Get width's intrinsic keyword: CSS_WIDTH_MIN_CONTENT, _MAX_CONTENT or
 * _FIT_CONTENT, or 0 for anything else.
 */
uint8_t css_computed_width_keyword(const css_computed_style *style);

uint8_t css_computed_width(const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_empty_cells(
		const css_computed_style *style);

uint8_t css_computed_float(
		const css_computed_style *style);

uint8_t css_computed_writing_mode(
		const css_computed_style *style);

uint8_t css_computed_font_style(
		const css_computed_style *style);

uint8_t css_computed_min_height(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_min_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);
uint8_t css_computed_min_width_specified(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_background_repeat(
		const css_computed_style *style);

uint8_t css_computed_clear(
		const css_computed_style *style);

uint8_t css_computed_padding_top(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_padding_right(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_padding_bottom(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_padding_left(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_overflow_x(
		const css_computed_style *style);

uint8_t css_computed_overflow_y(
		const css_computed_style *style);

uint8_t css_computed_position(
		const css_computed_style *style);

uint8_t css_computed_opacity(
		const css_computed_style *style,
		css_fixed *opacity);

uint8_t css_computed_fill_opacity(
		const css_computed_style *style,
		css_fixed *fill_opacity);

uint8_t css_computed_stroke_opacity(
		const css_computed_style *style,
		css_fixed *stroke_opacity);

uint8_t css_computed_text_transform(
		const css_computed_style *style);

uint8_t css_computed_text_indent(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_white_space(
		const css_computed_style *style);

uint8_t css_computed_background_position(
		const css_computed_style *style,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit);

uint8_t css_computed_break_after(
		const css_computed_style *style);

uint8_t css_computed_break_before(
		const css_computed_style *style);

uint8_t css_computed_break_inside(
		const css_computed_style *style);

/* netsurf-win9x port: line-clamp (CSS_LINE_CLAMP_SET: *count lines) */
uint8_t css_computed_line_clamp(
		const css_computed_style *style,
		int32_t *line_clamp);

uint8_t css_computed_column_count(
		const css_computed_style *style,
		int32_t *column_count);

uint8_t css_computed_column_fill(
		const css_computed_style *style);

uint8_t css_computed_column_gap(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_column_rule_color(
		const css_computed_style *style,
		css_color *color);

uint8_t css_computed_column_rule_style(
		const css_computed_style *style);

uint8_t css_computed_column_rule_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_column_span(
		const css_computed_style *style);

uint8_t css_computed_column_width(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_row_gap(
		const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_display(
		const css_computed_style *style, bool root);

uint8_t css_computed_display_static(
		const css_computed_style *style);

uint8_t css_computed_font_variant(
		const css_computed_style *style);

uint8_t css_computed_text_decoration(
		const css_computed_style *style);

uint8_t css_computed_font_family(
		const css_computed_style *style,
		lwc_string ***names);

uint8_t css_computed_border_top_style(
		const css_computed_style *style);

uint8_t css_computed_border_right_style(
		const css_computed_style *style);

uint8_t css_computed_border_bottom_style(
		const css_computed_style *style);

uint8_t css_computed_border_left_style(
		const css_computed_style *style);

uint8_t css_computed_font_weight(
		const css_computed_style *style);

uint8_t css_computed_list_style_type(
		const css_computed_style *style);

uint8_t css_computed_outline_style(
		const css_computed_style *style);

uint8_t css_computed_table_layout(
		const css_computed_style *style);

uint8_t css_computed_unicode_bidi(
		const css_computed_style *style);

uint8_t css_computed_visibility(
		const css_computed_style *style);

uint8_t css_computed_list_style_position(
		const css_computed_style *style);

uint8_t css_computed_text_align(
		const css_computed_style *style);

uint8_t css_computed_page_break_after(
		const css_computed_style *style);

uint8_t css_computed_page_break_before(
		const css_computed_style *style);

uint8_t css_computed_page_break_inside(
		const css_computed_style *style);

uint8_t css_computed_orphans(
		const css_computed_style *style,
		int32_t *orphans);

uint8_t css_computed_widows(
		const css_computed_style *style,
		int32_t *widows);

uint8_t css_computed_align_content(
		const css_computed_style *style);

uint8_t css_computed_align_items(
		const css_computed_style *style);

uint8_t css_computed_align_self(
		const css_computed_style *style);

uint8_t css_computed_flex_basis(
		const css_computed_style *style,
		css_fixed *length,
		css_unit *unit);

uint8_t css_computed_flex_direction(
		const css_computed_style *style);

uint8_t css_computed_flex_grow(
		const css_computed_style *style,
		css_fixed *number);

uint8_t css_computed_flex_shrink(
		const css_computed_style *style,
		css_fixed *number);

uint8_t css_computed_flex_wrap(
		const css_computed_style *style);

uint8_t css_computed_justify_content(
		const css_computed_style *style);

uint8_t css_computed_background_size(
		const css_computed_style *style,
		css_fixed *width, css_unit *width_unit,
		css_fixed *height, css_unit *height_unit);

uint8_t css_computed_aspect_ratio(
		const css_computed_style *style,
		css_fixed *ratio);

uint8_t css_computed_overflow_wrap(const css_computed_style *style);

uint8_t css_computed_word_break(const css_computed_style *style);

uint8_t css_computed_text_overflow(const css_computed_style *style);

uint8_t css_computed_object_fit(const css_computed_style *style);

uint8_t css_computed_appearance(const css_computed_style *style);

/**
 * Get a corner's border radius (circular).
 *
 * \param corner  0 top left, 1 top right, 2 bottom right, 3 bottom left
 */
uint8_t css_computed_border_radius(const css_computed_style *style,
		int corner, css_fixed *length, css_unit *unit);

/** Most box-shadows kept for a box */
#define CSS_BOX_SHADOW_MAX 4

/** One box-shadow */
typedef struct css_box_shadow {
	css_fixed x, y, blur, spread;
	uint8_t ux, uy, ublur, uspread;	/**< css_unit of each */
	uint8_t inset;
	uint8_t current_color;		/**< colour is currentColor */
	uint8_t pad[2];
	css_color color;
} css_box_shadow;

/**
 * Get box-shadow: CSS_BOX_SHADOW_NONE, or _SET with the list in
 * \a list for css_box_shadows_read().
 */
uint8_t css_computed_box_shadow(const css_computed_style *style,
		lwc_string **list);
int css_box_shadows_read(lwc_string *list, css_box_shadow *out, int max);

/**
 * Get text-shadow: CSS_BOX_SHADOW_NONE, or _SET with a list read by
 * css_box_shadows_read() (spread is 0 and inset unset).
 */
uint8_t css_computed_text_shadow(const css_computed_style *style,
		lwc_string **list);

/**
 * Get mask-image (also read as -webkit-mask-image): the URL in \a url, or
 * NULL for none. Only url() masks are kept.
 */
uint8_t css_computed_background_clip(const css_computed_style *style);
uint8_t css_computed_background_origin(const css_computed_style *style);
uint8_t css_computed_outline_offset(const css_computed_style *style,
		css_fixed *length, css_unit *unit);
uint8_t css_computed_text_decoration_color(const css_computed_style *style,
		css_color *color);
uint8_t css_computed_text_decoration_style(const css_computed_style *style);
uint8_t css_computed_text_decoration_thickness(
		const css_computed_style *style, css_fixed *length,
		css_unit *unit);
uint8_t css_computed_text_underline_offset(const css_computed_style *style,
		css_fixed *length, css_unit *unit);

uint8_t css_computed_mask_image(const css_computed_style *style,
		lwc_string **url);

#define CSS_GRADIENT_MAX_STOPS 8

enum css_gradient_kind {
	CSS_GRADIENT_LINEAR = 0,
	CSS_GRADIENT_RADIAL = 1
};

enum css_gradient_shape {
	CSS_GRADIENT_ELLIPSE = 0,
	CSS_GRADIENT_CIRCLE = 1
};

typedef struct css_gradient_stop {
	css_color color;
	css_fixed pos;
	uint8_t unit;		/**< css_unit of pos */
	uint8_t has_pos;
	uint8_t pad[2];
} css_gradient_stop;

/** A gradient, from background-image */
typedef struct css_gradient {
	uint8_t kind;		/**< css_gradient_kind */
	uint8_t shape;		/**< css_gradient_shape */
	uint8_t repeating;
	uint8_t count;		/**< stops used */
	int16_t angle;		/**< degrees, 0 = towards the top */
	uint8_t pad[2];
	css_gradient_stop stops[CSS_GRADIENT_MAX_STOPS];
} css_gradient;

/**
 * Read a gradient: the string css_computed_background_image() gives
 * with CSS_BACKGROUND_IMAGE_GRADIENT.
 *
 * \return false if it is not a gradient
 */
bool css_gradient_read(lwc_string *data, css_gradient *out);

#define CSS_TRANSFORM_MAX 8

enum css_transform_kind {
	CSS_TRANSFORM_TRANSLATE = 1,	/**< x, y: lengths or % of the box */
	CSS_TRANSFORM_SCALE = 2,	/**< x, y: numbers */
	CSS_TRANSFORM_OTHER = 3,	/**< not applied (rotate3d...) */
	CSS_TRANSFORM_ROTATE = 4,	/**< x: degrees, clockwise */
	CSS_TRANSFORM_SKEW = 5,		/**< x, y: degrees */
	CSS_TRANSFORM_MATRIX_AB = 6,	/**< x, y: a, b of matrix(a,b,c,d,..) */
	CSS_TRANSFORM_MATRIX_CD = 7	/**< x, y: c, d; follows MATRIX_AB */
};

/** One transform function.  matrix(a,b,c,d,e,f) comes as translate(e,f)
 * then MATRIX_AB and MATRIX_CD; the 3D functions come as their effect
 * seen face on: rotateX(a) as scale(1, cos a), rotateY(a) as
 * scale(cos a, 1), translate3d and scale3d without z, rotateZ as rotate,
 * matrix3d as its 2D part, perspective and translateZ as nothing. */
typedef struct css_transform_op {
	css_fixed x, y;
	uint8_t kind;
	uint8_t ux, uy;		/**< css_unit, for translate */
	uint8_t pad;
} css_transform_op;

uint8_t css_computed_transform(const css_computed_style *style,
		lwc_string **list);
/** The individual translate, rotate and scale properties: each none, or
 * a transform list of one function (read with css_transform_read).
 * They apply in that order, before transform. */
uint8_t css_computed_translate(const css_computed_style *style,
		lwc_string **list);
uint8_t css_computed_rotate(const css_computed_style *style,
		lwc_string **list);
uint8_t css_computed_scale(const css_computed_style *style,
		lwc_string **list);
/** transform-origin: none (the initial 50% 50%) or one translate op
 * whose x and y are the origin */
uint8_t css_computed_transform_origin(const css_computed_style *style,
		lwc_string **list);
int css_transform_read(lwc_string *list, css_transform_op *out, int max);

/* legacy-Windows port: filter */
#define CSS_FILTER_MAX 8

enum css_filter_kind {
	CSS_FILTER_OP_BLUR = 1,		/**< amount: a length (unit) */
	CSS_FILTER_OP_BRIGHTNESS = 2,	/**< amount: a number, 1 = none */
	CSS_FILTER_OP_CONTRAST = 3,
	CSS_FILTER_OP_GRAYSCALE = 4,	/**< amount: 0 to 1 */
	CSS_FILTER_OP_HUE_ROTATE = 5,	/**< amount: degrees */
	CSS_FILTER_OP_INVERT = 6,
	CSS_FILTER_OP_OPACITY = 7,
	CSS_FILTER_OP_SATURATE = 8,
	CSS_FILTER_OP_SEPIA = 9,
	CSS_FILTER_OP_OTHER = 10	/**< url(), drop-shadow(): not applied */
};

typedef struct css_filter_op {
	css_fixed amount;
	uint8_t kind;
	uint8_t unit;		/**< css_unit, for blur */
	uint8_t pad[2];
} css_filter_op;

uint8_t css_computed_filter(const css_computed_style *style,
		lwc_string **list);
int css_filter_read(lwc_string *list, css_filter_op *out, int max);
uint8_t css_computed_pointer_events(const css_computed_style *style);

uint8_t css_computed_object_position(
		const css_computed_style *style,
		css_fixed *hlength, css_unit *hunit,
		css_fixed *vlength, css_unit *vunit);

/** Sizing of one grid track */
enum css_grid_track_kind {
	CSS_GRID_TRACK_FR		= 1, /**< value in fr */
	CSS_GRID_TRACK_LENGTH		= 2, /**< value in unit, maybe % */
	CSS_GRID_TRACK_AUTO		= 3, /**< content sized */
	CSS_GRID_TRACK_MINMAX_FR	= 4, /**< 1fr over a floor of value */
	CSS_GRID_TRACK_AUTO_REPEAT	= 5  /**< the value next tracks repeat
					      to fill the container */
};

typedef struct css_grid_track {
	css_fixed value;
	uint8_t kind;
	uint8_t unit;	/**< a css_unit */
	/** zero, except for CSS_GRID_TRACK_MINMAX_FR: its flex factor,
	 * 8.8 fixed point, low byte first (0 means 1fr) */
	uint8_t pad[2];
} css_grid_track;

/**
 * Copy a grid track list out of its computed form
 *
 * \param tracks  From css_computed_grid_template_columns() or _rows()
 * \param out     Receives the tracks
 * \param max     Size of \a out
 * \return the number of tracks copied
 */
int css_grid_tracks_read(lwc_string *tracks, css_grid_track *out, int max);

uint8_t css_computed_grid_template_columns(
		const css_computed_style *style,
		lwc_string **tracks);

uint8_t css_computed_grid_template_rows(
		const css_computed_style *style,
		lwc_string **tracks);

/* grid-auto-columns / grid-auto-rows, read as the template lists;
 * CSS_GRID_TEMPLATE_NONE means auto */
uint8_t css_computed_grid_auto_columns(
		const css_computed_style *style,
		lwc_string **tracks);

uint8_t css_computed_grid_auto_rows(
		const css_computed_style *style,
		lwc_string **tracks);

/**
 * Get grid-template-areas, as "a a b/c . b": one space between names and
 * / between rows.
 */
uint8_t css_computed_grid_template_areas(
		const css_computed_style *style,
		lwc_string **areas);

uint8_t css_computed_grid_area(
		const css_computed_style *style,
		lwc_string **name);

uint8_t css_computed_grid_auto_flow(
		const css_computed_style *style);

uint8_t css_computed_grid_column_start(
		const css_computed_style *style,
		int32_t *line);

uint8_t css_computed_grid_column_end(
		const css_computed_style *style,
		int32_t *line);

uint8_t css_computed_grid_row_start(
		const css_computed_style *style,
		int32_t *line);

uint8_t css_computed_grid_row_end(
		const css_computed_style *style,
		int32_t *line);

uint8_t css_computed_justify_items(
		const css_computed_style *style);

uint8_t css_computed_justify_self(
		const css_computed_style *style);

uint8_t css_computed_order(
		const css_computed_style *style,
		int32_t *order);

#ifdef __cplusplus
}
#endif

#endif
