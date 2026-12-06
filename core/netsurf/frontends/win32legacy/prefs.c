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
 * win32 preferences dialog implementation.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"

#include <string.h>
#include <windows.h>
#include <commctrl.h>

#include "utils/nsoption.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/file.h"

#include "win32legacy/gui.h"
#include "win32legacy/font.h"
#include "win32legacy/prefs.h"
#include "win32legacy/resourceid.h"
#include "win32legacy/windbg.h"
#include "nsaudio.h"	/* the format numbers of the Media page */
#include "nsvideo.h"
#include "content/handlers/javascript/media.h"

#include "desktop/global_history.h"
#include "content/llcache.h"
#include "utils/useragent.h"

/** Preferences dialog width */
#define NSWS_PREFS_WINDOW_WIDTH 600
/** Preferences dialog height */
#define NSWS_PREFS_WINDOW_HEIGHT 400

/** The URL of the page open when the dialog opened, for Use Current Page */
static char *prefs_current_url = NULL;

/* Each page fills its controls from an option table: the user's
 * (nsoptions) when it opens, the defaults (nsoptions_default) for its
 * Restore Defaults button. Nothing is stored until OK. */
#define OPT_B(t, n) ((t)[NSOPTION_##n].value.b)
#define OPT_I(t, n) ((t)[NSOPTION_##n].value.i)
#define OPT_S(t, n) ((t)[NSOPTION_##n].value.s)

static void prefs_set_check(HWND hwnd, int id, bool on)
{
	SendMessage(GetDlgItem(hwnd, id), BM_SETCHECK,
		    (WPARAM)(on ? BST_CHECKED : BST_UNCHECKED), 0);
}

static bool prefs_get_check(HWND hwnd, int id)
{
	return IsDlgButtonChecked(hwnd, id) == BST_CHECKED;
}

static void prefs_set_number(HWND hwnd, int id, int value)
{
	char number[12];
	snprintf(number, sizeof number, "%d", value);
	SendMessage(GetDlgItem(hwnd, id), WM_SETTEXT, 0, (LPARAM)number);
}

/** the control's text, malloc'd, or NULL */
static char *prefs_get_text(HWND hwnd, int id)
{
	HWND sub = GetDlgItem(hwnd, id);
	int len;
	char *text;

	if (sub == NULL) {
		return NULL;
	}
	len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
	text = malloc(len + 1);
	if (text != NULL) {
		SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1), (LPARAM)text);
	}
	return text;
}

static int prefs_get_number(HWND hwnd, int id)
{
	char *text = prefs_get_text(hwnd, id);
	int value = 0;
	if (text != NULL) {
		value = atoi(text);
		free(text);
	}
	return value;
}


/**
 * Prepare preferences dialog font tab
 *
 * \param fontfamily The font family
 * \param parent The parent window win32 handle
 * \return The selected font or NULL on error
 */
static CHOOSEFONT *nsws_prefs_font_prepare(int fontfamily, HWND parent)
{
	LOGFONT *lf;
	CHOOSEFONT *cf = malloc(sizeof(CHOOSEFONT));
	if (cf == NULL) {
		win32_warning(messages_get("NoMemory"),0);
		return NULL;
	}
	lf = malloc(sizeof(LOGFONT));
	if (lf == NULL) {
		win32_warning(messages_get("NoMemory"),0);
		free(cf);
		return NULL;
	}
	switch(fontfamily) {
	case FF_ROMAN:
		snprintf(lf->lfFaceName, LF_FACESIZE, "%s",
			 nsoption_charp(font_serif));
		break;
	case FF_MODERN:
		snprintf(lf->lfFaceName, LF_FACESIZE, "%s",
			 nsoption_charp(font_mono));
		break;
	case FF_SCRIPT:
		snprintf(lf->lfFaceName, LF_FACESIZE, "%s",
			 nsoption_charp(font_cursive));
		break;
	case FF_DECORATIVE:
		snprintf(lf->lfFaceName, LF_FACESIZE, "%s",
			 nsoption_charp(font_fantasy));
		break;
	case FF_SWISS:
	default:
		snprintf(lf->lfFaceName, LF_FACESIZE, "%s",
			 nsoption_charp(font_sans));
		break;
	}

	cf->lStructSize = sizeof(CHOOSEFONT);
	cf->hwndOwner = parent;
	cf->lpLogFont = lf;
	cf->Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_LIMITSIZE;
	cf->nSizeMin = 16;
	cf->nSizeMax = 24;

	return cf;
}


/**
 * Update value in spinner control when it is changed
 *
 * \param sub The window handle of the spinner control
 * \param change The amount the control changed by
 * \param minval The minimum allowed value of the control
 * \param maxval The maximum allowed value of the control
 */
static void change_spinner(HWND sub, double change, double minval, double maxval)
{
	char *temp, number[6];
	int len;
	double value = 0;

	len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
	temp = malloc(len + 1);

	if (temp == NULL) {
		return;
	}

	SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1), (LPARAM) temp);

	value = strtod(temp, NULL) - change;

	free(temp);
	value = max(value, minval);
	value = min(value, maxval);

	if ((change == 1.0) || (change == -1.0)) {
		snprintf(number, 6, "%.0f", value);
	} else {
		snprintf(number, 6, "%.1f", value);
	}

	SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);
}


/**
 * Handle messages to the appearance preference dialog
 *
 * \param hwnd The win32 handle of the appearance dialog
 * \param msg The message code
 * \param wparam The message w parameter
 * \param lParam The message l parameter
 * \return result appropriate for message
 */
