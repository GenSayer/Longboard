/*
 * qjs_port.c -- MacSurf's platform layer, as far as the QuickJS binding
 * uses it, on NetSurf (see qjs_port.h).
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 * Licensed under the GNU General Public License, version 2.
 */

#include <stdarg.h>
#include <float.h>
#ifdef _WIN32
/* lean: the full windows.h brings winsock.h, which clashes with the
 * winsock2.h that core's fetcher headers include */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nsutils/time.h>
#include <dom/dom.h>

#include "utils/log.h"
#include "netsurf/misc.h"
#include "desktop/gui_internal.h"
#include "content/handlers/html/private.h"
#include "netsurf/browser_window.h"
#include "netsurf/window.h"
#include "desktop/browser_private.h"
#include "desktop/browser_history.h"
#include "desktop/frames.h"
#include "utils/nsurl.h"
#include "content/hlcache.h"
#include "netsurf/content.h"
#include "utils/useragent.h"
#include "utils/nsoption.h"

#include "content/handlers/javascript/fullscreen.h"
#include "qjs_port.h"

/* ---- logging ------------------------------------------------------------ */

void macsurf_debug_log_write(const char *msg)
{
	if (msg != NULL) {
		NSLOG(dukky, VERBOSE, ("%s", msg));
	}
}

int macsurf_debug_log_enabled(void)
{
	return verbose_log ? 1 : 0;
}

void macsurf_debug_log_writef(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;

	/* nothing is written without -v / -V: skip the formatting */
	if (!verbose_log) {
		return;
	}
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	NSLOG(dukky, VERBOSE, ("%s", buf));
}

/* MacSurf's relayout position tracing: nothing to record here */
void macsurf_debug_log_reconv_flush(int on)
{
}

void macsurf_reconv_pos_set(const char *phase, long seq, long node_ix,
	const char *tag)
{
}

void macsurf_reconv_pos_flush(void)
{
}


/* ---- script diagnostics log (option js_diag_log) ------------------------
 * A plain file, one line per event, flushed at once so it survives a
 * crash or a killed process (the -V log is buffered and very noisy). */

static FILE *diag_fp = NULL;
static int diag_tried = 0;

int js_diag_enabled(void)
{
	const char *p = nsoption_charp(js_diag_log);

	return p != NULL && p[0] != '\0';
}

void js_diag_writef(const char *fmt, ...)
{
	static char buf[8192], last[8192];
	static unsigned long repeats = 0;
	uint64_t ms = 0;
	va_list ap;

	if (!js_diag_enabled())
		return;
	if (diag_fp == NULL) {
		if (diag_tried)
			return;
		diag_tried = 1;
		diag_fp = fopen(nsoption_charp(js_diag_log), "a");
		if (diag_fp == NULL)
			return;
		fputs("==== NetSurf script diagnostics\n", diag_fp);
	}
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	buf[sizeof(buf) - 1] = '\0';
	/* the same line again (an error in a loop, a stack under it) is
	 * counted, not written */
	if (strcmp(buf, last) == 0) {
		repeats++;
		return;
	}
	nsu_getmonotonic_ms(&ms);
	if (repeats > 0)
		fprintf(diag_fp, "[%lu]   (last line repeated %lu more times)\n",
				(unsigned long) ms, repeats);
	repeats = 0;
	strcpy(last, buf);
	fprintf(diag_fp, "[%lu] %s\n", (unsigned long) ms, buf);
	fflush(diag_fp);
}

/* ---- time ------------------------------------------------------------- */

double macsurf_monotonic_ms(void)
{
	uint64_t ms = 0;

	nsu_getmonotonic_ms(&ms);
	return (double)(int64_t)ms;
}

double macos9_micros(void)
{
	return macsurf_monotonic_ms() * 1000.0;
}


/* ---- scheduling ------------------------------------------------------ */

/*
 * MacSurf's scheduler can cancel everything scheduled for an owner (the
 * p argument) at once; core's cancels one (callback, p) pair at a time.
 * Callbacks go through a trampoline and a small table of what is
 * outstanding, so macos9_schedule_cancel_owner can find them all. As with
 * core's scheduler, scheduling an outstanding (callback, p) again moves it.
 */
struct qjs_sched {
	struct qjs_sched *next;
	void (*callback)(void *p);
	void *p;
};

static struct qjs_sched *qjs_sched_list = NULL;

static void qjs_sched_unlink(struct qjs_sched *e)
{
	struct qjs_sched **pp;

	for (pp = &qjs_sched_list; *pp != NULL; pp = &(*pp)->next) {
		if (*pp == e) {
			*pp = e->next;
			return;
		}
	}
}

static void qjs_sched_trampoline(void *v)
{
	struct qjs_sched *e = v;
	void (*callback)(void *p) = e->callback;
	void *p = e->p;

	qjs_sched_unlink(e);
	free(e);
	callback(p);
}

