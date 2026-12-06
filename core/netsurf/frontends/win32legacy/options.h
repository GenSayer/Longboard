/*
 * Copyright 2016 Vincent Sanders <vince@netsurf-browser.org>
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

#ifndef _NETSURF_WIN32_OPTIONS_H_
#define _NETSURF_WIN32_OPTIONS_H_

/* currently nothing here */

#endif

/* vim-style keys (j k gg G H L r f...) when the page doesn't take them */
NSOPTION_BOOL(vim_keys, true)

/* load @font-face web fonts (off by default on Windows 9x, where
 * registering them stopped other text drawing on html5test.com) */
NSOPTION_BOOL(web_fonts, true)
/* Text smoothing: 0 as the system says (ClearType where it is on),
 * 1 greyscale, 2 none.  The wpt runner uses 1: ClearType fringes spill a
 * pixel past glyph edges, which reference images don't have. */
NSOPTION_INTEGER(text_smoothing, 0)

/* location to download files to */
NSOPTION_STRING(downloads_directory, NULL)

/* where to store URL database */
NSOPTION_STRING(url_file, NULL)

/* path to save hotlist file */
NSOPTION_STRING(hotlist_path, NULL)
