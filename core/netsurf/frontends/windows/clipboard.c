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

#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "utils/log.h"
#include "netsurf/clipboard.h"

#include "windows/clipboard.h"


/* legacy-Windows port: the UTF-16 <-> UTF-8 conversion is done here, as
 * Windows 95 and Win32s have no CP_UTF8, and CF_TEXT is read and written
 * too for systems and programs without CF_UNICODETEXT.  (The old code also
 * passed WC_NO_BEST_FIT_CHARS with CP_UTF8, which fails, so nothing was
 * ever pasted.) */

/* UTF-8 of n UTF-16 units (malloc'd, NUL-terminated), length in *len */
static char *clip_utf8(const wchar_t *w, size_t n, size_t *len)
{
	char *r = malloc(n * 3 + 1), *o = r;
	size_t i;
	unsigned long c;

	if (r == NULL)
		return NULL;
	for (i = 0; i < n; i++) {
		c = w[i];
		if (c >= 0xD800 && c < 0xDC00 && i + 1 < n &&
				w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000) {
			c = 0x10000 + ((c - 0xD800) << 10) + (w[i + 1] - 0xDC00);
			i++;
		}
		if (c < 0x80) {
			*o++ = (char) c;
		} else if (c < 0x800) {
			*o++ = (char) (0xC0 | (c >> 6));
			*o++ = (char) (0x80 | (c & 0x3F));
		} else if (c < 0x10000) {
			*o++ = (char) (0xE0 | (c >> 12));
			*o++ = (char) (0x80 | ((c >> 6) & 0x3F));
			*o++ = (char) (0x80 | (c & 0x3F));
		} else {
			*o++ = (char) (0xF0 | (c >> 18));
			*o++ = (char) (0x80 | ((c >> 12) & 0x3F));
			*o++ = (char) (0x80 | ((c >> 6) & 0x3F));
			*o++ = (char) (0x80 | (c & 0x3F));
		}
	}
	*o = 0;
	*len = (size_t) (o - r);
	return r;
}

/* UTF-16 of len bytes of UTF-8 (malloc'd, NUL-terminated), units in *n */
static wchar_t *clip_utf16(const char *s, size_t len, size_t *n)
{
	const unsigned char *u = (const unsigned char *) s;
	wchar_t *r = malloc((len + 1) * sizeof(wchar_t)), *o = r;
	size_t i = 0;
	unsigned long c;

	if (r == NULL)
		return NULL;
	while (i < len) {
		c = u[i];
		if (c >= 0xF0 && i + 3 < len) {
			c = ((c & 7) << 18) | ((u[i + 1] & 0x3F) << 12) |
				((u[i + 2] & 0x3F) << 6) | (u[i + 3] & 0x3F);
			i += 4;
		} else if (c >= 0xE0 && i + 2 < len) {
			c = ((c & 15) << 12) | ((u[i + 1] & 0x3F) << 6) |
				(u[i + 2] & 0x3F);
			i += 3;
		} else if (c >= 0xC0 && i + 1 < len) {
			c = ((c & 31) << 6) | (u[i + 1] & 0x3F);
			i += 2;
		} else {
			i++;
		}
		if (c >= 0x10000) {
			c -= 0x10000;
			*o++ = (wchar_t) (0xD800 + (c >> 10));
			*o++ = (wchar_t) (0xDC00 + (c & 0x3FF));
		} else {
			*o++ = (wchar_t) c;
		}
	}
	*o = 0;
	*n = (size_t) (o - r);
	return r;
}

/**
 * Core asks front end for clipboard contents.
 *
 * \param buffer UTF-8 text, allocated by front end, ownership yeilded to core
 * \param length Byte length of UTF-8 text in buffer
 */
static void gui_get_clipboard(char **buffer, size_t *length)
{
	HANDLE h;

	*buffer = NULL;
	*length = 0;
	if (!OpenClipboard(NULL))
		return;
	h = GetClipboardData(CF_UNICODETEXT);
	if (h != NULL) {
		wchar_t *w = GlobalLock(h);
		if (w != NULL) {
			*buffer = clip_utf8(w, wcslen(w), length);
			GlobalUnlock(h);
		}
	} else if ((h = GetClipboardData(CF_TEXT)) != NULL) {
		/* ANSI text: through the ANSI code page */
		char *a = GlobalLock(h);
		if (a != NULL) {
			int n = MultiByteToWideChar(CP_ACP, 0, a, -1, NULL, 0);
			wchar_t *w = (n > 0) ?
				malloc(n * sizeof(wchar_t)) : NULL;
			if (w != NULL) {
				MultiByteToWideChar(CP_ACP, 0, a, -1, w, n);
				*buffer = clip_utf8(w, wcslen(w), length);
				free(w);
			}
			GlobalUnlock(h);
		}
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
	HGLOBAL hw, ha;
	wchar_t *w, *content;
	char *a;
	size_t n;
	int alen;

	w = clip_utf16(buffer, length, &n);
	if (w == NULL)
		return;
	if (!OpenClipboard(NULL)) {
		free(w);
		return;
	}
	EmptyClipboard();
	hw = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE,
			(n + 1) * sizeof(wchar_t));
	if (hw != NULL) {
		content = GlobalLock(hw);
		memcpy(content, w, (n + 1) * sizeof(wchar_t));
		GlobalUnlock(hw);
		if (SetClipboardData(CF_UNICODETEXT, hw) == NULL)
			GlobalFree(hw);
	}
	/* and as ANSI text, for programs that read only that */
	alen = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
	if (alen > 0 && (ha = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE,
			alen)) != NULL) {
		a = GlobalLock(ha);
		WideCharToMultiByte(CP_ACP, 0, w, -1, a, alen, NULL, NULL);
		GlobalUnlock(ha);
		if (SetClipboardData(CF_TEXT, ha) == NULL)
			GlobalFree(ha);
	}
	CloseClipboard();
	free(w);
}



static struct gui_clipboard_table clipboard_table = {
	.get = gui_get_clipboard,
	.set = gui_set_clipboard,
};

struct gui_clipboard_table *win32_clipboard_table = &clipboard_table;
