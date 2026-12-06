/*
 * Copyright 2011-2016 Vincent Sanders <vince@netsurf-browser.org>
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
 * Main browser window handling for windows win32 frontend.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"

#include <stdlib.h>
#include <stdbool.h>
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/utils.h"
#include "utils/nsoption.h"
#include "utils/nsurl.h"
#include "utils/messages.h"
#include "content/content.h"
#include "netsurf/browser_window.h"
#include "netsurf/window.h"
#include "netsurf/keypress.h"
#include "desktop/browser_history.h"
#include "netsurf/url_db.h"

#include "win32legacy/gui.h"
#include "win32legacy/pointers.h"
#include "win32legacy/about.h"
#include "win32legacy/resourceid.h"
#include "win32legacy/findfile.h"
#include "win32legacy/windbg.h"
#include "win32legacy/drawable.h"
#include "win32legacy/font.h"
#include "win32legacy/prefs.h"
#include "win32legacy/local_history.h"
#include "win32legacy/hotlist.h"
#include "win32legacy/cookies.h"
#include "win32legacy/global_history.h"
#include <dom/dom.h>
#include "netsurf/content.h"
#include "content/handlers/html/html_save.h"
#include "win32legacy/window.h"
#include "content/handlers/javascript/fullscreen.h"
#include "win32legacy/wide.h"
#include "win32legacy/pagecmd.h"
#include "win32legacy/print.h"
#include "win32legacy/download.h"

/**
 * List of all gui windows
 */
static struct gui_window *window_list = NULL;

static void nsws_window_set_fullscreen(struct gui_window *gw, bool on);

/**
 * The main window class name
 */
static const char windowclassname_main[] = "nswsmainwindow";

/**
 * width of the throbber element
 */
#define NSWS_THROBBER_WIDTH 24

/**
 * height of the url entry box
 */
#define NSWS_URLBAR_HEIGHT 23

/**
 * height of the Page Information bitmap button
 */
#define NSW32_PGIBUTTON_HEIGHT 16

/**
 * Number of open windows
 */
static int open_windows = 0;

/* Height of the tab strip */
#define NSWS_TABS_HEIGHT 24
/* Most characters of a title to show on a tab */
#define NSWS_TAB_TITLE 22
/* Size of the + button, and the space kept for it beside the strip */
#define NSWS_NEWTAB_SIZE 20
#define NSWS_NEWTAB_SPACE (NSWS_NEWTAB_SIZE + 6)

static LRESULT nsws_window_resize(struct gui_window *gw, HWND hwnd,
				  WPARAM wparam, LPARAM lparam);
static void win32_window_set_title(struct gui_window *w, const char *title);
static nserror win32_window_set_url(struct gui_window *gw, nsurl *url);
static void win32_window_set_status(struct gui_window *w, const char *text);
static void win32_window_start_throbber(struct gui_window *w);
static void win32_window_stop_throbber(struct gui_window *w);
static void win32_window_page_info_change(struct gui_window *gw);


/**
 * create and attach accelerator table to main window
 *
 * \param gw gui window context.
 */
static void nsws_window_set_accels(struct gui_window *gw)
{
	int i, nitems = 13;
	static const ACCEL accels[] = {
		{ FCONTROL | FVIRTKEY, 'Q', IDM_FILE_QUIT },
		{ FCONTROL | FVIRTKEY, 'N', IDM_FILE_OPEN_WINDOW },
		{ FCONTROL | FVIRTKEY, 'L', IDM_FILE_OPEN_LOCATION },
		{ FCONTROL | FVIRTKEY, 'O', IDM_FILE_OPEN_FILE },
		{ FCONTROL | FVIRTKEY, 'T', IDM_FILE_NEW_TAB },
		{ FCONTROL | FVIRTKEY, 'W', IDM_FILE_CLOSE_TAB },
		{ FCONTROL | FSHIFT | FVIRTKEY, 'W', IDM_FILE_CLOSE_WINDOW },
		{ FCONTROL | FVIRTKEY, VK_TAB, IDM_VIEW_NEXT_TAB },
		{ FCONTROL | FSHIFT | FVIRTKEY, VK_TAB, IDM_VIEW_PREV_TAB },
		{ FCONTROL | FVIRTKEY, VK_NEXT, IDM_VIEW_NEXT_TAB },
		{ FCONTROL | FVIRTKEY, VK_PRIOR, IDM_VIEW_PREV_TAB },
		{ FCONTROL | FVIRTKEY, 'S', IDM_FILE_SAVE_PAGE },
		{ FCONTROL | FVIRTKEY, 'P', IDM_FILE_PRINT },
		{ FCONTROL | FVIRTKEY, 'A', IDM_EDIT_SELECT_ALL },
		{ FCONTROL | FVIRTKEY, 'F', IDM_EDIT_SEARCH },
		{ FVIRTKEY, VK_F3, IDM_EDIT_FIND_NEXT },
		{ FSHIFT | FVIRTKEY, VK_F3, IDM_EDIT_FIND_PREV },
		{ FCONTROL | FVIRTKEY, 'J', IDM_TOOLS_DOWNLOADS },
		{ FCONTROL | FVIRTKEY, 'D', IDM_NAV_ADD_BOOKMARK },
		{ FCONTROL | FVIRTKEY, 'B', IDM_NAV_BOOKMARKS },
		{ FCONTROL | FVIRTKEY, 'H', IDM_NAV_GLOBALHISTORY },
		{ FCONTROL | FVIRTKEY, 'U', IDM_VIEW_SOURCE },
		{ FVIRTKEY, VK_F8, IDM_VIEW_SOURCE },
		{ FALT | FVIRTKEY, VK_LEFT, IDM_NAV_BACK },
		{ FALT | FVIRTKEY, VK_RIGHT, IDM_NAV_FORWARD },
		{ FALT | FVIRTKEY, VK_HOME, IDM_NAV_HOME },
		{ FVIRTKEY, VK_ESCAPE, IDM_NAV_STOP },
		{ FVIRTKEY, VK_F5, IDM_NAV_RELOAD },
		{ FCONTROL | FVIRTKEY, 'R', IDM_NAV_RELOAD },
		{ FVIRTKEY, VK_F11, IDM_VIEW_FULLSCREEN }
	};

	gw->acceltable = CreateAcceleratorTable((LPACCEL)accels,
						sizeof(accels) /
						sizeof(accels[0]));
}


/**
 * Whether comctl32 is version 4.70 (Internet Explorer 3) or later.
 *
 * 4.70 added InitCommonControlsEx and toolbar image lists; Windows 95,
 * NT 3.51 and NT 4 ship earlier versions. comctl32 is always loaded
 * (InitCommonControls is linked), so its handle is just looked up.
 */
static BOOL nsws_comctl_470(void)
{
	static int known = -1;
	HMODULE comctl;

	if (known < 0) {
		comctl = GetModuleHandleA("COMCTL32.DLL");
		known = (comctl != NULL &&
			 GetProcAddress(comctl, "InitCommonControlsEx") != NULL)
			? 1 : 0;
	}
	return (known != 0) ? TRUE : FALSE;
}


/**
 * creation of a new full browser window
 *
 * \param hInstance The application instance handle.
 * \param gw gui window context.
 * \return The newly created window instance.
 */
static HWND nsws_window_create(HINSTANCE hInstance, struct gui_window *gw)
{
	/* INITCOMMONCONTROLSEX, which older SDKs lack */
	struct {
		DWORD dwSize;
		DWORD dwICC;
	} icc;
	typedef BOOL (WINAPI *icc_ex_fn)(void *picc);
	icc_ex_fn icc_ex;
	HWND hwnd;
	int xpos = CW_USEDEFAULT;
	int ypos = CW_USEDEFAULT;
	int width = CW_USEDEFAULT;
	int height = CW_USEDEFAULT;

	/* the size can be set in Options with no position: Windows places
	 * the window and keeps the size */
	if ((nsoption_int(window_width) >= 100) &&
	    (nsoption_int(window_height) >= 100)) {
		if ((nsoption_int(window_x) >= 0) &&
		    (nsoption_int(window_y) >= 0)) {
			xpos = nsoption_int(window_x);
			ypos = nsoption_int(window_y);
		}
		width = nsoption_int(window_width);
		height = nsoption_int(window_height);

		NSLOG(netsurf, DEBUG, ("Setting Window position %d,%d %d,%d",
		      xpos, ypos, width, height));
	}

	icc.dwSize = sizeof(icc);
	icc.dwICC = ICC_BAR_CLASSES | ICC_WIN95_CLASSES;
#if WINVER > 0x0501
	icc.dwICC |= ICC_STANDARD_CLASSES;
#endif
	/* InitCommonControlsEx is comctl32 4.70 on; earlier versions
	 * register every class they have in InitCommonControls */
	icc_ex = NULL;
	if (nsws_comctl_470()) {
		icc_ex = (icc_ex_fn)GetProcAddress(
				GetModuleHandleA("COMCTL32.DLL"),
				"InitCommonControlsEx");
	}
	if (icc_ex != NULL) {
		icc_ex(&icc);
	} else {
		InitCommonControls();
	}

	gw->mainmenu = LoadMenu(hInstance, MAKEINTRESOURCE(IDR_MENU_MAIN));
	gw->rclick = LoadMenu(hInstance, MAKEINTRESOURCE(IDR_MENU_CONTEXT));
	nsws_ua_menu_add(gw->mainmenu);

	hwnd = nsws_create_window(0,
			       windowclassname_main,
			       "Longboard",
			       WS_OVERLAPPEDWINDOW |
			       WS_CLIPCHILDREN |
			       WS_CLIPSIBLINGS |
			       CS_DBLCLKS,
			       xpos,
			       ypos,
			       width,
			       height,
			       NULL,
			       gw->mainmenu,
			       hInstance,
			       (LPVOID)gw);

	if (hwnd == NULL) {
		NSLOG(netsurf, INFO, ("Window create failed"));
	} else {
		nsws_window_set_accels(gw);
	}

	return hwnd;
}


/**
 * toolbar command message handler
 *
 * \todo This entire command handler appears superfluous.
 *
 * \param gw The graphical window context
 * \param notification_code The notification code of the message
 * \param identifier The identifier the command was delivered for
 * \param ctrl_window The controlling window.
 */
static LRESULT
nsws_window_toolbar_command(struct gui_window *gw,
			    int notification_code,
			    int identifier,
			    HWND ctrl_window)
{
	NSLOG(netsurf, DEBUG,
	      ("notification_code %d identifier %d ctrl_window %p",
	      notification_code,
	      identifier,
	      ctrl_window));

	switch(identifier) {

	case IDC_MAIN_URLBAR:
		switch (notification_code) {
		case EN_CHANGE:
			NSLOG(netsurf, DEBUG, ("EN_CHANGE"));
			break;

		case EN_ERRSPACE:
			NSLOG(netsurf, DEBUG, ("EN_ERRSPACE"));
			break;

		case EN_HSCROLL:
			NSLOG(netsurf, DEBUG, ("EN_HSCROLL"));
			break;

		case EN_KILLFOCUS:
			NSLOG(netsurf, DEBUG, ("EN_KILLFOCUS"));
			break;

		case EN_MAXTEXT:
			NSLOG(netsurf, DEBUG, ("EN_MAXTEXT"));
			break;

		case EN_SETFOCUS:
			NSLOG(netsurf, DEBUG, ("EN_SETFOCUS"));
			break;

		case EN_UPDATE:
			NSLOG(netsurf, DEBUG, ("EN_UPDATE"));
			break;

		case EN_VSCROLL:
			NSLOG(netsurf, DEBUG, ("EN_VSCROLL"));
			break;

		default:
			NSLOG(netsurf, DEBUG, ("Unknown notification_code"));
			break;
		}
		break;

	default:
		return 1; /* unhandled */

	}
	return 0; /* control message handled */
}


/**
 * calculate the dimensions of the url bar relative to the parent toolbar
 *
 * \param hWndParent The parent window of the url bar
 * \param toolbuttonsize size of the buttons
 * \param buttonc The number of buttons
 * \param[out] x The calculated x location
 * \param[out] y The calculated y location
 * \param[out] width The calculated width
 * \param[out] height The calculated height
 */
static void
urlbar_dimensions(HWND hWndParent,
		  int toolbuttonsize,
		  int buttonc,
		  int *x,
		  int *y,
		  int *width,
		  int *height)
{
	RECT rc;
	const int cy_edit = NSWS_URLBAR_HEIGHT;

	GetClientRect(hWndParent, &rc);
	*x = (toolbuttonsize + 1) * (buttonc + 1) + (NSWS_THROBBER_WIDTH>>1);
	*y = ((((rc.bottom - 1) - cy_edit) >> 1) * 2) / 3;
	*width = (rc.right - 1) - *x - (NSWS_THROBBER_WIDTH>>1) - NSWS_THROBBER_WIDTH;
	*height = cy_edit;
}


