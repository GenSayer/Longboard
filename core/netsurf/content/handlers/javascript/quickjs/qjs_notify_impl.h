/*
 * Web Notifications for script (legacy-Windows port), included at the end
 * of longboard_qjs.c.  Permission is asked of the user once per origin and
 * kept for the session; the front end shows the notification
 * (javascript/notify.h) and reports clicks and closing, which the pump
 * hands to the page that made it (__nsNotifyEvent in html5_dom.js).
 */

#include "javascript/notify.h"

const struct ns_notify_table *ns_notify = NULL;

#define NTF_MAX 32
static struct { int id; JSContext *ctx; int ev; } s_ntf[NTF_MAX];
static int s_ntf_next = 1;
static struct { char origin[128]; int granted; } s_ntf_perm[16];
static int s_ntf_nperm = 0;

/* exported interface documented in javascript/notify.h */
void ns_notify_event(int id, bool clicked)
{
	int i;
	for (i = 0; i < NTF_MAX; i++)
		if (s_ntf[i].id == id)
			s_ntf[i].ev = clicked ? 1 : 2;
}

static int ntf_perm(const char *origin)
{
	int i;
	for (i = 0; i < s_ntf_nperm; i++)
		if (strcmp(s_ntf_perm[i].origin, origin) == 0)
			return s_ntf_perm[i].granted ? 1 : 2;
	return 0;
}

/* __nsNotify(op, ...): "perm" origin -> 0 default 1 granted 2 denied;
 * "ask" origin -> the same, asking first; "show" title body -> id or 0;
 * "close" id */
static JSValue qjs_notify(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	const char *op, *a = NULL, *b = NULL;
	JSValue r = JS_UNDEFINED;
	int i;

	(void) this_val;
	if (argc < 1 || (op = JS_ToCString(ctx, argv[0])) == NULL)
		return JS_UNDEFINED;
	if (argc > 1) a = JS_ToCString(ctx, argv[1]);
	if (argc > 2) b = JS_ToCString(ctx, argv[2]);
	if (strcmp(op, "perm") == 0 && a != NULL) {
		r = JS_NewInt32(ctx, ns_notify == NULL ? 2 : ntf_perm(a));
	} else if (strcmp(op, "ask") == 0 && a != NULL) {
		int p = ns_notify == NULL ? 2 : ntf_perm(a);
		if (p == 0) {
			p = ns_notify->ask(a) ? 1 : 2;
			if (s_ntf_nperm < 16 && strlen(a) < 128) {
				strcpy(s_ntf_perm[s_ntf_nperm].origin, a);
				s_ntf_perm[s_ntf_nperm++].granted = p == 1;
			}
		}
		r = JS_NewInt32(ctx, p);
	} else if (strcmp(op, "show") == 0 && a != NULL && b != NULL &&
			ns_notify != NULL) {
		for (i = 0; i < NTF_MAX; i++)
			if (s_ntf[i].id == 0)
				break;
		if (i < NTF_MAX && ns_notify->show(s_ntf_next, a, b)) {
			s_ntf[i].id = s_ntf_next;
			s_ntf[i].ctx = ctx;
			s_ntf[i].ev = 0;
			r = JS_NewInt32(ctx, s_ntf_next++);
		} else {
			r = JS_NewInt32(ctx, 0);
		}
	} else if (strcmp(op, "close") == 0 && argc > 1 && ns_notify != NULL) {
		int32_t id = 0;
		(void) JS_ToInt32(ctx, &id, argv[1]);
		for (i = 0; i < NTF_MAX; i++)
			if (s_ntf[i].id == id && s_ntf[i].ctx == ctx)
				ns_notify->close(id);
	}
	if (a != NULL) JS_FreeCString(ctx, a);
	if (b != NULL) JS_FreeCString(ctx, b);
	JS_FreeCString(ctx, op);
	return r;
}

