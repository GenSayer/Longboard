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
 * The 2D canvas rasteriser (see canvas2d.h).
 *
 * Coverage: each polygon edge adds its signed area to an accumulation
 * buffer, row by row (the method of font-rs); a running sum along a row
 * then gives each pixel's winding coverage, clamped for nonzero and
 * folded for evenodd.  Curves and arcs are flattened to within a quarter
 * pixel.  Strokes are the union of a quad per segment and polygons for
 * joins and caps, all wound the same way.  Compositing follows the
 * Compositing and Blending spec, in premultiplied alpha, with coverage
 * and the clip mask as the final lerp; the five unbounded operators
 * (source-in, source-out, destination-in, destination-atop, copy) touch
 * the whole clip area.  Stroke widths scale by the square root of the
 * transform's determinant, so a non-uniform scale strokes evenly.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include <dom/dom.h>
#include <libwapcaplet/libwapcaplet.h>
#include <zlib.h>

#include "utils/corestrings.h"
#include "utils/utf8.h"
#include "netsurf/bitmap.h"
#include "netsurf/layout.h"
#include "desktop/bitmap.h"
#include "desktop/gui_internal.h"
#include "content/handlers/css/hints.h"
#include "html/canvas2d.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CV_MAX_DIM 8192
#define CV_TOL 0.25

canvas2d_text_fn canvas2d_text_render = NULL;

/* Rounding to int without the C library: MSVC turns (int) d into a call
 * to _ftol, which reloads the FPU control word twice, and floor() is a
 * library call; on a 486 both cost more than the arithmetic around them.
 * Adding 1.5 * 2^52 leaves round-to-nearest(v) in the low word (every NT
 * target is little-endian; |v| < 2^31). */
static int iround(double v)
{
	union { double d; int32_t i[2]; } u;
	u.d = v + 6755399441055744.0;
	return u.i[0];
}
static int ifloor(double v)
{
	int i = iround(v);
	return i > v ? i - 1 : i;
}
static int iceil(double v)
{
	int i = iround(v);
	return i < v ? i + 1 : i;
}

typedef struct { double a, b, c, d, e, f; } cv_mat;

struct cv_grad {
	int refs;
	int kind;		/* 0 linear, 1 radial, 2 conic */
	double p[6];
	int n, cap;
	double *off;
	uint32_t *col;		/* non-premultiplied, r in the low byte */
	uint8_t lut[256][4];	/* premultiplied */
	bool lut_ok;
};

struct cv_pattern {
	int refs;
	uint8_t *px;
	int w, h;
	bool rx, ry;
	cv_mat m;		/* pattern space to user space */
};

enum { PAINT_COLOR, PAINT_GRAD, PAINT_PATTERN };
struct cv_paint {
	int kind;
	uint32_t color;		/* non-premultiplied, r in the low byte */
	struct cv_grad *g;
	struct cv_pattern *p;
};

struct cv_state {
	cv_mat m;
	struct cv_paint fill, stroke;
	double lw, miter, alpha, dash_off;
	int cap, join, op;
	double *dash;
	int ndash;
	bool smooth;
	uint8_t *clip;		/* NULL: none */
	plot_font_style_t font;
	lwc_string **fam;
	double font_px;
	struct cv_state *prev;
};

struct cv_poly {
	double *pt;
	int n, cap;
	int *sub;
	unsigned char *closed;
	int nsub, subcap;
};

struct cv_path {
	double *d;
	int n, cap;
};

struct canvas2d {
	int w, h;
	uint8_t *px;
	float *acc;
	int bx0, by0, bx1, by1;
	struct cv_state *st;
	struct cv_poly path;
	struct bitmap *bm;
	bool bm_stale;
	bool dirty;
};

/* what a pixel is painted with */
struct cv_src {
	int kind;		/* 0 colour, 1 gradient, 2 image */
	double pm[4];		/* premultiplied colour, 0..1 */
	struct cv_grad *g;
	cv_mat inv;		/* device to paint space */
	const uint8_t *img;
	int iw, ih, istride;
	bool rx, ry;
	double cx0, cy0, cx1, cy1;	/* image area that is painted */
	bool smooth;
	const uint8_t *mask;	/* text: coverage multiplied in */
	int mw, mh;
	cv_mat minv;
};

/* ---- matrices ---- */

static cv_mat mat_id(void)
{
	cv_mat m = { 1, 0, 0, 1, 0, 0 };
	return m;
}

/* first a, then b */
static cv_mat mat_mul(cv_mat a, cv_mat b)
{
	cv_mat r;
	r.a = b.a * a.a + b.c * a.b;
	r.b = b.b * a.a + b.d * a.b;
	r.c = b.a * a.c + b.c * a.d;
	r.d = b.b * a.c + b.d * a.d;
	r.e = b.a * a.e + b.c * a.f + b.e;
	r.f = b.b * a.e + b.d * a.f + b.f;
	return r;
}

static bool mat_inv(cv_mat m, cv_mat *r)
{
	double det = m.a * m.d - m.b * m.c;
	if (det == 0 || det != det)
		return false;
	r->a = m.d / det;
	r->b = -m.b / det;
	r->c = -m.c / det;
	r->d = m.a / det;
	r->e = (m.c * m.f - m.d * m.e) / det;
	r->f = (m.b * m.e - m.a * m.f) / det;
	return true;
}

static void mat_pt(const cv_mat *m, double x, double y, double *ox, double *oy)
{
	*ox = m->a * x + m->c * y + m->e;
	*oy = m->b * x + m->d * y + m->f;
}

static double mat_scale(const cv_mat *m)
{
	return sqrt(fabs(m->a * m->d - m->b * m->c));
}

static bool finite6(const double *v, int n)
{
	int i;
	for (i = 0; i < n; i++)
		if (v[i] != v[i] || v[i] > 1e300 || v[i] < -1e300)
			return false;
	return true;
}

/* ---- colours ---- */

static double clamp01(double v)
{
	return v < 0 ? 0 : v > 1 ? 1 : v;
}

static const char *skipws(const char *s)
{
	while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r' ||
			*s == '\f')
		s++;
	return s;
}

/* a number, with % if pct is set to receive it; NULL if none */
static const char *num(const char *s, double *v, bool *pct)
{
	char *end;
	s = skipws(s);
	*v = strtod(s, &end);
	if (end == s)
		return NULL;
	s = end;
	if (pct != NULL) {
		*pct = (*s == '%');
		if (*pct)
			s++;
	}
	return s;
}

