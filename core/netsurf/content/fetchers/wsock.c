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
 *
 * It stands in for the curl fetcher, which isn't viable on Windows 95
 * and NT 3.51 with Visual C++ 4.x, and reports to the fetch machinery
 * exactly as curl.c does (headers, data, then one terminal message).
 *
 * Every call is one that Windows 95 and NT 3.51 have:
 *  - names are resolved with gethostbyname() on a short-lived thread, so
 *    a slow lookup doesn't stop the user interface (Winsock 1.1 has no
 *    getaddrinfo, and WSAAsyncGetHostByName would need a window);
 *  - sockets are non-blocking; a connect is finished when select(), with
 *    a zero timeout, says writable and SO_ERROR is 0;
 *  - all progress is made from the core's poll, every 10 ms while
 *    fetches are active.
 *
 * Requests are HTTP/1.1, and connections are kept alive: one whose
 * response was read exactly to its end waits in a small pool (16, at
 * most 6 per host, 30 s) for the next request to the same host and
 * port. A reused connection that turns out to have been closed while it
 * waited is retried once on a fresh one; POSTs never reuse. Responses may be
 * chunked, and gzip or deflate encoded (decoded with zlib). Cookies,
 * Basic authentication, the HTTP proxy options and both kinds of POST are
 * supported.
 *
 * https runs over tls/win32's nstls: TLS 1.3 (macTLS) with a fallback
 * to TLS 1.2 (BearSSL) on a new connection for servers that don't speak
 * 1.3, certificates checked against the baked-in Mozilla roots (and the
 * ca_bundle option's file, if set). Through a proxy it is tunnelled with
 * CONNECT. Connections with their TLS sessions are kept alive as above.
 */

#ifdef WITH_WSOCK

/* winsock2.h before windows.h: see frontends/win32legacy/compat.h. Only
 * Winsock 1.1 calls are made, so wsock32 links. */
#include <winsock2.h>
#include <windows.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdbool.h>
#include <zlib.h>
#include <brotli/decode.h> /* Google brotli decoder (brotli/c), MIT */

#include <libwapcaplet/libwapcaplet.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "utils/nsurl.h"
#include "utils/nsoption.h"
#include "utils/corestrings.h"
#include "utils/ring.h"
#include "utils/useragent.h"
#include "utils/utils.h"
#include "content/fetch.h"
#include "content/fetchers.h"
#include "content/urldb.h"
#include "netsurf/ssl_certs.h"
#include "content/fetchers/wsock.h"

#include "nstls.h" /* tls/win32: TLS 1.3 (macTLS) and 1.2 (BearSSL) */
#include "bearssl_hash.h" /* SHA-1 for the WebSocket handshake */
#include "netsurf/misc.h"
#include "desktop/gui_internal.h"
#ifdef WITH_AVIF
#include "image/avif.h"
#endif
#ifdef WITH_JPEGXL
#include "image/jpegxl.h"
#endif
#ifdef WITH_WEBP
#include "image/webp.h"
#endif
#include "bearssl_x509.h" /* BR_ERR_X509_*, nstls_cert_verdict's codes */

/** connect timeout, milliseconds */
#define WSF_CONNECT_TIMEOUT 30000
/** time without any progress before a fetch times out, milliseconds */
#define WSF_IDLE_TIMEOUT 60000
/** most bytes of response headers accepted */
#define WSF_MAX_HEADERS 65536
/** receive buffer size */
#define WSF_RECV_SIZE 32768
/** most receive buffers read for one fetch in one poll */
#define WSF_RECV_PER_POLL 4
/** decompression output buffer size */
#define WSF_INFLATE_SIZE 16384
/** names kept in the DNS cache, and for how long (milliseconds) */
#define WSF_DNS_CACHE 32
#define WSF_DNS_TTL 300000
/** longest host name */
#define WSF_HOST_MAX 256
/** idle keep-alive connections kept: in all, per host, and for how long
 * (milliseconds; servers commonly close theirs after 5 to 60 s) */
#define WSF_POOL 16
#define WSF_POOL_PER_HOST 6
#define WSF_POOL_IDLE 30000

/** The progress of a fetch */
enum wsf_state {
	WSF_QUEUED,	/**< set up, not yet started by the core */
	WSF_START,	/**< started: resolve the name next */
	WSF_RESOLVE,	/**< waiting for the resolver thread */
	WSF_CONNECT,	/**< non-blocking connect in progress */
	WSF_TUNNEL,	/**< https via a proxy: CONNECT sent, awaiting 200 */
	WSF_TLS,	/**< https: TLS handshake in progress */
	WSF_SEND,	/**< sending the request */
	WSF_HEADERS,	/**< reading the status line and headers */
	WSF_BODY,	/**< reading the body */
	WSF_WS,		/**< a WebSocket connection, open */
	WSF_DONE	/**< terminal message sent (or none due); clean up */
};

/** How the end of the body is found */
enum wsf_framing {
	WSF_BODY_NONE,		/**< no body (204, 304) */
	WSF_BODY_LENGTH,	/**< Content-Length bytes */
	WSF_BODY_CHUNKED,	/**< Transfer-Encoding: chunked */
	WSF_BODY_CLOSE		/**< until the server closes */
};

/** Where the chunked decoder is */
enum wsf_chunk {
	WSF_CHUNK_SIZE,		/**< reading a chunk-size line */
	WSF_CHUNK_DATA,		/**< reading chunk data */
	WSF_CHUNK_DATA_END,	/**< reading the CRLF after the data */
	WSF_CHUNK_TRAILER,	/**< reading trailer lines */
	WSF_CHUNK_END		/**< finished */
};

/**
 * A name lookup, shared with its thread. Allocated from the process heap
 * (not the C library), as the thread uses no C library calls; freed by
 * whichever of the thread and the fetch lets go of it last.
 */
struct wsf_resolve {
	LONG refs;
	LONG done;		/**< 0 pending, 1 resolved, -1 failed */
	unsigned long addr;	/**< IPv4 address, network byte order */
	char host[WSF_HOST_MAX];
};

/** A growable byte buffer */
struct wsf_buf {
	char *data;
	size_t len;
	size_t size;
	bool failed;	/**< an allocation failed; contents incomplete */
};

/** Context for one fetch */
struct wsock_fetch {
	struct wsock_fetch *r_next, *r_prev;

	struct fetch *fetchh;	/**< the core's handle for this fetch */
	bool aborted;		/**< the core aborted it */
	bool locked;		/**< inside a callback for it */

	enum wsf_state state;
	DWORD since;		/**< tick of the last progress */

	nsurl *url;
	bool only_2xx;
	bool is_post;
	struct wsf_buf extra_headers;	/**< caller's headers, CRLF ended */
	struct wsf_buf post_body;	/**< request body, if POST */
	char *post_type;		/**< its Content-Type header line */
	bool caller_type;		/**< caller gave its own Content-Type */
	/** method other than GET/POST, from the X-NetSurf-Method
	 * pseudo-header (scripts' XMLHttpRequest/fetch), or empty */
	char method[12];

	char conn_host[WSF_HOST_MAX];	/**< server or proxy name */
	unsigned short conn_port;
	bool via_proxy;
	struct wsf_resolve *resolve;
	unsigned long addr;		/**< address being connected to */
	SOCKET sock;

	struct wsf_buf request;
	size_t request_sent;

	struct wsf_buf headers;		/**< response header bytes */
	long http_code;
	char *location;
	char *realm;

	enum wsf_framing framing;
	unsigned long remaining;	/**< LENGTH: body; CHUNKED: chunk */
	enum wsf_chunk chunk;
	char chunk_line[128];
	size_t chunk_line_len;

	int encoding;		/**< 0 identity, 1 gzip, 2 deflate, 3 br */
	BrotliDecoderState *br;	/**< encoding 3: the brotli decoder */
	bool zs_active;
	bool zs_raw;		/**< retried deflate as raw */
	bool zs_end;		/**< the compressed stream has ended */
	z_stream zs;

	bool keep_alive;	/**< the server lets the connection persist */
	bool reusable;		/**< response read exactly to its end */
	bool reused;		/**< the socket came from the idle pool */
	bool retried;		/**< already retried on a fresh connection */

	bool https;
	char origin_host[WSF_HOST_MAX];	/**< the URL's host (TLS name) */
	unsigned short origin_port;
	nstls *tls;			/**< the TLS session, once started */
	bool tls_no13;			/**< TLS 1.2 only (downgrade, retry) */
	struct wsf_buf tunnel;		/**< proxy CONNECT request/response */
	size_t tunnel_sent;
	bool tunnel_up;
	bool cert_permit;		/**< the user accepted this site's cert */
	bool certs_sent;		/**< FETCH_CERTS sent */

	/* WebSocket connections (wsock_ws_open): not core fetches; f->url
	 * is the http(s) form of the ws(s) URL */
	bool is_ws;
	wsock_ws_cb ws_cb;		/**< NULL once let go of */
	void *ws_pw;
	char ws_key[32];		/**< Sec-WebSocket-Key sent */
	char *ws_protocols;		/**< requested subprotocols, or NULL */
	char *ws_origin;		/**< Origin header value, or NULL */
	struct wsf_buf ws_out;		/**< frames to send */
	size_t ws_out_sent;
	struct wsf_buf ws_in;		/**< received, not yet parsed */
	struct wsf_buf ws_msg;		/**< fragments of the message */
	int ws_msg_op;			/**< its opcode (1 text, 2 binary) */
	bool ws_close_sent;
	bool ws_close_rcvd;
	int ws_close_code;		/**< from the server's close frame */
	char ws_close_reason[128];
	size_t ws_close_reason_len;
	DWORD ws_close_at;		/**< tick our close frame was queued */
	bool ws_ended;			/**< WSOCK_WS_CLOSE reported */
};

static struct wsock_fetch *wsf_ring = NULL;
static int wsf_init_count = 0;
static char wsf_recv_buf[WSF_RECV_SIZE];
static unsigned char wsf_inflate_buf[WSF_INFLATE_SIZE];

static struct {
	char host[WSF_HOST_MAX];
	unsigned long addr;
	DWORD when;
} wsf_dns[WSF_DNS_CACHE];

/** Idle keep-alive connections, by the host and port connected to
 * (the server's, or the proxy's) and, for https, the TLS session and the
 * origin it is for */
static struct {
	bool used;
	SOCKET sock;
	nstls *tls;
	char host[WSF_HOST_MAX];
	unsigned short port;
	char origin[WSF_HOST_MAX];
	unsigned short origin_port;
	DWORD since;		/**< tick it went idle */
} wsf_pool[WSF_POOL];


/* ---- buffers ---------------------------------------------------------- */

static void wsf_buf_add(struct wsf_buf *b, const char *data, size_t len)
{
	char *n;
	size_t size;

	if (b->failed) {
		return;
	}
	if (b->len + len + 1 > b->size) {
		size = (b->size == 0) ? 512 : b->size;
		while (size < b->len + len + 1) {
			size *= 2;
		}
		n = realloc(b->data, size);
		if (n == NULL) {
			b->failed = true;
			return;
		}
		b->data = n;
		b->size = size;
	}
	memcpy(b->data + b->len, data, len);
	b->len += len;
	b->data[b->len] = '\0';
}

static void wsf_buf_str(struct wsf_buf *b, const char *s)
{
	wsf_buf_add(b, s, strlen(s));
}

/** Append "name: value\r\n" */
static void wsf_buf_header(struct wsf_buf *b, const char *name,
			   const char *value)
{
	wsf_buf_str(b, name);
	wsf_buf_add(b, ": ", 2);
	wsf_buf_str(b, value);
	wsf_buf_add(b, "\r\n", 2);
}

static void wsf_buf_free(struct wsf_buf *b)
{
	free(b->data);
	b->data = NULL;
	b->len = 0;
	b->size = 0;
	b->failed = false;
}

/** Base64 of len bytes, appended */
static void wsf_buf_base64(struct wsf_buf *b, const char *s, size_t len)
{
	static const char tbl[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
		"0123456789+/";
	const unsigned char *p = (const unsigned char *)s;
	char out[4];
	unsigned long v;
	size_t i;

	for (i = 0; i + 2 < len; i += 3) {
		v = ((unsigned long)p[i] << 16) |
			((unsigned long)p[i + 1] << 8) | p[i + 2];
		out[0] = tbl[(v >> 18) & 63];
		out[1] = tbl[(v >> 12) & 63];
		out[2] = tbl[(v >> 6) & 63];
		out[3] = tbl[v & 63];
		wsf_buf_add(b, out, 4);
	}
	if (len - i == 1) {
		v = (unsigned long)p[i] << 16;
		out[0] = tbl[(v >> 18) & 63];
		out[1] = tbl[(v >> 12) & 63];
		out[2] = '=';
		out[3] = '=';
		wsf_buf_add(b, out, 4);
	} else if (len - i == 2) {
		v = ((unsigned long)p[i] << 16) |
			((unsigned long)p[i + 1] << 8);
		out[0] = tbl[(v >> 18) & 63];
		out[1] = tbl[(v >> 12) & 63];
		out[2] = tbl[(v >> 6) & 63];
		out[3] = '=';
		wsf_buf_add(b, out, 4);
	}
}


/* ---- name resolution -------------------------------------------------- */

static bool wsf_dns_lookup(const char *host, unsigned long *addr)
{
	int i;

	for (i = 0; i < WSF_DNS_CACHE; i++) {
		if (wsf_dns[i].host[0] != '\0' &&
		    strcasecmp(wsf_dns[i].host, host) == 0) {
			if (GetTickCount() - wsf_dns[i].when > WSF_DNS_TTL) {
				wsf_dns[i].host[0] = '\0';
				return false;
			}
			*addr = wsf_dns[i].addr;
			return true;
		}
	}
	return false;
}

static void wsf_dns_store(const char *host, unsigned long addr)
{
	int i;
	int slot = 0;
	DWORD now = GetTickCount();

	for (i = 0; i < WSF_DNS_CACHE; i++) {
		if (wsf_dns[i].host[0] == '\0' ||
		    strcasecmp(wsf_dns[i].host, host) == 0) {
			slot = i;
			break;
		}
		/* else replace the oldest */
		if (now - wsf_dns[i].when > now - wsf_dns[slot].when) {
			slot = i;
		}
	}
	strncpy(wsf_dns[slot].host, host, WSF_HOST_MAX - 1);
	wsf_dns[slot].host[WSF_HOST_MAX - 1] = '\0';
	wsf_dns[slot].addr = addr;
	wsf_dns[slot].when = now;
}

static void wsf_resolve_release(struct wsf_resolve *r)
{
	if (InterlockedDecrement(&r->refs) == 0) {
		HeapFree(GetProcessHeap(), 0, r);
	}
}

/** The resolver thread: gethostbyname() blocks, so it runs here. */
static DWORD WINAPI wsf_resolve_thread(LPVOID param)
{
	struct wsf_resolve *r = param;
	struct hostent *he;
	LONG result = -1;

	he = gethostbyname(r->host);
	if (he != NULL && he->h_addrtype == AF_INET && he->h_length == 4 &&
	    he->h_addr_list != NULL && he->h_addr_list[0] != NULL) {
		memcpy(&r->addr, he->h_addr_list[0], 4);
		result = 1;
	}
	/* the address is written before done, and the interlocked
	 * exchange orders the two on every CPU */
	InterlockedExchange(&r->done, result);
	wsf_resolve_release(r);
	return 0;
}


/* ---- callbacks ---------------------------------------------------------- */

static void wsf_ws_end(struct wsock_fetch *f, bool failed, int code,
		       bool clean);
static bool wsf_ws_headers(struct wsock_fetch *f, char *block);
static bool wsf_ws_bytes(struct wsock_fetch *f, const char *data,
			 size_t len);
static void wsf_ws_step(struct wsock_fetch *f);

/** Send a message to the core; returns true if the fetch was aborted. */
static bool wsf_send(struct wsock_fetch *f, const fetch_msg *msg)
{
	if (f->is_ws) {
		/* a WebSocket has no core fetch: errors fail it, and the
		 * rest (certificate chain, ...) is of no interest */
		if (msg->type == FETCH_ERROR || msg->type == FETCH_TIMEDOUT ||
		    msg->type == FETCH_CERT_ERR || msg->type == FETCH_AUTH ||
		    msg->type == FETCH_REDIRECT ||
		    msg->type == FETCH_NOTMODIFIED) {
			f->state = WSF_DONE;
			wsf_ws_end(f, true, 1006, false);
		}
		return false;
	}
	f->locked = true;
	fetch_send_callback(msg, f->fetchh);
	f->locked = false;
	return f->aborted;
}

/** Fail the fetch with a message (or time it out). */
static void wsf_fail(struct wsock_fetch *f, fetch_msg_type type,
		     const char *error)
{
	fetch_msg msg;

	NSLOG(fetch, INFO, ("%s: %s", nsurl_access(f->url), error));
	msg.type = type;
	msg.data.error = error;
	f->state = WSF_DONE;
	wsf_send(f, &msg);
}

static void wsf_finish(struct wsock_fetch *f)
{
	fetch_msg msg;

	msg.type = FETCH_FINISHED;
	f->state = WSF_DONE;
	wsf_send(f, &msg);
}


/* ---- keep-alive pool ------------------------------------------------------ */

/**
 * Whether an idle connection still looks usable: nothing should arrive on
 * it while it waits, so readable means the server closed it (or sent
 * something unasked for) and it can't be used.
 */
static bool wsf_pool_alive(SOCKET s)
{
	fd_set readable;
	struct timeval tv;

	FD_ZERO(&readable);
	FD_SET(s, &readable);
	tv.tv_sec = 0;
	tv.tv_usec = 0;
	return (select(0, &readable, NULL, NULL, &tv) == 0);
}

static void wsf_pool_drop(int i)
{
	closesocket(wsf_pool[i].sock);
	if (wsf_pool[i].tls != NULL) {
		nstls_free(wsf_pool[i].tls);
		wsf_pool[i].tls = NULL;
	}
	wsf_pool[i].used = false;
}

/** Whether pool entry i is a connection f could use. */
static bool wsf_pool_match(int i, const struct wsock_fetch *f)
{
	if (!wsf_pool[i].used || wsf_pool[i].port != f->conn_port ||
	    strcasecmp(wsf_pool[i].host, f->conn_host) != 0) {
		return false;
	}
	if (f->https) {
		/* a TLS session to this very origin (through this proxy) */
		/* (one let through on the user's say-so only while that
		 * still stands) */
		return wsf_pool[i].tls != NULL &&
			(!nstls_trusted_anyway(wsf_pool[i].tls) ||
			 f->cert_permit) &&
			wsf_pool[i].origin_port == f->origin_port &&
			strcasecmp(wsf_pool[i].origin, f->origin_host) == 0;
	}
	return wsf_pool[i].tls == NULL;
}

/** Close idle connections that have waited too long. */
static void wsf_pool_expire(void)
{
	int i;
	DWORD now = GetTickCount();

	for (i = 0; i < WSF_POOL; i++) {
		if (wsf_pool[i].used &&
		    now - wsf_pool[i].since > WSF_POOL_IDLE) {
			wsf_pool_drop(i);
		}
	}
}

/** Give f an idle connection (and TLS session) it can use, if any. */
static bool wsf_pool_take(struct wsock_fetch *f)
{
	int i;
	int best = -1;

	wsf_pool_expire();
	for (;;) {
		best = -1;
		for (i = 0; i < WSF_POOL; i++) {
			/* the most recently idle one is likeliest to live */
			if (wsf_pool_match(i, f) &&
			    (best < 0 ||
			     wsf_pool[i].since - wsf_pool[best].since <
			     0x80000000UL)) {
				best = i;
			}
		}
		if (best < 0) {
			return false;
		}
		if (wsf_pool_alive(wsf_pool[best].sock)) {
			f->sock = wsf_pool[best].sock;
			f->tls = wsf_pool[best].tls;
			wsf_pool[best].tls = NULL;
			wsf_pool[best].used = false;
			return true;
		}
		wsf_pool_drop(best);
	}
}

/** Keep f's connection (and TLS session) for reuse, or close it if
 * there's no room; either way f no longer has them. */
static void wsf_pool_put(struct wsock_fetch *f)
{
	int i;
	int slot = -1;
	int oldest = -1;
	int oldest_host = -1;
	int per_host = 0;
	DWORD now = GetTickCount();
	const char *host = f->conn_host;
	unsigned short port = f->conn_port;

	for (i = 0; i < WSF_POOL; i++) {
		if (!wsf_pool[i].used) {
			if (slot < 0) {
				slot = i;
			}
			continue;
		}
		if (oldest < 0 || now - wsf_pool[i].since >
		    now - wsf_pool[oldest].since) {
			oldest = i;
		}
		if (wsf_pool[i].port == port &&
		    strcasecmp(wsf_pool[i].host, host) == 0) {
			per_host++;
			if (oldest_host < 0 || now - wsf_pool[i].since >
			    now - wsf_pool[oldest_host].since) {
				oldest_host = i;
			}
		}
	}
	if (per_host >= WSF_POOL_PER_HOST) {
		wsf_pool_drop(oldest_host);
		slot = oldest_host;
	} else if (slot < 0) {
		wsf_pool_drop(oldest);
		slot = oldest;
	}
	wsf_pool[slot].used = true;
	wsf_pool[slot].sock = f->sock;
	wsf_pool[slot].tls = f->tls;
	strncpy(wsf_pool[slot].host, host, WSF_HOST_MAX - 1);
	wsf_pool[slot].host[WSF_HOST_MAX - 1] = '\0';
	wsf_pool[slot].port = port;
	strcpy(wsf_pool[slot].origin, f->origin_host);
	wsf_pool[slot].origin_port = f->origin_port;
	wsf_pool[slot].since = now;
	f->sock = INVALID_SOCKET;
	f->tls = NULL;
}

/** Close every idle connection. */
static void wsf_pool_flush(void)
{
	int i;

	for (i = 0; i < WSF_POOL; i++) {
		if (wsf_pool[i].used) {
			wsf_pool_drop(i);
		}
	}
}


/* ---- request ----------------------------------------------------------- */

/** Whether host is in the comma-separated no-proxy list. */
static bool wsf_no_proxy(const char *host)
{
	const char *list = nsoption_charp(http_proxy_noproxy);
	const char *p;
	const char *end;
	size_t hl = strlen(host);
	size_t el;

	if (list == NULL) {
		return false;
	}
	for (p = list; *p != '\0'; p = (*end == '\0') ? end : end + 1) {
		while (*p == ' ' || *p == ',') {
			p++;
		}
		end = p;
		while (*end != '\0' && *end != ',' && *end != ' ') {
			end++;
		}
		el = end - p;
		if (el == 0) {
			continue;
		}
		if (el == 1 && *p == '*') {
			return true;
		}
		if (*p == '.') {
			p++;
			el--;
		}
		if (el == hl && strncasecmp(host, p, el) == 0) {
			return true;
		}
		if (hl > el && host[hl - el - 1] == '.' &&
		    strncasecmp(host + hl - el, p, el) == 0) {
			return true;
		}
	}
	return false;
}

/** Build the request and pick what to connect to. */
/** whether CRLF-ended header lines include one called name */
static bool wsf_has_header(const struct wsf_buf *h, const char *name)
{
	size_t nl = strlen(name);
	size_t i = 0;

	while (h->data != NULL && i + nl < h->len) {
		if (strncasecmp(h->data + i, name, nl) == 0 &&
		    h->data[i + nl] == ':') {
			return true;
		}
		while (i < h->len && h->data[i] != '\n') {
			i++;
		}
		i++;
	}
	return false;
}

/**
 * Accept header for a URL, after MacSurf (macos9_accept_for_path): image
 * types for a path ending in an image extension, else HTML first. "*\/*"
 * alone made some servers send their least preferred representation.
 */
static const char *wsf_accept_for(nsurl *url)
{
	static const char *const exts[] = {
		".avif", ".jxl", ".webp", ".png", ".jpg", ".jpeg", ".gif",
		".bmp", ".ico", ".svg", ".tif", ".tiff"
	};
	lwc_string *path = nsurl_get_component(url, NSURL_PATH);
	const char *accept = "text/html,application/xhtml+xml,*/*;q=0.8";
	size_t i;

	if (path != NULL) {
		const char *p = lwc_string_data(path);
		size_t n = lwc_string_length(path);
		for (i = 0; i < sizeof exts / sizeof exts[0]; i++) {
			size_t el = strlen(exts[i]);
			if (n >= el && strncasecmp(p + n - el, exts[i], el) == 0) {
				/* the DLL formats only when their DLL
				 * is there (image/avif.c and others) */
				static char image_accept[96];
				image_accept[0] = '\0';
#ifdef WITH_AVIF
				if (nsavif_available())
					strcat(image_accept, "image/avif,");
#endif
#ifdef WITH_JPEGXL
				if (nsjpegxl_available())
					strcat(image_accept, "image/jxl,");
#endif
#ifdef WITH_WEBP
				if (nswebp_available())
					strcat(image_accept, "image/webp,");
#endif
				strcat(image_accept, "image/png,image/jpeg,"
					"image/gif,*/*;q=0.8");
				accept = image_accept;
				break;
			}
		}
		lwc_string_unref(path);
	}
	return accept;
}

static bool wsf_build_request(struct wsock_fetch *f)
{
	struct wsf_buf *b = &f->request;
	lwc_string *host;
	lwc_string *port;
	char *s;
	size_t len;
	char *cookie;
	const char *auth;
	const char *proxy;
	char num[32];

	host = nsurl_get_component(f->url, NSURL_HOST);
	if (host == NULL) {
		return false;
	}
	strncpy(f->conn_host, lwc_string_data(host), WSF_HOST_MAX - 1);
	f->conn_host[WSF_HOST_MAX - 1] = '\0';
	lwc_string_unref(host);

	f->conn_port = f->https ? 443 : 80;
	port = nsurl_get_component(f->url, NSURL_PORT);
	if (port != NULL) {
		f->conn_port = (unsigned short)atoi(lwc_string_data(port));
		lwc_string_unref(port);
	}
	/* the origin (TLS server name), before a proxy takes conn_host */
	strcpy(f->origin_host, f->conn_host);
	f->origin_port = f->conn_port;
	if (f->https) {
		f->cert_permit = urldb_get_cert_permissions(f->url);
	}

	proxy = nsoption_charp(http_proxy_host);
	f->via_proxy = (nsoption_bool(http_proxy) && proxy != NULL &&
			proxy[0] != '\0' && !wsf_no_proxy(f->conn_host));

	/* request line: the whole URL to a proxy, except inside an https
	 * tunnel, which reaches the origin itself */
	if (f->method[0] != '\0') {
		wsf_buf_str(b, f->method);
		wsf_buf_add(b, " ", 1);
	} else {
		wsf_buf_str(b, f->is_post ? "POST " : "GET ");
	}
	if (f->via_proxy && !f->https && !f->is_ws) {
		if (nsurl_get(f->url, NSURL_COMPLETE & ~NSURL_CREDENTIALS,
			      &s, &len) != NSERROR_OK) {
			return false;
		}
	} else {
		if (nsurl_get(f->url, NSURL_PATH | NSURL_QUERY,
			      &s, &len) != NSERROR_OK) {
			return false;
		}
	}
	if (len == 0) {
		wsf_buf_add(b, "/", 1);
	} else {
		wsf_buf_add(b, s, len);
	}
	free(s);
	wsf_buf_str(b, " HTTP/1.1\r\n");

	if (nsurl_get(f->url, NSURL_HOST | NSURL_PORT, &s, &len) !=
	    NSERROR_OK) {
		return false;
	}
	wsf_buf_header(b, "Host", s);
	free(s);

	wsf_buf_header(b, "User-Agent", user_agent_for_host(f->origin_host));
	if (f->is_ws) {
		/* RFC 6455 4.1 */
		wsf_buf_header(b, "Upgrade", "websocket");
		wsf_buf_header(b, "Connection", "Upgrade");
		wsf_buf_header(b, "Sec-WebSocket-Key", f->ws_key);
		wsf_buf_header(b, "Sec-WebSocket-Version", "13");
		if (f->ws_origin != NULL) {
			wsf_buf_header(b, "Origin", f->ws_origin);
		}
		if (f->ws_protocols != NULL) {
			wsf_buf_header(b, "Sec-WebSocket-Protocol",
				       f->ws_protocols);
		}
		wsf_buf_header(b, "Pragma", "no-cache");
		wsf_buf_header(b, "Cache-Control", "no-cache");
	} else {
		if (!wsf_has_header(&f->extra_headers, "Accept")) {
			wsf_buf_header(b, "Accept", wsf_accept_for(f->url));
		}
		/* br only over https, as browsers do (proxies and old
		 * servers mangle it over plain http) */
		wsf_buf_header(b, "Accept-Encoding", f->https ?
			       "gzip, deflate, br" : "gzip, deflate");
		/* HTTP/1.1's default, said for HTTP/1.0 servers and
		 * proxies */
		wsf_buf_header(b, "Connection", "keep-alive");
	}

	if (nsoption_charp(accept_language) != NULL &&
	    nsoption_charp(accept_language)[0] != '\0') {
		wsf_buf_str(b, "Accept-Language: ");
		wsf_buf_str(b, nsoption_charp(accept_language));
		wsf_buf_str(b, ", *;q=0.1\r\n");
	}
	if (nsoption_charp(accept_charset) != NULL &&
	    nsoption_charp(accept_charset)[0] != '\0') {
		wsf_buf_str(b, "Accept-Charset: ");
		wsf_buf_str(b, nsoption_charp(accept_charset));
		wsf_buf_str(b, ", *;q=0.1\r\n");
	}
	if (nsoption_bool(do_not_track)) {
		wsf_buf_header(b, "DNT", "1");
	}

	cookie = urldb_get_cookie(f->url, true);
	if (cookie != NULL) {
		wsf_buf_header(b, "Cookie", cookie);
		free(cookie);
	}

	auth = urldb_get_auth_details(f->url, NULL);
	if (auth != NULL) {
		wsf_buf_str(b, "Authorization: Basic ");
		wsf_buf_base64(b, auth, strlen(auth));
		wsf_buf_add(b, "\r\n", 2);
	}

	if (f->via_proxy) {
		/* the proxy's credentials go to the proxy: in the request
		 * for http, in the CONNECT that opens the tunnel for https */
		bool tunnel = f->https || f->is_ws;
		struct wsf_buf *pb = tunnel ? &f->tunnel : b;

		if (tunnel) {
			sprintf(num, ":%u", (unsigned)f->origin_port);
			wsf_buf_str(pb, "CONNECT ");
			wsf_buf_str(pb, f->origin_host);
			wsf_buf_str(pb, num);
			wsf_buf_str(pb, " HTTP/1.1\r\nHost: ");
			wsf_buf_str(pb, f->origin_host);
			wsf_buf_str(pb, num);
			wsf_buf_str(pb, "\r\n");
			wsf_buf_header(pb, "User-Agent",
					user_agent_for_host(f->origin_host));
		}
		strncpy(f->conn_host, proxy, WSF_HOST_MAX - 1);
		f->conn_host[WSF_HOST_MAX - 1] = '\0';
		f->conn_port = (unsigned short)nsoption_int(http_proxy_port);
		if (nsoption_int(http_proxy_auth) ==
		    OPTION_HTTP_PROXY_AUTH_BASIC &&
		    nsoption_charp(http_proxy_auth_user) != NULL) {
			struct wsf_buf up = { NULL, 0, 0, false };
			wsf_buf_str(&up, nsoption_charp(http_proxy_auth_user));
			wsf_buf_add(&up, ":", 1);
			if (nsoption_charp(http_proxy_auth_pass) != NULL) {
				wsf_buf_str(&up,
					nsoption_charp(http_proxy_auth_pass));
			}
			if (!up.failed) {
				wsf_buf_str(pb, "Proxy-Authorization: Basic ");
				wsf_buf_base64(pb, up.data, up.len);
				wsf_buf_add(pb, "\r\n", 2);
			}
			wsf_buf_free(&up);
		}
		if (tunnel) {
			wsf_buf_add(pb, "\r\n", 2);
			if (pb->failed) {
				return false;
			}
		}
	}

	/* the caller's (Referer, If-None-Match, ...) */
	if (f->extra_headers.len > 0) {
		wsf_buf_add(b, f->extra_headers.data, f->extra_headers.len);
	}

	if (f->is_post) {
		/* a script's own Content-Type (JSON, say) replaces ours */
		if (!f->caller_type) {
			wsf_buf_str(b, f->post_type);
		}
		sprintf(num, "%lu", (unsigned long)f->post_body.len);
		wsf_buf_header(b, "Content-Length", num);
	} else if (f->method[0] != '\0' && strcmp(f->method, "HEAD") != 0 &&
		   strcmp(f->method, "GET") != 0) {
		/* PUT, DELETE, ... with no body */
		wsf_buf_header(b, "Content-Length", "0");
	}
	wsf_buf_add(b, "\r\n", 2);
	if (f->is_post && f->post_body.len > 0) {
		wsf_buf_add(b, f->post_body.data, f->post_body.len);
	}

	return !b->failed;
}

/** Append a multipart/form-data body for the list. */
static bool wsf_build_multipart(struct wsock_fetch *f,
				const struct fetch_multipart_data *list)
{
	struct wsf_buf *b = &f->post_body;
	char boundary[64];
	char type[128];
	const struct fetch_multipart_data *part;
	const char *slash;
	FILE *fp;
	size_t n;

	sprintf(boundary, "----NetSurfFormBoundary%08lx%08lx",
		(unsigned long)GetTickCount(), (unsigned long)(size_t)f);
	sprintf(type, "Content-Type: multipart/form-data; boundary=%s\r\n",
		boundary);
	f->post_type = strdup(type);
	if (f->post_type == NULL) {
		return false;
	}

	for (part = list; part != NULL; part = part->next) {
		wsf_buf_add(b, "--", 2);
		wsf_buf_str(b, boundary);
		wsf_buf_str(b, "\r\nContent-Disposition: form-data; name=\"");
		wsf_buf_str(b, part->name);
		wsf_buf_add(b, "\"", 1);
		if (part->file) {
			/* value is the file's name as shown; rawfile is
			 * where it is */
			slash = strrchr(part->value, '\\');
			if (slash == NULL) {
				slash = strrchr(part->value, '/');
			}
			wsf_buf_str(b, "; filename=\"");
			wsf_buf_str(b, slash != NULL ? slash + 1 :
				    part->value);
			wsf_buf_str(b, "\"\r\nContent-Type: "
				    "application/octet-stream\r\n\r\n");
			fp = NULL;
			if (part->rawfile != NULL && part->rawfile[0] != '\0') {
				fp = fopen(part->rawfile, "rb");
			}
			if (fp != NULL) {
				while ((n = fread(wsf_recv_buf, 1,
						  sizeof(wsf_recv_buf),
						  fp)) > 0) {
					wsf_buf_add(b, wsf_recv_buf, n);
				}
				fclose(fp);
			}
		} else {
			wsf_buf_str(b, "\r\n\r\n");
			wsf_buf_str(b, part->value);
		}
		wsf_buf_add(b, "\r\n", 2);
	}
	wsf_buf_add(b, "--", 2);
	wsf_buf_str(b, boundary);
	wsf_buf_str(b, "--\r\n");
	return !b->failed;
}


/* ---- connection ----------------------------------------------------------- */

/** Start resolving conn_host (or use the cache or a literal address). */
static void wsf_begin_resolve(struct wsock_fetch *f)
{
	struct wsf_resolve *r;
	unsigned long addr;
	HANDLE thread;
	DWORD id;

	addr = inet_addr(f->conn_host);
	if (addr != INADDR_NONE || strcmp(f->conn_host,
					  "255.255.255.255") == 0) {
		f->addr = addr;
		f->state = WSF_CONNECT;
		return;
	}
	if (wsf_dns_lookup(f->conn_host, &f->addr)) {
		f->state = WSF_CONNECT;
		return;
	}

	r = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*r));
	if (r == NULL) {
		wsf_fail(f, FETCH_ERROR, messages_get("NoMemory"));
		return;
	}
	strcpy(r->host, f->conn_host);
	r->refs = 2; /* this fetch and the thread */
	thread = CreateThread(NULL, 0, wsf_resolve_thread, r, 0, &id);
	if (thread == NULL) {
		HeapFree(GetProcessHeap(), 0, r);
		wsf_fail(f, FETCH_ERROR, "Couldn't start name lookup");
		return;
	}
	CloseHandle(thread);
	f->resolve = r;
	f->state = WSF_RESOLVE;
}