static INT_PTR CALLBACK options_appearance_dialog_handler(HWND hwnd,
						       UINT msg,
						       WPARAM wparam,
						       LPARAM lParam)
{
	int len;
	char *temp, number[6];
	HWND sub;

	LOG_WIN_MSG(hwnd, msg, wparam, lParam);

	switch (msg) {
	case WM_INITDIALOG:
		sub = GetDlgItem(hwnd, IDC_PREFS_FONTDEF);
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"Sans serif");
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"Serif");
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"Monospace");
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"Cursive");
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"Fantasy");
		SendMessage(sub, CB_SETCURSEL,
			    (WPARAM) nsoption_int(font_default), 0);

		if ((nsoption_charp(font_sans) != NULL) &&
		    (nsoption_charp(font_sans)[0] != '\0')) {
			sub = GetDlgItem(hwnd, IDC_PREFS_SANS);
			SendMessage(sub, WM_SETTEXT, 0,
				    (LPARAM)nsoption_charp(font_sans));
		}
		if ((nsoption_charp(font_serif) != NULL) &&
		    (nsoption_charp(font_serif)[0] != '\0')) {
			sub = GetDlgItem(hwnd, IDC_PREFS_SERIF);
			SendMessage(sub, WM_SETTEXT, 0,
				    (LPARAM)nsoption_charp(font_serif));
		}
		if ((nsoption_charp(font_mono) != NULL) &&
		    (nsoption_charp(font_mono)[0] != '\0')) {
			sub = GetDlgItem(hwnd, IDC_PREFS_MONO);
			SendMessage(sub, WM_SETTEXT, 0,
				    (LPARAM)nsoption_charp(font_mono));
		}
		if ((nsoption_charp(font_cursive) != NULL) &&
		    (nsoption_charp(font_cursive)[0] != '\0')) {
			sub = GetDlgItem(hwnd, IDC_PREFS_CURSIVE);
			SendMessage(sub, WM_SETTEXT, 0,
				    (LPARAM)nsoption_charp(font_cursive));
		}
		if ((nsoption_charp(font_fantasy) != NULL) &&
		    (nsoption_charp(font_fantasy)[0] != '\0')) {
			sub = GetDlgItem(hwnd, IDC_PREFS_FANTASY);
			SendMessage(sub, WM_SETTEXT, 0,
				    (LPARAM)nsoption_charp(font_fantasy));
		}
		if (nsoption_int(font_min_size) != 0) {
			sub = GetDlgItem(hwnd, IDC_PREFS_FONT_MINSIZE);
			snprintf(number, 6, "%.1f", nsoption_int(font_min_size) / 10.0);
			SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);
		}
		if (nsoption_int(font_size) != 0) {
			sub = GetDlgItem(hwnd, IDC_PREFS_FONT_SIZE);
			snprintf(number, 6, "%.1f", nsoption_int(font_size) / 10.0);
			SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);
		}
		if (nsoption_int(max_fetchers) != 0) {
			sub = GetDlgItem(hwnd, IDC_PREFS_FETCHERS);
			snprintf(number, 6, "%d", nsoption_int(max_fetchers));
			SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);
		}
		if (nsoption_int(max_fetchers_per_host) != 0) {
			sub = GetDlgItem(hwnd, IDC_PREFS_FETCH_HOST);
			snprintf(number, 6, "%d",
				 nsoption_int(max_fetchers_per_host));
			SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);
		}
		if (nsoption_int(max_cached_fetch_handles) != 0) {
			sub = GetDlgItem(hwnd, IDC_PREFS_FETCH_HANDLES);
			snprintf(number, 6, "%d",
				 nsoption_int(max_cached_fetch_handles));
			SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);
		}


		/* animation */
		prefs_set_check(hwnd, IDC_PREFS_NOANIMATION,
				!nsoption_bool(animate_images));
		break;

	case WM_NOTIFY:
		switch (((NMHDR FAR *)lParam)->code) {
		case PSN_APPLY:
			sub = GetDlgItem(hwnd, IDC_PREFS_FONT_SIZE);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)
					    (len + 1), (LPARAM) temp);
				nsoption_int(font_size) = (int)
					(10 * strtod(temp, NULL));
				free(temp);
			}

			sub = GetDlgItem(hwnd, IDC_PREFS_FONT_MINSIZE);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)
					    (len + 1), (LPARAM) temp);
				nsoption_set_int(font_min_size,
						 (int)(10 * strtod(temp, NULL)));
				free(temp);
			}

			/* animation: the box says Disable, so it was saved
			 * the wrong way round */
			nsoption_set_bool(animate_images,
					  !prefs_get_check(hwnd, IDC_PREFS_NOANIMATION));

			break;

		case UDN_DELTAPOS: {
			NMUPDOWN *ud = (NMUPDOWN *)lParam;
			switch(((NMHDR *)lParam)->idFrom) {
			case IDC_PREFS_FONT_SIZE_SPIN:
				change_spinner(GetDlgItem(hwnd, IDC_PREFS_FONT_SIZE), 0.1  * ud->iDelta, 1.0, 50.0);
				return TRUE;

			case IDC_PREFS_FONT_MINSIZE_SPIN:
				change_spinner(GetDlgItem(hwnd, IDC_PREFS_FONT_MINSIZE), 0.1  * ud->iDelta, 1.0, 50.0);
				return TRUE;
			}
		}
			break;
		}
		break;


	case WM_COMMAND:
		NSLOG(netsurf, INFO, ("WM_COMMAND Identifier 0x%x",
		      LOWORD(wparam)));

		switch(LOWORD(wparam)) {
		case IDC_PREFS_PROXYTYPE:
			sub = GetDlgItem(hwnd, IDC_PREFS_PROXYTYPE);
			nsoption_set_int(http_proxy_auth,
					 SendMessage(sub, CB_GETCURSEL, 0, 0) - 1);
			nsoption_set_bool(http_proxy,
					  (nsoption_int(http_proxy_auth) != -1));
			nsoption_set_int(http_proxy_auth,
					 nsoption_int(http_proxy_auth) +
					 (nsoption_bool(http_proxy)) ? 0 : 1);
			break;

		case IDC_PREFS_SANS: {
			CHOOSEFONT *cf = nsws_prefs_font_prepare(FF_SWISS, hwnd);
			if (cf == NULL) {
				break;
			}

			if (ChooseFont(cf) == TRUE) {
				win32_font_cache_flush();
				nsoption_set_charp(font_sans,
						   strdup(cf->lpLogFont->lfFaceName));
			}

			free(cf->lpLogFont);
			free(cf);
			if ((nsoption_charp(font_sans) != NULL) &&
			    (nsoption_charp(font_sans)[0] != '\0')) {
				sub = GetDlgItem(hwnd, IDC_PREFS_SANS);
				SendMessage(sub, WM_SETTEXT, 0,
					    (LPARAM)nsoption_charp(font_sans));
			}
			break;
		}

		case IDC_PREFS_SERIF: {
			CHOOSEFONT *cf = nsws_prefs_font_prepare(FF_ROMAN, hwnd);
			if (cf == NULL) {
				break;
			}

			if (ChooseFont(cf) == TRUE) {
				win32_font_cache_flush();
				nsoption_set_charp(font_serif,
						   strdup(cf->lpLogFont->lfFaceName));
			}

			free(cf->lpLogFont);
			free(cf);
			if ((nsoption_charp(font_serif) != NULL) &&
			    (nsoption_charp(font_serif)[0] != '\0')) {
				sub = GetDlgItem(hwnd, IDC_PREFS_SERIF);
				SendMessage(sub, WM_SETTEXT, 0,
					    (LPARAM)nsoption_charp(font_serif));
			}
			break;
		}

		case IDC_PREFS_MONO: {
			CHOOSEFONT *cf = nsws_prefs_font_prepare(FF_MODERN, hwnd);
			if (cf == NULL) {
				break;
			}

			if (ChooseFont(cf) == TRUE) {
				win32_font_cache_flush();
				nsoption_set_charp(font_mono,
						   strdup(cf->lpLogFont->lfFaceName));
			}

			free(cf->lpLogFont);
			free(cf);

			if ((nsoption_charp(font_mono) != NULL) &&
			    (nsoption_charp(font_mono)[0] != '\0')) {
				sub = GetDlgItem(hwnd, IDC_PREFS_MONO);
				SendMessage(sub, WM_SETTEXT, 0,
					    (LPARAM)nsoption_charp(font_mono));
			}
			break;
		}

		case IDC_PREFS_CURSIVE: {
			CHOOSEFONT *cf = nsws_prefs_font_prepare(FF_SCRIPT, hwnd);
			if (cf == NULL) {
				break;
			}

			if (ChooseFont(cf) == TRUE) {
				win32_font_cache_flush();
				nsoption_set_charp(font_cursive,
						   strdup(cf->lpLogFont->lfFaceName));
			}
			free(cf->lpLogFont);
			free(cf);
			if ((nsoption_charp(font_cursive) != NULL) &&
			    (nsoption_charp(font_cursive)[0] != '\0')) {
				sub = GetDlgItem(hwnd, IDC_PREFS_CURSIVE);
				SendMessage(sub, WM_SETTEXT, 0,
					    (LPARAM)nsoption_charp(font_cursive));
			}
			break;
		}

		case IDC_PREFS_FANTASY: {
			CHOOSEFONT *cf = nsws_prefs_font_prepare(FF_DECORATIVE, hwnd);
			if (cf == NULL) {
				break;
			}

			if (ChooseFont(cf) == TRUE) {
				win32_font_cache_flush();
				nsoption_set_charp(font_fantasy,
						   strdup(cf->lpLogFont->lfFaceName));
			}
			free(cf->lpLogFont);
			free(cf);
			if ((nsoption_charp(font_fantasy) != NULL) &&
			    (nsoption_charp(font_fantasy)[0] != '\0')) {
				sub = GetDlgItem(hwnd, IDC_PREFS_FANTASY);
				SendMessage(sub, WM_SETTEXT, 0,
					    (LPARAM)nsoption_charp(font_fantasy));
			}
			break;
		}

		case IDC_PREFS_FONTDEF:
			sub = GetDlgItem(hwnd, IDC_PREFS_FONTDEF);
			nsoption_set_int(font_default,
					 SendMessage(sub, CB_GETCURSEL, 0, 0));
			break;

		case IDC_PREFS_APPEAR_DEFAULTS:
			/* sizes, default family and animation; the font
			 * faces are chosen from their own dialogs */
			snprintf(number, 6, "%.1f",
				 OPT_I(nsoptions_default, font_size) / 10.0);
			SendMessage(GetDlgItem(hwnd, IDC_PREFS_FONT_SIZE),
				    WM_SETTEXT, 0, (LPARAM)number);
			snprintf(number, 6, "%.1f",
				 OPT_I(nsoptions_default, font_min_size) / 10.0);
			SendMessage(GetDlgItem(hwnd, IDC_PREFS_FONT_MINSIZE),
				    WM_SETTEXT, 0, (LPARAM)number);
			nsoption_set_int(font_default,
					 OPT_I(nsoptions_default, font_default));
			SendMessage(GetDlgItem(hwnd, IDC_PREFS_FONTDEF),
				    CB_SETCURSEL,
				    (WPARAM)nsoption_int(font_default), 0);
			prefs_set_check(hwnd, IDC_PREFS_NOANIMATION,
				!OPT_B(nsoptions_default, animate_images));
			break;

		}
		break;

	}
	return FALSE;
}