/* __nsFullscreen(on) -> true if the window now shows only the page, full
 * screen (on), or is back to normal (the Fullscreen API in html5_dom.js;
 * javascript/fullscreen.h). Kept here with the other front-end link. */
static JSValue qjs_fullscreen_native(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	void *node = NULL;

	(void) this_val;
	if (argc < 1)
		return JS_FALSE;
	if (argc > 1 && JS_IsObject(argv[1]))
		node = qjs_get_node(argv[1]);
	return JS_NewBool(ctx, qjs_port_fullscreen(qjs_get_content_for_ctx(ctx),
			JS_ToBool(ctx, argv[0]) ? true : false, node));
}

/* __nsFullscreenElement(el or null): which element is :fullscreen */
static JSValue qjs_fullscreen_element(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	(void) this_val;
	qjs_port_fullscreen_element(qjs_get_content_for_ctx(ctx),
			(argc > 0 && JS_IsObject(argv[0])) ?
			qjs_get_node(argv[0]) : NULL);
	return JS_UNDEFINED;
}

/* __nsUserActive() -> whether a user's event (click, key) is being
 * handled now: what the Fullscreen API asks before taking the screen */
static JSValue qjs_user_active(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	(void) this_val; (void) argc; (void) argv;
	return JS_NewBool(ctx, g_qjs_task_kind == MACSURF_JS_TASK_EVENT);
}

/* ---- Content Security Policy (html/csp.h), the script side ----
 * __nsCspCheck(directive, url) -> may script load url (Worker scripts);
 * __nsCspEval(wasm) -> may it compile strings (the lock in html5_dom.js
 * asks at each eval); violations go to __nsCspViolation from the pump. */
static JSValue qjs_csp_check(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	static const struct { const char *name; int d; } dirs[] = {
		{ "worker-src", CSP_WORKER_SRC },
		{ "connect-src", CSP_CONNECT_SRC },
		{ "img-src", CSP_IMG_SRC },
		{ "media-src", CSP_MEDIA_SRC },
		{ "frame-src", CSP_FRAME_SRC },
		{ "script-src-elem", CSP_SCRIPT_SRC_ELEM },
		{ "manifest-src", CSP_MANIFEST_SRC }
	};
	struct csp *csp = qjs_port_csp(qjs_get_content_for_ctx(ctx));
	const char *dn, *us;
	nsurl *url = NULL;
	bool ok = true;
	size_t i;

	(void) this_val;
	if (csp == NULL || argc < 2)
		return JS_TRUE;
	dn = JS_ToCString(ctx, argv[0]);
	us = JS_ToCString(ctx, argv[1]);
	if (dn != NULL && us != NULL && nsurl_create(us, &url) == NSERROR_OK) {
		for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
			if (strcmp(dn, dirs[i].name) == 0) {
				ok = csp_allows_url(csp,
						(enum csp_directive) dirs[i].d,
						url, NULL, false);
				break;
			}
		}
		nsurl_unref(url);
	}
	if (dn != NULL) JS_FreeCString(ctx, dn);
	if (us != NULL) JS_FreeCString(ctx, us);
	return JS_NewBool(ctx, ok);
}

static JSValue qjs_csp_eval(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	struct csp *csp = qjs_port_csp(qjs_get_content_for_ctx(ctx));

	(void) this_val;
	if (csp == NULL)
		return JS_TRUE;
	return JS_NewBool(ctx, csp_allows_eval(csp,
			argc > 0 && JS_ToBool(ctx, argv[0])));
}