nserror macos9_schedule(int t, void (*callback)(void *p), void *p)
{
	struct qjs_sched *e;

	for (e = qjs_sched_list; e != NULL; e = e->next) {
		if (e->callback == callback && e->p == p) {
			break;
		}
	}
	if (t < 0) {
		/* cancel */
		if (e != NULL) {
			guit->misc->schedule(-1, qjs_sched_trampoline, e);
			qjs_sched_unlink(e);
			free(e);
		}
		return NSERROR_OK;
	}
	if (e == NULL) {
		e = malloc(sizeof(*e));
		if (e == NULL) {
			return NSERROR_NOMEM;
		}
		e->callback = callback;
		e->p = p;
		e->next = qjs_sched_list;
		qjs_sched_list = e;
	}
	return guit->misc->schedule(t, qjs_sched_trampoline, e);
}

void macos9_schedule_cancel_owner(void *p)
{
	struct qjs_sched *e = qjs_sched_list;
	struct qjs_sched *next;

	while (e != NULL) {
		next = e->next;
		if (e->p == p) {
			guit->misc->schedule(-1, qjs_sched_trampoline, e);
			qjs_sched_unlink(e);
			free(e);
		}
		e = next;
	}
}


/* ---- the timer pump ------------------------------------------------------ */

/*
 * MacSurf's event loop called macsurf_qjs_pump_all() on every pass, which
 * runs due setTimeout/setInterval callbacks and promise jobs. Here a core
 * scheduler tick does, every QJS_PUMP_MS while a heap exists, so any
 * frontend works unchanged.
 */
#define QJS_PUMP_MS 20

static bool qjs_pump_running = false;

static void qjs_pump_cb(void *p)
{
	if (!macsurf_qjs_have_heaps()) {
		qjs_pump_running = false;
		return;
	}
	macsurf_qjs_pump_all();
	guit->misc->schedule(QJS_PUMP_MS, qjs_pump_cb, NULL);
}

void qjs_port_pump_start(void)
{
	if (!qjs_pump_running) {
		qjs_pump_running = true;
		guit->misc->schedule(QJS_PUMP_MS, qjs_pump_cb, NULL);
	}
}


/* ---- identity ----------------------------------------------------------- */

const char *qjs_port_user_agent(struct content *c)
{
	const char *ua = NULL;
	lwc_string *host = NULL;

	/* the one the fetcher sent this page's host */
	if (c != NULL && macos9_content_is_live(c)) {
		host = nsurl_get_component(content_get_url(c), NSURL_HOST);
	}
	ua = user_agent_for_host(host != NULL ? lwc_string_data(host) : NULL);
	if (host != NULL) {
		lwc_string_unref(host);
	}
	return ua;
}


/* ---- the native stack ------------------------------------------------- */

size_t qjs_port_stack_room(void)
{
#ifdef _WIN32
	/* The stack is one reservation (netsurf.exe's /STACK); its base is
	 * the lowest address the stack can reach. VirtualQuery is there on
	 * NT 3.51 and Windows 95. */
	MEMORY_BASIC_INFORMATION mbi;
	char here;

	if (VirtualQuery(&here, &mbi, sizeof(mbi)) == sizeof(mbi) &&
			mbi.AllocationBase != NULL &&
			(char *) mbi.AllocationBase < &here) {
		return (size_t) (&here - (char *) mbi.AllocationBase);
	}
#endif
	return 0;
}


/* ---- floating point ----------------------------------------------------- */

void qjs_port_fpu_double(void)
{
#if (defined(_M_IX86) || defined(__i386__)) && defined(_PC_53)
	/* Windows starts a process with double precision, but nothing
	 * keeps it so: some Windows 9x display and printer drivers leave
	 * the x87 at single or extended precision, which changes the
	 * results of JavaScript arithmetic. Other CPUs have no such mode. */
	_controlfp(_PC_53, _MCW_PC);
#endif
}


/* ---- memory -------------------------------------------------------------- */

void *macsurf_try_alloc(size_t size)
{
	return malloc(size);
}

void *macsurf_try_realloc(void *ptr, size_t size)
{
	return realloc(ptr, size);
}

int macsurf_ptr_is_heap(const void *p)
{
	/* MacSurf checked the pointer lay in its application heap; there
	 * is no such check to make here */
	return p != NULL;
}


/* ---- contents and relayout ------------------------------------------- */

/*
 * MacSurf's content registry and relayout ("reconvert") scheduler, on
 * core's (content/handlers/html/reconvert.c). The binding only ever hands
 * these html contents; html_reconvert_is_live checks that one still exists
 * before it is touched. macos9_content_registry_epoch is
 * html_reconvert_epoch (qjs_port.h).
 */
int macos9_content_is_live(struct content *c)
{
	return c != NULL && html_reconvert_is_live(c);
}

void macos9_js_mark_dom_dirty_node(struct content *c, void *node, int kind)
{
	if (macos9_content_is_live(c)) {
		html_reconvert_mark((html_content *) c);
	}
}

void html_content_set_diag_context(struct content *c, unsigned long id,
	void *p)
{
}

/* ---- the browser window: viewport, scrolling, navigation -------------- */

static struct gui_window *port_gui_window(struct content *c)
{
	html_content *htmlc = (html_content *) c;

	if (!macos9_content_is_live(c) || htmlc->bw == NULL) {
		return NULL;
	}
	return htmlc->bw->window;
}

