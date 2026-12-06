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
  * Font handling in Haru pdf documents (implementation).
  *
  * NetSurf port: rewritten for the current layout table.  Text is measured
  * from per-character widths in one document kept for the job, where this made
  * and freed a whole PDF document for every word.  Text is converted from
  * UTF-8 to WinAnsi, which is what the base 14 fonts have.
  *
  * The page is laid out in CSS pixels and drawn in points at a scale of 0.75.
  * The core has already scaled a font's size by that when it plots, and sizes
  * are in points, so size * 4/3 is the size in pixels when measuring and the
  * size in points when drawing.
  */

#include "utils/config.h"
#ifdef WITH_PDF_EXPORT

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <hpdf.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/utf8.h"
#include "netsurf/layout.h"
#include "netsurf/plot_style.h"
#include "desktop/font_haru.h"

/** The document that metrics come from */
static HPDF_Doc metrics_doc;

/** The Unicode characters of WinAnsi's 0x80 to 0x9F */
static const unsigned short winansi_c1[32] = {
	0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
	0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
	0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
	0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178
};

/** The WinAnsi byte for a character, '?' if it has none */
static unsigned char unicode_to_winansi(uint32_t c)
{
	unsigned int i;

	if (c == 0xA0) {
		return ' ';
	}
	if ((c >= 0x20 && c < 0x7F) || (c >= 0xA1 && c <= 0xFF)) {
		return (unsigned char)c;
	}
	for (i = 0; i < 32; i++) {
		if (winansi_c1[i] != 0 && winansi_c1[i] == c) {
			return (unsigned char)(0x80 + i);
		}
	}
	return '?';
}

/* exported interface documented in desktop/font_haru.h */
char *haru_nsfont_to_winansi(const char *string, size_t length)
{
	char *out = malloc(length + 1);
	size_t i = 0;
	size_t n = 0;

	if (out == NULL) {
		return NULL;
	}
	while (i < length) {
		out[n++] = (char)unicode_to_winansi(
				utf8_to_ucs4(string + i, length - i));
		i = utf8_next(string, length, i);
	}
	out[n] = '\0';
	return out;
}

/** The name of the base 14 font for a style */
static void font_name(const plot_font_style_t *fstyle, char *name)
{
	bool roman = false;
	bool bold = (fstyle->weight >= 600);
	bool italic = (fstyle->flags & (FONTF_ITALIC | FONTF_OBLIQUE)) != 0;

	switch (fstyle->family) {
	case PLOT_FONT_FAMILY_MONOSPACE:
		strcpy(name, "Courier");
		break;
	case PLOT_FONT_FAMILY_SANS_SERIF:
		strcpy(name, "Helvetica");
		break;
	default:
		strcpy(name, "Times");
		roman = true;
		break;
	}
	if (bold || italic) {
		strcat(name, "-");
	}
	if (bold) {
		strcat(name, "Bold");
	}
	if (italic) {
		strcat(name, roman ? "Italic" : "Oblique");
	}
	if (roman && !bold && !italic) {
		strcat(name, "-Roman");
	}
}

/** The size for a style: see the top of this file */
static HPDF_REAL font_size(const plot_font_style_t *fstyle)
{
	HPDF_REAL size = (HPDF_REAL)fstyle->size * 4 / 3 / PLOT_STYLE_SCALE;

	return (size > HPDF_MAX_FONTSIZE) ? HPDF_MAX_FONTSIZE : size;
}

static void error_handler(HPDF_STATUS error_no, HPDF_STATUS detail_no,
		void *user_data)
{
	(void)user_data;
	NSLOG(netsurf, INFO, ("font_haru error_no=%x detail_no=%d",
	      (HPDF_UINT)error_no, (HPDF_UINT)detail_no));
}

/** A font to measure a style with */
static HPDF_Font metrics_font(const plot_font_style_t *fstyle)
{
	char name[50];

	if (metrics_doc == NULL) {
		metrics_doc = HPDF_New(error_handler, NULL);
		if (metrics_doc == NULL) {
			return NULL;
		}
	}
	font_name(fstyle, name);
	return HPDF_GetFont(metrics_doc, name, "WinAnsiEncoding");
}

/** The width of a character in thousandths of the font size */
static HPDF_INT char_width(HPDF_Font font, uint32_t c)
{
	return HPDF_Font_GetUnicodeWidth(font,
			(unicode_to_winansi(c) == '?') ? '?' :
			(HPDF_UNICODE)c);
}

/** Measure a string in layout pixels */
static nserror haru_width(const plot_font_style_t *fstyle,
		const char *string, size_t length, int *width)
{
	HPDF_Font font;
	double total = 0;
	size_t i = 0;

	*width = 0;
	if (length == 0) {
		return NSERROR_OK;
	}
	font = metrics_font(fstyle);
	if (font == NULL) {
		return NSERROR_NOMEM;
	}
	while (i < length) {
		total += char_width(font, utf8_to_ucs4(string + i, length - i));
		i = utf8_next(string, length, i);
	}
	/* rounded up, so that neighbouring words can't touch */
	*width = (int)ceil(total * font_size(fstyle) / 1000);
	return NSERROR_OK;
}

/** Find how much of a string fits in a width */
static nserror haru_position(const plot_font_style_t *fstyle,
		const char *string, size_t length, int x,
		size_t *char_offset, int *actual_x)
{
	HPDF_Font font;
	HPDF_REAL scale;
	double total = 0;
	size_t i = 0;

	*char_offset = 0;
	*actual_x = 0;
	if (length == 0 || x < 1) {
		return NSERROR_OK;
	}
	font = metrics_font(fstyle);
	if (font == NULL) {
		return NSERROR_NOMEM;
	}
	scale = font_size(fstyle) / 1000;
	while (i < length) {
		double w = char_width(font,
				      utf8_to_ucs4(string + i, length - i));

		if ((total + w) * scale > x) {
			break;
		}
		total += w;
		i = utf8_next(string, length, i);
	}
	*char_offset = i;
	*actual_x = (int)ceil(total * scale);
	return NSERROR_OK;
}

const struct gui_layout_table haru_nsfont = {
	/* .width = */ haru_width,
	/* .position = */ haru_position,
	/* .split = */ NULL
};

/* exported interface documented in desktop/font_haru.h */
void haru_nsfont_finish(void)
{
	if (metrics_doc != NULL) {
		HPDF_Free(metrics_doc);
		metrics_doc = NULL;
	}
}

/* exported interface documented in desktop/font_haru.h */
bool haru_nsfont_apply_style(const plot_font_style_t *fstyle,
		HPDF_Doc doc, HPDF_Page page,
		HPDF_Font *font, HPDF_REAL *size)
{
	char name[50];

	(void)page;
	font_name(fstyle, name);
	*size = font_size(fstyle);
	*font = HPDF_GetFont(doc, name, "WinAnsiEncoding");
	return (*font != NULL) && (*size > 0);
}

#endif /* WITH_PDF_EXPORT */
