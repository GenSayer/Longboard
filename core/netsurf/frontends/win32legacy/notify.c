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
 * Web Notifications as small topmost windows at the bottom right of the
 * screen, newest at the bottom, each gone after 6 seconds or a click.
 * Plain USER and GDI, ANSI text: works from NT 3.51 and Windows 95 up.
 */

#include "win32legacy/compat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "content/handlers/javascript/notify.h"
#include "win32legacy/wide.h"
#include "win32legacy/notify.h"

#define TOASTS 6
#define TOAST_W 300
#define TOAST_H 72
#define TOAST_MS 6000

static struct toast {
	HWND hwnd;
	int id;
	char *title, *body;
} toasts[TOASTS];

static const char toast_class[] = "nswstoast";
static HFONT bold_font = NULL;

/* UTF-8 to the ANSI code page, malloc'd */
static char *ansi(const char *utf8)
{
	int wl = 0, n;
	WCHAR *w = nsws_utf8_to_wide_dup(utf8, (int) strlen(utf8), &wl);
	char *a;
	if (w == NULL)
		return NULL;
	n = WideCharToMultiByte(CP_ACP, 0, w, wl, NULL, 0, NULL, NULL);
	a = malloc(n + 1);
	if (a != NULL) {
		WideCharToMultiByte(CP_ACP, 0, w, wl, a, n, NULL, NULL);
		a[n] = 0;
	}
	free(w);
	return a;
}

static struct toast *toast_of(HWND h)
{
	int i;
	for (i = 0; i < TOASTS; i++)
		if (toasts[i].hwnd == h)
			return &toasts[i];
	return NULL;
}

/* stacked up from the bottom right of the work area */
static void toast_place(void)
{
	RECT wa;
	int i, n = 0;
	if (!SystemParametersInfo(SPI_GETWORKAREA, 0, &wa, 0)) {
		wa.left = 0; wa.top = 0;
		wa.right = GetSystemMetrics(SM_CXSCREEN);
		wa.bottom = GetSystemMetrics(SM_CYSCREEN);
	}
	for (i = 0; i < TOASTS; i++) {
		if (toasts[i].hwnd == NULL)
			continue;
		SetWindowPos(toasts[i].hwnd, HWND_TOPMOST, wa.right - TOAST_W - 8,
			wa.bottom - (n + 1) * (TOAST_H + 6), TOAST_W, TOAST_H,
			SWP_NOACTIVATE);
		n++;
	}
}

static LRESULT CALLBACK toast_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	struct toast *t = toast_of(h);
	PAINTSTRUCT ps;
	RECT r;
	HDC dc;
	HFONT old;

	switch (msg) {
	case WM_PAINT:
		dc = BeginPaint(h, &ps);
		GetClientRect(h, &r);
		{
			/* tooltip colours, set here: NT 3.51 has no COLOR_INFOBK */
			HBRUSH bg = CreateSolidBrush(RGB(255, 255, 225));
			FillRect(dc, &r, bg);
			DeleteObject(bg);
		}
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, RGB(0, 0, 0));
		if (t != NULL) {
			r.left += 8; r.right -= 8; r.top += 6;
			old = (HFONT) SelectObject(dc, bold_font != NULL ? bold_font :
				GetStockObject(SYSTEM_FONT));
			DrawTextA(dc, t->title, -1, &r, DT_SINGLELINE |
				DT_END_ELLIPSIS | DT_NOPREFIX);
			SelectObject(dc, GetStockObject(ANSI_VAR_FONT));
			r.top += 20;
			DrawTextA(dc, t->body, -1, &r, DT_WORDBREAK | DT_NOPREFIX |
				DT_END_ELLIPSIS);
			SelectObject(dc, old);
		}
		EndPaint(h, &ps);
		return 0;
	case WM_LBUTTONUP:
		if (t != NULL)
			ns_notify_event(t->id, true);
		DestroyWindow(h);
		return 0;
	case WM_TIMER:
		DestroyWindow(h);
		return 0;
	case WM_DESTROY:
		if (t != NULL) {
			KillTimer(h, 1);
			ns_notify_event(t->id, false);
			free(t->title);
			free(t->body);
			memset(t, 0, sizeof *t);
			toast_place();
		}
		return 0;
	case WM_MOUSEACTIVATE:
		return MA_NOACTIVATE;
	}
	(void) wp; (void) lp;
	return DefWindowProc(h, msg, wp, lp);
}

static bool toast_show(int id, const char *title, const char *body)
{
	static bool registered = false;
	struct toast *t = NULL;
	int i;

	if (!registered) {
		WNDCLASS wc;
		memset(&wc, 0, sizeof wc);
		wc.lpfnWndProc = toast_proc;
		wc.hInstance = GetModuleHandle(NULL);
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = toast_class;
		if (!RegisterClass(&wc))
			return false;
		registered = true;
		bold_font = CreateFont(-13, 0, 0, 0, FW_BOLD, 0, 0, 0,
			DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
			DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "MS Sans Serif");
	}
	for (i = 0; i < TOASTS; i++) {
		if (toasts[i].hwnd == NULL) {
			t = &toasts[i];
			break;
		}
	}
	if (t == NULL) {
		/* the oldest makes room */
		DestroyWindow(toasts[0].hwnd);
		for (i = 0; i < TOASTS; i++)
			if (toasts[i].hwnd == NULL) { t = &toasts[i]; break; }
		if (t == NULL)
			return false;
	}
	t->id = id;
	t->title = ansi(title);
	t->body = ansi(body);
	if (t->title == NULL || t->body == NULL) {
		free(t->title); free(t->body);
		memset(t, 0, sizeof *t);
		return false;
	}
	t->hwnd = CreateWindowEx(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, toast_class,
		"", WS_POPUP | WS_BORDER, 0, 0, TOAST_W, TOAST_H, NULL, NULL,
		GetModuleHandle(NULL), NULL);
	if (t->hwnd == NULL) {
		free(t->title); free(t->body);
		memset(t, 0, sizeof *t);
		return false;
	}
	SetTimer(t->hwnd, 1, TOAST_MS, NULL);
	toast_place();
	ShowWindow(t->hwnd, SW_SHOWNOACTIVATE);
	UpdateWindow(t->hwnd);
	return true;
}

static void toast_close(int id)
{
	int i;
	for (i = 0; i < TOASTS; i++)
		if (toasts[i].hwnd != NULL && toasts[i].id == id)
			DestroyWindow(toasts[i].hwnd);
}

static bool toast_ask(const char *origin)
{
	char *o = ansi(origin), msg[400];
	int r;
	_snprintf(msg, sizeof msg - 1,
		"Allow %s to show notifications?", o != NULL ? o : "this page");
	msg[sizeof msg - 1] = 0;
	free(o);
	r = MessageBoxA(GetActiveWindow(), msg, "Longboard",
		MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
	return r == IDYES;
}

static const struct ns_notify_table notify_table = {
	toast_show, toast_close, toast_ask
};

void win32_notify_init(void)
{
	ns_notify = &notify_table;
}
