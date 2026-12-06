/*
 * Web Workers (legacy-Windows port), included at the end of longboard_qjs.c
 * for its task, deadline and logging helpers.
 *
 * A worker is a plain QuickJS context (standard built-ins only, no DOM) in
 * the page's runtime, with the global scope of html5_worker.js.  It runs on
 * the browser's one thread: qjs_worker_pump(), called from
 * macsurf_qjs_pump_all() for each page context, starts it once the page
 * has given it its script (__nsWorkerStart), hands it the messages queued
 * for it, runs its due timers, and hands the page what it posted.  Values
 * cross as JS_WriteObject bytes (structured clone; transferred
 * ArrayBuffers are detached in the sender).  Promise jobs of both run in
 * the runtime's job queue, which the pump drains.  The page's workers go
 * with the page's context (qjs_worker_flush).
 */

#define QJS_WK_MAX 16
#define QJS_WK_TIMERS 32
#define QJS_WK_BATCH 16		/* messages each way per pump */
#define QJS_WK_BUDGET_MS 10000.0

struct qjs_wmsg {
	struct qjs_wmsg *next;
	uint8_t *buf;
	size_t len;
};

struct qjs_wtimer {
	int id;			/* 0: free */
	double due;
	double interval;	/* < 0: once */
	JSValue fn;
	JSValue args;		/* an array */
};

struct qjs_worker {
	int id;			/* 0: free slot */
	JSContext *page;
	JSContext *ctx;		/* NULL until started, and after it ends */
	char *src;		/* the script, until it is run */
	uint8_t *seed;		/* html5_worker.js's __nsInit argument */
	size_t seed_len;
	int shared;
	int closing;		/* close() called in the worker */
	int ended;		/* no more running: ended or failed */
	struct qjs_wmsg *in, *in_tail;		/* to the worker */
	struct qjs_wmsg *out, *out_tail;	/* to the page */
	struct qjs_wtimer timers[QJS_WK_TIMERS];
	int timer_next;
};

static struct qjs_worker s_wk[QJS_WK_MAX];
static int s_wk_next_id = 1;

static struct qjs_worker *qjs_wk_find(int id)
{
	int i;

	if (id <= 0)
		return NULL;
	for (i = 0; i < QJS_WK_MAX; i++)
		if (s_wk[i].id == id)
			return &s_wk[i];
	return NULL;
}

static void qjs_wk_queue(struct qjs_wmsg **head, struct qjs_wmsg **tail,
		struct qjs_wmsg *m)
{
	m->next = NULL;
	if (*tail != NULL)
		(*tail)->next = m;
	else
		*head = m;
	*tail = m;
}

static void qjs_wk_free_queue(JSContext *ctx, struct qjs_wmsg **head,
		struct qjs_wmsg **tail)
{
	struct qjs_wmsg *m = *head, *n;

	while (m != NULL) {
		n = m->next;
		js_free(ctx, m->buf);
		free(m);
		m = n;
	}
	*head = *tail = NULL;
}

/* serialise v in ctx; detach the ArrayBuffers in transfer afterwards */
static struct qjs_wmsg *qjs_wk_pack(JSContext *ctx, JSValueConst v,
		JSValueConst transfer)
{
	struct qjs_wmsg *m;
	uint8_t *buf;
	size_t len = 0;
	uint32_t n = 0, i;

	buf = JS_WriteObject(ctx, &len, v, JS_WRITE_OBJ_REFERENCE);
	if (buf == NULL)
		return NULL;	/* exception pending */
	m = malloc(sizeof *m);
	if (m == NULL) {
		js_free(ctx, buf);
		JS_ThrowOutOfMemory(ctx);
		return NULL;
	}
	m->buf = buf;
	m->len = len;
	m->next = NULL;
	if (JS_IsArray(transfer)) {
		JSValue l = JS_GetPropertyStr(ctx, transfer, "length");
		(void) JS_ToUint32(ctx, &n, l);
		JS_FreeValue(ctx, l);
		for (i = 0; i < n; i++) {
			JSValue ab = JS_GetPropertyUint32(ctx, transfer, i);
			size_t sz;
			if (JS_GetArrayBuffer(ctx, &sz, ab) != NULL)
				JS_DetachArrayBuffer(ctx, ab);
			else
				JS_FreeValue(ctx, JS_GetException(ctx));
			JS_FreeValue(ctx, ab);
		}
	}
	return m;
}