/**
 * Handle messages to the connections preference dialog
 *
 * \param hwnd The win32 handle of the connections dialog
 * \param msg The message code
 * \param wparam The message w parameter
 * \param lParam The message l parameter
 * \return result appropriate for message
 */
static INT_PTR CALLBACK options_connections_dialog_handler(HWND hwnd,
							UINT msg,
							WPARAM wparam,
							LPARAM lParam)
{
	int len;
	char *temp, number[6];
	HWND sub;

	LOG_WIN_MSG(hwnd, msg, wparam, lParam);

	switch (msg) {
	case WM_INITDIALOG:
		sub = GetDlgItem(hwnd, IDC_PREFS_PROXYTYPE);
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"None");
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"Simple");
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"Basic Auth");
		SendMessage(sub, CB_ADDSTRING, 0, (LPARAM)"NTLM Auth");
		if (nsoption_bool(http_proxy)) {
			SendMessage(sub, CB_SETCURSEL, (WPARAM)
				    (nsoption_int(http_proxy_auth) + 1), 0);
		} else {
			SendMessage(sub, CB_SETCURSEL, 0, 0);
		}

		sub = GetDlgItem(hwnd, IDC_PREFS_PROXYHOST);
		if ((nsoption_charp(http_proxy_host) != NULL) &&
		    (nsoption_charp(http_proxy_host)[0] != '\0'))
			SendMessage(sub, WM_SETTEXT, 0,
				    (LPARAM)nsoption_charp(http_proxy_host));

		sub = GetDlgItem(hwnd, IDC_PREFS_PROXYPORT);
		if (nsoption_int(http_proxy_port) != 0) {
			snprintf(number, 6, "%d", nsoption_int(http_proxy_port));
			SendMessage(sub, WM_SETTEXT, 0,	(LPARAM)number);
		}

		sub = GetDlgItem(hwnd, IDC_PREFS_PROXYNAME);
		if ((nsoption_charp(http_proxy_auth_user) != NULL) &&
		    (nsoption_charp(http_proxy_auth_user)[0] != '\0'))
			SendMessage(sub, WM_SETTEXT, 0,
				    (LPARAM)nsoption_charp(http_proxy_auth_user));

		sub = GetDlgItem(hwnd, IDC_PREFS_PROXYPASS);
		if ((nsoption_charp(http_proxy_auth_pass) != NULL) &&
		    (nsoption_charp(http_proxy_auth_pass)[0] != '\0'))
			SendMessage(sub, WM_SETTEXT, 0,
				    (LPARAM)nsoption_charp(http_proxy_auth_pass));

		sub = GetDlgItem(hwnd, IDC_PREFS_FETCHERS);
		snprintf(number, 6, "%d", nsoption_int(max_fetchers));
		SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);

		sub = GetDlgItem(hwnd, IDC_PREFS_FETCH_HOST);
		snprintf(number, 6, "%d", nsoption_int(max_fetchers_per_host));
		SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);

		sub = GetDlgItem(hwnd, IDC_PREFS_FETCH_HANDLES);
		snprintf(number, 6, "%d", nsoption_int(max_cached_fetch_handles));
		SendMessage(sub, WM_SETTEXT, 0, (LPARAM)number);

		prefs_set_number(hwnd, IDC_PREFS_MEMCACHE,
				 nsoption_int(memory_cache_size) / (1024 * 1024));
		break;

	case WM_COMMAND:
		if (LOWORD(wparam) == IDC_PREFS_CONN_DEFAULTS) {
			SendMessage(GetDlgItem(hwnd, IDC_PREFS_PROXYTYPE),
				    CB_SETCURSEL, 0, 0);
			prefs_set_number(hwnd, IDC_PREFS_FETCHERS,
				OPT_I(nsoptions_default, max_fetchers));
			prefs_set_number(hwnd, IDC_PREFS_FETCH_HOST,
				OPT_I(nsoptions_default, max_fetchers_per_host));
			prefs_set_number(hwnd, IDC_PREFS_FETCH_HANDLES,
				OPT_I(nsoptions_default, max_cached_fetch_handles));
			prefs_set_number(hwnd, IDC_PREFS_MEMCACHE,
				OPT_I(nsoptions_default, memory_cache_size) /
				(1024 * 1024));
		}
		break;

	case WM_NOTIFY:
		switch (((NMHDR FAR *)lParam)->code) {
		case PSN_APPLY:
			sub = GetDlgItem(hwnd, IDC_PREFS_PROXYHOST);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1),
					    (LPARAM)temp);
				nsoption_set_charp(http_proxy_host, strdup(temp));
				free(temp);
			}

			sub = GetDlgItem(hwnd, IDC_PREFS_PROXYPORT);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1),
					    (LPARAM)temp);
				nsoption_set_int(http_proxy_port, atoi(temp));
				free(temp);
			}

			sub = GetDlgItem(hwnd, IDC_PREFS_PROXYNAME);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1),
					    (LPARAM)temp);
				nsoption_set_charp(http_proxy_auth_user, strdup(temp));
				free(temp);
			}

			sub = GetDlgItem(hwnd, IDC_PREFS_PROXYPASS);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1),
					    (LPARAM)temp);
				nsoption_set_charp(http_proxy_auth_pass, strdup(temp));
				free(temp);
			}

			/* fetchers */
			sub = GetDlgItem(hwnd, IDC_PREFS_FETCHERS);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1),
					    (LPARAM)temp);
				nsoption_set_int(max_fetchers, atoi(temp));
				free(temp);
			}

			sub = GetDlgItem(hwnd, IDC_PREFS_FETCH_HOST);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1),
					    (LPARAM)temp);
				nsoption_set_int(max_fetchers_per_host, atoi(temp));
				free(temp);
			}

			sub = GetDlgItem(hwnd, IDC_PREFS_FETCH_HANDLES);
			len = SendMessage(sub, WM_GETTEXTLENGTH, 0, 0);
			temp = malloc(len + 1);
			if (temp != NULL) {
				SendMessage(sub, WM_GETTEXT, (WPARAM)(len + 1),
					    (LPARAM)temp);
				nsoption_set_int(max_cached_fetch_handles, atoi(temp));
				free(temp);
			}

			/* proxy type: the combo's own WM_COMMAND handler was
			 * never reached on this page */
			sub = GetDlgItem(hwnd, IDC_PREFS_PROXYTYPE);
			len = SendMessage(sub, CB_GETCURSEL, 0, 0);
			nsoption_set_bool(http_proxy, len > 0);
			if (len > 0) {
				nsoption_set_int(http_proxy_auth, len - 1);
			}

			/* memory cache, in MB; takes effect at the next
			 * start, as the cache limit is read once */
			len = prefs_get_number(hwnd, IDC_PREFS_MEMCACHE);
			if (len >= 0 && len <= 1024) {
				nsoption_set_int(memory_cache_size,
						 len * 1024 * 1024);
			}
			break;

		case UDN_DELTAPOS: {
			NMUPDOWN *ud = (NMUPDOWN *)lParam;
			switch(((NMHDR *)lParam)->idFrom) {
			case IDC_PREFS_FETCHERS_SPIN:
				change_spinner(GetDlgItem(hwnd, IDC_PREFS_FETCHERS), 1.0  * ud->iDelta, 1.0, 100.0);
				return TRUE;

			case IDC_PREFS_FETCH_HOST_SPIN:
				change_spinner(GetDlgItem(hwnd, IDC_PREFS_FETCH_HOST), 1.0  * ud->iDelta, 1.0, 100.0);
				return TRUE;

			case IDC_PREFS_FETCH_HANDLES_SPIN:
				change_spinner(GetDlgItem(hwnd, IDC_PREFS_FETCH_HANDLES), 1.0  * ud->iDelta, 1.0, 100.0);
				return TRUE;

			}
		}
			break;
		}
	}
	return FALSE;
}


