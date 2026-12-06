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
 * The Fullscreen API's link to the front end (legacy-Windows port).
 *
 * A page's requestFullscreen() asks the front end to show only the page,
 * filling the screen; when the user leaves that (Esc, F11), the front end
 * calls ns_fullscreen_exited(), and the page's next script tick fires
 * fullscreenchange (in the page's own context: browser_window_exec runs
 * code elsewhere, without the page's state).
 */

#ifndef NETSURF_JAVASCRIPT_FULLSCREEN_H
#define NETSURF_JAVASCRIPT_FULLSCREEN_H

#include <stdbool.h>

struct browser_window;

struct ns_fullscreen_table {
	/** show only bw's page, filling the screen (on), or go back;
	 * false if that can't be done */
	bool (*set)(struct browser_window *bw, bool on);
};

/** set by the front end, NULL where it has no fullscreen */
extern const struct ns_fullscreen_table *ns_fullscreen;

/** the user took bw's page out of fullscreen */
void ns_fullscreen_exited(struct browser_window *bw);

#endif
