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
 * Print and print preview.
 */

#ifndef NETSURF_WINDOWS_PRINT_H
#define NETSURF_WINDOWS_PRINT_H

struct gui_window;

/** Ask for a printer and print the window's page */
void nsws_print(struct gui_window *gw);

/** Show the window's page as it would print */
void nsws_print_preview(struct gui_window *gw);

/**
 * Save the window's page as a PDF.
 *
 * \param gw The window.
 * \param path The file to write.
 * \return true if the file was written.
 */
bool nsws_save_pdf(struct gui_window *gw, const char *path);

/** Whether a print or preview is running, so no window may close */
bool nsws_print_is_busy(void);

#endif
