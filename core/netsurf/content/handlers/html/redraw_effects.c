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
 * border-radius, box-shadow and gradients, drawn in software.
 *
 * Each effect is drawn into a bitmap covering only the visible part of
 * its area, then plotted.  So it needs nothing from the plotters but
 * bitmaps with alpha, which every frontend has: no GradientFill or
 * AlphaBlend, which Windows 95 and NT 3.51 lack.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "utils/errors.h"
#include "utils/utils.h"
#include "netsurf/types.h"
#include "netsurf/bitmap.h"
#include "netsurf/plotters.h"
#include "desktop/gui_internal.h"
#include "desktop/bitmap.h"
#include "css/utils.h"

#include "html/box.h"
#include "html/private.h"
#include "html/redraw_effects.h"

/** A rounded rectangle, in screen pixels */
struct fx_rrect {
	float x0, y0, x1, y1;
	float r[4];	/**< corner radii: TL, TR, BR, BL */
};

/**
 * Signed distance from a point to a rounded rectangle: negative inside.
 * Exact enough at the edges, which is where it matters.
 */
static float fx_distance(const struct fx_rrect *rr, float px, float py)
{
	float cx = (rr->x0 + rr->x1) * 0.5f;
	float cy = (rr->y0 + rr->y1) * 0.5f;
	float hw = (rr->x1 - rr->x0) * 0.5f;
	float hh = (rr->y1 - rr->y0) * 0.5f;
	float dx = px - cx, dy = py - cy;
	float r, qx, qy;

	if (dx < 0)
		r = (dy < 0) ? rr->r[0] : rr->r[3];
	else
		r = (dy < 0) ? rr->r[1] : rr->r[2];

	qx = (dx < 0 ? -dx : dx) - (hw - r);
	qy = (dy < 0 ? -dy : dy) - (hh - r);

	if (qx > 0 && qy > 0)
		return (float) sqrt(qx * qx + qy * qy) - r;
	return (qx > qy ? qx : qy) - r;
}

/** Coverage (0 to 1) of the pixel at (px, py) by a rounded rectangle */
static float fx_coverage(const struct fx_rrect *rr, float px, float py)
{
	float d = fx_distance(rr, px + 0.5f, py + 0.5f);

	if (d <= -0.5f)
		return 1.0f;
	if (d >= 0.5f)
		return 0.0f;
	return 0.5f - d;
}

/** Whether a pixel row span is clear of every corner */
static bool fx_row_plain(const struct fx_rrect *rr, float py)
{
	float top = rr->y0 + (rr->r[0] > rr->r[1] ? rr->r[0] : rr->r[1]);
	float bot = rr->y1 - (rr->r[2] > rr->r[3] ? rr->r[2] : rr->r[3]);

	return py >= top && py + 1 <= bot;
}

/* Bitmaps plotted, freed when the next outermost redraw begins */
static void **fx_pending = NULL;
static int fx_pending_count = 0;
static int fx_pending_size = 0;
static int fx_depth = 0;

/* Memory (text) plotted, freed with the bitmaps: the knockout plotter
 * keeps pointers to text until it flushes */
static void **fx_mem = NULL;
static int fx_mem_count = 0;
static int fx_mem_size = 0;

/* exported interface, documented in html/redraw_effects.h */
void html_redraw_effects_begin(void)
{
	int i;

	if (fx_depth++ > 0)
		return;
	for (i = 0; i < fx_pending_count; i++)
		guit->bitmap->destroy(fx_pending[i]);
	fx_pending_count = 0;
	for (i = 0; i < fx_mem_count; i++)
		free(fx_mem[i]);
	fx_mem_count = 0;
}

/* exported interface, documented in html/redraw_effects.h */
void html_redraw_effects_keep_mem(void *mem)
{
	if (fx_mem_count == fx_mem_size) {
		int size = fx_mem_size ? fx_mem_size * 2 : 16;
		void **p = realloc(fx_mem, size * sizeof(void *));

		if (p == NULL) {
			/* Can't keep it: better a leak than a crash */
			return;
		}
		fx_mem = p;
		fx_mem_size = size;
	}
	fx_mem[fx_mem_count++] = mem;
}

