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
 * Commands that act on the page in a window: the page context menu, opening
 * a file, find, view source and saving.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <commdlg.h>

#include "utils/errors.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/nsurl.h"
#include "netsurf/browser_window.h"
#include "netsurf/content.h"
#include "netsurf/search.h"
#include "desktop/browser_history.h"
#include "desktop/hotlist.h"
#include "desktop/save_complete.h"
#include "desktop/save_text.h"
#include "desktop/search.h"

#include "win32legacy/gui.h"
#include "win32legacy/download.h"
#include "win32legacy/pagecmd.h"
#include "win32legacy/print.h"
#include "win32legacy/resourceid.h"
#include "win32legacy/wide.h"
#include "win32legacy/window.h"

#ifdef OPENFILENAME_SIZE_VERSION_400
#define NS_OFN_SIZE OPENFILENAME_SIZE_VERSION_400
#else
#define NS_OFN_SIZE sizeof(OPENFILENAME)
#endif

#define NS_PATH_SIZE 1024


/** Show a short result in a window's status bar */
static void set_status(struct gui_window *gw, const char *text)
{
	SendMessage(gw->statusbar, WM_SETTEXT, 0, (LPARAM)text);
}


/**
 * Create a new window on a url, or report why not.
 */
static void open_in_new_window(struct gui_window *gw, nsurl *url)
{
	nserror ret;

	ret = browser_window_create(BW_CREATE_HISTORY | BW_CREATE_FOREGROUND,
				    url, NULL, gw->bw, NULL);
	if (ret != NSERROR_OK) {
		win32_warning(messages_get_errorcode(ret), 0);
	}
}


/* ---- bookmarks ---------------------------------------------------------- */

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_add_bookmark(struct gui_window *gw)
{
	nsurl *url = browser_window_access_url(gw->bw);
	nserror ret;

	if (url == NULL) {
		return;
	}
	if (hotlist_has_url(url)) {
		set_status(gw, "Already in your bookmarks");
		return;
	}
	ret = hotlist_add_url(url);
	if (ret == NSERROR_OK) {
		set_status(gw, "Added to your bookmarks");
	} else {
		win32_warning(messages_get_errorcode(ret), 0);
	}
}


/* ---- open file ---------------------------------------------------------- */

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_open_file(struct gui_window *gw)
{
	OPENFILENAMEA ofn;
	char path[NS_PATH_SIZE];
	nsurl *url;
	nserror ret;

	path[0] = '\0';
	memset(&ofn, 0, sizeof(ofn));
	ofn.lStructSize = NS_OFN_SIZE;
	ofn.hwndOwner = gw->main;
	ofn.lpstrFilter = "Web Pages (*.htm;*.html)\0*.htm;*.html\0"
		"Text Files (*.txt)\0*.txt\0"
		"Images\0*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.webp;*.jxl;*.svg\0"
		"All Files (*.*)\0*.*\0";
	ofn.nFilterIndex = 1;
	ofn.lpstrFile = path;
	ofn.nMaxFile = sizeof(path);
	ofn.lpstrTitle = "Open File";
	ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

	if (GetOpenFileNameA(&ofn) == FALSE) {
		return;
	}

	ret = netsurf_path_to_nsurl(path, &url);
	if (ret == NSERROR_OK) {
		ret = browser_window_navigate(gw->bw, url, NULL,
					      BW_NAVIGATE_HISTORY,
					      NULL, NULL, NULL);
		nsurl_unref(url);
	}
	if (ret != NSERROR_OK) {
		win32_warning(messages_get_errorcode(ret), 0);
	}
}


/* ---- find --------------------------------------------------------------- */

static HWND find_hwnd;
static struct gui_window *find_gw;