void qjs_port_viewport(struct content *c, int *w, int *h)
{
	struct gui_window *gw = port_gui_window(c);
	int vw = 0, vh = 0;

	if (gw != NULL) {
		(void) guit->window->get_dimensions(gw, &vw, &vh);
	}
	if ((vw <= 0 || vh <= 0) && macos9_content_is_live(c)) {
		vw = c->available_width;
		vh = c->available_height;
	}
	*w = vw;
	*h = vh;
}

void qjs_port_scroll(struct content *c, int *sx, int *sy)
{
	struct gui_window *gw = port_gui_window(c);

	*sx = 0;
	*sy = 0;
	if (gw != NULL && !guit->window->get_scroll(gw, sx, sy)) {
		*sx = 0;
		*sy = 0;
	}
}

/* the page's Content Security Policy (html/csp.h), or NULL */
struct csp *qjs_port_csp(struct content *c)
{
	if (c == NULL || !macos9_content_is_live(c))
		return NULL;
	return ((html_content *) c)->csp;
}

/* ---- messages between frames (qjs_port.h) ---- */

#define PORT_MSG_MAX 64

struct port_msg {
	struct port_msg *next;
	struct content *to;
	struct qjs_frame_msg m;
};
static struct port_msg *port_msgs = NULL;
static int port_msg_count = 0;

static char *port_strdup(const char *s)
{
	size_t n = strlen(s != NULL ? s : "") + 1;
	char *d = malloc(n);
	if (d != NULL)
		memcpy(d, s != NULL ? s : "", n);
	return d;
}

/** the html content shown in \a w, if it is one with a script heap */
static struct content *port_window_content(struct browser_window *w)
{
	struct content *c;

	if (w == NULL || w->current_content == NULL)
		return NULL;
	c = hlcache_handle_get_content(w->current_content);
	return macos9_content_is_live(c) ? c : NULL;
}

bool qjs_port_frame_origin(struct content *c, char *buf, size_t len)
{
	struct browser_window *w = browser_window_iframe_for_content(c);
	struct content *pc = NULL;
	lwc_string *scheme, *host, *port;
	int hops = 0;

	if (w == NULL || !w->iframe_srcdoc)
		return false;
	/* up to the first page with an origin of its own */
	while (w != NULL && w->iframe_srcdoc && hops++ < 16) {
		pc = port_window_content(w->parent);
		if (pc == NULL)
			return false;
		w = browser_window_iframe_for_content(pc);
	}
	scheme = nsurl_get_component(content_get_url(pc), NSURL_SCHEME);
	host = nsurl_get_component(content_get_url(pc), NSURL_HOST);
	port = nsurl_get_component(content_get_url(pc), NSURL_PORT);
	if (scheme != NULL && host != NULL)
		snprintf(buf, len, "%s://%s%s%s", lwc_string_data(scheme),
				lwc_string_data(host), port != NULL ? ":" : "",
				port != NULL ? lwc_string_data(port) : "");
	else
		snprintf(buf, len, "null");
	if (scheme != NULL) lwc_string_unref(scheme);
	if (host != NULL) lwc_string_unref(host);
	if (port != NULL) lwc_string_unref(port);
	return true;
}

int qjs_port_frame_depth(struct content *c)
{
	struct browser_window *w = browser_window_iframe_for_content(c);
	int d = 0;

	while (w != NULL && w->browser_window_type == BROWSER_WINDOW_IFRAME) {
		d++;
		w = w->parent;
	}
	return d;
}

unsigned long qjs_port_frame_id(struct content *c, void *node)
{
	struct browser_window *w;

	if (!macos9_content_is_live(c) || ((html_content *) c)->bw == NULL)
		return 0;
	w = browser_window_iframe_for_node(((html_content *) c)->bw, node);
	return w != NULL ? w->iframe_id : 0;
}

bool qjs_port_frame_post(struct content *c, int kind, void *node,
	const char *data, const char *target_origin, const char *origin)
{
	struct browser_window *w;
	struct content *to;
	struct port_msg *e, **pp;
	unsigned long source_id = 0;

	if (!macos9_content_is_live(c) || port_msg_count >= PORT_MSG_MAX)
		return false;

	if (kind == 2) {
		/* to the page in one of c's iframes */
		if (((html_content *) c)->bw == NULL)
			return false;
		w = browser_window_iframe_for_node(((html_content *) c)->bw,
				node);
		to = port_window_content(w);
	} else {
		/* to the parent, or the top page: climb to the iframe whose
		 * parent that is */
		w = browser_window_iframe_for_content(c);
		while (w != NULL && kind == 1 && w->parent != NULL &&
				w->parent->browser_window_type ==
				BROWSER_WINDOW_IFRAME)
			w = w->parent;
		if (w == NULL)
			return false;
		source_id = w->iframe_id;
		to = port_window_content(w->parent);
	}
	if (to == NULL)
		return false;

	e = calloc(1, sizeof(*e));
	if (e == NULL)
		return false;
	e->to = to;
	e->m.data = port_strdup(data);
	e->m.origin = port_strdup(origin);
	e->m.target_origin = port_strdup(target_origin);
	e->m.from_parent = (kind == 2);
	e->m.source_id = source_id;
	if (e->m.data == NULL || e->m.origin == NULL ||
			e->m.target_origin == NULL) {
		qjs_port_frame_msg_free(&e->m);
		free(e);
		return false;
	}
	for (pp = &port_msgs; *pp != NULL; pp = &(*pp)->next)
		;
	*pp = e;
	port_msg_count++;
	return true;
}

