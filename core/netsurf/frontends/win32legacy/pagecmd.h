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
 * Commands that act on the page in a window.
 */

#ifndef NETSURF_WINDOWS_PAGECMD_H
#define NETSURF_WINDOWS_PAGECMD_H

struct gui_window;

#define NSWS_SAVE_PAGE 0
#define NSWS_SAVE_TEXT 1
#define NSWS_SAVE_PDF 2

extern struct gui_search_table *win32_search_table;

/** Add the window's page to the bookmarks */
void nsws_cmd_add_bookmark(struct gui_window *gw);

/** Choose a local file and open it in the window */
void nsws_cmd_open_file(struct gui_window *gw);

/** Show the find dialog for the window */
void nsws_cmd_find(struct gui_window *gw);

/** Find the next or previous match, or show the dialog if there is no search */
void nsws_cmd_find_again(struct gui_window *gw, bool backwards);

/** Show the page's source in a new window */
void nsws_cmd_view_source(struct gui_window *gw);

/**
 * Ask where to save the page, and save it.
 *
 * \param gw The window.
 * \param format The format to offer first: an NSWS_SAVE_ value.
 */
void nsws_cmd_save_page(struct gui_window *gw, int format);

/**
 * Show the context menu for a point in the drawing area.
 *
 * \param gw The window.
 * \param x X position in the drawing area.
 * \param y Y position in the drawing area.
 */
void nsws_cmd_context_menu(struct gui_window *gw, int x, int y);

/**
 * Carry out a command from the context menu.
 *
 * \return true if \a id was a context menu command.
 */
bool nsws_cmd_context_command(struct gui_window *gw, int id);

/** A window is going away: drop anything that refers to it */
void nsws_cmd_window_gone(struct gui_window *gw);

/** Release everything at exit */
void nsws_cmd_finalise(void);

#endif