static void find_search(bool backwards)
{
	char text[256];
	char *utf8;
	search_flags_t flags;

	if (find_hwnd == NULL || find_gw == NULL || find_gw->bw == NULL) {
		return;
	}
	GetDlgItemTextA(find_hwnd, IDC_FIND_TEXT, text, sizeof(text));
	if (text[0] == '\0') {
		return;
	}
	if (!browser_window_can_search(find_gw->bw)) {
		SetDlgItemTextA(find_hwnd, IDC_FIND_STATUS,
				"This page can't be searched");
		return;
	}
	utf8 = nsws_local_to_utf8(text);
	if (utf8 == NULL) {
		return;
	}
	flags = (backwards ? SEARCH_FLAG_BACKWARDS : SEARCH_FLAG_FORWARDS) |
		SEARCH_FLAG_SHOWALL;
	if (IsDlgButtonChecked(find_hwnd, IDC_FIND_CASE) == BST_CHECKED) {
		flags |= SEARCH_FLAG_CASE_SENSITIVE;
	}
	SetDlgItemTextA(find_hwnd, IDC_FIND_STATUS, "");
	browser_window_search(find_gw->bw, find_gw, flags, utf8);
	free(utf8);
}

static void find_close(void)
{
	HWND hwnd = find_hwnd;

	if (hwnd == NULL) {
		return;
	}
	find_hwnd = NULL;
	if (find_gw != NULL && find_gw->bw != NULL) {
		browser_window_search_clear(find_gw->bw);
	}
	find_gw = NULL;
	nsw32_del_dialog(hwnd);
	DestroyWindow(hwnd);
}

static INT_PTR CALLBACK
find_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	switch (msg) {
	case WM_INITDIALOG:
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(wparam)) {
		case IDOK:
		case IDC_FIND_NEXT:
			find_search(false);
			return TRUE;

		case IDC_FIND_PREV:
			find_search(true);
			return TRUE;

		case IDCANCEL:
			find_close();
			return TRUE;
		}
		break;

	case WM_CLOSE:
		find_close();
		return TRUE;
	}
	return FALSE;
}

/** Core reports whether the text was found */
static void find_status(bool found, void *p)
{
	(void)p;
	if (find_hwnd != NULL) {
		SetDlgItemTextA(find_hwnd, IDC_FIND_STATUS,
				found ? "" : "Not found");
	}
}

static struct gui_search_table search_table = {
	/* .status = */ find_status,
	/* .hourglass = */ NULL,
	/* .add_recent = */ NULL,
	/* .forward_state = */ NULL,
	/* .back_state = */ NULL,
};

struct gui_search_table *win32_search_table = &search_table;

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_find(struct gui_window *gw)
{
	if (find_hwnd != NULL && find_gw != gw) {
		find_close();
	}
	if (find_hwnd == NULL) {
		find_hwnd = CreateDialog(hinst, MAKEINTRESOURCE(IDD_FIND),
					 gw->main, find_proc);
		if (find_hwnd == NULL) {
			return;
		}
		find_gw = gw;
		nsw32_add_dialog(find_hwnd);
		ShowWindow(find_hwnd, SW_SHOW);
	}
	SetFocus(GetDlgItem(find_hwnd, IDC_FIND_TEXT));
	SendDlgItemMessage(find_hwnd, IDC_FIND_TEXT, EM_SETSEL, 0, -1);
}

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_find_again(struct gui_window *gw, bool backwards)
{
	if (find_hwnd == NULL || find_gw != gw) {
		nsws_cmd_find(gw);
		return;
	}
	find_search(backwards);
}


/* ---- view source -------------------------------------------------------- */

static unsigned int source_files;

static void source_file_name(unsigned int n, char *path, size_t size)
{
	char dir[MAX_PATH];

	if (GetTempPathA(sizeof(dir), dir) == 0) {
		strcpy(dir, ".\\");
	}
	if (strlen(dir) + 24 < size) {
		sprintf(path, "%snssrc%u.html", dir, n);
	} else {
		path[0] = '\0';
	}
}

/** Copies \a text to \a fp with the characters HTML gives a meaning escaped */
static void source_put_escaped(FILE *fp, const char *text, size_t size)
{
	size_t i;

	for (i = 0; i < size; i++) {
		switch (text[i]) {
		case '&':
			fputs("&amp;", fp);
			break;
		case '<':
			fputs("&lt;", fp);
			break;
		case '>':
			fputs("&gt;", fp);
			break;
		default:
			fputc(text[i], fp);
			break;
		}
	}
}