bool qjs_port_frame_next(struct content *c, struct qjs_frame_msg *m)
{
	struct port_msg *e, **pp = &port_msgs;

	while ((e = *pp) != NULL) {
		if (e->to == c || !macos9_content_is_live(e->to)) {
			*pp = e->next;
			port_msg_count--;
			if (e->to == c && macos9_content_is_live(c)) {
				*m = e->m;
				free(e);
				return true;
			}
			/* its page is gone */
			qjs_port_frame_msg_free(&e->m);
			free(e);
			continue;
		}
		pp = &e->next;
	}
	return false;
}

/* whether a and b have the same origin (scheme, host, port); data: URLs
 * have opaque origins, the same as nothing */
static bool port_same_origin(nsurl *a, nsurl *b)
{
	static const nsurl_component part[3] = {
		NSURL_SCHEME, NSURL_HOST, NSURL_PORT
	};
	lwc_string *x, *y;
	bool same = true;
	int i;

	for (i = 0; i < 3 && same; i++) {
		x = nsurl_get_component(a, part[i]);
		y = nsurl_get_component(b, part[i]);
		same = (x == y);	/* interned: equal strings, same pointer */
		if (i == 0 && x != NULL &&
				strcmp(lwc_string_data(x), "data") == 0)
			same = false;
		if (x != NULL) lwc_string_unref(x);
		if (y != NULL) lwc_string_unref(y);
	}
	return same;
}

/* whether iframe window w's page (fc, or its current one if NULL: a
 * frame's script runs while its page is still the loading one) has the
 * origin of its parent's page */
static bool port_frame_same_origin(struct browser_window *w,
		struct content *fc)
{
	struct content *pc = port_window_content(w->parent);
	lwc_string *scheme;
	bool about = false;

	if (fc == NULL)
		fc = port_window_content(w);
	if (fc == NULL || pc == NULL)
		return false;
	if (w->iframe_srcdoc)
		return true;
	/* about:blank has its parent's origin */
	scheme = nsurl_get_component(content_get_url(fc), NSURL_SCHEME);
	if (scheme != NULL) {
		about = strcmp(lwc_string_data(scheme), "about") == 0;
		lwc_string_unref(scheme);
	}
	return about || port_same_origin(content_get_url(fc),
			content_get_url(pc));
}

struct jsthread *qjs_port_frame_peer(struct content *c, int kind,
	void *node, bool *denied, int *rel, unsigned long *rel_id)
{
	struct browser_window *w, *v;
	struct content *to;

	*denied = false;
	*rel = 3;
	*rel_id = 0;
	if (!macos9_content_is_live(c))
		return NULL;

	if (kind == 2) {
		if (((html_content *) c)->bw == NULL)
			return NULL;
		w = browser_window_iframe_for_node(((html_content *) c)->bw,
				node);
		to = port_window_content(w);
		if (to == NULL)
			return NULL;
		if (!port_frame_same_origin(w, NULL)) {
			*denied = true;
			return NULL;
		}
		*rel = 0;
	} else {
		w = browser_window_iframe_for_content(c);
		if (w == NULL)
			return NULL;
		/* every page on the way up must share the origin */
		if (!port_frame_same_origin(w, c)) {
			*denied = true;
			return NULL;
		}
		*rel = 2;
		*rel_id = w->iframe_id;
		while (kind == 1 && w->parent != NULL &&
				w->parent->browser_window_type ==
				BROWSER_WINDOW_IFRAME) {
			v = w->parent;
			if (!port_frame_same_origin(v, NULL)) {
				*denied = true;
				return NULL;
			}
			w = v;
			*rel = 3;
		}
		to = port_window_content(w->parent);
		if (to == NULL)
			return NULL;
	}
	return ((html_content *) to)->jsthread;
}

bool qjs_port_frame_write(struct content *c, void *node, const char *html,
	size_t len)
{
	if (!macos9_content_is_live(c))
		return false;
	return html_iframe_written((html_content *) c, (dom_node *) node,
			html, len) == NSERROR_OK;
}

unsigned long qjs_port_frame_loaded(struct content *c)
{
	struct browser_window *bw;
	int i;

	if (!macos9_content_is_live(c) || ((html_content *) c)->bw == NULL)
		return 0;
	bw = ((html_content *) c)->bw;
	for (i = 0; i < bw->iframe_count; i++) {
		if (bw->iframes[i]->iframe_load_pending) {
			bw->iframes[i]->iframe_load_pending = false;
			return bw->iframes[i]->iframe_id;
		}
	}
	return 0;
}

void qjs_port_frame_msg_free(struct qjs_frame_msg *m)
{
	free(m->data);
	free(m->origin);
	free(m->target_origin);
	m->data = m->origin = m->target_origin = NULL;
}

/* the Fullscreen API's front end link (javascript/fullscreen.h) */
const struct ns_fullscreen_table *ns_fullscreen = NULL;

/* the browser window whose page the user took out of fullscreen */
static struct browser_window *port_fs_exited = NULL;

void ns_fullscreen_exited(struct browser_window *bw)
{
	port_fs_exited = bw;
}

