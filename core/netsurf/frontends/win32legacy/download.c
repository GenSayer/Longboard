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
 * windows frontend download implementation
 *
 * \todo The windows download functionality is very buggy this needs redoing
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <shellapi.h>

#include "utils/log.h"
#include "utils/messages.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/utils.h"
#include "utils/string.h"
#include "netsurf/download.h"
#include "desktop/download.h"

#include "win32legacy/download.h"
#include "win32legacy/window.h"
#include "win32legacy/gui.h"
#include "win32legacy/resourceid.h"
#include "win32legacy/schedule.h"

/* How often the list is redrawn while something is downloading, in ms */
#define DOWNLOAD_TICK 500

/* Height of one row of the list, in pixels */
#define DOWNLOAD_ROW 42

/** One file in the Downloads window, for as long as it is listed */
struct gui_download_window {
	struct gui_download_window *next;
	download_context *ctx;	/**< NULL once the core has finished with it */
	char *name;		/**< file name, for display */
	char *path;		/**< where it is being written */
	FILE *file;
	uint64_t total;		/**< size, 0 if unknown */
	uint64_t received;
	uint64_t rate_bytes;	/**< received at the last speed sample */
	DWORD rate_tick;	/**< GetTickCount of the last speed sample */
	unsigned long speed;	/**< bytes a second */
	download_status status;
	bool destroy_ctx;	/**< ctx to destroy outside a core callback */
};

static struct gui_download_window *downloads;
static HWND download_hwnd;
static bool download_ticking;

static nsurl *next_url;
static char *next_path;


/** The list control, or NULL */
static HWND download_list(void)
{
	return (download_hwnd != NULL) ?
		GetDlgItem(download_hwnd, IDC_DL_LIST) : NULL;
}

static struct gui_download_window *download_selected(void)
{
	HWND list = download_list();
	LRESULT i;

	if (list == NULL) {
		return NULL;
	}
	i = SendMessage(list, LB_GETCURSEL, 0, 0);
	if (i == LB_ERR) {
		return NULL;
	}
	return (struct gui_download_window *)
		SendMessage(list, LB_GETITEMDATA, (WPARAM)i, 0);
}

static void download_update_buttons(void)
{
	struct gui_download_window *w = download_selected();
	struct gui_download_window *d;
	bool finished = false;

	if (download_hwnd == NULL) {
		return;
	}
	for (d = downloads; d != NULL; d = d->next) {
		if (d->status != DOWNLOAD_WORKING) {
			finished = true;
		}
	}
	EnableWindow(GetDlgItem(download_hwnd, IDC_DL_CANCEL),
		     w != NULL && w->status == DOWNLOAD_WORKING);
	EnableWindow(GetDlgItem(download_hwnd, IDC_DL_OPEN),
		     w != NULL && w->status == DOWNLOAD_COMPLETE);
	EnableWindow(GetDlgItem(download_hwnd, IDC_DL_FOLDER), w != NULL);
	EnableWindow(GetDlgItem(download_hwnd, IDC_DL_CLEAR), finished);
}

static void download_redraw(void)
{
	HWND list = download_list();

	if (list != NULL) {
		InvalidateRect(list, NULL, FALSE);
	}
	download_update_buttons();
}

/** Text for the second line of a row */
static void download_status_text(const struct gui_download_window *w,
				 char *text)
{
	char got[32];
	char all[32];
	char speed[32];

	strcpy(got, human_friendly_bytesize(w->received));
	strcpy(all, human_friendly_bytesize(w->total));
	strcpy(speed, human_friendly_bytesize(w->speed));

	switch (w->status) {
	case DOWNLOAD_COMPLETE:
		sprintf(text, "Done, %s", got);
		break;
	case DOWNLOAD_ERROR:
		strcpy(text, "Failed");
		break;
	case DOWNLOAD_CANCELED:
		strcpy(text, "Cancelled");
		break;
	default:
		if (w->total == 0) {
			sprintf(text, "%s, %s/s", got, speed);
		} else if (w->speed == 0) {
			sprintf(text, "%s of %s", got, all);
		} else {
			unsigned long left = (unsigned long)
				((w->total - w->received) / w->speed);

			if (left >= 3600) {
				sprintf(text, "%s of %s, %s/s, %lu h %lu m left",
					got, all, speed, left / 3600,
					(left / 60) % 60);
			} else if (left >= 60) {
				sprintf(text, "%s of %s, %s/s, %lu m %lu s left",
					got, all, speed, left / 60, left % 60);
			} else {
				sprintf(text, "%s of %s, %s/s, %lu s left",
					got, all, speed, left);
			}
		}
		break;
	}
}