/** Writes a page that shows \a data, the source of \a c, as text */
static void source_write_escaped(FILE *fp, struct hlcache_handle *c,
				 const uint8_t *data, size_t size)
{
	const char *encoding = content_get_encoding(c, CONTENT_ENCODING_NORMAL);
	const char *url = nsurl_access(hlcache_handle_get_url(c));

	fputs("<!DOCTYPE html><html><head>", fp);
	if (encoding != NULL) {
		fputs("<meta charset=\"", fp);
		source_put_escaped(fp, encoding, strlen(encoding));
		fputs("\">", fp);
	}
	fputs("<title>Source of ", fp);
	source_put_escaped(fp, url, strlen(url));
	fputs("</title></head><body><pre>", fp);
	source_put_escaped(fp, (const char *)data, size);
	fputs("</pre></body></html>", fp);
}

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_view_source(struct gui_window *gw)
{
	struct hlcache_handle *c;
	const uint8_t *data;
	size_t size = 0;
	char path[NS_PATH_SIZE];
	FILE *fp;
	nsurl *url;

	c = browser_window_get_content(gw->bw);
	if (c == NULL) {
		return;
	}
	data = content_get_source_data(c, &size);
	if (data == NULL) {
		set_status(gw, "This page has no source to show");
		return;
	}

	/* an escaped copy in a file: fetched as text the source is sniffed
	 * and shown as a page, and a data: url of this size would be slow */
	source_file_name(source_files + 1, path, sizeof(path));
	fp = fopen(path, "wb");
	if (fp == NULL) {
		win32_warning(messages_get("FileOpenWriteError"), path);
		return;
	}
	source_write_escaped(fp, c, data, size);
	fclose(fp);
	source_files++;

	if (netsurf_path_to_nsurl(path, &url) == NSERROR_OK) {
		nserror ret = nsws_window_new_tab(gw, url, true);

		if (ret != NSERROR_OK) {
			win32_warning(messages_get_errorcode(ret), 0);
		}
		nsurl_unref(url);
	}
}


/* ---- save --------------------------------------------------------------- */

/** A file name for the page: its title without the characters NTFS refuses */
static void save_suggest_name(struct hlcache_handle *c, char *name, size_t size)
{
	const char *title = content_get_title(c);
	size_t i = 0;

	if (title == NULL || title[0] == '\0') {
		title = "page";
	}
	for (; title[i] != '\0' && i + 1 < size && i < 64; i++) {
		char ch = title[i];

		if (strchr("\\/:*?\"<>|", ch) != NULL ||
		    (unsigned char)ch < 32 || (unsigned char)ch >= 127) {
			ch = '_';
		}
		name[i] = ch;
	}
	name[i] = '\0';
}

static bool save_write_source(struct hlcache_handle *c, const char *path)
{
	const uint8_t *data;
	size_t size = 0;
	FILE *fp;
	bool ok;

	data = content_get_source_data(c, &size);
	if (data == NULL) {
		return false;
	}
	fp = fopen(path, "wb");
	if (fp == NULL) {
		return false;
	}
	ok = (fwrite(data, 1, size, fp) == size);
	if (fclose(fp) != 0) {
		ok = false;
	}
	return ok;
}

/** Puts the extension \a ext on a path in place of any it has */
static void save_set_extension(char *path, size_t size, const char *ext)
{
	char *slash = strrchr(path, '\\');
	char *dot = strrchr(path, '.');

	if (dot != NULL && (slash == NULL || dot > slash)) {
		*dot = '\0';
	}
	if (strlen(path) + strlen(ext) + 1 < size) {
		strcat(path, ext);
	}
}

/**
 * Save the page and what it needs into a new folder.
 *
 * save_complete() names the document "index"; here it gets an extension so
 * that Windows opens it as a web page.
 */