bool qjs_port_fullscreen_exited(struct content *c)
{
	if (port_fs_exited == NULL || !macos9_content_is_live(c) ||
			((html_content *) c)->bw != port_fs_exited)
		return false;
	port_fs_exited = NULL;
	return true;
}

bool qjs_port_fullscreen(struct content *c, bool on, void *node)
{
	struct browser_window *bw;
	bool ok;

	if (ns_fullscreen == NULL || !macos9_content_is_live(c))
		return false;
	bw = ((html_content *) c)->bw;
	if (bw == NULL)
		return false;
	ok = ns_fullscreen->set(bw, on);
	/* :fullscreen (css/select.c); the page's style change restyles */
	((html_content *) c)->dyn.fullscreen = (ok && on) ?
			(dom_node *) node : NULL;
	return ok;
}

void qjs_port_fullscreen_element(struct content *c, void *node)
{
	if (macos9_content_is_live(c))
		((html_content *) c)->dyn.fullscreen = (dom_node *) node;
}

void qjs_port_scroll_to(struct content *c, int x, int y)
{
	struct gui_window *gw = port_gui_window(c);
	struct rect r;

	if (gw != NULL) {
		r.x0 = r.x1 = x;
		r.y0 = r.y1 = y;
		(void) guit->window->set_scroll(gw, &r);
	}
}

/*
 * Navigation waits for the scheduler: navigating from inside the script
 * would start replacing the page the script is running in. The last
 * request before the callback wins, as a later location assignment does.
 */
static struct {
	struct content *c;
	int op;
	int delta;
	nsurl *url;
} port_nav;

static void port_nav_cb(void *p)
{
	struct content *c = port_nav.c;
	nsurl *url = port_nav.url;
	int op = port_nav.op;
	int delta = port_nav.delta;
	struct browser_window *bw;

	port_nav.c = NULL;
	port_nav.url = NULL;

	if (macos9_content_is_live(c) &&
			(bw = ((html_content *) c)->bw) != NULL) {
		switch (op) {
		case QJS_NAV_URL:
			if (url != NULL) {
				(void) browser_window_navigate(bw, url,
					content_get_url(c), BW_NAVIGATE_HISTORY,
					NULL, NULL, NULL);
			}
			break;
		case QJS_NAV_RELOAD:
			(void) browser_window_reload(bw, false);
			break;
		case QJS_NAV_HISTORY:
			while (delta < 0 &&
				browser_window_history_back_available(bw)) {
				(void) browser_window_history_back(bw, false);
				delta++;
			}
			while (delta > 0 &&
				browser_window_history_forward_available(bw)) {
				(void) browser_window_history_forward(bw, false);
				delta--;
			}
			break;
		default:
			break;
		}
	}
	if (url != NULL) {
		nsurl_unref(url);
	}
}

void qjs_port_navigate(struct content *c, int op, const char *href,
	int delta)
{
	html_content *htmlc = (html_content *) c;
	nsurl *url = NULL;

	if (!macos9_content_is_live(c)) {
		return;
	}
	if (op == QJS_NAV_URL) {
		if (href == NULL || htmlc->base_url == NULL ||
				nsurl_join(htmlc->base_url, href, &url) !=
				NSERROR_OK) {
			return;
		}
	}

	if (port_nav.url != NULL) {
		nsurl_unref(port_nav.url);
	}
	port_nav.c = c;
	port_nav.op = op;
	port_nav.delta = delta;
	port_nav.url = url;
	(void) guit->misc->schedule(0, port_nav_cb, NULL);
}

/*
 * window.open. Opened from the scheduler, like navigation, with a few slots
 * so a page opening two tabs in one handler gets both.
 */
#define PORT_OPEN_SLOTS 4
static struct {
	struct content *c;
	nsurl *url;
	int tries;
} port_open_q[PORT_OPEN_SLOTS];

static void port_open_cb(void *p)
{
	int i;
	int again = 0;
	(void) p;
	for (i = 0; i < PORT_OPEN_SLOTS; i++) {
		struct content *c = port_open_q[i].c;
		nsurl *url = port_open_q[i].url;
		struct browser_window *bw;

		if (url == NULL) {
			continue;
		}
		if (!macos9_content_is_live(c)) {
			bw = NULL;
		} else if ((bw = ((html_content *) c)->bw) == NULL &&
				port_open_q[i].tries++ < 100) {
			/* a script run while the page is parsed: the
			 * page has no window until it opens */
			again = 1;
			continue;
		}
		port_open_q[i].c = NULL;
		port_open_q[i].url = NULL;
		if (bw != NULL) {
			(void) browser_window_create(BW_CREATE_HISTORY |
					BW_CREATE_TAB | BW_CREATE_FOREGROUND,
					url, content_get_url(c), bw, NULL);
		}
		nsurl_unref(url);
	}
	if (again) {
		(void) guit->misc->schedule(100, port_open_cb, NULL);
	}
}

