/*
 * Copyright 2026 The NetSurf legacy-Windows port contributors
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * NetSurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * NetSurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**
 * \file
 * The 2D canvas: a rasteriser for <canvas> getContext('2d').
 *
 * Pixels are premultiplied RGBA, 8 bits each.  Paths are flattened to
 * device-space polygons as they are built and filled with exact-area
 * coverage (anti-aliased, nonzero or evenodd); strokes, joins, caps and
 * dashes are polygons too.  Paint is a colour, a linear, radial or conic
 * gradient, a pattern or an image (drawImage), composited with every
 * globalCompositeOperation, under a clip mask and globalAlpha.  Text comes
 * from the front end as a coverage mask (canvas2d_text_render).  Not done:
 * shadows and filters (stored by the script side, not drawn).
 *
 * The canvas belongs to its element (DOM user data); the box draws its
 * bitmap, which canvas2d_flush brings up to date.
 */

#ifndef NETSURF_HTML_CANVAS2D_H
#define NETSURF_HTML_CANVAS2D_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "netsurf/plot_style.h"

struct canvas2d;
struct cv_grad;
struct cv_pattern;
struct cv_path;
struct bitmap;
struct dom_node;

/** An image to draw or make a pattern of: premultiplied RGBA. */
struct cv_image {
	const uint8_t *px;
	int w, h;
	int stride;		/**< bytes per row */
};

/**
 * Set by the front end: render \a len bytes of UTF-8 in font \a fs into
 * an 8-bit coverage mask (malloc'd, *w by *h, row-major), its top at the
 * em box top; *ascent and *descent from the baseline.  False if it can't.
 */
typedef bool (*canvas2d_text_fn)(const plot_font_style_t *fs,
		const char *utf8, size_t len, uint8_t **mask, int *w, int *h,
		int *ascent, int *descent);
extern canvas2d_text_fn canvas2d_text_render;

/* ---- the canvas ---- */
struct canvas2d *canvas2d_for_node(struct dom_node *node, bool create);
void canvas2d_resize(struct canvas2d *c, int w, int h);
int canvas2d_width(const struct canvas2d *c);
int canvas2d_height(const struct canvas2d *c);
struct cv_image canvas2d_image(const struct canvas2d *c);
/** the bitmap the box draws, brought up to date */
struct bitmap *canvas2d_bitmap(struct canvas2d *c);
/** set when drawing changed pixels; the binding redraws the box */
bool canvas2d_take_dirty(struct canvas2d *c);
uint8_t *canvas2d_png(struct canvas2d *c, size_t *len);

/* ---- state ---- */
void canvas2d_save(struct canvas2d *c);
void canvas2d_restore(struct canvas2d *c);
void canvas2d_reset(struct canvas2d *c);
void canvas2d_transform(struct canvas2d *c, const double m[6], bool set);
void canvas2d_get_transform(const struct canvas2d *c, double m[6]);

enum cv_param {
	CV_LINE_WIDTH, CV_MITER, CV_CAP, CV_JOIN, CV_ALPHA, CV_DASH_OFFSET,
	CV_SMOOTH
};
void canvas2d_set_param(struct canvas2d *c, enum cv_param p, double v);
bool canvas2d_set_op(struct canvas2d *c, const char *name);
void canvas2d_set_dash(struct canvas2d *c, const double *d, int n);
/** a colour for fill or stroke; false if not a colour.  \a out gets its
 * serialisation (#rrggbb or rgba(...)) */
bool canvas2d_set_color(struct canvas2d *c, bool stroke, const char *css,
		char out[48]);
void canvas2d_set_gradient(struct canvas2d *c, bool stroke,
		struct cv_grad *g);
void canvas2d_set_pattern(struct canvas2d *c, bool stroke,
		struct cv_pattern *p);
/** CSS font shorthand; false if not valid.  \a out its serialisation */
bool canvas2d_set_font(struct canvas2d *c, const char *css, char out[256]);

/* ---- colours, gradients, patterns ---- */
bool canvas2d_parse_color(const char *css, uint32_t *rgba);
struct cv_grad *cv_grad_new(int kind, const double p[6]);
bool cv_grad_stop(struct cv_grad *g, double off, const char *css);
void cv_grad_unref(struct cv_grad *g);
struct cv_pattern *cv_pattern_new(struct cv_image img, bool rx, bool ry);
void cv_pattern_matrix(struct cv_pattern *p, const double m[6]);
void cv_pattern_unref(struct cv_pattern *p);

/* ---- paths (the current path, or a Path2D in user space) ---- */
enum cv_cmd {
	CV_MOVE, CV_LINE, CV_QUAD, CV_CUBIC, CV_ARC, CV_ARCTO, CV_ELLIPSE,
	CV_RECT, CV_ROUNDRECT, CV_CLOSE
};
/** add to the current path (\a p NULL) or a Path2D; false with a
 * negative radius (IndexSizeError) */
bool canvas2d_path(struct canvas2d *c, struct cv_path *p, enum cv_cmd cmd,
		const double *a);
void canvas2d_begin_path(struct canvas2d *c);
struct cv_path *cv_path_new(void);
struct cv_path *cv_path_copy(const struct cv_path *p);
bool cv_path_svg(struct cv_path *p, const char *d);
void cv_path_add(struct cv_path *p, const struct cv_path *q,
		const double m[6]);
void cv_path_free(struct cv_path *p);

/* ---- drawing ---- */
void canvas2d_fill(struct canvas2d *c, struct cv_path *p, bool evenodd);
void canvas2d_stroke(struct canvas2d *c, struct cv_path *p);
void canvas2d_clip(struct canvas2d *c, struct cv_path *p, bool evenodd);
bool canvas2d_in_path(struct canvas2d *c, struct cv_path *p, double x,
		double y, bool evenodd);
bool canvas2d_in_stroke(struct canvas2d *c, struct cv_path *p, double x,
		double y);
void canvas2d_rect(struct canvas2d *c, int what, const double r[4]);
void canvas2d_draw_image(struct canvas2d *c, struct cv_image img,
		const double s[4], const double d[4]);
/** align 0 start 1 end 2 left 3 right 4 center; baseline 0 alphabetic
 * 1 top 2 hanging 3 middle 4 ideographic 5 bottom */
void canvas2d_text(struct canvas2d *c, const char *utf8, double x,
		double y, double max_w, bool stroke, int align, int baseline,
		bool rtl);
bool canvas2d_measure(struct canvas2d *c, const char *utf8, double out[3]);
uint8_t *canvas2d_get_data(struct canvas2d *c, int x, int y, int w, int h);
void canvas2d_put_data(struct canvas2d *c, const uint8_t *rgba, int w,
		int h, int dx, int dy, int x0, int y0, int x1, int y1);

#endif