static void qjs_wk_log_exc(JSContext *ctx, const char *what)
{
	JSValue exc = JS_GetException(ctx);
	qjs_log_exc(ctx, exc, what, "worker");
	JS_FreeValue(ctx, exc);
}

/* an exception in the worker: its error event, then the page's */
static void qjs_wk_report(JSContext *ctx)
{
	JSValue exc = JS_GetException(ctx), gl, fn, r;

	gl = JS_GetGlobalObject(ctx);
	fn = JS_GetPropertyStr(ctx, gl, "__nsReport");
	if (JS_IsFunction(ctx, fn)) {
		r = JS_Call(ctx, fn, gl, 1, (JSValueConst *) &exc);
		if (JS_IsException(r))
			qjs_wk_log_exc(ctx, "worker report");
		JS_FreeValue(ctx, r);
	} else {
		qjs_log_exc(ctx, exc, "worker exc", "worker");
	}
	JS_FreeValue(ctx, fn);
	JS_FreeValue(ctx, gl);
	JS_FreeValue(ctx, exc);
}

static void qjs_wk_stop_ctx(struct qjs_worker *w)
{
	int i;

	if (w->ctx == NULL)
		return;
	for (i = 0; i < QJS_WK_TIMERS; i++) {
		if (w->timers[i].id != 0) {
			JS_FreeValue(w->ctx, w->timers[i].fn);
			JS_FreeValue(w->ctx, w->timers[i].args);
			w->timers[i].id = 0;
		}
	}
	qjs_wk_free_queue(w->ctx, &w->in, &w->in_tail);
#if defined(WITH_WASM3)
	qjs_wasm_flush(w->ctx);
#endif
	qjs_rejection_drop_ctx(w->ctx);
	JS_SetContextOpaque(w->ctx, NULL);
	JS_FreeContext(w->ctx);
	w->ctx = NULL;
	w->ended = 1;
}

static void qjs_wk_free(struct qjs_worker *w)
{
	qjs_wk_stop_ctx(w);
	/* queued bytes were allocated with the page's runtime allocator
	 * (js_malloc of either context), so the page context frees them */
	qjs_wk_free_queue(w->page, &w->in, &w->in_tail);
	qjs_wk_free_queue(w->page, &w->out, &w->out_tail);
	free(w->src);
	if (w->seed != NULL)
		js_free(w->page, w->seed);
	memset(w, 0, sizeof *w);
}

/* ---- natives in the worker ---- */

static struct qjs_worker *qjs_wk_self(JSContext *ctx)
{
	return (struct qjs_worker *) JS_GetContextOpaque(ctx);
}

/* __nsPost([kind, payload], transfer) */
static JSValue qjs_wk_post(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	struct qjs_worker *w = qjs_wk_self(ctx);
	struct qjs_wmsg *m;

	(void) this_val;
	if (w == NULL || argc < 1 || w->closing)
		return JS_UNDEFINED;
	m = qjs_wk_pack(ctx, argv[0], argc > 1 ? argv[1] : JS_UNDEFINED);
	if (m == NULL)
		return JS_EXCEPTION;
	qjs_wk_queue(&w->out, &w->out_tail, m);
	return JS_UNDEFINED;
}

static JSValue qjs_wk_close(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	struct qjs_worker *w = qjs_wk_self(ctx);

	(void) this_val; (void) argc; (void) argv;
	if (w != NULL)
		w->closing = 1;
	return JS_UNDEFINED;
}

