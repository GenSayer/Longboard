/*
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
 * CSS transforms as a 2D matrix, and filters as a colour matrix
 * (legacy-Windows port).  The colour matrices are those of the Filter
 * Effects spec; consecutive ones are multiplied into one, so clamping
 * happens once, at the end.
 */

#include <math.h>
#include <string.h>

#include "utils/errors.h"
#include "netsurf/plotters.h"
#include "html/transform.h"

#define DEG (3.14159265358979f / 180.0f)

/* r = a * b (2x3 affine, a applied last) */
static void mat_mul(float r[6], const float a[6], const float b[6])
{
	float t[6];

	t[0] = a[0] * b[0] + a[2] * b[1];
	t[1] = a[1] * b[0] + a[3] * b[1];
	t[2] = a[0] * b[2] + a[2] * b[3];
	t[3] = a[1] * b[2] + a[3] * b[3];
	t[4] = a[0] * b[4] + a[2] * b[5] + a[4];
	t[5] = a[1] * b[4] + a[3] * b[5] + a[5];
	memcpy(r, t, sizeof(t));
}

static float tx_len(const css_unit_ctx *ctx, const css_computed_style *style,
		css_fixed v, uint8_t unit, float ref)
{
	if (unit == CSS_UNIT_PCT)
		return FIXTOFLT(v) * ref / 100.0f;
	return FIXTOFLT(css_unit_len2device_px(style, ctx, v,
			(css_unit) unit));
}

/* exported function documented in html/transform.h */
bool html_transform_matrix(const css_unit_ctx *unit_len_ctx,
		const css_computed_style *style, float bw, float bh, float m[6])
{
	lwc_string *list = NULL;
	css_transform_op ops[CSS_TRANSFORM_MAX + 3];
	float t[6], o[6];
	int n = 0, i;

	if (style == NULL)
		return false;
	/* translate, rotate and scale, in that order, then transform */
	if (css_computed_translate(style, &list) == CSS_TRANSFORM_SET)
		n += css_transform_read(list, ops + n, 1);
	if (css_computed_rotate(style, &list) == CSS_TRANSFORM_SET)
		n += css_transform_read(list, ops + n, 1);
	if (css_computed_scale(style, &list) == CSS_TRANSFORM_SET)
		n += css_transform_read(list, ops + n, 1);
	if (css_computed_transform(style, &list) == CSS_TRANSFORM_SET)
		n += css_transform_read(list, ops + n, CSS_TRANSFORM_MAX);
	if (n == 0)
		return false;

	m[0] = 1; m[1] = 0; m[2] = 0; m[3] = 1; m[4] = 0; m[5] = 0;
	for (i = 0; i < n; i++) {
		float a, b;

		t[0] = 1; t[1] = 0; t[2] = 0; t[3] = 1; t[4] = 0; t[5] = 0;
		switch (ops[i].kind) {
		case CSS_TRANSFORM_TRANSLATE:
			t[4] = tx_len(unit_len_ctx, style, ops[i].x, ops[i].ux,
					bw);
			t[5] = tx_len(unit_len_ctx, style, ops[i].y, ops[i].uy,
					bh);
			break;
		case CSS_TRANSFORM_SCALE:
			t[0] = FIXTOFLT(ops[i].x);
			t[3] = FIXTOFLT(ops[i].y);
			break;
		case CSS_TRANSFORM_ROTATE:
			a = FIXTOFLT(ops[i].x) * DEG;
			t[0] = (float) cos(a);
			t[1] = (float) sin(a);
			t[2] = -t[1];
			t[3] = t[0];
			break;
		case CSS_TRANSFORM_SKEW:
			a = FIXTOFLT(ops[i].x) * DEG;
			b = FIXTOFLT(ops[i].y) * DEG;
			t[2] = (float) tan(a);
			t[1] = (float) tan(b);
			break;
		case CSS_TRANSFORM_MATRIX_AB:
			/* with the MATRIX_CD after it */
			if (i + 1 < n &&
					ops[i + 1].kind ==
					CSS_TRANSFORM_MATRIX_CD) {
				t[0] = FIXTOFLT(ops[i].x);
				t[1] = FIXTOFLT(ops[i].y);
				t[2] = FIXTOFLT(ops[i + 1].x);
				t[3] = FIXTOFLT(ops[i + 1].y);
				i++;
			}
			break;
		default:
			break;
		}
		mat_mul(m, m, t);
	}

	if (m[0] == 1 && m[1] == 0 && m[2] == 0 && m[3] == 1 &&
			m[4] == 0 && m[5] == 0)
		return false;

	/* about the origin (transform-origin, else the centre):
	 * translate(o) m translate(-o) */
	{
		float ox = bw * 0.5f, oy = bh * 0.5f;
		css_transform_op org[2];
		int no;

		/* the origin, plus px parts of calc()s in a second op */
		if (css_computed_transform_origin(style, &list) ==
				CSS_TRANSFORM_SET &&
				(no = css_transform_read(list, org, 2)) >= 1) {
			ox = tx_len(unit_len_ctx, style, org[0].x, org[0].ux,
					bw);
			oy = tx_len(unit_len_ctx, style, org[0].y, org[0].uy,
					bh);
			if (no == 2) {
				ox += tx_len(unit_len_ctx, style, org[1].x,
						org[1].ux, bw);
				oy += tx_len(unit_len_ctx, style, org[1].y,
						org[1].uy, bh);
			}
		}
		o[0] = 1; o[1] = 0; o[2] = 0; o[3] = 1;
		o[4] = -ox; o[5] = -oy;
		mat_mul(m, m, o);
		o[4] = ox; o[5] = oy;
		mat_mul(m, o, m);
	}
	return true;
}