/* exported interface, documented in html/redraw_effects.h */
void html_redraw_effects_end(void)
{
	if (fx_depth > 0)
		fx_depth--;
}

/* Keep a plotted bitmap until it is safe to free */
static void fx_keep(void *bitmap)
{
	if (fx_pending_count == fx_pending_size) {
		int size = fx_pending_size ? fx_pending_size * 2 : 16;
		void **p = realloc(fx_pending, size * sizeof(void *));

		if (p == NULL) {
			/* Can't keep it: better a leak than a crash */
			return;
		}
		fx_pending = p;
		fx_pending_size = size;
	}
	fx_pending[fx_pending_count++] = bitmap;
}

/* A drawing surface: a bitmap over part of the screen */
struct fx_surface {
	void *bitmap;
	uint8_t *buf;
	size_t stride;
	int x, y, w, h;		/**< where it goes on screen */
};

static bool fx_surface_begin(struct fx_surface *s, int x0, int y0,
		int x1, int y1, const struct rect *clip)
{
	if (x0 < clip->x0) x0 = clip->x0;
	if (y0 < clip->y0) y0 = clip->y0;
	if (x1 > clip->x1) x1 = clip->x1;
	if (y1 > clip->y1) y1 = clip->y1;
	if (x1 <= x0 || y1 <= y0)
		return false;

	s->x = x0;
	s->y = y0;
	s->w = x1 - x0;
	s->h = y1 - y0;
	s->bitmap = guit->bitmap->create(s->w, s->h, BITMAP_CLEAR);
	if (s->bitmap == NULL)
		return false;
	s->buf = guit->bitmap->get_buffer(s->bitmap);
	s->stride = guit->bitmap->get_rowstride(s->bitmap);
	if (s->buf == NULL) {
		guit->bitmap->destroy(s->bitmap);
		return false;
	}
	memset(s->buf, 0, s->stride * s->h);
	return true;
}

/** Blend a colour (0xAARRGGBB, a = 255 opaque) at coverage over a pixel */
static void fx_put(struct fx_surface *s, int px, int py, css_color c,
		float cover)
{
	uint8_t *p = s->buf + py * s->stride + px * 4;
	int a = (int) (((c >> 24) & 0xff) * cover + 0.5f);
	int r = (c >> 16) & 0xff, g = (c >> 8) & 0xff, b = c & 0xff;
	int da, oa, inv;

	if (a <= 0)
		return;

	/* Straight alpha "over", into what's there */
	da = p[bitmap_layout.a];
	inv = 255 - a;
	oa = a + (da * inv + 127) / 255;
	if (oa <= 0)
		return;
	p[bitmap_layout.r] = (uint8_t) ((r * a +
			p[bitmap_layout.r] * da * inv / 255) / oa);
	p[bitmap_layout.g] = (uint8_t) ((g * a +
			p[bitmap_layout.g] * da * inv / 255) / oa);
	p[bitmap_layout.b] = (uint8_t) ((b * a +
			p[bitmap_layout.b] * da * inv / 255) / oa);
	p[bitmap_layout.a] = (uint8_t) oa;
}

static bool fx_surface_end(struct fx_surface *s, colour bg,
		const struct redraw_context *ctx)
{
	nserror res;

	if (bitmap_fmt.pma) {
		int px, py;

		for (py = 0; py < s->h; py++) {
			uint8_t *p = s->buf + py * s->stride;
			for (px = 0; px < s->w; px++, p += 4) {
				int a = p[bitmap_layout.a];
				p[bitmap_layout.r] = p[bitmap_layout.r] * a / 255;
				p[bitmap_layout.g] = p[bitmap_layout.g] * a / 255;
				p[bitmap_layout.b] = p[bitmap_layout.b] * a / 255;
			}
		}
	}

	guit->bitmap->set_opaque(s->bitmap, false);
	guit->bitmap->modified(s->bitmap);
	res = ctx->plot->bitmap(ctx, s->bitmap, s->x, s->y, s->w, s->h,
			bg, BITMAPF_NONE);
	fx_keep(s->bitmap);
	return res == NSERROR_OK;
}