static bool save_page_complete(struct hlcache_handle *c, char *path,
			       size_t size)
{
	static bool initialised = false;
	char index[NS_PATH_SIZE + 16];
	char renamed[NS_PATH_SIZE + 16];
	nserror ret;

	if (!initialised) {
		save_complete_init();
		initialised = true;
	}
	save_set_extension(path, size, "");
	if (!CreateDirectoryA(path, NULL) &&
	    GetLastError() != ERROR_ALREADY_EXISTS) {
		return false;
	}
	ret = save_complete(c, path, NULL);
	if (ret != NSERROR_OK) {
		return false;
	}
	sprintf(index, "%s\\index", path);
	sprintf(renamed, "%s\\index.html", path);
	DeleteFileA(renamed);
	return MoveFileA(index, renamed) != FALSE;
}

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_save_page(struct gui_window *gw, int format)
{
	enum {
		SAVE_COMPLETE = 1, SAVE_HTML = 2, SAVE_TEXT = 3, SAVE_PDF = 4,
		SAVE_RAW = 5
	};
	struct hlcache_handle *c;
	OPENFILENAMEA ofn;
	char path[NS_PATH_SIZE];
	char message[NS_PATH_SIZE + 32];
	bool html;
	bool ok = false;
	DWORD kind;

	c = browser_window_get_content(gw->bw);
	if (c == NULL) {
		return;
	}
	html = (content_get_type(c) == CONTENT_HTML);

	save_suggest_name(c, path, sizeof(path));
	memset(&ofn, 0, sizeof(ofn));
	ofn.lStructSize = NS_OFN_SIZE;
	ofn.hwndOwner = gw->main;
	if (html) {
		ofn.lpstrFilter =
			"Web Page, complete (*.html)\0*.html\0"
			"Web Page, HTML only (*.html)\0*.html\0"
			"Text File (*.txt)\0*.txt\0"
			"PDF Document (*.pdf)\0*.pdf\0";
		switch (format) {
		case NSWS_SAVE_TEXT:
			ofn.nFilterIndex = SAVE_TEXT;
			ofn.lpstrDefExt = "txt";
			break;
		case NSWS_SAVE_PDF:
			ofn.nFilterIndex = SAVE_PDF;
			ofn.lpstrDefExt = "pdf";
			break;
		default:
			ofn.nFilterIndex = SAVE_COMPLETE;
			ofn.lpstrDefExt = "html";
			break;
		}
	} else {
		ofn.lpstrFilter = "All Files (*.*)\0*.*\0";
		ofn.nFilterIndex = 1;
	}
	ofn.lpstrFile = path;
	ofn.nMaxFile = sizeof(path);
	ofn.lpstrTitle = "Save Page";
	ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

	if (GetSaveFileNameA(&ofn) == FALSE) {
		return;
	}

	kind = html ? ofn.nFilterIndex : SAVE_RAW;
	switch (kind) {
	case SAVE_COMPLETE:
		ok = save_page_complete(c, path, sizeof(path));
		if (ok) {
			strcat(path, "\\index.html");
		}
		break;

	case SAVE_PDF:
		save_set_extension(path, sizeof(path), ".pdf");
		ok = nsws_save_pdf(gw, path);
		break;

	case SAVE_TEXT:
		save_set_extension(path, sizeof(path), ".txt");
		save_as_text(c, path);
		ok = (GetFileAttributesA(path) != (DWORD)-1);
		break;

	default:
		ok = save_write_source(c, path);
		break;
	}

	if (ok) {
		sprintf(message, "Saved to %s", path);
		set_status(gw, message);
	} else {
		win32_warning(messages_get("FileOpenWriteError"), path);
	}
}


/* ---- context menu ------------------------------------------------------- */

/* What the menu was opened on.  The menu is modal and there is only one, so
 * these are good until the next one opens. */
static nsurl *ctx_link;
static nsurl *ctx_object;

static void ctx_clear(void)
{
	if (ctx_link != NULL) {
		nsurl_unref(ctx_link);
		ctx_link = NULL;
	}
	if (ctx_object != NULL) {
		nsurl_unref(ctx_object);
		ctx_object = NULL;
	}
}