static void download_draw_item(const DRAWITEMSTRUCT *d)
{
	const struct gui_download_window *w =
		(const struct gui_download_window *)d->itemData;
	char text[160];
	RECT r = d->rcItem;
	RECT bar;
	bool selected = (d->itemState & ODS_SELECTED) != 0;
	HBRUSH brush;

	if (d->itemID == (UINT)-1 || w == NULL) {
		return;
	}

	brush = CreateSolidBrush(GetSysColor(selected ? COLOR_HIGHLIGHT :
					     COLOR_WINDOW));
	FillRect(d->hDC, &r, brush);
	DeleteObject(brush);

	SetBkMode(d->hDC, TRANSPARENT);
	SetTextColor(d->hDC, GetSysColor(selected ? COLOR_HIGHLIGHTTEXT :
					 COLOR_WINDOWTEXT));
	r.left += 4;
	r.right -= 4;
	r.top += 2;
	DrawTextA(d->hDC, w->name, -1, &r,
		  DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

	download_status_text(w, text);
	r.top += 14;
	DrawTextA(d->hDC, text, -1, &r,
		  DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

	/* a bar only when there is a fraction to show */
	if (w->status == DOWNLOAD_WORKING && w->total != 0) {
		bar = r;
		bar.top = d->rcItem.top + 31;
		bar.bottom = bar.top + 7;
		FrameRect(d->hDC, &bar, GetSysColorBrush(COLOR_BTNSHADOW));
		InflateRect(&bar, -1, -1);
		bar.right = bar.left + (LONG)(((bar.right - bar.left) *
					       (w->received / 1024 + 0)) /
					      (w->total / 1024 + 1));
		brush = CreateSolidBrush(GetSysColor(COLOR_HIGHLIGHT));
		FillRect(d->hDC, &bar, selected ?
			 GetSysColorBrush(COLOR_WINDOW) : brush);
		DeleteObject(brush);
	}

	if ((d->itemState & ODS_FOCUS) != 0) {
		DrawFocusRect(d->hDC, &d->rcItem);
	}
}

/** Remove a download from the list control */
static void download_list_remove(struct gui_download_window *w)
{
	HWND list = download_list();
	LRESULT n, i;

	if (list == NULL) {
		return;
	}
	n = SendMessage(list, LB_GETCOUNT, 0, 0);
	for (i = 0; i < n; i++) {
		if ((struct gui_download_window *)
		    SendMessage(list, LB_GETITEMDATA, (WPARAM)i, 0) == w) {
			SendMessage(list, LB_DELETESTRING, (WPARAM)i, 0);
			return;
		}
	}
}

static void download_free(struct gui_download_window *w)
{
	free(w->name);
	free(w->path);
	free(w);
}

/** Close the file; a download that didn't finish leaves nothing behind */
static void download_close_file(struct gui_download_window *w)
{
	if (w->file != NULL) {
		fclose(w->file);
		w->file = NULL;
		if (w->status != DOWNLOAD_COMPLETE) {
			DeleteFileA(w->path);
		}
	}
}

static void download_cancel(struct gui_download_window *w)
{
	w->status = DOWNLOAD_CANCELED;
	download_close_file(w);
	if (w->ctx != NULL) {
		download_context_abort(w->ctx);
		download_context_destroy(w->ctx);
		w->ctx = NULL;
	}
	download_redraw();
}

static void download_clear_finished(void)
{
	struct gui_download_window **p = &downloads;

	while (*p != NULL) {
		struct gui_download_window *w = *p;

		if (w->status != DOWNLOAD_WORKING && !w->destroy_ctx) {
			*p = w->next;
			download_list_remove(w);
			download_free(w);
		} else {
			p = &w->next;
		}
	}
	download_redraw();
}

/** Open a download, or if \a folder then the folder it is in */
static void download_open(const struct gui_download_window *w, bool folder)
{
	char *dir;
	char *slash;

	if (!folder) {
		ShellExecuteA(download_hwnd, "open", w->path, NULL, NULL,
			      SW_SHOWNORMAL);
		return;
	}
	dir = strdup(w->path);
	if (dir == NULL) {
		return;
	}
	slash = strrchr(dir, '\\');
	if (slash != NULL) {
		*slash = '\0';
		ShellExecuteA(download_hwnd, "open", dir, NULL, NULL,
			      SW_SHOWNORMAL);
	}
	free(dir);
}

static void download_size_controls(HWND hwnd)
{
	RECT r;
	int w, h, x;
	int gap = 6;
	int bw = 76, bh = 24;
	static const int ids[] = {
		IDC_DL_CANCEL, IDC_DL_OPEN, IDC_DL_FOLDER, IDC_DL_CLEAR
	};
	int i;

	GetClientRect(hwnd, &r);
	w = r.right;
	h = r.bottom;
	MoveWindow(GetDlgItem(hwnd, IDC_DL_LIST), gap, gap, w - gap * 2,
		   h - bh - gap * 3, TRUE);
	x = gap;
	for (i = 0; i < 4; i++) {
		MoveWindow(GetDlgItem(hwnd, ids[i]), x, h - bh - gap, bw, bh,
			   TRUE);
		x += bw + gap;
	}
}

static INT_PTR CALLBACK
download_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	struct gui_download_window *w;

	switch (msg) {
	case WM_INITDIALOG:
		download_size_controls(hwnd);
		return TRUE;

	case WM_SIZE:
		download_size_controls(hwnd);
		return TRUE;

	case WM_MEASUREITEM:
		((MEASUREITEMSTRUCT *)lparam)->itemHeight = DOWNLOAD_ROW;
		return TRUE;

	case WM_DRAWITEM:
		download_draw_item((const DRAWITEMSTRUCT *)lparam);
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(wparam)) {
		case IDC_DL_LIST:
			if (HIWORD(wparam) == LBN_SELCHANGE) {
				download_update_buttons();
			} else if (HIWORD(wparam) == LBN_DBLCLK) {
				w = download_selected();
				if (w != NULL &&
				    w->status == DOWNLOAD_COMPLETE) {
					download_open(w, false);
				}
			}
			return TRUE;

		case IDC_DL_CANCEL:
			w = download_selected();
			if (w != NULL && w->status == DOWNLOAD_WORKING) {
				download_cancel(w);
			}
			return TRUE;

		case IDC_DL_OPEN:
			w = download_selected();
			if (w != NULL && w->status == DOWNLOAD_COMPLETE) {
				download_open(w, false);
			}
			return TRUE;

		case IDC_DL_FOLDER:
			w = download_selected();
			if (w != NULL) {
				download_open(w, true);
			}
			return TRUE;

		case IDC_DL_CLEAR:
			download_clear_finished();
			return TRUE;

		case IDCANCEL:
			ShowWindow(hwnd, SW_HIDE);
			return TRUE;
		}
		break;

	case WM_CLOSE:
		/* the list stays, like the downloads in it */
		ShowWindow(hwnd, SW_HIDE);
		return TRUE;
	}
	return FALSE;
}