/* __nsTimer(fn, ms, repeat, args) -> id */
static JSValue qjs_wk_timer(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	struct qjs_worker *w = qjs_wk_self(ctx);
	double ms = 0;
	int i;

	(void) this_val;
	if (w == NULL || argc < 4 || !JS_IsFunction(ctx, argv[0]))
		return JS_NewInt32(ctx, 0);
	(void) JS_ToFloat64(ctx, &ms, argv[1]);
	if (!(ms >= 0))
		ms = 0;
	for (i = 0; i < QJS_WK_TIMERS; i++)
		if (w->timers[i].id == 0)
			break;
	if (i == QJS_WK_TIMERS)
		return JS_ThrowRangeError(ctx, "too many worker timers");
	if (++w->timer_next <= 0)
		w->timer_next = 1;
	w->timers[i].id = w->timer_next;
	w->timers[i].due = macsurf_qjs_get_now() + ms;
	w->timers[i].interval = JS_ToBool(ctx, argv[2]) ?
		(ms < 4 ? 4 : ms) : -1;
	w->timers[i].fn = JS_DupValue(ctx, argv[0]);
	w->timers[i].args = JS_DupValue(ctx, argv[3]);
	return JS_NewInt32(ctx, w->timers[i].id);
}

static JSValue qjs_wk_clear_timer(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	struct qjs_worker *w = qjs_wk_self(ctx);
	int32_t id = 0;
	int i;

	(void) this_val;
	if (w == NULL || argc < 1)
		return JS_UNDEFINED;
	(void) JS_ToInt32(ctx, &id, argv[0]);
	for (i = 0; id > 0 && i < QJS_WK_TIMERS; i++) {
		if (w->timers[i].id == id) {
			JS_FreeValue(ctx, w->timers[i].fn);
			JS_FreeValue(ctx, w->timers[i].args);
			w->timers[i].id = 0;
		}
	}
	return JS_UNDEFINED;
}

static JSValue qjs_wk_log(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	const char *s;

	(void) this_val;
	if (argc < 1 || (s = JS_ToCString(ctx, argv[0])) == NULL)
		return JS_UNDEFINED;
	macsurf_debug_log_writef("LIFE worker console.%s", s);
	JS_FreeCString(ctx, s);
	return JS_UNDEFINED;
}

/* __nsClone(v): structuredClone */
static JSValue qjs_wk_clone(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	uint8_t *buf;
	size_t len = 0;
	JSValue r;

	(void) this_val;
	if (argc < 1)
		return JS_UNDEFINED;
	buf = JS_WriteObject(ctx, &len, argv[0], JS_WRITE_OBJ_REFERENCE);
	if (buf == NULL)
		return JS_EXCEPTION;
	r = JS_ReadObject(ctx, buf, len, JS_READ_OBJ_REFERENCE);
	js_free(ctx, buf);
	return r;
}

/* ---- natives in the page ---- */

/* __nsWorkerNew(url, shared) -> id: a slot; messages queue until Start */
static JSValue qjs_wk_new(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	int i;

	(void) this_val; (void) argc;
	for (i = 0; i < QJS_WK_MAX; i++)
		if (s_wk[i].id == 0)
			break;
	if (i == QJS_WK_MAX)
		return JS_ThrowRangeError(ctx,
				"too many workers (16 at a time here)");
	memset(&s_wk[i], 0, sizeof s_wk[i]);
	s_wk[i].id = s_wk_next_id++;
	if (s_wk_next_id <= 0)
		s_wk_next_id = 1;
	s_wk[i].page = ctx;
	s_wk[i].shared = argc > 1 && JS_ToBool(ctx, argv[1]);
	return JS_NewInt32(ctx, s_wk[i].id);
}

/* __nsWorkerStart(id, source, seed): it runs on the next pump */
static JSValue qjs_wk_start(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	int32_t id = 0;
	struct qjs_worker *w;
	const char *s;
	size_t len;

	(void) this_val;
	if (argc < 3)
		return JS_FALSE;
	(void) JS_ToInt32(ctx, &id, argv[0]);
	w = qjs_wk_find(id);
	if (w == NULL || w->page != ctx || w->src != NULL || w->ended)
		return JS_FALSE;
	s = JS_ToCStringLen(ctx, &len, argv[1]);
	if (s == NULL)
		return JS_EXCEPTION;
	w->src = malloc(len + 1);
	if (w->src != NULL) {
		memcpy(w->src, s, len);
		w->src[len] = 0;
	}
	JS_FreeCString(ctx, s);
	if (w->src == NULL)
		return JS_ThrowOutOfMemory(ctx);
	w->seed = JS_WriteObject(ctx, &w->seed_len, argv[2], 0);
	if (w->seed == NULL)
		return JS_EXCEPTION;
	qjs_port_pump_start();
	return JS_TRUE;
}

