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
 * Web fonts from @font-face rules.
 */

#ifndef NETSURF_HTML_FONT_FACE_H
#define NETSURF_HTML_FONT_FACE_H

struct html_content;

/**
 * Start fetching the @font-face fonts a page's stylesheets name.  The page
 * is reformatted as each arrives.
 */
void html_font_faces_scan(struct html_content *c);

/** The page is going: don't reformat it for fonts any more. */
void html_font_faces_forget(struct html_content *c);

/** How many web fonts are still being fetched (document.fonts.ready). */
int html_font_faces_pending(void);

#endif
