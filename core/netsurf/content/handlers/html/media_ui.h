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
 * The controls of <audio controls> (legacy-Windows port).
 *
 * box_special.c makes the element a replaced box (when scripting is on,
 * as playback is script-driven), default.css gives it 300 by 32 pixels,
 * and redraw.c draws a play/pause button, a position bar, the time, a
 * volume slider and a mute button.
 * The element's state lives in html5_dom.js, which passes it here through
 * __nsMedia("ui") whenever the element fires an event; its click handler
 * uses the same layout (MEDIA_UI_* below) to play, pause and seek.
 *
 * Layout, in the content box of width w and height h: the play button is
 * the h by h square at the left, and the mute button the one at the right
 * if w is at least 5h; if w is at least MEDIA_UI_VOLMIN h, the volume
 * slider runs from w - 3h to MEDIA_UI_GAP before the mute button; the
 * time takes the 3h before those; the bar runs between the play button
 * and the time, MEDIA_UI_GAP from each, if that leaves at least
 * MEDIA_UI_MINBAR.
 */

#ifndef NETSURF_HTML_MEDIA_UI_H
#define NETSURF_HTML_MEDIA_UI_H

#define MEDIA_UI_GAP 4
#define MEDIA_UI_MINBAR 20
#define MEDIA_UI_VOLMIN 8

/*
 * <video> (legacy-Windows port) is a replaced box too, whenever scripting
 * is on: redraw.c draws the current frame scaled to fit (object-fit:
 * contain), and with controls the same controls as <audio controls> in a
 * strip MEDIA_UI_VIDEO_BAR pixels high along the bottom (the whole box if
 * it is lower than twice that).  Its size, without width and height
 * attributes, is the video's own once it is known (css/hints.c), else
 * 300 by 150.
 */
#define MEDIA_UI_VIDEO_BAR 32

struct dom_node;
struct bitmap;

/**
 * Records an element's state for its controls (the caller asks for the
 * redraw: qjs_media_impl.h).  \a cur and \a dur are in seconds (\a dur
 * not above 0, or NaN, if unknown); \a muted: muted, or volume 0; \a vol
 * the volume, 0 to 1.
 */
void html_media_ui_set(struct dom_node *node, bool playing, double cur,
		double dur, bool error, bool muted, double vol);

/**
 * A <video>'s own size (\a w by \a h as shown, 0 if not known) and its
 * current frame (owned by the caller, qjs_media_impl.h, which keeps it
 * until it calls this again or html_media_video_forget).
 * \return true if the size is new, so the caller has the box rebuilt
 */
bool html_media_video_set(struct dom_node *node, int w, int h,
		struct bitmap *frame);

/** forgets the video of \a node (its frame is being freed) */
void html_media_video_forget(struct dom_node *node);

/** a <video>'s own size, if known */
bool html_media_video_size(const struct dom_node *node, int *w, int *h);

#endif