/** Device pixels of a length, % taken of \a of */
static float fx_len(const html_content *html, const css_computed_style *style,
		css_fixed len, css_unit unit, int of, float scale)
{
	if (unit == CSS_UNIT_PCT)
		return FIXTOFLT(len) * of / 100.0f;
	return FIXTOFLT(css_unit_len2device_px(style, &html->unit_len_ctx,
			len, unit)) * scale;
}

/** Find a box's corner radii, scaled to fit; false if all are 0 */
static bool fx_radii(const html_content *html, const struct box *box,
		float w, float h, float scale, float r[4])
{
	css_fixed len;
	css_unit unit;
	float f = 1.0f, t;
	bool any = false;
	int i;

	for (i = 0; i < 4; i++) {
		len = 0;
		unit = CSS_UNIT_PX;
		css_computed_border_radius(box->style, i, &len, &unit);
		r[i] = (len > 0) ? fx_len(html, box->style, len, unit,
				(int) (w / scale), scale) : 0;
		if (unit == CSS_UNIT_PCT)
			r[i] *= scale;
		if (r[i] > 0)
			any = true;
	}
	if (!any)
		return false;

	/* Adjacent radii that overlap are all scaled down */
	t = r[0] + r[1]; if (t > w) f = (w / t < f) ? w / t : f;
	t = r[3] + r[2]; if (t > w) f = (w / t < f) ? w / t : f;
	t = r[0] + r[3]; if (t > h) f = (h / t < f) ? h / t : f;
	t = r[1] + r[2]; if (t > h) f = (h / t < f) ? h / t : f;
	for (i = 0; i < 4; i++)
		r[i] *= f;
	return true;
}

/* -- gradients -- */

#define FX_LUT 256

static css_color fx_mix(css_color a, css_color b, float t)
{
	int i;
	css_color out = 0;

	for (i = 0; i < 32; i += 8) {
		int ca = (a >> i) & 0xff, cb = (b >> i) & 0xff;
		out |= (css_color) ((int) (ca + (cb - ca) * t + 0.5f)) << i;
	}
	return out;
}

/**
 * Colours along a gradient line of \a length pixels, as a table.
 */
static void fx_gradient_lut(const html_content *html,
		const css_computed_style *style, const css_gradient *g,
		float length, float scale, css_color lut[FX_LUT],
		float *span)
{
	float pos[CSS_GRADIENT_MAX_STOPS];
	int n = g->count, i, j, k;

	for (i = 0; i < n; i++) {
		const css_gradient_stop *st = &g->stops[i];

		if (!st->has_pos)
			pos[i] = -1;
		else if (st->unit == CSS_UNIT_PCT)
			pos[i] = FIXTOFLT(st->pos) / 100.0f;
		else
			pos[i] = (length > 0) ? fx_len(html, style, st->pos,
					st->unit, 0, scale) / length : 0;
	}
	if (pos[0] < 0) pos[0] = 0;
	if (pos[n - 1] < 0) pos[n - 1] = 1;
	/* Positions never go back; unset ones are spread out evenly */
	for (i = 1; i < n; i++) {
		if (pos[i] >= 0 && pos[i] < pos[i - 1])
			pos[i] = pos[i - 1];
	}
	for (i = 1; i < n - 1; i++) {
		if (pos[i] >= 0)
			continue;
		for (j = i + 1; pos[j] < 0; j++)
			;
		for (k = i; k < j; k++)
			pos[k] = pos[i - 1] + (pos[j] - pos[i - 1]) *
					(k - i + 1) / (j - i + 1);
		if (pos[i] < pos[i - 1]) pos[i] = pos[i - 1];
	}

	/* A repeating gradient's table covers one repeat */
	*span = 1.0f;
	if (g->repeating && pos[n - 1] > pos[0]) {
		float base = pos[0];

		*span = pos[n - 1] - base;
		for (i = 0; i < n; i++)
			pos[i] = (pos[i] - base) / *span;
	}

	j = 0;
	for (i = 0; i < FX_LUT; i++) {
		float t = (float) i / (FX_LUT - 1);

		while (j < n - 1 && t > pos[j + 1])
			j++;
		if (t <= pos[0])
			lut[i] = g->stops[0].color;
		else if (j >= n - 1)
			lut[i] = g->stops[n - 1].color;
		else if (pos[j + 1] <= pos[j])
			lut[i] = g->stops[j + 1].color;
		else
			lut[i] = fx_mix(g->stops[j].color,
					g->stops[j + 1].color,
					(t - pos[j]) / (pos[j + 1] - pos[j]));
	}
}

