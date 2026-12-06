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
 * Text and window calls that work from Windows 95 and NT 3.51 on.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "win32legacy/wide.h"

/** longest class or menu name nsws_register_class takes */
#define NAME_MAX_WIDE 64

/* exported interface documented in win32legacy/wide.h */
bool nsws_is_nt(void)
{
	static int nt = -1;

	if (nt < 0) {
		/* the top bit is set on Windows 95, 98, ME and Win32s */
		nt = ((GetVersion() & 0x80000000UL) == 0) ? 1 : 0;
	}
	return (nt != 0);
}

/* exported interface documented in win32legacy/wide.h */
int nsws_utf8_to_wide(const char *src, int srclen, WCHAR *dst, int dstlen)
{
	const unsigned char *s = (const unsigned char *)src;
	size_t n;
	size_t i = 0;
	int out = 0;
	bool store = (dst != NULL && dstlen > 0);
	unsigned long c;
	unsigned long min;
	int more;
	int k;

	n = (srclen < 0) ? strlen(src) + 1 : (size_t)srclen;
	while (i < n) {
		c = s[i++];
		if (c < 0x80) {
			more = 0;
			min = 0;
		} else if ((c & 0xE0) == 0xC0) {
			c &= 0x1F;
			more = 1;
			min = 0x80;
		} else if ((c & 0xF0) == 0xE0) {
			c &= 0x0F;
			more = 2;
			min = 0x800;
		} else if ((c & 0xF8) == 0xF0) {
			c &= 0x07;
			more = 3;
			min = 0x10000;
		} else {
			/* stray continuation byte or invalid lead byte */
			c = 0xFFFD;
			more = 0;
			min = 0;
		}
		for (k = 0; k < more; k++) {
			if (i >= n || (s[i] & 0xC0) != 0x80) {
				break; /* truncated: the byte starts afresh */
			}
			c = (c << 6) | (s[i++] & 0x3F);
		}
		if (k < more || c < min || c > 0x10FFFF ||
		    (c >= 0xD800 && c <= 0xDFFF)) {
			c = 0xFFFD;
		}

		if (c >= 0x10000) {
			if (store) {
				if (out + 2 > dstlen) {
					return 0;
				}
				c -= 0x10000;
				dst[out] = (WCHAR)(0xD800 + (c >> 10));
				dst[out + 1] = (WCHAR)(0xDC00 + (c & 0x3FF));
			}
			out += 2;
		} else {
			if (store) {
				if (out + 1 > dstlen) {
					return 0;
				}
				dst[out] = (WCHAR)c;
			}
			out++;
		}
	}
	return out;
}

/* exported interface documented in win32legacy/wide.h */
int nsws_wide_to_utf8(const WCHAR *src, int srclen, char *dst, int dstlen)
{
	size_t n;
	size_t i = 0;
	int out = 0;
	bool store = (dst != NULL && dstlen > 0);
	unsigned long c;
	int len;

	if (srclen < 0) {
		for (n = 0; src[n] != 0; n++) {
		}
		n++; /* the NUL too */
	} else {
		n = (size_t)srclen;
	}

	while (i < n) {
		c = src[i++];
		if (c >= 0xD800 && c < 0xDC00 && i < n &&
		    src[i] >= 0xDC00 && src[i] <= 0xDFFF) {
			c = 0x10000 + ((c - 0xD800) << 10) + (src[i++] - 0xDC00);
		} else if (c >= 0xD800 && c <= 0xDFFF) {
			c = 0xFFFD; /* unpaired surrogate */
		}

		len = (c < 0x80) ? 1 : (c < 0x800) ? 2 : (c < 0x10000) ? 3 : 4;
		if (store) {
			if (out + len > dstlen) {
				return 0;
			}
			switch (len) {
			case 1:
				dst[out] = (char)c;
				break;
			case 2:
				dst[out] = (char)(0xC0 | (c >> 6));
				dst[out + 1] = (char)(0x80 | (c & 0x3F));
				break;
			case 3:
				dst[out] = (char)(0xE0 | (c >> 12));
				dst[out + 1] = (char)(0x80 | ((c >> 6) & 0x3F));
				dst[out + 2] = (char)(0x80 | (c & 0x3F));
				break;
			default:
				dst[out] = (char)(0xF0 | (c >> 18));
				dst[out + 1] = (char)(0x80 | ((c >> 12) & 0x3F));
				dst[out + 2] = (char)(0x80 | ((c >> 6) & 0x3F));
				dst[out + 3] = (char)(0x80 | (c & 0x3F));
				break;
			}
		}
		out += len;
	}
	return out;
}

/* exported interface documented in win32legacy/wide.h */
WCHAR *nsws_utf8_to_wide_dup(const char *src, int srclen, int *outlen)
{
	int len;
	WCHAR *w;

	len = nsws_utf8_to_wide(src, srclen, NULL, 0);
	w = malloc(sizeof(WCHAR) * (len + 1));
	if (w == NULL) {
		return NULL;
	}
	nsws_utf8_to_wide(src, srclen, w, len + 1);
	w[len] = 0;
	if (srclen < 0 && len > 0) {
		len--; /* the NUL was counted */
	}
	if (outlen != NULL) {
		*outlen = len;
	}
	return w;
}

/* exported interface documented in win32legacy/wide.h */
char *nsws_utf8_to_local(const char *src)
{
	WCHAR *w;
	char *s;
	int len;

	w = nsws_utf8_to_wide_dup(src, -1, NULL);
	if (w == NULL) {
		return NULL;
	}
	len = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
	if (len <= 0) {
		len = 1;
	}
	s = malloc(len);
	if (s != NULL) {
		if (WideCharToMultiByte(CP_ACP, 0, w, -1, s, len,
					NULL, NULL) == 0) {
			s[0] = '\0';
		}
	}
	free(w);
	return s;
}