/** Open a non-blocking socket and start connecting to f->addr. */
static void wsf_begin_connect(struct wsock_fetch *f)
{
	struct sockaddr_in sa;
	u_long on = 1;
	int err;

	f->sock = socket(AF_INET, SOCK_STREAM, 0);
	if (f->sock == INVALID_SOCKET) {
		wsf_fail(f, FETCH_ERROR, "Couldn't create socket");
		return;
	}
	if (ioctlsocket(f->sock, FIONBIO, &on) == SOCKET_ERROR) {
		wsf_fail(f, FETCH_ERROR, "Couldn't create socket");
		return;
	}

	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(f->conn_port);
	sa.sin_addr.s_addr = f->addr;
	if (connect(f->sock, (struct sockaddr *)&sa, sizeof(sa)) ==
	    SOCKET_ERROR) {
		err = WSAGetLastError();
		if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
			NSLOG(fetch, INFO, ("connect error %d", err));
			wsf_fail(f, FETCH_ERROR,
				 "Couldn't connect to server");
			return;
		}
	}
	f->since = GetTickCount();
}

/** Whether the connect has finished: 1 yes, 0 not yet, -1 failed. */
static int wsf_connected(struct wsock_fetch *f)
{
	fd_set writable;
	fd_set failed;
	struct timeval tv;
	int n;
	int err = 0;
	int len = sizeof(err);

	FD_ZERO(&writable);
	FD_ZERO(&failed);
	FD_SET(f->sock, &writable);
	FD_SET(f->sock, &failed);
	tv.tv_sec = 0;
	tv.tv_usec = 0;

	n = select(0, NULL, &writable, &failed, &tv);
	if (n == SOCKET_ERROR) {
		return -1;
	}
	if (n == 0) {
		return 0;
	}
	/* writable doesn't mean connected: a refusal can come that way,
	 * and SO_ERROR tells them apart */
	if (FD_ISSET(f->sock, &failed) ||
	    (getsockopt(f->sock, SOL_SOCKET, SO_ERROR, (char *)&err,
			&len) == 0 && err != 0)) {
		NSLOG(fetch, INFO, ("connect failed, error %d", err));
		return -1;
	}
	return 1;
}


