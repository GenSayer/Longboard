/*
 * Copyright 2004-2008 James Bursa <bursa@users.sourceforge.net>
 * Copyright 2004-2007 John M Bell <jmb202@ecs.soton.ac.uk>
 * Copyright 2004-2007 Richard Wilson <info@tinct.net>
 * Copyright 2005-2006 Adrian Lees <adrianl@users.sourceforge.net>
 * Copyright 2006 Rob Kendrick <rjek@netsurf-browser.org>
 * Copyright 2008 Michael Drake <tlsa@netsurf-browser.org>
 * Copyright 2009 Paul Blokus <paul_pl@users.sourceforge.net>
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
 *
 * Redrawing CONTENT_HTML implementation.
 */

#include "utils/config.h"
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dom/dom.h>

#include "utils/log.h"
#include "utils/messages.h"
#include "utils/utils.h"
#include "utils/nsoption.h"
#include "utils/corestrings.h"
#include "netsurf/content.h"
#include "netsurf/browser_window.h"
#include "netsurf/plotters.h"
#include "netsurf/bitmap.h"
#include "netsurf/layout.h"
#include "content/content.h"
#include "content/content_protected.h"
#include "content/textsearch.h"
#include "css/utils.h"
#include "desktop/selection.h"
#include "desktop/print.h"
#include "desktop/scrollbar.h"
#include "desktop/textarea.h"
#include "desktop/gui_internal.h"

#include "html/box.h"
#include "html/box_inspect.h"
#include "html/box_manipulate.h"
#include "html/font.h"
#include "html/form_internal.h"
#include "html/private.h"
#include "html/canvas2d.h"
#include "html/layout.h"
#include "html/redraw_effects.h"
#include "html/transform.h"
#include "html/media_ui.h"

/* Set while html_redraw_effects_under has drawn the background colour */
static bool redraw_skip_bg_colour = false;


bool html_redraw_debug = false;

/**
 * Determine if a box has a background that needs drawing
 *
 * \param box  Box to consider
 * \return True if box has a background, false otherwise.
 */
/**
 * Whether a box's background colour is cut by a mask-image. Masks aren't
 * applied here; the mask's image was fetched as the box's background
 * (box_construct.c) and is drawn instead of the colour, which alone
 * showed as a solid square (Wikipedia's icons).
 */
static bool redraw_masked(const css_computed_style *style)
{
	lwc_string *mask = NULL;

	return style != NULL &&
			css_computed_mask_image(style, &mask) ==
			CSS_MASK_IMAGE_IMAGE && mask != NULL;
}

static bool html_redraw_box_has_background(struct box *box)
{
	if (box->background != NULL)
		return true;

	if (box->style != NULL) {
		css_color colour;
		lwc_string *image = NULL;

		css_computed_background_color(box->style, &colour);

		if (nscss_color_is_transparent(colour) == false)
			return true;

		/* a gradient is drawn in software, with no content */
		if (css_computed_background_image(box->style, &image) ==
				CSS_BACKGROUND_IMAGE_GRADIENT)
			return true;
	}

	return false;
}

/**
 * Find the background box for a box
 *
 * \param box  Box to find background box for
 * \return Pointer to background box, or NULL if there is none
 */
static struct box *html_redraw_find_bg_box(struct box *box)
{
	/* Thanks to backwards compatibility, CSS defines the following:
	 *
	 * + If the box is for the root element and it has a background,
	 *   use that (and then process the body box with no special case)
	 * + If the box is for the root element and it has no background,
	 *   then use the background (if any) from the body element as if
	 *   it were specified on the root. Then, when the box for the body
	 *   element is processed, ignore the background.
	 * + For any other box, just use its own styling.
	 */
	if (box->parent == NULL) {
		/* Root box */
		if (html_redraw_box_has_background(box))
			return box;

		/* No background on root box: consider body box, if any */
		if (box->children != NULL) {
			if (html_redraw_box_has_background(box->children))
				return box->children;
		}
	} else if (box->parent != NULL && box->parent->parent == NULL) {
		/* Body box: only render background if root has its own */
		if (html_redraw_box_has_background(box) &&
				html_redraw_box_has_background(box->parent))
			return box;
	} else {
		/* Any other box */
		if (html_redraw_box_has_background(box))
			return box;
	}

	return NULL;
}

/**
 * Redraw a short text string, complete with highlighting
 * (for selection/search)
 *
 * \param utf8_text pointer to UTF-8 text string
 * \param utf8_len  length of string, in bytes
 * \param offset    byte offset within textual representation
 * \param space     width of space that follows string (0 = no space)
 * \param fstyle    text style to use (pass text size unscaled)
 * \param x         x ordinate at which to plot text
 * \param y         y ordinate at which to plot text
 * \param clip      pointer to current clip rectangle
 * \param height    height of text string
 * \param scale     current display scale (1.0 = 100%)
 * \param excluded  exclude this text string from the selection
 * \param c         Content being redrawn.
 * \param sel       Selection context
 * \param search    Search context
 * \param ctx	    current redraw context
 * \return true iff successful and redraw should proceed
 */

static bool
text_redraw(const char *utf8_text,
	    size_t utf8_len,
	    size_t offset,
	    int space,
	    const plot_font_style_t *fstyle,
	    int x,
	    int y,
	    const struct rect *clip,
	    int height,
	    float scale,
	    bool excluded,
	    struct content *c,
	    const struct selection *sel,
	    const struct redraw_context *ctx)
{
	bool highlighted = false;
	plot_font_style_t plot_fstyle = *fstyle;
	nserror res;

	/* Need scaled text size to pass to plotters */
	plot_fstyle.size *= scale;

	/* is this box part of a selection? */
	if (!excluded && ctx->interactive == true) {
		unsigned len = utf8_len + (space ? 1 : 0);
		unsigned start_idx;
		unsigned end_idx;

		/* first try the browser window's current selection */
		if (selection_highlighted(sel,
					  offset,
					  offset + len,
					  &start_idx,
					  &end_idx)) {
			highlighted = true;
		}

		/* what about the current search operation, if any? */
		if (!highlighted &&
		    (c->textsearch.context != NULL) &&
		    content_textsearch_ishighlighted(c->textsearch.context,
						     offset,
						     offset + len,
						     &start_idx,
						     &end_idx)) {
			highlighted = true;
		}

		/* \todo make search terms visible within selected text */
		if (highlighted) {
			struct rect r;
			unsigned endtxt_idx = end_idx;
			bool clip_changed = false;
			bool text_visible = true;
			int startx, endx;
			plot_style_t pstyle_fill_hback = *plot_style_fill_white;
			plot_font_style_t fstyle_hback = plot_fstyle;

			if (end_idx > utf8_len) {
				/* adjust for trailing space, not present in
				 * utf8_text */
				assert(end_idx == utf8_len + 1);
				endtxt_idx = utf8_len;
			}

			res = guit->layout->width(fstyle,
						  utf8_text, start_idx,
						  &startx);
			if (res != NSERROR_OK) {
				startx = 0;
			}

			res = guit->layout->width(fstyle,
						  utf8_text, endtxt_idx,
						  &endx);
			if (res != NSERROR_OK) {
				endx = 0;
			}

			/* is there a trailing space that should be highlighted
			 * as well? */
			if (end_idx > utf8_len) {
					endx += space;
			}

			if (scale != 1.0) {
				startx *= scale;
				endx *= scale;
			}

			/* draw any text preceding highlighted portion */
			if ((start_idx > 0) &&
			    (ctx->plot->text(ctx,
					     &plot_fstyle,
					     x,
					     y + (int)(height * 0.75 * scale),
					     utf8_text,
					     start_idx) != NSERROR_OK))
				return false;

			pstyle_fill_hback.fill_colour = fstyle->foreground;

			/* highlighted portion */
			r.x0 = x + startx;
			r.y0 = y;
			r.x1 = x + endx;
			r.y1 = y + height * scale;
			res = ctx->plot->rectangle(ctx, &pstyle_fill_hback, &r);
			if (res != NSERROR_OK) {
				return false;
			}

			if (start_idx > 0) {
				int px0 = max(x + startx, clip->x0);
				int px1 = min(x + endx, clip->x1);

				if (px0 < px1) {
					r.x0 = px0;
					r.y0 = clip->y0;
					r.x1 = px1;
					r.y1 = clip->y1;
					res = ctx->plot->clip(ctx, &r);
					if (res != NSERROR_OK) {
						return false;
					}

					clip_changed = true;
				} else {
					text_visible = false;
				}
			}

			fstyle_hback.background =
				pstyle_fill_hback.fill_colour;
			fstyle_hback.foreground = colour_to_bw_furthest(
				pstyle_fill_hback.fill_colour);

			if (text_visible &&
			    (ctx->plot->text(ctx,
					     &fstyle_hback,
					     x,
					     y + (int)(height * 0.75 * scale),
					     utf8_text,
					     endtxt_idx) != NSERROR_OK)) {
				return false;
			}

			/* draw any text succeeding highlighted portion */
			if (endtxt_idx < utf8_len) {
				int px0 = max(x + endx, clip->x0);
				if (px0 < clip->x1) {

					r.x0 = px0;
					r.y0 = clip->y0;
					r.x1 = clip->x1;
					r.y1 = clip->y1;
					res = ctx->plot->clip(ctx, &r);
					if (res != NSERROR_OK) {
						return false;
					}

					clip_changed = true;

					res = ctx->plot->text(ctx,
							      &plot_fstyle,
							      x,
							      y + (int)(height * 0.75 * scale),
							      utf8_text,
							      utf8_len);
					if (res != NSERROR_OK) {
						return false;
					}
				}
			}

			if (clip_changed &&
			    (ctx->plot->clip(ctx, clip) != NSERROR_OK)) {
				return false;
			}
		}
	}

	if (!highlighted) {
		res = ctx->plot->text(ctx,
				      &plot_fstyle,
				      x,
				      y + (int) (height * 0.75 * scale),
				      utf8_text,
				      utf8_len);
		if (res != NSERROR_OK) {
			return false;
		}
	}
	return true;
}


/**
 * Draw a text box's text-shadows, under its text: the text again in each
 * shadow's colour, offset.  Blur is not drawn: a blurred shadow is drawn
 * fainter instead, as a sharp copy would be too strong.
 */
static bool html_redraw_text_shadow(const html_content *html,
		struct box *box, const char *text, size_t len,
		const plot_font_style_t *fstyle, int x, int y, float scale,
		const struct redraw_context *ctx)
{
	lwc_string *list = NULL;
	css_box_shadow shadows[CSS_BOX_SHADOW_MAX];
	int n, i;

	if (box->style == NULL || css_computed_text_shadow(box->style,
			&list) != CSS_BOX_SHADOW_SET)
		return true;
	n = css_box_shadows_read(list, shadows, CSS_BOX_SHADOW_MAX);

	for (i = n - 1; i >= 0; i--) {
		plot_font_style_t sf = *fstyle;
		css_color c = shadows[i].color;
		int a, ox, oy;

		if (shadows[i].current_color)
			css_computed_color(box->style, &c);
		a = (int) ((c >> 24) & 0xff);
		if (shadows[i].blur > 0)
			a = a / 2;
		if (a == 0)
			continue;
		ox = FIXTOINT(css_unit_len2device_px(box->style,
				&html->unit_len_ctx, shadows[i].x,
				shadows[i].ux)) * scale;
		oy = FIXTOINT(css_unit_len2device_px(box->style,
				&html->unit_len_ctx, shadows[i].y,
				shadows[i].uy)) * scale;
		/* blend towards the background, as plotters can't */
		sf.foreground = mix_colour(nscss_color_to_ns(c | 0xff000000),
				fstyle->background, a);
		if (ctx->plot->text(ctx, &sf, x + ox,
				y + (int) (box->height * 0.75 * scale) + oy,
				text, len) != NSERROR_OK)
			return false;
	}
	return true;
}

/*
 * <audio controls> (legacy-Windows port; html/media_ui.h).  The state of
 * the elements whose controls were drawn lately, by node.  The nodes are
 * only compared, never followed, so they are not referenced: an element
 * gone is forgotten when its slot is wanted again.
 */
#define MEDIA_UI_SLOTS 32
static struct media_ui_slot {
	const struct dom_node *node;
	unsigned long used;
	double cur, dur, vol;
	bool playing, error, muted;
	char text[32];  /* the time drawn: the knockout plotter keeps the
			 * pointer until it flushes */
} media_ui_slots[MEDIA_UI_SLOTS];
static unsigned long media_ui_clock;

void html_media_ui_set(struct dom_node *node, bool playing, double cur,
		double dur, bool error, bool muted, double vol)
{
	struct media_ui_slot *s = &media_ui_slots[0];
	int i;

	for (i = 0; i < MEDIA_UI_SLOTS; i++) {
		if (media_ui_slots[i].node == node) {
			s = &media_ui_slots[i];
			break;
		}
		if (media_ui_slots[i].used < s->used)
			s = &media_ui_slots[i];
	}
	s->node = node;
	s->used = ++media_ui_clock;
	s->playing = playing;
	s->cur = cur > 0 ? cur : 0;
	s->dur = dur > 0 ? dur : 0;     /* NaN fails the test too */
	s->error = error;
	s->muted = muted;
	s->vol = vol > 0 ? (vol < 1 ? vol : 1) : 0;
}

/*
 * <video> (legacy-Windows port; html/media_ui.h): the size and current
 * frame of each video open, by node (compared only, as above).
 * qjs_media_impl.h has at most 16 streams open.
 */
#define MEDIA_VIDEO_SLOTS 16
static struct media_video_slot {
	const struct dom_node *node;
	int w, h;
	struct bitmap *frame;
} media_video_slots[MEDIA_VIDEO_SLOTS];

static struct media_video_slot *media_video_find(const struct dom_node *node)
{
	int i;

	for (i = 0; i < MEDIA_VIDEO_SLOTS; i++)
		if (media_video_slots[i].node == node)
			return &media_video_slots[i];
	return NULL;
}

bool html_media_video_set(struct dom_node *node, int w, int h,
		struct bitmap *frame)
{
	struct media_video_slot *s = media_video_find(node);
	bool resized;

	if (s == NULL)
		s = media_video_find(NULL);
	if (s == NULL)
		return false;
	resized = s->node != node || s->w != w || s->h != h;
	s->node = node;
	s->w = w;
	s->h = h;
	s->frame = frame;
	return resized && w > 0 && h > 0;
}

void html_media_video_forget(struct dom_node *node)
{
	struct media_video_slot *s = media_video_find(node);

	if (s != NULL && node != NULL)
		memset(s, 0, sizeof *s);
}

bool html_media_video_size(const struct dom_node *node, int *w, int *h)
{
	struct media_video_slot *s = media_video_find(node);

	if (s == NULL || node == NULL || s->w <= 0 || s->h <= 0)
		return false;
	*w = s->w;
	*h = s->h;
	return true;
}

/* m:ss, or h:mm:ss from an hour */
static void media_ui_time(char *buf, double t)
{
	unsigned long s = t > 0 && t < 360000.0 ? (unsigned long)t : 0;

	if (s >= 3600)
		sprintf(buf, "%lu:%02lu:%02lu", s / 3600, s / 60 % 60, s % 60);
	else
		sprintf(buf, "%lu:%02lu", s / 60, s % 60);
}

static bool media_ui_bevel(const struct redraw_context *ctx, int x0, int y0,
		int x1, int y1, bool sunken)
{
	struct rect r;
	plot_style_t *tl = sunken ? plot_style_stroke_darkwbasec :
			plot_style_stroke_lightwbasec;
	plot_style_t *br = sunken ? plot_style_stroke_lightwbasec :
			plot_style_stroke_darkwbasec;

	r.x0 = x0; r.y0 = y0; r.x1 = x1; r.y1 = y0;
	if (ctx->plot->line(ctx, tl, &r) != NSERROR_OK)
		return false;
	r.x1 = x0; r.y1 = y1;
	if (ctx->plot->line(ctx, tl, &r) != NSERROR_OK)
		return false;
	r.x0 = x1; r.x1 = x1; r.y0 = y0;
	if (ctx->plot->line(ctx, br, &r) != NSERROR_OK)
		return false;
	r.x0 = x0; r.y0 = y1;
	return ctx->plot->line(ctx, br, &r) == NSERROR_OK;
}

/**
 * Plot the controls of an <audio controls>: a play/pause button, the
 * position bar, the time, a volume slider and a mute button
 * (html/media_ui.h has the layout).
 */
