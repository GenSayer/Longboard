/*
 * Copyright 2019 Vincent Sanders <vince@netsurf-browser.org>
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
 * win32 clipboard implementation.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "utils/log.h"
#include "netsurf/clipboard.h"

#include "win32legacy/clipboard.h"
#include "win32legacy/wide.h"

/**
 * Core asks front end for clipboard contents.
 *
 * \param buffer UTF-8 text, allocated by front end, ownership yeilded to core
 * \param length Byte length of UTF-8 text in buffer
 */
static void gui_get_clipboard(char **buffer, size_t *length)
{
	HANDLE clipboard_handle;
	wchar_t *content;
	wchar_t *local_content = NULL;
	const char *text;
	int required_len;
	int content_len;
	bool nt = nsws_is_nt();

	*buffer = NULL;
	*length = 0;
	if (!OpenClipboard(NULL)) {
		return;
	}
	/* Windows 9x converts between CF_TEXT and CF_UNICODETEXT less
	 * reliably than NT, so it gets CF_TEXT in the system code page */
	clipboard_handle = GetClipboardData(nt ? CF_UNICODETEXT : CF_TEXT);
	if (clipboard_handle != NULL) {
		content = NULL;
		if (nt) {
			content = GlobalLock(clipboard_handle);
		} else {
			text = GlobalLock(clipboard_handle);
			if (text != NULL) {
				content_len = MultiByteToWideChar(CP_ACP, 0,
								  text, -1,
								  NULL, 0);
				if (content_len > 0) {
					local_content = malloc(sizeof(wchar_t) *
							       content_len);
				}
				if (local_content != NULL) {
					MultiByteToWideChar(CP_ACP, 0, text, -1,
							    local_content,
							    content_len);
				}
				content = local_content;
			}
		}
		if (content != NULL) {
			content_len = (int)wcslen(content);

			/* compute length */
			required_len = nsws_wide_to_utf8(content, content_len,
							 NULL, 0);
			/* allocate buffer and do conversion */
			*buffer = malloc(required_len + 1);
			if (*buffer != NULL) {
				*length = nsws_wide_to_utf8(content,
							    content_len,
							    *buffer,
							    required_len + 1);
			}
		}
		free(local_content);
		GlobalUnlock(clipboard_handle);
	}
	CloseClipboard();
}


/**
 * Core tells front end to put given text in clipboard
 *
 * \param buffer UTF-8 text, owned by core
 * \param length Byte length of UTF-8 text in buffer
 * \param styles Array of styles given to text runs, owned by core, or NULL
 * \param n_styles Number of text run styles in array
 */
static void
gui_set_clipboard(const char *buffer,
		  size_t length,
		  nsclipboard_styles styles[],
		  int n_styles)
{
	HGLOBAL hglbCopy;
	wchar_t *content; /* clipboard content */
	int content_len; /* characters in content */
	char *local; /* content in the system code page (Windows 9x) */
	int local_len;

	if (!OpenClipboard(NULL)) {
		return;
	}
	EmptyClipboard();
	content_len = nsws_utf8_to_wide(buffer, (int)length, NULL, 0);

	if (nsws_is_nt()) {
		hglbCopy = GlobalAlloc(GMEM_MOVEABLE,
				       ((content_len + 1) * sizeof(wchar_t)));
		if (hglbCopy != NULL) {
			content = GlobalLock(hglbCopy);
			nsws_utf8_to_wide(buffer, (int)length,
					  content, content_len + 1);
			content[content_len] = 0; /* null terminate */

			GlobalUnlock(hglbCopy);
			SetClipboardData(CF_UNICODETEXT, hglbCopy);
		}
	} else {
		/* Windows 9x: CF_TEXT (see gui_get_clipboard) */
		content = malloc((content_len + 1) * sizeof(wchar_t));
		if (content != NULL) {
			nsws_utf8_to_wide(buffer, (int)length,
					  content, content_len + 1);
			content[content_len] = 0;
			local_len = WideCharToMultiByte(CP_ACP, 0, content, -1,
							NULL, 0, NULL, NULL);
			hglbCopy = NULL;
			if (local_len > 0) {
				hglbCopy = GlobalAlloc(GMEM_MOVEABLE,
						       local_len);
			}
			if (hglbCopy != NULL) {
				local = GlobalLock(hglbCopy);
				WideCharToMultiByte(CP_ACP, 0, content, -1,
						    local, local_len,
						    NULL, NULL);
				GlobalUnlock(hglbCopy);
				SetClipboardData(CF_TEXT, hglbCopy);
			}
			free(content);
		}
	}
	CloseClipboard();
}



static struct gui_clipboard_table clipboard_table = {
	/* .get = */ gui_get_clipboard,
	/* .set = */ gui_set_clipboard,
};

struct gui_clipboard_table *win32_clipboard_table = &clipboard_table;