/* ---- response body ----------------------------------------------------------- */

/** Pass decoded body bytes on. Returns false if the fetch stopped. */
/* Content-Encoding: br, through the brotli decoder; same contract as
 * wsf_deliver.  Legacy-Windows port. */
static bool wsf_deliver_br(struct wsock_fetch *f, const char *data,
			   size_t len)
{
	fetch_msg msg;
	BrotliDecoderResult r;
	const uint8_t *in = (const uint8_t *)data;
	size_t avail_in = len, avail_out, produced;
	uint8_t *out;

	do {
		out = wsf_inflate_buf;
		avail_out = WSF_INFLATE_SIZE;
		r = BrotliDecoderDecompressStream(f->br, &avail_in, &in,
						  &avail_out, &out, NULL);
		if (r == BROTLI_DECODER_RESULT_ERROR) {
			wsf_fail(f, FETCH_ERROR, "Decompression failed");
			return false;
		}
		produced = WSF_INFLATE_SIZE - avail_out;
		if (produced > 0) {
			msg.type = FETCH_DATA;
			msg.data.header_or_data.buf = wsf_inflate_buf;
			msg.data.header_or_data.len = produced;
			if (wsf_send(f, &msg)) {
				return false;
			}
		}
		if (r == BROTLI_DECODER_RESULT_SUCCESS) {
			f->zs_end = true;
			break;
		}
	} while (r == BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT);
	return true;
}