/* __nsWorkerSend(id, [kind, payload], transfer) */
static JSValue qjs_wk_send(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	int32_t id = 0;
	struct qjs_worker *w;
	struct qjs_wmsg *m;

	(void) this_val;
	if (argc < 2)
		return JS_UNDEFINED;
	(void) JS_ToInt32(ctx, &id, argv[0]);
	w = qjs_wk_find(id);
	if (w == NULL || w->page != ctx || w->ended)
		return JS_UNDEFINED;
	m = qjs_wk_pack(ctx, argv[1], argc > 2 ? argv[2] : JS_UNDEFINED);
	if (m == NULL)
		return JS_EXCEPTION;
	qjs_wk_queue(&w->in, &w->in_tail, m);
	return JS_UNDEFINED;
}

/* __nsWorkerEnd(id): terminate() */
static JSValue qjs_wk_end(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	int32_t id = 0;
	struct qjs_worker *w;

	(void) this_val;
	if (argc < 1)
		return JS_UNDEFINED;
	(void) JS_ToInt32(ctx, &id, argv[0]);
	w = qjs_wk_find(id);
	if (w != NULL && w->page == ctx)
		qjs_wk_free(w);
	return JS_UNDEFINED;
}

static void qjs_worker_install(JSContext *ctx, JSValue global)
{
	qjs_set_func(ctx, global, "__nsWorkerNew", qjs_wk_new, 2);
	qjs_set_func(ctx, global, "__nsWorkerStart", qjs_wk_start, 3);
	qjs_set_func(ctx, global, "__nsWorkerSend", qjs_wk_send, 3);
	qjs_set_func(ctx, global, "__nsWorkerEnd", qjs_wk_end, 1);
}

/* ---- the pump ---- */

static JSValue qjs_wk_call(JSContext *ctx, const char *name, int argc,
		JSValueConst *argv)
{
	JSValue gl = JS_GetGlobalObject(ctx), fn, r;
	double prevdl;

	fn = JS_GetPropertyStr(ctx, gl, name);
	if (!JS_IsFunction(ctx, fn)) {
		JS_FreeValue(ctx, fn);
		JS_FreeValue(ctx, gl);
		return JS_UNDEFINED;
	}
	prevdl = qjs_deadline_push(QJS_WK_BUDGET_MS);
	qjs_task_push(MACSURF_JS_TASK_TIMER);
	r = JS_Call(ctx, fn, gl, argc, argv);
	qjs_task_pop();
	qjs_deadline_pop(prevdl);
	JS_FreeValue(ctx, fn);
	JS_FreeValue(ctx, gl);
	return r;
}