int qjs_port_open(struct content *c, const char *href, int gesture)
{
	html_content *htmlc = (html_content *) c;
	nsurl *url = NULL;
	nserror err;
	int i;

	if (!macos9_content_is_live(c)) {
		return 0;
	}
	if (nsoption_bool(disable_popups) && !gesture) {
		NSLOG(dukky, INFO, ("pop-up blocked: %s", href));
		return 0;
	}
	if (href == NULL || href[0] == '\0') {
		err = nsurl_create("about:blank", &url);
	} else if (htmlc->base_url != NULL) {
		err = nsurl_join(htmlc->base_url, href, &url);
	} else {
		err = nsurl_create(href, &url);
	}
	if (err != NSERROR_OK) {
		return 0;
	}
	for (i = 0; i < PORT_OPEN_SLOTS; i++) {
		if (port_open_q[i].url == NULL) {
			port_open_q[i].c = c;
			port_open_q[i].url = url;
			port_open_q[i].tries = 0;
			(void) guit->misc->schedule(0, port_open_cb, NULL);
			return 1;
		}
	}
	nsurl_unref(url);
	return 0;
}

/* ---- html5_dom.js -------------------------------------------------------
 * js2c.py splits it into parts (one string of ~35 KB took MSVC 6 past its
 * compiler heap limit, C1076); they are joined once, on first use. */
#include "html5_dom_js.h"
#include "html5_streams_js.h"
#include "intl_en_js.h"
#include "html5_idb_js.h"
#include "html5_worker_js.h"
#include "html5_wasm_js.h"
#include "html5_idna_js.h"
#include "html5_enc_js.h"
#include "intl_loc_js.h"
#include "html5_xpath_js.h"
#include "html5_crypto_js.h"
#include "html5_canvas_js.h"
#include "html5_anim_js.h"

struct js_src {
	const char *const *parts;
	char *joined;
	size_t len;
};

static const char *js_src_get(struct js_src *s, size_t *len)
{
	size_t n = 0;
	int i;

	if (s->joined == NULL) {
		for (i = 0; s->parts[i] != NULL; i++)
			n += strlen(s->parts[i]);
		s->joined = malloc(n + 1);
		if (s->joined == NULL) {
			*len = 0;
			return "";
		}
		n = 0;
		for (i = 0; s->parts[i] != NULL; i++) {
			size_t l = strlen(s->parts[i]);
			memcpy(s->joined + n, s->parts[i], l);
			n += l;
		}
		s->joined[n] = '\0';
		s->len = n;
	}
	*len = s->len;
	return s->joined;
}

const char *qjs_port_html5_dom_js(size_t *len)
{
	static struct js_src s = { ns_html5_dom_js_parts, NULL, 0 };
	return js_src_get(&s, len);
}

/* URL and URLSearchParams for a worker (port): the page's own code, the
 * text between the url-begin and url-end marks in html5_dom.js, with the
 * few helpers it uses from there; not a second copy in the binary */
static const char *url_js(size_t *len)
{
	static char *s = NULL;
	static size_t n = 0;
	static const char head[] =
		"(function () {\nvar g = globalThis, D = Object.defineProperty;\n"
		"function method(o, name, f) {\n"
		"\tD(o, name, { value: f, writable: true, configurable: true });\n}\n"
		"function acc(o, name, get, set) {\n"
		"\tD(o, name, { get: get, set: set, configurable: true });\n}\n";
	static const char tail[] = "\n})();\n";
	size_t dl;
	const char *d, *a, *b;

	if (s == NULL) {
		d = qjs_port_html5_dom_js(&dl);
		a = strstr(d, "/*@url-begin*/");
		b = a ? strstr(a, "/*@url-end*/") : NULL;
		if (a == NULL || b == NULL) {
			*len = 0;
			return NULL;
		}
		n = (size_t)(b - a);
		s = malloc(sizeof head - 1 + n + sizeof tail);
		if (s == NULL) {
			*len = 0;
			return NULL;
		}
		memcpy(s, head, sizeof head - 1);
		memcpy(s + sizeof head - 1, a, n);
		memcpy(s + sizeof head - 1 + n, tail, sizeof tail);
		n += sizeof head - 1 + sizeof tail - 1;
	}
	*len = n;
	return s;
}

/* the parts html5_dom.js loads on first use, by name; NULL if unknown */
const char *qjs_port_lazy_js(const char *name, size_t *len)
{
	static struct js_src streams = { ns_html5_streams_js_parts, NULL, 0 };
	static struct js_src idb = { ns_html5_idb_js_parts, NULL, 0 };
	static struct js_src worker = { ns_html5_worker_js_parts, NULL, 0 };
	static struct js_src intl = { ns_intl_en_js_parts, NULL, 0 };
	static struct js_src idna = { ns_html5_idna_js_parts, NULL, 0 };
	static struct js_src enc = { ns_html5_enc_js_parts, NULL, 0 };
	static struct js_src intlloc = { ns_intl_loc_js_parts, NULL, 0 };
	static struct js_src wasm = { ns_html5_wasm_js_parts, NULL, 0 };
	static struct js_src xpath = { ns_html5_xpath_js_parts, NULL, 0 };
	static struct js_src crypto = { ns_html5_crypto_js_parts, NULL, 0 };
	static struct js_src canvas = { ns_html5_canvas_js_parts, NULL, 0 };
	static struct js_src anim = { ns_html5_anim_js_parts, NULL, 0 };

	if (strcmp(name, "streams") == 0) return js_src_get(&streams, len);
	if (strcmp(name, "idb") == 0) return js_src_get(&idb, len);
	if (strcmp(name, "worker") == 0) return js_src_get(&worker, len);
	if (strcmp(name, "intl") == 0) return js_src_get(&intl, len);
	if (strcmp(name, "idna") == 0) return js_src_get(&idna, len);
	if (strcmp(name, "enc") == 0) return js_src_get(&enc, len);
	if (strcmp(name, "intlloc") == 0) return js_src_get(&intlloc, len);
	if (strcmp(name, "wasm") == 0) return js_src_get(&wasm, len);
	if (strcmp(name, "xpath") == 0) return js_src_get(&xpath, len);
	if (strcmp(name, "crypto") == 0) return js_src_get(&crypto, len);
	if (strcmp(name, "canvas") == 0) return js_src_get(&canvas, len);
	if (strcmp(name, "anim") == 0) return js_src_get(&anim, len);
	if (strcmp(name, "url") == 0) return url_js(len);
	*len = 0;
	return NULL;
}