static bool wsf_deliver(struct wsock_fetch *f, const char *data, size_t len)
{
	fetch_msg msg;
	int ret;
	size_t produced;

	if (len == 0) {
		return true;
	}
	if (f->encoding == 0) {
		msg.type = FETCH_DATA;
		msg.data.header_or_data.buf = (const uint8_t *)data;
		msg.data.header_or_data.len = len;
		return !wsf_send(f, &msg);
	}
	if (f->zs_end) {
		return true; /* anything after the stream is ignored */
	}
	if (f->encoding == 3) {
		return wsf_deliver_br(f, data, len);
	}

	f->zs.next_in = (Bytef *)data;
	f->zs.avail_in = (uInt)len;
	do {
		f->zs.next_out = wsf_inflate_buf;
		f->zs.avail_out = WSF_INFLATE_SIZE;
		ret = inflate(&f->zs, Z_NO_FLUSH);
		if (ret == Z_DATA_ERROR && f->encoding == 2 && !f->zs_raw &&
		    f->zs.total_out == 0) {
			/* "deflate" sent without its zlib wrapper, as some
			 * servers do: start again as raw deflate */
			inflateEnd(&f->zs);
			memset(&f->zs, 0, sizeof(f->zs));
			if (inflateInit2(&f->zs, -MAX_WBITS) != Z_OK) {
				f->zs_active = false;
				wsf_fail(f, FETCH_ERROR,
					 "Decompression failed");
				return false;
			}
			f->zs_raw = true;
			f->zs.next_in = (Bytef *)data;
			f->zs.avail_in = (uInt)len;
			continue;
		}
		if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR) {
			wsf_fail(f, FETCH_ERROR, "Decompression failed");
			return false;
		}
		produced = WSF_INFLATE_SIZE - f->zs.avail_out;
		if (produced > 0) {
			msg.type = FETCH_DATA;
			msg.data.header_or_data.buf = wsf_inflate_buf;
			msg.data.header_or_data.len = produced;
			if (wsf_send(f, &msg)) {
				return false;
			}
		}
		if (ret == Z_STREAM_END) {
			f->zs_end = true;
			break;
		}
		if (ret == Z_BUF_ERROR) {
			break; /* needs more input */
		}
	} while (f->zs.avail_in > 0 || f->zs.avail_out == 0);
	return true;
}

/**
 * Handle received body bytes according to the framing.
 * Returns false if the fetch stopped (finished, failed or aborted).
 */
static bool wsf_body(struct wsock_fetch *f, const char *data, size_t len)
{
	size_t take;
	char *end;

	switch (f->framing) {
	case WSF_BODY_NONE:
		wsf_finish(f);
		return false;

	case WSF_BODY_CLOSE:
		return wsf_deliver(f, data, len);

	case WSF_BODY_LENGTH:
		take = (len < f->remaining) ? len : (size_t)f->remaining;
		f->remaining -= (unsigned long)take;
		if (!wsf_deliver(f, data, take)) {
			return false;
		}
		if (f->remaining == 0) {
			/* reusable if nothing came after the body */
			f->reusable = f->keep_alive && take == len;
			wsf_finish(f);
			return false;
		}
		return true;

	case WSF_BODY_CHUNKED:
		while (len > 0) {
			switch (f->chunk) {
			case WSF_CHUNK_SIZE:
			case WSF_CHUNK_TRAILER:
			case WSF_CHUNK_DATA_END:
				/* collect a line */
				if (*data != '\n') {
					if (f->chunk_line_len <
					    sizeof(f->chunk_line) - 1) {
						f->chunk_line[
							f->chunk_line_len++] =
							*data;
					}
					data++;
					len--;
					break;
				}
				data++;
				len--;
				if (f->chunk_line_len > 0 &&
				    f->chunk_line[f->chunk_line_len - 1] ==
				    '\r') {
					f->chunk_line_len--;
				}
				f->chunk_line[f->chunk_line_len] = '\0';
				if (f->chunk == WSF_CHUNK_DATA_END) {
					f->chunk = WSF_CHUNK_SIZE;
				} else if (f->chunk == WSF_CHUNK_TRAILER) {
					if (f->chunk_line_len == 0) {
						f->chunk = WSF_CHUNK_END;
						f->reusable = f->keep_alive &&
							len == 0;
						wsf_finish(f);
						return false;
					}
				} else {
					f->remaining = strtoul(f->chunk_line,
							       &end, 16);
					if (end == f->chunk_line) {
						wsf_fail(f, FETCH_ERROR,
							 "Bad chunked "
							 "encoding");
						return false;
					}
					f->chunk = (f->remaining == 0) ?
						WSF_CHUNK_TRAILER :
						WSF_CHUNK_DATA;
				}
				f->chunk_line_len = 0;
				break;

			case WSF_CHUNK_DATA:
				take = (len < f->remaining) ? len :
					(size_t)f->remaining;
				if (!wsf_deliver(f, data, take)) {
					return false;
				}
				data += take;
				len -= take;
				f->remaining -= (unsigned long)take;
				if (f->remaining == 0) {
					f->chunk = WSF_CHUNK_DATA_END;
				}
				break;

			case WSF_CHUNK_END:
				return false;
			}
		}
		return true;
	}
	return true;
}

/** The server closed the connection while the body was being read. */
static void wsf_body_closed(struct wsock_fetch *f)
{
	if (f->framing == WSF_BODY_LENGTH && f->remaining > 0) {
		NSLOG(fetch, INFO, ("%s: closed with %lu bytes to come",
		      nsurl_access(f->url), f->remaining));
	} else if (f->framing == WSF_BODY_CHUNKED &&
		   f->chunk != WSF_CHUNK_END) {
		NSLOG(fetch, INFO, ("%s: closed inside chunked body",
		      nsurl_access(f->url)));
	}
	/* like a browser, keep what arrived */
	wsf_finish(f);
}


/* ---- response headers -------------------------------------------------------- */

/** Value of a header line if it is called name, else NULL. */
static const char *wsf_header_value(const char *line, const char *name)
{
	size_t n = strlen(name);

	if (strncasecmp(line, name, n) != 0 || line[n] != ':') {
		return NULL;
	}
	line += n + 1;
	while (*line == ' ' || *line == '\t') {
		line++;
	}
	return line;
}

/** Copy of a value without trailing blanks */
static char *wsf_trimmed(const char *v)
{
	size_t n = strlen(v);
	char *s;

	while (n > 0 && (v[n - 1] == ' ' || v[n - 1] == '\t')) {
		n--;
	}
	s = malloc(n + 1);
	if (s != NULL) {
		memcpy(s, v, n);
		s[n] = '\0';
	}
	return s;
}

/** First realm="..." of a WWW-Authenticate value */
static char *wsf_realm(const char *v)
{
	const char *p;
	const char *e;
	char *s;

	for (p = v; *p != '\0'; p++) {
		if (strncasecmp(p, "realm", 5) == 0) {
			p += 5;
			while (*p == ' ' || *p == '=') {
				p++;
			}
			if (*p == '"') {
				p++;
				e = strchr(p, '"');
			} else {
				e = p + strcspn(p, " ,");
			}
			if (e == NULL) {
				e = p + strlen(p);
			}
			s = malloc(e - p + 1);
			if (s != NULL) {
				memcpy(s, p, e - p);
				s[e - p] = '\0';
			}
			return s;
		}
	}
	return NULL;
}

/**
 * Handle one complete header block (the text up to the blank line,
 * lines split in place); rest bytes of body have already arrived after
 * it. Returns false if the fetch stopped.
 */
static bool wsf_headers_done(struct wsock_fetch *f, char *block, size_t rest)
{
	fetch_msg msg;
	char *line;
	char *next;
	const char *v;
	char *sp;
	bool chunked = false;
	bool have_length = false;
	unsigned long length = 0;
	bool done_whole; /**< the body (if any) has all arrived, no more */

	/* status line: HTTP/x.y code reason */
	if (strncmp(block, "HTTP/", 5) != 0) {
		wsf_fail(f, FETCH_ERROR, "Invalid HTTP response");
		return false;
	}
	/* HTTP/1.1 connections persist unless closed; HTTP/1.0 ones only
	 * when the server says keep-alive (both looked at below) */
	f->keep_alive = (strncmp(block, "HTTP/1.0", 8) != 0);
	sp = strchr(block, ' ');
	f->http_code = (sp != NULL) ? strtol(sp + 1, NULL, 10) : 0;
	if (f->http_code < 100 || f->http_code > 999) {
		wsf_fail(f, FETCH_ERROR, "Invalid HTTP response");
		return false;
	}
	fetch_set_http_code(f->fetchh, f->http_code);

	for (line = block; line != NULL; line = next) {
		next = strchr(line, '\n');
		if (next != NULL) {
			*next++ = '\0';
		}
		if (*line != '\0' && line[strlen(line) - 1] == '\r') {
			line[strlen(line) - 1] = '\0';
		}
		if (*line == '\0') {
			continue;
		}

		/* every line goes to the core, NUL-terminated (llcache
		 * uses strchr on it), as curl.c sends them */
		msg.type = FETCH_HEADER;
		msg.data.header_or_data.buf = (const uint8_t *)line;
		msg.data.header_or_data.len = strlen(line);
		if (wsf_send(f, &msg)) {
			return false;
		}

		if ((v = wsf_header_value(line, "Location")) != NULL) {
			free(f->location);
			f->location = wsf_trimmed(v);
		} else if ((v = wsf_header_value(line,
						 "WWW-Authenticate")) != NULL) {
			if (f->realm == NULL) {
				f->realm = wsf_realm(v);
			}
		} else if ((v = wsf_header_value(line, "Set-Cookie")) !=
			   NULL) {
			fetch_set_cookie(f->fetchh, v);
		} else if ((v = wsf_header_value(line,
						 "Content-Length")) != NULL) {
			length = strtoul(v, NULL, 10);
			have_length = true;
		} else if ((v = wsf_header_value(line,
						 "Transfer-Encoding")) != NULL) {
			if (strstr(v, "chunked") != NULL ||
			    strstr(v, "Chunked") != NULL) {
				chunked = true;
			}
		} else if ((v = wsf_header_value(line,
						 "Content-Encoding")) != NULL) {
			if (strncasecmp(v, "gzip", 4) == 0 ||
			    strncasecmp(v, "x-gzip", 6) == 0) {
				f->encoding = 1;
			} else if (strncasecmp(v, "deflate", 7) == 0) {
				f->encoding = 2;
			} else if (strncasecmp(v, "br", 2) == 0) {
				f->encoding = 3;
			}
		} else if ((v = wsf_header_value(line, "Connection")) !=
			   NULL ||
			   (v = wsf_header_value(line,
						 "Proxy-Connection")) != NULL) {
			if (strstr(v, "close") != NULL ||
			    strstr(v, "Close") != NULL) {
				f->keep_alive = false;
			} else if (strstr(v, "keep-alive") != NULL ||
				   strstr(v, "Keep-Alive") != NULL) {
				f->keep_alive = true;
			}
		}
	}

	if (f->http_code == 204 || f->http_code == 304 ||
	    strcmp(f->method, "HEAD") == 0) {
		/* a HEAD response's Content-Length describes a body it
		 * does not have */
		f->framing = WSF_BODY_NONE;
	} else if (chunked) {
		f->framing = WSF_BODY_CHUNKED;
		f->chunk = WSF_CHUNK_SIZE;
	} else if (have_length) {
		f->framing = WSF_BODY_LENGTH;
		f->remaining = length;
	} else {
		/* the server ends the body by closing */
		f->framing = WSF_BODY_CLOSE;
		f->keep_alive = false;
	}
	done_whole = (f->framing == WSF_BODY_NONE && rest == 0) ||
		(f->framing == WSF_BODY_LENGTH && length == rest);

	/* The decisions curl.c's fetch_curl_process_headers makes. They
	 * end the fetch without reading the body, so the connection can
	 * only be kept if the body (usually empty) is already all here. */
	if (f->http_code == 304 && !f->is_post) {
		msg.type = FETCH_NOTMODIFIED;
		f->reusable = f->keep_alive && done_whole;
		f->state = WSF_DONE;
		wsf_send(f, &msg);
		return false;
	}
	if (f->http_code >= 300 && f->http_code < 400 &&
	    f->location != NULL) {
		NSLOG(fetch, INFO, ("FETCH_REDIRECT, '%s'", f->location));
		msg.type = FETCH_REDIRECT;
		msg.data.redirect = f->location;
		f->reusable = f->keep_alive && done_whole;
		f->state = WSF_DONE;
		wsf_send(f, &msg);
		return false;
	}
	if (f->http_code == 401) {
		msg.type = FETCH_AUTH;
		msg.data.auth.realm = f->realm;
		f->reusable = f->keep_alive && done_whole;
		f->state = WSF_DONE;
		wsf_send(f, &msg);
		return false;
	}
	if (f->only_2xx && (f->http_code < 200 || f->http_code > 299)) {
		f->reusable = f->keep_alive && done_whole;
		wsf_fail(f, FETCH_ERROR, messages_get("Not2xx"));
		return false;
	}

	if (f->encoding == 3) {
		if (f->br != NULL) {
			BrotliDecoderDestroyInstance(f->br);
		}
		f->br = BrotliDecoderCreateInstance(NULL, NULL, NULL);
		if (f->br == NULL) {
			wsf_fail(f, FETCH_ERROR, "Decompression failed");
			return false;
		}
	} else if (f->encoding != 0) {
		memset(&f->zs, 0, sizeof(f->zs));
		/* 32 + MAX_WBITS: gzip or zlib, by the header */
		if (inflateInit2(&f->zs, 32 + MAX_WBITS) != Z_OK) {
			wsf_fail(f, FETCH_ERROR, "Decompression failed");
			return false;
		}
		f->zs_active = true;
	}

	f->state = WSF_BODY;

	if (f->framing == WSF_BODY_NONE ||
	    (f->framing == WSF_BODY_LENGTH && length == 0)) {
		f->reusable = f->keep_alive && rest == 0;
		wsf_finish(f);
		return false;
	}
	return true;
}