static int fx_lut_index(float t, bool repeating, float span)
{
	if (repeating) {
		t /= span;
		t -= (float) floor(t);
	}
	if (t <= 0) return 0;
	if (t >= 1) return FX_LUT - 1;
	return (int) (t * (FX_LUT - 1) + 0.5f);
}

/* -- the passes -- */

/** Draw one outer or inset shadow */
static bool fx_shadow(const html_content *html, const struct box *box,
		const css_box_shadow *sh, const struct fx_rrect *border,
		const struct fx_rrect *padding, const struct rect *clip,
		float scale, const struct redraw_context *ctx)
{
	struct fx_surface s;
	struct fx_rrect shape;
	float ox = fx_len(html, box->style, sh->x, sh->ux, 0, scale);
	float oy = fx_len(html, box->style, sh->y, sh->uy, 0, scale);
	float blur = fx_len(html, box->style, sh->blur, sh->ublur, 0, scale);
	float spread = fx_len(html, box->style, sh->spread, sh->uspread, 0,
			scale);
	css_color col = sh->color;
	int px, py, i;

	if (sh->current_color) {
		css_color c;
		css_computed_color(box->style, &c);
		col = c;
	}
	if (((col >> 24) & 0xff) == 0)
		return true;

	if (sh->inset) {
		shape = *padding;
		shape.x0 += ox + spread; shape.x1 += ox - spread;
		shape.y0 += oy + spread; shape.y1 += oy - spread;
		for (i = 0; i < 4; i++)
			shape.r[i] = (padding->r[i] - spread > 0) ?
					padding->r[i] - spread : 0;
		if (!fx_surface_begin(&s, (int) padding->x0, (int) padding->y0,
				(int) ceil(padding->x1),
				(int) ceil(padding->y1), clip))
			return true;
	} else {
		float grow = spread + blur;

		shape = *border;
		shape.x0 += ox - spread; shape.x1 += ox + spread;
		shape.y0 += oy - spread; shape.y1 += oy + spread;
		for (i = 0; i < 4; i++)
			shape.r[i] = (border->r[i] > 0) ?
					border->r[i] + spread : 0;
		if (!fx_surface_begin(&s, (int) floor(border->x0 + ox - grow),
				(int) floor(border->y0 + oy - grow),
				(int) ceil(border->x1 + ox + grow),
				(int) ceil(border->y1 + oy + grow), clip))
			return true;
	}
	if (shape.x1 <= shape.x0 || shape.y1 <= shape.y0) {
		if (!sh->inset) {
			guit->bitmap->destroy(s.bitmap);
			return true;
		}
	}

	for (py = 0; py < s.h; py++) {
		float sy = (float) (s.y + py) + 0.5f;

		for (px = 0; px < s.w; px++) {
			float sx = (float) (s.x + px) + 0.5f;
			float d = fx_distance(&shape, sx, sy);
			float a;

			if (blur > 0.5f)
				a = 0.5f - d / blur;
			else
				a = 0.5f - d;
			if (a > 1) a = 1;
			if (a <= 0 && !sh->inset)
				continue;
			if (sh->inset) {
				/* the shadow is outside the shape, inside
				 * the padding box */
				a = 1 - (a < 0 ? 0 : a);
				a *= fx_coverage(padding, sx - 0.5f,
						sy - 0.5f);
			} else {
				/* and an outer one never under the box */
				a *= 1 - fx_coverage(border, sx - 0.5f,
						sy - 0.5f);
			}
			if (a > 0)
				fx_put(&s, px, py, col, a);
		}
	}

	return fx_surface_end(&s, 0xffffff, ctx);
}

/* Find the box's border box and padding box as rounded rectangles */
static bool fx_shapes(const html_content *html, const struct box *box,
		int x, int y, int w, int h, float scale,
		struct fx_rrect *border, struct fx_rrect *padding)
{
	float bw[4];
	bool rounded;
	int i;