/* exported interface documented in win32legacy/wide.h */
char *nsws_local_to_utf8(const char *src)
{
	WCHAR *w;
	char *s;
	int wlen;
	int len;

	wlen = MultiByteToWideChar(CP_ACP, 0, src, -1, NULL, 0);
	if (wlen <= 0) {
		return NULL;
	}
	w = malloc(sizeof(WCHAR) * wlen);
	if (w == NULL) {
		return NULL;
	}
	if (MultiByteToWideChar(CP_ACP, 0, src, -1, w, wlen) == 0) {
		free(w);
		return NULL;
	}
	len = nsws_wide_to_utf8(w, -1, NULL, 0);
	s = malloc(len > 0 ? len : 1);
	if (s != NULL) {
		if (len > 0) {
			nsws_wide_to_utf8(w, -1, s, len);
		} else {
			s[0] = '\0';
		}
	}
	free(w);
	return s;
}

/**
 * A class or menu name for the wide calls: NULL and resource ids pass
 * through, ASCII strings are widened into buf.
 *
 * \return the name, or NULL if a string doesn't fit (it is truncated)
 */
static LPCWSTR name_to_wide(LPCSTR name, WCHAR *buf, int size)
{
	int i;

	if (name == NULL || ((size_t)name >> 16) == 0) {
		return (LPCWSTR)name;
	}
	for (i = 0; name[i] != '\0' && i < size - 1; i++) {
		buf[i] = (WCHAR)(unsigned char)name[i];
	}
	buf[i] = 0;
	return buf;
}

/* exported interface documented in win32legacy/wide.h */
ATOM nsws_register_class(const WNDCLASSA *wc)
{
	WNDCLASSW w;
	WCHAR classname[NAME_MAX_WIDE];
	WCHAR menuname[NAME_MAX_WIDE];

	if (!nsws_is_nt()) {
		return RegisterClassA(wc);
	}
	w.style = wc->style;
	w.lpfnWndProc = wc->lpfnWndProc;
	w.cbClsExtra = wc->cbClsExtra;
	w.cbWndExtra = wc->cbWndExtra;
	w.hInstance = wc->hInstance;
	w.hIcon = wc->hIcon;
	w.hCursor = wc->hCursor;
	w.hbrBackground = wc->hbrBackground;
	w.lpszMenuName = name_to_wide(wc->lpszMenuName, menuname,
				      NAME_MAX_WIDE);
	w.lpszClassName = name_to_wide(wc->lpszClassName, classname,
				       NAME_MAX_WIDE);
	return RegisterClassW(&w);
}

/* exported interface documented in win32legacy/wide.h */
HWND nsws_create_window(DWORD exstyle, const char *classname,
			const char *title, DWORD style,
			int x, int y, int width, int height,
			HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
	WCHAR wclass[NAME_MAX_WIDE];
	WCHAR *wtitle = NULL;
	char *atitle = NULL;
	HWND hwnd;

	if (nsws_is_nt()) {
		if (title != NULL) {
			wtitle = nsws_utf8_to_wide_dup(title, -1, NULL);
		}
		hwnd = CreateWindowExW(exstyle,
				       name_to_wide(classname, wclass,
						    NAME_MAX_WIDE),
				       wtitle, style, x, y, width, height,
				       parent, menu, inst, param);
		free(wtitle);
	} else {
		if (title != NULL) {
			atitle = nsws_utf8_to_local(title);
		}
		hwnd = CreateWindowExA(exstyle, classname, atitle, style,
				       x, y, width, height,
				       parent, menu, inst, param);
		free(atitle);
	}
	return hwnd;
}

/* exported interface documented in win32legacy/wide.h */
LRESULT nsws_def_window_proc(HWND hwnd, UINT msg, WPARAM wparam,
			     LPARAM lparam)
{
	if (nsws_is_nt()) {
		return DefWindowProcW(hwnd, msg, wparam, lparam);
	}
	return DefWindowProcA(hwnd, msg, wparam, lparam);
}

/* exported interface documented in win32legacy/wide.h */
BOOL nsws_set_window_text(HWND hwnd, const char *text)
{
	WCHAR *w;
	char *a;
	BOOL res = FALSE;

	if (nsws_is_nt()) {
		w = nsws_utf8_to_wide_dup(text, -1, NULL);
		if (w != NULL) {
			res = SetWindowTextW(hwnd, w);
			free(w);
		}
	} else {
		a = nsws_utf8_to_local(text);
		if (a != NULL) {
			res = SetWindowTextA(hwnd, a);
			free(a);
		}
	}
	return res;
}

/* exported interface documented in win32legacy/wide.h */
UINT nsws_char_code(WPARAM wparam)
{
	static char lead = 0; /* first byte of a double-byte character */
	char mb[2];
	WCHAR wc;
	int n;

	if (nsws_is_nt() || (lead == 0 && wparam < 0x80)) {
		return (UINT)wparam;
	}
	if (lead != 0) {
		mb[0] = lead;
		mb[1] = (char)wparam;
		n = 2;
		lead = 0;
	} else if (IsDBCSLeadByte((BYTE)wparam)) {
		lead = (char)wparam;
		return 0;
	} else {
		mb[0] = (char)wparam;
		n = 1;
	}
	if (MultiByteToWideChar(CP_ACP, 0, mb, n, &wc, 1) != 1) {
		return 0;
	}
	return wc;
}
