/*
 * Copyright 2009 Mark Benjamin <netsurf-browser.org.MarkBenjamin@dfgh.net>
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

#ifndef _NETSURF_WINDOWS_DOWNLOAD_H_
#define _NETSURF_WINDOWS_DOWNLOAD_H_

extern struct gui_download_table *win32_download_table;

typedef enum {
       DOWNLOAD_NONE,
       DOWNLOAD_WORKING,
       DOWNLOAD_ERROR,
       DOWNLOAD_COMPLETE,
       DOWNLOAD_CANCELED
} download_status;

struct nsurl;

/**
 * Show the Downloads window.
 *
 * \param owner The window it was asked for from, or NULL.
 */
void nsws_download_show(HWND owner);

/**
 * Set where the next download of a url goes, in place of the usual place.
 *
 * \param url The url that will be downloaded.
 * \param path The file to write.
 */
void nsws_download_set_next_path(struct nsurl *url, const char *path);

/**
 * Close the Downloads window and everything in it at exit.
 */
void nsws_download_finalise(void);

#endif
