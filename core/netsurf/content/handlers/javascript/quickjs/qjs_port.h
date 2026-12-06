/*
 * qjs_port.h -- what the QuickJS binding (from MacSurf's
 * frontends/macos9/javascript, MacSurf 2.3) needs from MacSurf's platform
 * layer, provided on NetSurf by qjs_port.c. It stands in for MacSurf's
 * macos9.h, macsurf_debug.h, macsurf_debug_log.h, macos9_reconvert.h,
 * macsurf_timebase.h and longboard_diag.h.
 */
#ifndef NETSURF_QJS_PORT_H
#define NETSURF_QJS_PORT_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#include "utils/errors.h"
#include "content/handlers/javascript/js.h"
#include "longboard_diag.h" /* MacSurf diagnostics: types; functions are no-ops */

struct content;

/* ---- logging (MacSurf's debug log) -> NSLOG ---- */
void macsurf_debug_log_write(const char *msg);
void macsurf_debug_log_writef(const char *fmt, ...);
/* true when -v / -V logging is on (the log lines go somewhere) */
int macsurf_debug_log_enabled(void);
void macsurf_debug_log_reconv_flush(int on);
void macsurf_reconv_pos_set(const char *phase, long seq, long node_ix,
	const char *tag);
void macsurf_reconv_pos_flush(void);
#define MS_LOG(msg) do { macsurf_debug_log_write(msg); } while (0)

/* ---- time ---- */
double macsurf_monotonic_ms(void);
double macos9_micros(void);

/* ---- scheduling -> core's scheduler ---- */
nserror macos9_schedule(int t, void (*callback)(void *p), void *p);
void macos9_schedule_cancel_owner(void *p);

/* ---- the timer pump, on core's scheduler ---- */
void qjs_port_pump_start(void);
int macsurf_qjs_have_heaps(void);	/* longboard_qjs.c */
void macsurf_qjs_pump_all(void);	/* longboard_qjs.c */

/* ---- identity: core's User-Agent string ---- */
const char *qjs_port_user_agent(struct content *c);

/* ---- the native stack ---- */
/* bytes of stack left below the caller's frame (the main thread's
 * reservation, netsurf.exe's /STACK), or 0 if unknown */
size_t qjs_port_stack_room(void);
/* kept free below QuickJS's recursion guard for native frames */
#define QJS_PORT_STACK_MARGIN (1024UL * 1024UL)

/* ---- floating point ---- */
/* x87: double (53-bit) precision, as QuickJS's number code assumes */
void qjs_port_fpu_double(void);

/* ---- memory ---- */
void *macsurf_try_alloc(size_t size);
void *macsurf_try_realloc(void *ptr, size_t size);
int macsurf_ptr_is_heap(const void *p);

/* ---- contents and relayout (MacSurf's "reconvert") ---- */
enum macos9_dommut_kind {
	MACOS9_DOMMUT_UNKNOWN = 0,
	MACOS9_DOMMUT_SETATTRIBUTE,
	MACOS9_DOMMUT_REMOVEATTRIBUTE,
	MACOS9_DOMMUT_TEXTCONTENT,
	MACOS9_DOMMUT_INNERHTML,
	MACOS9_DOMMUT_APPENDCHILD,
	MACOS9_DOMMUT_REMOVECHILD,
	MACOS9_DOMMUT_INSERTBEFORE,
	MACOS9_DOMMUT_CHARDATA,
	MACOS9_DOMMUT_SETATTR_CLASS,
	MACOS9_DOMMUT_SETATTR_STYLE
};
int macos9_content_is_live(struct content *c);
/* bumped whenever an html content comes or goes (html/reconvert.c) */
#define macos9_content_registry_epoch html_reconvert_epoch
void macos9_js_mark_dom_dirty_node(struct content *c, void *node, int kind);
void html_content_set_diag_context(struct content *c, unsigned long id,
	void *p);