/**
 * Handle received bytes while reading headers.
 * Returns false if the fetch stopped.
 */
static bool wsf_header_bytes(struct wsock_fetch *f, const char *data,
			     size_t len)
{
	char *block;
	char *end;
	size_t blen;
	size_t skip;
	size_t rest;

	wsf_buf_add(&f->headers, data, len);
	if (f->headers.failed) {
		wsf_fail(f, FETCH_ERROR, messages_get("NoMemory"));
		return false;
	}

	for (;;) {
		block = f->headers.data;
		end = strstr(block, "\r\n\r\n");
		skip = 4;
		if (end == NULL) {
			end = strstr(block, "\n\n");
			skip = 2;
		}
		if (end == NULL) {
			if (f->headers.len > WSF_MAX_HEADERS) {
				wsf_fail(f, FETCH_ERROR,
					 "Response headers too large");
				return false;
			}
			return true; /* need more */
		}
		blen = end - block;
		rest = f->headers.len - blen - skip;

		/* 1xx (100 Continue and the like): skip the block; but a
		 * WebSocket's 101 is its answer */
		if (!f->is_ws && strncmp(block, "HTTP/", 5) == 0 &&
		    strchr(block, ' ') != NULL &&
		    strchr(block, ' ')[1] == '1' &&
		    strchr(block, ' ') < end) {
			memmove(block, end + skip, rest);
			f->headers.len = rest;
			block[rest] = '\0';
			continue;
		}

		*end = '\0';
		if (f->is_ws) {
			/* whatever followed the headers is frames */
			if (!wsf_ws_headers(f, block)) {
				return false;
			}
			return (rest > 0) ? wsf_ws_bytes(f, end + skip, rest) :
				true;
		}
		if (!wsf_headers_done(f, block, rest)) {
			return false;
		}
		/* whatever followed the headers is body */
		if (rest > 0) {
			return wsf_body(f, end + skip, rest);
		}
		return true;
	}
}


/* ---- certificates -------------------------------------------------------- */

/** What core's certificate viewer says about one certificate. */
static ssl_cert_err wsf_cert_err(int verdict, int i, int count)
{
	switch (verdict) {
	case 0:
		return SSL_CERT_ERR_OK;
	case BR_ERR_X509_EXPIRED:
		return (i == 0) ? SSL_CERT_ERR_TOO_OLD : SSL_CERT_ERR_OK;
	case BR_ERR_X509_BAD_SERVER_NAME:
		return (i == 0) ? SSL_CERT_ERR_HOSTNAME_MISMATCH :
			SSL_CERT_ERR_OK;
	case BR_ERR_X509_NOT_TRUSTED:
		/* nothing in the chain leads to a trusted root */
		if (count == 1) {
			return SSL_CERT_ERR_SELF_SIGNED;
		}
		return (i == count - 1) ? SSL_CERT_ERR_CHAIN_SELF_SIGNED :
			SSL_CERT_ERR_OK;
	case BR_ERR_X509_BAD_SIGNATURE:
		return (i == 0) ? SSL_CERT_ERR_BAD_SIG : SSL_CERT_ERR_OK;
	default:
		return (i == 0) ? SSL_CERT_ERR_UNKNOWN : SSL_CERT_ERR_OK;
	}
}

/**
 * Send the server's certificate chain to core once (FETCH_CERTS), for
 * page info and its certificate warning. Returns true if the fetch was
 * aborted by the callback.
 */
static bool wsf_send_certs(struct wsock_fetch *f)
{
	struct cert_chain chain;
	fetch_msg msg;
	int count;
	int verdict;
	int i;
	size_t len;

	if (f->certs_sent || f->tls == NULL) {
		return false;
	}
	f->certs_sent = true;
	count = nstls_chain_count(f->tls);
	if (count <= 0) {
		return false;
	}
	if (count > MAX_CERT_DEPTH) {
		count = MAX_CERT_DEPTH;
	}
	verdict = nstls_cert_verdict(f->tls);
	memset(&chain, 0, sizeof(chain));
	chain.depth = count;
	for (i = 0; i < count; i++) {
		/* core copies the chain (cert_chain_dup) */
		chain.certs[i].der = (uint8_t *)nstls_chain_cert(f->tls, i,
								  &len);
		chain.certs[i].der_length = len;
		chain.certs[i].err = wsf_cert_err(verdict, i, count);
	}
	msg.type = FETCH_CERTS;
	msg.data.chain = &chain;
	return wsf_send(f, &msg);
}


/* ---- driving a fetch -------------------------------------------------------- */

/**
 * Drop the connection (and TLS session) and connect again to the address
 * already known, for the same request. Used when a reused connection
 * turns out to be dead and when a server answers TLS 1.3 with 1.2.
 */
static void wsf_reconnect(struct wsock_fetch *f)
{
	if (f->sock != INVALID_SOCKET) {
		closesocket(f->sock);
		f->sock = INVALID_SOCKET;
	}
	if (f->tls != NULL) {
		nstls_free(f->tls);
		f->tls = NULL;
	}
	f->reused = false;
	f->request_sent = 0;
	f->tunnel_sent = 0;
	f->tunnel_up = false;
	f->since = GetTickCount();
	wsf_begin_resolve(f);
	if (f->state == WSF_CONNECT) {
		wsf_begin_connect(f);
	}
}

/**
 * A reused connection failed before any of the response arrived: the
 * server had closed it while it was idle. Start again, once, on a fresh
 * connection (the request was safe to repeat; POSTs never reuse).
 * Returns false if the fetch can't be retried.
 */
static bool wsf_retry_fresh(struct wsock_fetch *f)
{
	if (!f->reused || f->retried || f->headers.len != 0) {
		return false;
	}
	NSLOG(fetch, INFO, ("%s: reused connection was closed, retrying",
	      nsurl_access(f->url)));
	f->retried = true;
	wsf_reconnect(f);
	return true;
}

/** wsf_read results other than a byte count */
#define WSF_READ_NONE 0		/**< nothing now */
#define WSF_READ_CLOSED (-1)	/**< the peer finished */
#define WSF_READ_ERROR (-2)	/**< the connection failed */

/**
 * Read response bytes, from the socket or through TLS. Returns a count,
 * or one of WSF_READ_*.
 */
static int wsf_read(struct wsock_fetch *f, char *buf, size_t cap)
{
	int n;
	int err;
	int st;

	if (f->tls != NULL) {
		st = nstls_pump(f->tls, f->sock);
		n = (int)nstls_read(f->tls, buf, cap);
		if (n > 0) {
			return n;
		}
		if (st == NSTLS_CLOSED) {
			return WSF_READ_CLOSED;
		}
		if (st == NSTLS_FAILED) {
			NSLOG(fetch, INFO, ("%s: TLS: %s", nsurl_access(f->url),
			      nstls_error_text(f->tls)));
			return WSF_READ_ERROR;
		}
		return WSF_READ_NONE;
	}
	n = recv(f->sock, buf, (int)cap, 0);
	if (n > 0) {
		return n;
	}
	if (n == 0) {
		return WSF_READ_CLOSED;
	}
	err = WSAGetLastError();
	if (err == WSAEWOULDBLOCK) {
		return WSF_READ_NONE;
	}
	NSLOG(fetch, INFO, ("recv error %d", err));
	return WSF_READ_ERROR;
}

/**
 * Write request bytes, to the socket or through TLS. Returns how many
 * were taken (0 if none now), or -1 if the connection failed.
 */
static int wsf_write(struct wsock_fetch *f, const char *buf, size_t len)
{
	int n;
	int err;

	if (f->tls != NULL) {
		n = (int)nstls_write(f->tls, buf, len);
		if (nstls_pump(f->tls, f->sock) == NSTLS_FAILED) {
			return -1;
		}
		return n;
	}
	n = send(f->sock, buf, (int)len, 0);
	if (n >= 0) {
		return n;
	}
	err = WSAGetLastError();
	if (err == WSAEWOULDBLOCK) {
		return 0;
	}
	NSLOG(fetch, INFO, ("send error %d", err));
	return -1;
}

/** Read what is waiting. Returns false if the fetch stopped. */
static bool wsf_receive(struct wsock_fetch *f)
{
	int n;
	int i;

	for (i = 0; i < WSF_RECV_PER_POLL; i++) {
		n = wsf_read(f, wsf_recv_buf, sizeof(wsf_recv_buf));
		if (n == WSF_READ_NONE) {
			return true;
		}
		if ((n == WSF_READ_ERROR || n == WSF_READ_CLOSED) &&
		    f->state == WSF_WS) {
			/* clean if both close frames went by */
			wsf_ws_end(f, false, f->ws_close_rcvd ?
				   f->ws_close_code : 1006,
				   f->ws_close_rcvd && f->ws_close_sent);
			return false;
		}
		if (n == WSF_READ_ERROR) {
			if (f->state == WSF_BODY && f->tls == NULL) {
				wsf_body_closed(f);
			} else if (wsf_retry_fresh(f)) {
				return true;
			} else if (f->tls != NULL) {
				/* a TLS failure can't be passed off as the end
				 * of the body: it may have been cut short */
				wsf_fail(f, FETCH_ERROR,
					 nstls_error_text(f->tls));
			} else {
				wsf_fail(f, FETCH_ERROR, "Receive failure");
			}
			return false;
		}
		if (n == WSF_READ_CLOSED) {
			/* the server closed the connection */
			if (f->state == WSF_BODY) {
				wsf_body_closed(f);
			} else if (wsf_retry_fresh(f)) {
				return true;
			} else if (f->headers.len == 0) {
				wsf_fail(f, FETCH_ERROR,
					 "Empty reply from server");
			} else {
				wsf_fail(f, FETCH_ERROR,
					 "Invalid HTTP response");
			}
			return false;
		}
		f->since = GetTickCount();
		if (f->state == WSF_WS) {
			if (!wsf_ws_bytes(f, wsf_recv_buf, n)) {
				return false;
			}
		} else if (f->state == WSF_HEADERS) {
			if (!wsf_header_bytes(f, wsf_recv_buf, n)) {
				return false;
			}
		} else if (!wsf_body(f, wsf_recv_buf, n)) {
			return false;
		}
	}
	return true;
}

/**
 * https via a proxy: send CONNECT and wait for a 2xx answer. Returns
 * true once the tunnel is open.
 */
