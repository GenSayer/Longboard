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
 * Vim-style keys, after NeoSurf's visurf frontend.
 *
 * Only keys the page doesn't take (so never while typing in a field):
 *   j k h l   scroll a line down, up, left, right
 *   d u       a page down, up
 *   gg G      top, bottom
 *   H L       back, forward
 *   r         reload
 *   U         next user agent (Tools > User Agent), and reload
 *   f         link hints: each visible link gets a label; type it to
 *             follow the link, Escape to give up
 * The vim_keys option turns them off.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "utils/errors.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "netsurf/content.h"
#include "netsurf/browser_window.h"
#include "desktop/browser_history.h"
#include "content/hlcache.h"
#include <dom/dom.h>
#include "content/handlers/html/box.h"
#include "content/handlers/html/box_inspect.h"
#include "content/handlers/html/html_save.h"

#include "win32legacy/window.h"
#include "win32legacy/vimkeys.h"
#include "win32legacy/prefs.h"

/** Most links labelled */
#define HINT_MAX 676

struct hint {
	int x, y;		/**< document coordinates */
	nsurl *url;
};

static struct {
	struct gui_window *gw;	/**< window showing hints, or NULL */
	struct hint *hints;
	int count;
	int digits;		/**< label length: 1 or 2 letters */
	char typed[3];
	int ntyped;
} vk;

/** A 'g' waits for its second 'g' */
static bool vk_pending_g = false;

static void hint_label(int i, int digits, char *out)
{
	if (digits == 1) {
		out[0] = (char) ('a' + i);
		out[1] = '\0';
	} else {
		out[0] = (char) ('a' + i / 26);
		out[1] = (char) ('a' + i % 26);
		out[2] = '\0';
	}
}

static void hints_end(void)
{
	struct gui_window *gw = vk.gw;

	free(vk.hints);
	vk.hints = NULL;
	vk.count = 0;
	vk.ntyped = 0;
	vk.gw = NULL;
	if (gw != NULL)
		InvalidateRect(gw->drawingarea, NULL, FALSE);
}

/* Collect the visible links, one hint for each run of boxes with a link */
static void hints_collect(struct box *b, const RECT *view, nsurl **last)
{
	for (; b != NULL && vk.count < HINT_MAX; b = b->next) {
		if (b->href != NULL && (b->type == BOX_INLINE ||
				b->type == BOX_BLOCK ||
				b->type == BOX_INLINE_BLOCK ||
				b->type == BOX_TEXT || b->object != NULL) &&
				b->href != *last) {
			int x, y;

			box_coords(b, &x, &y);
			if (x + b->width >= view->left && x <= view->right &&
					y + b->height >= view->top &&
					y <= view->bottom &&
					b->width > 0) {
				vk.hints[vk.count].x = x;
				vk.hints[vk.count].y = y;
				vk.hints[vk.count].url = b->href;
				vk.count++;
				*last = b->href;
			}
		}
		if (b->children != NULL)
			hints_collect(b->children, view, last);
	}
}

static void hints_start(struct gui_window *gw)
{
	struct hlcache_handle *h = browser_window_get_content(gw->bw);
	struct box *root;
	RECT rc;
	RECT view;
	float scale = browser_window_get_scale(gw->bw);
	nsurl *last = NULL;

	hints_end();
	if (h == NULL || content_get_type(h) != CONTENT_HTML)
		return;
	root = html_get_box_tree(h);
	if (root == NULL)
		return;

	vk.hints = malloc(HINT_MAX * sizeof(struct hint));
	if (vk.hints == NULL)
		return;
	if (scale <= 0)
		scale = 1;
	GetClientRect(gw->drawingarea, &rc);
	view.left = (int) (gw->scrollx / scale);
	view.top = (int) (gw->scrolly / scale);
	view.right = (int) ((gw->scrollx + rc.right) / scale);
	view.bottom = (int) ((gw->scrolly + rc.bottom) / scale);

	vk.count = 0;
	hints_collect(root, &view, &last);
	if (vk.count == 0) {
		free(vk.hints);
		vk.hints = NULL;
		return;
	}
	vk.digits = (vk.count > 26) ? 2 : 1;
	vk.ntyped = 0;
	vk.gw = gw;
	InvalidateRect(gw->drawingarea, NULL, FALSE);
}