/* exported interface documented in win32legacy/download.h */
void nsws_download_show(HWND owner)
{
	struct gui_download_window *w;

	if (download_hwnd == NULL) {
		download_hwnd = CreateDialog(hinst,
					     MAKEINTRESOURCE(IDD_DOWNLOADS),
					     NULL, download_proc);
		if (download_hwnd == NULL) {
			return;
		}
		nsw32_add_dialog(download_hwnd);
		for (w = downloads; w != NULL; w = w->next) {
			SendMessage(download_list(), LB_ADDSTRING, 0,
				    (LPARAM)w);
		}
	}
	(void)owner;
	download_update_buttons();
	ShowWindow(download_hwnd, SW_SHOWNORMAL);
	SetForegroundWindow(download_hwnd);
}

/* exported interface documented in win32legacy/download.h */
void nsws_download_set_next_path(struct nsurl *url, const char *path)
{
	if (next_url != NULL) {
		nsurl_unref(next_url);
		next_url = NULL;
	}
	free(next_path);
	next_path = strdup(path);
	if (next_path != NULL) {
		next_url = nsurl_ref(url);
	}
}

/* exported interface documented in win32legacy/download.h */
void nsws_download_finalise(void)
{
	while (downloads != NULL) {
		struct gui_download_window *w = downloads;

		downloads = w->next;
		if (w->status == DOWNLOAD_WORKING) {
			w->status = DOWNLOAD_CANCELED;
		}
		download_close_file(w);
		download_free(w);
	}
	if (download_hwnd != NULL) {
		nsw32_del_dialog(download_hwnd);
		DestroyWindow(download_hwnd);
		download_hwnd = NULL;
	}
	if (next_url != NULL) {
		nsurl_unref(next_url);
		next_url = NULL;
	}
	free(next_path);
	next_path = NULL;
}