/* c = a then b (b applied to a's result), 3x4 colour matrices */
static void cm_then(float c[12], const float b[12])
{
	float t[12];
	int r, k;

	for (r = 0; r < 3; r++) {
		for (k = 0; k < 4; k++) {
			t[r * 4 + k] = b[r * 4] * c[k] + b[r * 4 + 1] * c[4 + k] +
					b[r * 4 + 2] * c[8 + k] +
					(k == 3 ? b[r * 4 + 3] : 0);
		}
	}
	memcpy(c, t, sizeof(t));
}

/* exported function documented in html/transform.h */
bool html_filter_layer(const css_unit_ctx *unit_len_ctx,
		const css_computed_style *style, float scale,
		struct plot_layer *layer)
{
	lwc_string *list = NULL;
	css_filter_op ops[CSS_FILTER_MAX];
	int n, i;
	bool any = false;

	layer->colour = false;
	layer->opacity = 1;
	layer->blur = 0;
	memset(layer->cm, 0, sizeof(layer->cm));
	layer->cm[0] = layer->cm[5] = layer->cm[10] = 1;

	if (style == NULL)
		return false;

	/* the element's own opacity below 1: group opacity, through the
	 * same layer (redraw.c leaves it out of the per-shape fade) */
	{
		css_fixed o;

		if (css_computed_opacity(style, &o) == CSS_OPACITY_SET &&
				o > 0 && o < F_1) {
			layer->opacity = FIXTOFLT(o);
			any = true;
		}
	}

	if (css_computed_filter(style, &list) != CSS_FILTER_SET)
		return any;
	n = css_filter_read(list, ops, CSS_FILTER_MAX);

	for (i = 0; i < n; i++) {
		float a = FIXTOFLT(ops[i].amount), x;
		float f[12];

		memset(f, 0, sizeof(f));
		f[0] = f[5] = f[10] = 1;
		switch (ops[i].kind) {
		case CSS_FILTER_OP_BLUR:
			x = FIXTOFLT(css_unit_len2device_px(style,
					unit_len_ctx, ops[i].amount,
					(css_unit) ops[i].unit)) * scale;
			if (x >= 0.5f) {
				layer->blur += (int) (x + 0.5f);
				any = true;
			}
			continue;
		case CSS_FILTER_OP_OPACITY:
			if (a < 1) {
				layer->opacity *= a;
				any = true;
			}
			continue;
		case CSS_FILTER_OP_BRIGHTNESS:
			f[0] = f[5] = f[10] = a;
			break;
		case CSS_FILTER_OP_CONTRAST:
			f[0] = f[5] = f[10] = a;
			f[3] = f[7] = f[11] = (0.5f - 0.5f * a) * 255.0f;
			break;
		case CSS_FILTER_OP_INVERT:
			f[0] = f[5] = f[10] = 1 - 2 * a;
			f[3] = f[7] = f[11] = a * 255.0f;
			break;
		case CSS_FILTER_OP_GRAYSCALE:
			x = 1 - a;
			f[0] = 0.2126f + 0.7874f * x;
			f[1] = 0.7152f - 0.7152f * x;
			f[2] = 0.0722f - 0.0722f * x;
			f[4] = 0.2126f - 0.2126f * x;
			f[5] = 0.7152f + 0.2848f * x;
			f[6] = 0.0722f - 0.0722f * x;
			f[8] = 0.2126f - 0.2126f * x;
			f[9] = 0.7152f - 0.7152f * x;
			f[10] = 0.0722f + 0.9278f * x;
			break;
		case CSS_FILTER_OP_SEPIA:
			x = 1 - a;
			f[0] = 0.393f + 0.607f * x;
			f[1] = 0.769f - 0.769f * x;
			f[2] = 0.189f - 0.189f * x;
			f[4] = 0.349f - 0.349f * x;
			f[5] = 0.686f + 0.314f * x;
			f[6] = 0.168f - 0.168f * x;
			f[8] = 0.272f - 0.272f * x;
			f[9] = 0.534f - 0.534f * x;
			f[10] = 0.131f + 0.869f * x;
			break;
		case CSS_FILTER_OP_SATURATE:
			f[0] = 0.213f + 0.787f * a;
			f[1] = 0.715f - 0.715f * a;
			f[2] = 0.072f - 0.072f * a;
			f[4] = 0.213f - 0.213f * a;
			f[5] = 0.715f + 0.285f * a;
			f[6] = 0.072f - 0.072f * a;
			f[8] = 0.213f - 0.213f * a;
			f[9] = 0.715f - 0.715f * a;
			f[10] = 0.072f + 0.928f * a;
			break;
		case CSS_FILTER_OP_HUE_ROTATE: {
			float c = (float) cos(a * DEG), s = (float) sin(a * DEG);
			f[0] = 0.213f + c * 0.787f - s * 0.213f;
			f[1] = 0.715f - c * 0.715f - s * 0.715f;
			f[2] = 0.072f - c * 0.072f + s * 0.928f;
			f[4] = 0.213f - c * 0.213f + s * 0.143f;
			f[5] = 0.715f + c * 0.285f + s * 0.140f;
			f[6] = 0.072f - c * 0.072f - s * 0.283f;
			f[8] = 0.213f - c * 0.213f - s * 0.787f;
			f[9] = 0.715f - c * 0.715f + s * 0.715f;
			f[10] = 0.072f + c * 0.928f + s * 0.072f;
			break;
		}
		default:
			continue;
		}
		cm_then(layer->cm, f);
		layer->colour = true;
		any = true;
	}
	return any;
}