/* ---- images loaded for script: new Image(), <img> outside the page ----
 *
 * An <img> in the page is fetched by box construction (html/object.c),
 * which also fires its load and error. One that isn't in the page has no
 * box, so nothing fetched it and nothing ever fired: html5test.co's image
 * format tests (new Image(), then onload or onerror) waited forever.
 * These are fetched here as images, and fire load with the natural size
 * once decoded, or error for a failed fetch or a type we can't show.
 * A later src on the same element supersedes an earlier fetch.
 */
struct port_img {
	struct content *c;
	dom_node *node;
	hlcache_handle *h;
	int state;		/* 0 fetching, 1 finished, 2 superseded */
	int ok;			/* finished with an image, kept for drawImage */
	struct port_img *next;
};
static struct port_img *port_img_list = NULL;
static int port_img_sweep_due = 0;

/* release finished fetches: not from inside their own callback */
static void port_img_sweep(void *p)
{
	struct port_img **pp = &port_img_list, *f;
	int kept = 0;

	(void) p;
	port_img_sweep_due = 0;
	while ((f = *pp) != NULL) {
		/* a loaded image stays for canvas drawImage, while its page
		 * lives (the newest 32) */
		bool keep = f->state == 1 && f->ok && f->h != NULL &&
				macos9_content_is_live(f->c) && kept < 32;
		if (keep) {
			kept++;
			pp = &f->next;
		} else if (f->state != 0 || f->h == NULL) {
			*pp = f->next;
			if (f->h != NULL) {
				if (f->state == 2)
					(void) hlcache_handle_abort(f->h);
				(void) hlcache_handle_release(f->h);
			}
			dom_node_unref(f->node);
			free(f);
		} else {
			pp = &f->next;
		}
	}
}

static void port_img_finish(struct port_img *f, int ok, int w, int h)
{
	int fire = (f->state == 0);
	html_content *htmlc = (html_content *) f->c;

	f->state = 1;
	f->ok = ok;
	if (!port_img_sweep_due) {
		port_img_sweep_due = 1;
		(void) guit->misc->schedule(0, port_img_sweep, NULL);
	}
	if (fire && macos9_content_is_live(f->c) && htmlc->jsthread != NULL) {
		/* the outcome, as html/object.c keeps it, so the element
		 * put in the page later doesn't fire the same event again */
		static dom_string *key = NULL;
		void *old = NULL;

		void *state = ok ? (void *) 1 : (void *) 2;

		if (key != NULL || dom_string_create(
				(const uint8_t *) "__ns_img_load", 13, &key) ==
				DOM_NO_ERR) {
			/* and the other way round: put in the page before this
			 * fetch finished, the page's own fetch may have fired
			 * it already (Fathom's pixel removes itself on load,
			 * and the second load found no parent) */
			if (dom_node_get_user_data(f->node, key, &old) ==
					DOM_NO_ERR && old == state)
				return;
			(void) dom_node_set_user_data(f->node, key,
					state, NULL, &old);
		}
		js_fire_img_load(htmlc->jsthread, f->node, ok, w, h);
	}
}

static nserror port_img_cb(hlcache_handle *handle,
		const hlcache_event *event, void *pw)
{
	struct port_img *f = pw;

	(void) handle;
	switch (event->type) {
	case CONTENT_MSG_DONE:
		port_img_finish(f, 1, content_get_width(handle),
				content_get_height(handle));
		break;
	case CONTENT_MSG_ERROR:
		port_img_finish(f, 0, 0, 0);
		break;
	case CONTENT_MSG_GETTHREAD:
		*(event->data.jsthread) = NULL;
		break;
	case CONTENT_MSG_GETDIMS:
		*(event->data.getdims.viewport_width) = 0;
		*(event->data.getdims.viewport_height) = 0;
		break;
	default:
		break;
	}
	return NSERROR_OK;
}