/** Keeps the list up to date while anything is downloading */
static void download_tick(void *p)
{
	struct gui_download_window *w;
	bool active = false;
	DWORD now = GetTickCount();

	(void)p;
	for (w = downloads; w != NULL; w = w->next) {
		if (w->destroy_ctx) {
			w->destroy_ctx = false;
			if (w->ctx != NULL) {
				download_context_destroy(w->ctx);
				w->ctx = NULL;
			}
		}
		if (w->status == DOWNLOAD_WORKING) {
			DWORD elapsed = now - w->rate_tick;

			active = true;
			if (elapsed >= 1000) {
				w->speed = (unsigned long)
					((w->received - w->rate_bytes) * 1000 /
					 elapsed);
				w->rate_bytes = w->received;
				w->rate_tick = now;
			}
		}
	}
	download_redraw();
	if (active) {
		win32_schedule(DOWNLOAD_TICK, download_tick, NULL);
	} else {
		download_ticking = false;
	}
}

/**
 * The leaf of a url to save it under, with anything Windows won't take in a
 * file name replaced.
 */
static char *download_leaf_name(download_context *ctx)
{
	const char *name = download_context_get_filename(ctx);
	char *leaf;
	char *p;

	leaf = strdup((name != NULL && name[0] != '\0') ? name : "download");
	if (leaf == NULL) {
		return NULL;
	}
	for (p = leaf; *p != '\0'; p++) {
		if (strchr("\\/:*?\"<>|", *p) != NULL ||
		    (unsigned char)*p < 32) {
			*p = '_';
		}
	}
	return leaf;
}

/** Whether a file or folder of that name exists */
static bool download_exists(const char *path)
{
	return GetFileAttributesA(path) != (DWORD)-1;
}

/**
 * Where a download goes: the downloads directory option, else a folder beside
 * the EXE (there is no shell folder API on Windows 95 or NT 3.51).  A name
 * already in use gets a number, so nothing is overwritten.
 */
static char *download_destination(const char *leaf)
{
	char *path = malloc(PATH_MAX);
	char dir[PATH_MAX];
	const char *dot;
	size_t stem;
	int n;

	if (path == NULL) {
		return NULL;
	}
	dir[0] = '\0';
	if (nsoption_charp(downloads_directory) != NULL &&
	    strlen(nsoption_charp(downloads_directory)) < PATH_MAX - 2) {
		strcpy(dir, nsoption_charp(downloads_directory));
	} else if (nsws_app_dir("Downloads", dir, PATH_MAX) != NSERROR_OK) {
		dir[0] = '\0';
	}
	if (dir[0] != '\0') {
		CreateDirectoryA(dir, NULL);
		strcat(dir, "\\");
	}
	if (strlen(dir) + strlen(leaf) + 16 >= PATH_MAX) {
		free(path);
		return NULL;
	}

	sprintf(path, "%s%s", dir, leaf);
	dot = strrchr(leaf, '.');
	stem = (dot != NULL) ? (size_t)(dot - leaf) : strlen(leaf);
	for (n = 1; download_exists(path) && n < 1000; n++) {
		sprintf(path, "%s%.*s (%d)%s", dir, (int)stem, leaf, n,
			leaf + stem);
	}
	return path;
}