static int hexv(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

static double hue2rgb(double p, double q, double t)
{
	if (t < 0) t += 1;
	if (t > 1) t -= 1;
	if (t < 1.0 / 6) return p + (q - p) * 6 * t;
	if (t < 0.5) return q;
	if (t < 2.0 / 3) return p + (q - p) * (2.0 / 3 - t) * 6;
	return p;
}

static uint32_t pack(double r, double g, double b, double a)
{
	return (uint32_t) (int) floor(clamp01(r) * 255 + 0.5) |
		((uint32_t) (int) floor(clamp01(g) * 255 + 0.5) << 8) |
		((uint32_t) (int) floor(clamp01(b) * 255 + 0.5) << 16) |
		((uint32_t) (int) floor(clamp01(a) * 255 + 0.5) << 24);
}

/* exported interface documented in html/canvas2d.h */
bool canvas2d_parse_color(const char *css, uint32_t *rgba)
{
	char buf[64], *q;
	const char *s;
	size_t len;
	double v[4];
	bool pct[4];
	int i, n, h[8];
	css_color cc;

	s = skipws(css);
	len = strlen(s);
	while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t'))
		len--;
	if (len == 0 || len >= sizeof buf)
		return false;
	for (i = 0; i < (int) len; i++)
		buf[i] = (char) ((s[i] >= 'A' && s[i] <= 'Z') ? s[i] + 32 : s[i]);
	buf[len] = 0;

	if (buf[0] == '#') {
		n = (int) len - 1;
		if (n != 3 && n != 4 && n != 6 && n != 8)
			return false;
		for (i = 0; i < n; i++)
			if ((h[i] = hexv(buf[i + 1])) < 0)
				return false;
		if (n <= 4) {
			*rgba = (uint32_t) (h[0] * 17) | ((uint32_t) (h[1] * 17) << 8) |
				((uint32_t) (h[2] * 17) << 16) |
				((uint32_t) (n == 4 ? h[3] * 17 : 255) << 24);
		} else {
			*rgba = (uint32_t) (h[0] * 16 + h[1]) |
				((uint32_t) (h[2] * 16 + h[3]) << 8) |
				((uint32_t) (h[4] * 16 + h[5]) << 16) |
				((uint32_t) (n == 8 ? h[6] * 16 + h[7] : 255) << 24);
		}
		return true;
	}
	if (strcmp(buf, "transparent") == 0) {
		*rgba = 0;
		return true;
	}
	if (strcmp(buf, "currentcolor") == 0) {
		*rgba = 0xFF000000u;	/* the canvas element's colour: black */
		return true;
	}
	if (strncmp(buf, "rgb", 3) == 0 || strncmp(buf, "hsl", 3) == 0) {
		bool hsl = buf[0] == 'h';
		q = buf + 3;
		if (*q == 'a')
			q++;
		q = (char *) skipws(q);
		if (*q != '(')
			return false;
		s = q + 1;
		for (n = 0; n < 4; n++) {
			s = skipws(s);
			if (n > 0) {
				if (*s == ',' || *s == '/')
					s++;
				else if (n == 3)
					break;
			}
			if (*skipws(s) == ')')
				break;
			s = num(s, &v[n], &pct[n]);
			if (s == NULL)
				return false;
			if (hsl && n == 0) {
				s = skipws(s);
				if (strncmp(s, "deg", 3) == 0) s += 3;
				else if (strncmp(s, "turn", 4) == 0) { v[0] *= 360; s += 4; }
				else if (strncmp(s, "rad", 3) == 0) { v[0] *= 180 / M_PI; s += 3; }
			}
		}
		s = skipws(s);
		if (*s != ')' || *skipws(s + 1) != 0 || n < 3)
			return false;
		if (n == 3) { v[3] = 1; pct[3] = false; }
		if (pct[3]) v[3] /= 100;
		if (hsl) {
			double hh = fmod(fmod(v[0], 360) + 360, 360) / 360;
			double ss = clamp01(v[1] / 100), ll = clamp01(v[2] / 100);
			double qq = ll < 0.5 ? ll * (1 + ss) : ll + ss - ll * ss;
			double pp = 2 * ll - qq;
			*rgba = pack(hue2rgb(pp, qq, hh + 1.0 / 3), hue2rgb(pp, qq, hh),
				hue2rgb(pp, qq, hh - 1.0 / 3), v[3]);
		} else {
			for (i = 0; i < 3; i++)
				v[i] = pct[i] ? v[i] / 100 : v[i] / 255;
			*rgba = pack(v[0], v[1], v[2], v[3]);
		}
		return true;
	}
	if (buf[0] >= 'a' && buf[0] <= 'z' && nscss_parse_colour(buf, &cc)) {
		/* css_color is 0xAARRGGBB */
		*rgba = ((cc >> 16) & 0xFF) | (cc & 0xFF00) |
			((cc & 0xFF) << 16) | 0xFF000000u;
		return true;
	}
	return false;
}

/* the colour as a script reads it back */
static void color_str(uint32_t c, char out[48])
{
	int a = (int) (c >> 24);
	if (a == 255) {
		sprintf(out, "#%02x%02x%02x", (int) (c & 255),
			(int) ((c >> 8) & 255), (int) ((c >> 16) & 255));
	} else {
		/* the shortest alpha that maps back to the same byte, in
		 * integers: the floating-point version printed 0.502 for
		 * 128 on a 486 */
		char ab[16];
		int dp, sc = 1, n = 0, i;
		for (dp = 1; dp <= 3; dp++) {
			sc *= 10;
			n = (a * sc * 2 + 255) / 510;	/* round(a / 255 * sc) */
			if ((n * 510 + sc) / (2 * sc) == a)	/* round(n / sc * 255) */
				break;
		}
		if (dp > 3)
			dp = 3;
		/* "0." then dp digits, trailing zeros dropped */
		ab[0] = '0'; ab[1] = '.';
		for (i = dp - 1; i >= 0; i--) {
			ab[2 + i] = (char) ('0' + n % 10);
			n /= 10;
		}
		ab[2 + dp] = 0;
		while (ab[strlen(ab) - 1] == '0')
			ab[strlen(ab) - 1] = 0;
		if (ab[strlen(ab) - 1] == '.')
			ab[strlen(ab) - 1] = 0;
		sprintf(out, "rgba(%d, %d, %d, %s)", (int) (c & 255),
			(int) ((c >> 8) & 255), (int) ((c >> 16) & 255), ab);
	}
}

/* ---- gradients and patterns ---- */

/* exported interface documented in html/canvas2d.h */
struct cv_grad *cv_grad_new(int kind, const double p[6])
{
	struct cv_grad *g = calloc(1, sizeof *g);
	if (g == NULL)
		return NULL;
	g->refs = 1;
	g->kind = kind;
	memcpy(g->p, p, sizeof g->p);
	return g;
}

/* exported interface documented in html/canvas2d.h */
bool cv_grad_stop(struct cv_grad *g, double off, const char *css)
{
	uint32_t c;
	int i;

	if (!canvas2d_parse_color(css, &c))
		return false;
	if (g->n == g->cap) {
		int nc = g->cap ? g->cap * 2 : 8;
		double *no = realloc(g->off, nc * sizeof *no);
		uint32_t *ncol;
		if (no == NULL)
			return true;
		g->off = no;
		ncol = realloc(g->col, nc * sizeof *ncol);
		if (ncol == NULL)
			return true;
		g->col = ncol;
		g->cap = nc;
	}
	/* sorted, a stop at an equal offset after the earlier ones */
	for (i = g->n; i > 0 && g->off[i - 1] > off; i--) {
		g->off[i] = g->off[i - 1];
		g->col[i] = g->col[i - 1];
	}
	g->off[i] = off;
	g->col[i] = c;
	g->n++;
	g->lut_ok = false;
	return true;
}

static void grad_lut(struct cv_grad *g)
{
	int i, k = 0, ch;
	double t, f, a0, a1, c0, c1;

	for (i = 0; i < 256; i++) {
		t = i / 255.0;
		while (k < g->n && g->off[k] <= t)
			k++;
		/* stops k-1 and k bracket t */
		{
			int lo = k > 0 ? k - 1 : 0, hi = k < g->n ? k : g->n - 1;
			uint32_t A = g->col[lo], B = g->col[hi];
			f = (hi == lo || g->off[hi] == g->off[lo]) ? 0 :
				(t - g->off[lo]) / (g->off[hi] - g->off[lo]);
			if (k == 0) f = 0;
			if (k >= g->n) { A = B = g->col[g->n - 1]; f = 0; }
			a0 = (A >> 24) / 255.0;
			a1 = (B >> 24) / 255.0;
			for (ch = 0; ch < 3; ch++) {
				c0 = ((A >> (8 * ch)) & 255) / 255.0 * a0;
				c1 = ((B >> (8 * ch)) & 255) / 255.0 * a1;
				g->lut[i][ch] = (uint8_t) floor((c0 + (c1 - c0) * f) * 255 + 0.5);
			}
			g->lut[i][3] = (uint8_t) floor((a0 + (a1 - a0) * f) * 255 + 0.5);
		}
	}
	g->lut_ok = true;
}

/* exported interface documented in html/canvas2d.h */
void cv_grad_unref(struct cv_grad *g)
{
	if (g != NULL && --g->refs == 0) {
		free(g->off);
		free(g->col);
		free(g);
	}
}

/* exported interface documented in html/canvas2d.h */
struct cv_pattern *cv_pattern_new(struct cv_image img, bool rx, bool ry)
{
	struct cv_pattern *p;
	int y;

	if (img.w <= 0 || img.h <= 0 || img.px == NULL)
		return NULL;
	p = calloc(1, sizeof *p);
	if (p == NULL)
		return NULL;
	p->px = malloc((size_t) img.w * img.h * 4);
	if (p->px == NULL) {
		free(p);
		return NULL;
	}
	for (y = 0; y < img.h; y++)
		memcpy(p->px + (size_t) y * img.w * 4,
			img.px + (size_t) y * img.stride, (size_t) img.w * 4);
	p->refs = 1;
	p->w = img.w;
	p->h = img.h;
	p->rx = rx;
	p->ry = ry;
	p->m = mat_id();
	return p;
}

/* exported interface documented in html/canvas2d.h */
void cv_pattern_matrix(struct cv_pattern *p, const double m[6])
{
	if (finite6(m, 6)) {
		p->m.a = m[0]; p->m.b = m[1]; p->m.c = m[2];
		p->m.d = m[3]; p->m.e = m[4]; p->m.f = m[5];
	}
}

/* exported interface documented in html/canvas2d.h */
void cv_pattern_unref(struct cv_pattern *p)
{
	if (p != NULL && --p->refs == 0) {
		free(p->px);
		free(p);
	}
}

static void paint_ref(struct cv_paint *p)
{
	if (p->g) p->g->refs++;
	if (p->p) p->p->refs++;
}

static void paint_unref(struct cv_paint *p)
{
	cv_grad_unref(p->g);
	cv_pattern_unref(p->p);
	p->g = NULL;
	p->p = NULL;
}

/* ---- state ---- */

static void fam_free(lwc_string **f)
{
	int i;
	if (f == NULL)
		return;
	for (i = 0; f[i] != NULL; i++)
		lwc_string_unref(f[i]);
	free(f);
}

static lwc_string **fam_copy(lwc_string **f)
{
	int n = 0, i;
	lwc_string **r;
	if (f == NULL)
		return NULL;
	while (f[n] != NULL)
		n++;
	r = malloc((n + 1) * sizeof *r);
	if (r == NULL)
		return NULL;
	for (i = 0; i < n; i++)
		r[i] = lwc_string_ref(f[i]);
	r[n] = NULL;
	return r;
}

static void state_default(struct cv_state *s)
{
	memset(s, 0, sizeof *s);
	s->m = mat_id();
	s->fill.kind = s->stroke.kind = PAINT_COLOR;
	s->fill.color = s->stroke.color = 0xFF000000u;
	s->lw = 1;
	s->miter = 10;
	s->alpha = 1;
	s->smooth = true;
	s->font.family = PLOT_FONT_FAMILY_SANS_SERIF;
	s->font.weight = 400;
	s->font.flags = FONTF_NONE;
	s->font.size = (plot_style_fixed) (10 * 0.75 * PLOT_STYLE_SCALE);
	s->font.foreground = 0;
	s->font.background = 0xFFFFFF;
	s->font_px = 10;
}

static void state_free(struct cv_state *s, int w, int h)
{
	(void) w; (void) h;
	paint_unref(&s->fill);
	paint_unref(&s->stroke);
	free(s->dash);
	free(s->clip);
	fam_free(s->fam);
	free(s);
}

static struct cv_state *state_copy(const struct cv_state *s, int w, int h)
{
	struct cv_state *n = malloc(sizeof *n);
	if (n == NULL)
		return NULL;
	*n = *s;
	paint_ref(&n->fill);
	paint_ref(&n->stroke);
	n->dash = NULL;
	if (s->ndash > 0 && (n->dash = malloc(s->ndash * sizeof(double))) != NULL)
		memcpy(n->dash, s->dash, s->ndash * sizeof(double));
	else
		n->ndash = 0;
	n->clip = NULL;
	if (s->clip != NULL && (n->clip = malloc((size_t) w * h)) != NULL)
		memcpy(n->clip, s->clip, (size_t) w * h);
	n->fam = fam_copy(s->fam);
	n->font.families = (lwc_string * const *) n->fam;
	return n;
}

/* ---- the canvas ---- */

static void poly_clear(struct cv_poly *p)
{
	p->n = 0;
	p->nsub = 0;
}

static void poly_free(struct cv_poly *p)
{
	free(p->pt);
	free(p->sub);
	free(p->closed);
	memset(p, 0, sizeof *p);
}

static void canvas_free(struct canvas2d *c)
{
	struct cv_state *s, *p;
	for (s = c->st; s != NULL; s = p) {
		p = s->prev;
		state_free(s, c->w, c->h);
	}
	poly_free(&c->path);
	free(c->px);
	free(c->acc);
	if (c->bm != NULL)
		guit->bitmap->destroy(c->bm);
	free(c);
}

static void canvas_user_data(dom_node_operation op, dom_string *key,
		void *data, struct dom_node *src, struct dom_node *dst)
{
	(void) key; (void) src; (void) dst;
	if (op == DOM_NODE_DELETED && data != NULL)
		canvas_free(data);
}

static bool canvas_alloc(struct canvas2d *c, int w, int h)
{
	uint8_t *px;
	float *acc;

	if (w < 0) w = 0;
	if (h < 0) h = 0;
	if (w > CV_MAX_DIM) w = CV_MAX_DIM;
	if (h > CV_MAX_DIM) h = CV_MAX_DIM;
	px = calloc((size_t) (w ? w : 1) * (h ? h : 1), 4);
	acc = calloc((size_t) (w + 2) * (h ? h : 1), sizeof(float));
	if (px == NULL || acc == NULL) {
		free(px);
		free(acc);
		return false;
	}
	free(c->px);
	free(c->acc);
	c->px = px;
	c->acc = acc;
	c->w = w;
	c->h = h;
	c->bx0 = w; c->by0 = h; c->bx1 = -1; c->by1 = -1;
	if (c->bm != NULL) {
		guit->bitmap->destroy(c->bm);
		c->bm = NULL;
	}
	c->bm_stale = true;
	c->dirty = true;
	return true;
}

static int attr_int(dom_node *node, dom_string *name, int dflt)
{
	dom_string *v = NULL;
	int r = dflt;
	if (dom_element_get_attribute(node, name, &v) == DOM_NO_ERR &&
			v != NULL) {
		const char *s = dom_string_data(v);
		char *end;
		long n;
		while (*s == ' ' || *s == '\t' || *s == '\n') s++;
		n = strtol(s, &end, 10);
		if (end != s && n >= 0)
			r = n > CV_MAX_DIM ? CV_MAX_DIM : (int) n;
		dom_string_unref(v);
	}
	return r;
}

/* exported interface documented in html/canvas2d.h */
struct canvas2d *canvas2d_for_node(struct dom_node *node, bool create)
{
	struct canvas2d *c = NULL;
	void *old = NULL;

	if (dom_node_get_user_data(node, corestring_dom___ns_key_canvas_node_data,
			(void **) &c) == DOM_NO_ERR && c != NULL)
		return c;
	if (!create)
		return NULL;
	c = calloc(1, sizeof *c);
	if (c == NULL)
		return NULL;
	c->st = malloc(sizeof *c->st);
	if (c->st == NULL) {
		free(c);
		return NULL;
	}
	state_default(c->st);
	if (!canvas_alloc(c, attr_int(node, corestring_dom_width, 300),
			attr_int(node, corestring_dom_height, 150))) {
		free(c->st);
		free(c);
		return NULL;
	}
	if (dom_node_set_user_data(node, corestring_dom___ns_key_canvas_node_data,
			c, canvas_user_data, &old) != DOM_NO_ERR) {
		canvas_free(c);
		return NULL;
	}
	return c;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_reset(struct canvas2d *c)
{
	struct cv_state *s, *p;
	for (s = c->st->prev; s != NULL; s = p) {
		p = s->prev;
		state_free(s, c->w, c->h);
	}
	c->st->prev = NULL;
	paint_unref(&c->st->fill);
	paint_unref(&c->st->stroke);
	free(c->st->dash);
	free(c->st->clip);
	fam_free(c->st->fam);
	state_default(c->st);
	poly_clear(&c->path);
	memset(c->px, 0, (size_t) c->w * c->h * 4);
	c->dirty = c->bm_stale = true;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_resize(struct canvas2d *c, int w, int h)
{
	/* setting either dimension clears the canvas and its state */
	if (w != c->w || h != c->h)
		(void) canvas_alloc(c, w, h);
	canvas2d_reset(c);
}

int canvas2d_width(const struct canvas2d *c) { return c->w; }
int canvas2d_height(const struct canvas2d *c) { return c->h; }

/* exported interface documented in html/canvas2d.h */
struct cv_image canvas2d_image(const struct canvas2d *c)
{
	struct cv_image i;
	i.px = c->px;
	i.w = c->w;
	i.h = c->h;
	i.stride = c->w * 4;
	return i;
}

/* exported interface documented in html/canvas2d.h */
bool canvas2d_take_dirty(struct canvas2d *c)
{
	bool d = c->dirty;
	c->dirty = false;
	return d;
}

/* exported interface documented in html/canvas2d.h */
struct bitmap *canvas2d_bitmap(struct canvas2d *c)
{
	uint8_t *buf;
	size_t stride;
	static uint32_t recip[256];
	int x, y, a;
	bool opaque = true;
	const uint8_t *s;
	uint8_t *d;

	if (c->w == 0 || c->h == 0)
		return NULL;
	if (c->bm == NULL) {
		c->bm = guit->bitmap->create(c->w, c->h, BITMAP_NONE);
		if (c->bm == NULL)
			return NULL;
		c->bm_stale = true;
	}
	if (!c->bm_stale)
		return c->bm;
	buf = guit->bitmap->get_buffer(c->bm);
	stride = guit->bitmap->get_rowstride(c->bm);
	if (buf == NULL)
		return NULL;
	if (recip[1] == 0)
		for (a = 1; a < 256; a++)
			recip[a] = (255u * 65536u + a / 2) / a;
	for (y = 0; y < c->h; y++) {
		s = c->px + (size_t) y * c->w * 4;
		d = buf + (size_t) y * stride;
		for (x = 0; x < c->w; x++, s += 4, d += 4) {
			a = s[3];
			opaque &= a == 255;
			if (bitmap_fmt.pma || a == 255 || a == 0) {
				d[bitmap_layout.r] = a ? s[0] : 0;
				d[bitmap_layout.g] = a ? s[1] : 0;
				d[bitmap_layout.b] = a ? s[2] : 0;
			} else {
				/* s * 255 / a, by table: no divides */
				uint32_t r = recip[a];
				d[bitmap_layout.r] = (uint8_t) ((s[0] * r + 32768u) >> 16);
				d[bitmap_layout.g] = (uint8_t) ((s[1] * r + 32768u) >> 16);
				d[bitmap_layout.b] = (uint8_t) ((s[2] * r + 32768u) >> 16);
			}
			d[bitmap_layout.a] = (uint8_t) a;
		}
	}
	/* a canvas painted all over is blitted, not alpha-blended */
	guit->bitmap->set_opaque(c->bm, opaque);
	guit->bitmap->modified(c->bm);
	c->bm_stale = false;
	return c->bm;
}

/* ---- the state stack, transform, parameters ---- */

/* exported interface documented in html/canvas2d.h */
void canvas2d_save(struct canvas2d *c)
{
	struct cv_state *n = state_copy(c->st, c->w, c->h);
	if (n == NULL)
		return;
	n->prev = c->st;
	c->st = n;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_restore(struct canvas2d *c)
{
	struct cv_state *p = c->st->prev;
	if (p == NULL)
		return;
	state_free(c->st, c->w, c->h);
	c->st = p;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_transform(struct canvas2d *c, const double v[6], bool set)
{
	cv_mat m;
	if (!finite6(v, 6))
		return;
	m.a = v[0]; m.b = v[1]; m.c = v[2]; m.d = v[3]; m.e = v[4]; m.f = v[5];
	c->st->m = set ? m : mat_mul(m, c->st->m);
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_get_transform(const struct canvas2d *c, double v[6])
{
	v[0] = c->st->m.a; v[1] = c->st->m.b; v[2] = c->st->m.c;
	v[3] = c->st->m.d; v[4] = c->st->m.e; v[5] = c->st->m.f;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_set_param(struct canvas2d *c, enum cv_param p, double v)
{
	struct cv_state *s = c->st;
	if (v != v)
		return;
	switch (p) {
	case CV_LINE_WIDTH: if (v > 0 && v < 1e9) s->lw = v; break;
	case CV_MITER: if (v > 0 && v < 1e9) s->miter = v; break;
	case CV_CAP: s->cap = (int) v; break;
	case CV_JOIN: s->join = (int) v; break;
	case CV_ALPHA: if (v >= 0 && v <= 1) s->alpha = v; break;
	case CV_DASH_OFFSET: if (fabs(v) < 1e9) s->dash_off = v; break;
	case CV_SMOOTH: s->smooth = v != 0; break;
	}
}

static const char *const OPS[] = {
	"source-over", "source-in", "source-out", "source-atop",
	"destination-over", "destination-in", "destination-out",
	"destination-atop", "lighter", "copy", "xor", "multiply", "screen",
	"overlay", "darken", "lighten", "color-dodge", "color-burn",
	"hard-light", "soft-light", "difference", "exclusion", "hue",
	"saturation", "color", "luminosity", NULL
};
enum { OP_OVER, OP_IN, OP_OUT, OP_ATOP, OP_DOVER, OP_DIN, OP_DOUT, OP_DATOP,
	OP_LIGHTER, OP_COPY, OP_XOR, OP_MULTIPLY, OP_SCREEN, OP_OVERLAY,
	OP_DARKEN, OP_LIGHTEN, OP_DODGE, OP_BURN, OP_HARD, OP_SOFT, OP_DIFF,
	OP_EXCL, OP_HUE, OP_SAT, OP_COLOR, OP_LUM };

/* exported interface documented in html/canvas2d.h */
bool canvas2d_set_op(struct canvas2d *c, const char *name)
{
	int i;
	for (i = 0; OPS[i] != NULL; i++) {
		if (strcmp(OPS[i], name) == 0) {
			c->st->op = i;
			return true;
		}
	}
	return false;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_set_dash(struct canvas2d *c, const double *d, int n)
{
	int i, m = (n % 2) ? n * 2 : n;
	double *nd = NULL;
	for (i = 0; i < n; i++)
		if (!(d[i] >= 0) || d[i] > 1e9)
			return;
	if (m > 0 && (nd = malloc(m * sizeof *nd)) == NULL)
		return;
	for (i = 0; i < m; i++)
		nd[i] = d[i % n];
	free(c->st->dash);
	c->st->dash = nd;
	c->st->ndash = m;
}

/* exported interface documented in html/canvas2d.h */
bool canvas2d_set_color(struct canvas2d *c, bool stroke, const char *css,
		char out[48])
{
	struct cv_paint *p = stroke ? &c->st->stroke : &c->st->fill;
	uint32_t col;
	if (!canvas2d_parse_color(css, &col))
		return false;
	paint_unref(p);
	p->kind = PAINT_COLOR;
	p->color = col;
	color_str(col, out);
	return true;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_set_gradient(struct canvas2d *c, bool stroke, struct cv_grad *g)
{
	struct cv_paint *p = stroke ? &c->st->stroke : &c->st->fill;
	g->refs++;
	paint_unref(p);
	p->kind = PAINT_GRAD;
	p->g = g;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_set_pattern(struct canvas2d *c, bool stroke, struct cv_pattern *pt)
{
	struct cv_paint *p = stroke ? &c->st->stroke : &c->st->fill;
	pt->refs++;
	paint_unref(p);
	p->kind = PAINT_PATTERN;
	p->p = pt;
}

/* ---- fonts ---- */

static bool word_is(const char *s, size_t n, const char *w)
{
	return strlen(w) == n && strncmp(s, w, n) == 0;
}

/* exported interface documented in html/canvas2d.h */
bool canvas2d_set_font(struct canvas2d *c, const char *css, char out[256])
{
	char buf[256], fams[200], *p, *tok;
	const char *style = "", *variant = "";
	int weight = 400;
	double px = -1, v;
	char *end;
	plot_font_generic_family_t gen = PLOT_FONT_FAMILY_SANS_SERIF;
	bool have_gen = false;
	lwc_string *names[8];
	int nnames = 0, i;
	plot_font_flags_t flags = FONTF_NONE;
	size_t n;

	n = strlen(css);
	if (n == 0 || n >= sizeof buf)
		return false;
	for (i = 0; i <= (int) n; i++)
		buf[i] = (char) ((css[i] >= 'A' && css[i] <= 'Z') ? css[i] + 32 : css[i]);
	p = buf;
	/* style, variant and weight words, then the size */
	for (;;) {
		p = (char *) skipws(p);
		tok = p;
		while (*p && *p != ' ' && *p != '\t')
			p++;
		n = (size_t) (p - tok);
		if (n == 0)
			return false;
		if (word_is(tok, n, "normal")) continue;
		if (word_is(tok, n, "italic")) { style = "italic "; flags = FONTF_ITALIC; continue; }
		if (word_is(tok, n, "oblique")) { style = "oblique "; flags = FONTF_OBLIQUE; continue; }
		if (word_is(tok, n, "small-caps")) { variant = "small-caps "; continue; }
		if (word_is(tok, n, "bold") || word_is(tok, n, "bolder")) { weight = 700; continue; }
		if (word_is(tok, n, "lighter")) { weight = 300; continue; }
		if (n == 3 && tok[0] >= '1' && tok[0] <= '9' && tok[1] == '0' &&
				tok[2] == '0') {
			weight = (tok[0] - '0') * 100;
			continue;
		}
		if (word_is(tok, n, "condensed") || word_is(tok, n, "expanded") ||
				word_is(tok, n, "semi-condensed") ||
				word_is(tok, n, "semi-expanded"))
			continue;
		break;
	}
	/* the size, an optional /line-height */
	v = strtod(tok, &end);
	if (end != tok) {
		if (strncmp(end, "px", 2) == 0) { px = v; end += 2; }
		else if (strncmp(end, "pt", 2) == 0) { px = v * 4 / 3; end += 2; }
		else if (strncmp(end, "pc", 2) == 0) { px = v * 16; end += 2; }
		else if (strncmp(end, "in", 2) == 0) { px = v * 96; end += 2; }
		else if (strncmp(end, "cm", 2) == 0) { px = v * 96 / 2.54; end += 2; }
		else if (strncmp(end, "mm", 2) == 0) { px = v * 96 / 25.4; end += 2; }
		else if (strncmp(end, "rem", 3) == 0) { px = v * 16; end += 3; }
		else if (strncmp(end, "em", 2) == 0) { px = v * 10; end += 2; }
		else if (*end == '%') { px = v * 10 / 100; end += 1; }
		else return false;
	} else {
		static const char *const kw[] = { "xx-small", "x-small", "small",
			"medium", "large", "x-large", "xx-large", "xxx-large", NULL };
		static const double kpx[] = { 9, 10, 13, 16, 18, 24, 32, 48 };
		for (i = 0; kw[i] != NULL; i++) {
			if (strncmp(tok, kw[i], strlen(kw[i])) == 0 &&
					(tok[strlen(kw[i])] == ' ' ||
					 tok[strlen(kw[i])] == '/' ||
					 tok[strlen(kw[i])] == 0)) {
				px = kpx[i];
				end = tok + strlen(kw[i]);
				break;
			}
		}
		if (px < 0)
			return false;
	}
	if (!(px >= 0) || px > 10000)
		return false;
	if (*end == '/') {
		end++;
		while (*end && *end != ' ' && *end != '\t')
			end++;
	}
	/* the families */
	p = (char *) skipws(end);
	if (*p == 0)
		return false;
	fams[0] = 0;
	while (*p) {
		char name[96];
		size_t k = 0;
		p = (char *) skipws(p);
		if (*p == '"' || *p == '\'') {
			char q = *p++;
			while (*p && *p != q && k < sizeof name - 1) {
				name[k++] = css[p - buf];
				p++;
			}
			if (*p == q) p++;
		} else {
			while (*p && *p != ',' && k < sizeof name - 1) {
				name[k++] = css[p - buf];
				p++;
			}
			while (k > 0 && (name[k - 1] == ' ' || name[k - 1] == '\t'))
				k--;
		}
		name[k] = 0;
		p = (char *) skipws(p);
		if (*p == ',') p++;
		else if (*p) return false;
		if (k == 0)
			return false;
		if (strlen(fams) + k + 3 < sizeof fams) {
			if (fams[0]) strcat(fams, ", ");
			strcat(fams, name);
		}
		for (i = 0; name[i]; i++)
			if (name[i] >= 'A' && name[i] <= 'Z')
				name[i] = (char) (name[i] + 32);
		if (!have_gen) {
			if (strcmp(name, "serif") == 0) { gen = PLOT_FONT_FAMILY_SERIF; have_gen = true; }
			else if (strcmp(name, "sans-serif") == 0 || strcmp(name, "system-ui") == 0) { gen = PLOT_FONT_FAMILY_SANS_SERIF; have_gen = true; }
			else if (strcmp(name, "monospace") == 0) { gen = PLOT_FONT_FAMILY_MONOSPACE; have_gen = true; }
			else if (strcmp(name, "cursive") == 0) { gen = PLOT_FONT_FAMILY_CURSIVE; have_gen = true; }
			else if (strcmp(name, "fantasy") == 0) { gen = PLOT_FONT_FAMILY_FANTASY; have_gen = true; }
			else if (nnames < 7) {
				lwc_string *ls;
				/* the name as written, for the front end's lookup */
				if (lwc_intern_string(fams + strlen(fams) - k, k, &ls) ==
						lwc_error_ok)
					names[nnames++] = ls;
			}
		}
	}
	/* in place */
	fam_free(c->st->fam);
	c->st->fam = NULL;
	if (nnames > 0 && (c->st->fam = malloc((nnames + 1) *
			sizeof(lwc_string *))) != NULL) {
		for (i = 0; i < nnames; i++)
			c->st->fam[i] = names[i];
		c->st->fam[nnames] = NULL;
	} else {
		for (i = 0; i < nnames; i++)
			lwc_string_unref(names[i]);
	}
	c->st->font.families = (lwc_string * const *) c->st->fam;
	c->st->font.family = gen;
	c->st->font.weight = weight;
	c->st->font.flags = flags;
	c->st->font_px = px;
	c->st->font.size = (plot_style_fixed) (px * 0.75 * PLOT_STYLE_SCALE);
	{
		char sz[32];
		sprintf(sz, "%gpx", px);
		sprintf(out, "%s%s%s%s %s", style, variant,
			weight == 700 ? "bold " : weight != 400 ? "" : "", sz, fams);
		if (weight != 400 && weight != 700) {
			char w[256];
			sprintf(w, "%s%s%d %s %s", style, variant, weight, sz, fams);
			strcpy(out, w);
		}
	}
	return true;
}

/* ---- polygons: the flattened path, in device space ---- */

static bool poly_room(struct cv_poly *p, int pts)
{
	if (p->n + pts > p->cap) {
		int nc = p->cap ? p->cap * 2 : 64;
		double *np;
		while (nc < p->n + pts)
			nc *= 2;
		np = realloc(p->pt, (size_t) nc * 2 * sizeof(double));
		if (np == NULL)
			return false;
		p->pt = np;
		p->cap = nc;
	}
	return true;
}

static void poly_newsub(struct cv_poly *p, double x, double y)
{
	if (p->nsub == p->subcap) {
		int nc = p->subcap ? p->subcap * 2 : 8;
		int *ns = realloc(p->sub, nc * sizeof(int));
		unsigned char *ncl;
		if (ns == NULL)
			return;
		p->sub = ns;
		ncl = realloc(p->closed, nc);
		if (ncl == NULL)
			return;
		p->closed = ncl;
		p->subcap = nc;
	}
	if (!poly_room(p, 1))
		return;
	p->sub[p->nsub] = p->n;
	p->closed[p->nsub] = 0;
	p->nsub++;
	p->pt[p->n * 2] = x;
	p->pt[p->n * 2 + 1] = y;
	p->n++;
}

static void poly_add(struct cv_poly *p, double x, double y)
{
	if (p->nsub == 0) {
		poly_newsub(p, x, y);
		return;
	}
	if (!poly_room(p, 1))
		return;
	p->pt[p->n * 2] = x;
	p->pt[p->n * 2 + 1] = y;
	p->n++;
}

static void poly_close(struct cv_poly *p)
{
	double x, y;
	int s;
	if (p->nsub == 0)
		return;
	s = p->sub[p->nsub - 1];
	p->closed[p->nsub - 1] = 1;
	x = p->pt[s * 2];
	y = p->pt[s * 2 + 1];
	poly_newsub(p, x, y);
}

static int sub_count(const struct cv_poly *p, int i)
{
	return (i + 1 < p->nsub ? p->sub[i + 1] : p->n) - p->sub[i];
}

/* ---- flattening, with the user-to-device matrix m ---- */

static double mat_maxscale(const cv_mat *m)
{
	double s1 = sqrt(m->a * m->a + m->b * m->b);
	double s2 = sqrt(m->c * m->c + m->d * m->d);
	return s1 > s2 ? s1 : s2;
}

static void fl_line(struct cv_poly *p, const cv_mat *m, double x, double y)
{
	double dx, dy;
	mat_pt(m, x, y, &dx, &dy);
	poly_add(p, dx, dy);
}

static void last_pt(const struct cv_poly *p, double *x, double *y)
{
	*x = p->pt[(p->n - 1) * 2];
	*y = p->pt[(p->n - 1) * 2 + 1];
}

static void fl_cubic_dev(struct cv_poly *p, double x0, double y0, double x1,
		double y1, double x2, double y2, double x3, double y3)
{
	double l = sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)) +
		sqrt((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1)) +
		sqrt((x3 - x2) * (x3 - x2) + (y3 - y2) * (y3 - y2));
	int n = (int) ceil(sqrt(l / CV_TOL) / 2), i;
	double t, u;
	if (n < 1) n = 1;
	if (n > 200) n = 200;
	for (i = 1; i <= n; i++) {
		t = (double) i / n;
		u = 1 - t;
		poly_add(p, u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 +
			t * t * t * x3, u * u * u * y0 + 3 * u * u * t * y1 +
			3 * u * t * t * y2 + t * t * t * y3);
	}
}

/* arcs drew nothing on NT 4 PPC (MSVC 4.x): no optimizing these two
 * on the RISC compilers of that age, whose optimizers have bitten
 * this port before */
#if defined(_MSC_VER) && _MSC_VER < 1200 && !defined(_M_IX86)
#pragma optimize("", off)
#endif

/* an arc of the ellipse (cx, cy, rx, ry, rotated rot) from a0, sweeping
 * sw radians; the first point by a line from the current point */
static void fl_ellipse(struct cv_poly *p, const cv_mat *m, double cx,
		double cy, double rx, double ry, double rot, double a0, double sw)
{
	double r = (rx > ry ? rx : ry) * mat_maxscale(m), da, ex, ey, step;
	double cr = cos(rot), sr = sin(rot), ca, sa, cd, sd, t;
	int n, i;
	da = (r > CV_TOL) ? 2 * acos(1 - CV_TOL / r) : M_PI / 2;
	if (!(da > 0.001)) da = 0.001;
	t = (sw < 0 ? -sw : sw) / da;
	n = t < 1 ? 1 : t > 2000 ? 2000 : iceil(t);
	/* the points by rotation, one step at a time: two cos/sin pairs
	 * for the whole arc, not one per point (the error over 2000 steps
	 * stays far below a pixel) */
	step = sw / n;
	ca = cos(a0); sa = sin(a0);
	cd = cos(step); sd = sin(step);
	for (i = 0; i <= n; i++) {
		if (i == n) {
			/* the end exactly where it was asked for */
			ca = cos(a0 + sw); sa = sin(a0 + sw);
		}
		ex = rx * ca;
		ey = ry * sa;
		fl_line(p, m, cx + ex * cr - ey * sr, cy + ex * sr + ey * cr);
		t = ca * cd - sa * sd;
		sa = sa * cd + ca * sd;
		ca = t;
	}
}

static double sweep(double a0, double a1, bool ccw)
{
	double s, tp = 2 * M_PI;
	if (!ccw && a1 - a0 >= tp) return tp;
	if (ccw && a0 - a1 >= tp) return -tp;
	s = fmod(a1 - a0, tp);
	if (!ccw && s < 0) s += tp;
	if (ccw && s > 0) s -= tp;
	return s;
}

#if defined(_MSC_VER) && _MSC_VER < 1200 && !defined(_M_IX86)
#pragma optimize("", on)
#endif

static void fl_arcto(struct cv_poly *p, const cv_mat *m, const double *a)
{
	double x0, y0, x1 = a[0], y1 = a[1], x2 = a[2], y2 = a[3], r = a[4];
	double v1x, v1y, v2x, v2y, l1, l2, cosv, half, dist, bx, by, bl, cx, cy;
	cv_mat inv;
	if (p->nsub == 0) {
		fl_line(p, m, x1, y1);
		return;
	}
	if (!mat_inv(*m, &inv))
		return;
	last_pt(p, &x0, &y0);
	mat_pt(&inv, x0, y0, &x0, &y0);
	v1x = x0 - x1; v1y = y0 - y1;
	v2x = x2 - x1; v2y = y2 - y1;
	l1 = sqrt(v1x * v1x + v1y * v1y);
	l2 = sqrt(v2x * v2x + v2y * v2y);
	if (l1 < 1e-9 || l2 < 1e-9 || r == 0 ||
			fabs(v1x * v2y - v1y * v2x) < 1e-9 * l1 * l2) {
		fl_line(p, m, x1, y1);
		return;
	}
	v1x /= l1; v1y /= l1; v2x /= l2; v2y /= l2;
	cosv = v1x * v2x + v1y * v2y;
	half = acos(cosv < -1 ? -1 : cosv > 1 ? 1 : cosv) / 2;
	dist = r / tan(half);
	bx = v1x + v2x; by = v1y + v2y;
	bl = sqrt(bx * bx + by * by);
	cx = x1 + bx / bl * (r / sin(half));
	cy = y1 + by / bl * (r / sin(half));
	{
		double t1x = x1 + v1x * dist, t1y = y1 + v1y * dist;
		double t2x = x1 + v2x * dist, t2y = y1 + v2y * dist;
		double s0 = atan2(t1y - cy, t1x - cx), s1 = atan2(t2y - cy, t2x - cx);
		bool ccw = (v1x * v2y - v1y * v2x) > 0;
		fl_ellipse(p, m, cx, cy, r, r, 0, s0, sweep(s0, s1, ccw));
	}
}

static void fl_rect(struct cv_poly *p, const cv_mat *m, double x, double y,
		double w, double h)
{
	double dx, dy;
	mat_pt(m, x, y, &dx, &dy);
	poly_newsub(p, dx, dy);
	fl_line(p, m, x + w, y);
	fl_line(p, m, x + w, y + h);
	fl_line(p, m, x, y + h);
	poly_close(p);
}

static void fl_roundrect(struct cv_poly *p, const cv_mat *m, const double *a)
{
	double x = a[0], y = a[1], w = a[2], h = a[3], r[4], f = 1, s;
	double dx, dy;
	int i;
	for (i = 0; i < 4; i++) r[i] = a[4 + i];
	if (w < 0) { x += w; w = -w; s = r[0]; r[0] = r[1]; r[1] = s; s = r[2]; r[2] = r[3]; r[3] = s; }
	if (h < 0) { y += h; h = -h; s = r[0]; r[0] = r[3]; r[3] = s; s = r[1]; r[1] = r[2]; r[2] = s; }
	/* corners that don't fit shrink together */
	if (r[0] + r[1] > w && r[0] + r[1] > 0) f = w / (r[0] + r[1]);
	if (r[3] + r[2] > w && w / (r[3] + r[2]) < f) f = w / (r[3] + r[2]);
	if (r[0] + r[3] > h && h / (r[0] + r[3]) < f) f = h / (r[0] + r[3]);
	if (r[1] + r[2] > h && h / (r[1] + r[2]) < f) f = h / (r[1] + r[2]);
	for (i = 0; i < 4; i++) r[i] *= f;
	mat_pt(m, x + r[0], y, &dx, &dy);
	poly_newsub(p, dx, dy);
	fl_ellipse(p, m, x + w - r[1], y + r[1], r[1], r[1], 0, -M_PI / 2, M_PI / 2);
	fl_ellipse(p, m, x + w - r[2], y + h - r[2], r[2], r[2], 0, 0, M_PI / 2);
	fl_ellipse(p, m, x + r[3], y + h - r[3], r[3], r[3], 0, M_PI / 2, M_PI / 2);
	fl_ellipse(p, m, x + r[0], y + r[0], r[0], r[0], 0, M_PI, M_PI / 2);
	poly_close(p);
}

static const int CMD_ARGS[] = { 2, 2, 4, 6, 6, 5, 8, 4, 8, 0 };
#define CV_PUSH 100	/* addPath's transform: 6 args */
#define CV_POP 101

static void path_op(struct cv_poly *p, const cv_mat *m, int cmd,
		const double *a)
{
	double x0, y0, dx, dy;
	switch (cmd) {
	case CV_MOVE:
		mat_pt(m, a[0], a[1], &dx, &dy);
		poly_newsub(p, dx, dy);
		break;
	case CV_LINE:
		fl_line(p, m, a[0], a[1]);
		break;
	case CV_QUAD:
	case CV_CUBIC:
		if (p->nsub == 0)
			fl_line(p, m, a[0], a[1]);
		last_pt(p, &x0, &y0);
		{
			double c1x, c1y, c2x, c2y, ex, ey;
			mat_pt(m, a[0], a[1], &c1x, &c1y);
			if (cmd == CV_QUAD) {
				mat_pt(m, a[2], a[3], &ex, &ey);
				/* as a cubic */
				fl_cubic_dev(p, x0, y0, x0 + (c1x - x0) * 2 / 3,
					y0 + (c1y - y0) * 2 / 3,
					ex + (c1x - ex) * 2 / 3, ey + (c1y - ey) * 2 / 3,
					ex, ey);
			} else {
				mat_pt(m, a[2], a[3], &c2x, &c2y);
				mat_pt(m, a[4], a[5], &ex, &ey);
				fl_cubic_dev(p, x0, y0, c1x, c1y, c2x, c2y, ex, ey);
			}
		}
		break;
	case CV_ARC:
		fl_ellipse(p, m, a[0], a[1], a[2], a[2], 0, a[3],
			sweep(a[3], a[4], a[5] != 0));
		break;
	case CV_ELLIPSE:
		fl_ellipse(p, m, a[0], a[1], a[2], a[3], a[4], a[5],
			sweep(a[5], a[6], a[7] != 0));
		break;
	case CV_ARCTO:
		fl_arcto(p, m, a);
		break;
	case CV_RECT:
		fl_rect(p, m, a[0], a[1], a[2], a[3]);
		break;
	case CV_ROUNDRECT:
		fl_roundrect(p, m, a);
		break;
	case CV_CLOSE:
		poly_close(p);
		break;
	}
}

/* ---- Path2D: commands in user space ---- */

/* exported interface documented in html/canvas2d.h */
struct cv_path *cv_path_new(void)
{
	return calloc(1, sizeof(struct cv_path));
}

/* exported interface documented in html/canvas2d.h */
void cv_path_free(struct cv_path *p)
{
	if (p != NULL) {
		free(p->d);
		free(p);
	}
}

static void path_put(struct cv_path *p, int cmd, const double *a, int n)
{
	int i;
	if (p->n + n + 1 > p->cap) {
		int nc = p->cap ? p->cap * 2 : 64;
		double *nd;
		while (nc < p->n + n + 1)
			nc *= 2;
		nd = realloc(p->d, nc * sizeof(double));
		if (nd == NULL)
			return;
		p->d = nd;
		p->cap = nc;
	}
	p->d[p->n++] = cmd;
	for (i = 0; i < n; i++)
		p->d[p->n++] = a[i];
}

/* exported interface documented in html/canvas2d.h */
struct cv_path *cv_path_copy(const struct cv_path *p)
{
	struct cv_path *r = cv_path_new();
	if (r == NULL || p == NULL || p->n == 0)
		return r;
	r->d = malloc(p->n * sizeof(double));
	if (r->d == NULL)
		return r;
	memcpy(r->d, p->d, p->n * sizeof(double));
	r->n = r->cap = p->n;
	return r;
}

/* exported interface documented in html/canvas2d.h */
void cv_path_add(struct cv_path *p, const struct cv_path *q, const double m[6])
{
	int i;
	if (q == NULL || q->n == 0 || !finite6(m, 6))
		return;
	path_put(p, CV_PUSH, m, 6);
	/* q's commands as they are: a command and its arguments */
	for (i = 0; i < q->n; ) {
		int cmd = (int) q->d[i], n = cmd == CV_PUSH ? 6 : cmd == CV_POP ?
			0 : (cmd >= 0 && cmd <= CV_CLOSE) ? CMD_ARGS[cmd] : 0;
		if (i + 1 + n > q->n)
			break;
		path_put(p, cmd, q->d + i + 1, n);
		i += 1 + n;
	}
	path_put(p, CV_POP, NULL, 0);
}

static void path_replay(const struct cv_path *q, const cv_mat *base,
		struct cv_poly *out)
{
	cv_mat stack[8], m = *base;
	int sp = 0, i = 0, cmd, n;
	while (i < q->n) {
		cmd = (int) q->d[i++];
		if (cmd == CV_PUSH) {
			cv_mat t;
			if (sp < 8) stack[sp++] = m;
			t.a = q->d[i]; t.b = q->d[i + 1]; t.c = q->d[i + 2];
			t.d = q->d[i + 3]; t.e = q->d[i + 4]; t.f = q->d[i + 5];
			m = mat_mul(t, m);
			i += 6;
			continue;
		}
		if (cmd == CV_POP) {
			if (sp > 0) m = stack[--sp];
			continue;
		}
		if (cmd < 0 || cmd > CV_CLOSE)
			return;
		n = CMD_ARGS[cmd];
		path_op(out, &m, cmd, q->d + i);
		i += n;
	}
}

static bool args_ok(enum cv_cmd cmd, const double *a)
{
	int i;
	if (!finite6(a, CMD_ARGS[cmd]))
		return false;
	(void) i;
	return true;
}

/* exported interface documented in html/canvas2d.h */
bool canvas2d_path(struct canvas2d *c, struct cv_path *p, enum cv_cmd cmd,
		const double *a)
{
	int i;
	if ((cmd == CV_ARC && a[2] < 0) || (cmd == CV_ARCTO && a[4] < 0) ||
			(cmd == CV_ELLIPSE && (a[2] < 0 || a[3] < 0)))
		return false;
	if (cmd == CV_ROUNDRECT)
		for (i = 4; i < 8; i++)
			if (a[i] < 0)
				return false;
	if (!args_ok(cmd, a))
		return true;	/* infinite or NaN arguments: ignored */
	if (p != NULL)
		path_put(p, cmd, a, CMD_ARGS[cmd]);
	else
		path_op(&c->path, &c->st->m, cmd, a);
	return true;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_begin_path(struct canvas2d *c)
{
	poly_clear(&c->path);
}

/* the endpoint arc of SVG as an ellipse command (SVG 1.1 F.6.5) */
static void svg_arc(struct cv_path *p, double x1, double y1, double rx,
		double ry, double phi, int fa, int fs, double x2, double y2)
{
	double cp, sp, dx, dy, x1p, y1p, lam, sq, num, den, cxp, cyp, cx, cy;
	double ux, uy, vx, vy, t1, dt, a[8];
	rx = fabs(rx); ry = fabs(ry);
	if (rx == 0 || ry == 0) {
		a[0] = x2; a[1] = y2;
		path_put(p, CV_LINE, a, 2);
		return;
	}
	phi = phi * M_PI / 180;
	cp = cos(phi); sp = sin(phi);
	dx = (x1 - x2) / 2; dy = (y1 - y2) / 2;
	x1p = cp * dx + sp * dy;
	y1p = -sp * dx + cp * dy;
	lam = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry);
	if (lam > 1) { rx *= sqrt(lam); ry *= sqrt(lam); }
	num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p;
	den = rx * rx * y1p * y1p + ry * ry * x1p * x1p;
	sq = (den == 0 || num < 0) ? 0 : sqrt(num / den);
	if (fa == fs) sq = -sq;
	cxp = sq * rx * y1p / ry;
	cyp = -sq * ry * x1p / rx;
	cx = cp * cxp - sp * cyp + (x1 + x2) / 2;
	cy = sp * cxp + cp * cyp + (y1 + y2) / 2;
	ux = (x1p - cxp) / rx; uy = (y1p - cyp) / ry;
	vx = (-x1p - cxp) / rx; vy = (-y1p - cyp) / ry;
	t1 = atan2(uy, ux);
	dt = atan2(vy, vx) - t1;
	if (!fs && dt > 0) dt -= 2 * M_PI;
	if (fs && dt < 0) dt += 2 * M_PI;
	a[0] = cx; a[1] = cy; a[2] = rx; a[3] = ry; a[4] = phi;
	a[5] = t1; a[6] = t1 + dt; a[7] = fs ? 0 : 1;
	path_put(p, CV_ELLIPSE, a, 8);
}

/* exported interface documented in html/canvas2d.h */
bool cv_path_svg(struct cv_path *p, const char *d)
{
	char cmd = 0;
	double cx = 0, cy = 0, sx = 0, sy = 0, qx = 0, qy = 0, v[7], a[6];
	bool rel, had = false;
	int need, i;
	char last = 0;
	const char *s = d;

	for (;;) {
		s = skipws(s);
		if (*s == 0)
			break;
		if (strchr("MmLlHhVvCcSsQqTtAaZz", *s) != NULL) {
			cmd = *s++;
		} else if (cmd == 0) {
			return had;
		} else if (cmd == 'M') {
			cmd = 'L';
		} else if (cmd == 'm') {
			cmd = 'l';
		} else if (cmd == 'Z' || cmd == 'z') {
			return had;
		}
		rel = cmd >= 'a';
		switch (cmd | 32) {
		case 'z': need = 0; break;
		case 'h': case 'v': need = 1; break;
		case 'm': case 'l': case 't': need = 2; break;
		case 's': case 'q': need = 4; break;
		case 'c': need = 6; break;
		default: need = 7; break;	/* a */
		}
		for (i = 0; i < need; i++) {
			char *end;
			s = skipws(s);
			if (i > 0 && *s == ',') s = skipws(s + 1);
			if ((cmd | 32) == 'a' && (i == 3 || i == 4)) {
				if (*s != '0' && *s != '1')
					return had;
				v[i] = *s++ - '0';
				continue;
			}
			v[i] = strtod(s, &end);
			if (end == s)
				return had;
			s = end;
		}
		s = skipws(s);
		if (*s == ',') s++;
		had = true;
		switch (cmd | 32) {
		case 'm':
			if (rel) { v[0] += cx; v[1] += cy; }
			cx = sx = v[0]; cy = sy = v[1];
			path_put(p, CV_MOVE, v, 2);
			break;
		case 'l': case 'h': case 'v':
			if ((cmd | 32) == 'h') {
				v[0] = rel ? cx + v[0] : v[0];
				v[1] = cy;
			} else if ((cmd | 32) == 'v') {
				v[1] = rel ? cy + v[0] : v[0];
				v[0] = cx;
			} else if (rel) {
				v[0] += cx; v[1] += cy;
			}
			cx = v[0]; cy = v[1];
			path_put(p, CV_LINE, v, 2);
			break;
		case 'c': case 's':
			if ((cmd | 32) == 's') {
				for (i = 3; i >= 0; i--) v[i + 2] = v[i];
				if ((last | 32) == 'c' || (last | 32) == 's') {
					v[0] = 2 * cx - qx; v[1] = 2 * cy - qy;
				} else {
					v[0] = cx; v[1] = cy;
				}
				if (rel) { v[2] += cx; v[3] += cy; v[4] += cx; v[5] += cy; }
			} else if (rel) {
				for (i = 0; i < 6; i += 2) { v[i] += cx; v[i + 1] += cy; }
			}
			qx = v[2]; qy = v[3];
			cx = v[4]; cy = v[5];
			path_put(p, CV_CUBIC, v, 6);
			break;
		case 'q': case 't':
			if ((cmd | 32) == 't') {
				v[2] = v[0]; v[3] = v[1];
				if ((last | 32) == 'q' || (last | 32) == 't') {
					v[0] = 2 * cx - qx; v[1] = 2 * cy - qy;
				} else {
					v[0] = cx; v[1] = cy;
				}
				if (rel) { v[2] += cx; v[3] += cy; }
			} else if (rel) {
				v[0] += cx; v[1] += cy; v[2] += cx; v[3] += cy;
			}
			qx = v[0]; qy = v[1];
			cx = v[2]; cy = v[3];
			path_put(p, CV_QUAD, v, 4);
			break;
		case 'a':
			if (rel) { v[5] += cx; v[6] += cy; }
			svg_arc(p, cx, cy, v[0], v[1], v[2], (int) v[3], (int) v[4],
				v[5], v[6]);
			cx = v[5]; cy = v[6];
			break;
		case 'z':
			path_put(p, CV_CLOSE, a, 0);
			cx = sx; cy = sy;
			break;
		}
		last = cmd;
	}
	return had;
}

/* ---- coverage ---- */

static void acc_line(struct canvas2d *c, double x0, double y0, double x1,
		double y1)
{
	double dir, dxdy, x, xn, dy, d, xa, xb, x0f, x1f, s, a0, am, a1, a2, xmf, t;
	int y, ys, ye, x0i, x1i, xi, W = c->w + 2, lo, hi;
	float *row;

	if (y0 == y1)
		return;
	if (y0 < y1) {
		dir = 1;
	} else {
		dir = -1;
		t = x0; x0 = x1; x1 = t;
		t = y0; y0 = y1; y1 = t;
	}
	if (y1 <= 0 || y0 >= c->h)
		return;
	dxdy = (x1 - x0) / (y1 - y0);
	x = x0;
	if (y0 < 0) {
		x -= y0 * dxdy;
		ys = 0;
	} else {
		ys = (int) y0;
	}
	ye = (int) ceil(y1);
	if (ye > c->h) ye = c->h;
	lo = (int) floor(x0 < x1 ? x0 : x1);
	hi = (int) ceil(x0 < x1 ? x1 : x0) + 1;
	if (lo < 0) lo = 0;
	if (hi > c->w + 1) hi = c->w + 1;
	if (lo < c->bx0) c->bx0 = lo;
	if (hi > c->bx1) c->bx1 = hi;
	if (ys < c->by0) c->by0 = ys;
	if (ye - 1 > c->by1) c->by1 = ye - 1;
	for (y = ys; y < ye; y++) {
		row = c->acc + (size_t) y * W;
		dy = ((y + 1 < y1) ? y + 1 : y1) - ((y > y0) ? y : y0);
		xn = x + dxdy * dy;
		d = dy * dir;
		if (x < xn) { xa = x; xb = xn; } else { xa = xn; xb = x; }
		if (xa < 0) xa = 0;
		if (xb < 0) xb = 0;
		if (xa > c->w) xa = c->w;
		if (xb > c->w) xb = c->w;
		x0i = ifloor(xa);
		x1i = iceil(xb);
		if (x1i <= x0i + 1) {
			xmf = 0.5 * (xa + xb) - x0i;
			row[x0i] += (float) (d - d * xmf);
			row[x0i + 1] += (float) (d * xmf);
		} else {
			s = 1.0 / (xb - xa);
			x0f = xa - x0i;
			a0 = 0.5 * s * (1 - x0f) * (1 - x0f);
			x1f = xb - x1i + 1;
			am = 0.5 * s * x1f * x1f;
			row[x0i] += (float) (d * a0);
			if (x1i == x0i + 2) {
				row[x0i + 1] += (float) (d * (1 - a0 - am));
			} else {
				a1 = s * (1.5 - x0f);
				row[x0i + 1] += (float) (d * (a1 - a0));
				for (xi = x0i + 2; xi < x1i - 1; xi++)
					row[xi] += (float) (d * s);
				a2 = a1 + (x1i - x0i - 3) * s;
				row[x1i - 1] += (float) (d * (1 - a2 - am));
			}
			row[x1i] += (float) (d * am);
		}
		x = xn;
	}
}

/* an edge, cut where it crosses the canvas's left and right edges
 * (coverage left of 0 counts from 0; right of w doesn't show) */
static void cv_line(struct canvas2d *c, double x0, double y0, double x1,
		double y1)
{
	double t, ym, w = c->w;
	if (y0 == y1 || x0 != x0 || x1 != x1 || y0 != y0 || y1 != y1)
		return;
	if ((x0 < 0 && x1 > 0) || (x0 > 0 && x1 < 0)) {
		t = -x0 / (x1 - x0);
		ym = y0 + t * (y1 - y0);
		cv_line(c, x0, y0, 0, ym);
		cv_line(c, 0, ym, x1, y1);
		return;
	}
	if ((x0 < w && x1 > w) || (x0 > w && x1 < w)) {
		t = (w - x0) / (x1 - x0);
		ym = y0 + t * (y1 - y0);
		cv_line(c, x0, y0, w, ym);
		cv_line(c, w, ym, x1, y1);
		return;
	}
	acc_line(c, x0 < 0 ? 0 : x0 > w ? w : x0, y0,
		x1 < 0 ? 0 : x1 > w ? w : x1, y1);
}

static void raster_poly(struct canvas2d *c, const struct cv_poly *p)
{
	int s, i, n, b;
	for (s = 0; s < p->nsub; s++) {
		n = sub_count(p, s);
		b = p->sub[s];
		if (n < 2)
			continue;
		for (i = 0; i < n; i++) {
			int j = (i + 1) % n;
			cv_line(c, p->pt[(b + i) * 2], p->pt[(b + i) * 2 + 1],
				p->pt[(b + j) * 2], p->pt[(b + j) * 2 + 1]);
		}
	}
}

typedef void (*cv_emit)(void *ud, const double *pt, int n);

/* a stroke polygon, wound the same way as every other */
static void emit_raster(void *ud, const double *pt, int n)
{
	struct canvas2d *c = ud;
	double area = 0;
	int i, j;
	for (i = 0; i < n; i++) {
		j = (i + 1) % n;
		area += pt[i * 2] * pt[j * 2 + 1] - pt[j * 2] * pt[i * 2 + 1];
	}
	for (i = 0; i < n; i++) {
		j = (i + 1) % n;
		if (area >= 0)
			cv_line(c, pt[i * 2], pt[i * 2 + 1], pt[j * 2], pt[j * 2 + 1]);
		else
			cv_line(c, pt[j * 2], pt[j * 2 + 1], pt[i * 2], pt[i * 2 + 1]);
	}
}

static double coverage(float sum, bool evenodd)
{
	double a = sum < 0 ? -sum : sum;
	if (!evenodd)
		return a > 1 ? 1 : a;
	a = fmod(a, 2.0);
	return a > 1 ? 2 - a : a;
}

static void acc_reset(struct canvas2d *c)
{
	int y, W = c->w + 2;
	if (c->by1 >= c->by0 && c->bx1 >= c->bx0)
		for (y = c->by0; y <= c->by1; y++)
			memset(c->acc + (size_t) y * W + c->bx0, 0,
				(c->bx1 - c->bx0 + 1) * sizeof(float));
	c->bx0 = c->w; c->by0 = c->h; c->bx1 = -1; c->by1 = -1;
}

/* ---- paint ---- */

static void grad_sample(const struct cv_src *s, double x, double y, double o[4])
{
	const struct cv_grad *g = s->g;
	double u, v, t = 0;
	int i;
	mat_pt(&s->inv, x, y, &u, &v);
	if (g->kind == 0) {
		double dx = g->p[2] - g->p[0], dy = g->p[3] - g->p[1];
		double l = dx * dx + dy * dy;
		t = ((u - g->p[0]) * dx + (v - g->p[1]) * dy) / l;
	} else if (g->kind == 1) {
		double cdx = g->p[3] - g->p[0], cdy = g->p[4] - g->p[1];
		double dr = g->p[5] - g->p[2], pdx = u - g->p[0], pdy = v - g->p[1];
		double A = cdx * cdx + cdy * cdy - dr * dr;
		double B = pdx * cdx + pdy * cdy + g->p[2] * dr;
		double C = pdx * pdx + pdy * pdy - g->p[2] * g->p[2];
		if (fabs(A) < 1e-9) {
			if (B == 0) { o[0] = o[1] = o[2] = o[3] = 0; return; }
			t = C / (2 * B);
			if (g->p[2] + t * dr < 0) { o[0] = o[1] = o[2] = o[3] = 0; return; }
		} else {
			double disc = B * B - A * C, t1, t2;
			if (disc < 0) { o[0] = o[1] = o[2] = o[3] = 0; return; }
			disc = sqrt(disc);
			t1 = (B + disc) / A;
			t2 = (B - disc) / A;
			if (t1 < t2) { double tt = t1; t1 = t2; t2 = tt; }
			if (g->p[2] + t1 * dr >= 0) t = t1;
			else if (g->p[2] + t2 * dr >= 0) t = t2;
			else { o[0] = o[1] = o[2] = o[3] = 0; return; }
		}
	} else {
		t = (atan2(v - g->p[2], u - g->p[1]) - g->p[0]) / (2 * M_PI);
		t -= floor(t);
	}
	i = iround(clamp01(t) * 255);
	o[0] = g->lut[i][0] * (1.0 / 255);
	o[1] = g->lut[i][1] * (1.0 / 255);
	o[2] = g->lut[i][2] * (1.0 / 255);
	o[3] = g->lut[i][3] * (1.0 / 255);
}

static int wrapi(int v, int n)
{
	v %= n;
	return v < 0 ? v + n : v;
}

/* pixel (ix, iy) of the image, or false outside the painted area */
static bool img_px(const struct cv_src *s, int ix, int iy, const uint8_t **p)
{
	if (s->rx) ix = wrapi(ix, s->iw);
	else if (ix < s->cx0 || ix >= s->cx1) return false;
	if (s->ry) iy = wrapi(iy, s->ih);
	else if (iy < s->cy0 || iy >= s->cy1) return false;
	*p = s->img + (size_t) iy * s->istride + ix * 4;
	return true;
}

static void img_sample(const struct cv_src *s, double x, double y, double o[4])
{
	double u, v, fx, fy, w;
	const uint8_t *p;
	int ix, iy, i, k;
	mat_pt(&s->inv, x, y, &u, &v);
	o[0] = o[1] = o[2] = o[3] = 0;
	if (!s->rx && (u < s->cx0 || u >= s->cx1)) return;
	if (!s->ry && (v < s->cy0 || v >= s->cy1)) return;
	if (!s->smooth) {
		if (img_px(s, ifloor(u), ifloor(v), &p))
			for (i = 0; i < 4; i++) o[i] = p[i] * (1.0 / 255);
		return;
	}
	u -= 0.5; v -= 0.5;
	ix = ifloor(u); iy = ifloor(v);
	fx = u - ix; fy = v - iy;
	for (k = 0; k < 4; k++) {
		int jx = ix + (k & 1), jy = iy + (k >> 1);
		/* the edge pixel stands for what is past the edge */
		if (!s->rx) jx = jx < (int) s->cx0 ? (int) s->cx0 :
			jx >= (int) s->cx1 ? (int) s->cx1 - 1 : jx;
		if (!s->ry) jy = jy < (int) s->cy0 ? (int) s->cy0 :
			jy >= (int) s->cy1 ? (int) s->cy1 - 1 : jy;
		w = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy);
		if (img_px(s, jx, jy, &p))
			for (i = 0; i < 4; i++) o[i] += p[i] * (1.0 / 255) * w;
	}
}

static double mask_sample(const struct cv_src *s, double x, double y)
{
	double u, v, fx, fy, r = 0;
	int ix, iy, k, jx, jy;
	mat_pt(&s->minv, x, y, &u, &v);
	u -= 0.5; v -= 0.5;
	ix = ifloor(u); iy = ifloor(v);
	fx = u - ix; fy = v - iy;
	for (k = 0; k < 4; k++) {
		jx = ix + (k & 1); jy = iy + (k >> 1);
		if (jx < 0 || jy < 0 || jx >= s->mw || jy >= s->mh)
			continue;
		r += s->mask[(size_t) jy * s->mw + jx] / 255.0 *
			((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy);
	}
	return r;
}

static void sample(const struct cv_src *s, double x, double y, double o[4])
{
	int i;
	if (s->kind == 0) {
		for (i = 0; i < 4; i++) o[i] = s->pm[i];
	} else if (s->kind == 1) {
		grad_sample(s, x, y, o);
	} else {
		img_sample(s, x, y, o);
	}
	if (s->mask != NULL) {
		double m = mask_sample(s, x, y);
		for (i = 0; i < 4; i++) o[i] *= m;
	}
}

static bool src_paint(struct canvas2d *c, const struct cv_paint *p,
		struct cv_src *s)
{
	cv_mat inv;
	memset(s, 0, sizeof *s);
	s->smooth = c->st->smooth;
	if (p->kind == PAINT_COLOR) {
		double a = (p->color >> 24) / 255.0;
		s->pm[0] = (p->color & 255) / 255.0 * a;
		s->pm[1] = ((p->color >> 8) & 255) / 255.0 * a;
		s->pm[2] = ((p->color >> 16) & 255) / 255.0 * a;
		s->pm[3] = a;
		return true;
	}
	if (!mat_inv(c->st->m, &inv))
		return false;
	if (p->kind == PAINT_GRAD) {
		struct cv_grad *g = p->g;
		bool none = g->n == 0 ||
			(g->kind == 0 && g->p[0] == g->p[2] && g->p[1] == g->p[3]) ||
			(g->kind == 1 && g->p[0] == g->p[3] && g->p[1] == g->p[4] &&
			 g->p[2] == g->p[5]);
		if (none)
			return true;	/* transparent black */
		if (!g->lut_ok)
			grad_lut(g);
		s->kind = 1;
		s->g = g;
		s->inv = inv;
		return true;
	}
	/* pattern */
	{
		cv_mat pinv, total = mat_mul(p->p->m, c->st->m);
		if (!mat_inv(total, &pinv))
			return false;
		s->kind = 2;
		s->inv = pinv;
		s->img = p->p->px;
		s->iw = p->p->w;
		s->ih = p->p->h;
		s->istride = p->p->w * 4;
		s->rx = p->p->rx;
		s->ry = p->p->ry;
		s->cx0 = 0; s->cy0 = 0; s->cx1 = s->iw; s->cy1 = s->ih;
	}
	return true;
}

/* ---- compositing ---- */

static double lum(const double c[3])
{
	return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2];
}

static void clip_color(double c[3])
{
	double l = lum(c), n = c[0], x = c[0];
	int i;
	for (i = 1; i < 3; i++) {
		if (c[i] < n) n = c[i];
		if (c[i] > x) x = c[i];
	}
	for (i = 0; i < 3; i++) {
		if (n < 0) c[i] = l + (c[i] - l) * l / (l - n);
		if (x > 1) c[i] = l + (c[i] - l) * (1 - l) / (x - l);
	}
}

static void set_lum(double c[3], double l)
{
	double d = l - lum(c);
	c[0] += d; c[1] += d; c[2] += d;
	clip_color(c);
}

static double sat(const double c[3])
{
	double n = c[0], x = c[0];
	int i;
	for (i = 1; i < 3; i++) {
		if (c[i] < n) n = c[i];
		if (c[i] > x) x = c[i];
	}
	return x - n;
}

static void set_sat(double c[3], double s)
{
	int mx = 0, mn = 0, md, i;
	for (i = 1; i < 3; i++) {
		if (c[i] > c[mx]) mx = i;
		if (c[i] < c[mn]) mn = i;
	}
	if (mx == mn) {
		c[0] = c[1] = c[2] = 0;
		return;
	}
	md = 3 - mx - mn;
	c[md] = (c[md] - c[mn]) * s / (c[mx] - c[mn]);
	c[mx] = s;
	c[mn] = 0;
}

static double sep(int op, double b, double s)
{
	double d;
	switch (op) {
	case OP_MULTIPLY: return b * s;
	case OP_SCREEN: return b + s - b * s;
	case OP_OVERLAY: return sep(OP_HARD, s, b);
	case OP_DARKEN: return b < s ? b : s;
	case OP_LIGHTEN: return b > s ? b : s;
	case OP_DODGE:
		if (b == 0) return 0;
		if (s >= 1) return 1;
		d = b / (1 - s);
		return d > 1 ? 1 : d;
	case OP_BURN:
		if (b >= 1) return 1;
		if (s <= 0) return 0;
		d = (1 - b) / s;
		return 1 - (d > 1 ? 1 : d);
	case OP_HARD:
		return s <= 0.5 ? b * 2 * s : sep(OP_SCREEN, b, 2 * s - 1);
	case OP_SOFT:
		if (s <= 0.5)
			return b - (1 - 2 * s) * b * (1 - b);
		d = b <= 0.25 ? ((16 * b - 12) * b + 4) * b : sqrt(b);
		return b + (2 * s - 1) * (d - b);
	case OP_DIFF: return fabs(b - s);
	case OP_EXCL: return b + s - 2 * b * s;
	}
	return s;
}

static void blend(uint8_t *dp, const double s[4], int op, double k)
{
	double d[4], o[4], sa = s[3], da, fa = 0, fb = 0, v;
	int i;
	bool pd = true;

	for (i = 0; i < 4; i++)
		d[i] = dp[i] * (1.0 / 255);
	da = d[3];
	switch (op) {
	case OP_OVER: fa = 1; fb = 1 - sa; break;
	case OP_IN: fa = da; fb = 0; break;
	case OP_OUT: fa = 1 - da; fb = 0; break;
	case OP_ATOP: fa = da; fb = 1 - sa; break;
	case OP_DOVER: fa = 1 - da; fb = 1; break;
	case OP_DIN: fa = 0; fb = sa; break;
	case OP_DOUT: fa = 0; fb = 1 - sa; break;
	case OP_DATOP: fa = 1 - da; fb = sa; break;
	case OP_COPY: fa = 1; fb = 0; break;
	case OP_XOR: fa = 1 - da; fb = 1 - sa; break;
	case OP_LIGHTER:
		pd = false;
		for (i = 0; i < 4; i++) o[i] = s[i] + d[i];
		break;
	default: {
		double cs[3], cb[3], B[3];
		pd = false;
		for (i = 0; i < 3; i++) {
			cs[i] = sa > 0 ? s[i] / sa : 0;
			cb[i] = da > 0 ? d[i] / da : 0;
		}
		if (op >= OP_HUE) {
			double t[3];
			for (i = 0; i < 3; i++) t[i] = op == OP_HUE || op == OP_COLOR ? cs[i] : cb[i];
			if (op == OP_HUE) { set_sat(t, sat(cb)); set_lum(t, lum(cb)); }
			else if (op == OP_SAT) { set_sat(t, sat(cs)); set_lum(t, lum(cb)); }
			else if (op == OP_COLOR) { set_lum(t, lum(cb)); }
			else { set_lum(t, lum(cs)); }
			for (i = 0; i < 3; i++) B[i] = t[i];
		} else {
			for (i = 0; i < 3; i++) B[i] = sep(op, cb[i], cs[i]);
		}
		for (i = 0; i < 3; i++)
			o[i] = (1 - sa) * d[i] + (1 - da) * s[i] + sa * da * clamp01(B[i]);
		o[3] = sa + da - sa * da;
		break;
	}
	}
	if (pd)
		for (i = 0; i < 4; i++) o[i] = s[i] * fa + d[i] * fb;
	for (i = 0; i < 4; i++) {
		v = d[i] + k * (clamp01(o[i]) - d[i]);
		dp[i] = (uint8_t) iround(clamp01(v) * 255);
	}
	/* premultiplied: no channel above alpha */
	for (i = 0; i < 3; i++)
		if (dp[i] > dp[3]) dp[i] = dp[3];
}

static bool unbounded(int op)
{
	return op == OP_IN || op == OP_OUT || op == OP_DIN || op == OP_DATOP ||
		op == OP_COPY;
}

/* paint the accumulated coverage with src, then clear it */
static void composite(struct canvas2d *c, const struct cv_src *src,
		bool evenodd)
{
	int op = c->st->op, x, y, y0, y1, x0, i, W = c->w + 2, ia, cb;
	double alpha = c->st->alpha, cov, k, s[4];
	bool ub = unbounded(op), fast, ifast;
	const uint8_t *clip = c->st->clip;
	float *row, sum;
	uint8_t *dp, fc[4];

	if (c->w == 0 || c->h == 0) {
		acc_reset(c);
		return;
	}
	/* source-over without a text mask, the usual case, is done in
	 * integers (see ipaint below); every other operator in doubles */
	ifast = src->mask == NULL && op == OP_OVER;
	fast = src->kind == 0 && ifast && src->pm[3] * alpha >= 1 &&
		clip == NULL;
	for (i = 0; i < 4; i++)
		fc[i] = (uint8_t) iround(src->pm[i] * 255);
	ia = iround(clamp01(alpha) * 256);
	y0 = ub ? 0 : c->by0;
	y1 = ub ? c->h - 1 : c->by1;
	x0 = ub ? 0 : c->bx0;
	if (y1 > c->h - 1) y1 = c->h - 1;
	for (y = y0; y <= y1; y++) {
		row = c->acc + (size_t) y * W;
		sum = 0;
		for (x = x0; x < c->w; x++) {
			sum += row[x];
			if (!ub && x > c->bx1 && sum == 0)
				break;
			cov = coverage(sum, evenodd);
			if (cov <= 0.002 && !ub)
				continue;
			cb = clip ? clip[(size_t) y * c->w + x] : 255;
			if (cb == 0)
				continue;
			k = cb * (1.0 / 255);
			dp = c->px + ((size_t) y * c->w + x) * 4;
			if (fast && cov >= 0.998) {
				memcpy(dp, fc, 4);
				continue;
			}
			if (ifast) {
				/* weight 0..256 from coverage, globalAlpha and
				 * clip; source and result premultiplied bytes */
				int w = iround(cov * 256), sb[4], inv, v;
				w = (w * ia) >> 8;
				if (clip)
					w = (w * (cb + (cb >> 7))) >> 8;
				if (src->kind == 0) {
					for (i = 0; i < 4; i++) sb[i] = fc[i];
				} else {
					sample(src, x + 0.5, y + 0.5, s);
					for (i = 0; i < 4; i++)
						sb[i] = iround(clamp01(s[i]) * 255);
				}
				for (i = 0; i < 4; i++)
					sb[i] = (sb[i] * w + 128) >> 8;
				inv = 255 - sb[3];
				for (i = 0; i < 4; i++) {
					/* dp * inv / 255, rounded */
					v = dp[i] * inv + 128;
					dp[i] = (uint8_t) (sb[i] + ((v + (v >> 8)) >> 8));
				}
				continue;
			}
			sample(src, x + 0.5, y + 0.5, s);
			for (i = 0; i < 4; i++)
				s[i] *= cov * alpha;
			blend(dp, s, op, k);
		}
	}
	acc_reset(c);
	c->dirty = c->bm_stale = true;
}

/* ---- strokes ---- */

static void circle(double cx, double cy, double r, cv_emit emit, void *ud)
{
	double pts[2 * 130];
	int n, i;
	n = (r > CV_TOL) ? (int) ceil(M_PI / acos(1 - CV_TOL / r)) : 4;
	if (n < 8) n = 8;
	if (n > 128) n = 128;
	for (i = 0; i < n; i++) {
		pts[i * 2] = cx + r * cos(2 * M_PI * i / n);
		pts[i * 2 + 1] = cy + r * sin(2 * M_PI * i / n);
	}
	emit(ud, pts, n);
}

struct stroke_style {
	double hw, miter;
	int cap, join;
};

static void join(const struct stroke_style *st, double px, double py,
		double d0x, double d0y, double d1x, double d1y, cv_emit emit,
		void *ud)
{
	double cr = d0x * d1y - d0y * d1x, dot = d0x * d1x + d0y * d1y;
	double sgn = cr > 0 ? -1 : 1, n0x, n0y, n1x, n1y, pts[8];
	if (fabs(cr) < 1e-12 && dot > 0)
		return;
	if (st->join == 1) {
		circle(px, py, st->hw, emit, ud);
		return;
	}
	n0x = -d0y * st->hw * sgn; n0y = d0x * st->hw * sgn;
	n1x = -d1y * st->hw * sgn; n1y = d1x * st->hw * sgn;
	pts[0] = px; pts[1] = py;
	pts[2] = px + n0x; pts[3] = py + n0y;
	if (st->join == 0 && dot > -0.999999 &&
			1 / sqrt((1 + dot) / 2) <= st->miter) {
		double mx = (n0x + n1x) / (1 + dot), my = (n0y + n1y) / (1 + dot);
		pts[4] = px + mx; pts[5] = py + my;
		pts[6] = px + n1x; pts[7] = py + n1y;
		emit(ud, pts, 4);
	} else {
		pts[4] = px + n1x; pts[5] = py + n1y;
		emit(ud, pts, 3);
	}
}

static void cap(const struct stroke_style *st, double px, double py,
		double dx, double dy, cv_emit emit, void *ud)
{
	double nx = -dy * st->hw, ny = dx * st->hw, pts[8];
	if (st->cap == 1) {
		circle(px, py, st->hw, emit, ud);
	} else if (st->cap == 2) {
		pts[0] = px + nx; pts[1] = py + ny;
		pts[2] = px + nx + dx * st->hw; pts[3] = py + ny + dy * st->hw;
		pts[4] = px - nx + dx * st->hw; pts[5] = py - ny + dy * st->hw;
		pts[6] = px - nx; pts[7] = py - ny;
		emit(ud, pts, 4);
	}
}

static void stroke_line(const struct stroke_style *st, const double *in,
		int n, bool closed, bool degenerate_ok, cv_emit emit, void *ud)
{
	double *q, pts[8], dx, dy, l, pdx = 0, pdy = 0, fdx = 0, fdy = 0;
	int m = 0, i, segs;

	if (n < 1)
		return;
	q = malloc((size_t) n * 2 * sizeof(double));
	if (q == NULL)
		return;
	for (i = 0; i < n; i++) {
		if (m > 0 && fabs(in[i * 2] - q[(m - 1) * 2]) < 1e-9 &&
				fabs(in[i * 2 + 1] - q[(m - 1) * 2 + 1]) < 1e-9)
			continue;
		q[m * 2] = in[i * 2];
		q[m * 2 + 1] = in[i * 2 + 1];
		m++;
	}
	if (closed && m > 2 && fabs(q[0] - q[(m - 1) * 2]) < 1e-9 &&
			fabs(q[1] - q[(m - 1) * 2 + 1]) < 1e-9)
		m--;
	if (m == 1) {
		/* a zero-length subpath: its caps only */
		if (degenerate_ok && n >= 2 && !closed) {
			if (st->cap == 1) {
				circle(q[0], q[1], st->hw, emit, ud);
			} else if (st->cap == 2) {
				pts[0] = q[0] - st->hw; pts[1] = q[1] - st->hw;
				pts[2] = q[0] + st->hw; pts[3] = q[1] - st->hw;
				pts[4] = q[0] + st->hw; pts[5] = q[1] + st->hw;
				pts[6] = q[0] - st->hw; pts[7] = q[1] + st->hw;
				emit(ud, pts, 4);
			}
		}
		free(q);
		return;
	}
	if (m < 2) {
		free(q);
		return;
	}
	segs = closed ? m : m - 1;
	for (i = 0; i < segs; i++) {
		int j = (i + 1) % m;
		double ax = q[i * 2], ay = q[i * 2 + 1], bx = q[j * 2], by = q[j * 2 + 1];
		dx = bx - ax; dy = by - ay;
		l = sqrt(dx * dx + dy * dy);
		dx /= l; dy /= l;
		pts[0] = ax - dy * st->hw; pts[1] = ay + dx * st->hw;
		pts[2] = bx - dy * st->hw; pts[3] = by + dx * st->hw;
		pts[4] = bx + dy * st->hw; pts[5] = by - dx * st->hw;
		pts[6] = ax + dy * st->hw; pts[7] = ay - dx * st->hw;
		emit(ud, pts, 4);
		if (i == 0) {
			fdx = dx; fdy = dy;
			if (!closed)
				cap(st, ax, ay, -dx, -dy, emit, ud);
		} else {
			join(st, ax, ay, pdx, pdy, dx, dy, emit, ud);
		}
		if (i == segs - 1) {
			if (closed)
				join(st, bx, by, dx, dy, fdx, fdy, emit, ud);
			else
				cap(st, bx, by, dx, dy, emit, ud);
		}
		pdx = dx; pdy = dy;
	}
	free(q);
}

struct dash_ctx {
	const struct stroke_style *st;
	cv_emit emit;
	void *ud;
	double *buf;
	int n, cap;
};

static void dash_pt(struct dash_ctx *d, double x, double y)
{
	if (d->n == d->cap) {
		int nc = d->cap ? d->cap * 2 : 32;
		double *nb = realloc(d->buf, (size_t) nc * 2 * sizeof(double));
		if (nb == NULL)
			return;
		d->buf = nb;
		d->cap = nc;
	}
	d->buf[d->n * 2] = x;
	d->buf[d->n * 2 + 1] = y;
	d->n++;
}

static void dash_flush(struct dash_ctx *d)
{
	if (d->n >= 2)
		stroke_line(d->st, d->buf, d->n, false, true, d->emit, d->ud);
	d->n = 0;
}

/* a polyline cut into dashes (lengths in device units), each stroked */
static void dash_line(const struct stroke_style *st, const double *pts, int n,
		bool closed, const double *dash, int nd, double off, cv_emit emit,
		void *ud)
{
	struct dash_ctx d;
	double total = 0, rem, ax, ay, bx, by, l, t;
	int idx = 0, i, segs, guard = 0;
	bool on;

	for (i = 0; i < nd; i++)
		total += dash[i];
	if (!(total > 0)) {
		stroke_line(st, pts, n, closed, true, emit, ud);
		return;
	}
	memset(&d, 0, sizeof d);
	d.st = st; d.emit = emit; d.ud = ud;
	off = fmod(off, total);
	if (off < 0) off += total;
	while (off >= dash[idx] && guard++ < 4 * nd) {
		off -= dash[idx];
		idx = (idx + 1) % nd;
	}
	rem = dash[idx] - off;
	on = (idx % 2) == 0;
	if (on)
		dash_pt(&d, pts[0], pts[1]);
	segs = closed ? n : n - 1;
	for (i = 0; i < segs; i++) {
		int j = (i + 1) % n;
		ax = pts[i * 2]; ay = pts[i * 2 + 1];
		bx = pts[j * 2]; by = pts[j * 2 + 1];
		l = sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
		t = 0;
		guard = 0;
		while (l - t > rem && guard++ < 100000) {
			double px, py;
			t += rem;
			px = ax + (bx - ax) * t / l;
			py = ay + (by - ay) * t / l;
			if (on) {
				dash_pt(&d, px, py);
				dash_flush(&d);
			} else {
				dash_pt(&d, px, py);
			}
			idx = (idx + 1) % nd;
			on = !on;
			rem = dash[idx];
		}
		rem -= l - t;
		if (on)
			dash_pt(&d, bx, by);
	}
	if (on)
		dash_flush(&d);
	free(d.buf);
}

static void stroke_poly(struct canvas2d *c, const struct cv_poly *p,
		cv_emit emit, void *ud)
{
	struct stroke_style st;
	double sc = mat_scale(&c->st->m), *dash = NULL;
	int s, i;

	st.hw = c->st->lw / 2 * sc;
	st.miter = c->st->miter;
	st.cap = c->st->cap;
	st.join = c->st->join;
	if (!(st.hw > 0))
		return;
	if (c->st->ndash > 0 && (dash = malloc(c->st->ndash * sizeof(double))) != NULL)
		for (i = 0; i < c->st->ndash; i++)
			dash[i] = c->st->dash[i] * sc;
	for (s = 0; s < p->nsub; s++) {
		int n = sub_count(p, s);
		const double *pts = p->pt + p->sub[s] * 2;
		if (dash != NULL && n >= 2)
			dash_line(&st, pts, n, p->closed[s] != 0, dash,
				c->st->ndash, c->st->dash_off * sc, emit, ud);
		else
			stroke_line(&st, pts, n, p->closed[s] != 0, true, emit, ud);
	}
	free(dash);
}

/* ---- drawing ---- */

static const struct cv_poly *path_for(struct canvas2d *c, struct cv_path *p,
		struct cv_poly *tmp)
{
	if (p == NULL)
		return &c->path;
	memset(tmp, 0, sizeof *tmp);
	path_replay(p, &c->st->m, tmp);
	return tmp;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_fill(struct canvas2d *c, struct cv_path *p, bool evenodd)
{
	struct cv_poly tmp;
	const struct cv_poly *poly = path_for(c, p, &tmp);
	struct cv_src src;
	raster_poly(c, poly);
	if (src_paint(c, &c->st->fill, &src))
		composite(c, &src, evenodd);
	else
		acc_reset(c);
	if (p != NULL)
		poly_free(&tmp);
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_stroke(struct canvas2d *c, struct cv_path *p)
{
	struct cv_poly tmp;
	const struct cv_poly *poly = path_for(c, p, &tmp);
	struct cv_src src;
	stroke_poly(c, poly, emit_raster, c);
	if (src_paint(c, &c->st->stroke, &src))
		composite(c, &src, false);
	else
		acc_reset(c);
	if (p != NULL)
		poly_free(&tmp);
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_clip(struct canvas2d *c, struct cv_path *p, bool evenodd)
{
	struct cv_poly tmp;
	const struct cv_poly *poly = path_for(c, p, &tmp);
	uint8_t *m, *old = c->st->clip;
	int x, y, W = c->w + 2;
	float *row, sum;

	raster_poly(c, poly);
	m = calloc((size_t) (c->w ? c->w : 1) * (c->h ? c->h : 1), 1);
	if (m != NULL && c->by1 >= c->by0) {
		for (y = c->by0; y <= c->by1 && y < c->h; y++) {
			row = c->acc + (size_t) y * W;
			sum = 0;
			for (x = c->bx0; x < c->w; x++) {
				sum += row[x];
				m[(size_t) y * c->w + x] = (uint8_t) floor(
					coverage(sum, evenodd) * 255 + 0.5);
			}
		}
	}
	acc_reset(c);
	if (p != NULL)
		poly_free(&tmp);
	if (m == NULL)
		return;
	if (old != NULL) {
		size_t i, n = (size_t) c->w * c->h;
		for (i = 0; i < n; i++)
			m[i] = (uint8_t) ((m[i] * old[i] + 127) / 255);
		free(old);
	}
	c->st->clip = m;
}

static int winding(const double *pt, int n, double x, double y)
{
	int i, j, w = 0;
	for (i = 0; i < n; i++) {
		double x0, y0, x1, y1;
		j = (i + 1) % n;
		x0 = pt[i * 2]; y0 = pt[i * 2 + 1];
		x1 = pt[j * 2]; y1 = pt[j * 2 + 1];
		if (y0 <= y && y1 > y) {
			if ((x1 - x0) * (y - y0) - (x - x0) * (y1 - y0) > 0) w++;
		} else if (y0 > y && y1 <= y) {
			if ((x1 - x0) * (y - y0) - (x - x0) * (y1 - y0) < 0) w--;
		}
	}
	return w;
}

/* exported interface documented in html/canvas2d.h */
bool canvas2d_in_path(struct canvas2d *c, struct cv_path *p, double x,
		double y, bool evenodd)
{
	struct cv_poly tmp;
	const struct cv_poly *poly;
	int s, w = 0;
	if (x != x || y != y)
		return false;
	poly = path_for(c, p, &tmp);
	for (s = 0; s < poly->nsub; s++)
		if (sub_count(poly, s) >= 3)
			w += winding(poly->pt + poly->sub[s] * 2, sub_count(poly, s),
				x, y);
	if (p != NULL)
		poly_free(&tmp);
	return evenodd ? (w & 1) != 0 : w != 0;
}

struct hit { double x, y; bool in; };

static void emit_hit(void *ud, const double *pt, int n)
{
	struct hit *h = ud;
	if (!h->in && winding(pt, n, h->x, h->y) != 0)
		h->in = true;
}

/* exported interface documented in html/canvas2d.h */
bool canvas2d_in_stroke(struct canvas2d *c, struct cv_path *p, double x,
		double y)
{
	struct cv_poly tmp;
	const struct cv_poly *poly;
	struct hit h;
	if (x != x || y != y)
		return false;
	poly = path_for(c, p, &tmp);
	h.x = x; h.y = y; h.in = false;
	stroke_poly(c, poly, emit_hit, &h);
	if (p != NULL)
		poly_free(&tmp);
	return h.in;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_rect(struct canvas2d *c, int what, const double r[4])
{
	struct cv_poly tmp;
	struct cv_src src;
	int x, y, W = c->w + 2;
	float *row, sum;
	double k;

	if (!finite6(r, 4))
		return;
	memset(&tmp, 0, sizeof tmp);
	if (what == 1) {
		if (r[2] == 0 && r[3] == 0) return;
		fl_rect(&tmp, &c->st->m, r[0], r[1], r[2], r[3]);
		stroke_poly(c, &tmp, emit_raster, c);
		if (src_paint(c, &c->st->stroke, &src))
			composite(c, &src, false);
		else
			acc_reset(c);
		poly_free(&tmp);
		return;
	}
	if (r[2] == 0 || r[3] == 0) return;
	fl_rect(&tmp, &c->st->m, r[0], r[1], r[2], r[3]);
	raster_poly(c, &tmp);
	poly_free(&tmp);
	if (what == 0) {
		if (src_paint(c, &c->st->fill, &src))
			composite(c, &src, false);
		else
			acc_reset(c);
		return;
	}
	/* clearRect: transparent black, under the clip only */
	for (y = c->by0; y <= c->by1 && y < c->h; y++) {
		row = c->acc + (size_t) y * W;
		sum = 0;
		for (x = c->bx0; x < c->w; x++) {
			uint8_t *dp;
			int i;
			sum += row[x];
			k = coverage(sum, false) *
				(c->st->clip ? c->st->clip[(size_t) y * c->w + x] / 255.0 : 1);
			if (k <= 0) continue;
			dp = c->px + ((size_t) y * c->w + x) * 4;
			for (i = 0; i < 4; i++)
				dp[i] = (uint8_t) iround(dp[i] * (1 - k));
		}
	}
	acc_reset(c);
	c->dirty = c->bm_stale = true;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_draw_image(struct canvas2d *c, struct cv_image img,
		const double sv[4], const double dv[4])
{
	double sx = sv[0], sy = sv[1], sw = sv[2], sh = sv[3];
	double dx = dv[0], dy = dv[1], dw = dv[2], dh = dv[3], f;
	struct cv_poly tmp;
	struct cv_src src;
	cv_mat s2u, total;

	if (!finite6(sv, 4) || !finite6(dv, 4) || img.px == NULL)
		return;
	if (sw < 0) { sx += sw; sw = -sw; }
	if (sh < 0) { sy += sh; sh = -sh; }
	if (dw < 0) { dx += dw; dw = -dw; }
	if (dh < 0) { dy += dh; dh = -dh; }
	if (sw == 0 || sh == 0 || dw == 0 || dh == 0)
		return;
	/* the source rectangle cut to the image, the destination with it */
	if (sx < 0) { f = -sx / sw; dx += f * dw; dw -= f * dw; sw += sx; sx = 0; }
	if (sy < 0) { f = -sy / sh; dy += f * dh; dh -= f * dh; sh += sy; sy = 0; }
	if (sx + sw > img.w) { f = (sx + sw - img.w) / sw; dw -= f * dw; sw = img.w - sx; }
	if (sy + sh > img.h) { f = (sy + sh - img.h) / sh; dh -= f * dh; sh = img.h - sy; }
	if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
		return;
	s2u.a = dw / sw; s2u.b = 0; s2u.c = 0; s2u.d = dh / sh;
	s2u.e = dx - sx * dw / sw; s2u.f = dy - sy * dh / sh;
	total = mat_mul(s2u, c->st->m);
	memset(&src, 0, sizeof src);
	if (!mat_inv(total, &src.inv))
		return;
	src.kind = 2;
	src.img = img.px;
	src.iw = img.w;
	src.ih = img.h;
	src.istride = img.stride;
	src.cx0 = sx; src.cy0 = sy; src.cx1 = sx + sw; src.cy1 = sy + sh;
	src.smooth = c->st->smooth;
	memset(&tmp, 0, sizeof tmp);
	fl_rect(&tmp, &c->st->m, dx, dy, dw, dh);
	raster_poly(c, &tmp);
	poly_free(&tmp);
	composite(c, &src, false);
}

/* exported interface documented in html/canvas2d.h */
bool canvas2d_measure(struct canvas2d *c, const char *utf8, double out[3])
{
	plot_font_style_t fs = c->st->font;
	uint8_t *mask = NULL;
	int w = 0, mw, mh, asc, desc;

	if (guit->layout != NULL && guit->layout->width != NULL)
		guit->layout->width(&fs, utf8, strlen(utf8), &w);
	out[0] = w;
	out[1] = c->st->font_px * 0.8;
	out[2] = c->st->font_px * 0.2;
	if (canvas2d_text_render != NULL && canvas2d_text_render(&fs, "M", 1,
			&mask, &mw, &mh, &asc, &desc)) {
		out[1] = asc;
		out[2] = desc;
		free(mask);
	}
	return true;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_text(struct canvas2d *c, const char *utf8, double x, double y,
		double max_w, bool stroke, int align, int baseline, bool rtl)
{
	plot_font_style_t fs = c->st->font;
	double s = mat_scale(&c->st->m), wu, hs = 1, ox, top, au, du;
	uint8_t *mask = NULL;
	int mw, mh, asc, desc, lw = 0;
	struct cv_poly tmp;
	struct cv_src src;
	cv_mat inv, t;
	size_t len = strlen(utf8);

	if (canvas2d_text_render == NULL || len == 0 || !(s > 0) ||
			x != x || y != y)
		return;
	if (s > 16) s = 16;
	if (c->st->font_px * s < 1)
		return;
	fs.size = (plot_style_fixed) (c->st->font_px * s * 0.75 * PLOT_STYLE_SCALE);
	if (!canvas2d_text_render(&fs, utf8, len, &mask, &mw, &mh, &asc, &desc))
		return;
	if (guit->layout != NULL && guit->layout->width != NULL)
		guit->layout->width(&fs, utf8, len, &lw);
	wu = lw / s;
	if (max_w >= 0 && wu > max_w) {
		if (max_w <= 0) {
			free(mask);
			return;
		}
		hs = max_w / wu;
	}
	if (align == 0) align = rtl ? 3 : 2;
	if (align == 1) align = rtl ? 2 : 3;
	ox = align == 3 ? x - wu * hs : align == 4 ? x - wu * hs / 2 : x;
	au = asc / s;
	du = desc / s;
	switch (baseline) {
	case 1: case 2: top = y; break;
	case 3: top = y - (au + du) / 2; break;
	case 4: case 5: top = y - (au + du); break;
	default: top = y - au; break;
	}
	if (!src_paint(c, stroke ? &c->st->stroke : &c->st->fill, &src) ||
			!mat_inv(c->st->m, &inv)) {
		free(mask);
		return;
	}
	t.a = s / hs; t.b = 0; t.c = 0; t.d = s;
	t.e = -ox * s / hs; t.f = -top * s;
	src.mask = mask;
	src.mw = mw;
	src.mh = mh;
	src.minv = mat_mul(inv, t);
	memset(&tmp, 0, sizeof tmp);
	fl_rect(&tmp, &c->st->m, ox, top, mw / s * hs, mh / s);
	raster_poly(c, &tmp);
	poly_free(&tmp);
	composite(c, &src, false);
	free(mask);
}

/* ---- pixels ---- */

/* exported interface documented in html/canvas2d.h */
uint8_t *canvas2d_get_data(struct canvas2d *c, int x, int y, int w, int h)
{
	uint8_t *r = calloc((size_t) (w ? w : 1) * (h ? h : 1), 4), *d;
	const uint8_t *s;
	int i, j, a;
	if (r == NULL)
		return NULL;
	for (j = 0; j < h; j++) {
		if (y + j < 0 || y + j >= c->h)
			continue;
		for (i = 0; i < w; i++) {
			if (x + i < 0 || x + i >= c->w)
				continue;
			s = c->px + ((size_t) (y + j) * c->w + x + i) * 4;
			d = r + ((size_t) j * w + i) * 4;
			a = s[3];
			if (a == 0)
				continue;
			d[0] = (uint8_t) ((s[0] * 255 + a / 2) / a);
			d[1] = (uint8_t) ((s[1] * 255 + a / 2) / a);
			d[2] = (uint8_t) ((s[2] * 255 + a / 2) / a);
			d[3] = (uint8_t) a;
		}
	}
	return r;
}

/* exported interface documented in html/canvas2d.h */
void canvas2d_put_data(struct canvas2d *c, const uint8_t *rgba, int w, int h,
		int dx, int dy, int x0, int y0, int x1, int y1)
{
	int i, j, a;
	const uint8_t *s;
	uint8_t *d;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > w) x1 = w;
	if (y1 > h) y1 = h;
	for (j = y0; j < y1; j++) {
		if (dy + j < 0 || dy + j >= c->h)
			continue;
		for (i = x0; i < x1; i++) {
			if (dx + i < 0 || dx + i >= c->w)
				continue;
			s = rgba + ((size_t) j * w + i) * 4;
			d = c->px + ((size_t) (dy + j) * c->w + dx + i) * 4;
			a = s[3];
			d[0] = (uint8_t) ((s[0] * a + 127) / 255);
			d[1] = (uint8_t) ((s[1] * a + 127) / 255);
			d[2] = (uint8_t) ((s[2] * a + 127) / 255);
			d[3] = (uint8_t) a;
		}
	}
	c->dirty = c->bm_stale = true;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t) (v >> 24); p[1] = (uint8_t) (v >> 16);
	p[2] = (uint8_t) (v >> 8); p[3] = (uint8_t) v;
}

static uint8_t *png_chunk(uint8_t *p, const char *type, const uint8_t *data,
		uint32_t len)
{
	uLong crc;
	put32(p, len);
	memcpy(p + 4, type, 4);
	if (len > 0)
		memcpy(p + 8, data, len);
	crc = crc32(0L, Z_NULL, 0);
	crc = crc32(crc, p + 4, len + 4);
	put32(p + 8 + len, (uint32_t) crc);
	return p + 12 + len;
}

/* exported interface documented in html/canvas2d.h */
uint8_t *canvas2d_png(struct canvas2d *c, size_t *len)
{
	static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	uint8_t *raw, *z, *out, *p, ihdr[13];
	uLongf zlen;
	size_t rl = (size_t) (c->w * 4 + 1) * c->h;
	uint8_t *data;
	int y;

	if (c->w == 0 || c->h == 0)
		return NULL;
	data = canvas2d_get_data(c, 0, 0, c->w, c->h);
	raw = malloc(rl);
	if (data == NULL || raw == NULL) {
		free(data);
		free(raw);
		return NULL;
	}
	for (y = 0; y < c->h; y++) {
		raw[(size_t) y * (c->w * 4 + 1)] = 0;
		memcpy(raw + (size_t) y * (c->w * 4 + 1) + 1,
			data + (size_t) y * c->w * 4, (size_t) c->w * 4);
	}
	free(data);
	zlen = compressBound((uLong) rl);
	z = malloc(zlen);
	if (z == NULL || compress2(z, &zlen, raw, (uLong) rl, 6) != Z_OK) {
		free(z);
		free(raw);
		return NULL;
	}
	free(raw);
	out = malloc(8 + 25 + 12 + zlen + 12);
	if (out == NULL) {
		free(z);
		return NULL;
	}
	memcpy(out, sig, 8);
	put32(ihdr, (uint32_t) c->w);
	put32(ihdr + 4, (uint32_t) c->h);
	ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
	p = png_chunk(out + 8, "IHDR", ihdr, 13);
	p = png_chunk(p, "IDAT", z, (uint32_t) zlen);
	p = png_chunk(p, "IEND", NULL, 0);
	free(z);
	*len = (size_t) (p - out);
	return out;
}
