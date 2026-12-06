/*
 * Copyright 2007 Daniel Silverstone <dsilvers@digital-scurf.org>
 * Copyright 2007 Rob Kendrick <rjek@netsurf-browser.org>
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

#ifndef _NETSURF_UTILS_USERAGENT_H_
#define _NETSURF_UTILS_USERAGENT_H_

/** Retrieve the core user agent for this release.
 *
 * The string returned can be relied upon to exist for the duration of
 * the execution of the program. There is no need to copy it.
 */
const char * user_agent_string(void);

/** The user agent to send to a host.
 *
 * The user_agent option when it is set; otherwise NetSurf's own, except
 * for the few sites that need another to work (a table from MacSurf).
 * Use the result at once: a changed option frees the string it came from.
 *
 * \param host  the host name, or NULL
 */
const char * user_agent_for_host(const char *host);

/** Fixed user agents offered by front ends' user agent menus.
 *
 * \param i      index from 0
 * \param label  updated to a short name for menus
 * \return the user agent, NULL for "NetSurf's own" (index 0), or NULL with
 *         *label NULL past the end of the list
 */
const char * user_agent_preset(int i, const char **label);

/** Free any memory allocated for the user_agent_string
 *
 * After calling this, the value returned by \ref user_agent_string()
 * is to be considered invalid.
 */
void free_user_agent_string(void);

#endif