int qjs_port_img_fetch(struct content *c, dom_node *node, const char *href)
{
	html_content *htmlc = (html_content *) c;
	struct port_img *f;
	nsurl *url = NULL;
	nserror err;

	if (!macos9_content_is_live(c) || node == NULL) {
		return 0;
	}
	for (f = port_img_list; f != NULL; f = f->next) {
		if (f->node == node && f->state == 0) {
			f->state = 2;
			if (!port_img_sweep_due) {
				port_img_sweep_due = 1;
				(void) guit->misc->schedule(0, port_img_sweep,
						NULL);
			}
		}
	}
	if (href == NULL || href[0] == '\0') {
		return 0;
	}
	if (htmlc->base_url != NULL) {
		err = nsurl_join(htmlc->base_url, href, &url);
	} else {
		err = nsurl_create(href, &url);
	}
	if (err != NSERROR_OK) {
		return 0;
	}
	f = calloc(1, sizeof(*f));
	if (f == NULL) {
		nsurl_unref(url);
		return 0;
	}
	f->c = c;
	f->node = dom_node_ref(node);
	f->next = port_img_list;
	port_img_list = f;
	err = hlcache_handle_retrieve(url, 0, content_get_url(c), NULL,
			port_img_cb, f, NULL, CONTENT_IMAGE, &f->h);
	nsurl_unref(url);
	if (err != NSERROR_OK) {
		f->h = NULL;
		port_img_finish(f, 0, 0, 0);
	}
	return 1;
}

/* the bitmap of an image fetched for script (canvas drawImage), or NULL */
struct bitmap *qjs_port_img_bitmap(dom_node *node)
{
	struct port_img *f;

	for (f = port_img_list; f != NULL; f = f->next)
		if (f->node == node && f->state == 1 && f->ok && f->h != NULL)
			return content_get_bitmap(f->h);
	return NULL;
}

const char *qjs_port_location(struct content *c)
{
	if (!macos9_content_is_live(c)) {
		return "about:blank";
	}
	return nsurl_access(content_get_url(c));
}

/* ---- document.title ---------------------------------------------------- */

void qjs_port_set_title(struct content *c, const char *title)
{
	html_content *htmlc = (html_content *) c;
	dom_string *ds = NULL;

	if (!macos9_content_is_live(c) || title == NULL) {
		return;
	}

	if (htmlc->title != NULL) {
		/* the <title> element's text, for the getter and the DOM */
		if (dom_string_create((const uint8_t *) title, strlen(title),
				&ds) == DOM_NO_ERR) {
			(void) dom_node_set_text_content(htmlc->title, ds);
			dom_string_unref(ds);
		}
	}
	/* and the window's. Core only stores a title (content__set_title);
	 * the window picks it up on its next reformat, so tell it now when
	 * this is the page it shows */
	if (content__set_title(c, title) && htmlc->bw != NULL &&
			htmlc->bw->window != NULL &&
			htmlc->bw->current_content != NULL &&
			hlcache_handle_get_content(htmlc->bw->current_content) ==
			c) {
		guit->window->set_title(htmlc->bw->window,
				content__get_title(c));
	}
}

char *qjs_port_get_title(struct content *c)
{
	html_content *htmlc = (html_content *) c;
	dom_string *ds = NULL;
	char *s = NULL;

	if (!macos9_content_is_live(c) || htmlc->title == NULL) {
		return NULL;
	}
	if (dom_node_get_text_content(htmlc->title, &ds) == DOM_NO_ERR &&
			ds != NULL) {
		s = malloc(dom_string_byte_length(ds) + 1);
		if (s != NULL) {
			memcpy(s, dom_string_data(ds),
					dom_string_byte_length(ds));
			s[dom_string_byte_length(ds)] = '\0';
		}
		dom_string_unref(ds);
	}
	return s;
}

/* Set while MacSurf's rebuild ran scripts' callbacks; core's runs none */
int macsurf_reconvert_in_progress = 0;

int macos9_reconvert_flush_now(void *cv)
{
	struct content *c = cv;

	if (!macos9_content_is_live(c)) {
		return 1;
	}
	return html_reconvert_flush((html_content *) c) ? 1 : 0;
}

int macos9_reconvert_pending_for(void *cv)
{
	struct content *c = cv;

	return macos9_content_is_live(c) &&
		((html_content *) c)->reconvert_pending;
}

void macos9_reconvert_js_task_complete_kind(unsigned long id, int kind)
{
	/* a script task that changed the DOM has ended: rebuild soon */
	html_reconvert_task_done();
}

int macsurf_html_tree_stable(struct content *c)
{
	return macos9_content_is_live(c) &&
		html_reconvert_tree_stable((html_content *) c);
}

/* relayout statistics, which the binding's audit reports */
void macos9_reconvert_sync_stats(long *f, long *d, long *us)
{
	*f = 0;
	*d = 0;
	*us = 0;
}

void macos9_reconvert_sync_reasons(long *nd, long *ac, long *pa, long *ip,
	long *bu, long *bz)
{
	*nd = 0;
	*ac = 0;
	*pa = 0;
	*ip = 0;
	*bu = 0;
	*bz = 0;
}

void macos9_reconvert_sync_reset(void)
{
}

void html_reconvert_phase_report(void)
{
}

void html_reconvert_phase_reset(void)
{
}

void html_script_tag_census_report(void)
{
}

void macsurf_profile_accum_js(long us)
{
}

/* MacSurf's libdom exposed the mutation-event semaphore for a
 * diagnostic log line; NetSurf's libdom keeps it private */
uint32_t _dom_document_dispatching_mutation(dom_document *doc)
{
	return 0;
}