/**
 * Fill the general page from an option table
 */
static void general_fill(HWND hwnd, struct nsoption_s *t)
{
	const char *home = OPT_S(t, homepage_url);

	SendMessage(GetDlgItem(hwnd, IDC_PREFS_HOMEPAGE), WM_SETTEXT, 0,
		    (LPARAM)((home != NULL) ? home : NETSURF_HOMEPAGE));
	prefs_set_number(hwnd, IDC_PREFS_WIN_WIDTH,
			 OPT_I(t, window_width) >= 100 ? OPT_I(t, window_width) : 0);
	prefs_set_number(hwnd, IDC_PREFS_WIN_HEIGHT,
			 OPT_I(t, window_height) >= 100 ? OPT_I(t, window_height) : 0);
	prefs_set_check(hwnd, IDC_PREFS_IMAGES, OPT_B(t, suppress_images));
	prefs_set_check(hwnd, IDC_PREFS_ADVERTS, OPT_B(t, block_advertisements));
	prefs_set_check(hwnd, IDC_PREFS_CSS, OPT_B(t, author_level_css));
	prefs_set_check(hwnd, IDC_PREFS_JAVASCRIPT, OPT_B(t, enable_javascript));
	/* @font-face web fonts (off by default on Windows 9x) */
	prefs_set_check(hwnd, IDC_PREFS_WEBFONTS, OPT_B(t, web_fonts));
	/* QuickJS's cycle collector (core option js_cycle_gc); applies to
	 * pages loaded afterwards, each getting a new JS heap */
	prefs_set_check(hwnd, IDC_PREFS_JS_GC, OPT_B(t, js_cycle_gc));
	/* WebAssembly (core option enable_wasm); pages loaded afterwards */
	prefs_set_check(hwnd, IDC_PREFS_WASM, OPT_B(t, enable_wasm));
	/* cap on each page's JS heap in MB (core option js_heap_limit,
	 * 0 = none); also applies to pages loaded afterwards */
	prefs_set_number(hwnd, IDC_PREFS_JS_HEAP, OPT_I(t, js_heap_limit));
	/* seconds one script run may take before it is stopped (core
	 * option script_timeout, 0 = no limit); pages loaded afterwards */
	prefs_set_number(hwnd, IDC_PREFS_JS_TIME, OPT_I(t, script_timeout));
}