/* make the context, run html5_worker.js, __nsInit(seed) and the script */
static void qjs_wk_begin(struct qjs_worker *w)
{
	JSContext *ctx;
	JSValue gl, r, seed;
	const char *pre;
	size_t plen = 0;
	double prevdl;

	ctx = JS_NewContext(JS_GetRuntime(w->page));
	if (ctx == NULL) {
		w->ended = 1;
		return;
	}
	w->ctx = ctx;
	JS_SetContextOpaque(ctx, w);
	gl = JS_GetGlobalObject(ctx);
	qjs_set_func(ctx, gl, "__nsPost", qjs_wk_post, 2);
	qjs_set_func(ctx, gl, "__nsClose", qjs_wk_close, 0);
	qjs_set_func(ctx, gl, "__nsTimer", qjs_wk_timer, 4);
	qjs_set_func(ctx, gl, "__nsClearTimer", qjs_wk_clear_timer, 1);
	qjs_set_func(ctx, gl, "__nsLog", qjs_wk_log, 1);
	qjs_set_func(ctx, gl, "__nsClone", qjs_wk_clone, 1);
	/* the lazy parts (IDNA for URL, text encodings) */
	qjs_set_func(ctx, gl, "__nsLazy", qjs_lazy_load, 1);
#if defined(WITH_WASM3)
	/* WebAssembly in workers too (port): natives now, html5_wasm.js after
	 * the worker scope */
	qjs_wasm_install(ctx, gl);
#endif
	JS_FreeValue(ctx, gl);

	pre = qjs_port_lazy_js("worker", &plen);
	prevdl = qjs_deadline_push(QJS_WK_BUDGET_MS);
	qjs_task_push(MACSURF_JS_TASK_TIMER);
	r = (pre != NULL) ? JS_Eval(ctx, pre, plen, "html5_worker.js",
			JS_EVAL_TYPE_GLOBAL) : JS_ThrowInternalError(ctx,
			"no worker scope");
	qjs_task_pop();
	qjs_deadline_pop(prevdl);
	if (JS_IsException(r)) {
		qjs_wk_log_exc(ctx, "worker scope");
		qjs_wk_stop_ctx(w);
		return;
	}
	JS_FreeValue(ctx, r);

	/* URL and URLSearchParams, the page's code (qjs_port.c url_js) */
	pre = qjs_port_lazy_js("url", &plen);
	if (pre != NULL) {
		r = JS_Eval(ctx, pre, plen, "<html5-url>", JS_EVAL_TYPE_GLOBAL);
		if (JS_IsException(r))
			qjs_wk_log_exc(ctx, "worker URL");
		JS_FreeValue(ctx, r);
	}

#if defined(WITH_WASM3)
	pre = qjs_port_lazy_js("wasm", &plen);
	if (pre != NULL) {
		r = JS_Eval(ctx, pre, plen, "html5_wasm.js", JS_EVAL_TYPE_GLOBAL);
		if (JS_IsException(r)) {
			qjs_wk_log_exc(ctx, "worker WebAssembly");
		}
		JS_FreeValue(ctx, r);
	}
#endif

	seed = JS_ReadObject(ctx, w->seed, w->seed_len, 0);
	js_free(w->page, w->seed);
	w->seed = NULL;
	if (JS_IsException(seed)) {
		qjs_wk_log_exc(ctx, "worker seed");
		qjs_wk_stop_ctx(w);
		return;
	}
	r = qjs_wk_call(ctx, "__nsInit", 1, (JSValueConst *) &seed);
	JS_FreeValue(ctx, seed);
	if (JS_IsException(r))
		qjs_wk_report(ctx);
	JS_FreeValue(ctx, r);

	prevdl = qjs_deadline_push(QJS_WK_BUDGET_MS);
	qjs_task_push(MACSURF_JS_TASK_TIMER);
	{
		/* the script's URL names it in errors and stacks */
		const char *url;
		JSValue gl2 = JS_GetGlobalObject(ctx), loc, href;
		loc = JS_GetPropertyStr(ctx, gl2, "location");
		href = JS_GetPropertyStr(ctx, loc, "href");
		url = JS_ToCString(ctx, href);
		r = JS_Eval(ctx, w->src, strlen(w->src),
				url != NULL ? url : "worker", JS_EVAL_TYPE_GLOBAL);
		if (url != NULL)
			JS_FreeCString(ctx, url);
		JS_FreeValue(ctx, href);
		JS_FreeValue(ctx, loc);
		JS_FreeValue(ctx, gl2);
	}
	qjs_task_pop();
	qjs_deadline_pop(prevdl);
	free(w->src);
	w->src = NULL;
	if (JS_IsException(r))
		qjs_wk_report(ctx);
	JS_FreeValue(ctx, r);
}