static bool html_redraw_media_ui(const struct dom_node *node, int x, int y,
		int w, int h, const css_unit_ctx *unit_len_ctx,
		const css_computed_style *style, const struct redraw_context *ctx)
{
	struct media_ui_slot st, *slot = NULL;
	plot_style_t ink = { 0 };
	plot_font_style_t fs = { 0 };
	struct rect r;
	char *text;
	int i, p[6], cy = y + h / 2, s, bx0, bx1, tx;

	if (w < 8 || h < 8)
		return true;
	for (i = 0; i < MEDIA_UI_SLOTS && slot == NULL; i++)
		if (media_ui_slots[i].node == node)
			slot = &media_ui_slots[i];
	if (slot == NULL) {
		/* not played yet: a slot for its text */
		html_media_ui_set((struct dom_node *)node, false, 0, 0, false,
				false, 1);
		for (i = 0; i < MEDIA_UI_SLOTS && slot == NULL; i++)
			if (media_ui_slots[i].node == node)
				slot = &media_ui_slots[i];
	}
	st = *slot;
	text = slot->text;

	r.x0 = x; r.y0 = y; r.x1 = x + w; r.y1 = y + h;
	if (ctx->plot->rectangle(ctx, plot_style_fill_wbasec, &r) !=
			NSERROR_OK || !media_ui_bevel(ctx, x, y, x + w - 1,
			y + h - 1, false))
		return false;

	/* the button: a triangle to play, two bars to pause */
	ink.fill_type = PLOT_OP_TYPE_SOLID;
	ink.fill_colour = st.error ? 0x808080 : 0x000000;
	s = h / 2;
	if (st.playing && !st.error) {
		r.x0 = x + (h - s) / 2;
		r.y0 = cy - s / 2;
		r.x1 = r.x0 + s / 3;
		r.y1 = r.y0 + s;
		if (ctx->plot->rectangle(ctx, &ink, &r) != NSERROR_OK)
			return false;
		r.x0 = x + (h + s) / 2 - s / 3;
		r.x1 = x + (h + s) / 2;
		if (ctx->plot->rectangle(ctx, &ink, &r) != NSERROR_OK)
			return false;
	} else {
		p[0] = x + (h - s) / 2 + s / 6;
		p[1] = cy - s / 2;
		p[2] = p[0];
		p[3] = cy + s / 2;
		p[4] = p[0] + s * 5 / 6;
		p[5] = cy;
		if (ctx->plot->polygon(ctx, &ink, p, 3) != NSERROR_OK)
			return false;
	}

	/* the bar, with the played part filled and a knob at the position */
	bx0 = x + h + MEDIA_UI_GAP;
	bx1 = x + w - 4 * h - MEDIA_UI_GAP -
			(w >= MEDIA_UI_VOLMIN * h ? 2 * h : 0);
	tx = bx0;
	if (bx1 - bx0 >= MEDIA_UI_MINBAR) {
		int pos = bx0;

		tx = bx1 + MEDIA_UI_GAP;
		if (st.dur > 0)
			pos = bx0 + (int)((bx1 - bx0) *
					(st.cur < st.dur ? st.cur / st.dur : 1.0));
		r.x0 = bx0; r.y0 = cy - 2; r.x1 = bx1; r.y1 = cy + 2;
		if (ctx->plot->rectangle(ctx, plot_style_fill_white, &r) !=
				NSERROR_OK)
			return false;
		if (pos > bx0) {
			ink.fill_colour = 0x800000;     /* navy (BGR) */
			r.x1 = pos;
			if (ctx->plot->rectangle(ctx, &ink, &r) != NSERROR_OK)
				return false;
		}
		if (!media_ui_bevel(ctx, bx0, cy - 2, bx1, cy + 2, true))
			return false;
		r.x0 = pos - 3; r.x1 = pos + 3;
		r.y0 = cy - h / 4; r.y1 = cy + h / 4;
		if (ctx->plot->rectangle(ctx, plot_style_fill_wbasec, &r) !=
				NSERROR_OK || !media_ui_bevel(ctx, r.x0, r.y0,
				r.x1, r.y1, false))
			return false;
	}

	/* the mute button: a speaker, with sound waves, or a red cross when
	 * muted (or at volume 0) */
	if (w >= 5 * h) {
		plot_style_t pen = { 0 };
		int q = s / 4, sx = x + w - h + (h - s) / 2;

		ink.fill_colour = st.error ? 0x808080 : 0x000000;
		r.x0 = sx; r.y0 = cy - q; r.x1 = sx + q + 1; r.y1 = cy + q;
		if (ctx->plot->rectangle(ctx, &ink, &r) != NSERROR_OK)
			return false;
		/* the cone, as two triangles (one quadrilateral) */
		p[0] = sx + q; p[1] = cy - q;
		p[2] = sx + 2 * q + 1; p[3] = cy - 2 * q;
		p[4] = sx + 2 * q + 1; p[5] = cy + 2 * q;
		if (ctx->plot->polygon(ctx, &ink, p, 3) != NSERROR_OK)
			return false;
		p[2] = sx + 2 * q + 1; p[3] = cy + 2 * q;
		p[4] = sx + q; p[5] = cy + q;
		if (ctx->plot->polygon(ctx, &ink, p, 3) != NSERROR_OK)
			return false;
		pen.stroke_type = PLOT_OP_TYPE_SOLID;
		if (st.muted) {
			pen.stroke_width = plot_style_int_to_fixed(2);
			pen.stroke_colour = 0x0000c0;   /* red (BGR) */
			r.x0 = sx + 2 * q + 3; r.y0 = cy - q;
			r.x1 = sx + 4 * q + 1; r.y1 = cy + q;
			if (ctx->plot->line(ctx, &pen, &r) != NSERROR_OK)
				return false;
			r.y0 = cy + q; r.y1 = cy - q;
		} else {
			pen.stroke_width = plot_style_int_to_fixed(1);
			pen.stroke_colour = ink.fill_colour;
			r.x0 = r.x1 = sx + 2 * q + 3;
			r.y0 = cy - q / 2; r.y1 = cy + q / 2;
			if (ctx->plot->line(ctx, &pen, &r) != NSERROR_OK)
				return false;
			r.x0 = r.x1 = sx + 3 * q + 3;
			r.y0 = cy - q; r.y1 = cy + q;
		}
		if (ctx->plot->line(ctx, &pen, &r) != NSERROR_OK)
			return false;
	}

	/* the volume slider, left of the mute button when there is room */
	if (w >= MEDIA_UI_VOLMIN * h) {
		int vx0 = x + w - 3 * h, vx1 = x + w - h - MEDIA_UI_GAP;
		int pos = vx0 + (int)((vx1 - vx0) * st.vol);

		r.x0 = vx0; r.y0 = cy - 2; r.x1 = vx1; r.y1 = cy + 2;
		if (ctx->plot->rectangle(ctx, plot_style_fill_white, &r) !=
				NSERROR_OK)
			return false;
		if (pos > vx0) {
			/* navy, or grey while muted */
			ink.fill_colour = st.error || st.muted ? 0x808080 :
					0x800000;
			r.x1 = pos;
			if (ctx->plot->rectangle(ctx, &ink, &r) != NSERROR_OK)
				return false;
		}
		if (!media_ui_bevel(ctx, vx0, cy - 2, vx1, cy + 2, true))
			return false;
		r.x0 = pos - 2; r.x1 = pos + 2;
		r.y0 = cy - h / 5; r.y1 = cy + h / 5;
		if (ctx->plot->rectangle(ctx, plot_style_fill_wbasec, &r) !=
				NSERROR_OK || !media_ui_bevel(ctx, r.x0, r.y0,
				r.x1, r.y1, false))
			return false;
	}

	/* the time */
	media_ui_time(text, st.cur);
	strcat(text, " / ");
	media_ui_time(text + strlen(text), st.dur);
	font_plot_style_from_css(unit_len_ctx, style, &fs);
	fs.families = NULL;
	fs.family = PLOT_FONT_FAMILY_SANS_SERIF;
	fs.size = (h >= 24 ? 8 : 7) * PLOT_STYLE_SCALE;
	fs.weight = 400;
	fs.flags = FONTF_NONE;
	fs.background = WIDGET_BASEC;
	fs.foreground = st.error ? 0x808080 : 0x000000;
	return ctx->plot->text(ctx, &fs, tx, cy + h / 8 + 1, text,
			strlen(text)) == NSERROR_OK;
}

/**
 * Plot a checkbox.
 *
 * \param  x	     left coordinate
 * \param  y	     top coordinate
 * \param  width     dimensions of checkbox
 * \param  height    dimensions of checkbox
 * \param  selected  the checkbox is selected
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */

static bool html_redraw_checkbox(int x, int y, int width, int height,
		bool selected, const struct redraw_context *ctx)
{
	double z;
	nserror res;
	struct rect rect;

	z = width * 0.15;
	if (z == 0) {
		z = 1;
	}

	rect.x0 = x;
	rect.y0 = y ;
	rect.x1 = x + width;
	rect.y1 = y + height;
	res = ctx->plot->rectangle(ctx, plot_style_fill_wbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	/* dark line across top */
	rect.y1 = y;
	res = ctx->plot->line(ctx, plot_style_stroke_darkwbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	/* dark line across left */
	rect.x1 = x;
	rect.y1 = y + height;
	res = ctx->plot->line(ctx, plot_style_stroke_darkwbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	/* light line across right */
	rect.x0 = x + width;
	rect.x1 = x + width;
	res = ctx->plot->line(ctx, plot_style_stroke_lightwbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	/* light line across bottom */
	rect.x0 = x;
	rect.y0 = y + height;
	res = ctx->plot->line(ctx, plot_style_stroke_lightwbasec, &rect);
	if (res != NSERROR_OK) {
		return false;
	}

	if (selected) {
		if (width < 12 || height < 12) {
			/* render a solid box instead of a tick */
			rect.x0 = x + z + z;
			rect.y0 = y + z + z;
			rect.x1 = x + width - z;
			rect.y1 = y + height - z;
			res = ctx->plot->rectangle(ctx, plot_style_fill_wblobc, &rect);
			if (res != NSERROR_OK) {
				return false;
			}
		} else {
			/* render a tick, as it'll fit comfortably */
			rect.x0 = x + width - z;
			rect.y0 = y + z;
			rect.x1 = x + (z * 3);
			rect.y1 = y + height - z;
			res = ctx->plot->line(ctx, plot_style_stroke_wblobc, &rect);
			if (res != NSERROR_OK) {
				return false;
			}

			rect.x0 = x + (z * 3);
			rect.y0 = y + height - z;
			rect.x1 = x + z + z;
			rect.y1 = y + (height / 2);
			res = ctx->plot->line(ctx, plot_style_stroke_wblobc, &rect);
			if (res != NSERROR_OK) {
				return false;
			}
		}
	}
	return true;
}


/**
 * Plot a radio icon.
 *
 * \param  x	     left coordinate
 * \param  y	     top coordinate
 * \param  width     dimensions of radio icon
 * \param  height    dimensions of radio icon
 * \param  selected  the radio icon is selected
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */
static bool html_redraw_radio(int x, int y, int width, int height,
		bool selected, const struct redraw_context *ctx)
{
	nserror res;

	/* plot background of radio button */
	res = ctx->plot->disc(ctx,
			      plot_style_fill_wbasec,
			      x + width * 0.5,
			      y + height * 0.5,
			      width * 0.5 - 1);
	if (res != NSERROR_OK) {
		return false;
	}

	/* plot dark arc */
	res = ctx->plot->arc(ctx,
			     plot_style_fill_darkwbasec,
			     x + width * 0.5,
			     y + height * 0.5,
			     width * 0.5 - 1,
			     45,
			     225);
	if (res != NSERROR_OK) {
		return false;
	}

	/* plot light arc */
	res = ctx->plot->arc(ctx,
			     plot_style_fill_lightwbasec,
			     x + width * 0.5,
			     y + height * 0.5,
			     width * 0.5 - 1,
			     225,
			     45);
	if (res != NSERROR_OK) {
		return false;
	}

	if (selected) {
		/* plot selection blob */
		res = ctx->plot->disc(ctx,
				      plot_style_fill_wblobc,
				      x + width * 0.5,
				      y + height * 0.5,
				      width * 0.3 - 1);
		if (res != NSERROR_OK) {
			return false;
		}
	}

	return true;
}


/**
 * Plot a file upload input.
 *
 * \param  x	     left coordinate
 * \param  y	     top coordinate
 * \param  width     dimensions of input
 * \param  height    dimensions of input
 * \param  box	     box of input
 * \param  scale     scale for redraw
 * \param  background_colour  current background colour
 * \param  unit_len_ctx   Length conversion context
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */

static bool html_redraw_file(int x, int y, int width, int height,
		struct box *box, float scale, colour background_colour,
		const css_unit_ctx *unit_len_ctx,
		const struct redraw_context *ctx)
{
	int text_width;
	const char *text;
	size_t length;
	plot_font_style_t fstyle;
	nserror res;

	font_plot_style_from_css(unit_len_ctx, box->style, &fstyle);
	fstyle.background = background_colour;

	if (box->gadget->value) {
		text = box->gadget->value;
	} else {
		text = messages_get("Form_Drop");
	}
	length = strlen(text);

	res = guit->layout->width(&fstyle, text, length, &text_width);
	if (res != NSERROR_OK) {
		return false;
	}
	text_width *= scale;
	if (width < text_width + 8) {
		x = x + width - text_width - 4;
	} else {
		x = x + 4;
	}

	res = ctx->plot->text(ctx, &fstyle, x, y + height * 0.75, text, length);
	if (res != NSERROR_OK) {
		return false;
	}
	return true;
}


/**
 * Plot background images.
 *
 * The reason for the presence of \a background is the backwards compatibility
 * mess that is backgrounds on &lt;body&gt;. The background will be drawn relative
 * to \a box, using the background information contained within \a background.
 *
 * \param  x	  coordinate of box
 * \param  y	  coordinate of box
 * \param  box	  box to draw background image of
 * \param  scale  scale for redraw
 * \param  clip   current clip rectangle
 * \param  background_colour  current background colour
 * \param  background  box containing background details (usually \a box)
 * \param  unit_len_ctx  Length conversion context
 * \param  ctx      current redraw context
 * \return true if successful, false otherwise
 */

/**
 * Work out the size a background image is drawn at.
 *
 * \param ctx       unit context
 * \param style     style of the box
 * \param image     the background image
 * \param area_w    width of the background positioning area
 * \param area_h    height of the background positioning area
 * \param out_w     updated to the width
 * \param out_h     updated to the height
 */
static void html_redraw_background_size(const css_unit_ctx *ctx,
		const css_computed_style *style, struct hlcache_handle *image,
		int area_w, int area_h, int *out_w, int *out_h)
{
	int image_w = content_get_width(image);
	int image_h = content_get_height(image);
	css_fixed a = 0, b = 0;
	css_unit au = CSS_UNIT_PX, bu = CSS_UNIT_PX;
	uint8_t type = css_computed_background_size(style, &a, &au, &b, &bu);

	*out_w = image_w;
	*out_h = image_h;

	if (image_w <= 0 || image_h <= 0)
		return;

	if (type == CSS_BACKGROUND_SIZE_COVER ||
			type == CSS_BACKGROUND_SIZE_CONTAIN) {
		long across = (long)area_w * image_h;
		long down = (long)area_h * image_w;
		bool use_width = (type == CSS_BACKGROUND_SIZE_COVER) ?
				(across >= down) : (across <= down);

		if (use_width) {
			*out_w = area_w;
			*out_h = (int)(((long)area_w * image_h) / image_w);
		} else {
			*out_h = area_h;
			*out_w = (int)(((long)area_h * image_w) / image_h);
		}
	} else if (type == CSS_BACKGROUND_SIZE_SET) {
		int w = -1, h = -1;

		if (a >= 0) {
			w = (au == CSS_UNIT_PCT) ?
					FPCT_OF_INT_TOINT(a, area_w) :
					FIXTOINT(css_unit_len2device_px(style,
					ctx, a, au));
		}
		if (b >= 0) {
			h = (bu == CSS_UNIT_PCT) ?
					FPCT_OF_INT_TOINT(b, area_h) :
					FIXTOINT(css_unit_len2device_px(style,
					ctx, b, bu));
		}

		if (w < 0 && h >= 0)
			w = (int)(((long)h * image_w) / image_h);
		else if (h < 0 && w >= 0)
			h = (int)(((long)w * image_h) / image_w);

		if (w >= 0) {
			*out_w = w;
			*out_h = h;
		}
	}

	if (*out_w < 1)
		*out_w = 1;
	if (*out_h < 1)
		*out_h = 1;
}

static bool html_redraw_background(int x, int y, struct box *box, float scale,
		const struct rect *clip, colour *background_colour,
		struct box *background,
		const css_unit_ctx *unit_len_ctx,
		const struct redraw_context *ctx)
{
	nserror res;
	bool repeat_x = false;
	bool repeat_y = false;
	bool plot_colour = true;
	bool plot_content;
	bool clip_to_children = false;
	struct box *clip_box = box;
	int ox = x, oy = y;
	int width, height;
	int bg_w = 0, bg_h = 0;
	css_fixed hpos = 0, vpos = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	struct box *parent;
	struct rect r = *clip;
	css_color bgcol;
	plot_style_t pstyle_fill_bg = { 0 };
		pstyle_fill_bg.fill_type = PLOT_OP_TYPE_SOLID;
		pstyle_fill_bg.fill_colour = *background_colour;

	

	if (ctx->background_images == false)
		return true;

	plot_content = (background->background != NULL);

	if (plot_content) {
		if (!box->parent) {
			/* Root element, special case:
			 * background origin calc. is based on margin box */
			x -= box->margin[LEFT] * scale;
			y -= box->margin[TOP] * scale;
			width = box->margin[LEFT] + box->padding[LEFT] +
					box->width + box->padding[RIGHT] +
					box->margin[RIGHT];
			height = box->margin[TOP] + box->padding[TOP] +
					box->height + box->padding[BOTTOM] +
					box->margin[BOTTOM];
		} else {
			width = box->padding[LEFT] + box->width +
					box->padding[RIGHT];
			height = box->padding[TOP] + box->height +
					box->padding[BOTTOM];
			/* background-origin: x, y is the padding edge */
			switch (css_computed_background_origin(
					background->style)) {
			case CSS_BACKGROUND_ORIGIN_BORDER_BOX:
				x -= box->border[LEFT].width * scale;
				y -= box->border[TOP].width * scale;
				width += box->border[LEFT].width +
						box->border[RIGHT].width;
				height += box->border[TOP].width +
						box->border[BOTTOM].width;
				break;
			case CSS_BACKGROUND_ORIGIN_CONTENT_BOX:
				x += box->padding[LEFT] * scale;
				y += box->padding[TOP] * scale;
				width = box->width;
				height = box->height;
				break;
			default:
				break;
			}
		}
		/* handle background-repeat */
		switch (css_computed_background_repeat(background->style)) {
		case CSS_BACKGROUND_REPEAT_REPEAT:
			repeat_x = repeat_y = true;
			/* optimisation: only plot the colour if
			 * bitmap is not opaque */
			plot_colour = !content_get_opaque(background->background);
			break;

		case CSS_BACKGROUND_REPEAT_REPEAT_X:
			repeat_x = true;
			break;

		case CSS_BACKGROUND_REPEAT_REPEAT_Y:
			repeat_y = true;
			break;

		case CSS_BACKGROUND_REPEAT_NO_REPEAT:
			break;

		default:
			break;
		}

		html_redraw_background_size(unit_len_ctx, background->style,
				background->background, width, height,
				&bg_w, &bg_h);

		/* handle background-position */
		css_computed_background_position(background->style,
				&hpos, &hunit, &vpos, &vunit);
		if (hunit == CSS_UNIT_PCT) {
			x += (width - bg_w) *
				scale * FIXTOFLT(hpos) / 100.;
		} else {
			x += (int) (FIXTOFLT(css_unit_len2device_px(
					background->style, unit_len_ctx,
					hpos, hunit)) * scale);
		}

		if (vunit == CSS_UNIT_PCT) {
			y += (height - bg_h) *
				scale * FIXTOFLT(vpos) / 100.;
		} else {
			y += (int) (FIXTOFLT(css_unit_len2device_px(
					background->style, unit_len_ctx,
					vpos, vunit)) * scale);
		}
	}

	/* special case for table rows as their background needs
	 * to be clipped to all the cells */
	if (box->type == BOX_TABLE_ROW) {
		css_fixed h = 0, v = 0;
		css_unit hu = CSS_UNIT_PX, vu = CSS_UNIT_PX;

		for (parent = box->parent;
			((parent) && (parent->type != BOX_TABLE));
				parent = parent->parent);
		assert(parent && (parent->style));

		css_computed_border_spacing(parent->style, &h, &hu, &v, &vu);

		clip_to_children = (h > 0) || (v > 0);

		if (clip_to_children)
			clip_box = box->children;
	}

	for (; clip_box; clip_box = clip_box->next) {
		/* clip to child boxes if needed */
		if (clip_to_children) {
			assert(clip_box->type == BOX_TABLE_CELL);

			/* update clip.* to the child cell */
			r.x0 = ox + (clip_box->x * scale);
			r.y0 = oy + (clip_box->y * scale);
			r.x1 = r.x0 + (clip_box->padding[LEFT] +
					clip_box->width +
					clip_box->padding[RIGHT]) * scale;
			r.y1 = r.y0 + (clip_box->padding[TOP] +
					clip_box->height +
					clip_box->padding[BOTTOM]) * scale;

			if (r.x0 < clip->x0) r.x0 = clip->x0;
			if (r.y0 < clip->y0) r.y0 = clip->y0;
			if (r.x1 > clip->x1) r.x1 = clip->x1;
			if (r.y1 > clip->y1) r.y1 = clip->y1;

			css_computed_background_color(clip_box->style, &bgcol);

			/* <td> attributes override <tr> */
			/* if the background content is opaque there
			 * is no need to plot underneath it.
			 */
			if ((r.x0 >= r.x1) ||
			    (r.y0 >= r.y1) ||
			    (nscss_color_is_transparent(bgcol) == false) ||
			    ((clip_box->background != NULL) &&
			     content_get_opaque(clip_box->background)))
				continue;
		}

		/* plot the background colour */
		css_computed_background_color(background->style, &bgcol);

		if (nscss_color_is_transparent(bgcol) == false &&
				!redraw_masked(background->style)) {
			*background_colour = nscss_color_to_ns(bgcol);
			pstyle_fill_bg.fill_colour = *background_colour;
			if (plot_colour && !redraw_skip_bg_colour) {
				res = ctx->plot->rectangle(ctx, &pstyle_fill_bg, &r);
				if (res != NSERROR_OK) {
					return false;
				}
			}
		}
		/* and plot the image */
		if (plot_content) {
			width = bg_w;
			height = bg_h;

			/* ensure clip area only as large as required */
			if (!repeat_x) {
				if (r.x0 < x)
					r.x0 = x;
				if (r.x1 > x + width * scale)
					r.x1 = x + width * scale;
			}
			if (!repeat_y) {
				if (r.y0 < y)
					r.y0 = y;
				if (r.y1 > y + height * scale)
					r.y1 = y + height * scale;
			}
			/* valid clipping rectangles only */
			if ((r.x0 < r.x1) && (r.y0 < r.y1)) {
				struct content_redraw_data bg_data;

				res = ctx->plot->clip(ctx, &r);
				if (res != NSERROR_OK) {
					return false;
				}

				bg_data.x = x;
				bg_data.y = y;
				bg_data.width = ceilf(width * scale);
				bg_data.height = ceilf(height * scale);
				bg_data.background_colour = *background_colour;
				bg_data.scale = scale;
				bg_data.repeat_x = repeat_x;
				bg_data.repeat_y = repeat_y;

				/* We just continue if redraw fails */
				content_redraw(background->background,
						&bg_data, &r, ctx);
			}
		}

		/* only <tr> rows being clipped to child boxes loop */
		if (!clip_to_children)
			return true;
	}
	return true;
}


/**
 * Plot an inline's background and/or background image.
 *
 * \param  x	  coordinate of box
 * \param  y	  coordinate of box
 * \param  box	  BOX_INLINE which created the background
 * \param  scale  scale for redraw
 * \param  clip	  coordinates of clip rectangle
 * \param  b	  coordinates of border edge rectangle
 * \param  first  true if this is the first rectangle associated with the inline
 * \param  last   true if this is the last rectangle associated with the inline
 * \param  background_colour  updated to current background colour if plotted
 * \param  unit_len_ctx  Length conversion context
 * \param  ctx      current redraw context
 * \return true if successful, false otherwise
 */

static bool html_redraw_inline_background(int x, int y, struct box *box,
		float scale, const struct rect *clip, struct rect b,
		bool first, bool last, colour *background_colour,
		const css_unit_ctx *unit_len_ctx,
		const struct redraw_context *ctx)
{
	nserror res;
	struct rect r = *clip;
	bool repeat_x = false;
	bool repeat_y = false;
	bool plot_colour = true;
	bool plot_content;
	css_fixed hpos = 0, vpos = 0;
	css_unit hunit = CSS_UNIT_PX, vunit = CSS_UNIT_PX;
	css_color bgcol;
	plot_style_t pstyle_fill_bg = { 0 };
		pstyle_fill_bg.fill_type = PLOT_OP_TYPE_SOLID;
		pstyle_fill_bg.fill_colour = *background_colour;

	

	plot_content = (box->background != NULL);

	if (html_redraw_printing && nsoption_bool(remove_backgrounds))
		return true;

	if (plot_content) {
		/* handle background-repeat */
		switch (css_computed_background_repeat(box->style)) {
		case CSS_BACKGROUND_REPEAT_REPEAT:
			repeat_x = repeat_y = true;
			/* optimisation: only plot the colour if
			 * bitmap is not opaque
			 */
			plot_colour = !content_get_opaque(box->background);
			break;

		case CSS_BACKGROUND_REPEAT_REPEAT_X:
			repeat_x = true;
			break;

		case CSS_BACKGROUND_REPEAT_REPEAT_Y:
			repeat_y = true;
			break;

		case CSS_BACKGROUND_REPEAT_NO_REPEAT:
			break;

		default:
			break;
		}

		/* handle background-position */
		css_computed_background_position(box->style,
				&hpos, &hunit, &vpos, &vunit);
		if (hunit == CSS_UNIT_PCT) {
			x += (b.x1 - b.x0 -
					content_get_width(box->background) *
					scale) * FIXTOFLT(hpos) / 100.;

			if (!repeat_x && ((hpos < 2 && !first) ||
					(hpos > 98 && !last))){
				plot_content = false;
			}
		} else {
			x += (int) (FIXTOFLT(css_unit_len2device_px(
					box->style, unit_len_ctx,
					hpos, hunit)) * scale);
		}

		if (vunit == CSS_UNIT_PCT) {
			y += (b.y1 - b.y0 -
					content_get_height(box->background) *
					scale) * FIXTOFLT(vpos) / 100.;
		} else {
			y += (int) (FIXTOFLT(css_unit_len2device_px(
					box->style, unit_len_ctx,
					vpos, vunit)) * scale);
		}
	}

	/* plot the background colour */
	css_computed_background_color(box->style, &bgcol);

	if (nscss_color_is_transparent(bgcol) == false &&
			!redraw_masked(box->style)) {
		*background_colour = nscss_color_to_ns(bgcol);
		pstyle_fill_bg.fill_colour = *background_colour;

		if (plot_colour) {
			res = ctx->plot->rectangle(ctx, &pstyle_fill_bg, &r);
			if (res != NSERROR_OK) {
				return false;
			}
		}
	}
	/* and plot the image */
	if (plot_content) {
		int width = content_get_width(box->background);
		int height = content_get_height(box->background);

		if (!repeat_x) {
			if (r.x0 < x)
				r.x0 = x;
			if (r.x1 > x + width * scale)
				r.x1 = x + width * scale;
		}
		if (!repeat_y) {
			if (r.y0 < y)
				r.y0 = y;
			if (r.y1 > y + height * scale)
				r.y1 = y + height * scale;
		}
		/* valid clipping rectangles only */
		if ((r.x0 < r.x1) && (r.y0 < r.y1)) {
			struct content_redraw_data bg_data;

			res = ctx->plot->clip(ctx, &r);
			if (res != NSERROR_OK) {
				return false;
			}

			bg_data.x = x;
			bg_data.y = y;
			bg_data.width = ceilf(width * scale);
			bg_data.height = ceilf(height * scale);
			bg_data.background_colour = *background_colour;
			bg_data.scale = scale;
			bg_data.repeat_x = repeat_x;
			bg_data.repeat_y = repeat_y;

			/* We just continue if redraw fails */
			content_redraw(box->background, &bg_data, &r, ctx);
		}
	}

	return true;
}


/**
 * How a box's text decoration is drawn (legacy-Windows port:
 * text-decoration-color, -style, -thickness and text-underline-offset).
 */
struct html_decor {
	colour col;		/**< line colour */
	uint8_t style;		/**< css_text_decoration_style_e */
	int thick;		/**< line thickness, device px, at least 1 */
	bool offset_set;	/**< text-underline-offset was given */
	int offset;		/**< ... in device px, from the baseline */
};

/**
 * Plot one decoration line from x0 to x1 at y (its top edge).
 */
static bool
html_redraw_decor_line(int x0, int x1, int y, const struct html_decor *d,
		const struct redraw_context *ctx)
{
	plot_style_t ps = { 0 };
	struct rect rect;
	int t = d->thick;

	if (x1 <= x0)
		return true;
	ps.stroke_colour = d->col;
	ps.fill_colour = d->col;

	switch (d->style) {
	case CSS_TEXT_DECORATION_STYLE_DOTTED:
	case CSS_TEXT_DECORATION_STYLE_DASHED:
		ps.stroke_type = (d->style == CSS_TEXT_DECORATION_STYLE_DOTTED) ?
				PLOT_OP_TYPE_DOT : PLOT_OP_TYPE_DASH;
		ps.stroke_width = plot_style_int_to_fixed(t);
		rect.x0 = x0;
		rect.x1 = x1;
		rect.y0 = rect.y1 = y + t / 2;
		return ctx->plot->line(ctx, &ps, &rect) == NSERROR_OK;
	case CSS_TEXT_DECORATION_STYLE_WAVY: {
		/* a zigzag: one segment per 2 * thickness + 2 pixels */
		int step = 2 * t + 2, amp = t + 1, x, up = 1;

		ps.stroke_type = PLOT_OP_TYPE_SOLID;
		ps.stroke_width = plot_style_int_to_fixed(t);
		for (x = x0; x < x1; x += step, up = !up) {
			rect.x0 = x;
			rect.x1 = (x + step < x1) ? x + step : x1;
			rect.y0 = up ? y + amp : y;
			rect.y1 = up ? y : y + amp;
			if (ctx->plot->line(ctx, &ps, &rect) != NSERROR_OK)
				return false;
		}
		return true;
	}
	case CSS_TEXT_DECORATION_STYLE_DOUBLE:
		ps.fill_type = PLOT_OP_TYPE_SOLID;
		rect.x0 = x0;
		rect.x1 = x1;
		rect.y0 = y;
		rect.y1 = y + t;
		if (ctx->plot->rectangle(ctx, &ps, &rect) != NSERROR_OK)
			return false;
		rect.y0 = y + 2 * t;
		rect.y1 = y + 3 * t;
		return ctx->plot->rectangle(ctx, &ps, &rect) == NSERROR_OK;
	default:
		if (t <= 1) {
			/* one pixel: the line every plotter draws alike */
			ps.stroke_type = PLOT_OP_TYPE_SOLID;
			rect.x0 = x0;
			rect.x1 = x1;
			rect.y0 = rect.y1 = y;
			return ctx->plot->line(ctx, &ps, &rect) == NSERROR_OK;
		}
		ps.fill_type = PLOT_OP_TYPE_SOLID;
		rect.x0 = x0;
		rect.x1 = x1;
		rect.y0 = y;
		rect.y1 = y + t;
		return ctx->plot->rectangle(ctx, &ps, &rect) == NSERROR_OK;
	}
}

/**
 * Where a decoration line goes in a text box (device px, from its top).
 */
static int
html_redraw_decor_y(const struct box *c, float ratio, bool underline,
		const struct html_decor *d, float scale)
{
	if (underline && d->offset_set) {
		/* from the baseline, taken as 80% of the line box; kept
		 * inside the box, as the line box clips what is outside */
		int y = (int) (c->height * 0.8 * scale) + d->offset;
		int max = (int) (c->height * scale) - d->thick;

		if (y > max)
			y = max;
		if (y < 0)
			y = 0;
		return y;
	}
	return (int) (c->height * ratio * scale);
}


/**
 * Plot text decoration for an inline box.
 *
 * \param  box     box to plot decorations for, of type BOX_INLINE
 * \param  x       x coordinate of parent of box
 * \param  y       y coordinate of parent of box
 * \param  scale   scale for redraw
 * \param  d       how to draw the lines
 * \param  ratio   position of line as a ratio of line height
 * \param  underline  this is the underline
 * \param  ctx	   current redraw context
 * \return true if successful, false otherwise
 */

static bool
html_redraw_text_decoration_inline(struct box *box,
				   int x, int y,
				   float scale,
				   const struct html_decor *d,
				   float ratio, bool underline,
				   const struct redraw_context *ctx)
{
	struct box *c;

	for (c = box->next;
	     c && c != box->inline_end;
	     c = c->next) {
		if (c->type != BOX_TEXT) {
			continue;
		}
		if (!html_redraw_decor_line((int) ((x + c->x) * scale),
				(int) ((x + c->x + c->width) * scale),
				(int) ((y + c->y) * scale) +
				html_redraw_decor_y(c, ratio, underline, d,
						scale), d, ctx))
			return false;
	}
	return true;
}


/**
 * Plot text decoration for an non-inline box.
 *
 * \param  box     box to plot decorations for, of type other than BOX_INLINE
 * \param  x       x coordinate of box
 * \param  y       y coordinate of box
 * \param  scale   scale for redraw
 * \param  d       how to draw the lines
 * \param  ratio   position of line as a ratio of line height
 * \param  underline  this is the underline
 * \param  ctx	   current redraw context
 * \return true if successful, false otherwise
 */

static bool
html_redraw_text_decoration_block(struct box *box,
				  int x, int y,
				  float scale,
				  const struct html_decor *d,
				  float ratio, bool underline,
				  const struct redraw_context *ctx)
{
	struct box *c;

	/* draw through text descendants */
	for (c = box->children; c; c = c->next) {
		if (c->type == BOX_TEXT) {
			if (!html_redraw_decor_line((int) ((x + c->x) * scale),
					(int) ((x + c->x + c->width) * scale),
					(int) ((y + c->y) * scale) +
					html_redraw_decor_y(c, ratio,
						underline, d, scale), d, ctx))
				return false;
		} else if ((c->type == BOX_INLINE_CONTAINER) || (c->type == BOX_BLOCK)) {
			if (!html_redraw_text_decoration_block(c,
					x + c->x, y + c->y,
					scale, d, ratio, underline, ctx))
				return false;
		}
	}
	return true;
}


/**
 * Plot text decoration for a box.
 *
 * \param  box       box to plot decorations for
 * \param  x_parent  x coordinate of parent of box
 * \param  y_parent  y coordinate of parent of box
 * \param  scale     scale for redraw
 * \param  background_colour  current background colour
 * \param  html      the content, for unit conversion
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */

static bool html_redraw_text_decoration(struct box *box,
		int x_parent, int y_parent, float scale,
		colour background_colour, const html_content *html,
		const struct redraw_context *ctx)
{
	static const enum css_text_decoration_e decoration[] = {
		CSS_TEXT_DECORATION_UNDERLINE, CSS_TEXT_DECORATION_OVERLINE,
		CSS_TEXT_DECORATION_LINE_THROUGH };
	static const float line_ratio[] = { 0.9, 0.1, 0.5 };
	struct html_decor d;
	unsigned int i;
	css_color col;
	css_fixed len = 0;
	css_unit unit = CSS_UNIT_PX;

	if (css_computed_text_decoration_color(box->style, &col) !=
			CSS_TEXT_DECORATION_COLOR_COLOR)
		css_computed_color(box->style, &col);
	d.col = nscss_color_to_ns(col);

	/* antialias colour for under/overline */
	if (html_redraw_printing == false)
		d.col = blend_colour(background_colour, d.col);

	d.style = css_computed_text_decoration_style(box->style);
	d.thick = 1;
	if (css_computed_text_decoration_thickness(box->style, &len, &unit) ==
			CSS_TEXT_DECORATION_THICKNESS_SET) {
		if (unit == CSS_UNIT_PCT) {
			/* of the font size */
			css_fixed fs = 0;
			css_unit fu = CSS_UNIT_PX;
			css_computed_font_size(box->style, &fs, &fu);
			len = FMUL(FDIV(len, INTTOFIX(100)), fs);
			unit = fu;
		}
		d.thick = (int) (FIXTOINT(css_unit_len2device_px(box->style,
				&html->unit_len_ctx, len, unit)) * scale);
	}
	if (d.thick < 1)
		d.thick = 1;
	d.offset_set = false;
	d.offset = 0;
	if (css_computed_text_underline_offset(box->style, &len, &unit) ==
			CSS_TEXT_UNDERLINE_OFFSET_SET) {
		if (unit == CSS_UNIT_PCT) {
			css_fixed fs = 0;
			css_unit fu = CSS_UNIT_PX;
			css_computed_font_size(box->style, &fs, &fu);
			len = FMUL(FDIV(len, INTTOFIX(100)), fs);
			unit = fu;
		}
		d.offset_set = true;
		d.offset = (int) (FIXTOINT(css_unit_len2device_px(box->style,
				&html->unit_len_ctx, len, unit)) * scale);
	}

	if (box->type == BOX_INLINE) {
		if (!box->inline_end)
			return true;
		for (i = 0; i != NOF_ELEMENTS(decoration); i++)
			if (css_computed_text_decoration(box->style) &
					decoration[i])
				if (!html_redraw_text_decoration_inline(box,
						x_parent, y_parent, scale,
						&d, line_ratio[i], i == 0,
						ctx))
					return false;
	} else {
		for (i = 0; i != NOF_ELEMENTS(decoration); i++)
			if (css_computed_text_decoration(box->style) &
					decoration[i])
				if (!html_redraw_text_decoration_block(box,
						x_parent + box->x,
						y_parent + box->y,
						scale,
						&d, line_ratio[i], i == 0,
						ctx))
					return false;
	}

	return true;
}


/**
 * Redraw the text content of a box, possibly partially highlighted
 * because the text has been selected, or matches a search operation.
 *
 * \param html The html content to redraw text within.
 * \param  box      box with text content
 * \param  x        x co-ord of box
 * \param  y        y co-ord of box
 * \param  clip     current clip rectangle
 * \param  scale    current scale setting (1.0 = 100%)
 * \param  current_background_color
 * \param  ctx	    current redraw context
 * \return true iff successful and redraw should proceed
 */

static bool html_redraw_text_box(const html_content *html, struct box *box,
		int x, int y, const struct rect *clip, float scale,
		colour current_background_color,
		const struct redraw_context *ctx)
{
	bool excluded = (box->object != NULL);
	plot_font_style_t fstyle;

	font_plot_style_from_css(&html->unit_len_ctx, box->style, &fstyle);
	fstyle.background = current_background_color;

	/* legacy-Windows port: a translucent colour (rgba(0,0,0,.6) text is
	 * everywhere) is blended towards the background, as plotters draw
	 * text opaque; it used to be drawn at full strength */
	{
		css_color c;
		int a;

		css_computed_color(box->style, &c);
		a = (int) ((c >> 24) & 0xff);
		/* not for background-clip: text (gradient text has a
		 * transparent colour, and that background isn't drawn
		 * here): keep the text readable */
		if (a < 255 && css_computed_background_clip(box->style) !=
				CSS_BACKGROUND_CLIP_TEXT)
			fstyle.foreground = mix_colour(
					nscss_color_to_ns(c | 0xff000000),
					fstyle.background, a);
	}

	/* text-overflow: draw what fits, then the marker */
	if (box->parent != NULL && box->width > 0) {
		const struct box *block = box->parent;
		int rel_x = box->x;

		while (block != NULL && block->parent != NULL &&
				(block->type == BOX_INLINE ||
				block->type == BOX_INLINE_CONTAINER)) {
			if (block->type == BOX_INLINE_CONTAINER)
				rel_x += block->x;
			block = block->parent;
		}

		if (block != NULL && ((box->flags & CLAMP_END) ||
				(block->style != NULL &&
				css_computed_text_overflow(block->style) ==
						CSS_TEXT_OVERFLOW_ELLIPSIS &&
				css_computed_overflow_x(block->style) !=
						CSS_OVERFLOW_VISIBLE &&
				rel_x + box->width > block->width))) {
			static const char marker[] = "...";
			int marker_w = 0;
			int room;
			size_t fit = 0;
			int fit_x = 0;
			char *text;
			bool ok;

			guit->layout->width(&fstyle, marker, 3, &marker_w);
			room = block->width - rel_x - marker_w;
			if (room <= 0)
				return true;

			if (box->width <= room) {
				/* line-clamp: all of it, then the marker */
				fit = box->length;
			} else {
				guit->layout->position(&fstyle, box->text,
						box->length, room, &fit, &fit_x);
			}

			text = malloc(fit + 3);
			if (text == NULL)
				return false;
			memcpy(text, box->text, fit);
			memcpy(text + fit, marker, 3);

			ok = text_redraw(text, fit + 3, box->byte_offset,
					0, &fstyle, x, y, clip, box->height,
					scale, excluded, (struct content *)html,
					html->sel, ctx);
			/* knockout keeps the pointer until it flushes */
			html_redraw_effects_keep_mem(text);
			return ok;
		}
	}

	if (!html_redraw_text_shadow(html, box, box->text, box->length,
			&fstyle, x, y, scale, ctx))
		return false;

	if (!text_redraw(box->text,
			 box->length,
			 box->byte_offset,
			 box->space,
			 &fstyle,
			 x, y,
			 clip,
			 box->height,
			 scale,
			 excluded,
			 (struct content *)html,
			 html->sel,
			 ctx))
		return false;

	return true;
}

/** whether a box's own opacity is 0 */
static bool html_redraw_opacity_zero(const struct box *box)
{
	css_fixed o = INTTOFIX(1);

	return box->style != NULL &&
			css_computed_opacity(box->style, &o) ==
			CSS_OPACITY_SET && o <= 0;
}

bool html_redraw_box(const html_content *html, struct box *box,
		int x_parent, int y_parent,
		const struct rect *clip, float scale,
		colour current_background_color,
		const struct redraw_context *ctx);

/**
 * Apply object-fit to a replaced element about to be drawn.
 *
 * \param box    box with the object
 * \param data   the object's redraw data, set up for its content box and
 *               updated to where the image goes
 * \param scale  scale for redraw
 * \param clip   current clip rectangle
 * \param out    updated to the clip to draw with
 * \return true if it applies, and out must be used
 */
static bool html_redraw_object_fit(const struct box *box,
		struct content_redraw_data *data, float scale,
		const struct rect *clip, struct rect *out)
{
	uint8_t fit;
	int image_w, image_h;
	int w, h;
	int x = data->x, y = data->y;
	int area_w = data->width, area_h = data->height;

	if (box->style == NULL)
		return false;

	fit = css_computed_object_fit(box->style);
	if (fit == CSS_OBJECT_FIT_FILL || fit == CSS_OBJECT_FIT_INHERIT ||
			content_get_type(box->object) == CONTENT_HTML)
		return false;

	image_w = content_get_width(box->object) * scale;
	image_h = content_get_height(box->object) * scale;
	if (image_w <= 0 || image_h <= 0)
		return false;

	w = image_w;
	h = image_h;

	if (fit == CSS_OBJECT_FIT_COVER || fit == CSS_OBJECT_FIT_CONTAIN ||
			(fit == CSS_OBJECT_FIT_SCALE_DOWN &&
			(image_w > area_w || image_h > area_h))) {
		long across = (long)area_w * image_h;
		long down = (long)area_h * image_w;
		bool use_width = (fit == CSS_OBJECT_FIT_COVER) ?
				(across >= down) : (across <= down);

		if (use_width) {
			w = area_w;
			h = (int)(((long)area_w * image_h) / image_w);
		} else {
			h = area_h;
			w = (int)(((long)area_h * image_w) / image_h);
		}
	}

	data->width = w;
	data->height = h;
	{
		css_fixed hpos = INTTOFIX(50), vpos = INTTOFIX(50);
		css_unit hunit = CSS_UNIT_PCT, vunit = CSS_UNIT_PCT;

		css_computed_object_position(box->style, &hpos, &hunit,
				&vpos, &vunit);
		data->x = x + ((hunit == CSS_UNIT_PCT) ?
				FPCT_OF_INT_TOINT(hpos, (area_w - w)) :
				(int)(FIXTOFLT(hpos) * scale));
		data->y = y + ((vunit == CSS_UNIT_PCT) ?
				FPCT_OF_INT_TOINT(vpos, (area_h - h)) :
				(int)(FIXTOFLT(vpos) * scale));
	}

	out->x0 = (clip->x0 > x) ? clip->x0 : x;
	out->y0 = (clip->y0 > y) ? clip->y0 : y;
	out->x1 = (clip->x1 < x + area_w) ? clip->x1 : x + area_w;
	out->y1 = (clip->y1 < y + area_h) ? clip->y1 : y + area_h;

	return out->x0 < out->x1 && out->y0 < out->y1;
}

/**
 * Draw the various children of a box.
 *
 * \param  html	     html content
 * \param  box	     box to draw children of
 * \param  x_parent  coordinate of parent box
 * \param  y_parent  coordinate of parent box
 * \param  clip      clip rectangle
 * \param  scale     scale for redraw
 * \param  current_background_color  background colour under this box
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 */

/*
 * Stacking order (CSS 2.1 appendix E), after Wisp's stacking.c.
 *
 * A box that starts a layer collects the positioned boxes below it, up to
 * the next layer, and paints them itself: z-index below 0 before its
 * in-flow content, then auto and 0 in tree order, then above 0.  They are
 * flagged PAINT_DEFERRED so the in-flow pass passes over them.
 *
 * A layer starts at the root, at a positioned box with a z-index, at a
 * flex or grid item with a z-index, and at a box that clips its overflow.
 * The last is not in the spec: it keeps absolutely positioned content
 * inside its clip, which matters more on real pages (carousels) than the
 * odd case it gets wrong.  Wisp also has opacity and transforms here; we
 * have neither yet.
 */

/** A positioned box waiting to be painted */
struct paint_entry {
	struct box *box;
	int32_t z;		/**< z-index, 0 for auto */
	int x_parent;		/**< as html_redraw_box's x_parent */
	int y_parent;
};

struct paint_layer {
	struct paint_entry *entries;
	unsigned int count;
	unsigned int allocated;
};

static bool box_has_z_index(const struct box *b, int32_t *z)
{
	*z = 0;
	return b->style != NULL &&
			css_computed_z_index(b->style, z) == CSS_Z_INDEX_SET;
}

static bool box_is_positioned(const struct box *b)
{
	uint8_t pos;

	/* Inline boxes paint with their line, and table parts with their
	 * table; neither can be lifted out on its own. */
	if (b->style == NULL || b->type == BOX_INLINE ||
			b->type == BOX_INLINE_END || b->type == BOX_TEXT ||
			b->type == BOX_TABLE_ROW_GROUP ||
			b->type == BOX_TABLE_ROW || b->type == BOX_TABLE_CELL)
		return false;

	pos = css_computed_position(b->style);
	return pos == CSS_POSITION_RELATIVE || pos == CSS_POSITION_ABSOLUTE ||
			pos == CSS_POSITION_FIXED || pos == CSS_POSITION_STICKY;
}

static bool box_is_flex_or_grid_item(const struct box *b)
{
	const struct box *p = b->parent;

	return p != NULL && (p->type == BOX_FLEX || p->type == BOX_INLINE_FLEX ||
			p->type == BOX_GRID || p->type == BOX_INLINE_GRID);
}

static bool box_transformable(const struct box *b);

/** Does this box start a layer of its own? */
static bool box_starts_layer(const struct box *b)
{
	int32_t z;

	if (b->parent == NULL)
		return true;

	if (b->style != NULL) {
		lwc_string *list = NULL;

		/* a transform makes a stacking context, and its positioned
		 * descendants must move with it */
		if ((css_computed_transform(b->style, &list) ==
				CSS_TRANSFORM_SET ||
				css_computed_translate(b->style, &list) ==
				CSS_TRANSFORM_SET ||
				css_computed_rotate(b->style, &list) ==
				CSS_TRANSFORM_SET ||
				css_computed_scale(b->style, &list) ==
				CSS_TRANSFORM_SET) && box_transformable(b))
			return true;
	}

	if (b->style != NULL &&
			(css_computed_overflow_x(b->style) != CSS_OVERFLOW_VISIBLE ||
			css_computed_overflow_y(b->style) != CSS_OVERFLOW_VISIBLE))
		return true;

	return box_has_z_index(b, &z) &&
			(box_is_positioned(b) || box_is_flex_or_grid_item(b));
}

static bool paint_layer_add(struct paint_layer *layer, struct box *b,
		int32_t z, int x_parent, int y_parent)
{
	struct paint_entry *e;
	unsigned int i;

	if (layer->count == layer->allocated) {
		unsigned int size = layer->allocated ? layer->allocated * 2 : 8;
		e = realloc(layer->entries, size * sizeof(*e));
		if (e == NULL)
			return false;
		layer->entries = e;
		layer->allocated = size;
	}

	/* Insert in z order, after any equal z, so tree order holds */
	i = layer->count;
	while (i > 0 && layer->entries[i - 1].z > z) {
		layer->entries[i] = layer->entries[i - 1];
		i--;
	}

	e = &layer->entries[i];
	e->box = b;
	e->z = z;
	e->x_parent = x_parent;
	e->y_parent = y_parent;
	layer->count++;

	return true;
}

/**
 * Collect the positioned boxes below a box, down to the next layer.
 *
 * \param layer  layer to add to
 * \param box    box whose descendants to look at
 * \param x      coordinate its children are painted from
 * \param y      coordinate its children are painted from
 * \return false on memory exhaustion
 */
static bool paint_layer_collect(struct paint_layer *layer, struct box *box,
		int x, int y)
{
	struct box *c;
	int pass;

	for (pass = 0; pass < 2; pass++) {
		c = (pass == 0) ? box->children : box->float_children;

		for (; c != NULL; c = (pass == 0) ? c->next : c->next_float) {
			int32_t z = 0;
			bool has_z;

			if (pass == 0 && (c->type == BOX_FLOAT_LEFT ||
					c->type == BOX_FLOAT_RIGHT))
				continue;
			if (c->style == NULL && c->children == NULL)
				continue;

			has_z = box_has_z_index(c, &z);
			if (box_is_positioned(c) ||
					(has_z && box_is_flex_or_grid_item(c))) {
				if (!paint_layer_add(layer, c, has_z ? z : 0,
						x, y))
					return false;
				c->flags |= PAINT_DEFERRED;
			}

			if (box_starts_layer(c))
				continue;

			if (!paint_layer_collect(layer, c,
					x + c->x - scrollbar_get_offset(c->scroll_x),
					y + c->y - scrollbar_get_offset(c->scroll_y)))
				return false;
		}
	}

	return true;
}

static bool html_redraw_box_flow_children(const html_content *html,
		struct box *box, int x_parent, int y_parent,
		const struct rect *clip, float scale,
		colour current_background_color,
		const struct redraw_context *ctx);

static bool html_redraw_box_children(const html_content *html, struct box *box,
		int x_parent, int y_parent,
		const struct rect *clip, float scale,
		colour current_background_color,
		const struct redraw_context *ctx)
{
	struct paint_layer layer = { NULL, 0, 0 };
	bool ok = true;
	unsigned int i;

	if (box_starts_layer(box) && !paint_layer_collect(&layer, box,
			x_parent + box->x - scrollbar_get_offset(box->scroll_x),
			y_parent + box->y - scrollbar_get_offset(box->scroll_y))) {
		/* Out of memory: paint in tree order, as before */
		for (i = 0; i < layer.count; i++)
			layer.entries[i].box->flags &= ~PAINT_DEFERRED;
		layer.count = 0;
	}

	/* Below zero, under the in-flow content */
	for (i = 0; ok && i < layer.count && layer.entries[i].z < 0; i++) {
		ok = html_redraw_box(html, layer.entries[i].box,
				layer.entries[i].x_parent,
				layer.entries[i].y_parent,
				clip, scale, current_background_color, ctx);
	}

	if (ok)
		ok = html_redraw_box_flow_children(html, box, x_parent,
				y_parent, clip, scale,
				current_background_color, ctx);

	for (; ok && i < layer.count; i++) {
		ok = html_redraw_box(html, layer.entries[i].box,
				layer.entries[i].x_parent,
				layer.entries[i].y_parent,
				clip, scale, current_background_color, ctx);
	}

	for (i = 0; i < layer.count; i++)
		layer.entries[i].box->flags &= ~PAINT_DEFERRED;
	free(layer.entries);

	return ok;
}

/**
 * Whether a float is painted from the box tree rather than from its
 * float container's list: so when a positioned box between the two is
 * painted later than the container's in-flow content (its background
 * would cover the float otherwise; netsurf-browser.org, whose body is
 * position: relative).
 */
static bool float_painted_in_tree(const struct box *f)
{
	const struct box *p;

	for (p = f->parent; p != NULL && p != f->float_container;
			p = p->parent) {
		if (p->flags & PAINT_DEFERRED)
			return true;
	}
	return false;
}

/* The children of a box that its layer is not painting */
static bool html_redraw_box_flow_children(const html_content *html,
		struct box *box, int x_parent, int y_parent,
		const struct rect *clip, float scale,
		colour current_background_color,
		const struct redraw_context *ctx)
{
	struct box *c;

	for (c = box->children; c; c = c->next) {

		if ((c->type == BOX_FLOAT_LEFT || c->type == BOX_FLOAT_RIGHT) &&
				c->float_container != NULL &&
				!(c->flags & PAINT_DEFERRED) &&
				float_painted_in_tree(c)) {
			/* Float coordinates are from its container: find
			 * where the container's children are painted from */
			int cx = x_parent + box->x -
					scrollbar_get_offset(box->scroll_x);
			int cy = y_parent + box->y -
					scrollbar_get_offset(box->scroll_y);
			const struct box *p;

			for (p = box; p != NULL && p != c->float_container;
					p = p->parent) {
				cx -= p->x - scrollbar_get_offset(p->scroll_x);
				cy -= p->y - scrollbar_get_offset(p->scroll_y);
			}
			if (p != NULL && !html_redraw_box(html, c, cx, cy,
					clip, scale, current_background_color,
					ctx))
				return false;
			continue;
		}

		if (c->type != BOX_FLOAT_LEFT && c->type != BOX_FLOAT_RIGHT &&
				!(c->flags & PAINT_DEFERRED))
			if (!html_redraw_box(html, c,
					x_parent + box->x -
					scrollbar_get_offset(box->scroll_x),
					y_parent + box->y -
					scrollbar_get_offset(box->scroll_y),
					clip, scale, current_background_color,
					ctx))
				return false;
	}
	for (c = box->float_children; c; c = c->next_float)
		if (!(c->flags & PAINT_DEFERRED) && !float_painted_in_tree(c) &&
				!html_redraw_box(html, c,
				x_parent + box->x -
				scrollbar_get_offset(box->scroll_x),
				y_parent + box->y -
				scrollbar_get_offset(box->scroll_y),
				clip, scale, current_background_color,
				ctx))
			return false;

	return true;
}

/**
 * Recursively draw a box.
 *
 * \param  html	     html content
 * \param  box	     box to draw
 * \param  x_parent  coordinate of parent box
 * \param  y_parent  coordinate of parent box
 * \param  clip      clip rectangle
 * \param  scale     scale for redraw
 * \param  current_background_color  background colour under this box
 * \param  ctx	     current redraw context
 * \return true if successful, false otherwise
 *
 * x, y, clip_[xy][01] are in target coordinates.
 */

/* The box html_redraw_sticky() is painting where it sticks */
static struct box *redraw_sticking = NULL;

/**
 * Paint a position: sticky box held at its top offset from the window's
 * top, as the page scrolls past, but never below the end of its parent's
 * content.  Only top is taken (the usual case: sticky headers).
 *
 * \return false if the box isn't moved (paint as usual), else true with
 *         *ok the result of painting it
 */
static bool html_redraw_sticky(const html_content *html, struct box *box,
		int x_parent, int y_parent, const struct rect *clip,
		float scale, colour bg, const struct redraw_context *ctx,
		bool *ok)
{
	css_fixed len = 0;
	css_unit unit = CSS_UNIT_PX;
	int top, ytop, ybottom, limit, dy;
	struct box *p = box->parent;
	struct box *outer;

	if (css_computed_position(box->style) != CSS_POSITION_STICKY ||
			p == NULL || !ctx->interactive ||
			css_computed_top(box->style, &len, &unit) !=
			CSS_TOP_SET || unit == CSS_UNIT_PCT)
		return false;
	top = FIXTOINT(css_unit_len2device_px(box->style,
			&html->unit_len_ctx, len, unit));

	/* document pixels; the window's top is where y is 0 on screen */
	ytop = y_parent + box->y - box->border[TOP].width;
	ybottom = y_parent + box->y + box->padding[TOP] + box->height +
			box->padding[BOTTOM] + box->border[BOTTOM].width;
	dy = top - ytop;
	if (dy <= 0)
		return false;
	/* the parent's content ends at y_parent + its height (box->y is
	 * from the parent's padding edge) */
	limit = y_parent + p->padding[TOP] + p->height - ybottom;
	if (dy > limit)
		dy = limit;
	if (dy <= 0)
		return false;

	outer = redraw_sticking;
	redraw_sticking = box;
	*ok = html_redraw_box(html, box, x_parent, y_parent + dy, clip,
			scale, bg, ctx);
	redraw_sticking = outer;
	return true;
}

/* legacy-Windows port: outlines are painted after everything else, as
 * CSS has it; drawn with their box, the backgrounds of later boxes (the
 * next table cell or row) covered them.  Each is a ring list with the clip
 * it had.  html_redraw() paints them at the end; a full list paints at
 * once, as before. */
#define OUTLINE_MAX 64
static struct deferred_outline {
	const struct redraw_context *ctx;
	struct rect clip;
	struct rect line;	/* outside edge of the innermost ring */
	int width;
	plot_style_t style;
} outlines[OUTLINE_MAX];
static int outline_count;
static int redraw_depth;

static bool outline_paint(const struct deferred_outline *o)
{
	struct rect orect;
	int k;

	if (o->ctx->plot->clip(o->ctx, &o->clip) != NSERROR_OK)
		return false;
	for (k = 1; k <= o->width; k++) {
		orect.x0 = o->line.x0 - k;
		orect.y0 = o->line.y0 - k;
		orect.x1 = o->line.x1 + k - 1;
		orect.y1 = o->line.y1 + k - 1;
		if (o->ctx->plot->rectangle(o->ctx, &o->style, &orect) !=
				NSERROR_OK)
			return false;
	}
	return true;
}

static bool outline_flush(void)
{
	bool ok = true;
	int i;

	for (i = 0; i < outline_count; i++)
		ok &= outline_paint(&outlines[i]);
	outline_count = 0;
	return ok;
}

/* The box html_redraw_transform() is painting, transformed */
static struct box *redraw_transforming = NULL;

/**
 * Whether a box can be transformed: an element's own block-level, flex,
 * grid, table or replaced box.  Text, inline containers and the like share
 * their element's style, so would otherwise be moved a second time.
 */
static bool box_transformable(const struct box *b)
{
	switch (b->type) {
	case BOX_BLOCK:
	case BOX_INLINE_BLOCK:
	case BOX_FLEX:
	case BOX_INLINE_FLEX:
	case BOX_GRID:
	case BOX_INLINE_GRID:
	case BOX_TABLE:
		return b->node != NULL;
	case BOX_INLINE:
		return b->object != NULL;
	default:
		return false;
	}
}

/**
 * Paint a box with its transform: translations, and scales (made uniform:
 * the mean of x and y), about the middle of its border box.  Rotations
 * and skews are not applied.  It is painted again through
 * html_redraw_box() with the origin and scale that put it where the
 * transform takes it, so its content follows.  Layout is unchanged, as
 * transforms never move other boxes.
 *
 * \return false if the box has no transform to apply (paint as usual),
 *         else true with *ok the result of painting it
 */
/* layers bigger than this many pixels paint without their effect */
#define LAYER_MAX_AREA (1600L * 1200L)

/**
 * legacy-Windows port: paint a box into an offscreen layer and composite
 * it with a matrix (rotate, skew, uneven scale) and its filter.  m is the
 * transform from html_transform_matrix (NULL: none), fl the filter.
 *
 * \return false if the plotters have no layers or the layer would be too
 *         big: paint as usual
 */
static bool html_redraw_layer(const html_content *html, struct box *box,
		int x_parent, int y_parent, const struct rect *clip,
		float scale, colour bg, const struct redraw_context *ctx,
		const float *m, struct plot_layer *fl, bool *ok)
{
	float lx, ly, a[6], inv[6], det, xs[4], ys[4];
	float dx0 = 1e9f, dy0 = 1e9f, dx1 = -1e9f, dy1 = -1e9f;
	int sx0, sy0, sx1, sy1, w, h, i, grow, saved_depth;
	struct rect lclip;
	struct box *outer;

	if (ctx->plot->layer_begin == NULL || ctx->plot->layer_end == NULL)
		return false;

	/* the border box's top left, device px */
	lx = (x_parent + box->x - box->border[LEFT].width) * scale;
	ly = (y_parent + box->y - box->border[TOP].width) * scale;

	/* device to device: about the border box's top left */
	if (m != NULL) {
		a[0] = m[0]; a[1] = m[1]; a[2] = m[2]; a[3] = m[3];
		a[4] = lx - m[0] * lx - m[2] * ly + m[4] * scale;
		a[5] = ly - m[1] * lx - m[3] * ly + m[5] * scale;
	} else {
		a[0] = 1; a[1] = 0; a[2] = 0; a[3] = 1; a[4] = 0; a[5] = 0;
	}
	det = a[0] * a[3] - a[1] * a[2];
	if (det > -1e-4f && det < 1e-4f)
		return (*ok = true);	/* flat: nothing to see */
	inv[0] = a[3] / det;
	inv[1] = -a[1] / det;
	inv[2] = -a[2] / det;
	inv[3] = a[0] / det;
	inv[4] = -(inv[0] * a[4] + inv[2] * a[5]);
	inv[5] = -(inv[1] * a[4] + inv[3] * a[5]);

	/* the source: the box and its overflow, in whole document px */
	grow = fl->blur * 3;
	sx0 = x_parent + box->x + box->descendant_x0;
	sy0 = y_parent + box->y + box->descendant_y0;
	sx1 = x_parent + box->x + box->descendant_x1;
	sy1 = y_parent + box->y + box->descendant_y1;

	/* only what can land in the clip: the clip mapped back */
	xs[0] = (float) clip->x0; ys[0] = (float) clip->y0;
	xs[1] = (float) clip->x1; ys[1] = (float) clip->y0;
	xs[2] = (float) clip->x0; ys[2] = (float) clip->y1;
	xs[3] = (float) clip->x1; ys[3] = (float) clip->y1;
	for (i = 0; i < 4; i++) {
		float u = inv[0] * xs[i] + inv[2] * ys[i] + inv[4];
		float v = inv[1] * xs[i] + inv[3] * ys[i] + inv[5];
		if (u < dx0) dx0 = u;
		if (v < dy0) dy0 = v;
		if (u > dx1) dx1 = u;
		if (v > dy1) dy1 = v;
	}
	if (sx0 < (int) floor((dx0 - grow) / scale) - 1)
		sx0 = (int) floor((dx0 - grow) / scale) - 1;
	if (sy0 < (int) floor((dy0 - grow) / scale) - 1)
		sy0 = (int) floor((dy0 - grow) / scale) - 1;
	if (sx1 > (int) ceil((dx1 + grow) / scale) + 1)
		sx1 = (int) ceil((dx1 + grow) / scale) + 1;
	if (sy1 > (int) ceil((dy1 + grow) / scale) + 1)
		sy1 = (int) ceil((dy1 + grow) / scale) + 1;
	sx0 -= grow;
	sy0 -= grow;
	sx1 += grow;
	sy1 += grow;
	w = (int) ceil((sx1 - sx0) * scale);
	h = (int) ceil((sy1 - sy0) * scale);
	if (w <= 0 || h <= 0)
		return (*ok = true);
	if ((long) w * h > LAYER_MAX_AREA)
		return false;

	/* layer pixel to device */
	fl->m[0] = a[0];
	fl->m[1] = a[1];
	fl->m[2] = a[2];
	fl->m[3] = a[3];
	fl->m[4] = a[0] * sx0 * scale + a[2] * sy0 * scale + a[4];
	fl->m[5] = a[1] * sx0 * scale + a[3] * sy0 * scale + a[5];
	fl->clip = *clip;

	if (ctx->plot->layer_begin(ctx, w, h, bg) != NSERROR_OK)
		return false;

	lclip.x0 = 0;
	lclip.y0 = 0;
	lclip.x1 = w;
	lclip.y1 = h;
	/* outlines inside paint into the layer, not at the end */
	saved_depth = redraw_depth;
	redraw_depth = 0;
	outer = redraw_transforming;
	redraw_transforming = box;
	*ok = html_redraw_box(html, box, x_parent - sx0, y_parent - sy0,
			&lclip, scale, bg, ctx);
	redraw_transforming = outer;
	redraw_depth = saved_depth;

	if (ctx->plot->layer_end(ctx, fl) != NSERROR_OK)
		*ok = false;
	if (ctx->plot->clip(ctx, clip) != NSERROR_OK)
		*ok = false;
	return true;
}

static bool html_redraw_transform(const html_content *html, struct box *box,
		int x_parent, int y_parent, const struct rect *clip,
		float scale, colour bg, const struct redraw_context *ctx,
		bool *ok)
{
	float m[6], bw, bh, left, top, nleft, ntop, nscale, s;
	bool has_m, has_f;
	struct plot_layer fl;
	struct box *outer;

	if (!box_transformable(box))
		return false;

	/* the border box, unscaled */
	bw = (float) (box->border[LEFT].width + box->padding[LEFT] +
			box->width + box->padding[RIGHT] +
			box->border[RIGHT].width);
	bh = (float) (box->border[TOP].width + box->padding[TOP] +
			box->height + box->padding[BOTTOM] +
			box->border[BOTTOM].width);

	has_m = html_transform_matrix(&html->unit_len_ctx, box->style, bw, bh,
			m);
	has_f = html_filter_layer(&html->unit_len_ctx, box->style, scale,
			&fl);
	if (!has_m && !has_f)
		return false;

	if (has_f || m[1] != 0 || m[2] != 0 ||
			fabs(m[0] - m[3]) > 0.001f || m[0] < 0) {
		/* rotate, skew, uneven or mirroring scale, or a filter:
		 * through a layer.  Without layers, a plain translation
		 * and scale still get the vector path below */
		if (html_redraw_layer(html, box, x_parent, y_parent, clip,
				scale, bg, ctx, has_m ? m : NULL, &fl, ok))
			return true;
		if (!has_m)
			return false;
		/* its scale and move, at least */
		{
			/* keep the centre where the matrix puts it */
			float cx = m[0] * bw * 0.5f + m[2] * bh * 0.5f + m[4];
			float cy = m[1] * bw * 0.5f + m[3] * bh * 0.5f + m[5];

			s = (float) sqrt(fabs(m[0] * m[3] - m[1] * m[2]));
			m[4] = cx - s * bw * 0.5f;
			m[5] = cy - s * bh * 0.5f;
			m[0] = m[3] = s;
		}
	}

	/* translations and a uniform scale: painted again through
	 * html_redraw_box() with the origin and scale that put the border
	 * box where the matrix does, so it stays vector */
	s = m[0];
	if (s <= 0.01f)
		return (*ok = true);	/* scaled to nothing */

	/* Everything here is in document pixels, as x_parent is */
	left = (float) (x_parent + box->x - box->border[LEFT].width);
	top = (float) (y_parent + box->y - box->border[TOP].width);
	nleft = left + m[4];
	ntop = top + m[5];

	/* html_redraw_box multiplies the parent origin by the scale: find
	 * the origin that puts the border box at (nleft, ntop) */
	nscale = scale * s;
	outer = redraw_transforming;
	redraw_transforming = box;
	*ok = html_redraw_box(html, box,
			(int) ((nleft * scale) / nscale + 0.5f) - box->x +
			box->border[LEFT].width,
			(int) ((ntop * scale) / nscale + 0.5f) - box->y +
			box->border[TOP].width,
			clip, nscale, bg, ctx);
	redraw_transforming = outer;
	return true;
}

/*
 * Partial opacity.
 *
 * Exact group opacity needs an offscreen layer per translucent box, which
 * the plotter interface doesn't have. Instead a box whose opacity (times
 * its ancestors') is below 1 is drawn through a wrapping plotter table that
 * fades what it is given: fills (and strokes) get the alpha, which the
 * frontends blend, and text is mixed toward the background colour the
 * redraw passes with it. Images are still drawn opaque. Overlapping parts
 * of one translucent box blend with each other, where a layer wouldn't.
 */
static const struct plotter_table *op_real;	/**< the wrapped table */
static unsigned op_alpha = 255;			/**< 0..255 */
/** background behind the outermost translucent box: text fades into it,
 * not into the translucent box's own background (which fades too) */
static colour op_behind = 0xffffff;

static colour op_fade(colour c)
{
	unsigned a = 255 - ((c >> 24) & 0xff);

	a = a * op_alpha / 255;
	return (c & 0x00ffffff) | ((colour) (255 - a) << 24);
}

static colour op_mix(colour bg, colour fg)
{
	colour out = 0;
	int shift;

	for (shift = 0; shift < 24; shift += 8) {
		unsigned f = (fg >> shift) & 0xff;
		unsigned b = (bg >> shift) & 0xff;

		out |= (colour) ((f * op_alpha + b * (255 - op_alpha)) / 255)
				<< shift;
	}
	return out | (fg & 0xff000000);
}

static plot_style_t op_style(const plot_style_t *s)
{
	plot_style_t f = *s;

	f.fill_colour = op_fade(f.fill_colour);
	f.stroke_colour = op_fade(f.stroke_colour);
	return f;
}

static nserror op_clip(const struct redraw_context *ctx, const struct rect *r)
{
	return op_real->clip(ctx, r);
}

static nserror op_arc(const struct redraw_context *ctx,
		const plot_style_t *s, int x, int y, int radius,
		int a1, int a2)
{
	plot_style_t f = op_style(s);
	return op_real->arc(ctx, &f, x, y, radius, a1, a2);
}

static nserror op_disc(const struct redraw_context *ctx,
		const plot_style_t *s, int x, int y, int radius)
{
	plot_style_t f = op_style(s);
	return op_real->disc(ctx, &f, x, y, radius);
}

static nserror op_line(const struct redraw_context *ctx,
		const plot_style_t *s, const struct rect *l)
{
	plot_style_t f = op_style(s);
	return op_real->line(ctx, &f, l);
}

static nserror op_rectangle(const struct redraw_context *ctx,
		const plot_style_t *s, const struct rect *r)
{
	plot_style_t f = op_style(s);
	return op_real->rectangle(ctx, &f, r);
}

static nserror op_polygon(const struct redraw_context *ctx,
		const plot_style_t *s, const int *p, unsigned int n)
{
	plot_style_t f = op_style(s);
	return op_real->polygon(ctx, &f, p, n);
}

static nserror op_path(const struct redraw_context *ctx,
		const plot_style_t *s, const float *p, unsigned int n,
		const float transform[6])
{
	plot_style_t f = op_style(s);
	return op_real->path(ctx, &f, p, n, transform);
}

static nserror op_bitmap(const struct redraw_context *ctx,
		struct bitmap *bitmap, int x, int y, int width, int height,
		colour bg, bitmap_flags_t flags)
{
	return op_real->bitmap(ctx, bitmap, x, y, width, height, bg, flags);
}

static nserror op_text(const struct redraw_context *ctx,
		const plot_font_style_t *fstyle, int x, int y,
		const char *text, size_t length)
{
	plot_font_style_t f = *fstyle;

	f.foreground = op_mix(op_behind, f.foreground);
	return op_real->text(ctx, &f, x, y, text, length);
}

static nserror op_group_start(const struct redraw_context *ctx,
		const char *name)
{
	return op_real->group_start != NULL ?
			op_real->group_start(ctx, name) : NSERROR_OK;
}

static nserror op_group_end(const struct redraw_context *ctx)
{
	return op_real->group_end != NULL ?
			op_real->group_end(ctx) : NSERROR_OK;
}

static nserror op_flush(const struct redraw_context *ctx)
{
	return op_real->flush != NULL ? op_real->flush(ctx) : NSERROR_OK;
}

static nserror op_layer_begin(const struct redraw_context *ctx,
		int width, int height, colour key)
{
	return op_real->layer_begin != NULL ?
			op_real->layer_begin(ctx, width, height, key) :
			NSERROR_NOT_IMPLEMENTED;
}

static nserror op_layer_end(const struct redraw_context *ctx,
		const struct plot_layer *layer)
{
	return op_real->layer_end != NULL ?
			op_real->layer_end(ctx, layer) :
			NSERROR_NOT_IMPLEMENTED;
}

static struct plotter_table op_table = {
	op_clip, op_arc, op_disc, op_line, op_rectangle, op_polygon,
	op_path, op_bitmap, op_text, op_group_start, op_group_end,
	op_flush, false, op_layer_begin, op_layer_end
};

/** whether the plotters being painted with have layers */
static bool redraw_layers_ok = false;

/** The product of a box's and its ancestors' opacity, 0..255 */
static unsigned html_redraw_effective_alpha(const struct box *box)
{
	float a = 1.0f;
	const struct box *b;

	for (b = box; b != NULL; b = b->parent) {
		css_fixed o;

		/* a box that can have a layer gets its opacity there, for
		 * the whole group at once (html_filter_layer) */
		if (b->style != NULL &&
				css_computed_opacity(b->style, &o) ==
						CSS_OPACITY_SET &&
				o < F_1 && !(o > 0 && box_transformable(b) &&
				redraw_layers_ok))
			a *= o <= 0 ? 0.0f : FIXTOFLT(o);
	}
	return (unsigned) (a * 255.0f + 0.5f);
}

static bool html_redraw_box_inner(const html_content *html,
		struct box *box, int x_parent, int y_parent,
		const struct rect *clip, const float scale,
		colour current_background_color,
		const struct redraw_context *ctx);

bool html_redraw_box(const html_content *html, struct box *box,
		int x_parent, int y_parent,
		const struct rect *clip, const float scale,
		colour current_background_color,
		const struct redraw_context *ctx)
{
	unsigned alpha;
	unsigned outer_alpha = op_alpha;
	colour outer_behind = op_behind;
	struct redraw_context faded;
	bool ok;

	if (ctx->plot != &op_table)
		redraw_layers_ok = ctx->plot->layer_begin != NULL &&
				ctx->plot->layer_end != NULL;
	alpha = html_redraw_effective_alpha(box);

	if (alpha >= 255 && ctx->plot != &op_table)
		return html_redraw_box_inner(html, box, x_parent, y_parent,
				clip, scale, current_background_color, ctx);

	faded = *ctx;
	if (ctx->plot != &op_table) {
		op_real = ctx->plot;
		op_table.option_knockout = ctx->plot->option_knockout;
		faded.plot = &op_table;
		op_behind = current_background_color;
	}
	op_alpha = alpha;
	ok = html_redraw_box_inner(html, box, x_parent, y_parent, clip,
			scale, current_background_color, &faded);
	op_alpha = outer_alpha;
	op_behind = outer_behind;
	return ok;
}

static bool html_redraw_box_inner(const html_content *html,
		struct box *box, int x_parent, int y_parent,
		const struct rect *clip, const float scale,
		colour current_background_color,
		const struct redraw_context *ctx)
{
	const struct plotter_table *plot = ctx->plot;
	int x, y;
	int width, height;
	int padding_left, padding_top, padding_width, padding_height;
	int border_left, border_top, border_right, border_bottom;
	struct rect r;
	struct rect rect;
	int x_scrolled, y_scrolled;
	struct box *bg_box = NULL;
	unsigned effects;
	bool has_shadow;
	lwc_string *shadow_list;
	css_computed_clip_rect css_rect;
	enum css_overflow_e overflow_x = CSS_OVERFLOW_VISIBLE;
	enum css_overflow_e overflow_y = CSS_OVERFLOW_VISIBLE;
	dom_exception exc;
	dom_html_element_type tag_type;


	if (html_redraw_printing && (box->flags & PRINTED))
		return true;

	if (box->style != NULL && box != redraw_sticking) {
		bool ok;

		if (html_redraw_sticky(html, box, x_parent, y_parent, clip,
				scale, current_background_color, ctx, &ok))
			return ok;
	}

	if (box->style != NULL && box != redraw_transforming) {
		bool ok;

		if (html_redraw_transform(html, box, x_parent, y_parent, clip,
				scale, current_background_color, ctx, &ok))
			return ok;
	}

	if (box->style != NULL) {
		overflow_x = css_computed_overflow_x(box->style);
		overflow_y = css_computed_overflow_y(box->style);
	}

	/* avoid trivial FP maths */
	if (scale == 1.0) {
		x = x_parent + box->x;
		y = y_parent + box->y;
		width = box->width;
		height = box->height;
		padding_left = box->padding[LEFT];
		padding_top = box->padding[TOP];
		padding_width = padding_left + box->width + box->padding[RIGHT];
		padding_height = padding_top + box->height +
				box->padding[BOTTOM];
		border_left = box->border[LEFT].width;
		border_top = box->border[TOP].width;
		border_right = box->border[RIGHT].width;
		border_bottom = box->border[BOTTOM].width;
	} else {
		x = (x_parent + box->x) * scale;
		y = (y_parent + box->y) * scale;
		width = box->width * scale;
		height = box->height * scale;
		/* left and top padding values are normally zero,
		 * so avoid trivial FP maths */
		padding_left = box->padding[LEFT] ? box->padding[LEFT] * scale
				: 0;
		padding_top = box->padding[TOP] ? box->padding[TOP] * scale
				: 0;
		padding_width = (box->padding[LEFT] + box->width +
				box->padding[RIGHT]) * scale;
		padding_height = (box->padding[TOP] + box->height +
				box->padding[BOTTOM]) * scale;
		border_left = html_redraw_scaled_border(
				box->border[LEFT].width, scale);
		border_top = html_redraw_scaled_border(
				box->border[TOP].width, scale);
		border_right = html_redraw_scaled_border(
				box->border[RIGHT].width, scale);
		border_bottom = html_redraw_scaled_border(
				box->border[BOTTOM].width, scale);
	}

	/* calculate rectangle covering this box and descendants */
	if (box->style && overflow_x != CSS_OVERFLOW_VISIBLE &&
			box->parent != NULL) {
		/* box contents clipped to box size */
		r.x0 = x - border_left;
		r.x1 = x + padding_width + border_right;
	} else {
		/* box contents can hang out of the box; use descendant box */
		if (scale == 1.0) {
			r.x0 = x + box->descendant_x0;
			r.x1 = x + box->descendant_x1 + 1;
		} else {
			r.x0 = x + box->descendant_x0 * scale;
			r.x1 = x + box->descendant_x1 * scale + 1;
		}
		if (!box->parent) {
			/* root element */
			int margin_left, margin_right;
			if (scale == 1.0) {
				margin_left = box->margin[LEFT];
				margin_right = box->margin[RIGHT];
			} else {
				margin_left = box->margin[LEFT] * scale;
				margin_right = box->margin[RIGHT] * scale;
			}
			r.x0 = x - border_left - margin_left < r.x0 ?
					x - border_left - margin_left : r.x0;
			r.x1 = x + padding_width + border_right +
					margin_right > r.x1 ?
					x + padding_width + border_right +
					margin_right : r.x1;
		}
	}

	/* calculate rectangle covering this box and descendants */
	if (box->style && overflow_y != CSS_OVERFLOW_VISIBLE &&
			box->parent != NULL) {
		/* box contents clipped to box size */
		r.y0 = y - border_top;
		r.y1 = y + padding_height + border_bottom;
	} else {
		/* box contents can hang out of the box; use descendant box */
		if (scale == 1.0) {
			r.y0 = y + box->descendant_y0;
			r.y1 = y + box->descendant_y1 + 1;
		} else {
			r.y0 = y + box->descendant_y0 * scale;
			r.y1 = y + box->descendant_y1 * scale + 1;
		}
		if (!box->parent) {
			/* root element */
			int margin_top, margin_bottom;
			if (scale == 1.0) {
				margin_top = box->margin[TOP];
				margin_bottom = box->margin[BOTTOM];
			} else {
				margin_top = box->margin[TOP] * scale;
				margin_bottom = box->margin[BOTTOM] * scale;
			}
			r.y0 = y - border_top - margin_top < r.y0 ?
					y - border_top - margin_top : r.y0;
			r.y1 = y + padding_height + border_bottom +
					margin_bottom > r.y1 ?
					y + padding_height + border_bottom +
					margin_bottom : r.y1;
		}
	}

	/* return if the rectangle is completely outside the clip rectangle */
	if (clip->y1 < r.y0 || r.y1 < clip->y0 ||
			clip->x1 < r.x0 || r.x1 < clip->x0)
		return true;

	/*if the rectangle is under the page bottom but it can fit in a page,
	don't print it now*/
	if (html_redraw_printing) {
		if (r.y1 > html_redraw_printing_border) {
			if (r.y1 - r.y0 <= html_redraw_printing_border &&
					(box->type == BOX_TEXT ||
					box->type == BOX_TABLE_CELL
					|| box->object || box->gadget)) {
				/*remember the highest of all points from the
				not printed elements*/
				if (r.y0 < html_redraw_printing_top_cropped)
					html_redraw_printing_top_cropped = r.y0;
				return true;
			}
		}
		else box->flags |= PRINTED; /*it won't be printed anymore*/
	}

	/* opacity: 0 hides the box and all it holds. Pages hide tooltips,
	 * menus and the outgoing layer of a cross-fade that way; drawn
	 * anyway, they showed as faint copies of other text
	 * (macintoshrepository.org). A positioned box is painted by its
	 * stacking context, away from its ancestors, so it checks them too.
	 * Opacity between 0 and 1 is still drawn as opaque. */
	if (html_redraw_opacity_zero(box))
		return true;
	if (box->style && css_computed_position(box->style) !=
			CSS_POSITION_STATIC) {
		struct box *a;
		for (a = box->parent; a != NULL; a = a->parent) {
			if (html_redraw_opacity_zero(a))
				return true;
		}
	}

	/* if visibility is hidden render children only */
	if (box->style && css_computed_visibility(box->style) ==
			CSS_VISIBILITY_HIDDEN) {
		if ((ctx->plot->group_start) &&
		    (ctx->plot->group_start(ctx, "hidden box") != NSERROR_OK))
			return false;
		if (!html_redraw_box_children(html, box, x_parent, y_parent,
				&r, scale, current_background_color, ctx))
			return false;
		return ((!ctx->plot->group_end) || (ctx->plot->group_end(ctx) == NSERROR_OK));
	}

	if ((ctx->plot->group_start) &&
	    (ctx->plot->group_start(ctx,"vis box") != NSERROR_OK)) {
		return false;
	}

	if (box->style != NULL &&
			css_computed_position(box->style) ==
					CSS_POSITION_ABSOLUTE &&
			css_computed_clip(box->style, &css_rect) ==
					CSS_CLIP_RECT) {
		/* We have an absolutly positioned box with a clip rect */
		if (css_rect.left_auto == false)
			r.x0 = x - border_left + FIXTOINT(css_unit_len2device_px(
					box->style, &html->unit_len_ctx,
					css_rect.left, css_rect.lunit));

		if (css_rect.top_auto == false)
			r.y0 = y - border_top + FIXTOINT(css_unit_len2device_px(
					box->style, &html->unit_len_ctx,
					css_rect.top, css_rect.tunit));

		if (css_rect.right_auto == false)
			r.x1 = x - border_left + FIXTOINT(css_unit_len2device_px(
					box->style, &html->unit_len_ctx,
					css_rect.right, css_rect.runit));

		if (css_rect.bottom_auto == false)
			r.y1 = y - border_top + FIXTOINT(css_unit_len2device_px(
					box->style, &html->unit_len_ctx,
					css_rect.bottom, css_rect.bunit));

		/* find intersection of clip rectangle and box */
		if (r.x0 < clip->x0) r.x0 = clip->x0;
		if (r.y0 < clip->y0) r.y0 = clip->y0;
		if (clip->x1 < r.x1) r.x1 = clip->x1;
		if (clip->y1 < r.y1) r.y1 = clip->y1;
		/* Nothing to do for invalid rectangles */
		if (r.x0 >= r.x1 || r.y0 >= r.y1)
			/* not an error */
			return ((!ctx->plot->group_end) ||
				(ctx->plot->group_end(ctx) == NSERROR_OK));
		/* clip to it */
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;

	} else if (box->type == BOX_BLOCK || box->type == BOX_INLINE_BLOCK ||
			box->type == BOX_TABLE_CELL || box->object) {
		/* find intersection of clip rectangle and box */
		if (r.x0 < clip->x0) r.x0 = clip->x0;
		if (r.y0 < clip->y0) r.y0 = clip->y0;
		if (clip->x1 < r.x1) r.x1 = clip->x1;
		if (clip->y1 < r.y1) r.y1 = clip->y1;
		/* no point trying to draw 0-width/height boxes */
		if (r.x0 == r.x1 || r.y0 == r.y1)
			/* not an error */
			return ((!ctx->plot->group_end) ||
				(ctx->plot->group_end(ctx) == NSERROR_OK));
		/* clip to it */
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
	} else {
		/* clip box is fine, clip to it */
		r = *clip;
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
	}

	/* background colour and image for block level content and replaced
	 * inlines */

	bg_box = html_redraw_find_bg_box(box);

	/* Shadows, round corners and gradients, for block level content
	 * and replaced inlines */
	effects = 0;
	shadow_list = NULL;
	has_shadow = box->style != NULL && css_computed_box_shadow(box->style,
			&shadow_list) == CSS_BOX_SHADOW_SET;
	if (box->style != NULL && box->type != BOX_TEXT &&
			box->type != BOX_BR && box->type != BOX_INLINE_END &&
			(box->type != BOX_INLINE || box->object ||
			box->flags & IFRAME || box->flags & REPLACE_DIM)) {
		/* outer shadows reach outside the box */
		if (has_shadow && ctx->plot->clip(ctx, clip) != NSERROR_OK)
			return false;
		effects = html_redraw_effects_under(html, box,
				(bg_box != NULL && bg_box->type != BOX_INLINE) ?
				bg_box : NULL,
				x - border_left, y - border_top,
				padding_width + border_left + border_right,
				padding_height + border_top + border_bottom,
				clip, scale, &current_background_color, ctx);
		if ((effects != 0 || has_shadow) &&
				ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
	}

	/* bg_box == NULL implies that this box should not have
	* its background rendered. Otherwise filter out linebreaks,
	* optimize away non-differing inlines, only plot background
	* for BOX_TEXT it's in an inline */
	if (bg_box && bg_box->type != BOX_BR &&
			bg_box->type != BOX_TEXT &&
			bg_box->type != BOX_INLINE_END &&
			(bg_box->type != BOX_INLINE || bg_box->object ||
			bg_box->flags & IFRAME || box->flags & REPLACE_DIM ||
			(bg_box->gadget != NULL &&
			(bg_box->gadget->type == GADGET_TEXTAREA ||
			bg_box->gadget->type == GADGET_TEXTBOX ||
			bg_box->gadget->type == GADGET_PASSWORD)))) {
		/* find intersection of clip box and border edge */
		struct rect p;
		p.x0 = x - border_left < r.x0 ? r.x0 : x - border_left;
		p.y0 = y - border_top < r.y0 ? r.y0 : y - border_top;
		p.x1 = x + padding_width + border_right < r.x1 ?
				x + padding_width + border_right : r.x1;
		p.y1 = y + padding_height + border_bottom < r.y1 ?
				y + padding_height + border_bottom : r.y1;
		if (!box->parent) {
			/* Root element, special case:
			 * background covers margins too */
			int m_left, m_top, m_right, m_bottom;
			if (scale == 1.0) {
				m_left = box->margin[LEFT];
				m_top = box->margin[TOP];
				m_right = box->margin[RIGHT];
				m_bottom = box->margin[BOTTOM];
			} else {
				m_left = box->margin[LEFT] * scale;
				m_top = box->margin[TOP] * scale;
				m_right = box->margin[RIGHT] * scale;
				m_bottom = box->margin[BOTTOM] * scale;
			}
			p.x0 = p.x0 - m_left < r.x0 ? r.x0 : p.x0 - m_left;
			p.y0 = p.y0 - m_top < r.y0 ? r.y0 : p.y0 - m_top;
			p.x1 = p.x1 + m_right < r.x1 ? p.x1 + m_right : r.x1;
			p.y1 = p.y1 + m_bottom < r.y1 ? p.y1 + m_bottom : r.y1;
		}
		/* background-clip: the border box so far; text can't be
		 * cut to the glyphs here, so then none is drawn */
		if (box->parent && bg_box->style != NULL) {
			uint8_t bclip = css_computed_background_clip(
					bg_box->style);
			int inl = 0, int_ = 0, inr = 0, inb = 0;

			if (bclip == CSS_BACKGROUND_CLIP_PADDING_BOX ||
					bclip == CSS_BACKGROUND_CLIP_CONTENT_BOX) {
				inl = border_left;
				int_ = border_top;
				inr = border_right;
				inb = border_bottom;
			}
			if (bclip == CSS_BACKGROUND_CLIP_CONTENT_BOX) {
				inl += box->padding[LEFT] * scale;
				int_ += box->padding[TOP] * scale;
				inr += box->padding[RIGHT] * scale;
				inb += box->padding[BOTTOM] * scale;
			}
			if (bclip == CSS_BACKGROUND_CLIP_TEXT) {
				p.x1 = p.x0;
			} else {
				if (p.x0 < x - border_left + inl)
					p.x0 = x - border_left + inl;
				if (p.y0 < y - border_top + int_)
					p.y0 = y - border_top + int_;
				if (p.x1 > x + padding_width + border_right - inr)
					p.x1 = x + padding_width +
							border_right - inr;
				if (p.y1 > y + padding_height + border_bottom -
						inb)
					p.y1 = y + padding_height +
							border_bottom - inb;
			}
		}
		/* valid clipping rectangles only */
		if ((p.x0 < p.x1) && (p.y0 < p.y1)) {
			/* plot background */
			redraw_skip_bg_colour =
					(effects & HTML_EFFECTS_DREW_COLOUR) != 0;
			if (!html_redraw_background(x, y, box, scale, &p,
					&current_background_color, bg_box,
					&html->unit_len_ctx, ctx)) {
				redraw_skip_bg_colour = false;
				return false;
			}
			redraw_skip_bg_colour = false;
			/* restore previous graphics window */
			if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
				return false;
		}
	}

	/* inset shadows */
	if (has_shadow && box->type != BOX_TEXT && box->type != BOX_INLINE) {
		if (!html_redraw_effects_over(html, box, x - border_left,
				y - border_top,
				padding_width + border_left + border_right,
				padding_height + border_top + border_bottom,
				&r, scale, ctx))
			return false;
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
	}

	/* borders for block level content and replaced inlines */
	if (!(effects & HTML_EFFECTS_DREW_BORDERS) && box->style &&
	    box->type != BOX_TEXT &&
	    box->type != BOX_INLINE_END &&
	    (box->type != BOX_INLINE || box->object ||
	     box->flags & IFRAME || box->flags & REPLACE_DIM ||
	     (box->gadget != NULL &&
	      (box->gadget->type == GADGET_TEXTAREA ||
	       box->gadget->type == GADGET_TEXTBOX ||
	       box->gadget->type == GADGET_PASSWORD))) &&
	    (border_top || border_right || border_bottom || border_left)) {
		if (!html_redraw_borders(box, x_parent, y_parent,
				padding_width, padding_height, &r,
				scale, ctx))
			return false;
	}

	/* outline: just outside the border box, solid, dashed or dotted (other
	 * styles solid), drawn as one-pixel rings so every plotter can */
	if (box->style != NULL && box->type != BOX_TEXT &&
			box->type != BOX_INLINE_END && box->type != BOX_BR &&
			box->type != BOX_INLINE_CONTAINER &&
			css_computed_outline_style(box->style) !=
			CSS_OUTLINE_STYLE_NONE) {
		css_fixed olen = 0;
		css_unit ounit = CSS_UNIT_PX;
		css_color ocol = 0;
		int ow, k, i, oo = 0;
		uint8_t otype = css_computed_outline_width(box->style, &olen,
				&ounit);
		uint8_t ostyle = css_computed_outline_style(box->style);
		plot_style_t opstyle = { 0 };
		struct rect orect;

		if (otype == CSS_OUTLINE_WIDTH_THIN)
			ow = 1;
		else if (otype == CSS_OUTLINE_WIDTH_THICK)
			ow = 5;
		else if (otype == CSS_OUTLINE_WIDTH_WIDTH)
			ow = FIXTOINT(css_unit_len2device_px(box->style,
					&html->unit_len_ctx, olen, ounit));
		else
			ow = 3;
		ow = (int) (ow * scale);
		/* invert (the initial colour, which focus rings use) is
		 * drawn in the text colour: no plotter can invert */
		if (css_computed_outline_color(box->style, &ocol) ==
				CSS_OUTLINE_COLOR_INVERT)
			(void) css_computed_color(box->style, &ocol);
		if (ow > 0 && !nscss_color_is_transparent(ocol)) {
			struct rect lines[16];
			int nl = 0;

			opstyle.stroke_type = (ostyle ==
					CSS_OUTLINE_STYLE_DOTTED) ?
					PLOT_OP_TYPE_DOT : (ostyle ==
					CSS_OUTLINE_STYLE_DASHED) ?
					PLOT_OP_TYPE_DASH : PLOT_OP_TYPE_SOLID;
			opstyle.stroke_width = plot_style_int_to_fixed(1);
			opstyle.stroke_colour = nscss_color_to_ns(ocol);
			opstyle.fill_type = PLOT_OP_TYPE_NONE;

			if (box->type == BOX_INLINE && box->inline_end != NULL) {
				/* an inline's own box doesn't cover its text:
				 * one ring per line, over the boxes up to its
				 * inline end */
				struct box *ib;

				lines[0].x0 = x - border_left;
				lines[0].y0 = y - border_top;
				lines[0].x1 = x + padding_width + border_right;
				lines[0].y1 = y + padding_height + border_bottom;
				nl = 1;
				for (ib = box->next; ib != NULL; ib = ib->next) {
					int ix, iy, iw, ih;

					if (ib->type == BOX_FLOAT_LEFT ||
							ib->type ==
							BOX_FLOAT_RIGHT)
						continue;
					ix = (int) ((x_parent + ib->x) * scale);
					iy = (int) ((y_parent + ib->y) * scale);
					iw = (int) ((ib->padding[LEFT] +
							ib->width +
							ib->padding[RIGHT]) *
							scale);
					ih = (int) ((ib->padding[TOP] +
							ib->height +
							ib->padding[BOTTOM]) *
							scale);
					if ((ib->flags & NEW_LINE) && nl < 16) {
						lines[nl].x0 = ix;
						lines[nl].y0 = iy;
						lines[nl].x1 = ix + iw;
						lines[nl].y1 = iy + ih;
						nl++;
					} else {
						struct rect *l = &lines[nl - 1];

						if (ix + iw > l->x1)
							l->x1 = ix + iw;
						if (iy < l->y0)
							l->y0 = iy;
						if (iy + ih > l->y1)
							l->y1 = iy + ih;
					}
					if (ib == box->inline_end)
						break;
				}
			} else {
				lines[0].x0 = x - border_left;
				lines[0].y0 = y - border_top;
				lines[0].x1 = x + padding_width + border_right;
				lines[0].y1 = y + padding_height + border_bottom;
				nl = 1;
			}

			/* outline-offset: the gap outside the border edge
			 * (negative draws inside it) */
			{
				css_fixed oolen = 0;
				css_unit oounit = CSS_UNIT_PX;

				if (css_computed_outline_offset(box->style,
						&oolen, &oounit) ==
						CSS_OUTLINE_OFFSET_SET &&
						oolen != 0)
					oo = (int) (FIXTOINT(
						css_unit_len2device_px(
						box->style,
						&html->unit_len_ctx,
						oolen, oounit)) * scale);
			}
			for (i = 0; i < nl; i++) {
				struct deferred_outline d;

				d.ctx = ctx;
				d.clip = *clip;
				d.line.x0 = lines[i].x0 - oo;
				d.line.y0 = lines[i].y0 - oo;
				d.line.x1 = lines[i].x1 + oo;
				d.line.y1 = lines[i].y1 + oo;
				d.width = ow;
				d.style = opstyle;
				if (redraw_depth > 0 &&
						outline_count < OUTLINE_MAX) {
					outlines[outline_count++] = d;
				} else {
					if (!outline_paint(&d))
						return false;
					if (ctx->plot->clip(ctx, &r) !=
							NSERROR_OK)
						return false;
				}
			}
			(void) k;
			(void) orect;
		}
	}

	/* backgrounds and borders for non-replaced inlines */
	if (box->style && box->type == BOX_INLINE && box->inline_end &&
			(html_redraw_box_has_background(box) ||
			border_top || border_right ||
			border_bottom || border_left)) {
		/* inline backgrounds and borders span other boxes and may
		 * wrap onto separate lines */
		struct box *ib;
		struct rect b; /* border edge rectangle */
		struct rect p; /* clipped rect */
		bool first = true;
		int ib_x;
		int ib_y = y;
		int ib_p_width;
		int ib_b_left, ib_b_right;

		b.x0 = x - border_left;
		b.x1 = x + padding_width + border_right;
		b.y0 = y - border_top;
		b.y1 = y + padding_height + border_bottom;

		p.x0 = b.x0 < r.x0 ? r.x0 : b.x0;
		p.x1 = b.x1 < r.x1 ? b.x1 : r.x1;
		p.y0 = b.y0 < r.y0 ? r.y0 : b.y0;
		p.y1 = b.y1 < r.y1 ? b.y1 : r.y1;
		for (ib = box; ib; ib = ib->next) {
			/* to get extents of rectangle(s) associated with
			 * inline, cycle though all boxes in inline, skipping
			 * over floats */
			if (ib->type == BOX_FLOAT_LEFT ||
					ib->type == BOX_FLOAT_RIGHT)
				continue;
			if (scale == 1.0) {
				ib_x = x_parent + ib->x;
				ib_y = y_parent + ib->y;
				ib_p_width = ib->padding[LEFT] + ib->width +
						ib->padding[RIGHT];
				ib_b_left = ib->border[LEFT].width;
				ib_b_right = ib->border[RIGHT].width;
			} else {
				ib_x = (x_parent + ib->x) * scale;
				ib_y = (y_parent + ib->y) * scale;
				ib_p_width = (ib->padding[LEFT] + ib->width +
						ib->padding[RIGHT]) * scale;
				ib_b_left = ib->border[LEFT].width * scale;
				ib_b_right = ib->border[RIGHT].width * scale;
			}

			if ((ib->flags & NEW_LINE) && ib != box) {
				/* inline element has wrapped, plot background
				 * and borders */
				if (!html_redraw_inline_background(
						x, y, box, scale, &p, b,
						first, false,
						&current_background_color,
						&html->unit_len_ctx, ctx))
					return false;
				/* restore previous graphics window */
				if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
					return false;
				if (!html_redraw_inline_borders(box, b, &r,
						scale, first, false, ctx))
					return false;
				/* reset coords */
				b.x0 = ib_x - ib_b_left;
				b.y0 = ib_y - border_top - padding_top;
				b.y1 = ib_y + padding_height - padding_top +
						border_bottom;

				p.x0 = b.x0 < r.x0 ? r.x0 : b.x0;
				p.y0 = b.y0 < r.y0 ? r.y0 : b.y0;
				p.y1 = b.y1 < r.y1 ? b.y1 : r.y1;

				first = false;
			}

			/* increase width for current box */
			b.x1 = ib_x + ib_p_width + ib_b_right;
			p.x1 = b.x1 < r.x1 ? b.x1 : r.x1;

			if (ib == box->inline_end)
				/* reached end of BOX_INLINE span */
				break;
		}
		/* plot background and borders for last rectangle of
		 * the inline */
		if (!html_redraw_inline_background(x, ib_y, box, scale, &p, b,
				first, true, &current_background_color,
				&html->unit_len_ctx, ctx))
			return false;
		/* restore previous graphics window */
		if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;
		if (!html_redraw_inline_borders(box, b, &r, scale, first, true,
				ctx))
			return false;

	}

	/* Debug outlines */
	if (html_redraw_debug) {
		int margin_left, margin_right;
		int margin_top, margin_bottom;
		if (scale == 1.0) {
			/* avoid trivial fp maths */
			margin_left = box->margin[LEFT];
			margin_top = box->margin[TOP];
			margin_right = box->margin[RIGHT];
			margin_bottom = box->margin[BOTTOM];
		} else {
			margin_left = box->margin[LEFT] * scale;
			margin_top = box->margin[TOP] * scale;
			margin_right = box->margin[RIGHT] * scale;
			margin_bottom = box->margin[BOTTOM] * scale;
		}
		/* Content edge -- blue */
		rect.x0 = x + padding_left;
		rect.y0 = y + padding_top;
		rect.x1 = x + padding_left + width;
		rect.y1 = y + padding_top + height;
		if (ctx->plot->rectangle(ctx, plot_style_content_edge, &rect) != NSERROR_OK)
			return false;

		/* Padding edge -- red */
		rect.x0 = x;
		rect.y0 = y;
		rect.x1 = x + padding_width;
		rect.y1 = y + padding_height;
		if (ctx->plot->rectangle(ctx, plot_style_padding_edge, &rect) != NSERROR_OK)
			return false;

		/* Margin edge -- yellow */
		rect.x0 = x - border_left - margin_left;
		rect.y0 = y - border_top - margin_top;
		rect.x1 = x + padding_width + border_right + margin_right;
		rect.y1 = y + padding_height + border_bottom + margin_bottom;
		if (ctx->plot->rectangle(ctx, plot_style_margin_edge, &rect) != NSERROR_OK)
			return false;
	}

	/* clip to the padding edge for objects, or boxes with overflow hidden
	 * or scroll, unless it's the root element */
	if (box->parent != NULL) {
		bool need_clip = false;
		if (box->object || box->flags & IFRAME ||
				(overflow_x != CSS_OVERFLOW_VISIBLE &&
				 overflow_y != CSS_OVERFLOW_VISIBLE)) {
			r.x0 = x;
			r.y0 = y;
			r.x1 = x + padding_width;
			r.y1 = y + padding_height;
			if (r.x0 < clip->x0) r.x0 = clip->x0;
			if (r.y0 < clip->y0) r.y0 = clip->y0;
			if (clip->x1 < r.x1) r.x1 = clip->x1;
			if (clip->y1 < r.y1) r.y1 = clip->y1;
			if (r.x1 <= r.x0 || r.y1 <= r.y0) {
				return (!ctx->plot->group_end ||
					(ctx->plot->group_end(ctx) == NSERROR_OK));
			}
			need_clip = true;

		} else if (overflow_x != CSS_OVERFLOW_VISIBLE) {
			r.x0 = x;
			r.y0 = clip->y0;
			r.x1 = x + padding_width;
			r.y1 = clip->y1;
			if (r.x0 < clip->x0) r.x0 = clip->x0;
			if (clip->x1 < r.x1) r.x1 = clip->x1;
			if (r.x1 <= r.x0) {
				return (!ctx->plot->group_end ||
					(ctx->plot->group_end(ctx) == NSERROR_OK));
			}
			need_clip = true;

		} else if (overflow_y != CSS_OVERFLOW_VISIBLE) {
			r.x0 = clip->x0;
			r.y0 = y;
			r.x1 = clip->x1;
			r.y1 = y + padding_height;
			if (r.y0 < clip->y0) r.y0 = clip->y0;
			if (clip->y1 < r.y1) r.y1 = clip->y1;
			if (r.y1 <= r.y0) {
				return (!ctx->plot->group_end ||
					(ctx->plot->group_end(ctx) == NSERROR_OK));
			}
			need_clip = true;
		}

		if (need_clip &&
		    (box->type == BOX_BLOCK ||
		     box->type == BOX_INLINE_BLOCK ||
		     box->type == BOX_TABLE_CELL || box->object)) {
			if (ctx->plot->clip(ctx, &r) != NSERROR_OK)
				return false;
		}
	}

	/* text decoration */
	if ((box->type != BOX_TEXT) &&
	    box->style &&
	    css_computed_text_decoration(box->style) !=	CSS_TEXT_DECORATION_NONE) {
		if (!html_redraw_text_decoration(box, x_parent, y_parent,
				scale, current_background_color, html, ctx))
			return false;
	}

	if (box->node != NULL) {
		exc = dom_html_element_get_tag_type(box->node, &tag_type);
		if (exc != DOM_NO_ERR) {
			tag_type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
		}
	} else {
		tag_type = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	}

	if (box->object && width != 0 && height != 0) {
		struct content_redraw_data obj_data;
		struct rect fit_clip;
		bool fitted;
		bool object_ok;

		x_scrolled = x - scrollbar_get_offset(box->scroll_x) * scale;
		y_scrolled = y - scrollbar_get_offset(box->scroll_y) * scale;

		obj_data.x = x_scrolled + padding_left;
		obj_data.y = y_scrolled + padding_top;
		obj_data.width = width;
		obj_data.height = height;
		obj_data.background_colour = current_background_color;
		obj_data.scale = scale;
		obj_data.repeat_x = false;
		obj_data.repeat_y = false;

		fitted = html_redraw_object_fit(box, &obj_data, scale,
				&r, &fit_clip);
		if (fitted && ctx->plot->clip(ctx, &fit_clip) != NSERROR_OK)
			return false;

		if (content_get_type(box->object) == CONTENT_HTML) {
			obj_data.x /= scale;
			obj_data.y /= scale;
		}

		object_ok = content_redraw(box->object, &obj_data,
				fitted ? &fit_clip : &r, ctx);

		if (fitted && ctx->plot->clip(ctx, &r) != NSERROR_OK)
			return false;

		if (!object_ok) {
			/* Show image fail */
			/* Unicode (U+FFFC) 'OBJECT REPLACEMENT CHARACTER' */
			const char *obj = "\xef\xbf\xbc";
			int obj_width;
			int obj_x = x + padding_left;
			nserror res;

			rect.x0 = x + padding_left;
			rect.y0 = y + padding_top;
			rect.x1 = x + padding_left + width - 1;
			rect.y1 = y + padding_top + height - 1;
			res = ctx->plot->rectangle(ctx, plot_style_broken_object, &rect);
			if (res != NSERROR_OK) {
				return false;
			}

			res = guit->layout->width(plot_fstyle_broken_object,
						  obj,
						  sizeof(obj) - 1,
						  &obj_width);
			if (res != NSERROR_OK) {
				obj_x += 1;
			} else {
				obj_x += width / 2 - obj_width / 2;
			}

			if (ctx->plot->text(ctx,
					    plot_fstyle_broken_object,
					    obj_x, y + padding_top + (int)(height * 0.75),
					    obj, sizeof(obj) - 1) != NSERROR_OK)
				return false;
		}
	} else if (tag_type == DOM_HTML_ELEMENT_TYPE_CANVAS &&
		   box->node != NULL &&
		   box->flags & REPLACE_DIM) {
		/* Canvas to draw (legacy-Windows port: html/canvas2d.c) */
		struct bitmap *bitmap = NULL;
		struct canvas2d *cv = canvas2d_for_node(box->node, false);
		if (cv != NULL) {
			bitmap = canvas2d_bitmap(cv);
		}
		if (bitmap != NULL &&
		    ctx->plot->bitmap(ctx, bitmap, x + padding_left, y + padding_top,
				      width, height, current_background_color,
				      BITMAPF_NONE) != NSERROR_OK)
			return false;
	} else if (tag_type == DOM_HTML_ELEMENT_TYPE_AUDIO &&
		   box->node != NULL &&
		   box->flags & REPLACE_DIM) {
		/* <audio controls> (legacy-Windows port: html/media_ui.h) */
		if (!html_redraw_media_ui(box->node, x + padding_left,
				y + padding_top, width, height,
				&html->unit_len_ctx, box->style, ctx))
			return false;
	} else if (tag_type == DOM_HTML_ELEMENT_TYPE_VIDEO &&
		   box->node != NULL &&
		   box->flags & REPLACE_DIM) {
		/* <video> (legacy-Windows port: html/media_ui.h): the frame
		 * scaled to fit, then the controls along the bottom */
		struct media_video_slot *vs = media_video_find(box->node);
		bool controls = false;
		int bar;

		if (vs != NULL && vs->frame != NULL && vs->w > 0 &&
				vs->h > 0 && width > 0 && height > 0) {
			int dw = width, dh = (int)((long)width * vs->h / vs->w);
			if (dh > height) {
				dh = height;
				dw = (int)((long)height * vs->w / vs->h);
			}
			if (dw < 1)
				dw = 1;
			if (dh < 1)
				dh = 1;
			if (ctx->plot->bitmap(ctx, vs->frame,
					x + padding_left + (width - dw) / 2,
					y + padding_top + (height - dh) / 2,
					dw, dh, current_background_color,
					BITMAPF_NONE) != NSERROR_OK)
				return false;
		}
		if (dom_element_has_attribute(box->node,
				corestring_dom_controls, &controls) ==
				DOM_NO_ERR && controls) {
			bar = height < 2 * MEDIA_UI_VIDEO_BAR ? height :
				MEDIA_UI_VIDEO_BAR;
			if (!html_redraw_media_ui(box->node, x + padding_left,
					y + padding_top + height - bar, width,
					bar, &html->unit_len_ctx, box->style,
					ctx))
				return false;
		}
	} else if (box->iframe) {
		/* Offset is passed to browser window redraw unscaled */
		browser_window_redraw(box->iframe,
				x + padding_left,
				y + padding_top, &r, ctx);

	} else if (box->gadget && (box->gadget->type == GADGET_CHECKBOX ||
			box->gadget->type == GADGET_RADIO) &&
			css_computed_appearance(box->style) ==
					CSS_APPEARANCE_NONE) {
		/* appearance: none, so only the author's CSS is drawn */

	} else if (box->gadget && box->gadget->type == GADGET_SELECT &&
			css_computed_appearance(box->style) !=
					CSS_APPEARANCE_NONE) {
		/* The drop-down arrow, in the right padding default.css
		 * leaves for it.  (select is replaced, so ::after is never
		 * generated for it.) */
		int pad_right = padding_width - padding_left - width;
		int s = pad_right - 6;
		int p[6];
		css_color col;
		plot_style_t arrow = { 0 };

		if (s > height / 2)
			s = height / 2;
		if (s >= 4) {
			int ax = x + padding_left + width +
					(pad_right - s) / 2;
			int ay = y + padding_top + (height - s / 2) / 2;

			css_computed_color(box->style, &col);
			arrow.fill_type = PLOT_OP_TYPE_SOLID;
			arrow.fill_colour = nscss_color_to_ns(col);
			p[0] = ax;
			p[1] = ay;
			p[2] = ax + s;
			p[3] = ay;
			p[4] = ax + s / 2;
			p[5] = ay + s / 2;
			if (ctx->plot->polygon(ctx, &arrow, p, 3) !=
					NSERROR_OK)
				return false;
		}

		/* and the selected option's text */
		if (!html_redraw_box_children(html, box, x_parent, y_parent, &r,
				scale, current_background_color, ctx))
			return false;

	} else if (box->gadget && box->gadget->type == GADGET_CHECKBOX) {
		if (!html_redraw_checkbox(x + padding_left, y + padding_top,
				width, height, box->gadget->selected, ctx))
			return false;

	} else if (box->gadget && box->gadget->type == GADGET_RADIO) {
		if (!html_redraw_radio(x + padding_left, y + padding_top,
				width, height, box->gadget->selected, ctx))
			return false;

	} else if (box->gadget && box->gadget->type == GADGET_FILE) {
		if (!html_redraw_file(x + padding_left, y + padding_top,
				width, height, box, scale,
				current_background_color, &html->unit_len_ctx, ctx))
			return false;

	} else if (box->gadget &&
			(box->gadget->type == GADGET_TEXTAREA ||
			box->gadget->type == GADGET_PASSWORD ||
			box->gadget->type == GADGET_TEXTBOX)) {
		textarea_redraw(box->gadget->data.text.ta, x, y,
				current_background_color, scale, &r, ctx);

	} else if (box->text) {
		if (!html_redraw_text_box(html, box, x, y, &r, scale,
				current_background_color, ctx))
			return false;

	} else {
		if (!html_redraw_box_children(html, box, x_parent, y_parent, &r,
				scale, current_background_color, ctx))
			return false;
	}

	if (box->type == BOX_BLOCK || box->type == BOX_INLINE_BLOCK ||
			box->type == BOX_TABLE_CELL || box->type == BOX_INLINE)
		if (ctx->plot->clip(ctx, clip) != NSERROR_OK)
			return false;

	/* list marker */
	if (box->list_marker) {
		if (!html_redraw_box(html, box->list_marker,
				x_parent + box->x -
				scrollbar_get_offset(box->scroll_x),
				y_parent + box->y -
				scrollbar_get_offset(box->scroll_y),
				clip, scale, current_background_color, ctx))
			return false;
	}

	/* scrollbars */
	if (((box->style && box->type != BOX_BR &&
	      box->type != BOX_TABLE && box->type != BOX_INLINE &&
	      (box->gadget == NULL || box->gadget->type != GADGET_TEXTAREA) &&
	      (overflow_x == CSS_OVERFLOW_SCROLL ||
	       overflow_x == CSS_OVERFLOW_AUTO ||
	       overflow_y == CSS_OVERFLOW_SCROLL ||
	       overflow_y == CSS_OVERFLOW_AUTO)) ||
	     (box->object && content_get_type(box->object) ==
	      CONTENT_HTML)) && box->parent != NULL) {
		nserror res;
		bool has_x_scroll = (overflow_x == CSS_OVERFLOW_SCROLL);
		bool has_y_scroll = (overflow_y == CSS_OVERFLOW_SCROLL);

		has_x_scroll |= (overflow_x == CSS_OVERFLOW_AUTO) &&
				box_hscrollbar_present(box);
		has_y_scroll |= (overflow_y == CSS_OVERFLOW_AUTO) &&
				box_vscrollbar_present(box);

		res = box_handle_scrollbars((struct content *)html,
					    box, has_x_scroll, has_y_scroll);
		if (res != NSERROR_OK) {
			NSLOG(netsurf, INFO, ("%s", messages_get_errorcode(res)));
			return false;
		}

		if (box->scroll_x != NULL)
			scrollbar_redraw(box->scroll_x,
					x_parent + box->x,
					y_parent + box->y + box->padding[TOP] +
					box->height + box->padding[BOTTOM] -
					SCROLLBAR_WIDTH, clip, scale, ctx);
		if (box->scroll_y != NULL)
			scrollbar_redraw(box->scroll_y,
					x_parent + box->x + box->padding[LEFT] +
					box->width + box->padding[RIGHT] -
					SCROLLBAR_WIDTH,
					y_parent + box->y, clip, scale, ctx);
	}

	if (box->type == BOX_BLOCK || box->type == BOX_INLINE_BLOCK ||
	    box->type == BOX_TABLE_CELL || box->type == BOX_INLINE) {
		if (ctx->plot->clip(ctx, clip) != NSERROR_OK)
			return false;
	}

	return ((!plot->group_end) || (ctx->plot->group_end(ctx) == NSERROR_OK));
}

/**
 * Draw a CONTENT_HTML using the current set of plotters (plot).
 *
 * \param  c	 content of type CONTENT_HTML
 * \param  data	 redraw data for this content redraw
 * \param  clip	 current clip region
 * \param  ctx	 current redraw context
 * \return true if successful, false otherwise
 *
 * x, y, clip_[xy][01] are in target coordinates.
 */

bool html_redraw(struct content *c, struct content_redraw_data *data,
		const struct rect *clip, const struct redraw_context *ctx)
{
	html_content *html = (html_content *) c;
	struct box *box;
	bool result = true;
	bool select, select_only;
	plot_style_t pstyle_fill_bg = { 0 };
		pstyle_fill_bg.fill_type = PLOT_OP_TYPE_SOLID;
		pstyle_fill_bg.fill_colour = data->background_colour;


	box = html->layout;
	assert(box);

	html_redraw_effects_begin();

	/* The select menu needs special treating because, when opened, it
	 * reaches beyond its layout box.
	 */
	select = false;
	select_only = false;
	if (ctx->interactive && html->visible_select_menu != NULL) {
		struct form_control *control = html->visible_select_menu;
		select = true;
		/* check if the redraw rectangle is completely inside of the
		   select menu */
		select_only = form_clip_inside_select_menu(control,
				data->scale, clip);
	}

	if (!select_only) {
		/* clear to background colour */
		result = (ctx->plot->clip(ctx, clip) == NSERROR_OK);

		if (html->background_colour != NS_TRANSPARENT)
			pstyle_fill_bg.fill_colour = html->background_colour;

		/* The canvas must be cleared to an opaque colour. A page
		 * background with alpha (rgba) was plotted as a blend over
		 * whatever was on screen, which after a scroll is the old
		 * page: faded copies of earlier text everywhere
		 * (macintoshrepository.org, Yahoo). Composite it over the
		 * browser's own background first. */
		if ((pstyle_fill_bg.fill_colour & 0xff000000) != 0) {
			colour fg = pstyle_fill_bg.fill_colour;
			colour bg = data->background_colour;
			unsigned int a = 255 - ((fg >> 24) & 0xff);
			unsigned int k = 255 - a;
			colour out = 0;
			int sh;

			for (sh = 0; sh < 24; sh += 8) {
				unsigned int cf = (fg >> sh) & 0xff;
				unsigned int cb = (bg >> sh) & 0xff;
				out |= (colour)(((cf * a + cb * k) / 255) & 0xff)
						<< sh;
			}
			pstyle_fill_bg.fill_colour = out;
		}

		result &= (ctx->plot->rectangle(ctx, &pstyle_fill_bg, clip) == NSERROR_OK);

		redraw_depth++;
		result &= html_redraw_box(html, box, data->x, data->y, clip,
				data->scale, pstyle_fill_bg.fill_colour, ctx);
		redraw_depth--;
		/* outlines over everything (an iframe's page paints its
		 * own inside the outer page's redraw: the outermost flushes) */
		if (redraw_depth == 0) {
			result &= outline_flush();
			result &= (ctx->plot->clip(ctx, clip) == NSERROR_OK);
		}
	}

	if (select) {
		int menu_x, menu_y;
		box = html->visible_select_menu->box;
		box_coords(box, &menu_x, &menu_y);

		menu_x -= box->border[LEFT].width;
		menu_y += box->height + box->border[BOTTOM].width +
				box->padding[BOTTOM] + box->padding[TOP];
		result &= form_redraw_select_menu(html->visible_select_menu,
				data->x + menu_x, data->y + menu_y,
				data->scale, clip, ctx);
	}

	html_redraw_effects_end();

	return result;

}