static bool wsf_tunnel(struct wsock_fetch *f)
{
	int n;
	int err;
	char *end;
	char *sp;
	long code;

	while (f->tunnel_sent < f->tunnel.len) {
		n = send(f->sock, f->tunnel.data + f->tunnel_sent,
			 (int)(f->tunnel.len - f->tunnel_sent), 0);
		if (n == SOCKET_ERROR) {
			err = WSAGetLastError();
			if (err == WSAEWOULDBLOCK) {
				return false;
			}
			wsf_fail(f, FETCH_ERROR, "Proxy connection failed");
			return false;
		}
		f->tunnel_sent += n;
	}

	/* the proxy's reply is read a byte at a time so that nothing past
	 * its blank line (the start of the TLS handshake) is taken */
	for (;;) {
		char c;

		n = recv(f->sock, &c, 1, 0);
		if (n == SOCKET_ERROR) {
			err = WSAGetLastError();
			if (err == WSAEWOULDBLOCK) {
				break;
			}
			wsf_fail(f, FETCH_ERROR, "Proxy connection failed");
			return false;
		}
		if (n == 0) {
			wsf_fail(f, FETCH_ERROR, "Proxy closed the connection");
			return false;
		}
		wsf_buf_add(&f->headers, &c, 1);
		if (f->headers.failed || f->headers.len > WSF_MAX_HEADERS) {
			wsf_fail(f, FETCH_ERROR, "Proxy reply too large");
			return false;
		}
		end = strstr(f->headers.data, "\r\n\r\n");
		if (end == NULL) {
			end = strstr(f->headers.data, "\n\n");
		}
		if (end == NULL) {
			continue;
		}
		sp = strchr(f->headers.data, ' ');
		code = (sp != NULL) ? strtol(sp + 1, NULL, 10) : 0;
		NSLOG(fetch, INFO, ("proxy CONNECT answered %ld", code));
		wsf_buf_free(&f->headers);
		if (code < 200 || code > 299) {
			wsf_fail(f, FETCH_ERROR, (code == 407) ?
				 "The proxy needs a user name and password" :
				 "The proxy refused the connection");
			return false;
		}
		f->tunnel_up = true;
		return true;
	}
	if (GetTickCount() - f->since > WSF_IDLE_TIMEOUT) {
		wsf_fail(f, FETCH_TIMEDOUT, "Proxy timed out");
	}
	return false;
}

/** Make whatever progress can be made now. */
static void wsf_step(struct wsock_fetch *f)
{
	int n;
	int st;

	switch (f->state) {
	case WSF_QUEUED:
	case WSF_DONE:
		return;

	case WSF_START:
		if (!wsf_build_request(f)) {
			wsf_fail(f, FETCH_ERROR, messages_get("NoMemory"));
			return;
		}
		f->since = GetTickCount();
		/* an idle connection to the same place, if there is one;
		 * never for a POST, which mustn't be sent twice should the
		 * connection turn out to be dead */
		if (!f->is_post && !f->is_ws && wsf_pool_take(f)) {
			f->reused = true;
			if (wsf_send_certs(f)) {
				return;
			}
			f->state = WSF_SEND;
			wsf_step(f);
			return;
		}
		wsf_begin_resolve(f);
		if (f->state != WSF_CONNECT) {
			return;
		}
		wsf_begin_connect(f);
		return;

	case WSF_RESOLVE:
		if (f->resolve->done == 0) {
			if (GetTickCount() - f->since > WSF_IDLE_TIMEOUT) {
				wsf_fail(f, FETCH_TIMEDOUT,
					 "Name lookup timed out");
			}
			return;
		}
		if (f->resolve->done < 0) {
			wsf_fail(f, FETCH_ERROR, "Couldn't resolve host name");
			return;
		}
		f->addr = f->resolve->addr;
		wsf_dns_store(f->conn_host, f->addr);
		wsf_resolve_release(f->resolve);
		f->resolve = NULL;
		f->state = WSF_CONNECT;
		wsf_begin_connect(f);
		return;

	case WSF_CONNECT:
		n = wsf_connected(f);
		if (n < 0) {
			wsf_fail(f, FETCH_ERROR, "Couldn't connect to server");
			return;
		}
		if (n == 0) {
			if (GetTickCount() - f->since > WSF_CONNECT_TIMEOUT) {
				wsf_fail(f, FETCH_TIMEDOUT,
					 "Connection timed out");
			}
			return;
		}
		f->since = GetTickCount();
		if (f->via_proxy && !f->tunnel_up && (f->https || f->is_ws)) {
			f->state = WSF_TUNNEL;
		} else {
			f->state = f->https ? WSF_TLS : WSF_SEND;
		}
		wsf_step(f);
		return;

	case WSF_TUNNEL:
		if (wsf_tunnel(f)) {
			f->state = f->https ? WSF_TLS : WSF_SEND;
			wsf_step(f);
		}
		return;

	case WSF_TLS:
		if (f->tls == NULL) {
			f->tls = nstls_new(f->origin_host, f->origin_port,
					   !f->tls_no13, f->cert_permit);
			if (f->tls == NULL) {
				wsf_fail(f, FETCH_ERROR,
					 messages_get("NoMemory"));
				return;
			}
		}
		st = nstls_pump(f->tls, f->sock);
		if (st == NSTLS_OPEN) {
			NSLOG(fetch, INFO, ("%s: TLS %s, suite 0x%04x",
			      f->origin_host,
			      nstls_version(f->tls) == 0x0304 ? "1.3" : "1.2",
			      nstls_cipher(f->tls)));
			if (wsf_send_certs(f)) {
				return;
			}
			f->state = WSF_SEND;
			f->since = GetTickCount();
			wsf_step(f);
			return;
		}
		if (st == NSTLS_RETRY_TLS12 && !f->tls_no13) {
			/* the server won't do TLS 1.3: a new connection, and
			 * BearSSL's TLS 1.2 */
			NSLOG(fetch, INFO, ("%s: no TLS 1.3 (%s), using 1.2",
			      f->origin_host, nstls_error_text(f->tls)));
			f->tls_no13 = true;
			wsf_reconnect(f);
			return;
		}
		if (st == NSTLS_FAILED && nstls_cert_error(f->tls)) {
			/* the certificate: hand core the chain and let the
			 * user decide (its warning page; "proceed" records
			 * urldb_set_cert_permissions and fetches again) */
			fetch_msg msg;

			NSLOG(fetch, INFO, ("%s: %s", f->origin_host,
			      nstls_error_text(f->tls)));
			if (wsf_send_certs(f)) {
				return;
			}
			msg.type = FETCH_CERT_ERR;
			f->state = WSF_DONE;
			wsf_send(f, &msg);
			return;
		}
		if (st == NSTLS_FAILED || st == NSTLS_RETRY_TLS12 ||
		    st == NSTLS_CLOSED) {
			wsf_fail(f, FETCH_ERROR, nstls_error_text(f->tls));
		}
		return;

	case WSF_SEND:
		while (f->request_sent < f->request.len) {
			n = wsf_write(f, f->request.data + f->request_sent,
				      f->request.len - f->request_sent);
			if (n < 0) {
				if (!wsf_retry_fresh(f)) {
					wsf_fail(f, FETCH_ERROR,
						 (f->tls != NULL) ?
						 nstls_error_text(f->tls) :
						 "Failed sending request");
				}
				return;
			}
			if (n == 0) {
				break;
			}
			f->request_sent += n;
			f->since = GetTickCount();
		}
		if (f->request_sent < f->request.len) {
			if (GetTickCount() - f->since > WSF_IDLE_TIMEOUT) {
				wsf_fail(f, FETCH_TIMEDOUT,
					 "Sending request timed out");
			}
			return;
		}
		/* (TLS records still queued go out as the reply is read) */
		f->state = WSF_HEADERS;
		/* there may already be a reply */
		fallthrough;

	case WSF_WS:
		wsf_ws_step(f);
		return;

	case WSF_HEADERS:
	case WSF_BODY:
		if (wsf_receive(f) &&
		    GetTickCount() - f->since > WSF_IDLE_TIMEOUT) {
			wsf_fail(f, FETCH_TIMEDOUT, "Timed out");
		}
		return;
	}
}

/** Release the network resources of a fetch (not the context). */
static void wsf_close(struct wsock_fetch *f)
{
	if (f->sock != INVALID_SOCKET) {
		closesocket(f->sock);
		f->sock = INVALID_SOCKET;
	}
	if (f->tls != NULL) {
		nstls_free(f->tls);
		f->tls = NULL;
	}
	if (f->resolve != NULL) {
		wsf_resolve_release(f->resolve);
		f->resolve = NULL;
	}
	if (f->zs_active) {
		inflateEnd(&f->zs);
		f->zs_active = false;
	}
	if (f->br != NULL) {
		BrotliDecoderDestroyInstance(f->br);
		f->br = NULL;
	}
}


/* ---- WebSocket (RFC 6455) --------------------------------------------------
 *
 * A WebSocket is a wsock_fetch with is_ws set, outside the core's fetch
 * queue: its own ring, polled from its own schedule (10 ms while it has
 * work, 30 ms while it only waits for messages). Its URL is the http(s)
 * form of the ws(s) one, so connecting, the proxy (always a CONNECT
 * tunnel), TLS, cookies and certificate permissions are the fetch's. After
 * the 101 answer the state is WSF_WS: frames are read with wsf_receive and
 * written from ws_out, masked as a client must.
 */

/** largest message accepted (a larger one fails the connection, 1009) */
#define WSF_WS_MAX_MESSAGE (16UL * 1024UL * 1024UL)
/** how long to wait for the server's close frame, milliseconds */
#define WSF_WS_CLOSE_WAIT 5000

static struct wsock_fetch *wsf_ws_ring = NULL;
static bool wsf_ws_wsa = false;

/* tls/core/ostls_entropy.h: the TLS code's random generator */
void OSTLS_RandomBytes(void *out, unsigned long len);

static void wsf_ws_poll(void *p);

static void wsf_ws_schedule(int ms)
{
	guit->misc->schedule(ms, wsf_ws_poll, NULL);
}

static void wsf_ws_report(struct wsock_fetch *f, enum wsock_ws_event ev,
			  const char *data, size_t len, int code, bool clean)
{
	if (f->ws_cb != NULL) {
		f->ws_cb(f->ws_pw, ev, data, len, code, clean);
	}
}

/** The connection is over: say so once, with an error first if it failed */
static void wsf_ws_end(struct wsock_fetch *f, bool failed, int code,
		       bool clean)
{
	f->state = WSF_DONE;
	if (f->ws_ended) {
		return;
	}
	f->ws_ended = true;
	if (failed) {
		wsf_ws_report(f, WSOCK_WS_ERROR, NULL, 0, 0, false);
	}
	wsf_ws_report(f, WSOCK_WS_CLOSE, f->ws_close_reason,
		      f->ws_close_rcvd ? f->ws_close_reason_len : 0,
		      code, clean);
}

/** Append one frame (FIN set, masked) to the output */
static void wsf_ws_queue(struct wsock_fetch *f, int op, const char *data,
			 size_t len)
{
	unsigned char h[14];
	unsigned char mask[4];
	size_t hl;
	size_t start;
	size_t i;

	h[0] = (unsigned char)(0x80 | op);
	if (len < 126) {
		h[1] = (unsigned char)(0x80 | len);
		hl = 2;
	} else if (len < 65536UL) {
		h[1] = 0x80 | 126;
		h[2] = (unsigned char)(len >> 8);
		h[3] = (unsigned char)len;
		hl = 4;
	} else {
		h[1] = 0x80 | 127;
		h[2] = h[3] = h[4] = h[5] = 0;
		h[6] = (unsigned char)(len >> 24);
		h[7] = (unsigned char)(len >> 16);
		h[8] = (unsigned char)(len >> 8);
		h[9] = (unsigned char)len;
		hl = 10;
	}
	OSTLS_RandomBytes(mask, 4);
	memcpy(h + hl, mask, 4);
	hl += 4;
	wsf_buf_add(&f->ws_out, (const char *)h, hl);
	start = f->ws_out.len;
	if (len > 0) {
		wsf_buf_add(&f->ws_out, data, len);
	}
	if (f->ws_out.failed) {
		return;
	}
	for (i = 0; i < len; i++) {
		f->ws_out.data[start + i] ^= mask[i & 3];
	}
}

/** Queue our close frame (once) */
static void wsf_ws_queue_close(struct wsock_fetch *f, int code,
			       const char *reason, size_t len)
{
	char p[125];

	if (f->ws_close_sent) {
		return;
	}
	if (code != 0) {
		if (len > sizeof(p) - 2) {
			len = sizeof(p) - 2;
		}
		p[0] = (char)(code >> 8);
		p[1] = (char)code;
		if (len > 0) {
			memcpy(p + 2, reason, len);
		}
		wsf_ws_queue(f, 8, p, len + 2);
	} else {
		wsf_ws_queue(f, 8, NULL, 0);
	}
	f->ws_close_sent = true;
	f->ws_close_at = GetTickCount();
}