static void qjs_wk_run_timers(struct qjs_worker *w)
{
	double now = macsurf_qjs_get_now();
	int i, n = 0, a, len;
	int due[QJS_WK_TIMERS], ids[QJS_WK_TIMERS];

	for (i = 0; i < QJS_WK_TIMERS; i++) {
		if (w->timers[i].id != 0 && w->timers[i].due <= now) {
			due[n] = i;
			ids[n++] = w->timers[i].id;
		}
	}
	for (i = 0; i < n && w->ctx != NULL && !w->closing; i++) {
		struct qjs_wtimer *t = &w->timers[due[i]];
		JSContext *ctx = w->ctx;
		JSValue fn, args, r, gl, av[8];
		uint32_t cnt = 0;
		double prevdl;

		if (t->id != ids[i])
			continue;	/* cleared by an earlier one */
		fn = JS_DupValue(ctx, t->fn);
		args = JS_DupValue(ctx, t->args);
		if (t->interval >= 0) {
			t->due = macsurf_qjs_get_now() + t->interval;
		} else {
			JS_FreeValue(ctx, t->fn);
			JS_FreeValue(ctx, t->args);
			t->id = 0;
		}
		{
			JSValue l = JS_GetPropertyStr(ctx, args, "length");
			(void) JS_ToUint32(ctx, &cnt, l);
			JS_FreeValue(ctx, l);
		}
		len = cnt > 8 ? 8 : (int) cnt;
		for (a = 0; a < len; a++)
			av[a] = JS_GetPropertyUint32(ctx, args, a);
		gl = JS_GetGlobalObject(ctx);
		prevdl = qjs_deadline_push(QJS_WK_BUDGET_MS);
		qjs_task_push(MACSURF_JS_TASK_TIMER);
		r = JS_Call(ctx, fn, gl, len, av);
		qjs_task_pop();
		qjs_deadline_pop(prevdl);
		if (JS_IsException(r))
			qjs_wk_report(ctx);
		JS_FreeValue(ctx, r);
		JS_FreeValue(ctx, gl);
		for (a = 0; a < len; a++)
			JS_FreeValue(ctx, av[a]);
		JS_FreeValue(ctx, fn);
		JS_FreeValue(ctx, args);
	}
}

/* one pass for the workers of page context `page` */
static void qjs_worker_pump(JSContext *page)
{
	int i, k, id;
	struct qjs_worker *w;
	struct qjs_wmsg *m;
	JSValue v, r, av[2];

	for (i = 0; i < QJS_WK_MAX; i++) {
		w = &s_wk[i];
		if (w->id == 0 || w->page != page)
			continue;
		id = w->id;
		if (w->ctx == NULL && w->src != NULL && !w->ended)
			qjs_wk_begin(w);
		/* to the worker */
		for (k = 0; k < QJS_WK_BATCH && w->ctx != NULL && w->in != NULL &&
				!w->closing; k++) {
			m = w->in;
			w->in = m->next;
			if (w->in == NULL)
				w->in_tail = NULL;
			v = JS_ReadObject(w->ctx, m->buf, m->len,
					JS_READ_OBJ_REFERENCE);
			js_free(w->ctx, m->buf);
			free(m);
			if (JS_IsException(v)) {
				qjs_wk_log_exc(w->ctx, "worker message");
				continue;
			}
			r = qjs_wk_call(w->ctx, "__nsDeliver", 1,
					(JSValueConst *) &v);
			JS_FreeValue(w->ctx, v);
			if (JS_IsException(r))
				qjs_wk_report(w->ctx);
			JS_FreeValue(w->ctx, r);
		}
		if (w->ctx != NULL && !w->closing)
			qjs_wk_run_timers(w);
		if (w->closing && w->ctx != NULL)
			qjs_wk_stop_ctx(w);
		/* to the page; a listener may terminate the worker */
		for (k = 0; k < QJS_WK_BATCH && w->id == id && w->out != NULL;
				k++) {
			m = w->out;
			w->out = m->next;
			if (w->out == NULL)
				w->out_tail = NULL;
			v = JS_ReadObject(page, m->buf, m->len,
					JS_READ_OBJ_REFERENCE);
			js_free(page, m->buf);
			free(m);
			if (JS_IsException(v)) {
				qjs_wk_log_exc(page, "worker reply");
				continue;
			}
			av[0] = JS_NewInt32(page, id);
			av[1] = v;
			r = qjs_wk_call(page, "__nsWorkerDeliver", 2, av);
			JS_FreeValue(page, v);
			if (JS_IsException(r))
				qjs_wk_log_exc(page, "worker deliver");
			JS_FreeValue(page, r);
		}
		/* ended and everything it posted delivered: the slot goes */
		w = qjs_wk_find(id);
		if (w != NULL && w->ended && w->ctx == NULL && w->out == NULL)
			qjs_wk_free(w);
	}
}

/* the page context is going: its workers too */
static void qjs_worker_flush(JSContext *page)
{
	int i;

	for (i = 0; i < QJS_WK_MAX; i++)
		if (s_wk[i].id != 0 && s_wk[i].page == page)
			qjs_wk_free(&s_wk[i]);
}
