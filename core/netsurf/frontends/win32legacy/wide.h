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
 *
 * MultiByteToWideChar and WideCharToMultiByte only know CP_UTF8 from
 * NT 4 and Windows 98 on, so UTF-8 is converted here. Windows 95, 98
 * and ME implement only a handful of the wide ("W") calls, so windows
 * whose text is UTF-8 are Unicode windows on NT and ANSI windows (in the
 * system code page) on the others; NT 3.51 has no RegisterClassEx.
 */

#ifndef NETSURF_WIN32LEGACY_WIDE_H
#define NETSURF_WIN32LEGACY_WIDE_H

/**
 * Whether Windows is an NT version (and so has the wide calls).
 */
bool nsws_is_nt(void);

/**
 * UTF-8 to UTF-16, as MultiByteToWideChar does with CP_UTF8.
 *
 * Malformed sequences become U+FFFD.
 *
 * \param src UTF-8 text
 * \param srclen its length in bytes, or -1 if NUL-terminated (the NUL
 *               is then converted and counted too)
 * \param dst receives the UTF-16 text, or NULL to only count it
 * \param dstlen size of dst in WCHARs, or 0 to only count
 * \return WCHARs written (or needed), or 0 if dst is too small
 */
int nsws_utf8_to_wide(const char *src, int srclen, WCHAR *dst, int dstlen);

/**
 * UTF-16 to UTF-8, as WideCharToMultiByte does with CP_UTF8.
 *
 * Unpaired surrogates become U+FFFD.
 *
 * \param src UTF-16 text
 * \param srclen its length in WCHARs, or -1 if NUL-terminated (the NUL
 *               is then converted and counted too)
 * \param dst receives the UTF-8 text, or NULL to only count it
 * \param dstlen size of dst in bytes, or 0 to only count
 * \return bytes written (or needed), or 0 if dst is too small
 */
int nsws_wide_to_utf8(const WCHAR *src, int srclen, char *dst, int dstlen);

/**
 * UTF-8 to a new NUL-terminated UTF-16 string; free() it.
 *
 * \param src UTF-8 text
 * \param srclen its length in bytes, or -1 if NUL-terminated
 * \param outlen if not NULL, receives the length in WCHARs without the NUL
 * \return the string, or NULL if out of memory
 */
WCHAR *nsws_utf8_to_wide_dup(const char *src, int srclen, int *outlen);

/**
 * UTF-8 to a new NUL-terminated string in the system (ANSI) code page;
 * free() it. Characters the code page lacks become its default one.
 *
 * \param src UTF-8 text, NUL-terminated
 * \return the string, or NULL if out of memory
 */
char *nsws_utf8_to_local(const char *src);

/**
 * Convert a string in the ANSI code page (as the command line arrives,
 * on Windows 9x and NT alike) to UTF-8, NetSurf's own encoding.
 *
 * \return the new string (free() it), or NULL on error
 */
char *nsws_local_to_utf8(const char *src);

/**
 * Register a window class: RegisterClassW on NT, RegisterClassA on
 * the others. The class and menu names must be ASCII (or resource ids).
 */
ATOM nsws_register_class(const WNDCLASSA *wc);

/**
 * CreateWindowEx for a class registered with nsws_register_class.
 *
 * \param classname the class name (ASCII)
 * \param title the window text in UTF-8, or NULL
 */
HWND nsws_create_window(DWORD exstyle, const char *classname,
			const char *title, DWORD style,
			int x, int y, int width, int height,
			HWND parent, HMENU menu, HINSTANCE inst, LPVOID param);

/**
 * DefWindowProc for a window of a class from nsws_register_class.
 */
LRESULT nsws_def_window_proc(HWND hwnd, UINT msg, WPARAM wparam,
			     LPARAM lparam);

/**
 * SetWindowText with UTF-8 text, for a window of a class from
 * nsws_register_class.
 */
BOOL nsws_set_window_text(HWND hwnd, const char *text);

/**
 * The UTF-16 code unit of a WM_CHAR sent to a window of a class from
 * nsws_register_class.
 *
 * On NT that is the WPARAM. Elsewhere the WPARAM is a byte in the system
 * code page, and a double-byte character comes in two messages: for the
 * first one this returns 0 and keeps the byte for the second.
 */
UINT nsws_char_code(WPARAM wparam);

#endif
