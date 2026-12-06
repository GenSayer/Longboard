/*
 * Copyright 2026 The NetSurf legacy-Windows port contributors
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

/**
 * \file
 * Web Notifications: what the front end provides (legacy-Windows port).
 */

#ifndef NETSURF_JAVASCRIPT_NOTIFY_H
#define NETSURF_JAVASCRIPT_NOTIFY_H

#include <stdbool.h>

struct ns_notify_table {
	/** show notification \a id (UTF-8 title and body); false if not */
	bool (*show)(int id, const char *title, const char *body);
	/** take it away */
	void (*close)(int id);
	/** ask the user whether \a origin may show notifications */
	bool (*ask)(const char *origin);
};

/** set by the front end; NULL: no notifications */
extern const struct ns_notify_table *ns_notify;

/** the front end: notification \a id was clicked (true) or went away */
void ns_notify_event(int id, bool clicked);

#endif