/** Fail the connection: our close frame if we can, then report */
static void wsf_ws_fail(struct wsock_fetch *f, int code, const char *why)
{
	NSLOG(fetch, INFO, ("%s: WebSocket: %s", nsurl_access(f->url), why));
	wsf_ws_queue_close(f, code, NULL, 0);
	/* a last try at sending it, then drop the connection */
	if (f->ws_out_sent < f->ws_out.len) {
		(void)wsf_write(f, f->ws_out.data + f->ws_out_sent,
				f->ws_out.len - f->ws_out_sent);
	}
	wsf_ws_end(f, true, 1006, false);
}

/** Whether the comma-separated list holds token (case sensitive) */
static bool wsf_ws_in_list(const char *list, const char *token)
{
	size_t tl = strlen(token);
	const char *p = list;
	const char *e;

	while (*p != '\0') {
		while (*p == ' ' || *p == ',') {
			p++;
		}
		e = p;
		while (*e != '\0' && *e != ',' && *e != ' ') {
			e++;
		}
		if ((size_t)(e - p) == tl && tl > 0 &&
		    strncmp(p, token, tl) == 0) {
			return true;
		}
		p = e;
	}
	return false;
}

/** Whether a header value holds word, ignoring case */
static bool wsf_ws_has_word(const char *v, const char *word)
{
	size_t wl = strlen(word);

	for (; *v != '\0'; v++) {
		if (strncasecmp(v, word, wl) == 0) {
			return true;
		}
	}
	return false;
}

/**
 * The server's answer to the opening handshake (NUL-terminated block of
 * lines). Returns false if the connection failed.
 */