/*
 * URL bar styles. Upstream's ("rect") is a multi-line edit whose
 * formatting rectangle (EM_SETRECT) starts after the page-info button,
 * which sits inside the edit. On NT 3.51 it takes typing but shows no
 * text, so NT 3.x defaults to "single": an ordinary single-line edit
 * with the button beside it and the text colours given explicitly.
 * The environment variable NSWS_URLBAR (rect, multi, single or plain)
 * picks one on any system, to tell the causes apart:
 *   multi   multi-line edit and button inside it, but no EM_SETRECT
 *   plain   as single, with no page-info button at all
 */
enum nsws_urlbar_mode {
	URLBAR_RECT,
	URLBAR_MULTI,
	URLBAR_SINGLE,
	URLBAR_PLAIN
};

static enum nsws_urlbar_mode urlbar_mode(void)
{
	static int mode = -1;
	char env[16];
	DWORD v;

	if (mode < 0) {
		v = GetVersion();
		mode = URLBAR_RECT;
		if ((v & 0x80000000UL) == 0 && LOBYTE(LOWORD(v)) < 4) {
			mode = URLBAR_SINGLE; /* NT 3.x */
		}
		if (GetEnvironmentVariableA("NSWS_URLBAR", env,
					    sizeof(env)) > 0) {
			if (lstrcmpiA(env, "rect") == 0) {
				mode = URLBAR_RECT;
			} else if (lstrcmpiA(env, "multi") == 0) {
				mode = URLBAR_MULTI;
			} else if (lstrcmpiA(env, "single") == 0) {
				mode = URLBAR_SINGLE;
			} else if (lstrcmpiA(env, "plain") == 0) {
				mode = URLBAR_PLAIN;
			}
		}
		NSLOG(netsurf, INFO, ("url bar mode %d", mode));
	}
	return (enum nsws_urlbar_mode)mode;
}

/**
 * Place the url bar (and, in single mode, the page-info button beside
 * it) in the toolbar.
 */
static void
urlbar_place(struct gui_window *gw, HWND toolbar,
	     int urlx, int urly, int urlwidth, int urlheight)
{
	HWND hbutton;
	int gap = NSW32_PGIBUTTON_HEIGHT + 4;

	if (urlbar_mode() == URLBAR_SINGLE) {
		hbutton = GetProp(toolbar, TEXT("hPGIbutton"));
		if (hbutton != NULL) {
			MoveWindow(hbutton,
				   urlx,
				   urly + (urlheight - NSW32_PGIBUTTON_HEIGHT) / 2,
				   NSW32_PGIBUTTON_HEIGHT,
				   NSW32_PGIBUTTON_HEIGHT,
				   true);
		}
		urlx += gap;
		urlwidth -= gap;
	}
	if (gw->urlbar != NULL) {
		MoveWindow(gw->urlbar, urlx, urly, urlwidth, urlheight, true);
	}
}


/**
 * callback for toolbar events
 *
 * subclass message handler for toolbar window
 *
 * \param hwnd win32 window handle message arrived for
 * \param msg The message ID
 * \param wparam The w parameter of the message.
 * \param lparam The l parameter of the message.
 */
static LRESULT CALLBACK
nsws_window_toolbar_callback(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	struct gui_window *gw;
	int urlx, urly, urlwidth, urlheight;
	WNDPROC toolproc;

	LOG_WIN_MSG(hwnd, msg, wparam, lparam);

	toolproc = (WNDPROC)GetProp(hwnd, TEXT("OrigMsgProc"));
	assert(toolproc != NULL);

	gw = nsws_get_gui_window(hwnd);
	assert(gw != NULL);

	switch (msg) {
	case WM_SIZE:
		urlbar_dimensions(hwnd,
				  gw->toolbuttonsize,
				  gw->toolbuttonc,
				  &urlx, &urly, &urlwidth, &urlheight);

		/* resize url */
		urlbar_place(gw, hwnd, urlx, urly, urlwidth, urlheight);

		/* move throbber */
		if (gw->throbber != NULL) {
			MoveWindow(gw->throbber,
				   LOWORD(lparam) - NSWS_THROBBER_WIDTH - 4,
				   urly,
				   NSWS_THROBBER_WIDTH,
				   NSWS_THROBBER_WIDTH,
				   true);
		}
		break;

	case WM_COMMAND:
		if (nsws_window_toolbar_command(gw,
						HIWORD(wparam),
						LOWORD(wparam),
						(HWND)lparam) == 0) {
			return 0;
		}
		break;

	case WM_CTLCOLOREDIT:
		/* single/plain: the edit's colours, given rather than left
		 * to whatever the toolbar answers */
		if (urlbar_mode() >= URLBAR_SINGLE &&
		    (HWND)lparam == gw->urlbar) {
			static HBRUSH window_brush = NULL;
			if (window_brush == NULL) {
				window_brush = CreateSolidBrush(
						GetSysColor(COLOR_WINDOW));
			}
			SetTextColor((HDC)wparam,
				     GetSysColor(COLOR_WINDOWTEXT));
			SetBkColor((HDC)wparam, GetSysColor(COLOR_WINDOW));
			return (LRESULT)window_brush;
		}
		break;

	case WM_NCDESTROY:
		/* remove properties if window is being destroyed */
		RemoveProp(hwnd, TEXT("GuiWnd"));
		RemoveProp(hwnd, TEXT("OrigMsgProc"));
		RemoveProp(hwnd, TEXT("hPGIbutton"));
		/* put the original message handler back */
		SetWindowLongPtr(hwnd, GWLP_WNDPROC, (LONG_PTR)toolproc);
		break;

	}

	/* chain to the next handler */
	return CallWindowProc(toolproc, hwnd, msg, wparam, lparam);
}


static void set_urlbar_edit_size(HWND hwnd)
{
	RECT rc;
	HDC hdc;
	HFONT font;
	HFONT oldfont;
	TEXTMETRIC tm;
	int line;

	if (urlbar_mode() != URLBAR_RECT) {
		return; /* only upstream's style uses a formatting rectangle */
	}

	GetClientRect(hwnd, &rc);
	rc.left += NSW32_PGIBUTTON_HEIGHT;
	if (rc.right <= rc.left) {
		/* not laid out yet (the toolbar is still 0 wide) */
		return;
	}

	/* At least one whole line high, plus room for the border NT 3.51's
	 * edit (like Windows 3.x's) draws inside its client area and takes
	 * off the rectangle: it shows only lines that fit what is left, and
	 * with none the text was typed and scrolled out of sight. Text
	 * starts at the top, so a rectangle reaching below the window
	 * changes nothing elsewhere; the excess is clipped. */
	hdc = GetDC(hwnd);
	if (hdc != NULL) {
		font = (HFONT)SendMessage(hwnd, WM_GETFONT, 0, 0);
		oldfont = NULL;
		if (font != NULL) {
			oldfont = (HFONT)SelectObject(hdc, font);
		}
		if (GetTextMetrics(hdc, &tm)) {
			line = tm.tmHeight + tm.tmExternalLeading +
				6 * GetSystemMetrics(SM_CYBORDER);
			if (rc.bottom - rc.top < line) {
				rc.bottom = rc.top + line;
			}
		}
		if (oldfont != NULL) {
			SelectObject(hdc, oldfont);
		}
		ReleaseDC(hwnd, hdc);
	}
	SendMessage(hwnd, EM_SETRECT, 0, (LPARAM)&rc);
	NSLOG(netsurf, DEBUG, ("left:%ld right:%ld top:%ld bot:%ld",
	      rc.left,rc.right,rc.top,rc.bottom));
}


/* The URL history search for type-ahead; urldb's callback has no context */
#define URLBAR_TYPED_MAX 512
static char typed_text[URLBAR_TYPED_MAX];
static size_t typed_len;
static char typed_rest[URLBAR_TYPED_MAX];
static unsigned int typed_visits;

/** Considers one visited URL as the completion of what was typed */
static bool urlbar_complete_cb(nsurl *url, const struct url_data *data)
{
	const char *s = nsurl_access(url);
	const char *host = strstr(s, "://");

	if (data->visits == 0 || data->visits <= typed_visits) {
		return true;
	}
	host = (host != NULL) ? host + 3 : s;

	/* with its scheme if that was typed, else from the host, with or
	 * without the www. */
	if (strstr(typed_text, "://") != NULL) {
		host = s;
	} else if (_strnicmp(host, typed_text, typed_len) != 0 &&
		   _strnicmp(host, "www.", 4) == 0) {
		host += 4;
	}
	if (_strnicmp(host, typed_text, typed_len) == 0 &&
	    strlen(host) > typed_len &&
	    strlen(host) - typed_len < sizeof(typed_rest)) {
		strcpy(typed_rest, host + typed_len);
		typed_visits = data->visits;
	}
	return true;
}

/**
 * Complete what's in the URL bar from the history, with the added part
 * selected so that the next key replaces it.
 */
