/*
 * Copyright 2008 Adam Blokus <adamblokus@gmail.com>
 * Copyright 2009 John Tytgat <joty@netsurf-browser.org>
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

 /** \file
  * Font handling in Haru pdf documents (interface).
  */

#ifndef _NETSURF_DESKTOP_FONT_HARU_H_
#define _NETSURF_DESKTOP_FONT_HARU_H_

#include <stddef.h>
#include <hpdf.h>

#include "netsurf/plot_style.h"

/**
 * Text measurement to the fonts of a PDF.  There is no split: the frontend's
 * builds that from these.
 */
extern const struct gui_layout_table haru_nsfont;

/**
 * Get the font and size for a style.
 *
 * \param fstyle The style.
 * \param doc The document that will use the font.
 * \param page The page.
 * \param font Updated to the font.
 * \param size Updated to the size.
 * \return true if the text can be drawn.
 */
bool haru_nsfont_apply_style(const plot_font_style_t *fstyle,
		HPDF_Doc doc, HPDF_Page page,
		HPDF_Font *font, HPDF_REAL *size);

/**
 * Convert UTF-8 text to the encoding of the base 14 fonts.
 *
 * \param string The text.
 * \param length Its length in bytes.
 * \return The converted string, for free(), or NULL.
 */
char *haru_nsfont_to_winansi(const char *string, size_t length);

/**
 * Release what measuring text keeps, when a document is finished.
 */
void haru_nsfont_finish(void);

#endif
