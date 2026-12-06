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

#ifndef _NETSURF_WINDOWS_PREFS_H_
#define _NETSURF_WINDOWS_PREFS_H_

/**
 * open the preferences dialog and respond to user.
 *
 * \param current_url the page shown, for Use Current Page, or NULL
 */
void nsws_prefs_dialog_init(HINSTANCE hinst, HWND parent,
			    const char *current_url);

/**
 * Add Tools > User Agent to a main menu, after Vim Keys.
 */
void nsws_ua_menu_add(HMENU mainmenu);

/**
 * Tick the user agent in use in Tools > User Agent.
 */
void nsws_ua_menu_check(HMENU mainmenu);

/**
 * Act on a Tools > User Agent command.
 *
 * \return true if the user agent changed (the page wants a reload)
 */
bool nsws_ua_command(HINSTANCE hinst, HWND parent, int id);

/**
 * Switch to the next fixed user agent (vim key), after the last back to
 * NetSurf's own; a custom one goes back to NetSurf's own.
 *
 * \return the new one's menu label
 */
const char *nsws_ua_cycle(void);

/**
 * Save the users preferances.
 */
nserror nsws_prefs_save(void);

#endif