/**
 * Fill the privacy page from an option table
 */
static void privacy_fill(HWND hwnd, struct nsoption_s *t)
{
	prefs_set_check(hwnd, IDC_PREFS_COOKIES, OPT_B(t, cookies_enabled));
	prefs_set_check(hwnd, IDC_PREFS_REFERER, OPT_B(t, send_referer));
	prefs_set_check(hwnd, IDC_PREFS_DNT, OPT_B(t, do_not_track));
	prefs_set_check(hwnd, IDC_PREFS_POPUPS, OPT_B(t, disable_popups));
}


/**
 * Handle messages to the privacy preference dialog
 *
 * \param hwnd The win32 handle of the privacy dialog
 * \param msg The message code
 * \param wparam The message w parameter
 * \param lParam The message l parameter
 * \return result appropriate for message
 */
static INT_PTR CALLBACK options_privacy_dialog_handler(HWND hwnd,
						    UINT msg,
						    WPARAM wparam,
						    LPARAM lParam)
{
	LOG_WIN_MSG(hwnd, msg, wparam, lParam);

	switch (msg) {
	case WM_INITDIALOG:
		privacy_fill(hwnd, nsoptions);
		break;

	case WM_COMMAND:
		switch (LOWORD(wparam)) {
		case IDC_PREFS_CLEAR_CACHE:
			if (MessageBox(hwnd, "Remove all cached pages and "
				       "images from memory?", "Clear Cache",
				       MB_YESNO | MB_ICONQUESTION) == IDYES) {
				/* objects in use by open pages stay */
				llcache_clean(true);
			}
			break;

		case IDC_PREFS_CLEAR_HISTORY:
			if (MessageBox(hwnd, "Forget every page you have "
				       "visited?", "Clear History",
				       MB_YESNO | MB_ICONQUESTION) == IDYES) {
				global_history_clear();
			}
			break;

		case IDC_PREFS_PRIV_DEFAULTS:
			privacy_fill(hwnd, nsoptions_default);
			break;
		}
		break;

	case WM_NOTIFY:
		if (((NMHDR FAR *)lParam)->code == PSN_APPLY) {
			nsoption_set_bool(cookies_enabled,
				prefs_get_check(hwnd, IDC_PREFS_COOKIES));
			nsoption_set_bool(send_referer,
				prefs_get_check(hwnd, IDC_PREFS_REFERER));
			nsoption_set_bool(do_not_track,
				prefs_get_check(hwnd, IDC_PREFS_DNT));
			nsoption_set_bool(disable_popups,
				prefs_get_check(hwnd, IDC_PREFS_POPUPS));
		}
		break;
	}
	return FALSE;
}