/* recorded violations, as securitypolicyviolation events in the page */
static void qjs_csp_pump(JSContext *ctx)
{
	struct csp *csp = qjs_port_csp(qjs_get_content_for_ctx(ctx));
	struct csp_violation v;
	JSValue o, r;
	int n = 0;

	while (csp != NULL && n++ < 32 && csp_next_violation(csp, &v)) {
		o = JS_NewObject(ctx);
		JS_SetPropertyStr(ctx, o, "effectiveDirective",
				JS_NewString(ctx, v.effective));
		JS_SetPropertyStr(ctx, o, "violatedDirective",
				JS_NewString(ctx, v.violated));
		JS_SetPropertyStr(ctx, o, "blockedURI",
				JS_NewString(ctx, v.blocked));
		JS_SetPropertyStr(ctx, o, "sample",
				JS_NewString(ctx, v.sample));
		JS_SetPropertyStr(ctx, o, "originalPolicy",
				JS_NewString(ctx, v.policy));
		JS_SetPropertyStr(ctx, o, "disposition",
				JS_NewString(ctx, v.report_only ? "report" :
						"enforce"));
		r = qjs_wk_call(ctx, "__nsCspViolation", 1, &o);
		if (JS_IsException(r))
			JS_FreeValue(ctx, JS_GetException(ctx));
		JS_FreeValue(ctx, r);
		JS_FreeValue(ctx, o);
	}
}

/* ---- other frames' windows (qjs_port.h), the script side ----
 * __nsFrameDepth() -> how many iframes deep this page is;
 * __nsFrameId(el) -> the serial number of iframe el's window, 0: none;
 * __nsFramePost(kind, el, json, targetOrigin, origin) -> queued (kind 0
 * parent, 1 top, 2 the page in iframe el); messages for this page go to
 * __nsFrameMessage (html5_dom.js) from the pump. */
static JSValue qjs_frame_depth(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	(void) this_val; (void) argc; (void) argv;
	return JS_NewInt32(ctx,
			qjs_port_frame_depth(qjs_get_content_for_ctx(ctx)));
}

static JSValue qjs_frame_id(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	dom_node *n = argc > 0 ? qjs_get_node(argv[0]) : NULL;

	(void) this_val;
	if (n == NULL)
		return JS_NewInt32(ctx, 0);
	return JS_NewFloat64(ctx, (double) qjs_port_frame_id(
			qjs_get_content_for_ctx(ctx), n));
}

static JSValue qjs_frame_post(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	int32_t kind = 0;
	dom_node *n;
	const char *data, *to, *from;
	bool ok = false;

	(void) this_val;
	if (argc < 5 || JS_ToInt32(ctx, &kind, argv[0]) != 0)
		return JS_FALSE;
	n = qjs_get_node(argv[1]);
	if (kind == 2 && n == NULL)
		return JS_FALSE;
	data = JS_ToCString(ctx, argv[2]);
	to = JS_ToCString(ctx, argv[3]);
	from = JS_ToCString(ctx, argv[4]);
	if (data != NULL && to != NULL && from != NULL)
		ok = qjs_port_frame_post(qjs_get_content_for_ctx(ctx),
				(int) kind, n, data, to, from);
	if (data != NULL) JS_FreeCString(ctx, data);
	if (to != NULL) JS_FreeCString(ctx, to);
	if (from != NULL) JS_FreeCString(ctx, from);
	return JS_NewBool(ctx, ok);
}

/* messages from other frames, as message events at the window */
static void qjs_frame_pump(JSContext *ctx)
{
	struct content *c = qjs_get_content_for_ctx(ctx);
	struct qjs_frame_msg m;
	JSValue av[5], r;
	unsigned long id;
	int n = 0;
	int i;

	/* messages first: what a frame posted while loading comes before
	 * its load event */
	while (n++ < 16 && qjs_port_frame_next(c, &m)) {
		av[0] = JS_NewString(ctx, m.data);
		av[1] = JS_NewString(ctx, m.origin);
		av[2] = JS_NewString(ctx, m.target_origin);
		av[3] = JS_NewBool(ctx, m.from_parent);
		av[4] = JS_NewFloat64(ctx, (double) m.source_id);
		qjs_port_frame_msg_free(&m);
		r = qjs_wk_call(ctx, "__nsFrameMessage", 5, av);
		if (JS_IsException(r))
			JS_FreeValue(ctx, JS_GetException(ctx));
		JS_FreeValue(ctx, r);
		for (i = 0; i < 5; i++)
			JS_FreeValue(ctx, av[i]);
	}

	/* iframes whose page finished loading: load at the element */
	n = 0;
	while (n++ < 16 && (id = qjs_port_frame_loaded(c)) != 0) {
		av[0] = JS_NewFloat64(ctx, (double) id);
		r = qjs_wk_call(ctx, "__nsFrameLoad", 1, av);
		if (JS_IsException(r))
			JS_FreeValue(ctx, JS_GetException(ctx));
		JS_FreeValue(ctx, r);
		JS_FreeValue(ctx, av[0]);
	}
}

