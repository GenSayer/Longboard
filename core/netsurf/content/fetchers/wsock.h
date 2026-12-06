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
 * HTTP fetcher on Winsock 1.1 (wsock32), for the legacy-Windows port.
 */

#ifndef NETSURF_CONTENT_FETCHERS_WSOCK_H
#define NETSURF_CONTENT_FETCHERS_WSOCK_H

/**
 * Register the Winsock fetcher for the http scheme.
 *
 * \return NSERROR_OK or an error code
 */
nserror fetch_wsock_register(void);


/* ---- WebSocket (RFC 6455) client connections over the same code ---- */

struct nsurl;

/** An open (or opening) WebSocket connection */
struct wsock_ws;

/** What a WebSocket connection reports */
enum wsock_ws_event {
	WSOCK_WS_OPEN,	 /**< handshake done; data = the chosen protocol */
	WSOCK_WS_TEXT,	 /**< a text message (UTF-8) */
	WSOCK_WS_BINARY, /**< a binary message */
	WSOCK_WS_ERROR,	 /**< the connection failed; WSOCK_WS_CLOSE follows */
	WSOCK_WS_CLOSE	 /**< closed: code, data = reason, clean; the last */
};

/**
 * Callback for a connection's events. Called from the fetch poll, never
 * from inside the wsock_ws_* calls; it must not call wsock_ws_free.
 *
 * \param pw     the caller's pointer from wsock_ws_open
 * \param event  what happened
 * \param data   message bytes, protocol or close reason (not terminated)
 * \param len    their length
 * \param code   WSOCK_WS_CLOSE: the close code (1006: no close frame)
 * \param clean  WSOCK_WS_CLOSE: the closing handshake completed
 */
typedef void (*wsock_ws_cb)(void *pw, enum wsock_ws_event event,
			    const char *data, size_t len, int code, bool clean);

/**
 * Open a WebSocket connection.
 *
 * \param url        a ws: or wss: URL
 * \param protocols  requested subprotocols, comma separated, or NULL
 * \param origin     the page's origin (serialised), or NULL
 * \param cb         event callback
 * \param pw         passed to cb
 * \return the connection, or NULL (out of memory, or not ws/wss)
 */
struct wsock_ws *wsock_ws_open(struct nsurl *url, const char *protocols,
			       const char *origin, wsock_ws_cb cb, void *pw);

/**
 * Queue a message. Returns false if the connection is not open.
 */
bool wsock_ws_send(struct wsock_ws *ws, bool binary, const char *data,
		   size_t len);

/**
 * Start closing: the closing handshake if open, else give up connecting
 * (WSOCK_WS_ERROR and WSOCK_WS_CLOSE follow). code 0 sends no code.
 */
void wsock_ws_close(struct wsock_ws *ws, int code, const char *reason,
		    size_t len);

/** Bytes queued but not yet sent (including frame headers). */
unsigned long wsock_ws_buffered(struct wsock_ws *ws);

/**
 * Let go of a connection: no more callbacks; it is closed (with 1001 if
 * open) and freed by the poll.
 */
void wsock_ws_free(struct wsock_ws *ws);

#endif