static void menu_add(HMENU menu, UINT id, const char *label, bool enabled)
{
	AppendMenuA(menu, MF_STRING | (enabled ? MF_ENABLED : MF_GRAYED),
		    id, label);
}

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_context_menu(struct gui_window *gw, int x, int y)
{
	struct browser_window_features features;
	browser_editor_flags edit;
	HMENU menu;
	POINT pt;
	bool form_text;
	bool have_page;

	if (gw->bw == NULL) {
		return;
	}

	ctx_clear();
	memset(&features, 0, sizeof(features));
	browser_window_get_features(gw->bw, x + gw->scrollx, y + gw->scrolly,
				    &features);
	if (features.link != NULL) {
		ctx_link = nsurl_ref(features.link);
	}
	if (features.object != NULL) {
		nsurl *u = hlcache_handle_get_url(features.object);

		if (u != NULL) {
			ctx_object = nsurl_ref(u);
		}
	}
	form_text = (features.form_features == CTX_FORM_TEXT);
	edit = browser_window_get_editor_flags(gw->bw);
	have_page = (browser_window_get_content(gw->bw) != NULL);

	menu = CreatePopupMenu();
	if (menu == NULL) {
		return;
	}

	if (ctx_link != NULL) {
		menu_add(menu, IDM_CTX_OPEN_LINK, "&Open Link", true);
		menu_add(menu, IDM_CTX_OPEN_LINK_TAB,
			 "Open Link in New &Tab", true);
		menu_add(menu, IDM_CTX_OPEN_LINK_NEW,
			 "Open Link in New &Window", true);
		menu_add(menu, IDM_CTX_SAVE_LINK, "Save Lin&k As...", true);
		menu_add(menu, IDM_CTX_COPY_LINK, "Copy Link &Address", true);
		AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	}
	if (ctx_object != NULL) {
		menu_add(menu, IDM_CTX_OPEN_OBJECT, "View &Image", true);
		menu_add(menu, IDM_CTX_SAVE_OBJECT, "Sa&ve Image As...", true);
		menu_add(menu, IDM_CTX_COPY_OBJECT, "Copy Image Addr&ess",
			 true);
		AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	}

	if (form_text || (edit & BW_EDITOR_CAN_CUT) != 0) {
		menu_add(menu, IDM_EDIT_CUT, "Cu&t",
			 (edit & BW_EDITOR_CAN_CUT) != 0);
	}
	menu_add(menu, IDM_EDIT_COPY, "&Copy", (edit & BW_EDITOR_CAN_COPY) != 0);
	if (form_text || (edit & BW_EDITOR_CAN_PASTE) != 0) {
		menu_add(menu, IDM_EDIT_PASTE, "&Paste",
			 (edit & BW_EDITOR_CAN_PASTE) != 0);
	}
	menu_add(menu, IDM_EDIT_SELECT_ALL, "Select &All", have_page);
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);

	menu_add(menu, IDM_NAV_BACK, "&Back",
		 browser_window_history_back_available(gw->bw));
	menu_add(menu, IDM_NAV_FORWARD, "&Forward",
		 browser_window_history_forward_available(gw->bw));
	menu_add(menu, IDM_NAV_RELOAD, "&Reload", have_page);
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);

	menu_add(menu, IDM_NAV_ADD_BOOKMARK, "Add Boo&kmark", have_page);
	menu_add(menu, IDM_EDIT_SEARCH, "&Find in Page...", have_page);
	menu_add(menu, IDM_FILE_SAVE_PAGE, "&Save Page As...", have_page);
	menu_add(menu, IDM_FILE_PRINT, "Pri&nt...", have_page);
	menu_add(menu, IDM_VIEW_SOURCE, "View Page So&urce", have_page);

	pt.x = x;
	pt.y = y;
	ClientToScreen(gw->drawingarea, &pt);
	TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON,
		       pt.x, pt.y, 0, gw->main, NULL);
	DestroyMenu(menu);
}

static void copy_url(nsurl *url)
{
	const char *text;
	size_t len;
	HGLOBAL mem;
	char *p;

	if (url == NULL) {
		return;
	}
	text = nsurl_access(url);
	len = strlen(text);
	mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, len + 1);
	if (mem == NULL) {
		return;
	}
	p = GlobalLock(mem);
	if (p == NULL) {
		GlobalFree(mem);
		return;
	}
	memcpy(p, text, len + 1);
	GlobalUnlock(mem);

	if (OpenClipboard(NULL)) {
		EmptyClipboard();
		SetClipboardData(CF_TEXT, mem);
		CloseClipboard();
	} else {
		GlobalFree(mem);
	}
}