	for (i = 0; i < 4; i++)
		bw[i] = box->border[i].width * scale;

	border->x0 = (float) x;
	border->y0 = (float) y;
	border->x1 = (float) (x + w);
	border->y1 = (float) (y + h);
	rounded = fx_radii(html, box, (float) w, (float) h, scale, border->r);
	if (!rounded)
		border->r[0] = border->r[1] = border->r[2] = border->r[3] = 0;

	padding->x0 = border->x0 + bw[LEFT];
	padding->y0 = border->y0 + bw[TOP];
	padding->x1 = border->x1 - bw[RIGHT];
	padding->y1 = border->y1 - bw[BOTTOM];
	padding->r[0] = border->r[0] - (bw[LEFT] > bw[TOP] ? bw[LEFT] : bw[TOP]);
	padding->r[1] = border->r[1] - (bw[RIGHT] > bw[TOP] ? bw[RIGHT] : bw[TOP]);
	padding->r[2] = border->r[2] - (bw[RIGHT] > bw[BOTTOM] ? bw[RIGHT] : bw[BOTTOM]);
	padding->r[3] = border->r[3] - (bw[LEFT] > bw[BOTTOM] ? bw[LEFT] : bw[BOTTOM]);
	for (i = 0; i < 4; i++)
		if (padding->r[i] < 0)
			padding->r[i] = 0;

	return rounded;
}

/** The colour of the border side a pixel of the ring lies on */
static css_color fx_border_colour(const struct box *box,
		const struct fx_rrect *b, float px, float py)
{
	float w = b->x1 - b->x0, h = b->y1 - b->y0;
	float fx = (px - b->x0) / w, fy = (py - b->y0) / h;
	int side;

	/* Split along the box's diagonals */
	if (fy < fx) {
		side = (fy < 1 - fx) ? TOP : RIGHT;
	} else {
		side = (fy < 1 - fx) ? LEFT : BOTTOM;
	}
	if (box->border[side].width == 0 ||
			box->border[side].style == CSS_BORDER_STYLE_NONE ||
			box->border[side].style == CSS_BORDER_STYLE_HIDDEN)
		return 0;
	return box->border[side].c;
}