/* ---- the Media page (legacy-Windows port) ------------------------------ */

/* the formats with a checkbox (IDC_PREFS_CODEC + format): nsaudio.h's
 * and nsvideo.h's numbers, the bits of the media_codecs_off option */
static const int media_formats[] = {
	NSAUDIO_WAV, NSAUDIO_FLAC, NSAUDIO_MPEG, NSAUDIO_VORBIS, NSAUDIO_OPUS,
	NSAUDIO_AAC, NSVIDEO_MPEG1, NSVIDEO_MPEG2, NSVIDEO_THEORA, NSVIDEO_VP8,
	NSVIDEO_VP9, NSVIDEO_AV1, NSVIDEO_H264
};
#define MEDIA_NFORMATS (sizeof media_formats / sizeof media_formats[0])

/* the codec checkboxes follow the "Play audio and video" one; a format
 * this build cannot decode (AAC and H.264 in official builds) stays grey */
static void media_enable(HWND hwnd)
{
	static int built = -1;
	BOOL on = prefs_get_check(hwnd, IDC_PREFS_MEDIA) ? TRUE : FALSE;
	unsigned int i;

	if (built == -1)
		built = ns_media_formats_built();
	for (i = 0; i < MEDIA_NFORMATS; i++)
		EnableWindow(GetDlgItem(hwnd,
				IDC_PREFS_CODEC + media_formats[i]),
				on && (built & (1 << media_formats[i])));
}

static void media_fill(HWND hwnd, struct nsoption_s *t)
{
	int off = OPT_I(t, media_codecs_off);
	unsigned int i;

	prefs_set_check(hwnd, IDC_PREFS_MEDIA, OPT_B(t, enable_media));
	for (i = 0; i < MEDIA_NFORMATS; i++)
		prefs_set_check(hwnd, IDC_PREFS_CODEC + media_formats[i],
				(off & (1 << media_formats[i])) == 0);
	media_enable(hwnd);
}

/**
 * Handle messages to the media preference dialog: playback on or off,
 * and each decoder (enable_media, media_codecs_off); pages loaded
 * afterwards see the change
 */
static INT_PTR CALLBACK options_media_dialog_handler(HWND hwnd,
						  UINT msg,
						  WPARAM wparam,
						  LPARAM lParam)
{
	LOG_WIN_MSG(hwnd, msg, wparam, lParam);

	switch (msg) {
	case WM_INITDIALOG:
		media_fill(hwnd, nsoptions);
		break;

	case WM_COMMAND:
		switch (LOWORD(wparam)) {
		case IDC_PREFS_MEDIA:
			media_enable(hwnd);
			break;

		case IDC_PREFS_MEDIA_DEFAULTS:
			media_fill(hwnd, nsoptions_default);
			break;
		}
		break;

	case WM_NOTIFY:
		if (((NMHDR FAR *)lParam)->code == PSN_APPLY) {
			/* bits without a checkbox are kept as they were */
			int off = nsoption_int(media_codecs_off);
			unsigned int i;

			for (i = 0; i < MEDIA_NFORMATS; i++) {
				int bit = 1 << media_formats[i];
				if (prefs_get_check(hwnd,
						IDC_PREFS_CODEC + media_formats[i]))
					off &= ~bit;
				else
					off |= bit;
			}
			nsoption_set_int(media_codecs_off, off);
			nsoption_set_bool(enable_media,
				prefs_get_check(hwnd, IDC_PREFS_MEDIA));
		}
		break;
	}
	return FALSE;
}


/**
 * Handle messages to the general preference dialog
 *
 * \param hwnd The win32 handle of the general dialog
 * \param msg The message code
 * \param wparam The message w parameter
 * \param lParam The message l parameter
 * \return result appropriate for message
 */