static struct gui_download_window *
gui_download_window_create(download_context *ctx, struct gui_window *gui)
{
	struct gui_download_window *w;
	bool same = false;

	w = calloc(1, sizeof(*w));
	if (w == NULL) {
		win32_warning(messages_get("NoMemory"), 0);
		return NULL;
	}

	/* a location already chosen with Save As */
	if (next_url != NULL &&
	    nsurl_compare(next_url, download_context_get_url(ctx),
			  NSURL_COMPLETE)) {
		same = true;
	}
	w->name = download_leaf_name(ctx);
	if (same) {
		const char *slash = strrchr(next_path, '\\');

		free(w->name);
		w->name = strdup((slash != NULL) ? slash + 1 : next_path);
		w->path = next_path;
		next_path = NULL;
		nsurl_unref(next_url);
		next_url = NULL;
	} else if (w->name != NULL) {
		w->path = download_destination(w->name);
	}
	if (w->name == NULL || w->path == NULL) {
		win32_warning(messages_get("NoMemory"), 0);
		download_free(w);
		return NULL;
	}

	w->file = fopen(w->path, "wb");
	if (w->file == NULL) {
		win32_warning(messages_get("FileOpenWriteError"), w->path);
		download_free(w);
		return NULL;
	}

	w->ctx = ctx;
	w->total = download_context_get_total_length(ctx);
	w->rate_tick = GetTickCount();
	w->status = DOWNLOAD_WORKING;
	NSLOG(netsurf, INFO, ("download %s to %s", w->name, w->path));

	w->next = downloads;
	downloads = w;

	/* a new window lists everything; an open one needs telling */
	if (download_list() != NULL) {
		SendMessage(download_list(), LB_ADDSTRING, 0, (LPARAM)w);
	}
	nsws_download_show(gui != NULL ? gui_window_main_window(gui) : NULL);
	if (!download_ticking) {
		download_ticking = true;
		win32_schedule(DOWNLOAD_TICK, download_tick, NULL);
	}
	return w;
}

static nserror
gui_download_window_data(struct gui_download_window *w, const char *data,
			 unsigned int size)
{
	if (w == NULL || w->file == NULL) {
		return NSERROR_SAVE_FAILED;
	}
	if (fwrite(data, 1, size, w->file) != size) {
		/* the disk is full, say; the core stops the fetch, and the
		 * context can't be destroyed inside its callback */
		NSLOG(netsurf, INFO, ("write error on %s", w->path));
		w->status = DOWNLOAD_ERROR;
		download_close_file(w);
		w->destroy_ctx = true;
		return NSERROR_SAVE_FAILED;
	}
	w->received += size;
	return NSERROR_OK;
}

static void gui_download_window_error(struct gui_download_window *w,
				      const char *error_msg)
{
	NSLOG(netsurf, INFO, ("error %s", error_msg));
	if (w == NULL) {
		return;
	}
	w->status = DOWNLOAD_ERROR;
	download_close_file(w);
	if (w->ctx != NULL) {
		download_context_destroy(w->ctx);
		w->ctx = NULL;
	}
	w->destroy_ctx = false;
	download_redraw();
}

static void gui_download_window_done(struct gui_download_window *w)
{
	if (w == NULL) {
		return;
	}
	if (w->status == DOWNLOAD_WORKING) {
		w->status = DOWNLOAD_COMPLETE;
	}
	download_close_file(w);
	if (w->ctx != NULL) {
		download_context_destroy(w->ctx);
		w->ctx = NULL;
	}
	w->destroy_ctx = false;
	download_redraw();
}

static struct gui_download_table download_table = {
	/* .create = */ gui_download_window_create,
	/* .data = */ gui_download_window_data,
	/* .error = */ gui_download_window_error,
	/* .done = */ gui_download_window_done,
};

struct gui_download_table *win32_download_table = &download_table;