/* exported interface, documented in html/redraw_effects.h */
unsigned html_redraw_effects_under(const html_content *html,
		struct box *box, struct box *bg_box,
		int x, int y, int w, int h, const struct rect *clip,
		float scale, colour *bg_colour,
		const struct redraw_context *ctx)
{
	struct fx_rrect border, padding;
	struct fx_surface s;
	lwc_string *data = NULL;
	css_box_shadow shadows[CSS_BOX_SHADOW_MAX];
	int nshadow = 0, i, px, py;
	bool rounded, has_gradient = false;
	css_gradient g;
	css_color bgcol = 0, lut[FX_LUT];
	float span = 1, length = 0, gdx = 0, gdy = 0, rx = 1, ry = 1;
	unsigned done = 0;

	if (box->style == NULL || w <= 0 || h <= 0)
		return 0;

	if (css_computed_box_shadow(box->style, &data) ==
			CSS_BOX_SHADOW_SET)
		nshadow = css_box_shadows_read(data, shadows,
				CSS_BOX_SHADOW_MAX);

	if (bg_box != NULL && bg_box->style != NULL) {
		data = NULL;
		if (css_computed_background_image(bg_box->style, &data) ==
				CSS_BACKGROUND_IMAGE_GRADIENT &&
				css_gradient_read(data, &g))
			has_gradient = true;
	}

	rounded = fx_shapes(html, box, x, y, w, h, scale, &border, &padding);
	if (box->parent == NULL)
		rounded = false;

	if (!rounded && !has_gradient && nshadow == 0)
		return 0;

	/* Outer shadows, the last listed lowest */
	for (i = nshadow - 1; i >= 0; i--) {
		if (!shadows[i].inset && !fx_shadow(html, box, &shadows[i],
				&border, &padding, clip, scale, ctx))
			return done;
	}

	if (!rounded && !has_gradient)
		return 0;

	if (bg_box != NULL && bg_box->style != NULL) {
		css_computed_background_color(bg_box->style, &bgcol);
		if (nscss_color_is_transparent(bgcol))
			bgcol = 0;
		else
			*bg_colour = nscss_color_to_ns(bgcol);
	}

	if (has_gradient) {
		float a = g.angle * 3.14159265f / 180.0f;
		float hw = w * 0.5f, hh = h * 0.5f;

		if (g.kind == CSS_GRADIENT_LINEAR) {
			gdx = (float) sin(a);
			gdy = (float) -cos(a);
			length = (float) (fabs(w * gdx) + fabs(h * gdy));
		} else if (g.shape == CSS_GRADIENT_CIRCLE) {
			rx = ry = (float) sqrt(hw * hw + hh * hh);
			length = rx;
		} else {
			rx = hw * 1.41421356f;
			ry = hh * 1.41421356f;
			length = rx;
		}
		if (length < 1)
			length = 1;
		fx_gradient_lut(html, bg_box->style, &g, length, scale, lut,
				&span);
	}

	if (!fx_surface_begin(&s, x, y, x + w, y + h, clip))
		return (rounded ? HTML_EFFECTS_DREW_BORDERS : 0) |
				HTML_EFFECTS_DREW_COLOUR;

	for (py = 0; py < s.h; py++) {
		float sy = (float) (s.y + py);
		bool plain = !rounded || fx_row_plain(&border, sy);
		float cy = sy + 0.5f - (y + h * 0.5f);

		for (px = 0; px < s.w; px++) {
			float sx = (float) (s.x + px);
			float cover = 1, inner = 1;
			css_color fill;

			if (!plain) {
				cover = fx_coverage(&border, sx, sy);
				if (cover <= 0)
					continue;
			}

			/* Background: colour, then the gradient over it */
			if (bgcol != 0)
				fx_put(&s, px, py, bgcol, cover);
			if (has_gradient) {
				float cx = sx + 0.5f - (x + w * 0.5f);
				float t;

				if (g.kind == CSS_GRADIENT_LINEAR)
					t = (cx * gdx + cy * gdy) / length +
							0.5f;
				else
					t = (float) sqrt((cx / rx) * (cx / rx) +
							(cy / ry) * (cy / ry));
				fill = lut[fx_lut_index(t, g.repeating != 0,
						span)];
				fx_put(&s, px, py, fill, cover);
			}

			/* The border ring, when the corners are round */
			if (rounded) {
				if (sx >= padding.x0 && sx + 1 <= padding.x1 &&
						sy >= padding.y0 &&
						sy + 1 <= padding.y1 && plain &&
						fx_row_plain(&padding, sy))
					inner = 1;
				else
					inner = fx_coverage(&padding, sx, sy);
				if (inner < cover) {
					css_color bc = fx_border_colour(box,
							&border, sx + 0.5f,
							sy + 0.5f);
					if (bc != 0)
						fx_put(&s, px, py, bc,
								cover - inner);
				}
			}
		}
	}

	if (!fx_surface_end(&s, *bg_colour, ctx))
		return 0;

	done = HTML_EFFECTS_DREW_COLOUR;
	if (rounded)
		done |= HTML_EFFECTS_DREW_BORDERS;
	return done;
}

/* exported interface, documented in html/redraw_effects.h */
bool html_redraw_effects_over(const html_content *html, struct box *box,
		int x, int y, int w, int h, const struct rect *clip,
		float scale, const struct redraw_context *ctx)
{
	struct fx_rrect border, padding;
	lwc_string *data = NULL;
	css_box_shadow shadows[CSS_BOX_SHADOW_MAX];
	int nshadow, i;

	if (box->style == NULL || w <= 0 || h <= 0 ||
			css_computed_box_shadow(box->style, &data) !=
			CSS_BOX_SHADOW_SET)
		return true;

	nshadow = css_box_shadows_read(data, shadows, CSS_BOX_SHADOW_MAX);
	for (i = 0; i < nshadow; i++)
		if (shadows[i].inset)
			break;
	if (i == nshadow)
		return true;

	fx_shapes(html, box, x, y, w, h, scale, &border, &padding);

	for (i = nshadow - 1; i >= 0; i--) {
		if (shadows[i].inset && !fx_shadow(html, box, &shadows[i],
				&border, &padding, clip, scale, ctx))
			return false;
	}
	return true;
}
