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
 * Vim-style keys and link hints.
 */

#ifndef NETSURF_WIN32LEGACY_VIMKEYS_H
#define NETSURF_WIN32LEGACY_VIMKEYS_H

struct gui_window;

/**
 * Handle a character the page did not take.
 *
 * \return true if it was a vim key, or typed while hints show
 */
bool nsws_vim_key(struct gui_window *gw, HWND hwnd, uint32_t key);

/** Whether link hints are showing, so keys go to them first */
bool nsws_vim_hints_active(struct gui_window *gw);

/** Draw link hints over the page, after it is painted */
void nsws_vim_paint(struct gui_window *gw, HDC hdc);

#endif