/** Ask where to save a url, then fetch it as a download */
static void save_url(struct gui_window *gw, nsurl *url)
{
	OPENFILENAMEA ofn;
	char path[NS_PATH_SIZE];
	lwc_string *leaf = NULL;
	nsurl *referer;
	nserror ret;

	if (url == NULL) {
		return;
	}
	path[0] = '\0';
	if (nsurl_has_component(url, NSURL_PATH)) {
		leaf = nsurl_get_component(url, NSURL_PATH);
		if (leaf != NULL) {
			const char *s = lwc_string_data(leaf);
			const char *last = strrchr(s, '/');

			last = (last != NULL) ? last + 1 : s;
			if (strlen(last) < sizeof(path) &&
			    strpbrk(last, "\\:*?\"<>|%") == NULL) {
				strcpy(path, last);
			}
			lwc_string_unref(leaf);
		}
	}

	memset(&ofn, 0, sizeof(ofn));
	ofn.lStructSize = NS_OFN_SIZE;
	ofn.hwndOwner = gw->main;
	ofn.lpstrFilter = "All Files (*.*)\0*.*\0";
	ofn.nFilterIndex = 1;
	ofn.lpstrFile = path;
	ofn.nMaxFile = sizeof(path);
	ofn.lpstrTitle = "Save As";
	ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
	if (GetSaveFileNameA(&ofn) == FALSE) {
		return;
	}

	nsws_download_set_next_path(url, path);
	referer = browser_window_access_url(gw->bw);
	ret = browser_window_navigate(gw->bw, url, referer,
				      BW_NAVIGATE_DOWNLOAD,
				      NULL, NULL, NULL);
	if (ret != NSERROR_OK) {
		win32_warning(messages_get_errorcode(ret), 0);
	}
}

/* exported interface documented in win32legacy/pagecmd.h */
bool nsws_cmd_context_command(struct gui_window *gw, int id)
{
	nserror ret = NSERROR_OK;

	switch (id) {
	case IDM_CTX_OPEN_LINK:
		if (ctx_link != NULL) {
			ret = browser_window_navigate(
				gw->bw, ctx_link,
				browser_window_access_url(gw->bw),
				BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
		}
		break;

	case IDM_CTX_OPEN_LINK_NEW:
		if (ctx_link != NULL) {
			open_in_new_window(gw, ctx_link);
		}
		break;

	case IDM_CTX_OPEN_LINK_TAB:
		if (ctx_link != NULL) {
			ret = nsws_window_new_tab(gw, ctx_link, false);
		}
		break;

	case IDM_CTX_SAVE_LINK:
		save_url(gw, ctx_link);
		break;

	case IDM_CTX_COPY_LINK:
		copy_url(ctx_link);
		break;

	case IDM_CTX_OPEN_OBJECT:
		if (ctx_object != NULL) {
			ret = browser_window_navigate(
				gw->bw, ctx_object,
				browser_window_access_url(gw->bw),
				BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
		}
		break;

	case IDM_CTX_SAVE_OBJECT:
		save_url(gw, ctx_object);
		break;

	case IDM_CTX_COPY_OBJECT:
		copy_url(ctx_object);
		break;

	default:
		return false;
	}

	if (ret != NSERROR_OK) {
		win32_warning(messages_get_errorcode(ret), 0);
	}
	return true;
}


/* ---- lifetime ----------------------------------------------------------- */

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_window_gone(struct gui_window *gw)
{
	if (find_gw == gw) {
		find_close();
	}
}

/* exported interface documented in win32legacy/pagecmd.h */
void nsws_cmd_finalise(void)
{
	char path[NS_PATH_SIZE];
	unsigned int n;

	ctx_clear();
	for (n = 1; n <= source_files; n++) {
		source_file_name(n, path, sizeof(path));
		DeleteFileA(path);
	}
}