/* A letter typed while hints show */
static void hints_key(uint32_t key)
{
	char label[3];
	int i;

	if (key == 27) {
		hints_end();
		return;
	}
	if (key < 'a' || key > 'z')
		return;
	vk.typed[vk.ntyped++] = (char) key;
	vk.typed[vk.ntyped] = '\0';
	if (vk.ntyped < vk.digits) {
		InvalidateRect(vk.gw->drawingarea, NULL, FALSE);
		return;
	}

	for (i = 0; i < vk.count; i++) {
		hint_label(i, vk.digits, label);
		if (strcmp(label, vk.typed) == 0) {
			struct browser_window *bw = vk.gw->bw;
			nsurl *url = nsurl_ref(vk.hints[i].url);

			hints_end();
			browser_window_navigate(bw, url, NULL,
					BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
			nsurl_unref(url);
			return;
		}
	}
	hints_end();
}

/* exported interface documented in win32legacy/vimkeys.h */
bool nsws_vim_hints_active(struct gui_window *gw)
{
	return vk.gw != NULL && vk.gw == gw;
}

/* exported interface documented in win32legacy/vimkeys.h */
bool nsws_vim_key(struct gui_window *gw, HWND hwnd, uint32_t key)
{
	bool g = vk_pending_g;

	if (vk.gw != NULL) {
		if (vk.gw == gw) {
			hints_key(key);
			return true;
		}
		hints_end();
	}
	if (!nsoption_bool(vim_keys))
		return false;

	vk_pending_g = false;
	switch (key) {
	case 'j':
		SendMessage(hwnd, WM_VSCROLL, MAKELONG(SB_LINEDOWN, 0), 0);
		break;
	case 'k':
		SendMessage(hwnd, WM_VSCROLL, MAKELONG(SB_LINEUP, 0), 0);
		break;
	case 'h':
		SendMessage(hwnd, WM_HSCROLL, MAKELONG(SB_LINEUP, 0), 0);
		break;
	case 'l':
		SendMessage(hwnd, WM_HSCROLL, MAKELONG(SB_LINEDOWN, 0), 0);
		break;
	case 'd':
		SendMessage(hwnd, WM_VSCROLL, MAKELONG(SB_PAGEDOWN, 0), 0);
		break;
	case 'u':
		SendMessage(hwnd, WM_VSCROLL, MAKELONG(SB_PAGEUP, 0), 0);
		break;
	case 'g':
		if (g)
			SendMessage(hwnd, WM_VSCROLL, MAKELONG(SB_TOP, 0), 0);
		else
			vk_pending_g = true;
		break;
	case 'G':
		SendMessage(hwnd, WM_VSCROLL, MAKELONG(SB_BOTTOM, 0), 0);
		break;
	case 'H':
		if (browser_window_history_back_available(gw->bw))
			browser_window_history_back(gw->bw, false);
		break;
	case 'L':
		if (browser_window_history_forward_available(gw->bw))
			browser_window_history_forward(gw->bw, false);
		break;
	case 'r':
		browser_window_reload(gw->bw, false);
		break;
	case 'U': {
		/* next user agent (Tools > User Agent), then reload */
		char msg[96];
		const char *label = nsws_ua_cycle();
		nsws_ua_menu_check(gw->mainmenu);
		browser_window_reload(gw->bw, true);
		_snprintf(msg, sizeof msg, "User agent: %s",
			  label != NULL ? label : "");
		msg[sizeof msg - 1] = '\0';
		if (gw->statusbar != NULL)
			SetWindowText(gw->statusbar, msg);
		break;
	}
	case 'f':
		hints_start(gw);
		break;
	default:
		return false;
	}
	return true;
}

/* exported interface documented in win32legacy/vimkeys.h */
void nsws_vim_paint(struct gui_window *gw, HDC hdc)
{
	float scale;
	HFONT font, old_font;
	HBRUSH brush;
	int i, old_mode;
	COLORREF old_colour;
	UINT old_align;
	char label[3];

	if (vk.gw != gw || vk.count == 0)
		return;
	scale = browser_window_get_scale(gw->bw);
	if (scale <= 0)
		scale = 1;

	font = (HFONT) GetStockObject(ANSI_VAR_FONT);
	old_font = SelectObject(hdc, font);
	brush = CreateSolidBrush(RGB(255, 221, 51));
	old_mode = SetBkMode(hdc, TRANSPARENT);
	old_colour = SetTextColor(hdc, RGB(0, 0, 0));
	/* the plotters leave the alignment on the baseline */
	old_align = SetTextAlign(hdc, TA_LEFT | TA_TOP | TA_NOUPDATECP);

	for (i = 0; i < vk.count; i++) {
		SIZE sz;
		RECT r;
		int len;

		hint_label(i, vk.digits, label);
		/* typed letters narrow the labels shown */
		if (vk.ntyped > 0 && strncmp(label, vk.typed, vk.ntyped) != 0)
			continue;
		len = (int) strlen(label);
		GetTextExtentPoint32A(hdc, label, len, &sz);
		r.left = (int) (vk.hints[i].x * scale) - gw->scrollx;
		r.top = (int) (vk.hints[i].y * scale) - gw->scrolly;
		r.right = r.left + sz.cx + 4;
		r.bottom = r.top + sz.cy + 2;
		FillRect(hdc, &r, brush);
		FrameRect(hdc, &r, (HBRUSH) GetStockObject(BLACK_BRUSH));
		TextOutA(hdc, r.left + 2, r.top + 1, label, len);
	}

	SetTextAlign(hdc, old_align);
	SetTextColor(hdc, old_colour);
	SetBkMode(hdc, old_mode);
	SelectObject(hdc, old_font);
	DeleteObject(brush);
}
