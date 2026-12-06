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
 * (legacy-Windows port), for layout's overflow and for redraw.
 */

#ifndef NETSURF_HTML_TRANSFORM_H
#define NETSURF_HTML_TRANSFORM_H

#include <stdbool.h>
#include <libcss/libcss.h>

struct plot_layer;

/**
 * A box's transform as an affine matrix about the middle of its border box
 * (the default transform-origin), in CSS px from the border box's top left:
 * x' = m[0]x + m[2]y + m[4], y' = m[1]x + m[3]y + m[5].
 *
 * \param bw, bh  the border box's size, for percentages and the origin
 * \return false if there is no transform (or only the identity)
 */
bool html_transform_matrix(const css_unit_ctx *unit_len_ctx,
		const css_computed_style *style, float bw, float bh, float m[6]);

/**
 * A box's filter as the colour matrix, opacity and blur of a plot_layer
 * (blur in CSS px times scale).
 *
 * \return false if there is no filter that changes anything
 */
bool html_filter_layer(const css_unit_ctx *unit_len_ctx,
		const css_computed_style *style, float scale,
		struct plot_layer *layer);

#endif