static void urlbar_complete(HWND hwnd)
{
	DWORD from = 0, to = 0;
	const char *prefix;
	char full[URLBAR_TYPED_MAX * 2];

	SendMessage(hwnd, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
	typed_len = GetWindowTextA(hwnd, typed_text, sizeof(typed_text));
	/* only with the caret at the end, and enough to go on */
	if (typed_len < 2 || typed_len + 1 >= sizeof(typed_text) ||
	    from != to || to != typed_len) {
		return;
	}
	typed_rest[0] = '\0';
	typed_visits = 0;
	prefix = strstr(typed_text, "://");
	urldb_iterate_partial((prefix != NULL) ? prefix + 3 : typed_text,
			      urlbar_complete_cb);
	if (typed_rest[0] != '\0') {
		strcpy(full, typed_text);
		strcat(full, typed_rest);
		SetWindowTextA(hwnd, full);
		SendMessage(hwnd, EM_SETSEL, typed_len, -1);
	}
}


/**
 * callback for url bar events
 *
 * subclass message handler for urlbar window
 *
 * \param hwnd win32 window handle message arrived for
 * \param msg The message ID
 * \param wparam The w parameter of the message.
 * \param lparam The l parameter of the message.
 */
static LRESULT CALLBACK
nsws_window_urlbar_callback(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	struct gui_window *gw;
	WNDPROC urlproc;
	HFONT hFont;
	LRESULT result;

	LOG_WIN_MSG(hwnd, msg, wparam, lparam);

	urlproc = (WNDPROC)GetProp(hwnd, TEXT("OrigMsgProc"));
	assert(urlproc != NULL);

	gw = nsws_get_gui_window(hwnd);
	assert(gw != NULL);

	/* override messages */
	switch (msg) {
	case WM_CHAR:
		if (wparam == 1) {
			/* handle ^A */
			SendMessage(hwnd, EM_SETSEL, 0, -1);
			return 1;
		} else if (wparam == 13) {
			SendMessage(gw->main, WM_COMMAND, IDC_MAIN_LAUNCH_URL, 0);
			return 0;
		} else if (wparam >= 32 && wparam < 127) {
			result = CallWindowProc(urlproc, hwnd, msg, wparam,
						lparam);
			urlbar_complete(hwnd);
			return result;
		}
		break;

	case WM_DESTROY:
		hFont = (HFONT)SendMessage(hwnd, WM_GETFONT, 0, 0);
		if (hFont != NULL) {
			NSLOG(netsurf, INFO, ("Destroyed font object"));
			DeleteObject(hFont);
		}
		fallthrough;

	case WM_NCDESTROY:
		/* remove properties if window is being destroyed */
		RemoveProp(hwnd, TEXT("GuiWnd"));
		RemoveProp(hwnd, TEXT("OrigMsgProc"));
		/* put the original message handler back */
		SetWindowLongPtr(hwnd, GWLP_WNDPROC, (LONG_PTR)urlproc);
		break;

	case WM_SIZE:
		result = CallWindowProc(urlproc, hwnd, msg, wparam, lparam);
		set_urlbar_edit_size(hwnd);
		return result;

	}

	/* chain to the next handler */
	return CallWindowProc(urlproc, hwnd, msg, wparam, lparam);
}

/**
 * create a urlbar and message handler
 *
 * Create an Edit control for entering urls
 *
 * \param hInstance The application instance handle.
 * \param hWndParent The containing window.
 * \param gw win32 frontends window context.
 * \return win32 window handle of created window or NULL on error.
 */
static HWND
nsws_window_urlbar_create(HINSTANCE hInstance,
			  HWND hWndParent,
			  struct gui_window *gw)
{
	int urlx, urly, urlwidth, urlheight;
	HWND hwnd;
	HWND hbutton;
	WNDPROC	urlproc;
	HFONT hFont;
	enum nsws_urlbar_mode mode = urlbar_mode();
	DWORD style;
	int fontheight;

	urlbar_dimensions(hWndParent,
			  gw->toolbuttonsize,
			  gw->toolbuttonc,
			  &urlx, &urly, &urlwidth, &urlheight);

	style = WS_CHILD | WS_BORDER | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL;
	fontheight = urlheight - 4;
	if (mode == URLBAR_RECT || mode == URLBAR_MULTI) {
		/* a multi-line edit without ES_AUTOVSCROLL refuses keys
		 * when no whole line fits its formatting rectangle */
		style |= ES_MULTILINE | ES_AUTOVSCROLL;
	} else {
		/* a single-line edit's text must fit inside its border */
		fontheight = urlheight - 8;
	}

	/* Create the edit control */
	hwnd = CreateWindowEx(0L,
			      TEXT("Edit"),
			      NULL,
			      style,
			      urlx,
			      urly,
			      urlwidth,
			      urlheight,
			      hWndParent,
			      (HMENU)IDC_MAIN_URLBAR,
			      hInstance,
			      NULL);

	if (hwnd == NULL) {
		return NULL;
	}

	/* set the gui window associated with this control */
	SetProp(hwnd, TEXT("GuiWnd"), (HANDLE)gw);

	/* subclass the message handler */
	urlproc = (WNDPROC)SetWindowLongPtr(hwnd,
					    GWLP_WNDPROC,
					    (LONG_PTR)nsws_window_urlbar_callback);

	/* save the real handler  */
	SetProp(hwnd, TEXT("OrigMsgProc"), (HANDLE)urlproc);

	hFont = CreateFont(fontheight, 0, 0, 0, FW_BOLD, FALSE, FALSE,
			   FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
			   CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
			   DEFAULT_PITCH | FF_SWISS, "Arial");
	if (hFont != NULL) {
		NSLOG(netsurf, INFO, ("Setting font object"));
		SendMessage(hwnd, WM_SETFONT, (WPARAM)hFont, 0);
	}


	/* Create the page info button: inside the edit (rect, multi),
	 * beside it in the toolbar (single), or not at all (plain) */
	hbutton = NULL;
	if (mode != URLBAR_PLAIN) {
		hbutton = CreateWindowEx(0L,
				 TEXT("BUTTON"),
				 NULL,
				 WS_CHILD | WS_VISIBLE | BS_BITMAP | BS_FLAT,
				 (NSWS_URLBAR_HEIGHT - NSW32_PGIBUTTON_HEIGHT) /2,
				 (NSWS_URLBAR_HEIGHT - NSW32_PGIBUTTON_HEIGHT) /2,
				 NSW32_PGIBUTTON_HEIGHT,
				 NSW32_PGIBUTTON_HEIGHT,
				 (mode == URLBAR_SINGLE) ? hWndParent : hwnd,
				 (HMENU)IDC_PAGEINFO,
				 hInstance,
			     NULL);
	}

	/* put a property on the parent toolbar so it can set the page info */
	if (hbutton != NULL) {
		SetProp(hWndParent, TEXT("hPGIbutton"), (HANDLE)hbutton);
		SendMessage(hbutton, BM_SETIMAGE, IMAGE_BITMAP,
			    (LPARAM)gw->hPageInfo[PAGE_STATE_UNKNOWN]);
	}

	set_urlbar_edit_size(hwnd);

	NSLOG(netsurf, INFO,
	      ("Created url bar hwnd:%p, x:%d, y:%d, w:%d, h:%d", hwnd, urlx,
	      urly, urlwidth, urlheight));

	return hwnd;
}


/**
 * creation of throbber
 *
 * \param hInstance The application instance handle.
 * \param hWndParent The containing window.
 * \param gw win32 frontends window context.
 * \return win32 window handle of created window or NULL on error.
 */
static HWND
nsws_window_throbber_create(HINSTANCE hInstance,
			    HWND hWndParent,
			    struct gui_window *gw)
{
	HWND hwnd;
	int urlx, urly, urlwidth, urlheight;

	urlbar_dimensions(hWndParent,
			  gw->toolbuttonsize,
			  gw->toolbuttonc,
			  &urlx, &urly, &urlwidth, &urlheight);

	hwnd = CreateWindow(ANIMATE_CLASS,
			    "",
			    WS_CHILD | WS_VISIBLE | ACS_TRANSPARENT,
			    gw->width - NSWS_THROBBER_WIDTH - 4,
			    urly,
			    NSWS_THROBBER_WIDTH,
			    NSWS_THROBBER_WIDTH,
			    hWndParent,
			    (HMENU) IDC_MAIN_THROBBER,
			    hInstance,
			    NULL);

	Animate_Open(hwnd, MAKEINTRESOURCE(IDR_THROBBER_AVI));

	if (gw->throbbing) {
		Animate_Play(hwnd, 0, -1, -1);
	} else {
		Animate_Seek(hwnd, 0);
	}
	ShowWindow(hwnd, SW_SHOWNORMAL);

	return hwnd;
}


/**
 * create a win32 image list for the toolbar.
 *
 * \param hInstance The application instance handle.
 * \param resid The resource ID of the image.
 * \param bsize The size of the image to load.
 * \param bcnt The number of bitmaps to load into the list.
 * \return The image list or NULL on error.
 */
static HIMAGELIST
get_imagelist(HINSTANCE hInstance, int resid, int bsize, int bcnt)
{
	HIMAGELIST hImageList;
	HBITMAP hScrBM;

	NSLOG(netsurf, INFO, ("resource id %d, bzize %d, bcnt %d", resid,
	      bsize, bcnt));

	hImageList = ImageList_Create(bsize, bsize,
				      ILC_COLOR24 | ILC_MASK, 0,
				      bcnt);
	if (hImageList == NULL) {
		return NULL;
	}

	hScrBM = LoadBitmap(hInstance, MAKEINTRESOURCE(resid));
	if (hScrBM == NULL) {
		win_perror("LoadBitmap");
		return NULL;
	}

	if (ImageList_AddMasked(hImageList, hScrBM, 0xcccccc) == -1) {
		/* failed to add masked bitmap */
		ImageList_Destroy(hImageList);
		hImageList = NULL;
	}
	DeleteObject(hScrBM);

	return hImageList;
}


/**
 * create win32 main window toolbar and add controls and message handler
 *
 * Toolbar has buttons on the left, url entry space in the middle and
 * activity throbber on the right.
 *
 * \param hInstance The application instance handle.
 * \param hWndParent The containing window.
 * \param gw win32 frontends window context.
 * \return win32 window handle of created window or NULL on error.
 */
static HWND
nsws_window_create_toolbar(HINSTANCE hInstance,
			   HWND hWndParent,
			   struct gui_window *gw)
{
	HIMAGELIST hImageList;
	HWND hWndToolbar;
	/* Toolbar buttons */
	TBBUTTON tbButtons[] = {
		{0, IDM_NAV_BACK, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0},
		{1, IDM_NAV_FORWARD, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0},
		{2, IDM_NAV_HOME, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0},
		{3, IDM_NAV_RELOAD, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0},
		{4, IDM_NAV_STOP, TBSTATE_ENABLED, BTNS_BUTTON, {0}, 0, 0},
	};
	WNDPROC	toolproc;

	/* Create the toolbar window and subclass its message handler. */
	hWndToolbar = CreateWindowEx(0,
				     TOOLBARCLASSNAME,
				     "Toolbar",
				     WS_CHILD | TBSTYLE_FLAT,
				     0, 0, 0, 0,
				     hWndParent,
				     NULL,
				     /* the application's: HINST_COMMCTRL is
				      * (HINSTANCE)-1, only for TB_ADDBITMAP's
				      * standard bitmaps; Windows 9x refuses
				      * it here, so there was no toolbar */
				     hInstance,
				     NULL);
	if (!hWndToolbar) {
		return NULL;
	}

	/* set the gui window associated with this toolbar */
	SetProp(hWndToolbar, TEXT("GuiWnd"), (HANDLE)gw);

	/* subclass the message handler */
	toolproc = (WNDPROC)SetWindowLongPtr(hWndToolbar,
					     GWLP_WNDPROC,
					     (LONG_PTR)nsws_window_toolbar_callback);

	/* save the real handler  */
	SetProp(hWndToolbar, TEXT("OrigMsgProc"), (HANDLE)toolproc);

	/* remember how many buttons are being created */
	gw->toolbuttonc = sizeof(tbButtons) / sizeof(TBBUTTON);

	if (!nsws_comctl_470()) {
		/* comctl32 before 4.70 has no image lists in toolbars:
		 * add the plain button strip as the toolbar's bitmap */
		TBADDBITMAP tbab;

		SendMessage(hWndToolbar,
			    TB_BUTTONSTRUCTSIZE,
			    (WPARAM)sizeof(TBBUTTON),
			    0);
		SendMessage(hWndToolbar,
			    TB_SETBITMAPSIZE,
			    0,
			    MAKELONG(gw->toolbuttonsize, gw->toolbuttonsize));
		tbab.hInst = hInstance;
		tbab.nID = IDR_TOOLBAR_BITMAP;
		SendMessage(hWndToolbar,
			    TB_ADDBITMAP,
			    (WPARAM)gw->toolbuttonc,
			    (LPARAM)&tbab);
		goto add_buttons;
	}

	/* Create the standard image list and assign to toolbar. */
	hImageList = get_imagelist(hInstance,
				   IDR_TOOLBAR_BITMAP,
				   gw->toolbuttonsize,
				   gw->toolbuttonc);
	if (hImageList != NULL) {
		SendMessage(hWndToolbar,
			    TB_SETIMAGELIST,
			    0,
			    (LPARAM)hImageList);
	}

	/* Create the disabled image list and assign to toolbar. */
	hImageList = get_imagelist(hInstance,
				   IDR_TOOLBAR_BITMAP_GREY,
				   gw->toolbuttonsize,
				   gw->toolbuttonc);
	if (hImageList != NULL) {
		SendMessage(hWndToolbar,
			    TB_SETDISABLEDIMAGELIST,
			    0,
			    (LPARAM)hImageList);
	}

	/* Create the hot image list and assign to toolbar. */
	hImageList = get_imagelist(hInstance,
				   IDR_TOOLBAR_BITMAP_HOT,
				   gw->toolbuttonsize,
				   gw->toolbuttonc);
	if (hImageList != NULL) {
		SendMessage(hWndToolbar,
			    TB_SETHOTIMAGELIST,
			    0,
			    (LPARAM)hImageList);
	}

	/* Add buttons. */
	SendMessage(hWndToolbar,
		    TB_BUTTONSTRUCTSIZE,
		    (WPARAM)sizeof(TBBUTTON),
		    0);

add_buttons:

	SendMessage(hWndToolbar,
		    TB_ADDBUTTONS,
		    (WPARAM)gw->toolbuttonc,
		    (LPARAM)&tbButtons);

	/* create url widget */
	gw->urlbar = nsws_window_urlbar_create(hInstance, hWndToolbar, gw);

	/* create throbber widget */
	gw->throbber = nsws_window_throbber_create(hInstance, hWndToolbar, gw);

	SendMessage(hWndToolbar, TB_AUTOSIZE, 0, 0);
	ShowWindow(hWndToolbar,  TRUE);

	return hWndToolbar;
}


/**
 * creation of status bar
 *
 * \param hInstance The application instance handle.
 * \param hWndParent The containing window.
 * \param gw win32 frontends window context.
 */
static HWND
nsws_window_create_statusbar(HINSTANCE hInstance,
			     HWND hWndParent,
			     struct gui_window *gw)
{
	HWND hwnd;
	hwnd = CreateWindowEx(0,
			      STATUSCLASSNAME,
			      NULL,
			      WS_CHILD | WS_VISIBLE,
			      0, 0, 0, 0,
			      hWndParent,
			      (HMENU)IDC_MAIN_STATUSBAR,
			      hInstance,
			      NULL);
	if (hwnd != NULL) {
		SendMessage(hwnd, SB_SETTEXT, 0, (LPARAM)"Longboard");
	}
	return hwnd;
}


/**
 * Update popup context menu editing functionality
 *
 * \param w win32 frontends window context.
 */
static void nsws_update_edit(struct gui_window *w)
{

	browser_editor_flags editor_flags = (w->bw == NULL) ?
		BW_EDITOR_NONE : browser_window_get_editor_flags(w->bw);
	bool paste, copy, del;
	bool sel = (editor_flags & BW_EDITOR_CAN_COPY);

	if (GetFocus() == w->urlbar) {
		DWORD i, ii;
		SendMessage(w->urlbar, EM_GETSEL, (WPARAM)&i, (LPARAM)&ii);
		paste = true;
		copy = (i != ii);
		del = (i != ii);

	} else if (sel) {
		paste = (editor_flags & BW_EDITOR_CAN_PASTE);
		copy = sel;
		del = (editor_flags & BW_EDITOR_CAN_CUT);
	} else {
		paste = false;
		copy = false;
		del = false;
	}
	EnableMenuItem(w->mainmenu,
		       IDM_EDIT_PASTE,
		       (paste ? MF_ENABLED : MF_GRAYED));

	EnableMenuItem(w->rclick,
		       IDM_EDIT_PASTE,
		       (paste ? MF_ENABLED : MF_GRAYED));

	EnableMenuItem(w->mainmenu,
		       IDM_EDIT_COPY,
		       (copy ? MF_ENABLED : MF_GRAYED));

	EnableMenuItem(w->rclick,
		       IDM_EDIT_COPY,
		       (copy ? MF_ENABLED : MF_GRAYED));

	if (del == true) {
		EnableMenuItem(w->mainmenu, IDM_EDIT_CUT, MF_ENABLED);
		EnableMenuItem(w->mainmenu, IDM_EDIT_DELETE, MF_ENABLED);
		EnableMenuItem(w->rclick, IDM_EDIT_CUT, MF_ENABLED);
		EnableMenuItem(w->rclick, IDM_EDIT_DELETE, MF_ENABLED);
	} else {
		EnableMenuItem(w->mainmenu, IDM_EDIT_CUT, MF_GRAYED);
		EnableMenuItem(w->mainmenu, IDM_EDIT_DELETE, MF_GRAYED);
		EnableMenuItem(w->rclick, IDM_EDIT_CUT, MF_GRAYED);
		EnableMenuItem(w->rclick, IDM_EDIT_DELETE, MF_GRAYED);
	}

	CheckMenuItem(w->mainmenu, IDM_TOOLS_VIM_KEYS, MF_BYCOMMAND |
			(nsoption_bool(vim_keys) ? MF_CHECKED : MF_UNCHECKED));
}


/**
 * Handle win32 context menu message
 *
 * \param gw win32 frontends graphical window.
 * \param hwnd The win32 window handle
 * \param x The x coordinate of the event.
 * \param y the y coordinate of the event.
 * \return true if menu displayed else false
 */
static bool
nsws_ctx_menu(struct gui_window *gw, HWND hwnd, int x, int y)
{
	RECT rc; /* client area of window */
	POINT pt; /* location of mouse click */

	pt.x = x; pt.y = y; /* C89: assigned */
	/* Get the bounding rectangle of the client area. */
	GetClientRect(hwnd, &rc);

	/* Convert the mouse position to client coordinates. */
	ScreenToClient(hwnd, &pt);

	/* If the position is in the client area, display a shortcut menu. */
	if (PtInRect(&rc, pt)) {
		ClientToScreen(hwnd, &pt);
		nsws_update_edit(gw);
		TrackPopupMenu(GetSubMenu(gw->rclick, 0),
			       TPM_CENTERALIGN | TPM_TOPALIGN,
			       x,
			       y,
			       0,
			       hwnd,
			       NULL);

		return true;
	}

	/* Return false if no menu is displayed. */
	return false;
}


/**
 * update state of forward/back buttons/menu items when page changes
 *
 * \param w win32 frontends graphical window.
 */
static void nsws_window_update_forward_back(struct gui_window *w)
{
	bool back;
	bool forward;
	if (w->bw == NULL || w->frame->active != w)
		return;

	forward = browser_window_history_forward_available(w->bw);
	back = browser_window_history_back_available(w->bw);

	if (w->mainmenu != NULL) {
		EnableMenuItem(w->mainmenu, IDM_NAV_FORWARD,
			       (forward ? MF_ENABLED : MF_GRAYED));
		EnableMenuItem(w->mainmenu, IDM_NAV_BACK,
			       (back ? MF_ENABLED : MF_GRAYED));
		EnableMenuItem(w->rclick, IDM_NAV_FORWARD,
			       (forward ? MF_ENABLED : MF_GRAYED));
		EnableMenuItem(w->rclick, IDM_NAV_BACK,
			       (back ? MF_ENABLED : MF_GRAYED));
	}

	if (w->toolbar != NULL) {
		SendMessage(w->toolbar, TB_SETSTATE,
			    (WPARAM) IDM_NAV_FORWARD,
			    MAKELONG((forward ? TBSTATE_ENABLED :
				      TBSTATE_INDETERMINATE), 0));
		SendMessage(w->toolbar, TB_SETSTATE,
			    (WPARAM) IDM_NAV_BACK,
			    MAKELONG((back ? TBSTATE_ENABLED :
				      TBSTATE_INDETERMINATE), 0));
	}
	nsw32_local_history_hide();
}


/**
 * Invalidate an area of a win32 browser window
 *
 * \param gw The netsurf window being invalidated.
 * \param rect area to redraw or NULL for entrire window area.
 * \return NSERROR_OK or appropriate error code.
 */
static nserror
win32_window_invalidate_area(struct gui_window *gw, const struct rect *rect)
{
	RECT *redrawrectp = NULL;
	RECT redrawrect;

	assert(gw != NULL);

	if (rect != NULL) {
		redrawrectp = &redrawrect;

		redrawrect.left = (long)rect->x0 - gw->scrollx;
		redrawrect.top = (long)rect->y0 - gw->scrolly;
		redrawrect.right =(long)rect->x1;
		redrawrect.bottom = (long)rect->y1;

	}
	RedrawWindow(gw->drawingarea,
		     redrawrectp,
		     NULL,
		     RDW_INVALIDATE | RDW_NOERASE);

	return NSERROR_OK;
}


/**
 * Create a new window due to menu selection
 *
 * \param gw frontends graphical window.
 * \return NSERROR_OK on success else appropriate error code.
 */
/** The tab at a position on the strip, or NULL */
static struct gui_window *tab_at(struct nsws_frame *f, int index)
{
	TC_ITEMA item;

	if (f->tabctrl == NULL) {
		return NULL;
	}
	memset(&item, 0, sizeof(item));
	item.mask = TCIF_PARAM;
	if (!SendMessage(f->tabctrl, TCM_GETITEMA, index, (LPARAM)&item)) {
		return NULL;
	}
	return (struct gui_window *)item.lParam;
}

/** The position of a tab on the strip, or -1 */
static int tab_index(struct gui_window *gw)
{
	struct nsws_frame *f = gw->frame;
	int i, n;

	if (f->tabctrl == NULL) {
		return -1;
	}
	n = (int)SendMessage(f->tabctrl, TCM_GETITEMCOUNT, 0, 0);
	for (i = 0; i < n; i++) {
		if (tab_at(f, i) == gw) {
			return i;
		}
	}
	return -1;
}

/**
 * Puts the + button just after the last tab, or at the end of the strip when
 * the tabs fill it.  Tabs change width with their titles, so this follows any
 * change to them.
 */
static void tab_place_newtab(struct nsws_frame *f)
{
	RECT strip, r;
	POINT pt;
	int limit;

	if (f->newtab == NULL ||
	    !SendMessage(f->tabctrl, TCM_GETITEMRECT, f->tabs - 1,
			 (LPARAM)&r)) {
		return;
	}
	GetWindowRect(f->tabctrl, &strip);
	limit = strip.right - strip.left + 2;
	pt.x = (r.right + 2 < limit) ? r.right + 2 : limit;
	pt.y = 2;
	ClientToScreen(f->tabctrl, &pt);
	ScreenToClient(GetParent(f->tabctrl), &pt);
	MoveWindow(f->newtab, pt.x, pt.y, NSWS_NEWTAB_SIZE, NSWS_NEWTAB_SIZE,
		   TRUE);
}

/** Puts a tab's title on the strip */
static void tab_set_label(struct gui_window *gw)
{
	TC_ITEMA item;
	char label[NSWS_TAB_TITLE + 4];
	char *local;
	int i = tab_index(gw);

	if (i < 0) {
		return;
	}
	local = nsws_utf8_to_local((gw->title != NULL) ? gw->title : "");
	if (local != NULL && strlen(local) > NSWS_TAB_TITLE) {
		memcpy(label, local, NSWS_TAB_TITLE);
		strcpy(label + NSWS_TAB_TITLE, "...");
	} else {
		strcpy(label, (local != NULL && local[0] != '\0') ?
		       local : "New Tab");
	}
	free(local);

	memset(&item, 0, sizeof(item));
	item.mask = TCIF_TEXT;
	item.pszText = label;
	SendMessage(gw->frame->tabctrl, TCM_SETITEMA, i, (LPARAM)&item);
	tab_place_newtab(gw->frame);
}

/** Shows a tab's state in the controls it shares with the other tabs */
static void tab_sync_chrome(struct gui_window *gw)
{
	nsurl *url;

	win32_window_set_title(gw, (gw->title != NULL) ? gw->title : "Longboard");
	url = browser_window_access_url(gw->bw);
	if (url != NULL) {
		win32_window_set_url(gw, url);
	}
	win32_window_set_status(gw, "");
	if (gw->throbbing) {
		win32_window_start_throbber(gw);
	} else {
		win32_window_stop_throbber(gw);
	}
	win32_window_page_info_change(gw);
}

/** Makes a tab the one on show */
static void tab_activate(struct gui_window *gw)
{
	struct nsws_frame *f = gw->frame;
	struct gui_window *old = f->active;
	RECT r;

	if (old == gw) {
		return;
	}
	if (old != NULL) {
		nsws_cmd_window_gone(old);
		ShowWindow(old->drawingarea, SW_HIDE);
	}
	f->active = gw;
	SetProp(gw->main, TEXT("GuiWnd"), (HANDLE)gw);
	SetProp(gw->toolbar, TEXT("GuiWnd"), (HANDLE)gw);
	SetProp(gw->urlbar, TEXT("GuiWnd"), (HANDLE)gw);

	if (f->tabctrl != NULL) {
		SendMessage(f->tabctrl, TCM_SETCURSEL, tab_index(gw), 0);
	}

	/* a hidden tab isn't laid out again when the window is resized, as
	 * that would be a reformat for each, so it may need it now */
	GetClientRect(gw->main, &r);
	nsws_window_resize(gw, gw->main, 0, MAKELPARAM(r.right, r.bottom));
	ShowWindow(gw->drawingarea, SW_SHOW);

	font_hwnd = gw->drawingarea;
	tab_sync_chrome(gw);
	SetFocus(gw->drawingarea);
}

/** Moves to the tab \a step places along, going round at the ends */
static void tab_step(struct gui_window *gw, int step)
{
	struct nsws_frame *f = gw->frame;
	struct gui_window *next;
	int i;

	if (f->tabs < 2) {
		return;
	}
	i = (tab_index(gw) + step + f->tabs) % f->tabs;
	next = tab_at(f, i);
	if (next != NULL) {
		tab_activate(next);
	}
}

/** Closes a tab, and the window with its last tab */
static void tab_close(struct gui_window *gw)
{
	struct nsws_frame *f = gw->frame;
	int i;

	if (nsws_print_is_busy()) {
		return;
	}
	if (f->tabs < 2) {
		PostMessage(gw->main, WM_CLOSE, 0, 0);
		return;
	}
	i = tab_index(gw);
	if (f->active == gw) {
		struct gui_window *next = tab_at(f, (i + 1 < f->tabs) ?
						  i + 1 : i - 1);
		tab_activate(next);
	}
	SendMessage(f->tabctrl, TCM_DELETEITEM, i, 0);
	f->tabs--;
	tab_place_newtab(f);

	nsw32_local_history_hide();
	browser_window_destroy(gw->bw);
}

/**
 * The tab strip's messages: the common control has no middle click, nor a
 * right click that says which tab.
 */
static WNDPROC tabctrl_proc;

static LRESULT CALLBACK
nsws_tabctrl_callback(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	struct gui_window *gw;
	TC_HITTESTINFO hit;
	HMENU menu;
	POINT pt;
	int i;

	if (msg == WM_MBUTTONUP || msg == WM_RBUTTONUP) {
		gw = nsws_get_gui_window(GetParent(hwnd));
		hit.pt.x = GET_X_LPARAM(lparam);
		hit.pt.y = GET_Y_LPARAM(lparam);
		hit.flags = 0;
		i = (int)SendMessage(hwnd, TCM_HITTEST, 0, (LPARAM)&hit);
		if (gw != NULL && i >= 0) {
			gw = tab_at(gw->frame, i);
			if (gw == NULL) {
				return 0;
			}
			if (msg == WM_MBUTTONUP) {
				tab_close(gw);
				return 0;
			}
			tab_activate(gw);
			menu = CreatePopupMenu();
			if (menu != NULL) {
				AppendMenuA(menu, MF_STRING, IDM_FILE_NEW_TAB,
					    "&New Tab");
				AppendMenuA(menu, MF_STRING, IDM_NAV_RELOAD,
					    "&Reload");
				AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
				AppendMenuA(menu, MF_STRING, IDM_FILE_CLOSE_TAB,
					    "&Close Tab");
				pt.x = hit.pt.x;
				pt.y = hit.pt.y;
				ClientToScreen(hwnd, &pt);
				TrackPopupMenu(menu, TPM_LEFTALIGN |
					       TPM_TOPALIGN | TPM_RIGHTBUTTON,
					       pt.x, pt.y, 0, gw->main, NULL);
				DestroyMenu(menu);
			}
			return 0;
		}
	}
	return CallWindowProc(tabctrl_proc, hwnd, msg, wparam, lparam);
}

/**
 * Create a window's tab strip, hidden until there is a second tab.
 *
 * \return The strip, or NULL where comctl32 hasn't one: tabs then open as
 *         new windows.
 */
static HWND nsws_window_create_tabs(HINSTANCE hInstance, struct gui_window *gw)
{
	HWND hwnd;

	hwnd = CreateWindowExA(0, "SysTabControl32", "",
			       WS_CHILD | WS_CLIPSIBLINGS | TCS_TABS |
			       TCS_SINGLELINE | TCS_FOCUSNEVER,
			       0, 0, 0, 0, gw->main, NULL, hInstance, NULL);
	if (hwnd == NULL) {
		return NULL;
	}
	SendMessage(hwnd, WM_SETFONT,
		    (WPARAM)GetStockObject(ANSI_VAR_FONT), FALSE);
	tabctrl_proc = (WNDPROC)GetWindowLongPtr(hwnd, GWLP_WNDPROC);
	SetWindowLongPtr(hwnd, GWLP_WNDPROC, (LONG_PTR)nsws_tabctrl_callback);

	/* a click arrives as the New Tab menu command */
	gw->frame->newtab = CreateWindowExA(0, "BUTTON", "+",
					    WS_CHILD | BS_PUSHBUTTON,
					    0, 0, 0, 0, gw->main,
					    (HMENU)IDM_FILE_NEW_TAB,
					    hInstance, NULL);
	if (gw->frame->newtab != NULL) {
		SendMessage(gw->frame->newtab, WM_SETFONT,
			    (WPARAM)GetStockObject(ANSI_VAR_FONT), FALSE);
	}
	return hwnd;
}

/** Adds a tab to the strip, at the end */
static void tab_add(struct gui_window *gw)
{
	TC_ITEMA item;
	struct nsws_frame *f = gw->frame;

	if (f->tabctrl == NULL) {
		return;
	}
	memset(&item, 0, sizeof(item));
	item.mask = TCIF_TEXT | TCIF_PARAM;
	item.pszText = "New Tab";
	item.lParam = (LPARAM)gw;
	SendMessage(f->tabctrl, TCM_INSERTITEMA, f->tabs, (LPARAM)&item);
	f->tabs++;
	tab_place_newtab(f);
}


static nserror win32_open_new_window(struct gui_window *gw)
{
	const char *addr;
	nsurl *url;
	nserror ret;

	if (nsoption_charp(homepage_url) != NULL) {
		addr = nsoption_charp(homepage_url);
	} else {
		addr = NETSURF_HOMEPAGE;
	}

	ret = nsurl_create(addr, &url);
	if (ret == NSERROR_OK) {
		ret = browser_window_create(BW_CREATE_HISTORY,
					    url,
					    NULL,
					    gw->bw,
					    NULL);
		nsurl_unref(url);
	}

	return ret;
}


/**
 * handle command message on main browser window
 *
 * \param hwnd The win32 window handle
 * \param gw win32 gui window
 * \param notification_code notification code
 * \param identifier notification identifier
 * \param ctrl_window The win32 control window handle
 * \return appropriate response for command
 */
static LRESULT
nsws_window_command(HWND hwnd,
		    struct gui_window *gw,
		    int notification_code,
		    int identifier,
		    HWND ctrl_window)
{
	nserror ret;

	NSLOG(netsurf, INFO,
	      ("notification_code %x identifier %x ctrl_window %p",
	      notification_code,
	      identifier,
	      ctrl_window));

	/* Tools > User Agent: the page is fetched again, so the server and
	 * its scripts see the new one */
	if (identifier >= IDM_TOOLS_UA_FIRST &&
	    identifier <= IDM_TOOLS_UA_CUSTOM) {
		if (nsws_ua_command(hinst, gw->main, identifier) &&
		    gw->bw != NULL) {
			browser_window_reload(gw->bw, true);
		}
		nsws_ua_menu_check(gw->mainmenu);
		return 0;
	}

	switch(identifier) {

	case IDM_FILE_QUIT:
	{
		struct gui_window *w;
		w = window_list;
		while (w != NULL) {
			PostMessage(w->main, WM_CLOSE, 0, 0);
			w = w->next;
		}
		break;
	}

	case IDM_FILE_OPEN_LOCATION:
		SetFocus(gw->urlbar);
		SendMessage(gw->urlbar, EM_SETSEL, 0, -1);
		break;

	case IDM_FILE_OPEN_FILE:
		nsws_cmd_open_file(gw);
		break;

	case IDM_FILE_OPEN_WINDOW:
		ret = win32_open_new_window(gw);
		if (ret != NSERROR_OK) {
			win32_warning(messages_get_errorcode(ret), 0);
		}
		break;

	case IDM_FILE_NEW_TAB:
		ret = nsws_window_new_tab(gw, NULL, true);
		if (ret != NSERROR_OK) {
			win32_warning(messages_get_errorcode(ret), 0);
		}
		break;

	case IDM_FILE_CLOSE_TAB:
		tab_close(gw);
		break;

	case IDM_VIEW_NEXT_TAB:
		tab_step(gw, 1);
		break;

	case IDM_VIEW_PREV_TAB:
		tab_step(gw, -1);
		break;

	case IDM_FILE_CLOSE_WINDOW:
		PostMessage(gw->main, WM_CLOSE, 0, 0);
		break;

	case IDM_FILE_SAVE_PAGE:
		nsws_cmd_save_page(gw, NSWS_SAVE_PAGE);
		break;

	case IDM_FILE_SAVEAS_TEXT:
		nsws_cmd_save_page(gw, NSWS_SAVE_TEXT);
		break;

	case IDM_FILE_SAVEAS_PDF:
		nsws_cmd_save_page(gw, NSWS_SAVE_PDF);
		break;

	case IDM_FILE_SAVEAS_POSTSCRIPT:
		break;

	case IDM_FILE_PRINT_PREVIEW:
		nsws_print_preview(gw);
		break;

	case IDM_FILE_PRINT:
		nsws_print(gw);
		break;

	case IDM_EDIT_CUT:
		if (GetFocus() == gw->urlbar) {
			SendMessage(gw->urlbar, WM_CUT, 0, 0);
		} else {
			SendMessage(gw->drawingarea, WM_CUT, 0, 0);
		}
		break;

	case IDM_EDIT_COPY:
		if (GetFocus() == gw->urlbar) {
			SendMessage(gw->urlbar, WM_COPY, 0, 0);
		} else {
			SendMessage(gw->drawingarea, WM_COPY, 0, 0);
		}
		break;

	case IDM_EDIT_PASTE: {
		if (GetFocus() == gw->urlbar) {
			SendMessage(gw->urlbar, WM_PASTE, 0, 0);
		} else {
			SendMessage(gw->drawingarea, WM_PASTE, 0, 0);
		}
		break;
	}

	case IDM_EDIT_DELETE:
		if (GetFocus() == gw->urlbar)
			SendMessage(gw->urlbar, WM_CLEAR, 0, 0);
		else
			SendMessage(gw->drawingarea, WM_CLEAR, 0, 0);
		break;

	case IDM_EDIT_SELECT_ALL:
		if (GetFocus() == gw->urlbar)
			SendMessage(gw->urlbar, EM_SETSEL, 0, -1);
		else
			browser_window_key_press(gw->bw, NS_KEY_SELECT_ALL);
		break;

	case IDM_EDIT_SEARCH:
		nsws_cmd_find(gw);
		break;

	case IDM_EDIT_FIND_NEXT:
		nsws_cmd_find_again(gw, false);
		break;

	case IDM_EDIT_FIND_PREV:
		nsws_cmd_find_again(gw, true);
		break;

	case IDM_CTX_OPEN_LINK:
	case IDM_CTX_OPEN_LINK_NEW:
	case IDM_CTX_OPEN_LINK_TAB:
	case IDM_CTX_SAVE_LINK:
	case IDM_CTX_COPY_LINK:
	case IDM_CTX_OPEN_OBJECT:
	case IDM_CTX_SAVE_OBJECT:
	case IDM_CTX_COPY_OBJECT:
		nsws_cmd_context_command(gw, identifier);
		break;

	case IDM_EDIT_PREFERENCES:
	{
		nsurl *cur = (gw->bw != NULL) ?
			browser_window_access_url(gw->bw) : NULL;
		nsws_prefs_dialog_init(hinst, gw->main,
				(cur != NULL) ? nsurl_access(cur) : NULL);
		/* settings that change how pages are drawn (styles, images)
		 * need a reload to show; that is left to the user */
	}
		break;

	case IDM_NAV_BACK:
		if ((gw->bw != NULL) &&
		    (browser_window_history_back_available(gw->bw))) {
			browser_window_history_back(gw->bw, false);
		}
		nsws_window_update_forward_back(gw);
		break;

	case IDM_NAV_FORWARD:
		if ((gw->bw != NULL) &&
		    (browser_window_history_forward_available(gw->bw))) {
			browser_window_history_forward(gw->bw, false);
		}
		nsws_window_update_forward_back(gw);
		break;

	case IDM_NAV_HOME:
	{
		nsurl *url;
		ret = nsurl_create(nsoption_charp(homepage_url), &url);

		if (ret != NSERROR_OK) {
			win32_report_nserror(ret, 0);
		} else {
			browser_window_navigate(gw->bw,
						url,
						NULL,
						BW_NAVIGATE_HISTORY,
						NULL,
						NULL,
						NULL);
			nsurl_unref(url);
		}
		break;
	}

	case IDM_NAV_STOP:
		if (gw->pagefull) {
			/* Esc leaves a page's fullscreen */
			nsws_page_fullscreen_leave(gw, true);
			break;
		}
		browser_window_stop(gw->bw);
		break;

	case IDM_NAV_RELOAD:
		browser_window_reload(gw->bw, true);
		break;

	case IDM_NAV_LOCALHISTORY:
		nsw32_local_history_present(gw->main, gw->bw);
		break;

	case IDM_NAV_GLOBALHISTORY:
		nsw32_global_history_present(hinst);
		break;

	case IDM_TOOLS_COOKIES:
		nsw32_cookies_present(NULL);
		break;

	case IDM_TOOLS_VIM_KEYS:
		/* vim-style keys and link hints (vimkeys.c), kept in Choices */
		nsoption_set_bool(vim_keys, !nsoption_bool(vim_keys));
		nsws_prefs_save();
		CheckMenuItem(gw->mainmenu, IDM_TOOLS_VIM_KEYS, MF_BYCOMMAND |
				(nsoption_bool(vim_keys) ? MF_CHECKED :
				MF_UNCHECKED));
		break;

	case IDM_NAV_BOOKMARKS:
		nsw32_hotlist_present(hinst);
		break;

	case IDM_NAV_ADD_BOOKMARK:
		nsws_cmd_add_bookmark(gw);
		break;

	case IDM_VIEW_ZOOMPLUS:
		browser_window_set_scale(gw->bw, 0.1, false);
		break;

	case IDM_VIEW_ZOOMMINUS:
		browser_window_set_scale(gw->bw, -0.1, false);
		break;

	case IDM_VIEW_ZOOMNORMAL:
		browser_window_set_scale(gw->bw, 1.0, true);
		break;

	case IDM_VIEW_SOURCE:
		nsws_cmd_view_source(gw);
		break;

	case IDM_VIEW_SAVE_WIN_METRICS: {
		RECT r;
		GetWindowRect(gw->main, &r);
		nsoption_set_int(window_x, r.left);
		nsoption_set_int(window_y, r.top);
		nsoption_set_int(window_width, r.right - r.left);
		nsoption_set_int(window_height, r.bottom - r.top);

		nsws_prefs_save();
		break;
	}

	case IDM_VIEW_FULLSCREEN:
		if (gw->pagefull) {
			/* F11 leaves a page's fullscreen too */
			nsws_page_fullscreen_leave(gw, true);
		} else {
			nsws_window_set_fullscreen(gw, gw->fullscreen == NULL);
		}
		break;

	case IDM_TOOLS_DOWNLOADS:
		nsws_download_show(gw->main);
		break;

	case IDM_VIEW_TOGGLE_DEBUG_RENDERING:
		if (gw->bw != NULL) {
			browser_window_debug(gw->bw, CONTENT_DEBUG_REDRAW);
			/* TODO: This should only redraw, not reformat.
			 * (Layout doesn't change, so reformat is a waste of time) */
			browser_window_schedule_reformat(gw->bw);
		}
		break;

	case IDM_VIEW_DEBUGGING_SAVE_BOXTREE:
		break;

	case IDM_VIEW_DEBUGGING_SAVE_DOMTREE:
		break;

	/* legacy-Windows port: Contents and Guide are greyed out until
	 * Longboard has documentation; Info opens the project page */
	case IDM_HELP_CONTENTS:
	case IDM_HELP_GUIDE:
		break;

	case IDM_HELP_INFO:
		nsws_window_go(hwnd, "https://github.com/GenSayer/Longboard");
		break;

	case IDM_HELP_ABOUT:
		nsw32_about_dialog_init(hinst, gw->main);
		break;

	case IDC_MAIN_LAUNCH_URL:
	{
		int len;
		nsurl *url;
		nserror err;
		char *addr; /* C89: no variable-length arrays */

		if (GetFocus() != gw->urlbar)
			break;

		len = SendMessage(gw->urlbar, WM_GETTEXTLENGTH, 0, 0);
		addr = malloc(len + 1);
		if (addr == NULL) break;
		SendMessage(gw->urlbar, WM_GETTEXT, (WPARAM)(len + 1), (LPARAM)addr);
		NSLOG(netsurf, INFO, ("launching %s\n", addr));

		err = nsurl_create(addr, &url);
		free(addr);

		if (err != NSERROR_OK) {
			win32_report_nserror(err, 0);
		} else {
			browser_window_navigate(gw->bw,
						url,
						NULL,
						BW_NAVIGATE_HISTORY,
						NULL,
						NULL,
						NULL);
			nsurl_unref(url);
			/* NetSurf port: keys go to the page after Return,
			 * as in other browsers (arrows, space scroll it) */
			SetFocus(gw->drawingarea);
		}

		break;
	}


	default:
		return 1; /* unhandled */

	}
	return 0; /* control message handled */
}


/**
 * Get the scroll position of a win32 browser window.
 *
 * \param gw gui_window
 * \param sx receives x ordinate of point at top-left of window
 * \param sy receives y ordinate of point at top-left of window
 * \return true iff successful
 */
static bool win32_window_get_scroll(struct gui_window *gw, int *sx, int *sy)
{
	NSLOG(netsurf, INFO, ("get scroll"));
	if (gw == NULL)
		return false;

	*sx = gw->scrollx;
	*sy = gw->scrolly;

	return true;
}


/**
 * The window filling the screen, without a frame (F11), or back.
 *
 * Its screen rectangle is kept in gw->fullscreen meanwhile. It was left
 * always on top when restored; now it isn't.
 */
static void nsws_window_set_fullscreen(struct gui_window *gw, bool on)
{
	if (on) {
		if (gw->fullscreen != NULL) {
			return;
		}
		gw->fullscreen = malloc(sizeof(RECT));
		if (gw->fullscreen == NULL) {
			win32_warning("NoMemory", 0);
			return;
		}
		GetWindowRect(gw->main, gw->fullscreen);
		SetWindowLong(gw->main, GWL_STYLE, WS_CLIPCHILDREN |
			      WS_CLIPSIBLINGS);
		SetWindowPos(gw->main, HWND_TOPMOST, 0, 0,
			     GetSystemMetrics(SM_CXSCREEN),
			     GetSystemMetrics(SM_CYSCREEN),
			     SWP_SHOWWINDOW | SWP_FRAMECHANGED);
	} else {
		if (gw->fullscreen == NULL) {
			return;
		}
		SetWindowLong(gw->main, GWL_STYLE,
			      WS_OVERLAPPEDWINDOW |
			      WS_HSCROLL | WS_VSCROLL |
			      WS_CLIPCHILDREN |
			      WS_CLIPSIBLINGS | CS_DBLCLKS);
		SetWindowPos(gw->main, HWND_NOTOPMOST,
			     gw->fullscreen->left,
			     gw->fullscreen->top,
			     gw->fullscreen->right - gw->fullscreen->left,
			     gw->fullscreen->bottom - gw->fullscreen->top,
			     SWP_SHOWWINDOW | SWP_FRAMECHANGED);
		free(gw->fullscreen);
		gw->fullscreen = NULL;
	}
}

/** Lay the window's parts out again for its current size */
static void nsws_window_relayout(struct gui_window *gw)
{
	RECT r;

	GetClientRect(gw->main, &r);
	SendMessage(gw->main, WM_SIZE, SIZE_RESTORED,
		    MAKELPARAM(r.right - r.left, r.bottom - r.top));
	InvalidateRect(gw->main, NULL, TRUE);
}

/* exported interface documented in windows/window.h */
void nsws_page_fullscreen_leave(struct gui_window *gw, bool tell_page)
{
	if (gw == NULL || !gw->pagefull) {
		return;
	}
	gw->pagefull = false;
	SetMenu(gw->main, gw->mainmenu);
	if (gw->toolbar != NULL) {
		ShowWindow(gw->toolbar, SW_SHOW);
	}
	if (gw->statusbar != NULL) {
		ShowWindow(gw->statusbar, SW_SHOW);
	}
	if (gw->pagefull_owns) {
		nsws_window_set_fullscreen(gw, false);
		gw->pagefull_owns = false;
	}
	nsws_window_relayout(gw);
	if (tell_page && gw->bw != NULL) {
		ns_fullscreen_exited(gw->bw);
	}
}

/**
 * The Fullscreen API (javascript/fullscreen.h): show only bw's page,
 * filling the screen, or go back. Only the tab on show may.
 */
static bool nsws_page_fullscreen(struct browser_window *bw, bool on)
{
	struct gui_window *gw;

	for (gw = window_list; gw != NULL; gw = gw->next) {
		if (gw->bw == bw) {
			break;
		}
	}
	if (gw == NULL) {
		return false;
	}
	if (!on) {
		nsws_page_fullscreen_leave(gw, false);
		return true;
	}
	if (gw->pagefull) {
		return true;
	}
	if (gw->frame != NULL && gw->frame->active != gw) {
		return false;
	}
	gw->pagefull_owns = (gw->fullscreen == NULL);
	if (gw->pagefull_owns) {
		nsws_window_set_fullscreen(gw, true);
	}
	gw->pagefull = true;
	SetMenu(gw->main, NULL);
	if (gw->toolbar != NULL) {
		ShowWindow(gw->toolbar, SW_HIDE);
	}
	if (gw->statusbar != NULL) {
		ShowWindow(gw->statusbar, SW_HIDE);
	}
	if (gw->frame != NULL && gw->frame->tabctrl != NULL) {
		ShowWindow(gw->frame->tabctrl, SW_HIDE);
	}
	if (gw->frame != NULL && gw->frame->newtab != NULL) {
		ShowWindow(gw->frame->newtab, SW_HIDE);
	}
	nsws_window_relayout(gw);
	SetFocus(gw->drawingarea);
	return true;
}

static const struct ns_fullscreen_table nsws_fullscreen_table = {
	nsws_page_fullscreen
};

/* exported interface documented in windows/window.h */
void nsws_fullscreen_init(void)
{
	ns_fullscreen = &nsws_fullscreen_table;
}

/**
 * handle WM_SIZE message on main browser window
 *
 * \param gw win32 gui window
 * \param hwnd The win32 window handle
 * \param wparam The w win32 parameter
 * \param lparam The l win32 parameter
 * \return appropriate response for resize
 */
static LRESULT
nsws_window_resize(struct gui_window *gw,
		   HWND hwnd,
		   WPARAM wparam,
		   LPARAM lparam)
{
	RECT rstatus, rtool;
	HWND tabs = gw->frame->tabctrl;
	int stripheight = (tabs != NULL) ? NSWS_TABS_HEIGHT : 0;

	if (gw->pagefull) {
		/* the Fullscreen API: nothing but the page */
		gw->width = LOWORD(lparam);
		gw->height = HIWORD(lparam);
		if (gw->drawingarea != NULL) {
			MoveWindow(gw->drawingarea, 0, 0, gw->width,
				   gw->height, true);
		}
		return 0;
	}

	/* Lay out whichever parts exist: if one couldn't be created, the
	 * page must still get its area (it stayed 0 by 0 before). */
	SetRectEmpty(&rtool);
	SetRectEmpty(&rstatus);
	if (gw->statusbar != NULL) {
		SendMessage(gw->statusbar, WM_SIZE, wparam, lparam);
		GetWindowRect(gw->statusbar, &rstatus);
	}
	if (gw->toolbar != NULL) {
		SendMessage(gw->toolbar, WM_SIZE, wparam, lparam);
		GetClientRect(gw->toolbar, &rtool);
	}
	gw->width = LOWORD(lparam);
	gw->height = HIWORD(lparam) - (rtool.bottom - rtool.top) -
		(rstatus.bottom - rstatus.top) - stripheight;

	if (tabs != NULL) {
		MoveWindow(tabs, 0, rtool.bottom,
			   gw->width - NSWS_NEWTAB_SPACE, stripheight, true);
		ShowWindow(tabs, SW_SHOW);
		if (gw->frame->newtab != NULL) {
			tab_place_newtab(gw->frame);
			ShowWindow(gw->frame->newtab, SW_SHOW);
		}
	}

	if (gw->drawingarea != NULL) {
		MoveWindow(gw->drawingarea,
			   0,
			   rtool.bottom + stripheight,
			   gw->width,
			   gw->height,
			   true);
	}
	nsws_window_update_forward_back(gw);

	if (gw->toolbar != NULL) {
		SendMessage(gw->toolbar, TB_SETSTATE,
			    (WPARAM) IDM_NAV_STOP,
			    MAKELONG(TBSTATE_INDETERMINATE, 0));
	}

	return 0;
}


/**
 * callback for browser window win32 events
 *
 * \param hwnd The win32 window handle
 * \param msg The win32 message identifier
 * \param wparam The w win32 parameter
 * \param lparam The l win32 parameter
 */
static LRESULT CALLBACK
nsws_window_event_callback(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	struct gui_window *gw;
	RECT rmain;
	LPCREATESTRUCTW createstruct;

	LOG_WIN_MSG(hwnd, msg, wparam, lparam);

	gw = nsws_get_gui_window(hwnd);

	switch (msg) {
	case WM_NCCREATE: /* non client area create */
		/* gw is passed as the lpParam from createwindowex() */
		createstruct = (LPCREATESTRUCTW)lparam;
		gw = (struct gui_window *)createstruct->lpCreateParams;

		/* set the gui window associated with this window handle */
		SetProp(hwnd, TEXT("GuiWnd"), (HANDLE)gw);

		NSLOG(netsurf, INFO,
		      ("created hWnd:%p hInstance %p GUI window %p",
		      hwnd, createstruct->hInstance, gw));

		break;

	case WM_CREATE:
		/*
		 * To cause all the component child windows to be
		 * re-sized correctly a WM_SIZE message of the actual
		 * created size must be sent.
		 *
		 * The message must be posted here because the actual
		 * size values of the component windows are not known
		 * until after the WM_CREATE message is dispatched.
		 */
		GetClientRect(hwnd, &rmain);
		PostMessage(hwnd, WM_SIZE, 0,
			    MAKELPARAM(rmain.right, rmain.bottom));
		break;

	case WM_CLOSE:
		if (nsws_print_is_busy()) {
			return 0;
		}
		break;

	case WM_CONTEXTMENU:
		if (nsws_ctx_menu(gw, hwnd, GET_X_LPARAM(lparam),
				  GET_Y_LPARAM(lparam))) {
			return 0;
		}
		break;

	case WM_COMMAND:
		if (nsws_window_command(hwnd, gw, HIWORD(wparam),
					LOWORD(wparam), (HWND)lparam) == 0) {
			return 0;
		}
		break;

	case WM_NOTIFY:
		if (gw != NULL && gw->frame->tabctrl != NULL &&
		    ((LPNMHDR)lparam)->hwndFrom == gw->frame->tabctrl &&
		    ((LPNMHDR)lparam)->code == TCN_SELCHANGE) {
			int i = (int)SendMessage(gw->frame->tabctrl,
						 TCM_GETCURSEL, 0, 0);
			struct gui_window *next = tab_at(gw->frame, i);

			if (next != NULL) {
				tab_activate(next);
			}
			return 0;
		}
		break;

	case WM_SIZE:
		return nsws_window_resize(gw, hwnd, wparam, lparam);

	case WM_NCDESTROY:
		RemoveProp(hwnd, TEXT("GuiWnd"));
		nsw32_local_history_hide();
		{
			struct nsws_frame *f = gw->frame;
			struct gui_window *w;

			/* every tab; the child windows are already gone.  The
			 * last one frees the frame. */
			f->closing = true;
			while (f->tabs > 1) {
				for (w = window_list; w->frame != f;
				     w = w->next) {
				}
				f->tabs--;
				browser_window_destroy(w->bw);
			}
			for (w = window_list; w->frame != f; w = w->next) {
			}
			browser_window_destroy(w->bw);
		}
		if (--open_windows <= 0) {
			win32_set_quit(true);
		}
		break;

	}

	return nsws_def_window_proc(hwnd, msg, wparam, lparam);
}

static void destroy_page_info_bitmaps(struct gui_window *gw)
{
	DeleteObject(gw->hPageInfo[PAGE_STATE_UNKNOWN]);
	DeleteObject(gw->hPageInfo[PAGE_STATE_INTERNAL]);
	DeleteObject(gw->hPageInfo[PAGE_STATE_LOCAL]);
	DeleteObject(gw->hPageInfo[PAGE_STATE_INSECURE]);
	DeleteObject(gw->hPageInfo[PAGE_STATE_SECURE_OVERRIDE]);
	DeleteObject(gw->hPageInfo[PAGE_STATE_SECURE_ISSUES]);
	DeleteObject(gw->hPageInfo[PAGE_STATE_SECURE]);
}

static void load_page_info_bitmaps(HINSTANCE hInstance, struct gui_window *gw)
{
	gw->hPageInfo[PAGE_STATE_UNKNOWN] = LoadBitmap(hInstance, MAKEINTRESOURCE(IDB_PAGEINFO_INTERNAL));
	gw->hPageInfo[PAGE_STATE_INTERNAL] = LoadBitmap(hInstance, MAKEINTRESOURCE(IDB_PAGEINFO_INTERNAL));
	gw->hPageInfo[PAGE_STATE_LOCAL] = LoadBitmap(hInstance, MAKEINTRESOURCE(IDB_PAGEINFO_LOCAL));
	gw->hPageInfo[PAGE_STATE_INSECURE] = LoadBitmap(hInstance, MAKEINTRESOURCE(IDB_PAGEINFO_INSECURE));
	gw->hPageInfo[PAGE_STATE_SECURE_OVERRIDE] = LoadBitmap(hInstance, MAKEINTRESOURCE(IDB_PAGEINFO_WARNING));
	gw->hPageInfo[PAGE_STATE_SECURE_ISSUES] = LoadBitmap(hInstance, MAKEINTRESOURCE(IDB_PAGEINFO_WARNING));
	gw->hPageInfo[PAGE_STATE_SECURE] = LoadBitmap(hInstance, MAKEINTRESOURCE(IDB_PAGEINFO_SECURE));
}


/**
 * create a new gui_window to contain a browser_window.
 *
 * \param bw the browser_window to connect to the new gui_window
 * \param existing An existing window.
 * \param flags The flags controlling the construction.
 * \return The new win32 gui window or NULL on error.
 */
static struct gui_window *
win32_window_create(struct browser_window *bw,
		    struct gui_window *existing,
		    gui_window_create_flags flags)
{
	struct gui_window *gw;
	bool tab;

	NSLOG(netsurf, INFO, ("Creating gui window for browser window %p", bw));

	gw = calloc(1, sizeof(struct gui_window));
	if (gw == NULL) {
		return NULL;
	}

	/* connect gui window to browser window */
	gw->bw = bw;

	gw->width = 800;
	gw->height = 600;
	gw->toolbuttonsize = 24;
	gw->requestscrollx = 0;
	gw->requestscrolly = 0;
	gw->localhistory = NULL;

	tab = ((flags & GW_CREATE_TAB) != 0) && (existing != NULL) &&
		(existing->frame->tabctrl != NULL) &&
		!existing->frame->closing;

	if (!tab) {
		gw->frame = calloc(1, sizeof(struct nsws_frame));
		if (gw->frame == NULL) {
			free(gw);
			return NULL;
		}
		gw->frame->active = gw;
		gw->frame->tabs = 1;
		load_page_info_bitmaps(hinst, gw);
	}

	gw->mouse = malloc(sizeof(struct browser_mouse));
	if (gw->mouse == NULL) {
		if (!tab) {
			free(gw->frame);
		}
		free(gw);
		NSLOG(netsurf, INFO, ("Unable to allocate mouse state"));
		return NULL;
	}
	gw->mouse->gui = gw;
	gw->mouse->state = 0;
	gw->mouse->pressed_x = 0;
	gw->mouse->pressed_y = 0;

	/* add window to list */
	if (window_list != NULL) {
		window_list->prev = gw;
	}
	gw->next = window_list;
	window_list = gw;

	if (tab) {
		/* a tab shares its window's controls */
		int i;

		gw->frame = existing->frame;
		gw->main = existing->main;
		gw->toolbar = existing->toolbar;
		gw->urlbar = existing->urlbar;
		gw->throbber = existing->throbber;
		gw->statusbar = existing->statusbar;
		gw->mainmenu = existing->mainmenu;
		gw->rclick = existing->rclick;
		gw->acceltable = existing->acceltable;
		gw->toolbuttonc = existing->toolbuttonc;
		gw->toolbuttonsize = existing->toolbuttonsize;
		for (i = 0; i < 8; i++) {
			gw->hPageInfo[i] = existing->hPageInfo[i];
		}
		gw->width = gw->frame->active->width;
		gw->height = gw->frame->active->height;

		gw->drawingarea = nsws_window_create_drawable(hinst, gw->main,
							      gw);
		ShowWindow(gw->drawingarea, SW_HIDE);
		tab_add(gw);
		MoveWindow(gw->drawingarea, 0, 0, gw->width, gw->height, FALSE);
		if ((flags & GW_CREATE_FOREGROUND) != 0) {
			tab_activate(gw);
		}
		if ((flags & GW_CREATE_FOCUS_LOCATION) != 0) {
			SetFocus(gw->urlbar);
		}
		return gw;
	}

	gw->main = nsws_window_create(hinst, gw);
	gw->toolbar = nsws_window_create_toolbar(hinst, gw->main, gw);
	gw->statusbar = nsws_window_create_statusbar(hinst, gw->main, gw);
	gw->drawingarea = nsws_window_create_drawable(hinst, gw->main, gw);
	gw->frame->tabctrl = nsws_window_create_tabs(hinst, gw);
	gw->frame->tabs = 0;
	if (gw->frame->tabctrl == NULL) {
		gw->frame->tabs = 1;
	} else {
		tab_add(gw);
	}

	NSLOG(netsurf, INFO,
	      ("new window: main:%p toolbar:%p statusbar %p drawingarea %p",
	      gw->main,
	      gw->toolbar,
	      gw->statusbar,
	      gw->drawingarea));

	font_hwnd = gw->drawingarea;
	open_windows++;
	ShowWindow(gw->main, SW_SHOWNORMAL);

	return gw;
}


/**
 * Destroy previously created win32 window
 *
 * \param w The gui window to destroy.
 */
static void win32_window_destroy(struct gui_window *w)
{
	if (w == NULL)
		return;

	nsws_cmd_window_gone(w);

	if (w->prev != NULL)
		w->prev->next = w->next;
	else
		window_list = w->next;

	if (w->next != NULL)
		w->next->prev = w->prev;

	free(w->title);

	if (!w->frame->closing) {
		/* one tab of several: the window stays */
		RemoveProp(w->drawingarea, TEXT("GuiWnd"));
		DestroyWindow(w->drawingarea);
		free(w);
		return;
	}

	/* the last tab of a window takes what they shared */
	if (w->frame->tabs <= 1) {
		struct gui_window *other;
		bool last = true;

		for (other = window_list; other != NULL; other = other->next) {
			if (other->frame == w->frame) {
				last = false;
			}
		}
		if (last) {
			DestroyAcceleratorTable(w->acceltable);
			destroy_page_info_bitmaps(w);
			free(w->frame);
		}
	}

	free(w);
	w = NULL;
}


/**
 * Find the current dimensions of a win32 browser window's content area.
 *
 * \param gw gui_window to measure
 * \param width	 receives width of window
 * \param height receives height of window
 * \return NSERROR_OK and width and height updated
 */
static nserror
win32_window_get_dimensions(struct gui_window *gw, int *width, int *height)
{
	*width = gw->width;
	*height = gw->height;

	NSLOG(netsurf, INFO, ("gw:%p w=%d h=%d", gw, *width, *height));

	return NSERROR_OK;
}


/**
 * Update the extent of the inside of a browser window to that of the
 * current content.
 *
 * \param w gui_window to update the extent of
 */
static void win32_window_update_extent(struct gui_window *gw)
{
	struct rect rect;
	rect.x0 = rect.x1 = gw->scrollx;
	rect.y0 = rect.y1 = gw->scrolly;
	win32_window_set_scroll(gw, &rect);
}


/**
 * set win32 browser window title
 *
 * \param w the win32 gui window.
 * \param title to set on window
 */
static void win32_window_set_title(struct gui_window *w, const char *title)
{
	char *fulltitle;

	if (w == NULL) {
		return;
	}

	NSLOG(netsurf, INFO, ("%p, title %s", w, title));

	if (w->title != title) {
		char *copy = strdup(title);

		if (copy != NULL) {
			free(w->title);
			w->title = copy;
			tab_set_label(w);
		}
	}
	if (w->frame->active != w) {
		return;
	}

	fulltitle = malloc(strlen(title) + SLEN("  -  Longboard") + 1);
	if (fulltitle == NULL) {
		NSLOG(netsurf, ERROR, ("%s",
		      messages_get_errorcode(NSERROR_NOMEM)));
		return;
	}

	strcpy(fulltitle, title);
	strcat(fulltitle, "  -  Longboard");

	nsws_set_window_text(w->main, fulltitle);
	free(fulltitle);
}


/**
 * Set the navigation url in a win32 browser window.
 *
 * \param gw window to update.
 * \param url The url to use as icon.
 */
static nserror win32_window_set_url(struct gui_window *gw, nsurl *url)
{
	if (gw->frame->active != gw) {
		return NSERROR_OK;
	}
	SendMessage(gw->urlbar, WM_SETTEXT, 0, (LPARAM) nsurl_access(url));

	return NSERROR_OK;
}


/**
 * Set the status bar of a win32 browser window.
 *
 * \param w gui_window to update
 * \param text new status text
 */
static void win32_window_set_status(struct gui_window *w, const char *text)
{
	if (w == NULL || w->frame->active != w) {
		return;
	}
	SendMessage(w->statusbar, WM_SETTEXT, 0, (LPARAM)text);
}


/**
 * Change the win32 mouse pointer shape
 *
 * \param w The gui window to change pointer shape in.
 * \param shape The new shape to change to.
 */
static void
win32_window_set_pointer(struct gui_window *w, gui_pointer_shape shape)
{
	if (w != NULL && w->frame->active != w) {
		return;
	}
	SetCursor(nsws_get_pointer(shape));
}


/**
 * Give the win32 input focus to a window
 *
 * \param w window with caret
 * \param x coordinates of caret
 * \param y coordinates of caret
 * \param height height of caret
 * \param clip rectangle to clip caret or NULL if none
 */
static void
win32_window_place_caret(struct gui_window *w, int x, int y,
			 int height, const struct rect *clip)
{
	if (w == NULL || w->frame->active != w) {
		return;
	}

	CreateCaret(w->drawingarea, (HBITMAP)NULL, 1, height );
	SetCaretPos(x - w->scrollx, y  - w->scrolly);
	ShowCaret(w->drawingarea);
}


/**
 * Remove the win32 input focus from window
 *
 * \param gw window with caret
 */
static void win32_window_remove_caret(struct gui_window *gw)
{
	if (gw == NULL)
		return;
	HideCaret(gw->drawingarea);
}


/**
 * start a win32 navigation throbber.
 *
 * \param w window in which to start throbber.
 */
static void win32_window_start_throbber(struct gui_window *w)
{
	if (w == NULL)
		return;
	w->throbbing = true;
	if (w->frame->active != w)
		return;
	nsws_window_update_forward_back(w);

	if (w->mainmenu != NULL) {
		EnableMenuItem(w->mainmenu, IDM_NAV_STOP, MF_ENABLED);
		EnableMenuItem(w->mainmenu, IDM_NAV_RELOAD, MF_GRAYED);
	}
	if (w->rclick != NULL) {
		EnableMenuItem(w->rclick, IDM_NAV_STOP, MF_ENABLED);
		EnableMenuItem(w->rclick, IDM_NAV_RELOAD, MF_GRAYED);
	}
	if (w->toolbar != NULL) {
		SendMessage(w->toolbar, TB_SETSTATE, (WPARAM) IDM_NAV_STOP,
			    MAKELONG(TBSTATE_ENABLED, 0));
		SendMessage(w->toolbar, TB_SETSTATE,
			    (WPARAM) IDM_NAV_RELOAD,
			    MAKELONG(TBSTATE_INDETERMINATE, 0));
	}
	w->throbbing = true;
	Animate_Play(w->throbber, 0, -1, -1);
}


/**
 * stop a win32 navigation throbber.
 *
 * \param w window with throbber to stop
 */
static void win32_window_stop_throbber(struct gui_window *w)
{
	if (w == NULL)
		return;

	w->throbbing = false;
	if (w->frame->active != w)
		return;

	nsws_window_update_forward_back(w);
	if (w->mainmenu != NULL) {
		EnableMenuItem(w->mainmenu, IDM_NAV_STOP, MF_GRAYED);
		EnableMenuItem(w->mainmenu, IDM_NAV_RELOAD, MF_ENABLED);
	}

	if (w->rclick != NULL) {
		EnableMenuItem(w->rclick, IDM_NAV_STOP, MF_GRAYED);
		EnableMenuItem(w->rclick, IDM_NAV_RELOAD, MF_ENABLED);
	}

	if (w->toolbar != NULL) {
		SendMessage(w->toolbar, TB_SETSTATE, (WPARAM) IDM_NAV_STOP,
			    MAKELONG(TBSTATE_INDETERMINATE, 0));
		SendMessage(w->toolbar, TB_SETSTATE,
			    (WPARAM) IDM_NAV_RELOAD,
			    MAKELONG(TBSTATE_ENABLED, 0));
	}

	w->throbbing = false;
	Animate_Stop(w->throbber);
	Animate_Seek(w->throbber, 0);
}


/**
 * win32 page info change.
 *
 * \param gw window to chnage info on
 */
static void win32_window_page_info_change(struct gui_window *gw)
{
	HWND hbutton;
	browser_window_page_info_state pistate;

	if (gw->frame->active != gw) {
		return;
	}

	hbutton = GetProp(gw->toolbar, TEXT("hPGIbutton"));

	pistate = browser_window_get_page_info_state(gw->bw);

	SendMessage(hbutton, BM_SETIMAGE, IMAGE_BITMAP,
		     (LPARAM)gw->hPageInfo[pistate]);
}


/**
 * process miscellaneous window events
 *
 * \param gw The window receiving the event.
 * \param event The event code.
 * \return NSERROR_OK when processed ok
 */
static nserror
win32_window_event(struct gui_window *gw, enum gui_window_event event)
{
	switch (event) {
	case GW_EVENT_UPDATE_EXTENT:
		win32_window_update_extent(gw);
		break;

	case GW_EVENT_REMOVE_CARET:
		win32_window_remove_caret(gw);
		break;

	case GW_EVENT_START_THROBBER:
		win32_window_start_throbber(gw);
		break;

	case GW_EVENT_STOP_THROBBER:
		win32_window_stop_throbber(gw);
		break;

	case GW_EVENT_PAGE_INFO_CHANGE:
		win32_window_page_info_change(gw);
		break;

	case GW_EVENT_NEW_CONTENT:
		/* a new page: the old one's fullscreen ends with it */
		nsws_page_fullscreen_leave(gw, false);
		break;

	default:
		break;
	}
	return NSERROR_OK;
}

/**
 * win32 frontend browser window handling operation table
 */
static struct gui_window_table window_table = {
	/* .create = */ win32_window_create,
	/* .destroy = */ win32_window_destroy,
	/* .invalidate = */ win32_window_invalidate_area,
	/* .get_scroll = */ win32_window_get_scroll,
	/* .set_scroll = */ win32_window_set_scroll,
	/* .get_dimensions = */ win32_window_get_dimensions,
	/* .event = */ win32_window_event,
	/* .set_title = */ win32_window_set_title,
	/* .set_url = */ win32_window_set_url,
	/* .set_icon = */ 0,
	/* .set_status = */ win32_window_set_status,
	/* .set_pointer = */ win32_window_set_pointer,
	/* .place_caret = */ win32_window_place_caret,
};

struct gui_window_table *win32_window_table = &window_table;


/* exported interface documented in windows/window.h */
nserror nsws_window_new_tab(struct gui_window *gw, struct nsurl *url,
			    bool foreground)
{
	enum browser_window_create_flags flags = BW_CREATE_HISTORY |
		BW_CREATE_TAB;
	nsurl *home = NULL;
	nserror ret;

	if (foreground) {
		flags |= BW_CREATE_FOREGROUND;
	}
	if (url == NULL) {
		const char *addr = nsoption_charp(homepage_url);

		ret = nsurl_create((addr != NULL) ? addr : NETSURF_HOMEPAGE,
				   &home);
		if (ret != NSERROR_OK) {
			return ret;
		}
		url = home;
		flags |= BW_CREATE_FOCUS_LOCATION;
	}
	ret = browser_window_create(flags, url, NULL, gw->bw, NULL);
	if (home != NULL) {
		nsurl_unref(home);
	}
	return ret;
}


/* exported interface documented in windows/window.h */
bool nsws_window_accelerator(MSG *msg)
{
	struct gui_window *w;

	/* window_list is short, and this is once per message */
	for (w = window_list; w != NULL; w = w->next) {
		HWND h = msg->hwnd;

		while (h != NULL && h != w->main) {
			h = GetParent(h);
		}
		if (h != NULL) {
			return TranslateAccelerator(w->main, w->acceltable,
						    msg) != 0;
		}
	}
	return false;
}


struct gui_window *nsws_get_gui_window(HWND hwnd)
{
	struct gui_window *gw = NULL;
	HWND phwnd = hwnd;

	/* scan the window hierarchy for gui window */
	while (phwnd != NULL) {
		gw = GetProp(phwnd, TEXT("GuiWnd"));
		if (gw != NULL)
			break;
		phwnd = GetParent(phwnd);
	}

	if (gw == NULL) {
		/* try again looking for owner windows instead */
		phwnd = hwnd;
		while (phwnd != NULL) {
			gw = GetProp(phwnd, TEXT("GuiWnd"));
			if (gw != NULL)
				break;
			phwnd = GetWindow(phwnd, GW_OWNER);
		}
	}

	return gw;
}


/* exported interface documented in windows/window.h */
bool nsws_window_go(HWND hwnd, const char *urltxt)
{
	struct gui_window *gw;
	nsurl *url;
	nserror ret;

	gw = nsws_get_gui_window(hwnd);
	if (gw == NULL)
		return false;
	ret = nsurl_create(urltxt, &url);

	if (ret != NSERROR_OK) {
		win32_report_nserror(ret, 0);
	} else {
		browser_window_navigate(gw->bw,
					url,
					NULL,
					BW_NAVIGATE_HISTORY,
					NULL,
					NULL,
					NULL);
		nsurl_unref(url);
	}

	return true;
}


/* exported interface documented in windows/window.h */
nserror win32_window_set_scroll(struct gui_window *gw, const struct rect *rect)
{
	RECT r, redraw;
	SCROLLINFO si;
	nserror res;
	int height;
	int width;
	POINT p;

	if ((gw == NULL) || (gw->bw == NULL)) {
		return NSERROR_BAD_PARAMETER;
	}

	res = browser_window_get_extents(gw->bw, true, &width, &height);
	if (res != NSERROR_OK) {
		return res;
	}

	/* The resulting gui window scroll must remain within the
	 * windows bounding box.
	 */
	if (rect->x0 < 0) {
		gw->requestscrollx = -gw->scrollx;
	} else if (rect->x0 > (width - gw->width)) {
		gw->requestscrollx = (width - gw->width) - gw->scrollx;
	} else {
		gw->requestscrollx = rect->x0 - gw->scrollx;
	}
	if (rect->y0 < 0) {
		gw->requestscrolly = -gw->scrolly;
	} else if (rect->y0 > (height - gw->height)) {
		gw->requestscrolly = (height - gw->height) - gw->scrolly;
	} else {
		gw->requestscrolly = rect->y0 - gw->scrolly;
	}

	NSLOG(netsurf, DEEPDEBUG,
	      ("requestscroll x,y:%d,%d",
	      gw->requestscrollx, gw->requestscrolly));

	/* set the vertical scroll offset */
	si.cbSize = sizeof(si);
	si.fMask = SIF_ALL;
	si.nMin = 0;
	si.nMax = height - 1;
	si.nPage = gw->height;
	si.nPos = max(gw->scrolly + gw->requestscrolly, 0);
	si.nPos = min(si.nPos, height - gw->height);
	SetScrollInfo(gw->drawingarea, SB_VERT, &si, TRUE);
	NSLOG(netsurf, DEEPDEBUG,
	      ("SetScrollInfo VERT min:%d max:%d page:%d pos:%d",
	      si.nMin, si.nMax, si.nPage, si.nPos));

	/* set the horizontal scroll offset */
	si.cbSize = sizeof(si);
	si.fMask = SIF_ALL;
	si.nMin = 0;
	si.nMax = width -1;
	si.nPage = gw->width;
	si.nPos = max(gw->scrollx + gw->requestscrollx, 0);
	si.nPos = min(si.nPos, width - gw->width);
	SetScrollInfo(gw->drawingarea, SB_HORZ, &si, TRUE);
	NSLOG(netsurf, DEEPDEBUG,
	      ("SetScrollInfo HORZ min:%d max:%d page:%d pos:%d",
	      si.nMin, si.nMax, si.nPage, si.nPos));

	/* Set caret position */
	GetCaretPos(&p);
	HideCaret(gw->drawingarea);
	SetCaretPos(p.x - gw->requestscrollx, p.y - gw->requestscrolly);
	ShowCaret(gw->drawingarea);

	
	r.top = 0;
	r.bottom = gw->height + 1;
	r.left = 0;
	r.right = gw->width + 1;
	ScrollWindowEx(gw->drawingarea,
		       - gw->requestscrollx,
		       - gw->requestscrolly,
		       &r,
		       NULL,
		       NULL,
		       &redraw,
		       SW_INVALIDATE);
	/* position: sticky boxes move as the page scrolls: the copied
	 * pixels would smear them, so redraw it all */
	if (html_has_sticky(browser_window_get_content(gw->bw)))
		InvalidateRect(gw->drawingarea, NULL, FALSE);
	NSLOG(netsurf, DEEPDEBUG,
	      ("ScrollWindowEx %d, %d",
	      - gw->requestscrollx,
	      - gw->requestscrolly));

	gw->scrolly += gw->requestscrolly;
	gw->scrollx += gw->requestscrollx;
	gw->requestscrollx = 0;
	gw->requestscrolly = 0;

	return NSERROR_OK;
}


/* exported interface documented in windows/window.h */
nserror
nsws_create_main_class(HINSTANCE hinstance)
{
	nserror ret = NSERROR_OK;
	WNDCLASSA wc;

	/* main window */
	wc.style = 0;
	wc.lpfnWndProc = nsws_window_event_callback;
	wc.cbClsExtra = 0;
	wc.cbWndExtra = 0;
	wc.hInstance = hinstance;
	wc.hIcon = LoadIcon(hinstance, MAKEINTRESOURCE(IDR_NETSURF_ICON));
	wc.hCursor = NULL;
	wc.hbrBackground = (HBRUSH)(COLOR_MENU + 1);
	wc.lpszMenuName = NULL;
	wc.lpszClassName = windowclassname_main;

	if (nsws_register_class(&wc) == 0) {
		win_perror("MainWindowClass");
		ret = NSERROR_INIT_FAILED;
	}

	return ret;
}


/* exported interface documented in windows/window.h */
HWND gui_window_main_window(struct gui_window *w)
{
	if (w == NULL)
		return NULL;
	return w->main;
}