/* __nsRemote(kind, el, json) -> the other frame's answer (JSON text), null
 * if there is no page there yet, false if it is of another origin. The
 * request runs synchronously in the other page's context, through its
 * __nsRemoteOp (html5_dom.js); only strings cross between the runtimes. */
static int s_remote_depth = 0;

static JSValue qjs_remote(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	struct jsthread *t;
	JSContext *tc;
	JSValue global, fn, av[3], r, res = JS_NULL;
	const char *req, *ans;
	int32_t kind = 0;
	bool denied = false;
	int rel = 3;
	unsigned long rel_id = 0;
	dom_node *n;

	(void) this_val;
	if (argc < 3 || JS_ToInt32(ctx, &kind, argv[0]) != 0)
		return JS_NULL;
	n = qjs_get_node(argv[1]);
	t = qjs_port_frame_peer(qjs_get_content_for_ctx(ctx), (int) kind, n,
			&denied, &rel, &rel_id);
	/* legacy-Windows port: the other frame's context must still be a live
	 * realm.  When an iframe navigates, js_destroyheap frees its old
	 * context while the old page (and its jsthread, whose ctx still points
	 * there) lives on until replaced; calling into it crashed (wpt
	 * hr-time/navigation-start-post-before-unload.html).  Only pointers are
	 * compared here, nothing in the freed context is read. */
	if (t == NULL || t->ctx == NULL || qjs_owner_for_ctx(t->ctx) == NULL)
		return denied ? JS_FALSE : JS_NULL;
	if (s_remote_depth >= 8)
		return JS_ThrowRangeError(ctx, "frames call each other too deep");
	req = JS_ToCString(ctx, argv[2]);
	if (req == NULL)
		return JS_EXCEPTION;

	tc = t->ctx;
	s_remote_depth++;
	global = JS_GetGlobalObject(tc);
	fn = JS_GetPropertyStr(tc, global, "__nsRemoteOp");
	if (JS_IsFunction(tc, fn)) {
		av[0] = JS_NewString(tc, req);
		av[1] = JS_NewInt32(tc, rel);
		av[2] = JS_NewFloat64(tc, (double) rel_id);
		r = JS_Call(tc, fn, JS_UNDEFINED, 3, av);
		if (JS_IsException(r)) {
			JS_FreeValue(tc, JS_GetException(tc));
		} else if ((ans = JS_ToCString(tc, r)) != NULL) {
			res = JS_NewString(ctx, ans);
			JS_FreeCString(tc, ans);
		}
		JS_FreeValue(tc, r);
		JS_FreeValue(tc, av[0]);
		JS_FreeValue(tc, av[1]);
		JS_FreeValue(tc, av[2]);
	}
	JS_FreeValue(tc, fn);
	JS_FreeValue(tc, global);
	s_remote_depth--;
	JS_FreeCString(ctx, req);
	return res;
}

/* __nsFrameWrite(el, html): what script wrote into iframe el's placeholder
 * blank document (html5_dom.js) is loaded in the frame */