static INT_PTR CALLBACK options_general_dialog_handler(HWND hwnd,
						    UINT msg,
						    WPARAM wparam,
						    LPARAM lParam)
{
	HWND sub;

	LOG_WIN_MSG(hwnd, msg, wparam, lParam);

	switch (msg) {
	case WM_INITDIALOG:
		general_fill(hwnd, nsoptions);
		break;

	case WM_COMMAND:
		switch (LOWORD(wparam)) {
		case IDC_PREFS_USE_CURRENT:
			if (prefs_current_url != NULL) {
				SendMessage(GetDlgItem(hwnd, IDC_PREFS_HOMEPAGE),
					    WM_SETTEXT, 0,
					    (LPARAM)prefs_current_url);
			}
			break;

		case IDC_PREFS_HOME_DEFAULT:
			SendMessage(GetDlgItem(hwnd, IDC_PREFS_HOMEPAGE),
				    WM_SETTEXT, 0, (LPARAM)NETSURF_HOMEPAGE);
			break;

		case IDC_PREFS_GEN_DEFAULTS:
			general_fill(hwnd, nsoptions_default);
			break;
		}
		break;

	case WM_NOTIFY:
		switch (((NMHDR FAR *)lParam)->code) {
		case PSN_APPLY:
			/* homepage */
			sub = GetDlgItem(hwnd, IDC_PREFS_HOMEPAGE);
			if (sub != NULL) {
				int text_length;
				char *text;
				text_length = SendMessage(sub,
							  WM_GETTEXTLENGTH, 0, 0);
				text = malloc(text_length + 1);
				if (text != NULL) {
					SendMessage(sub, WM_GETTEXT,
						    (WPARAM)text_length + 1,
						    (LPARAM)text);
					nsoption_set_charp(homepage_url, text);
				}
			}

			nsoption_set_bool(suppress_images,
					  (IsDlgButtonChecked(hwnd, IDC_PREFS_IMAGES) == BST_CHECKED) ? true : false);

			nsoption_set_bool(block_advertisements,
					  (IsDlgButtonChecked(hwnd, IDC_PREFS_ADVERTS) == BST_CHECKED) ? true : false);

			nsoption_set_bool(author_level_css,
					  prefs_get_check(hwnd, IDC_PREFS_CSS));

			/* new window size; 0 (or under 100) is automatic,
			 * and the saved position is kept */
			nsoption_set_int(window_width,
				prefs_get_number(hwnd, IDC_PREFS_WIN_WIDTH));
			nsoption_set_int(window_height,
				prefs_get_number(hwnd, IDC_PREFS_WIN_HEIGHT));

			nsoption_set_bool(enable_javascript,
					  (IsDlgButtonChecked(hwnd, IDC_PREFS_JAVASCRIPT) == BST_CHECKED) ? true : false);

			nsoption_set_bool(web_fonts,
					  (IsDlgButtonChecked(hwnd, IDC_PREFS_WEBFONTS) == BST_CHECKED) ? true : false);

			nsoption_set_bool(js_cycle_gc,
					  (IsDlgButtonChecked(hwnd, IDC_PREFS_JS_GC) == BST_CHECKED) ? true : false);

			nsoption_set_bool(enable_wasm,
					  (IsDlgButtonChecked(hwnd, IDC_PREFS_WASM) == BST_CHECKED) ? true : false);

			/* JS heap cap in MB; 0 is no cap, 1 to 15 become
			 * 16 (in the binding), over 2048 is ignored */
			{
				int mb = prefs_get_number(hwnd, IDC_PREFS_JS_HEAP);
				if (mb >= 0 && mb <= 2048) {
					nsoption_set_int(js_heap_limit, mb);
				}
			}

			/* script time limit in seconds; 0 is none, over a
			 * day is ignored */
			{
				int secs = prefs_get_number(hwnd, IDC_PREFS_JS_TIME);
				if (secs >= 0 && secs <= 86400) {
					nsoption_set_int(script_timeout, secs);
				}
			}

			break;

		}
	}
	return FALSE;
}


/* ---- Tools > User Agent ------------------------------------------------ */

/** the preset index the user_agent option equals, -1 for a custom one */
static int nsws_ua_current(void)
{
	const char *opt = nsoption_charp(user_agent);
	const char *label;
	const char *ua;
	int i;

	if (opt == NULL || opt[0] == '\0') {
		return 0;
	}
	for (i = 1; ; i++) {
		ua = user_agent_preset(i, &label);
		if (label == NULL) {
			return -1;
		}
		if (ua != NULL && strcmp(ua, opt) == 0) {
			return i;
		}
	}
}

/* exported interface documented in windows/prefs.h */
void nsws_ua_menu_add(HMENU mainmenu)
{
	HMENU tools = NULL, sub;
	const char *label;
	int top, i, n, pos = -1;

	/* the Tools menu is the one holding Vim Keys */
	n = GetMenuItemCount(mainmenu);
	for (top = 0; top < n && tools == NULL; top++) {
		HMENU m = GetSubMenu(mainmenu, top);
		int k, kn = (m != NULL) ? GetMenuItemCount(m) : 0;
		for (k = 0; k < kn; k++) {
			if (GetMenuItemID(m, k) == IDM_TOOLS_VIM_KEYS) {
				tools = m;
				pos = k + 1;
				break;
			}
		}
	}
	if (tools == NULL || (sub = CreatePopupMenu()) == NULL) {
		return;
	}
	for (i = 0; IDM_TOOLS_UA_FIRST + i <= IDM_TOOLS_UA_LAST; i++) {
		(void) user_agent_preset(i, &label);
		if (label == NULL) {
			break;
		}
		AppendMenu(sub, MF_STRING, IDM_TOOLS_UA_FIRST + i, label);
		if (i == 0) {
			AppendMenu(sub, MF_SEPARATOR, 0, NULL);
		}
	}
	AppendMenu(sub, MF_SEPARATOR, 0, NULL);
	AppendMenu(sub, MF_STRING, IDM_TOOLS_UA_CUSTOM, "&Custom...");
	InsertMenu(tools, pos, MF_BYPOSITION | MF_POPUP | MF_STRING,
		   (UINT_PTR)sub, "User &Agent");
	nsws_ua_menu_check(mainmenu);
}

/* exported interface documented in windows/prefs.h */
void nsws_ua_menu_check(HMENU mainmenu)
{
	int cur = nsws_ua_current();
	const char *label;
	int i;

	for (i = 0; IDM_TOOLS_UA_FIRST + i <= IDM_TOOLS_UA_LAST; i++) {
		(void) user_agent_preset(i, &label);
		if (label == NULL) {
			break;
		}
		CheckMenuItem(mainmenu, IDM_TOOLS_UA_FIRST + i, MF_BYCOMMAND |
			      (i == cur ? MF_CHECKED : MF_UNCHECKED));
	}
	CheckMenuItem(mainmenu, IDM_TOOLS_UA_CUSTOM, MF_BYCOMMAND |
		      (cur < 0 ? MF_CHECKED : MF_UNCHECKED));
}

