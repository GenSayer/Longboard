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
 */

#ifndef NETSURF_HTML_REDRAW_EFFECTS_H
#define NETSURF_HTML_REDRAW_EFFECTS_H

#include "netsurf/types.h"

struct box;
struct rect;
struct redraw_context;
struct html_content;

/** The background colour (and gradient) was drawn: don't fill it again */
#define HTML_EFFECTS_DREW_COLOUR	1
/** Rounded borders were drawn: don't draw the square ones */
#define HTML_EFFECTS_DREW_BORDERS	2

/**
 * Draw what goes under a box's content: outer shadows, then, when the box
 * has round corners or a gradient, its background colour, gradient and
 * (round corners only) borders.
 *
 * \param x, y, w, h  The border box on screen
 * \param bg_colour   Updated with the background colour drawn
 * \return HTML_EFFECTS_DREW_* flags
 */
unsigned html_redraw_effects_under(const struct html_content *html,
		struct box *box, struct box *bg_box,
		int x, int y, int w, int h, const struct rect *clip,
		float scale, colour *bg_colour,
		const struct redraw_context *ctx);

/**
 * Draw inset shadows, over the background.
 */
bool html_redraw_effects_over(const struct html_content *html,
		struct box *box, int x, int y, int w, int h,
		const struct rect *clip, float scale,
		const struct redraw_context *ctx);

/**
 * Bracket each html_redraw().  Effect bitmaps outlive the plot calls,
 * because the knockout plotter (thumbnails) draws them only when it is
 * flushed, after the redraw; the outermost begin frees the last ones.
 */
void html_redraw_effects_begin(void);
void html_redraw_effects_end(void);

/**
 * Free malloc'd memory (such as plotted text) once it is safe to
 */
void html_redraw_effects_keep_mem(void *mem);

#endif