static JSValue qjs_frame_write(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	dom_node *n;
	const char *s;
	size_t len;
	bool ok = false;

	(void) this_val;
	if (argc < 2 || (n = qjs_get_node(argv[0])) == NULL)
		return JS_FALSE;
	s = JS_ToCStringLen(ctx, &len, argv[1]);
	if (s == NULL)
		return JS_EXCEPTION;
	ok = qjs_port_frame_write(qjs_get_content_for_ctx(ctx), n, s, len);
	JS_FreeCString(ctx, s);
	return JS_NewBool(ctx, ok);
}

/* __nsFrameOrigin() -> the origin this page inherits from its parent, or
 * null (qjs_port_frame_origin) */
static JSValue qjs_frame_origin(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	char buf[300];

	(void) this_val; (void) argc; (void) argv;
	if (!qjs_port_frame_origin(qjs_get_content_for_ctx(ctx), buf,
			sizeof(buf)))
		return JS_NULL;
	return JS_NewString(ctx, buf);
}

static void qjs_notify_install(JSContext *ctx, JSValue global)
{
	qjs_set_func(ctx, global, "__nsFrameOrigin", qjs_frame_origin, 0);
	qjs_set_func(ctx, global, "__nsFrameWrite", qjs_frame_write, 2);
	qjs_set_func(ctx, global, "__nsRemote", qjs_remote, 3);
	qjs_set_func(ctx, global, "__nsFrameDepth", qjs_frame_depth, 0);
	qjs_set_func(ctx, global, "__nsFrameId", qjs_frame_id, 1);
	qjs_set_func(ctx, global, "__nsFramePost", qjs_frame_post, 5);
	qjs_set_func(ctx, global, "__nsNotify", qjs_notify, 3);
	qjs_set_func(ctx, global, "__nsFullscreen", qjs_fullscreen_native, 2);
	qjs_set_func(ctx, global, "__nsFullscreenElement",
			qjs_fullscreen_element, 1);
	qjs_set_func(ctx, global, "__nsUserActive", qjs_user_active, 0);
	qjs_set_func(ctx, global, "__nsCspCheck", qjs_csp_check, 2);
	qjs_set_func(ctx, global, "__nsCspEval", qjs_csp_eval, 1);
}

/* clicks and closings for page context ctx */
static void qjs_notify_pump(JSContext *ctx)
{
	int i;

	qjs_csp_pump(ctx);
	qjs_frame_pump(ctx);

	/* the user left fullscreen (Esc, F11): tell the page (html5_dom.js) */
	if (qjs_port_fullscreen_exited(qjs_get_content_for_ctx(ctx))) {
		JSValue r = qjs_wk_call(ctx, "__nsFsExit", 0, NULL);
		if (JS_IsException(r))
			JS_FreeValue(ctx, JS_GetException(ctx));
		JS_FreeValue(ctx, r);
	}
	for (i = 0; i < NTF_MAX; i++) {
		JSValue av[2], r;
		if (s_ntf[i].id == 0 || s_ntf[i].ctx != ctx || s_ntf[i].ev == 0)
			continue;
		av[0] = JS_NewInt32(ctx, s_ntf[i].id);
		av[1] = JS_NewBool(ctx, s_ntf[i].ev == 1);
		if (s_ntf[i].ev == 2)
			s_ntf[i].id = 0;	/* gone */
		else
			s_ntf[i].ev = 0;
		r = qjs_wk_call(ctx, "__nsNotifyEvent", 2, av);
		if (JS_IsException(r))
			JS_FreeValue(ctx, JS_GetException(ctx));
		JS_FreeValue(ctx, r);
	}
}

/* the page context is going: its notifications too */
static void qjs_notify_flush(JSContext *ctx)
{
	int i;
	for (i = 0; i < NTF_MAX; i++) {
		if (s_ntf[i].id != 0 && s_ntf[i].ctx == ctx) {
			if (ns_notify != NULL)
				ns_notify->close(s_ntf[i].id);
			s_ntf[i].id = 0;
		}
	}
}
