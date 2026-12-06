/*
 * Copyright 2011 Vincent Sanders <vince@simtec.co.uk>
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

#ifndef NETSURF_WINDOWS_WINDOW_H_
#define NETSURF_WINDOWS_WINDOW_H_

/** The window operation function table for win32 */
extern struct gui_window_table *win32_window_table;

#include "netsurf/mouse.h"

struct browser_mouse {
       struct gui_window *gui;

       double pressed_x;
       double pressed_y;
       bool waiting;
       browser_mouse_state state;
};

/**
 * A top level window, which holds one or more tabs.
 *
 * Each tab is a gui_window with its own browser window, drawing area, size
 * and scroll position.  What they share belongs to the frame, though each
 * gui_window keeps a copy of the shared handles for the code that uses them.
 */
struct nsws_frame {
	struct gui_window *active; /**< the tab on show */
	int tabs; /**< number of tabs */
	HWND tabctrl; /**< tab strip, or NULL where comctl32 has none */
	HWND newtab; /**< the + button at the end of the strip */
	bool closing; /**< the top level window is being destroyed */
};

struct gui_window {
	/* The front's private data connected to a browser window */
	struct browser_window *bw; /**< the browser_window */
	struct nsws_frame *frame; /**< the top level window it is a tab of */
	char *title; /**< page title, kept for when the tab is shown */

	HWND main; /**< handle to the actual window */
	HWND toolbar; /**< toolbar handle */
	HWND urlbar; /**< url bar handle */
	HWND throbber; /** throbber handle */
	HWND drawingarea; /**< drawing area handle */
	HWND statusbar; /**< status bar handle */
	HWND vscroll; /**< vertical scrollbar handle */
	HWND hscroll; /**< horizontal scrollbar handle */

	HMENU mainmenu; /**< the main menu */
	HMENU rclick; /**< the right-click menu */
	struct nsws_localhistory *localhistory;	/**< handle to local history window */
	int width; /**< width of window */
	int height; /**< height of drawing area */

	int toolbuttonc; /**< number of toolbar buttons */
	int toolbuttonsize; /**< width, height of buttons */
	bool throbbing; /**< whether currently throbbing */

	struct browser_mouse *mouse; /**< mouse state */

	HACCEL acceltable; /**< accelerators */

	HBITMAP hPageInfo[8]; /**< page info handles */

	int scrollx; /**< current scroll location */
	int scrolly; /**< current scroll location */

	RECT *fullscreen; /**< memorize non-fullscreen area */
	RECT redraw; /**< Area needing redraw. */
	int requestscrollx, requestscrolly; /**< scolling requested. */
	struct gui_window *next, *prev; /**< global linked list */
	bool pagefull; /**< the page asked for fullscreen: only it shows */
	bool pagefull_owns; /**< and it made the window fill the screen */
};

struct rect;

/** Leave a page's fullscreen (the Fullscreen API); tell_page lets the
 * page hear of it (ns_fullscreen_exited) */
void nsws_page_fullscreen_leave(struct gui_window *gw, bool tell_page);

/** Give the Fullscreen API its front end (javascript/fullscreen.h) */
void nsws_fullscreen_init(void);

/**
 * Obtain gui window structure from window handle.
 *
 * \param hwnd The window handle.
 * \return The gui window associated with the window handle.
 */
struct gui_window *nsws_get_gui_window(HWND hwnd);

/**
 * Run a window's keyboard shortcuts on a message.
 *
 * \param msg The message, from the message loop.
 * \return true if it was a shortcut, and must not be dispatched.
 */
bool nsws_window_accelerator(MSG *msg);

/**
 * Open a new tab in a window, or a new window where there are no tabs.
 *
 * \param gw The tab to open it beside.
 * \param url The page to show, or NULL for the home page.
 * \param foreground Show the new tab now.
 */
nserror nsws_window_new_tab(struct gui_window *gw, struct nsurl *url,
			    bool foreground);

/**
 * Cause a browser window to navigate to a url
 *
 * \param hwnd The win32 handle to the browser window or one of its decendants.
 * \param urltxt The URL to navigate to.
 */
bool nsws_window_go(HWND hwnd, const char *urltxt);

/**
 * Set the scroll position of a win32 browser window.
 *
 * Scrolls the viewport to ensure the specified rectangle of the
 *   content is shown. The win32 implementation scrolls the contents so
 *   the specified point in the content is at the top of the viewport.
 *
 * \param gw The win32 gui window to scroll.
 * \param rect The rectangle to ensure is shown.
 * \return NSERROR_OK on success or apropriate error code.
 */
nserror win32_window_set_scroll(struct gui_window *gw, const struct rect *rect);

/**
 * Create the main browser window class.
 *
 * \param hinstance The application instance
 * \return NSERROR_OK on success or NSERROR_INIT_FAILED if the class
 *         creation failed.
 */
nserror nsws_create_main_class(HINSTANCE hinstance);

/**
 * Get the main win32 window handle from a gui window
 */
HWND gui_window_main_window(struct gui_window *gw);

/**
 * Get the localhistory win32 window handle from a gui window
 */
struct nsws_localhistory *gui_window_localhistory(struct gui_window *);


#endif /* _NETSURF_WINDOWS_WINDOW_H_ */