static bool wsf_ws_headers(struct wsock_fetch *f, char *block)
{
	static const char guid[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
	br_sha1_context sc;
	unsigned char digest[20];
	struct wsf_buf expect = { NULL, 0, 0, false };
	char *line;
	char *next;
	char *sp;
	const char *v;
	char *proto = NULL;
	bool upgrade = false;
	bool connection = false;
	bool accepted = false;
	bool extensions = false;
	long code = 0;
	const char *why = NULL;

	sp = strchr(block, ' ');
	if (strncmp(block, "HTTP/", 5) == 0 && sp != NULL) {
		code = strtol(sp + 1, NULL, 10);
	}
	if (code != 101) {
		NSLOG(fetch, INFO, ("%s: WebSocket handshake answered %ld",
		      nsurl_access(f->url), code));
		wsf_ws_end(f, true, 1006, false);
		return false;
	}

	br_sha1_init(&sc);
	br_sha1_update(&sc, f->ws_key, strlen(f->ws_key));
	br_sha1_update(&sc, guid, sizeof(guid) - 1);
	br_sha1_out(&sc, digest);
	wsf_buf_base64(&expect, (const char *)digest, sizeof(digest));

	/* (the status line matches none of the names below) */
	for (line = block; line != NULL; line = next) {
		next = strchr(line, '\n');
		if (next != NULL) {
			*next++ = '\0';
		}
		if (*line != '\0' && line[strlen(line) - 1] == '\r') {
			line[strlen(line) - 1] = '\0';
		}
		if ((v = wsf_header_value(line, "Upgrade")) != NULL) {
			upgrade = (strncasecmp(v, "websocket", 9) == 0);
		} else if ((v = wsf_header_value(line, "Connection")) != NULL) {
			connection = wsf_ws_has_word(v, "upgrade");
		} else if ((v = wsf_header_value(line,
						 "Sec-WebSocket-Accept")) !=
			   NULL) {
			accepted = (expect.data != NULL &&
				    strncmp(v, expect.data, expect.len) == 0);
		} else if ((v = wsf_header_value(line,
						 "Sec-WebSocket-Protocol")) !=
			   NULL) {
			free(proto);
			proto = wsf_trimmed(v);
		} else if ((v = wsf_header_value(line,
						 "Sec-WebSocket-Extensions")) !=
			   NULL) {
			if (*v != '\0') {
				extensions = true;
			}
		} else if ((v = wsf_header_value(line, "Set-Cookie")) != NULL) {
			urldb_set_cookie(v, f->url, NULL);
		}
	}
	wsf_buf_free(&expect);

	if (!upgrade) {
		why = "no Upgrade: websocket";
	} else if (!connection) {
		why = "no Connection: Upgrade";
	} else if (!accepted) {
		why = "wrong Sec-WebSocket-Accept";
	} else if (extensions) {
		why = "an extension we did not ask for";
	} else if (proto != NULL && proto[0] != '\0' &&
		   (f->ws_protocols == NULL ||
		    !wsf_ws_in_list(f->ws_protocols, proto))) {
		why = "a subprotocol we did not ask for";
	}
	if (why != NULL) {
		free(proto);
		NSLOG(fetch, INFO, ("%s: WebSocket handshake: %s",
		      nsurl_access(f->url), why));
		wsf_ws_end(f, true, 1006, false);
		return false;
	}

	f->state = WSF_WS;
	wsf_buf_free(&f->headers);
	NSLOG(fetch, INFO, ("%s: WebSocket open", nsurl_access(f->url)));
	wsf_ws_report(f, WSOCK_WS_OPEN, proto != NULL ? proto : "",
		      proto != NULL ? strlen(proto) : 0, 0, false);
	free(proto);
	return f->state == WSF_WS;
}

/** Handle one complete frame. Returns false if the connection ended. */
static bool wsf_ws_frame(struct wsock_fetch *f, bool fin, int op,
			 const char *p, size_t len)
{
	int code;

	if (op >= 8) {
		/* control frames: whole and short */
		if (!fin || len > 125) {
			wsf_ws_fail(f, 1002, "bad control frame");
			return false;
		}
		switch (op) {
		case 8:	/* close */
			if (f->ws_close_rcvd) {
				return true;
			}
			f->ws_close_rcvd = true;
			if (len >= 2) {
				code = ((unsigned char)p[0] << 8) |
					(unsigned char)p[1];
				f->ws_close_reason_len = len - 2;
				if (f->ws_close_reason_len >
				    sizeof(f->ws_close_reason)) {
					f->ws_close_reason_len =
						sizeof(f->ws_close_reason);
				}
				memcpy(f->ws_close_reason, p + 2,
				       f->ws_close_reason_len);
			} else {
				code = 1005;	/* none given */
			}
			f->ws_close_code = code;
			/* answer with the same code */
			wsf_ws_queue_close(f, (code == 1005) ? 0 : code,
					   NULL, 0);
			return true;
		case 9:	/* ping */
			if (!f->ws_close_sent) {
				wsf_ws_queue(f, 10, p, len);
			}
			return true;
		case 10: /* pong */
			return true;
		default:
			wsf_ws_fail(f, 1002, "unknown control opcode");
			return false;
		}
	}

	if (f->ws_close_rcvd) {
		return true;	/* nothing counts after a close */
	}
	if (op == 0) {
		if (f->ws_msg_op == 0) {
			wsf_ws_fail(f, 1002, "continuation of nothing");
			return false;
		}
	} else if (op == 1 || op == 2) {
		if (f->ws_msg_op != 0) {
			wsf_ws_fail(f, 1002, "new message inside another");
			return false;
		}
		f->ws_msg_op = op;
		f->ws_msg.len = 0;
	} else {
		wsf_ws_fail(f, 1002, "unknown data opcode");
		return false;
	}
	if (f->ws_msg.len + len > WSF_WS_MAX_MESSAGE) {
		wsf_ws_fail(f, 1009, "message too big");
		return false;
	}
	if (len > 0) {
		wsf_buf_add(&f->ws_msg, p, len);
		if (f->ws_msg.failed) {
			wsf_ws_fail(f, 1011, "out of memory");
			return false;
		}
	}
	if (fin) {
		op = f->ws_msg_op;
		f->ws_msg_op = 0;
		wsf_ws_report(f, (op == 1) ? WSOCK_WS_TEXT : WSOCK_WS_BINARY,
			      f->ws_msg.data != NULL ? f->ws_msg.data : "",
			      f->ws_msg.len, 0, false);
		f->ws_msg.len = 0;
		/* don't keep a big buffer for small messages */
		if (f->ws_msg.size > 65536) {
			wsf_buf_free(&f->ws_msg);
		}
	}
	return f->state == WSF_WS;
}

/** Received bytes while open. Returns false if the connection ended. */
static bool wsf_ws_bytes(struct wsock_fetch *f, const char *data,
			 size_t len)
{
	const unsigned char *b;
	size_t avail;
	size_t hl;
	unsigned long plen;
	size_t used = 0;
	bool ok = true;

	wsf_buf_add(&f->ws_in, data, len);
	if (f->ws_in.failed) {
		wsf_ws_fail(f, 1011, "out of memory");
		return false;
	}
	while (ok && f->state == WSF_WS) {
		b = (const unsigned char *)f->ws_in.data + used;
		avail = f->ws_in.len - used;
		if (avail < 2) {
			break;
		}
		if ((b[0] & 0x70) != 0) {
			wsf_ws_fail(f, 1002, "reserved bits set");
			return false;
		}
		if ((b[1] & 0x80) != 0) {
			wsf_ws_fail(f, 1002, "masked frame from the server");
			return false;
		}
		plen = b[1] & 0x7f;
		hl = 2;
		if (plen == 126) {
			if (avail < 4) {
				break;
			}
			plen = ((unsigned long)b[2] << 8) | b[3];
			hl = 4;
		} else if (plen == 127) {
			if (avail < 10) {
				break;
			}
			if (b[2] | b[3] | b[4] | b[5] || b[6] > 0x7f) {
				wsf_ws_fail(f, 1009, "frame too big");
				return false;
			}
			plen = ((unsigned long)b[6] << 24) |
				((unsigned long)b[7] << 16) |
				((unsigned long)b[8] << 8) | b[9];
			hl = 10;
		}
		if (plen > WSF_WS_MAX_MESSAGE) {
			wsf_ws_fail(f, 1009, "frame too big");
			return false;
		}
		if (avail < hl + plen) {
			break;
		}
		ok = wsf_ws_frame(f, (b[0] & 0x80) != 0, b[0] & 0x0f,
				  (const char *)b + hl, plen);
		used += hl + plen;
	}
	if (f->state == WSF_WS || f->state == WSF_DONE) {
		if (used > 0 && f->ws_in.data != NULL) {
			memmove(f->ws_in.data, f->ws_in.data + used,
				f->ws_in.len - used);
			f->ws_in.len -= used;
		}
	}
	return ok && f->state == WSF_WS;
}

/** Send what is queued. Returns false if the connection ended. */
static bool wsf_ws_flush(struct wsock_fetch *f)
{
	int n;

	while (f->ws_out_sent < f->ws_out.len) {
		n = wsf_write(f, f->ws_out.data + f->ws_out_sent,
			      f->ws_out.len - f->ws_out_sent);
		if (n < 0) {
			wsf_ws_end(f, false, f->ws_close_rcvd ?
				   f->ws_close_code : 1006, false);
			return false;
		}
		if (n == 0) {
			break;
		}
		f->ws_out_sent += n;
	}
	if (f->ws_out_sent == f->ws_out.len) {
		f->ws_out.len = 0;
		f->ws_out_sent = 0;
		if (f->ws_out.size > 65536) {
			wsf_buf_free(&f->ws_out);
		}
	}
	return true;
}

/** Progress for an open connection */
static void wsf_ws_step(struct wsock_fetch *f)
{
	if (!wsf_ws_flush(f)) {
		return;
	}
	if (!wsf_receive(f) || f->state != WSF_WS) {
		return;
	}
	if (!wsf_ws_flush(f)) {	/* pongs and close answers */
		return;
	}
	if (f->ws_close_sent && f->ws_close_rcvd && f->ws_out.len == 0 &&
	    (f->tls == NULL || !nstls_write_pending(f->tls))) {
		/* both close frames have gone by */
		wsf_ws_end(f, false, f->ws_close_code, true);
		return;
	}
	if (f->ws_close_sent &&
	    GetTickCount() - f->ws_close_at > WSF_WS_CLOSE_WAIT) {
		/* the server never answered our close */
		wsf_ws_end(f, false, 1006, false);
	}
}

static void wsf_ws_free_ctx(struct wsock_fetch *f)
{
	wsf_close(f);
	nsurl_unref(f->url);
	wsf_buf_free(&f->extra_headers);
	wsf_buf_free(&f->post_body);
	wsf_buf_free(&f->request);
	wsf_buf_free(&f->headers);
	wsf_buf_free(&f->tunnel);
	wsf_buf_free(&f->ws_out);
	wsf_buf_free(&f->ws_in);
	wsf_buf_free(&f->ws_msg);
	free(f->ws_protocols);
	free(f->ws_origin);
	free(f->post_type);
	free(f->location);
	free(f->realm);
	free(f);
}

static void wsf_ws_poll(void *p)
{
	struct wsock_fetch *todo = wsf_ws_ring;
	struct wsock_fetch *f;
	bool active = false;
	bool busy = false;

	/* a snapshot, as fetch_wsock_poll: connections opened by callbacks
	 * go into the new ring */
	wsf_ws_ring = NULL;
	while (todo != NULL) {
		f = todo;
		RING_REMOVE(todo, f);

		if (f->aborted && f->state != WSF_DONE) {
			/* closed while connecting */
			wsf_ws_end(f, true, 1006, false);
		}
		if (f->state != WSF_DONE) {
			wsf_step(f);
		}
		if (f->state == WSF_DONE) {
			wsf_close(f);
			if (f->ws_cb == NULL) {
				wsf_ws_free_ctx(f);
				continue;
			}
		} else {
			active = true;
			if (f->state != WSF_WS || f->ws_out.len > 0 ||
			    f->ws_close_sent) {
				busy = true;
			}
		}
		RING_INSERT(wsf_ws_ring, f);
	}
	if (active) {
		wsf_ws_schedule(busy ? 10 : 30);
	}
}

/* exported interface documented in content/fetchers/wsock.h */
struct wsock_ws *wsock_ws_open(struct nsurl *url, const char *protocols,
			       const char *origin, wsock_ws_cb cb, void *pw)
{
	struct wsock_fetch *f;
	struct wsf_buf key = { NULL, 0, 0, false };
	unsigned char nonce[16];
	lwc_string *scheme;
	nsurl *hurl;
	bool secure;
	WSADATA wsa;

	scheme = nsurl_get_component(url, NSURL_SCHEME);
	if (scheme == NULL) {
		return NULL;
	}
	if (strcasecmp(lwc_string_data(scheme), "ws") == 0) {
		secure = false;
	} else if (strcasecmp(lwc_string_data(scheme), "wss") == 0) {
		secure = true;
	} else {
		lwc_string_unref(scheme);
		return NULL;
	}
	lwc_string_unref(scheme);
	if (nsurl_replace_scheme(url, secure ? corestring_lwc_https :
				 corestring_lwc_http, &hurl) != NSERROR_OK) {
		return NULL;
	}

	f = calloc(1, sizeof(*f));
	if (f == NULL) {
		nsurl_unref(hurl);
		return NULL;
	}
	f->url = hurl;
	f->https = secure;
	f->sock = INVALID_SOCKET;
	f->is_ws = true;
	f->ws_cb = cb;
	f->ws_pw = pw;

	OSTLS_RandomBytes(nonce, sizeof(nonce));
	wsf_buf_base64(&key, (const char *)nonce, sizeof(nonce));
	if (key.failed || key.len >= sizeof(f->ws_key)) {
		wsf_buf_free(&key);
		wsf_ws_free_ctx(f);
		return NULL;
	}
	memcpy(f->ws_key, key.data, key.len + 1);
	wsf_buf_free(&key);

	if (protocols != NULL && protocols[0] != '\0') {
		f->ws_protocols = strdup(protocols);
	}
	if (origin != NULL && origin[0] != '\0') {
		f->ws_origin = strdup(origin);
	}

	/* a page from file: or about: may open the first connection */
	if (!wsf_ws_wsa) {
		if (WSAStartup(MAKEWORD(1, 1), &wsa) == 0) {
			wsf_ws_wsa = true;
		}
	}

	f->state = WSF_START;
	RING_INSERT(wsf_ws_ring, f);
	wsf_ws_schedule(0);
	return (struct wsock_ws *)f;
}

/* exported interface documented in content/fetchers/wsock.h */
bool wsock_ws_send(struct wsock_ws *ws, bool binary, const char *data,
		   size_t len)
{
	struct wsock_fetch *f = (struct wsock_fetch *)ws;

	if (f == NULL || f->state != WSF_WS || f->ws_close_sent) {
		return false;
	}
	wsf_ws_queue(f, binary ? 2 : 1, data, len);
	if (f->ws_out.failed) {
		return false;
	}
	wsf_ws_schedule(0);
	return true;
}

/* exported interface documented in content/fetchers/wsock.h */
void wsock_ws_close(struct wsock_ws *ws, int code, const char *reason,
		    size_t len)
{
	struct wsock_fetch *f = (struct wsock_fetch *)ws;

	if (f == NULL || f->state == WSF_DONE) {
		return;
	}
	if (f->state != WSF_WS) {
		/* not open yet: give up (the poll reports it) */
		f->aborted = true;
	} else {
		wsf_ws_queue_close(f, code, reason, len);
	}
	wsf_ws_schedule(0);
}

/* exported interface documented in content/fetchers/wsock.h */
unsigned long wsock_ws_buffered(struct wsock_ws *ws)
{
	struct wsock_fetch *f = (struct wsock_fetch *)ws;

	if (f == NULL) {
		return 0;
	}
	return (unsigned long)(f->ws_out.len - f->ws_out_sent);
}

/* exported interface documented in content/fetchers/wsock.h */
void wsock_ws_free(struct wsock_ws *ws)
{
	struct wsock_fetch *f = (struct wsock_fetch *)ws;

	if (f == NULL) {
		return;
	}
	f->ws_cb = NULL;
	if (f->state == WSF_WS) {
		/* going away: close, and let the poll drop it after */
		wsf_ws_queue_close(f, 1001, NULL, 0);
	} else if (f->state != WSF_DONE) {
		f->aborted = true;
	}
	wsf_ws_schedule(0);
}


/* ---- the fetcher operations -------------------------------------------------------- */

static bool fetch_wsock_initialise(lwc_string *scheme)
{
	WSADATA wsa;

	const char *bundle;
	int n;

	if (wsf_init_count++ == 0) {
		if (WSAStartup(MAKEWORD(1, 1), &wsa) != 0) {
			NSLOG(fetch, ERROR, ("WSAStartup failed"));
			wsf_init_count = 0;
			return false;
		}
		/* extra trusted certificates, as curl took them */
		bundle = nsoption_charp(ca_bundle);
		if (bundle != NULL && bundle[0] != '\0') {
			n = nstls_add_anchors_file(bundle);
			NSLOG(fetch, INFO, ("ca_bundle %s: %d certificates",
			      bundle, n));
		}
	}
	return true;
}

static void fetch_wsock_finalise(lwc_string *scheme)
{
	if (wsf_init_count > 0 && --wsf_init_count == 0) {
		wsf_pool_flush();
		WSACleanup();
	}
}

static bool fetch_wsock_can_fetch(const nsurl *url)
{
	return true;
}

#define WSF_METHOD_HEADER FETCH_METHOD_HEADER

/**
 * Take the method from an X-NetSurf-Method value (see content/fetch.h):
 * an HTTP token of capital letters, else it is ignored.
 */
static void wsf_set_method(struct wsock_fetch *f, const char *v)
{
	size_t n = 0;

	while (*v == ' ' || *v == '\t') {
		v++;
	}
	while (v[n] >= 'A' && v[n] <= 'Z' && n < sizeof(f->method) - 1) {
		n++;
	}
	if (n == 0 || (v[n] != '\0' && v[n] != ' ' && v[n] != '\t')) {
		return;
	}
	memcpy(f->method, v, n);
	f->method[n] = '\0';
}

static void *
fetch_wsock_setup(struct fetch *fetchh,
		  nsurl *url,
		  bool only_2xx,
		  bool downgrade_tls,
		  const char *post_urlenc,
		  const struct fetch_multipart_data *post_multipart,
		  const char **headers)
{
	struct wsock_fetch *f;
	int i;
	lwc_string *scheme;
	bool match = false;

	f = calloc(1, sizeof(*f));
	if (f == NULL) {
		return NULL;
	}
	f->fetchh = fetchh;
	f->url = nsurl_ref(url);
	f->only_2xx = only_2xx;
	f->sock = INVALID_SOCKET;
	f->state = WSF_QUEUED;

	scheme = nsurl_get_component(url, NSURL_SCHEME);
	if (scheme != NULL) {
		if (lwc_string_isequal(scheme, corestring_lwc_https,
				       &match) == lwc_error_ok && match) {
			f->https = true;
		}
		lwc_string_unref(scheme);
	}
	/* the core asks for this after a TLS failure: 1.2 only */
	f->tls_no13 = downgrade_tls;

	for (i = 0; headers[i] != NULL; i++) {
		/* fetch_start has no method parameter: scripts' requests
		 * name other methods with this pseudo-header, never sent */
		if (strncasecmp(headers[i], WSF_METHOD_HEADER,
				SLEN(WSF_METHOD_HEADER)) == 0) {
			wsf_set_method(f, headers[i] +
					SLEN(WSF_METHOD_HEADER));
			continue;
		}
		if (strncasecmp(headers[i], "Content-Type:", 13) == 0) {
			f->caller_type = true;
		}
		wsf_buf_str(&f->extra_headers, headers[i]);
		wsf_buf_add(&f->extra_headers, "\r\n", 2);
	}

	if (post_urlenc != NULL) {
		f->is_post = true;
		f->post_type = strdup("Content-Type: "
				      "application/x-www-form-urlencoded\r\n");
		wsf_buf_str(&f->post_body, post_urlenc);
		if (f->post_type == NULL) {
			f->post_body.failed = true;
		}
	} else if (post_multipart != NULL) {
		f->is_post = true;
		if (!wsf_build_multipart(f, post_multipart)) {
			f->post_body.failed = true;
		}
	}

	if (f->extra_headers.failed || f->post_body.failed) {
		nsurl_unref(f->url);
		wsf_buf_free(&f->extra_headers);
		wsf_buf_free(&f->post_body);
		free(f->post_type);
		free(f);
		return NULL;
	}

	RING_INSERT(wsf_ring, f);
	return f;
}

static bool fetch_wsock_start(void *vf)
{
	struct wsock_fetch *f = vf;

	/* nothing touches the network before the core starts the fetch,
	 * so its limits on fetches in progress hold */
	f->state = WSF_START;
	return true;
}

static void fetch_wsock_abort(void *vf)
{
	struct wsock_fetch *f = vf;

	/* the poll loop cleans up, so the context can't vanish under it */
	f->aborted = true;
}

static void fetch_wsock_free(void *vf)
{
	struct wsock_fetch *f = vf;

	wsf_close(f);
	nsurl_unref(f->url);
	wsf_buf_free(&f->extra_headers);
	wsf_buf_free(&f->post_body);
	wsf_buf_free(&f->request);
	wsf_buf_free(&f->headers);
	wsf_buf_free(&f->tunnel);
	free(f->post_type);
	free(f->location);
	free(f->realm);
	free(f);
}

static void fetch_wsock_poll(lwc_string *scheme)
{
	struct wsock_fetch *todo = wsf_ring;
	struct wsock_fetch *f;

	/* Work through a snapshot: fetches set up by callbacks go into the
	 * (new) ring and wait for the next poll, and a poll re-entered from
	 * a callback only sees fetches this one has finished with. */
	wsf_ring = NULL;
	wsf_pool_expire();
	while (todo != NULL) {
		f = todo;
		RING_REMOVE(todo, f);

		if (f->locked) {
			RING_INSERT(wsf_ring, f);
			continue;
		}
		if (!f->aborted) {
			wsf_step(f);
		}
		if (f->aborted || f->state == WSF_DONE) {
			/* a response read exactly to its end leaves the
			 * connection ready for the next request */
			if (f->reusable && f->sock != INVALID_SOCKET &&
			    (!f->https || (f->tls != NULL &&
					   nstls_status(f->tls) ==
					   NSTLS_OPEN &&
					   !nstls_write_pending(f->tls)))) {
				wsf_pool_put(f);
			}
			wsf_close(f);
			fetch_remove_from_queues(f->fetchh);
			fetch_free(f->fetchh);
			continue;
		}
		RING_INSERT(wsf_ring, f);
	}
}

/* The http registration's poll serves every fetch, https included. */
static void fetch_wsock_poll_https(lwc_string *scheme)
{
}

/* exported interface documented in content/fetchers/wsock.h */
nserror fetch_wsock_register(void)
{
	struct fetcher_operation_table fetcher_ops = { 0 };
	nserror res;

	fetcher_ops.initialise = fetch_wsock_initialise;
	fetcher_ops.acceptable = fetch_wsock_can_fetch;
	fetcher_ops.setup = fetch_wsock_setup;
	fetcher_ops.start = fetch_wsock_start;
	fetcher_ops.abort = fetch_wsock_abort;
	fetcher_ops.free = fetch_wsock_free;
	fetcher_ops.poll = fetch_wsock_poll;
	fetcher_ops.finalise = fetch_wsock_finalise;

	res = fetcher_add(lwc_string_ref(corestring_lwc_http), &fetcher_ops);
	if (res != NSERROR_OK) {
		return res;
	}
	/* https: the same fetcher over nstls (one ring serves both, so its
	 * poll only runs for the http registration) */
	fetcher_ops.poll = fetch_wsock_poll_https;
	return fetcher_add(lwc_string_ref(corestring_lwc_https), &fetcher_ops);
}

#endif /* WITH_WSOCK */