/* ---- the content's browser window ---- */
enum {
	QJS_NAV_URL = 1,	/* location.href = ..., location.assign */
	QJS_NAV_RELOAD,		/* location.reload */
	QJS_NAV_HISTORY		/* history.back/forward/go, by delta */
};
void qjs_port_viewport(struct content *c, int *w, int *h);
void qjs_port_scroll(struct content *c, int *sx, int *sy);
void qjs_port_scroll_to(struct content *c, int x, int y);
/* the window shows only the page, full screen (javascript/fullscreen.h) */
bool qjs_port_fullscreen(struct content *c, bool on, void *node);
/* which element matches :fullscreen now (NULL: none) */
void qjs_port_fullscreen_element(struct content *c, void *node);
/* the page's Content Security Policy (html/csp.h), or NULL */
struct csp;
struct csp *qjs_port_csp(struct content *c);
/* true (once) if the user took c's page out of fullscreen */
bool qjs_port_fullscreen_exited(struct content *c);
/* Messages between frames (window.parent/top, iframe.contentWindow). Each
 * page has its own heap, so a message is its JSON text; it is queued for
 * the receiving page's script pump. */
struct qjs_frame_msg {
	char *data;		/* JSON */
	char *origin;		/* the sender's origin */
	char *target_origin;	/* "*", "/" or a URL the receiver must match */
	bool from_parent;	/* else from one of the receiver's iframes */
	unsigned long source_id;	/* that iframe (qjs_port_frame_id) */
};
/* the origin c's page inherits from its parent (a srcdoc frame, or one
 * whose blank document script wrote), as "scheme://host[:port]" in buf;
 * false if it has its own */
bool qjs_port_frame_origin(struct content *c, char *buf, size_t len);
/* how many iframes deep c's page is (0: not in an iframe) */
int qjs_port_frame_depth(struct content *c);
/* the serial number of iframe element node's window in c's page, 0: none */
unsigned long qjs_port_frame_id(struct content *c, void *node);
/* queue a message from c: kind 0 to its parent, 1 to the top page, 2 to the
 * page in its iframe element node; false if there is no such page */
bool qjs_port_frame_post(struct content *c, int kind, void *node,
	const char *data, const char *target_origin, const char *origin);
/* take the next message for c (free it with qjs_port_frame_msg_free) */
bool qjs_port_frame_next(struct content *c, struct qjs_frame_msg *m);
void qjs_port_frame_msg_free(struct qjs_frame_msg *m);
/* the id (qjs_port_frame_id) of one of c's iframes whose page finished
 * loading since it was last asked, else 0 */
unsigned long qjs_port_frame_loaded(struct content *c);
/* Same-origin access into other frames (html5_dom.js's remote objects):
 * the script thread of c's parent (kind 0), top page (1) or the page in
 * its iframe element node (2). NULL with *denied false: no page there
 * (yet); with *denied true: a page of another origin. *rel tells how c
 * stands to it: 0 c is its parent, 2 c is its iframe number *rel_id,
 * 3 neither (a deeper frame). */
/* script wrote html into iframe element node's placeholder blank document:
 * load it in the frame (html_iframe_written) */
bool qjs_port_frame_write(struct content *c, void *node, const char *html,
	size_t len);
struct jsthread;
struct jsthread *qjs_port_frame_peer(struct content *c, int kind,
	void *node, bool *denied, int *rel, unsigned long *rel_id);
/* deferred to the scheduler; href is resolved against the base URL */
void qjs_port_navigate(struct content *c, int op, const char *href,
	int delta);
const char *qjs_port_location(struct content *c);
/* window.open: a new tab for href ("" is about:blank), from the scheduler.
 * 0 when pop-ups are blocked (the disable_popups option, outside a user
 * gesture) or the page is gone, else 1. */
int qjs_port_open(struct content *c, const char *href, int gesture);
/* fetch href as an image for an element outside the page (new Image()),
 * firing load or error on it from the fetch; supersedes an earlier one
 * for the same element. 0 if nothing was started. */
int qjs_port_img_fetch(struct content *c, struct dom_node *node,
	const char *href);

/* ---- document.title, through the <title> element ---- */
void qjs_port_set_title(struct content *c, const char *title);
/* the <title> element's text (malloc'd), or NULL if there is none */
char *qjs_port_get_title(struct content *c);

/* html5_dom.js's source (NUL-terminated) and its length */
const char *qjs_port_html5_dom_js(size_t *len);
/* a part html5_dom.js compiles on first use ("streams", "idb"), or NULL */
const char *qjs_port_lazy_js(const char *name, size_t *len);

/* ---- defined later in longboard_qjs.c, used before ---- */
int macsurf_qjs_event_type_live(const char *type);
/* load (ok) or error on an image fetched by qjs_port_img_fetch, after
 * setting its natural size, complete and the rest */
struct jsthread;
void js_fire_img_load(struct jsthread *thread, struct dom_node *node,
	int ok, int w, int h);

#endif
