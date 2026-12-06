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

/**
 * \file
 * This is The win32 API about dialog implementation.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include <stdio.h>

#include "utils/config.h"

#include <windows.h>

#include "utils/log.h"
#include "utils/messages.h"
#include "desktop/version.h"

#include "win32legacy/gui.h"
#include "win32legacy/window.h"
#include "win32legacy/about.h"
#include "win32legacy/resourceid.h"

#include "windbg.h"

/**
 * legacy-Windows port: the messages are UTF-8 and the dialog is ANSI, so
 * the copyright sign showed as two characters.  Characters up to U+00FF
 * become their Latin-1 (Windows-1252) bytes; anything else becomes '?'.
 */
static void about_utf8_to_latin1(char *s)
{
	unsigned char *r = (unsigned char *) s, *w = (unsigned char *) s;

	while (*r != 0) {
		if (*r < 0x80) {
			*w++ = *r++;
		} else if ((*r & 0xE0) == 0xC0 && (r[1] & 0xC0) == 0x80) {
			unsigned int c = ((r[0] & 0x1Fu) << 6) | (r[1] & 0x3Fu);
			*w++ = (unsigned char) (c <= 0xFF ? c : '?');
			r += 2;
		} else {
			/* a longer sequence: skip its continuation bytes */
			r++;
			while ((*r & 0xC0) == 0x80)
				r++;
			*w++ = '?';
		}
	}
	*w = 0;
}

/**
 * Initialize the about dialog text fields
 */
static BOOL init_about_dialog(HWND hwnd)
{
	char ver_str[384];
	HWND dlg_itm;
	HFONT hFont;

	dlg_itm = GetDlgItem(hwnd, IDC_ABOUT_VERSION);
	if (dlg_itm != NULL) {

		hFont=CreateFont (26, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "Arial");
		if (hFont != NULL) {
			NSLOG(netsurf, INFO, ("Setting font object"));
			SendMessage(dlg_itm, WM_SETFONT, (WPARAM)hFont, 0);
		}

		/* legacy-Windows port: Longboard's version; NetSurf's is
		 * on the line below the description */
		snprintf(ver_str, sizeof(ver_str), "%s %s",
			 LONGBOARD_NAME, LONGBOARD_VERSION);

		SendMessage(dlg_itm, WM_SETTEXT, 0, (LPARAM)ver_str);
	}

	/* legacy-Windows port: what it is based on, with NetSurf's version */
	dlg_itm = GetDlgItem(hwnd, IDC_ABOUT_TEXT);
	if (dlg_itm != NULL) {
		snprintf(ver_str, sizeof(ver_str), "Based on NetSurf %s",
			 netsurf_version);
		SendMessage(dlg_itm, WM_SETTEXT, 0, (LPARAM)ver_str);
	}

	dlg_itm = GetDlgItem(hwnd, IDC_ABOUT_COPYRIGHT);
	if (dlg_itm != NULL) {
		/* legacy-Windows port: NetSurf's notice, then Longboard's
		 * (UTF-8, like the messages; converted below) */
		snprintf(ver_str, sizeof(ver_str), "%s\r\n"
			 LONGBOARD_NAME " \xC2\xA9 2026 GenSayer",
			 messages_get("NetSurfCopyright"));

		about_utf8_to_latin1(ver_str);
		SendMessage(dlg_itm, WM_SETTEXT, 0, (LPARAM)ver_str);
	}

	return TRUE;
}

/**
 * destroy resources used to create about dialog
 */
static BOOL destroy_about_dialog(HWND hwnd)
{
	HWND dlg_itm;
	HFONT hFont;

	dlg_itm = GetDlgItem(hwnd, IDC_ABOUT_VERSION);
	if (dlg_itm != NULL) {
		hFont = (HFONT)SendMessage(dlg_itm, WM_GETFONT, 0, 0);
		if (hFont != NULL) {
			NSLOG(netsurf, INFO, ("Destroyed font object"));
			DeleteObject(hFont); 	
		}
	}
		
	return TRUE;

}

static INT_PTR CALLBACK 
nsws_about_event_callback(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{

	LOG_WIN_MSG(hwnd, msg, wparam, lparam);

	switch(msg) {
	case WM_INITDIALOG: 
		return init_about_dialog(hwnd);

	case WM_COMMAND:
		switch(LOWORD(wparam)) {
		case IDOK:
			NSLOG(netsurf, INFO, ("OK clicked"));
			EndDialog(hwnd, IDOK);
			break;

		case IDCANCEL:
			NSLOG(netsurf, INFO, ("Cancel clicked"));
			EndDialog(hwnd, IDOK);
			break;

		case IDC_BTN_CREDITS: 
			nsws_window_go(hwnd, "about:credits");
			EndDialog(hwnd, IDOK);
			break;

		case IDC_BTN_LICENCE:
			nsws_window_go(hwnd, "about:licence");
			EndDialog(hwnd, IDOK);
			break;

		}
		break;

	case WM_CREATE:
		return TRUE;

	case WM_DESTROY:
		return destroy_about_dialog(hwnd);

	}
	return FALSE;
}

void nsw32_about_dialog_init(HINSTANCE hinst, HWND parent)
{
	int ret = DialogBox(hinst, MAKEINTRESOURCE(IDD_ABOUT), parent,
			nsws_about_event_callback);
	if (ret == -1) {
		win32_warning(messages_get("NoMemory"), 0);
		return;
	}
}