static void nsws_ua_set(const char *ua)
{
	nsoption_set_charp(user_agent,
			   (ua != NULL && ua[0] != '\0') ? strdup(ua) : NULL);
	nsws_prefs_save();
}

static INT_PTR CALLBACK nsws_ua_dialog_handler(HWND hwnd, UINT msg,
		WPARAM wparam, LPARAM lparam)
{
	char *text;

	(void) lparam;
	switch (msg) {
	case WM_INITDIALOG:
		SendDlgItemMessage(hwnd, IDC_UA_TEXT, EM_LIMITTEXT, 1000, 0);
		SetDlgItemText(hwnd, IDC_UA_TEXT, user_agent_string());
		return TRUE;

	case WM_COMMAND:
		if (LOWORD(wparam) == IDOK) {
			text = prefs_get_text(hwnd, IDC_UA_TEXT);
			if (text != NULL) {
				nsws_ua_set(text);
				free(text);
			}
			EndDialog(hwnd, IDOK);
			return TRUE;
		}
		if (LOWORD(wparam) == IDCANCEL) {
			EndDialog(hwnd, IDCANCEL);
			return TRUE;
		}
		break;
	}
	return FALSE;
}

/* exported interface documented in windows/prefs.h */
bool nsws_ua_command(HINSTANCE hinst, HWND parent, int id)
{
	const char *label;
	const char *ua;

	if (id == IDM_TOOLS_UA_CUSTOM) {
		return DialogBox(hinst, MAKEINTRESOURCE(IDD_USER_AGENT),
				 parent, nsws_ua_dialog_handler) == IDOK;
	}
	if (id < IDM_TOOLS_UA_FIRST || id > IDM_TOOLS_UA_LAST) {
		return false;
	}
	ua = user_agent_preset(id - IDM_TOOLS_UA_FIRST, &label);
	if (label == NULL) {
		return false;
	}
	nsws_ua_set(ua);
	return true;
}

/* exported interface documented in windows/prefs.h */
const char *nsws_ua_cycle(void)
{
	const char *label;
	const char *ua;
	int next = nsws_ua_current() + 1;

	ua = user_agent_preset(next, &label);
	if (label == NULL) {
		next = 0;
		ua = user_agent_preset(0, &label);
	}
	nsws_ua_set(ua);
	return label;
}


/* exported interface documented in windows/prefs.h */
nserror nsws_prefs_save(void)
{
	/* user saved changes */
	char *choices = NULL;
	nserror res;

	res = netsurf_mkpath(&choices, NULL, 2, G_config_path, "Choices");
	if (res == NSERROR_OK) {
		nsoption_write(choices, NULL, NULL);
		free(choices);
	}
	return res;
}


/* exported interface documented in windows/prefs.h */
void nsws_prefs_dialog_init(HINSTANCE hinst, HWND parent,
			    const char *current_url)
{
	/*
	 * The structures are given their first-version sizes: comctl32
	 * before 4.71 refuses a dwSize it doesn't know, and the newer SDK
	 * structures are bigger. The pages are made one at a time with
	 * CreatePropertySheetPage, as comctl32 steps through an array of
	 * PROPSHEETPAGEs by dwSize.
	 */
#define NSWS_PREFS_PAGES 5
	static const int templates[NSWS_PREFS_PAGES] = {
		IDD_OPTIONS_GENERAL,
		IDD_OPTIONS_PRIVACY,
		IDD_OPTIONS_CONNECTIONS,
		IDD_OPTIONS_APPERANCE,
		IDD_OPTIONS_MEDIA
	};
	static DLGPROC handlers[NSWS_PREFS_PAGES];
	int ret;
	int page;
	PROPSHEETPAGE psp;
	HPROPSHEETPAGE hpage[NSWS_PREFS_PAGES];
	PROPSHEETHEADER psh;

	handlers[0] = options_general_dialog_handler;
	handlers[1] = options_privacy_dialog_handler;
	handlers[2] = options_connections_dialog_handler;
	handlers[3] = options_appearance_dialog_handler;
	handlers[4] = options_media_dialog_handler;

	free(prefs_current_url);
	prefs_current_url = (current_url != NULL) ? strdup(current_url) : NULL;

	for (page = 0; page < NSWS_PREFS_PAGES; page++) {
		memset(&psp, 0, sizeof(psp));
		psp.dwSize = PROPSHEETPAGE_V1_SIZE;
		psp.dwFlags = 0;/*PSP_USEICONID*/
		psp.hInstance = hinst;
		psp.pszTemplate = MAKEINTRESOURCE(templates[page]);
		psp.pfnDlgProc = handlers[page];
		psp.lParam = 0;
		psp.pfnCallback = NULL;
		hpage[page] = CreatePropertySheetPage(&psp);
		if (hpage[page] == NULL) {
			win_perror("CreatePropertySheetPage");
			while (page > 0) {
				DestroyPropertySheetPage(hpage[--page]);
			}
			return;
		}
	}

	memset(&psh, 0, sizeof(psh));
	psh.dwSize = PROPSHEETHEADER_V1_SIZE;
	psh.dwFlags = PSH_NOAPPLYNOW | PSH_USEICONID;
	psh.hwndParent = parent;
	psh.hInstance = hinst;
	psh.pszIcon = MAKEINTRESOURCE(IDR_NETSURF_ICON);
	psh.pszCaption = (LPSTR) "Longboard Options";
	psh.nPages = NSWS_PREFS_PAGES;
	psh.nStartPage = 0;
	psh.phpage = hpage;
	psh.pfnCallback = NULL;

	ret = PropertySheet(&psh);
	if (ret == -1) {
		win_perror("PropertySheet");
	} else if (ret > 0) {
		nsws_prefs_save();
	}
}
