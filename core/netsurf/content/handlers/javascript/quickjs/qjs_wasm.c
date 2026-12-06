/*
 * qjs_wasm.c - WebAssembly for QuickJS over wasm3 (netsurf-win9x port)
 *
 * The natives html5_dom.js builds the WebAssembly namespace on.  Handles
 * are plain numbers, except a compiled module's bytes, which live in a
 * small class object so the GC frees them with the WebAssembly.Module:
 *
 *   __wasmValidate(bytes)               true or false
 *   __wasmCompile(bytes)                [code, imports, exports]
 *   __wasmInstantiate(code, values)     [inst, [[name, kind, id], ...]]
 *   __wasmCall(func, args)              undefined, a value, or an array
 *   __wasmFuncInfo(func)                [number of arguments, index, has v128]
 *   __wasmMemory(inst, name, op, n)     op 0: buffer, 1: grow by n,
 *                                       2: [pages, maximum, shared, is64]
 *   __wasmGlobal(inst, name[, value])   get, or set when value is given;
 *                                       (inst, name, null, 1): [type, mutable]
 *   __wasmTable(inst, name, op, i, v)   op 0: length, 1: get, 2: set,
 *                                       3: grow by i filling with v,
 *                                       4: [element type, maximum, is64]
 *   __wasmNewMemory(ini, max, sh, is64) an instance exporting "memory"
 *   __wasmNewGlobal(type, mutable, v)   an instance exporting "global"
 *   __wasmNewTable(ini, max, type, v)   an instance exporting "table"
 *   __wasmNewTag(types)                 a tag id; types is an array of names
 *   __wasmTagTypes(tag)                 the tag's parameter types
 *   __wasmJSTag()                       the id of WebAssembly.JSTag
 *   __wasmSetHooks(wrap, classify, mk, suspendError)  html5_dom.js's helpers
 *   __wasmJspiStart(func, args)         JS Promise Integration: run func so
 *                                       that a suspending import may pause
 *                                       it: [0, result] when it finished,
 *                                       [1, call, promise] when it waits
 *   __wasmJspiResume(call, ok, value)   carry on with the promise's value (or
 *                                       throw its reason in); same answer
 *
 * imports are [module, name, kind, a, b] in wasm3's order (functions, then
 * tables, memories, globals, tags), which __wasmInstantiate's values follow;
 * a and b are [params, results] for a function, [type, mutable] for a
 * global, [element type] for a table, [shared, is64] for a memory and
 * [params] for a tag.  A value is a function for a function import (an
 * exported WebAssembly function is linked to directly), a tag id for a tag
 * import, or [inst, name] naming the exporting instance for a memory, table
 * or global.  Errors are thrown as Error objects whose name is
 * CompileError, LinkError or RuntimeError (or TypeError or RangeError),
 * which html5_dom.js re-throws as the WebAssembly class.
 *
 * Design:
 *   - One wasm3 runtime per realm (page), created on first use, holding
 *     every instance as a module named "__w<n>".  An import of a memory,
 *     table or global is satisfied by renaming it to the exporting
 *     instance's module, so wasm3's own linking shares the object.  A JS
 *     function import is a raw function (qw_trampoline) that converts the
 *     arguments and calls it.  Everything is freed with the realm
 *     (qjs_wasm_flush): wasm3 cannot unload one module from a runtime.
 *   - An ArrayBuffer over a linear memory points into wasm3's block.  The
 *     block moves when the memory grows, so after every call into wasm and
 *     before every call out of it each buffer is checked, and a stale one
 *     detached, as the JS API requires; no view can reach freed memory.  A
 *     shared memory's SharedArrayBuffer cannot be detached, so wasm3 keeps
 *     the blocks a shared memory grew out of until the runtime goes.
 *   - Exceptions cross both ways.  A JS exception thrown into wasm becomes
 *     a wasm exception: a WebAssembly.Exception with its own tag and
 *     payload, anything else with WebAssembly.JSTag and the value as an
 *     externref, so catch_all sees it.  A wasm exception that leaves wasm
 *     becomes the JS value again, or a WebAssembly.Exception.  A trap is
 *     never catchable by wasm, even after passing through JS (html5_dom.js
 *     remembers which RuntimeErrors were traps).
 *   - An externref is a handle into a per-realm table of JS values (0 is
 *     null), deduplicated by identity; the values live as long as the page.
 *   - A runaway loop is stopped by the script_timeout deadline QuickJS
 *     uses, checked from wasm3's yield hook (m3_SetYieldHook).
 *   - JS Promise Integration: WebAssembly.promising runs the export as a
 *     wasm3 suspendable call (m3_CallSuspendable, the port's addition, on
 *     wasm3's stack-switching continuations).  A WebAssembly.Suspending
 *     import calls its function and returns m3Err_hostSuspend, which
 *     unwinds the wasm frames into the call; the promise goes back to JS,
 *     and its outcome resumes the call.  With no promising call to suspend
 *     (none, or JS frames in between) the import throws SuspendError.
 *
 * Strict C89, like the rest of the port.  wasm3's internal headers define
 * `not`, `and` and `or` as macros, so they come last and this file uses
 * none of those words as names.
 */

#if defined(WITH_QUICKJS) && defined(WITH_WASM3)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quickjs.h"
#include "utils/nsoption.h"
#include "qjs_port.h"
#include "longboard_qjs.h"
#include "qjs_wasm.h"

#include "wasm3.h"
#include "m3_env.h"
#include "m3_compile.h"
#include "m3_validate.h"

#define QW_MAX_REALMS     32      /* pages and their workers */
#define QW_MAX_INSTANCES  256
#define QW_MAX_FUNCS      16384
#define QW_MAX_MEMS       64
#define QW_MAX_HOSTFN     8192
#define QW_MAX_TAGS       1024
#define QW_MAX_JSPI       256
#define QW_MAX_ARGS       64
/* externref handles a page may make before it is refused */
#define QW_MAX_EXTERN     (1L << 22)

/* wasm3's own call stack, per page; its native stack use is bounded too */
#define QW_STACK_BYTES    (1024L * 1024L)
/* every page's linear memories and tables together */
#define QW_MEMORY_LIMIT   ((u64)256 * 1024 * 1024)

typedef struct qw_realm qw_realm;

typedef struct qw_hostfn {
	qw_realm *realm;
	JSValue fn;
	int suspending;           /* a WebAssembly.Suspending import */
} qw_hostfn;

typedef struct qw_membuf {
	IM3Memory mem;
	JSValue ab;
	u8 *data;
	size_t len;
} qw_membuf;

struct qw_realm {
	JSContext *ctx;
	IM3Runtime rt;
	int ninst;
	IM3Module inst[QW_MAX_INSTANCES];
	u8 *instbytes[QW_MAX_INSTANCES];  /* modules point into these */
	char instname[QW_MAX_INSTANCES][12];
	int nfuncs;
	IM3Function funcs[QW_MAX_FUNCS];
	int nmems;
	qw_membuf mems[QW_MAX_MEMS];
	int nhost;
	qw_hostfn host[QW_MAX_HOSTFN];
	int ntags;
	IM3Tag tags[QW_MAX_TAGS];
	int jstag;                        /* tag id of WebAssembly.JSTag, 0 if none yet */
	/* externref handles: externs[h - 1]; hash holds h, 0 for empty */
	JSValue *externs;
	u32 nextern, capextern;
	u32 *hash;
	u32 hashcap;
	int pending;                      /* a JS exception is waiting */
	JSValue suspendPromise;           /* what the last suspending import gave */
	struct M3Continuation *jspi[QW_MAX_JSPI];   /* suspended promising calls */
};

static IM3Environment s_env = NULL;
static IM3Runtime s_valrt = NULL;           /* scratch for the validator */
static qw_realm *s_realms[QW_MAX_REALMS];
static JSClassID qw_code_class = 0;

/* each realm's helpers from html5_dom.js, set before any wasm runs, so kept
 * apart from the realms, which are made on first use:
 *   wrap(id)            the exported-function object for function id
 *   classify(e)         undefined for a trap, else [tag id, [values]]
 *   mkexc(tag, values)  a new WebAssembly.Exception */
#define QW_HOOK_WRAP      0
#define QW_HOOK_CLASSIFY  1
#define QW_HOOK_MKEXC     2
#define QW_HOOK_SUSPERR   3
#define QW_NHOOKS         4
static struct {
	JSContext *ctx;
	JSValue fn[QW_NHOOKS];
} s_hooks[QW_MAX_REALMS];

/* the slot, not the JSValue: returning the two-word JSValue struct by value
 * came out as something other than the function on MIPS (MSVC 4.x), so
 * callers use the stored value in place */
static JSValue *qw_get_hook(JSContext *ctx, int which)
{
	int i;
	for (i = 0; i < QW_MAX_REALMS; i++) {
		if (s_hooks[i].ctx == ctx) {
			return JS_IsFunction(ctx, s_hooks[i].fn[which]) ? &s_hooks[i].fn[which] : NULL;
		}
	}
	return NULL;
}

typedef struct qw_code {
	u8 *bytes;
	u32 len;
} qw_code;

/* ------------------------------------------------------------------ */
/* helpers                                                              */
/* ------------------------------------------------------------------ */

static JSValue qw_throw(JSContext *ctx, const char *kind, const char *msg,
		const char *detail)
{
	char buf[512];
	JSValue e = JS_NewError(ctx);
	if (detail != NULL && detail[0] != '\0') {
		snprintf(buf, sizeof(buf), "%s (%s)", msg, detail);
	} else {
		snprintf(buf, sizeof(buf), "%s", msg);
	}
	JS_SetPropertyStr(ctx, e, "name", JS_NewString(ctx, kind));
	JS_SetPropertyStr(ctx, e, "message", JS_NewString(ctx, buf));
	return JS_Throw(ctx, e);
}

static const char *qw_detail(IM3Runtime rt)
{
	M3ErrorInfo info;
	if (rt == NULL) return "";
	m3_GetErrorInfo(rt, &info);
	return info.message != NULL ? info.message : "";
}

/* a trap reads "[trap] ..." in wasm3 */
static const char *qw_trap_kind(M3Result r)
{
	if (r != NULL && strncmp(r, "[trap]", 6) == 0) return "RuntimeError";
	return "LinkError";
}

static qw_realm *qw_find_realm(JSContext *ctx)
{
	int i;
	for (i = 0; i < QW_MAX_REALMS; i++) {
		if (s_realms[i] != NULL && s_realms[i]->ctx == ctx) {
			return s_realms[i];
		}
	}
	return NULL;
}

static qw_realm *qw_get_realm(JSContext *ctx)
{
	int i;
	qw_realm *r = qw_find_realm(ctx);
	if (r != NULL) return r;
	for (i = 0; i < QW_MAX_REALMS; i++) {
		if (s_realms[i] == NULL) break;
	}
	if (i == QW_MAX_REALMS) {
		qw_throw(ctx, "RangeError", "too many pages using WebAssembly", NULL);
		return NULL;
	}
	r = (qw_realm *)calloc(1, sizeof(qw_realm));
	if (r == NULL) {
		JS_ThrowOutOfMemory(ctx);
		return NULL;
	}
	r->ctx = ctx;
	r->rt = m3_NewRuntime(s_env, QW_STACK_BYTES, NULL);
	if (r->rt == NULL) {
		free(r);
		JS_ThrowOutOfMemory(ctx);
		return NULL;
	}
	m3_SetResourceLimit(r->rt, c_m3Limit_MemoryBytes, QW_MEMORY_LIMIT);
	r->suspendPromise = JS_UNDEFINED;
	s_realms[i] = r;
	return r;
}

static int qw_get_bytes(JSContext *ctx, JSValueConst v, u8 **pbuf, size_t *plen)
{
	size_t len = 0;
	u8 *p = JS_GetUint8Array(ctx, &len, v);
	if (p == NULL) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		p = JS_GetArrayBuffer(ctx, &len, v);
	}
	if (p == NULL) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		qw_throw(ctx, "TypeError", "expected a BufferSource", NULL);
		return -1;
	}
	*pbuf = p;
	*plen = len;
	return 0;
}

static int qw_func_id(qw_realm *r, IM3Function f)
{
	int i;
	if (f == NULL) return 0;
	for (i = 0; i < r->nfuncs; i++) {
		if (r->funcs[i] == f) return i + 1;
	}
	if (r->nfuncs >= QW_MAX_FUNCS) return -1;
	r->funcs[r->nfuncs++] = f;
	return r->nfuncs;
}

static IM3Function qw_func(qw_realm *r, int id)
{
	if (r == NULL || id < 1 || id > r->nfuncs) return NULL;
	return r->funcs[id - 1];
}

static IM3Module qw_inst(qw_realm *r, int id)
{
	if (r == NULL || id < 1 || id > r->ninst) return NULL;
	return r->inst[id - 1];
}

static int qw_tag_id(qw_realm *r, IM3Tag t)
{
	int i;
	if (t == NULL) return 0;
	if (t->resolved != NULL) t = t->resolved;
	for (i = 0; i < r->ntags; i++) {
		if (r->tags[i] == t) return i + 1;
	}
	if (r->ntags >= QW_MAX_TAGS) return -1;
	r->tags[r->ntags++] = t;
	return r->ntags;
}

static IM3Tag qw_tag(qw_realm *r, int id)
{
	if (r == NULL || id < 1 || id > r->ntags) return NULL;
	return r->tags[id - 1];
}

static const char *qw_type_name(m3type_t t)
{
	switch (BaseTypeOf(t)) {
	case c_m3Type_i32: return "i32";
	case c_m3Type_i64: return "i64";
	case c_m3Type_f32: return "f32";
	case c_m3Type_f64: return "f64";
	case c_m3Type_v128: return "v128";
	case c_m3Type_funcref: return "anyfunc";
	case c_m3Type_externref: return "externref";
	case c_m3Type_exnref: return "exnref";
	}
	return "unknown";
}

static int qw_type_has_v128(IM3FuncType ft)
{
	u32 i, n = ft->numRets + ft->numArgs;
	for (i = 0; i < n; i++) {
		if (BaseTypeOf(ft->types[i]) == c_m3Type_v128) return 1;
	}
	return 0;
}

/* the module's export of that kind and name (wasm3 keeps its own finders
 * static); NULL when there is none */
static const M3Export *qw_find_export(IM3Module m, int kind, const char *name)
{
	u32 i;
	for (i = 0; i < m->numExports; i++) {
		const M3Export *e = &m->exports[i];
		if (e->kind == kind && strlen(name) == e->nameLength &&
		    memcmp(e->name, name, e->nameLength) == 0) {
			return e;
		}
	}
	return NULL;
}

static IM3Memory qw_export_memory(IM3Module m, const char *name)
{
	const M3Export *e = qw_find_export(m, d_externalKind_memory, name);
	return (e != NULL && e->index < m->numMemories) ? m->memories[e->index] : NULL;
}

static IM3Table qw_export_table(IM3Module m, const char *name)
{
	const M3Export *e = qw_find_export(m, d_externalKind_table, name);
	return (e != NULL && e->index < m->numTables) ? m->tables[e->index] : NULL;
}

static IM3Global qw_export_global(IM3Module m, const char *name)
{
	IM3Global g = m3_FindGlobal(m, name);
	while (g != NULL && g->resolved != NULL) g = g->resolved;
	return g;
}

/* ------------------------------------------------------------------ */
/* externref handles                                                    */
/* ------------------------------------------------------------------ */

/* identity for deduplication: the object or string pointer, or the value
 * of a primitive; other primitives (bigints, symbols) are not shared */
static int qw_ext_key(JSValueConst v, u32 *key)
{
	int tag = JS_VALUE_GET_TAG(v);
	if (JS_VALUE_HAS_REF_COUNT(v)) {
		*key = (u32)(uintptr_t)JS_VALUE_GET_PTR(v) ^ ((u32)tag << 24);
		return 1;
	}
	if (tag == JS_TAG_INT || tag == JS_TAG_BOOL || tag == JS_TAG_UNDEFINED) {
		*key = (u32)JS_VALUE_GET_INT(v) * 2654435761UL ^ ((u32)tag << 24);
		return 1;
	}
	return 0;
}

static int qw_ext_same(JSValueConst a, JSValueConst b)
{
	if (JS_VALUE_GET_TAG(a) != JS_VALUE_GET_TAG(b)) return 0;
	if (JS_VALUE_HAS_REF_COUNT(a)) return JS_VALUE_GET_PTR(a) == JS_VALUE_GET_PTR(b);
	return JS_VALUE_GET_INT(a) == JS_VALUE_GET_INT(b);
}

static int qw_ext_rehash(qw_realm *r, u32 cap)
{
	u32 *h = (u32 *)calloc(cap, sizeof(u32));
	u32 i, key;
	if (h == NULL) return -1;
	free(r->hash);
	r->hash = h;
	r->hashcap = cap;
	for (i = 0; i < r->nextern; i++) {
		if (qw_ext_key(r->externs[i], &key)) {
			u32 k = key & (cap - 1);
			while (h[k] != 0) k = (k + 1) & (cap - 1);
			h[k] = i + 1;
		}
	}
	return 0;
}

/* the handle for v, made if need be; 0 with an exception pending on failure */
static u32 qw_ext_handle(qw_realm *r, JSValueConst v)
{
	u32 key, k = 0;
	int keyed = qw_ext_key(v, &key);
	if (keyed && r->hashcap != 0) {
		k = key & (r->hashcap - 1);
		while (r->hash[k] != 0) {
			if (qw_ext_same(r->externs[r->hash[k] - 1], v)) return r->hash[k];
			k = (k + 1) & (r->hashcap - 1);
		}
	}
	if (r->nextern >= (u32)QW_MAX_EXTERN) {
		qw_throw(r->ctx, "RangeError", "too many externref values", NULL);
		return 0;
	}
	if (r->nextern == r->capextern) {
		u32 cap = r->capextern ? r->capextern * 2 : 256;
		JSValue *n = (JSValue *)realloc(r->externs, cap * sizeof(JSValue));
		if (n == NULL) {
			JS_ThrowOutOfMemory(r->ctx);
			return 0;
		}
		r->externs = n;
		r->capextern = cap;
	}
	r->externs[r->nextern++] = JS_DupValue(r->ctx, v);
	if (keyed) {
		if (r->hashcap == 0 || r->nextern * 2 > r->hashcap) {
			if (qw_ext_rehash(r, r->hashcap ? r->hashcap * 2 : 1024)) {
				return r->nextern;     /* found linearly next time; still correct */
			}
		} else {
			r->hash[k] = r->nextern;
		}
	}
	return r->nextern;
}

/* ------------------------------------------------------------------ */
/* linear memory buffers                                                */
/* ------------------------------------------------------------------ */

static void qw_mem_where(IM3Memory mem, u8 **pdata, size_t *plen)
{
	if (mem != NULL && mem->mallocated != NULL) {
		*pdata = (u8 *)(mem->mallocated + 1);
		*plen = mem->mallocated->length;
	} else {
		*pdata = NULL;
		*plen = 0;
	}
}

static void qw_drop_buffer(qw_realm *r, qw_membuf *b)
{
	/* a SharedArrayBuffer stays usable: its block is never freed early */
	if (!b->mem->isShared) JS_DetachArrayBuffer(r->ctx, b->ab);
	JS_FreeValue(r->ctx, b->ab);
	b->ab = JS_UNDEFINED;
}

/* detach every buffer whose memory moved or changed size */
static void qw_sync(qw_realm *r)
{
	int i;
	u8 *data;
	size_t len;
	for (i = 0; i < r->nmems; i++) {
		qw_membuf *b = &r->mems[i];
		if (JS_IsUndefined(b->ab)) continue;
		qw_mem_where(b->mem, &data, &len);
		if (data != b->data || len != b->len) qw_drop_buffer(r, b);
	}
}

static qw_membuf *qw_membuf_of(qw_realm *r, IM3Memory mem)
{
	int i;
	for (i = 0; i < r->nmems; i++) {
		if (r->mems[i].mem == mem) return &r->mems[i];
	}
	if (r->nmems >= QW_MAX_MEMS) return NULL;
	r->mems[r->nmems].mem = mem;
	r->mems[r->nmems].ab = JS_UNDEFINED;
	return &r->mems[r->nmems++];
}

static JSValue qw_mem_buffer(qw_realm *r, IM3Memory mem)
{
	qw_membuf *b = qw_membuf_of(r, mem);
	if (b == NULL) return qw_throw(r->ctx, "RangeError", "too many memories", NULL);
	qw_sync(r);
	if (JS_IsUndefined(b->ab)) {
		qw_mem_where(mem, &b->data, &b->len);
		if (b->data == NULL || b->len == 0) {
			static u8 empty[8];
			b->ab = mem->isShared
				? JS_NewArrayBuffer(r->ctx, empty, 0, 0, NULL, NULL, true)
				: JS_NewArrayBufferCopy(r->ctx, NULL, 0);
		} else {
			/* not managed by QuickJS: no realloc function, and a
			 * max_len of 0, which means not resizable */
			b->ab = JS_NewArrayBuffer(r->ctx, b->data, b->len,
					0, NULL, NULL, mem->isShared ? true : false);
		}
		if (JS_IsException(b->ab)) {
			b->ab = JS_UNDEFINED;
			return JS_EXCEPTION;
		}
	}
	return JS_DupValue(r->ctx, b->ab);
}

/* ------------------------------------------------------------------ */
/* value conversion                                                     */
/* ------------------------------------------------------------------ */

/* JS -> a wasm slot of type t; -1 with an exception pending on failure */
static int qw_to_wasm(qw_realm *r, JSValueConst v, m3type_t t, u64 *slot)
{
	JSContext *ctx = r->ctx;
	*slot = 0;
	switch (BaseTypeOf(t)) {
	case c_m3Type_i32: {
		int32_t x;
		if (JS_ToInt32(ctx, &x, v)) return -1;
		*(u32 *)slot = (u32)x;
		return 0;
	}
	case c_m3Type_i64: {
		int64_t x;
		if (JS_ToBigInt64(ctx, &x, v)) return -1;
		*slot = (u64)x;
		return 0;
	}
	case c_m3Type_f32: {
		double d;
		if (JS_ToFloat64(ctx, &d, v)) return -1;
		*(f32 *)slot = (f32)d;
		return 0;
	}
	case c_m3Type_f64: {
		double d;
		if (JS_ToFloat64(ctx, &d, v)) return -1;
		*(f64 *)slot = d;
		return 0;
	}
	case c_m3Type_externref: {
		u32 h;
		if (JS_IsNull(v)) return 0;
		h = qw_ext_handle(r, v);
		if (h == 0) return -1;
		*(uintptr_t *)slot = (uintptr_t)h;
		return 0;
	}
	case c_m3Type_funcref: {
		JSValue id;
		int32_t n = 0;
		if (JS_IsNull(v)) return 0;
		if (!JS_IsObject(v)) {
			qw_throw(ctx, "TypeError", "not an exported WebAssembly function", NULL);
			return -1;
		}
		id = JS_GetPropertyStr(ctx, v, "__wasmFunc");
		if (JS_IsNumber(id)) JS_ToInt32(ctx, &n, id);
		JS_FreeValue(ctx, id);
		if (qw_func(r, n) == NULL) {
			qw_throw(ctx, "TypeError", "not an exported WebAssembly function", NULL);
			return -1;
		}
		*(uintptr_t *)slot = (uintptr_t)qw_func(r, n);
		return 0;
	}
	}
	qw_throw(ctx, "TypeError", "type not usable from JavaScript", qw_type_name(t));
	return -1;
}

static JSValue qw_from_wasm(qw_realm *r, const u64 *slot, m3type_t t)
{
	JSContext *ctx = r->ctx;
	switch (BaseTypeOf(t)) {
	case c_m3Type_i32: return JS_NewInt32(ctx, *(const i32 *)slot);
	case c_m3Type_i64: return JS_NewBigInt64(ctx, (int64_t)*(const i64 *)slot);
	case c_m3Type_f32: return JS_NewFloat64(ctx, (double)*(const f32 *)slot);
	case c_m3Type_f64: return JS_NewFloat64(ctx, *(const f64 *)slot);
	case c_m3Type_externref: {
		uintptr_t h = *(const uintptr_t *)slot;
		if (h == 0 || h > (uintptr_t)r->nextern) return JS_NULL;
		return JS_DupValue(ctx, r->externs[h - 1]);
	}
	case c_m3Type_funcref: {
		IM3Function f = *(IM3Function const *)slot;
		JSValue *wrap;
		JSValue idv;
		int id;
		if (f == NULL) return JS_NULL;
		id = qw_func_id(r, f);
		if (id < 0) return qw_throw(ctx, "RangeError", "too many functions", NULL);
		/* the exported-function wrapper html5_dom.js registered */
		wrap = qw_get_hook(ctx, QW_HOOK_WRAP);
		if (wrap == NULL) return JS_NewInt32(ctx, id);
		idv = JS_NewInt32(ctx, id);
		return JS_Call(ctx, *wrap, JS_UNDEFINED, 1, &idv);
	}
	}
	return qw_throw(ctx, "TypeError", "type not usable from JavaScript", qw_type_name(t));
}

static JSValue qw_type_list(JSContext *ctx, IM3FuncType ft, int results)
{
	JSValue a = JS_NewArray(ctx);
	u32 i, n = results ? ft->numRets : ft->numArgs;
	for (i = 0; i < n; i++) {
		m3type_t t = results ? ft->types[i] : ft->types[ft->numRets + i];
		JS_SetPropertyUint32(ctx, a, i, JS_NewString(ctx, qw_type_name(t)));
	}
	return a;
}

/* ------------------------------------------------------------------ */
/* exceptions                                                           */
/* ------------------------------------------------------------------ */

static IM3Tag qw_jstag(qw_realm *r)
{
	IM3Tag t = NULL;
	if (r->jstag != 0) return qw_tag(r, r->jstag);
	if (m3_NewTag(r->rt, &t, "v(R)") != NULL || t == NULL) return NULL;
	r->jstag = qw_tag_id(r, t);
	return t;
}

/* The JS exception pending on the context goes on into wasm: as a wasm
 * exception wasm can catch, or, for a trap or an uncatchable error, as a
 * trap that unwinds to the JS that called in.  The result is what the raw
 * function returns. */
static const void *qw_throw_into_wasm(qw_realm *r)
{
	JSContext *ctx = r->ctx;
	JSValue exc = JS_GetException(ctx);
	JSValue *classify = qw_get_hook(ctx, QW_HOOK_CLASSIFY);
	JSValue res, vals;
	IM3Tag tag;
	int32_t tagid = 0;
	u32 i, n;
	u64 slots[QW_MAX_ARGS];
	const void *ptrs[QW_MAX_ARGS];
	M3Result m3r;

	if (JS_IsUncatchableError(exc) || classify == NULL) {
		JS_Throw(ctx, exc);
		r->pending = 1;
		return "JavaScript exception";
	}
	res = JS_Call(ctx, *classify, JS_UNDEFINED, 1, &exc);
	if (JS_IsException(res)) {
		JS_FreeValue(ctx, exc);
		r->pending = 1;
		return "JavaScript exception";
	}
	if (!JS_IsArray(res)) {
		JS_FreeValue(ctx, res);
		JS_Throw(ctx, exc);
		r->pending = 1;
		return "JavaScript exception";
	}
	{
		JSValue t = JS_GetPropertyUint32(ctx, res, 0);
		JS_ToInt32(ctx, &tagid, t);
		JS_FreeValue(ctx, t);
	}
	tag = qw_tag(r, tagid);
	if (tag == NULL && tagid == -1) tag = qw_jstag(r);
	if (tag == NULL) {
		JS_FreeValue(ctx, res);
		JS_Throw(ctx, exc);
		r->pending = 1;
		return "JavaScript exception";
	}
	n = m3_GetTagArgCount(tag);
	if (n > QW_MAX_ARGS) n = QW_MAX_ARGS;
	vals = JS_GetPropertyUint32(ctx, res, 1);
	for (i = 0; i < n; i++) {
		JSValue v = (tag == qw_tag(r, r->jstag)) ? JS_DupValue(ctx, exc)
			: JS_GetPropertyUint32(ctx, vals, i);
		int bad = JS_IsException(v) || qw_to_wasm(r, v, m3_GetTagArgType(tag, i), &slots[i]);
		JS_FreeValue(ctx, v);
		if (bad) {
			JS_FreeValue(ctx, vals);
			JS_FreeValue(ctx, res);
			JS_FreeValue(ctx, exc);
			r->pending = 1;
			return "JavaScript exception";
		}
		ptrs[i] = &slots[i];
	}
	JS_FreeValue(ctx, vals);
	JS_FreeValue(ctx, res);
	JS_FreeValue(ctx, exc);
	m3r = m3_ThrowException(r->rt, tag, n, ptrs);
	return m3r;
}

/* the uncaught wasm exception that ended a call, thrown in JS */
static JSValue qw_throw_from_wasm(qw_realm *r)
{
	JSContext *ctx = r->ctx;
	IM3Tag tag = m3_GetExceptionTag(r->rt);
	JSValue *mk = qw_get_hook(ctx, QW_HOOK_MKEXC);
	u64 slots[QW_MAX_ARGS];
	const void *ptrs[QW_MAX_ARGS];
	JSValue arr, args[2], e;
	u32 i, n;
	int id;

	if (tag == NULL) return qw_throw(ctx, "RuntimeError", "uncaught exception", NULL);
	n = m3_GetTagArgCount(tag);
	if (n > QW_MAX_ARGS) return qw_throw(ctx, "RuntimeError", "uncaught exception", NULL);
	for (i = 0; i < n; i++) {
		slots[i] = 0;
		ptrs[i] = &slots[i];
	}
	if (m3_GetExceptionArgs(r->rt, n, ptrs) != NULL) {
		return qw_throw(ctx, "RuntimeError", "uncaught exception", NULL);
	}
	if (r->jstag != 0 && tag == qw_tag(r, r->jstag) && n == 1) {
		return JS_Throw(ctx, qw_from_wasm(r, &slots[0], c_m3Type_externref));
	}
	id = qw_tag_id(r, tag);
	if (id < 0 || mk == NULL) return qw_throw(ctx, "RuntimeError", "uncaught exception", NULL);
	arr = JS_NewArray(ctx);
	for (i = 0; i < n; i++) {
		JSValue v = qw_from_wasm(r, &slots[i], m3_GetTagArgType(tag, i));
		if (JS_IsException(v)) {
			JS_FreeValue(ctx, arr);
			return v;
		}
		JS_SetPropertyUint32(ctx, arr, i, v);
	}
	args[0] = JS_NewInt32(ctx, id);
	args[1] = arr;
	e = JS_Call(ctx, *mk, JS_UNDEFINED, 2, args);
	JS_FreeValue(ctx, arr);
	if (JS_IsException(e)) return e;
	return JS_Throw(ctx, e);
}

/* after m3_Call or m3_RunStart: JS_UNDEFINED, or JS_EXCEPTION pending */
static JSValue qw_after_run(qw_realm *r, M3Result res)
{
	JSContext *ctx = r->ctx;
	qw_sync(r);
	if (r->pending) {
		r->pending = 0;
		return JS_EXCEPTION;
	}
	if (res == NULL) return JS_UNDEFINED;
	if (res == m3Err_trapUncaughtException) return qw_throw_from_wasm(r);
	if (strcmp(res, "[trap] script timeout") == 0) {
		/* the same uncatchable stop QuickJS's own deadline gives */
		JSValue e;
		JS_ThrowInternalError(ctx, "interrupted");
		e = JS_GetException(ctx);
		JS_SetUncatchableError(ctx, e);
		return JS_Throw(ctx, e);
	}
	return qw_throw(ctx, "RuntimeError", res, qw_detail(r->rt));
}

/* ------------------------------------------------------------------ */
/* host imports                                                         */
/* ------------------------------------------------------------------ */

static const void *qw_trampoline(IM3Runtime rt, IM3ImportContext ictx,
		uint64_t *sp, void *mem)
{
	qw_hostfn *h = (qw_hostfn *)ictx->userdata;
	qw_realm *r = h->realm;
	JSContext *ctx = r->ctx;
	IM3Function f = ictx->function;
	u32 nret = m3_GetRetCount(f);
	u32 narg = m3_GetArgCount(f);
	JSValue argv[QW_MAX_ARGS];
	JSValue ret;
	u32 i;
	(void)rt;
	(void)mem;

	if (narg > QW_MAX_ARGS) return "too many arguments for a JavaScript import";
	if (h->suspending && !m3_CanHostSuspend(r->rt)) {
		/* no promising call to suspend, or JS frames in between */
		JSValue *mk = qw_get_hook(ctx, QW_HOOK_SUSPERR);
		if (mk == NULL) return "SuspendError";
		ret = JS_Call(ctx, *mk, JS_UNDEFINED, 0, NULL);
		if (!JS_IsException(ret)) JS_Throw(ctx, ret);
		return qw_throw_into_wasm(r);
	}
	for (i = 0; i < narg; i++) {
		argv[i] = qw_from_wasm(r, (const u64 *)(sp + nret + i), m3_GetArgType(f, i));
		if (JS_IsException(argv[i])) {
			while (i > 0) JS_FreeValue(ctx, argv[--i]);
			return qw_throw_into_wasm(r);
		}
	}
	/* JS may look at the memory now: it must not see a stale buffer */
	qw_sync(r);
	ret = JS_Call(ctx, h->fn, JS_UNDEFINED, (int)narg, argv);
	for (i = 0; i < narg; i++) JS_FreeValue(ctx, argv[i]);
	if (JS_IsException(ret)) return qw_throw_into_wasm(r);
	if (h->suspending) {
		/* the wrapper always gives a promise: the call waits for it */
		JS_FreeValue(ctx, r->suspendPromise);
		r->suspendPromise = ret;
		return m3Err_hostSuspend;
	}
	if (nret == 1) {
		if (qw_to_wasm(r, ret, m3_GetRetType(f, 0), (u64 *)sp)) {
			JS_FreeValue(ctx, ret);
			return qw_throw_into_wasm(r);
		}
	} else if (nret > 1) {
		/* an iterable, read in full before any conversion */
		JSValue list[QW_MAX_ARGS];
		u32 got = 0;
		JSValue it, next;
		int bad = 0;
		if (nret > QW_MAX_ARGS) {
			JS_FreeValue(ctx, ret);
			return "too many results for a JavaScript import";
		}
		{
			JSValue glob = JS_GetGlobalObject(ctx);
			JSValue sym = JS_GetPropertyStr(ctx, glob, "Symbol");
			JSValue itsym = JS_GetPropertyStr(ctx, sym, "iterator");
			JSAtom a = JS_ValueToAtom(ctx, itsym);
			JSValue fn = JS_GetProperty(ctx, ret, a);
			JS_FreeAtom(ctx, a);
			JS_FreeValue(ctx, itsym);
			JS_FreeValue(ctx, sym);
			JS_FreeValue(ctx, glob);
			if (!JS_IsFunction(ctx, fn)) {
				JS_FreeValue(ctx, fn);
				JS_FreeValue(ctx, ret);
				qw_throw(ctx, "TypeError", "multi-value result is not iterable", NULL);
				return qw_throw_into_wasm(r);
			}
			it = JS_Call(ctx, fn, ret, 0, NULL);
			JS_FreeValue(ctx, fn);
		}
		JS_FreeValue(ctx, ret);
		if (JS_IsException(it)) return qw_throw_into_wasm(r);
		next = JS_GetPropertyStr(ctx, it, "next");
		for (;;) {
			JSValue step = JS_Call(ctx, next, it, 0, NULL);
			JSValue done;
			int d;
			if (JS_IsException(step)) { bad = 1; break; }
			done = JS_GetPropertyStr(ctx, step, "done");
			d = JS_ToBool(ctx, done);
			JS_FreeValue(ctx, done);
			if (d) { JS_FreeValue(ctx, step); break; }
			if (got >= nret) {
				JS_FreeValue(ctx, step);
				got++;
				break;
			}
			list[got++] = JS_GetPropertyStr(ctx, step, "value");
			JS_FreeValue(ctx, step);
		}
		JS_FreeValue(ctx, next);
		JS_FreeValue(ctx, it);
		if (!bad && got != nret) {
			qw_throw(ctx, "TypeError", "wrong number of results from a JavaScript import", NULL);
			bad = 1;
		}
		for (i = 0; i < got && i < nret; i++) {
			if (!bad && qw_to_wasm(r, list[i], m3_GetRetType(f, i), (u64 *)(sp + i))) bad = 1;
			JS_FreeValue(ctx, list[i]);
		}
		if (bad) return qw_throw_into_wasm(r);
		return NULL;
	}
	JS_FreeValue(ctx, ret);
	return NULL;
}

/* ------------------------------------------------------------------ */
/* the deadline                                                         */
/* ------------------------------------------------------------------ */

static M3Result qw_yield(void)
{
	static unsigned n = 0;
	if ((++n & 255) != 0) return NULL;
	if (macsurf_qjs_deadline_passed()) {
		return "[trap] script timeout";
	}
	return NULL;
}

/* ------------------------------------------------------------------ */
/* module walking                                                       */
/* ------------------------------------------------------------------ */

typedef struct qw_import {
	int kind;                /* d_externalKind_* */
	M3ImportInfo *info;
	IM3Function func;
	IM3Global global;
	IM3Table table;
	IM3Memory memory;
	IM3Tag tag;
} qw_import;

/* every import, functions first, then tables, memories, globals, tags */
static int qw_list_imports(IM3Module m, qw_import *out, int max)
{
	int n = 0;
	u32 i;
	for (i = 0; i < m->numFunctions && n < max; i++) {
		IM3Function f = &m->functions[i];
		if (f->wasm == NULL && f->import.moduleUtf8 != NULL && f->import.fieldUtf8 != NULL) {
			memset(&out[n], 0, sizeof(out[n]));
			out[n].kind = d_externalKind_function;
			out[n].info = &f->import;
			out[n].func = f;
			n++;
		}
	}
	for (i = 0; i < m->numTables && n < max; i++) {
		if (m->tables[i]->imported) {
			memset(&out[n], 0, sizeof(out[n]));
			out[n].kind = d_externalKind_table;
			out[n].info = &m->tables[i]->import;
			out[n].table = m->tables[i];
			n++;
		}
	}
	for (i = 0; i < m->numMemories && n < max; i++) {
		if (m->memories[i]->imported) {
			memset(&out[n], 0, sizeof(out[n]));
			out[n].kind = d_externalKind_memory;
			out[n].info = &m->memories[i]->import;
			out[n].memory = m->memories[i];
			n++;
		}
	}
	for (i = 0; i < m->numGlobals && n < max; i++) {
		if (m->globals[i].imported) {
			memset(&out[n], 0, sizeof(out[n]));
			out[n].kind = d_externalKind_global;
			out[n].info = &m->globals[i].import;
			out[n].global = &m->globals[i];
			n++;
		}
	}
#if d_m3HasExceptionHandling || d_m3HasStackSwitching
	for (i = 0; i < m->numTags && n < max; i++) {
		if (m->tags[i].imported) {
			memset(&out[n], 0, sizeof(out[n]));
			out[n].kind = d_externalKind_tag;
			out[n].info = &m->tags[i].import;
			out[n].tag = &m->tags[i];
			n++;
		}
	}
#endif
	return n;
}

#define QW_MAX_IMPORTS 2048

static const char *qw_kind_name(int kind)
{
	switch (kind) {
	case d_externalKind_function: return "function";
	case d_externalKind_table: return "table";
	case d_externalKind_memory: return "memory";
	case d_externalKind_global: return "global";
	case d_externalKind_tag: return "tag";
	}
	return "unknown";
}

static char *qw_strdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *d = (char *)m3_Malloc("import name", n);
	if (d != NULL) memcpy(d, s, n);
	return d;
}

/* The field string is replaced only when it changes: a function's names[]
 * may alias import.fieldUtf8 (Function_Release skips freeing that alias), so
 * swapping it for an equal copy left names[] pointing at freed memory and
 * Function_Release freed it a second time at teardown. */
static int qw_rename_import(M3ImportInfo *info, const char *module, const char *field)
{
	char *m = qw_strdup(module);
	char *f = NULL;
	int same = info->fieldUtf8 != NULL && strcmp(info->fieldUtf8, field) == 0;
	if (!same) f = qw_strdup(field);
	if (m == NULL || (!same && f == NULL)) {
		m3_Free(m);
		m3_Free(f);
		return -1;
	}
	m3_Free(info->moduleUtf8);
	info->moduleUtf8 = m;
	if (!same) {
		m3_Free(info->fieldUtf8);
		info->fieldUtf8 = f;
	}
	return 0;
}

/* parse and validate every function body; the module is freed again */
static M3Result qw_parse_valid(const u8 *bytes, u32 len, IM3Module *pmod)
{
	IM3Module m = NULL;
	M3Result res = m3_ParseModule(s_env, &m, bytes, len);
	u32 i;
	if (res != NULL) return res;
#if d_m3EnableValidation
	m->runtime = s_valrt;
	for (i = 0; i < m->numFunctions; i++) {
		if (m->functions[i].wasm != NULL) {
			res = ValidateFunction(&m->functions[i]);
			if (res != NULL) break;
		}
	}
	m->runtime = NULL;
#else
	(void)i;
#endif
	if (res != NULL) {
		m3_FreeModule(m);
		return res;
	}
	*pmod = m;
	return NULL;
}

/* ------------------------------------------------------------------ */
/* natives                                                              */
/* ------------------------------------------------------------------ */

static void qw_code_finalizer(JSRuntime *rt, JSValue val)
{
	qw_code *c = (qw_code *)JS_GetOpaque(val, qw_code_class);
	(void)rt;
	if (c != NULL) {
		free(c->bytes);
		free(c);
	}
}

static JSClassDef qw_code_def = {
	"WebAssemblyCode",
	qw_code_finalizer,
	NULL, NULL, NULL
};

static JSValue qw_validate(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	u8 *p, *copy;
	size_t len;
	IM3Module m = NULL;
	M3Result res;
	(void)this_val;
	if (argc < 1 || qw_get_bytes(ctx, argv[0], &p, &len)) return JS_EXCEPTION;
	copy = (u8 *)malloc(len ? len : 1);
	if (copy == NULL) return JS_ThrowOutOfMemory(ctx);
	memcpy(copy, p, len);
	res = qw_parse_valid(copy, (u32)len, &m);
	if (res == NULL) m3_FreeModule(m);
	free(copy);
	return JS_NewBool(ctx, res == NULL);
}

static JSValue qw_compile(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	u8 *p;
	size_t len;
	qw_code *c;
	IM3Module m = NULL;
	M3Result res;
	JSValue code, imports, exports, out;
	qw_import *imp;
	int n, i;
	(void)this_val;

	if (argc < 1 || qw_get_bytes(ctx, argv[0], &p, &len)) return JS_EXCEPTION;
	c = (qw_code *)malloc(sizeof(*c));
	if (c == NULL) return JS_ThrowOutOfMemory(ctx);
	c->bytes = (u8 *)malloc(len ? len : 1);
	if (c->bytes == NULL) {
		free(c);
		return JS_ThrowOutOfMemory(ctx);
	}
	memcpy(c->bytes, p, len);
	c->len = (u32)len;

	res = qw_parse_valid(c->bytes, c->len, &m);
	if (res != NULL) {
		free(c->bytes);
		free(c);
		return qw_throw(ctx, "CompileError", res, NULL);
	}

	imp = (qw_import *)malloc(sizeof(qw_import) * QW_MAX_IMPORTS);
	if (imp == NULL) {
		m3_FreeModule(m);
		free(c->bytes);
		free(c);
		return JS_ThrowOutOfMemory(ctx);
	}
	imports = JS_NewArray(ctx);
	n = qw_list_imports(m, imp, QW_MAX_IMPORTS);
	for (i = 0; i < n; i++) {
		JSValue d = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, d, 0, JS_NewString(ctx, imp[i].info->moduleUtf8));
		JS_SetPropertyUint32(ctx, d, 1, JS_NewString(ctx, imp[i].info->fieldUtf8));
		JS_SetPropertyUint32(ctx, d, 2, JS_NewString(ctx, qw_kind_name(imp[i].kind)));
		switch (imp[i].kind) {
		case d_externalKind_function:
			JS_SetPropertyUint32(ctx, d, 3, qw_type_list(ctx, imp[i].func->funcType, 0));
			JS_SetPropertyUint32(ctx, d, 4, qw_type_list(ctx, imp[i].func->funcType, 1));
			break;
		case d_externalKind_global:
			JS_SetPropertyUint32(ctx, d, 3, JS_NewString(ctx, qw_type_name(imp[i].global->type)));
			JS_SetPropertyUint32(ctx, d, 4, JS_NewBool(ctx, imp[i].global->isMutable));
			break;
		case d_externalKind_table:
			JS_SetPropertyUint32(ctx, d, 3, JS_NewString(ctx, qw_type_name(imp[i].table->type)));
			break;
		case d_externalKind_memory:
			JS_SetPropertyUint32(ctx, d, 3, JS_NewBool(ctx, imp[i].memory->isShared));
			JS_SetPropertyUint32(ctx, d, 4, JS_NewBool(ctx, imp[i].memory->isMemory64));
			break;
#if d_m3HasExceptionHandling || d_m3HasStackSwitching
		case d_externalKind_tag:
			JS_SetPropertyUint32(ctx, d, 3, qw_type_list(ctx, imp[i].tag->type, 0));
			break;
#endif
		}
		JS_SetPropertyUint32(ctx, imports, (uint32_t)i, d);
	}
	free(imp);

	exports = JS_NewArray(ctx);
	for (i = 0; i < (int)m->numExports; i++) {
		JSValue d = JS_NewArray(ctx);
		M3Export *e = &m->exports[i];
		JS_SetPropertyUint32(ctx, d, 0, JS_NewStringLen(ctx, e->name, e->nameLength));
		JS_SetPropertyUint32(ctx, d, 1, JS_NewString(ctx, qw_kind_name(e->kind)));
		JS_SetPropertyUint32(ctx, exports, (uint32_t)i, d);
	}
	m3_FreeModule(m);

	code = JS_NewObjectClass(ctx, qw_code_class);
	JS_SetOpaque(code, c);

	out = JS_NewArray(ctx);
	JS_SetPropertyUint32(ctx, out, 0, code);
	JS_SetPropertyUint32(ctx, out, 1, imports);
	JS_SetPropertyUint32(ctx, out, 2, exports);
	return out;
}

/* takes ownership of bytes; on success the realm keeps them */
static int qw_add_instance(qw_realm *r, IM3Module m, u8 *bytes)
{
	int id;
	if (r->ninst >= QW_MAX_INSTANCES) return -1;
	id = r->ninst++;
	r->inst[id] = m;
	r->instbytes[id] = bytes;
	snprintf(r->instname[id], sizeof(r->instname[id]), "__w%d", id + 1);
	return id + 1;
}

/* nimp[kind]: how many imports of that kind; an export of a memory, table
 * or global below that index is an import, and d[3] says which */
static JSValue qw_exports_list(qw_realm *r, IM3Module m, const int *nimp)
{
	JSContext *ctx = r->ctx;
	JSValue list = JS_NewArray(ctx);
	u32 i;
	for (i = 0; i < m->numExports; i++) {
		M3Export *e = &m->exports[i];
		JSValue d = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, d, 0, JS_NewStringLen(ctx, e->name, e->nameLength));
		JS_SetPropertyUint32(ctx, d, 1, JS_NewString(ctx, qw_kind_name(e->kind)));
		if (e->kind == d_externalKind_table || e->kind == d_externalKind_memory ||
		    e->kind == d_externalKind_global) {
			JS_SetPropertyUint32(ctx, d, 2, JS_NewInt32(ctx, 0));
			JS_SetPropertyUint32(ctx, d, 3, JS_NewInt32(ctx,
				(nimp != NULL && (int)e->index < nimp[e->kind]) ? (int32_t)e->index : -1));
		}
		if (e->kind == d_externalKind_function && e->index < m->numFunctions) {
			IM3Function f = Function_Implementation(&m->functions[e->index]);
			JS_SetPropertyUint32(ctx, d, 2, JS_NewInt32(ctx, qw_func_id(r, f)));
		}
#if d_m3HasExceptionHandling || d_m3HasStackSwitching
		if (e->kind == d_externalKind_tag && e->index < m->numTags) {
			IM3Tag t = &m->tags[e->index];
			JS_SetPropertyUint32(ctx, d, 2, JS_NewInt32(ctx, qw_tag_id(r, t->resolved ? t->resolved : t)));
		}
#endif
		JS_SetPropertyUint32(ctx, list, i, d);
	}
	return list;
}

/* the exported WebAssembly function a JS value is, or NULL */
static IM3Function qw_wasm_func_of(qw_realm *r, JSValueConst v)
{
	JSValue id;
	int32_t n = 0;
	if (!JS_IsObject(v)) return NULL;
	id = JS_GetPropertyStr(r->ctx, v, "__wasmFunc");
	if (JS_IsNumber(id)) JS_ToInt32(r->ctx, &n, id);
	JS_FreeValue(r->ctx, id);
	return qw_func(r, n);
}

/* load bytes (owned) as a new instance; values may be JS_UNDEFINED for none */
static JSValue qw_do_instantiate(JSContext *ctx, qw_realm *r, u8 *bytes,
		u32 len, JSValueConst values)
{
	IM3Module m = NULL;
	M3Result res;
	qw_import *imp;
	int n, i, id;
	int *hostidx;
	int nimp[8];
	JSValue out, ex;

	res = qw_parse_valid(bytes, len, &m);
	if (res != NULL) {
		free(bytes);
		return qw_throw(ctx, "CompileError", res, NULL);
	}

	imp = (qw_import *)malloc((sizeof(qw_import) + sizeof(int)) * QW_MAX_IMPORTS);
	if (imp == NULL) {
		m3_FreeModule(m);
		free(bytes);
		return JS_ThrowOutOfMemory(ctx);
	}
	hostidx = (int *)(imp + QW_MAX_IMPORTS);

#define QW_FAIL(EXPR) do { JSValue qw_e_ = (EXPR); m3_FreeModule(m); free(bytes); free(imp); return qw_e_; } while (0)

	n = qw_list_imports(m, imp, QW_MAX_IMPORTS);
	memset(nimp, 0, sizeof(nimp));
	for (i = 0; i < n; i++) {
		if (imp[i].kind >= 0 && imp[i].kind < 8) nimp[imp[i].kind]++;
	}
	for (i = 0; i < n; i++) {
		JSValue v = JS_GetPropertyUint32(ctx, values, (uint32_t)i);
		hostidx[i] = -1;
		if (imp[i].kind == d_externalKind_function) {
			IM3Function target = qw_wasm_func_of(r, v);
			if (target != NULL) {
				/* another instance's function: linked directly, which
				 * keeps its identity in tables and its speed */
				JS_FreeValue(ctx, v);
				if (target->funcType != imp[i].func->funcType) {
					QW_FAIL(qw_throw(ctx, "LinkError", "imported function does not match the expected type", imp[i].info->fieldUtf8));
				}
				if (qw_rename_import(imp[i].info, "__js", imp[i].info->fieldUtf8)) {
					QW_FAIL(JS_ThrowOutOfMemory(ctx));
				}
				imp[i].func->resolved = target;
				continue;
			}
			if (!JS_IsFunction(ctx, v)) {
				JS_FreeValue(ctx, v);
				QW_FAIL(qw_throw(ctx, "LinkError", "import is not a function", imp[i].info->fieldUtf8));
			}
			if (r->nhost >= QW_MAX_HOSTFN) {
				JS_FreeValue(ctx, v);
				QW_FAIL(qw_throw(ctx, "RangeError", "too many imported functions", NULL));
			}
			hostidx[i] = r->nhost;
			r->host[r->nhost].realm = r;
			r->host[r->nhost].fn = v;           /* keeps the reference */
			{
				JSValue mark = JS_GetPropertyStr(ctx, v, "__wasmSuspending");
				r->host[r->nhost].suspending = JS_ToBool(ctx, mark);
				JS_FreeValue(ctx, mark);
			}
			r->nhost++;
			/* no module is called this, so wasm3's own linking leaves it */
			if (qw_rename_import(imp[i].info, "__js", imp[i].info->fieldUtf8)) {
				QW_FAIL(JS_ThrowOutOfMemory(ctx));
			}
		} else if (imp[i].kind == d_externalKind_tag) {
#if d_m3HasExceptionHandling || d_m3HasStackSwitching
			int32_t tid = 0;
			IM3Tag t;
			if (JS_IsNumber(v)) JS_ToInt32(ctx, &tid, v);
			JS_FreeValue(ctx, v);
			t = qw_tag(r, tid);
			if (t == NULL) {
				QW_FAIL(qw_throw(ctx, "LinkError", "import is not a WebAssembly.Tag", imp[i].info->fieldUtf8));
			}
			if (imp[i].tag->type != t->type) {
				QW_FAIL(qw_throw(ctx, "LinkError", "imported tag does not match the expected type", imp[i].info->fieldUtf8));
			}
			imp[i].tag->resolved = t;
#else
			JS_FreeValue(ctx, v);
			QW_FAIL(qw_throw(ctx, "LinkError", "tag imports are not supported", imp[i].info->fieldUtf8));
#endif
		} else if (imp[i].kind == d_externalKind_global && JS_IsObject(v) && !JS_IsArray(v)) {
			/* { __const: value }: a JS String Builtins string constant,
			 * set straight into the importing global, which may be the
			 * non-null (ref extern) no Global object could match */
			JSValue cv = JS_GetPropertyStr(ctx, v, "__const");
			u64 slot = 0;
			int bad;
			JS_FreeValue(ctx, v);
			bad = BaseTypeOf(imp[i].global->type) != c_m3Type_externref ||
				qw_to_wasm(r, cv, c_m3Type_externref, &slot);
			JS_FreeValue(ctx, cv);
			if (bad) {
				if (!JS_HasException(ctx)) qw_throw(ctx, "LinkError", "string constant import is not an externref global", imp[i].info->fieldUtf8);
				QW_FAIL(JS_EXCEPTION);
			}
			memcpy(&imp[i].global->refValue, &slot, sizeof(void *));
		} else {
			JSValue jinst = JS_GetPropertyUint32(ctx, v, 0);
			JSValue jname = JS_GetPropertyUint32(ctx, v, 1);
			int32_t pid = 0;
			const char *pname = NULL;
			if (JS_IsNumber(jinst)) JS_ToInt32(ctx, &pid, jinst);
			if (JS_IsString(jname)) pname = JS_ToCString(ctx, jname);
			JS_FreeValue(ctx, jinst);
			JS_FreeValue(ctx, jname);
			JS_FreeValue(ctx, v);
			if (qw_inst(r, pid) == NULL || pname == NULL) {
				if (pname != NULL) JS_FreeCString(ctx, pname);
				QW_FAIL(qw_throw(ctx, "LinkError", "import is not a WebAssembly object", imp[i].info->fieldUtf8));
			}
			res = qw_rename_import(imp[i].info, r->instname[pid - 1], pname) ? m3Err_mallocFailed : NULL;
			JS_FreeCString(ctx, pname);
			if (res != NULL) {
				QW_FAIL(JS_ThrowOutOfMemory(ctx));
			}
		}
	}

	id = qw_add_instance(r, m, bytes);
	if (id < 0) {
		QW_FAIL(qw_throw(ctx, "RangeError", "too many WebAssembly instances", NULL));
	}
#undef QW_FAIL

	/* from here the runtime owns the module, whatever happens */
	res = m3_LoadModule(r->rt, m);
	if (res != NULL) {
		free(imp);
		return qw_throw(ctx, qw_trap_kind(res), res, qw_detail(r->rt));
	}
	m3_SetModuleName(m, r->instname[id - 1]);

	for (i = 0; i < n; i++) {
		if (hostidx[i] >= 0) {
			res = CompileRawFunction(m, imp[i].func, (const void *)qw_trampoline,
					&r->host[hostidx[i]]);
			if (res != NULL) {
				free(imp);
				return qw_throw(ctx, "LinkError", res, qw_detail(r->rt));
			}
		}
	}
	free(imp);

	r->pending = 0;
	res = m3_RunStart(m);
	ex = qw_after_run(r, res);
	if (JS_IsException(ex)) return ex;

	out = JS_NewArray(ctx);
	JS_SetPropertyUint32(ctx, out, 0, JS_NewInt32(ctx, id));
	JS_SetPropertyUint32(ctx, out, 1, qw_exports_list(r, m, nimp));
	return out;
}

static JSValue qw_instantiate(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_code *c;
	qw_realm *r;
	u8 *bytes;
	(void)this_val;
	if (argc < 2) return JS_ThrowTypeError(ctx, "expected a module and imports");
	c = (qw_code *)JS_GetOpaque(argv[0], qw_code_class);
	if (c == NULL) return JS_ThrowTypeError(ctx, "not a WebAssembly.Module");
	r = qw_get_realm(ctx);
	if (r == NULL) return JS_EXCEPTION;
	/* each instance parses its own copy: wasm3 points into the bytes */
	bytes = (u8 *)malloc(c->len ? c->len : 1);
	if (bytes == NULL) return JS_ThrowOutOfMemory(ctx);
	memcpy(bytes, c->bytes, c->len);
	return qw_do_instantiate(ctx, r, bytes, c->len, argv[1]);
}

static JSValue qw_call(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = qw_find_realm(ctx);
	IM3Function f;
	int32_t id = 0;
	u32 narg, nret, i;
	u64 vals[QW_MAX_ARGS];
	const void *ptrs[QW_MAX_ARGS];
	M3Result res;
	JSValue out, ex;
	(void)this_val;

	if (argc >= 1) JS_ToInt32(ctx, &id, argv[0]);
	f = qw_func(r, id);
	if (f == NULL) return JS_ThrowTypeError(ctx, "not a WebAssembly function");
	if (qw_type_has_v128(f->funcType)) {
		return qw_throw(ctx, "TypeError", "type not usable from JavaScript", "v128");
	}
	narg = m3_GetArgCount(f);
	nret = m3_GetRetCount(f);
	if (narg > QW_MAX_ARGS || nret > QW_MAX_ARGS) {
		return qw_throw(ctx, "RangeError", "too many arguments or results", NULL);
	}
	for (i = 0; i < narg; i++) {
		JSValue v = argc >= 2 ? JS_GetPropertyUint32(ctx, argv[1], i) : JS_UNDEFINED;
		int bad;
		if (JS_IsException(v)) return JS_EXCEPTION;
		bad = qw_to_wasm(r, v, m3_GetArgType(f, i), &vals[i]);
		JS_FreeValue(ctx, v);
		if (bad) return JS_EXCEPTION;
		ptrs[i] = &vals[i];
	}
	if (f->compiled == NULL) {
		res = CompileFunction(f);
		if (res != NULL) return qw_throw(ctx, "RuntimeError", res, qw_detail(r->rt));
	}

	r->pending = 0;
	res = m3_Call(f, narg, ptrs);
	ex = qw_after_run(r, res);
	if (JS_IsException(ex)) return ex;

	for (i = 0; i < nret; i++) {
		vals[i] = 0;
		ptrs[i] = &vals[i];
	}
	res = m3_GetResults(f, nret, ptrs);
	if (res != NULL) return qw_throw(ctx, "RuntimeError", res, NULL);

	if (nret == 0) return JS_UNDEFINED;
	if (nret == 1) return qw_from_wasm(r, &vals[0], m3_GetRetType(f, 0));
	out = JS_NewArray(ctx);
	for (i = 0; i < nret; i++) {
		JSValue v = qw_from_wasm(r, &vals[i], m3_GetRetType(f, i));
		if (JS_IsException(v)) {
			JS_FreeValue(ctx, out);
			return v;
		}
		JS_SetPropertyUint32(ctx, out, i, v);
	}
	return out;
}

static JSValue qw_func_info(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = qw_find_realm(ctx);
	int32_t id = 0;
	IM3Function f;
	IM3Module m;
	JSValue out;
	int index = 0;
	(void)this_val;
	if (argc >= 1) JS_ToInt32(ctx, &id, argv[0]);
	f = qw_func(r, id);
	if (f == NULL) return JS_ThrowTypeError(ctx, "not a WebAssembly function");
	m = f->module;
	if (m != NULL && f >= m->functions && f < m->functions + m->numFunctions) {
		index = (int)(f - m->functions);
	}
	out = JS_NewArray(ctx);
	JS_SetPropertyUint32(ctx, out, 0, JS_NewInt32(ctx, (int32_t)m3_GetArgCount(f)));
	JS_SetPropertyUint32(ctx, out, 1, JS_NewInt32(ctx, index));
	JS_SetPropertyUint32(ctx, out, 2, JS_NewBool(ctx, qw_type_has_v128(f->funcType)));
	return out;
}

/* (inst, name) -> the realm and module, with name as a C string */
static IM3Module qw_args_inst(JSContext *ctx, int argc, JSValueConst *argv,
		qw_realm **pr, const char **pname)
{
	int32_t id = 0;
	qw_realm *r = qw_find_realm(ctx);
	IM3Module m;
	*pname = NULL;
	if (argc >= 1) JS_ToInt32(ctx, &id, argv[0]);
	m = qw_inst(r, id);
	if (m == NULL || argc < 2) {
		JS_ThrowTypeError(ctx, "not a WebAssembly object");
		return NULL;
	}
	*pname = JS_ToCString(ctx, argv[1]);
	if (*pname == NULL) return NULL;
	*pr = r;
	return m;
}

static JSValue qw_memory(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = NULL;
	const char *name;
	IM3Module m = qw_args_inst(ctx, argc, argv, &r, &name);
	IM3Memory mem;
	int32_t op = 0;
	double delta = 0;
	u64 old;
	M3Result res;
	(void)this_val;
	if (m == NULL) return JS_EXCEPTION;
	mem = qw_export_memory(m, name);
	JS_FreeCString(ctx, name);
	if (mem == NULL) return JS_ThrowTypeError(ctx, "no such memory");
	if (argc >= 3) JS_ToInt32(ctx, &op, argv[2]);
	if (op == 0) return qw_mem_buffer(r, mem);
	if (op == 2) {
		JSValue a = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, a, 0, JS_NewFloat64(ctx, (double)(i64)mem->numPages));
		JS_SetPropertyUint32(ctx, a, 1, mem->hasMax
			? JS_NewFloat64(ctx, (double)(i64)mem->maxPages) : JS_UNDEFINED);
		JS_SetPropertyUint32(ctx, a, 2, JS_NewBool(ctx, mem->isShared));
		JS_SetPropertyUint32(ctx, a, 3, JS_NewBool(ctx, mem->isMemory64));
		return a;
	}

	if (argc >= 4) JS_ToFloat64(ctx, &delta, argv[3]);
	old = mem->numPages;
	if (!(delta >= 0) || delta > 65536.0 || (double)(i64)old + delta > (double)(i64)mem->maxPages) {
		return qw_throw(ctx, "RangeError", "invalid memory delta", NULL);
	}
	if (delta > 0) {
		res = ResizeMemory(r->rt, mem, old + (u64)delta);
		if (res != NULL) return qw_throw(ctx, "RangeError", "cannot grow memory", res);
	}
	/* a grow from JS always hands out a new buffer, even a grow by 0 */
	{
		qw_membuf *b = qw_membuf_of(r, mem);
		if (b != NULL && !JS_IsUndefined(b->ab)) qw_drop_buffer(r, b);
	}
	qw_sync(r);
	return JS_NewFloat64(ctx, (double)(i64)old);
}

static JSValue qw_global(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = NULL;
	const char *name;
	IM3Module m = qw_args_inst(ctx, argc, argv, &r, &name);
	IM3Global g;
	u64 slot = 0;
	(void)this_val;
	if (m == NULL) return JS_EXCEPTION;
	g = qw_export_global(m, name);
	JS_FreeCString(ctx, name);
	if (g == NULL) return JS_ThrowTypeError(ctx, "no such global");
	if (argc >= 4 && JS_ToBool(ctx, argv[3])) {
		JSValue a = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, a, 0, JS_NewString(ctx, qw_type_name(g->type)));
		JS_SetPropertyUint32(ctx, a, 1, JS_NewBool(ctx, g->isMutable));
		return a;
	}
	if (argc >= 3) {
		/* argument 4 (force) lets a new immutable Global take its value */
		if (!g->isMutable && !(argc >= 5 && JS_ToBool(ctx, argv[4]))) {
			return JS_ThrowTypeError(ctx, "global is immutable");
		}
		if (BaseTypeOf(g->type) == c_m3Type_v128) {
			return qw_throw(ctx, "TypeError", "type not usable from JavaScript", "v128");
		}
		if (qw_to_wasm(r, argv[2], g->type, &slot)) return JS_EXCEPTION;
		switch (BaseTypeOf(g->type)) {
		case c_m3Type_i32: case c_m3Type_f32:
			memcpy(&g->i32Value, &slot, 4);
			break;
		case c_m3Type_funcref: case c_m3Type_externref:
			memcpy(&g->refValue, &slot, sizeof(void *));
			break;
		default:
			memcpy(&g->i64Value, &slot, sizeof(slot));
			break;
		}
		return JS_UNDEFINED;
	}
	switch (BaseTypeOf(g->type)) {
	case c_m3Type_i32: case c_m3Type_f32:
		memcpy(&slot, &g->i32Value, 4);
		break;
	case c_m3Type_funcref: case c_m3Type_externref:
		memcpy(&slot, &g->refValue, sizeof(void *));
		break;
	case c_m3Type_v128:
		return qw_throw(ctx, "TypeError", "type not usable from JavaScript", "v128");
	default:
		memcpy(&slot, &g->i64Value, sizeof(slot));
		break;
	}
	return qw_from_wasm(r, &slot, g->type);
}

static JSValue qw_table(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = NULL;
	const char *name;
	IM3Module m = qw_args_inst(ctx, argc, argv, &r, &name);
	IM3Table t;
	int32_t op = 0;
	double didx = 0;
	u32 idx;
	u64 slot = 0;
	(void)this_val;
	if (m == NULL) return JS_EXCEPTION;
	t = qw_export_table(m, name);
	JS_FreeCString(ctx, name);
	if (t == NULL) return JS_ThrowTypeError(ctx, "no such table");
	if (argc >= 3) JS_ToInt32(ctx, &op, argv[2]);
	if (op == 0) return JS_NewFloat64(ctx, (double)t->size);
	if (op == 4) {
		JSValue a = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, a, 0, JS_NewString(ctx, qw_type_name(t->type)));
		JS_SetPropertyUint32(ctx, a, 1, t->hasMax ? JS_NewFloat64(ctx, (double)t->maxSize) : JS_UNDEFINED);
		JS_SetPropertyUint32(ctx, a, 2, JS_NewBool(ctx, t->isTable64));
		return a;
	}
	if (argc >= 4) JS_ToFloat64(ctx, &didx, argv[3]);
	if (op == 3) {
		/* grow by didx, filling with argv[4], as op_TableGrow does */
		u32 old = t->size;
		u32 maxSize = t->hasMax ? t->maxSize : 10000000UL;
		void **el;
		u32 i;
		if (!(didx >= 0) || didx > (double)(maxSize - old)) {
			return qw_throw(ctx, "RangeError", "failed to grow table", NULL);
		}
		if (qw_to_wasm(r, argc >= 5 ? argv[4] : JS_NULL, t->type, &slot)) return JS_EXCEPTION;
		if (didx > 0) {
			u32 newSize = old + (u32)didx;
			el = m3_ReallocArray(void *, t->elements, newSize, old);
			if (el == NULL) return qw_throw(ctx, "RangeError", "failed to grow table", NULL);
			t->elements = el;
			for (i = old; i < newSize; i++) memcpy(&t->elements[i], &slot, sizeof(void *));
			t->size = newSize;
			r->rt->tableElementsUsed += newSize - old;
		}
		return JS_NewFloat64(ctx, (double)old);
	}
	if (!(didx >= 0) || didx >= (double)t->size) {
		return qw_throw(ctx, "RangeError", "table index out of range", NULL);
	}
	idx = (u32)didx;
	if (op == 1) {
		memcpy(&slot, &t->elements[idx], sizeof(void *));
		return qw_from_wasm(r, &slot, t->type);
	}
	/* op 2: set */
	if (qw_to_wasm(r, argc >= 5 ? argv[4] : JS_NULL, t->type, &slot)) return JS_EXCEPTION;
	memcpy(&t->elements[idx], &slot, sizeof(void *));
	return JS_UNDEFINED;
}

/* ---- modules made from JS (new Memory/Global/Table) ---- */

typedef struct qw_buf {
	u8 b[96];
	int n;
} qw_buf;

static void qw_put(qw_buf *o, u8 c)
{
	if (o->n < (int)sizeof(o->b)) o->b[o->n++] = c;
}

static void qw_leb(qw_buf *o, u64 v)
{
	do {
		u8 c = (u8)(v & 0x7f);
		v >>= 7;
		if (v != 0) c |= 0x80;
		qw_put(o, c);
	} while (v != 0);
}

static void qw_sleb(qw_buf *o, i64 v)
{
	int more = 1;
	while (more) {
		u8 c = (u8)(v & 0x7f);
		v >>= 7;     /* arithmetic on every compiler the port uses */
		if ((v == 0 && (c & 0x40) == 0) || (v == -1 && (c & 0x40) != 0)) {
			more = 0;
		} else {
			c |= 0x80;
		}
		qw_put(o, c);
	}
}

/* header, one section holding body, then an export of index 0; the new
 * instance's id, or -1 with an exception pending */
static int qw_synth(JSContext *ctx, int section, const qw_buf *body,
		const char *exportname, int kind)
{
	qw_buf o;
	qw_realm *r = qw_get_realm(ctx);
	u8 *bytes;
	size_t nl = strlen(exportname);
	static const u8 hdr[8] = { 0, 'a', 's', 'm', 1, 0, 0, 0 };
	JSValue res, idv;
	int32_t id = -1;
	int i;

	if (r == NULL) return -1;
	o.n = 0;
	for (i = 0; i < 8; i++) qw_put(&o, hdr[i]);
	qw_put(&o, (u8)section);
	qw_leb(&o, (u64)body->n);
	for (i = 0; i < body->n; i++) qw_put(&o, body->b[i]);
	qw_put(&o, 7);                         /* export section */
	qw_leb(&o, (u64)(1 + 1 + nl + 1 + 1));
	qw_put(&o, 1);
	qw_put(&o, (u8)nl);
	for (i = 0; i < (int)nl; i++) qw_put(&o, (u8)exportname[i]);
	qw_put(&o, (u8)kind);
	qw_put(&o, 0);

	bytes = (u8 *)malloc((size_t)o.n);
	if (bytes == NULL) {
		JS_ThrowOutOfMemory(ctx);
		return -1;
	}
	memcpy(bytes, o.b, (size_t)o.n);
	res = qw_do_instantiate(ctx, r, bytes, (u32)o.n, JS_UNDEFINED);
	if (JS_IsException(res)) return -1;
	idv = JS_GetPropertyUint32(ctx, res, 0);
	JS_FreeValue(ctx, res);
	JS_ToInt32(ctx, &id, idv);
	JS_FreeValue(ctx, idv);
	return id;
}

/* flags: 1 has a maximum, 2 shared, 4 64-bit */
static void qw_limits(qw_buf *o, double initial, double maximum, int flags)
{
	if (maximum >= 0) flags |= 1;
	qw_put(o, (u8)flags);
	qw_leb(o, (u64)initial);
	if (maximum >= 0) qw_leb(o, (u64)maximum);
}

static int qw_limit_args(JSContext *ctx, int argc, JSValueConst *argv,
		double top, double *pinit, double *pmax)
{
	*pinit = 0;
	*pmax = -1;
	if (argc >= 1 && JS_ToFloat64(ctx, pinit, argv[0])) return -1;
	if (argc >= 2 && !JS_IsUndefined(argv[1]) && JS_ToFloat64(ctx, pmax, argv[1])) return -1;
	if (!(*pinit >= 0 && *pinit <= top) ||
	    (*pmax >= 0 && (*pmax > top || *pmax < *pinit))) {
		qw_throw(ctx, "RangeError", "invalid limits", NULL);
		return -1;
	}
	*pinit = (double)(i64)*pinit;
	if (*pmax >= 0) *pmax = (double)(i64)*pmax;
	return 0;
}

static JSValue qw_new_memory(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_buf body;
	double initial, maximum;
	int flags = 0, id;
	(void)this_val;
	if (qw_limit_args(ctx, argc, argv, 65536.0, &initial, &maximum)) return JS_EXCEPTION;
	if (argc >= 3 && JS_ToBool(ctx, argv[2])) flags |= 2;
	if (argc >= 4 && JS_ToBool(ctx, argv[3])) flags |= 4;
	body.n = 0;
	qw_put(&body, 1);
	qw_limits(&body, initial, maximum, flags);
	id = qw_synth(ctx, 5, &body, "memory", d_externalKind_memory);
	return id < 0 ? JS_EXCEPTION : JS_NewInt32(ctx, id);
}

static JSValue qw_new_table(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_buf body;
	double initial, maximum;
	const char *type = NULL;
	u8 reftype = 0x70;
	int id;
	(void)this_val;
	if (qw_limit_args(ctx, argc, argv, 10000000.0, &initial, &maximum)) return JS_EXCEPTION;
	if (argc >= 3) type = JS_ToCString(ctx, argv[2]);
	if (type != NULL) {
		if (strcmp(type, "externref") == 0) reftype = 0x6f;
		JS_FreeCString(ctx, type);
	}
	body.n = 0;
	qw_put(&body, 1);
	qw_put(&body, reftype);
	qw_limits(&body, initial, maximum, 0);
	id = qw_synth(ctx, 4, &body, "table", d_externalKind_table);
	if (id < 0) return JS_EXCEPTION;
	/* fill with the initial value when it isn't null */
	if (argc >= 4 && !JS_IsNull(argv[3])) {
		qw_realm *r = qw_find_realm(ctx);
		IM3Table t = qw_export_table(qw_inst(r, id), "table");
		u64 slot = 0;
		u32 i;
		if (t == NULL) return JS_ThrowTypeError(ctx, "no such table");
		if (qw_to_wasm(r, argv[3], t->type, &slot)) return JS_EXCEPTION;
		for (i = 0; i < t->size; i++) memcpy(&t->elements[i], &slot, sizeof(void *));
	}
	return JS_NewInt32(ctx, id);
}

static JSValue qw_new_global(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_buf body;
	const char *type;
	int mut, id, isref = 0;
	u8 vt;
	(void)this_val;
	if (argc < 2) return JS_ThrowTypeError(ctx, "expected a type");
	type = JS_ToCString(ctx, argv[0]);
	if (type == NULL) return JS_EXCEPTION;
	mut = JS_ToBool(ctx, argv[1]);
	body.n = 0;
	qw_put(&body, 1);
	if (strcmp(type, "i32") == 0) {
		int32_t v = 0;
		vt = 0x7f;
		if (argc >= 3 && !JS_IsUndefined(argv[2]) && JS_ToInt32(ctx, &v, argv[2])) goto fail;
		qw_put(&body, vt);
		qw_put(&body, (u8)(mut ? 1 : 0));
		qw_put(&body, 0x41);
		qw_sleb(&body, (i64)v);
	} else if (strcmp(type, "i64") == 0) {
		int64_t v = 0;
		vt = 0x7e;
		if (argc >= 3 && !JS_IsUndefined(argv[2]) && JS_ToBigInt64(ctx, &v, argv[2])) goto fail;
		qw_put(&body, vt);
		qw_put(&body, (u8)(mut ? 1 : 0));
		qw_put(&body, 0x42);
		qw_sleb(&body, (i64)v);
	} else if (strcmp(type, "f32") == 0 || strcmp(type, "f64") == 0) {
		double d = 0;
		int i;
		int is32 = type[1] == '3';
		if (argc >= 3 && !JS_IsUndefined(argv[2]) && JS_ToFloat64(ctx, &d, argv[2])) goto fail;
		qw_put(&body, (u8)(is32 ? 0x7d : 0x7c));
		qw_put(&body, (u8)(mut ? 1 : 0));
		if (is32) {
			f32 f = (f32)d;
			u8 b[4];
			memcpy(b, &f, 4);
			qw_put(&body, 0x43);
			for (i = 0; i < 4; i++) qw_put(&body, b[i]);
		} else {
			u8 b[8];
			memcpy(b, &d, 8);
			qw_put(&body, 0x44);
			for (i = 0; i < 8; i++) qw_put(&body, b[i]);
		}
	} else if (strcmp(type, "externref") == 0 || strcmp(type, "anyfunc") == 0) {
		u8 rt = type[0] == 'e' ? 0x6f : 0x70;
		isref = 1;
		qw_put(&body, rt);
		qw_put(&body, (u8)(mut ? 1 : 0));
		qw_put(&body, 0xd0);                  /* ref.null, set below */
		qw_put(&body, rt);
	} else {
		JS_FreeCString(ctx, type);
		return JS_ThrowTypeError(ctx, "unsupported global type");
	}
	JS_FreeCString(ctx, type);
	qw_put(&body, 0x0b);                   /* end of the initializer */
	id = qw_synth(ctx, 6, &body, "global", d_externalKind_global);
	if (id < 0) return JS_EXCEPTION;
	if (isref && argc >= 3 && !JS_IsNull(argv[2])) {
		qw_realm *r = qw_find_realm(ctx);
		IM3Global g = qw_export_global(qw_inst(r, id), "global");
		u64 slot = 0;
		if (g == NULL) return JS_ThrowTypeError(ctx, "no such global");
		if (qw_to_wasm(r, argv[2], g->type, &slot)) return JS_EXCEPTION;
		memcpy(&g->refValue, &slot, sizeof(void *));
	}
	return JS_NewInt32(ctx, id);
fail:
	JS_FreeCString(ctx, type);
	return JS_EXCEPTION;
}

/* the signature notation of m3_NewTag for a list of type names */
static JSValue qw_new_tag(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r;
	char sig[QW_MAX_ARGS + 4];
	int64_t len = 0;
	int i, n = 0, id;
	IM3Tag t = NULL;
	M3Result res;
	(void)this_val;
	if (argc < 1) return JS_ThrowTypeError(ctx, "expected a list of types");
	r = qw_get_realm(ctx);
	if (r == NULL) return JS_EXCEPTION;
	if (JS_GetLength(ctx, argv[0], &len)) return JS_EXCEPTION;
	if (len > QW_MAX_ARGS) return JS_ThrowRangeError(ctx, "too many tag parameters");
	sig[n++] = 'v';
	sig[n++] = '(';
	for (i = 0; i < (int)len; i++) {
		JSValue v = JS_GetPropertyUint32(ctx, argv[0], (uint32_t)i);
		const char *s = JS_ToCString(ctx, v);
		char c = 0;
		JS_FreeValue(ctx, v);
		if (s == NULL) return JS_EXCEPTION;
		if (strcmp(s, "i32") == 0) c = 'i';
		else if (strcmp(s, "i64") == 0) c = 'I';
		else if (strcmp(s, "f32") == 0) c = 'f';
		else if (strcmp(s, "f64") == 0) c = 'F';
		else if (strcmp(s, "externref") == 0) c = 'R';
		else if (strcmp(s, "anyfunc") == 0 || strcmp(s, "funcref") == 0) c = 'r';
		JS_FreeCString(ctx, s);
		if (c == 0) return JS_ThrowTypeError(ctx, "unsupported tag parameter type");
		sig[n++] = c;
	}
	sig[n++] = ')';
	sig[n] = '\0';
	res = m3_NewTag(r->rt, &t, sig);
	if (res != NULL || t == NULL) return qw_throw(ctx, "TypeError", "cannot make a tag", res);
	id = qw_tag_id(r, t);
	if (id < 0) return qw_throw(ctx, "RangeError", "too many tags", NULL);
	return JS_NewInt32(ctx, id);
}

static JSValue qw_tag_types(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = qw_find_realm(ctx);
	int32_t id = 0;
	IM3Tag t;
	(void)this_val;
	if (argc >= 1) JS_ToInt32(ctx, &id, argv[0]);
	t = qw_tag(r, id);
	if (t == NULL) return JS_ThrowTypeError(ctx, "not a WebAssembly.Tag");
	return qw_type_list(ctx, t->type, 0);
}

static JSValue qw_js_tag(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = qw_get_realm(ctx);
	(void)this_val;
	(void)argc;
	(void)argv;
	if (r == NULL) return JS_EXCEPTION;
	if (qw_jstag(r) == NULL) return JS_ThrowOutOfMemory(ctx);
	return JS_NewInt32(ctx, r->jstag);
}

static JSValue qw_set_hooks(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	int i, k, slot = -1;
	(void)this_val;
	if (argc < QW_NHOOKS || !JS_IsFunction(ctx, argv[0]) || !JS_IsFunction(ctx, argv[1]) ||
	    !JS_IsFunction(ctx, argv[2]) || !JS_IsFunction(ctx, argv[3])) {
		return JS_ThrowTypeError(ctx, "expected four functions");
	}
	for (i = 0; i < QW_MAX_REALMS; i++) {
		if (s_hooks[i].ctx == ctx) {
			slot = i;
			break;
		}
	}
	if (slot < 0) {
		for (i = 0; i < QW_MAX_REALMS; i++) {
			if (s_hooks[i].ctx == NULL) {
				slot = i;
				s_hooks[i].ctx = ctx;
				for (k = 0; k < QW_NHOOKS; k++) s_hooks[i].fn[k] = JS_UNDEFINED;
				break;
			}
		}
	}
	if (slot < 0) return qw_throw(ctx, "RangeError", "too many pages using WebAssembly", NULL);
	for (k = 0; k < QW_NHOOKS; k++) {
		JS_FreeValue(ctx, s_hooks[slot].fn[k]);
		s_hooks[slot].fn[k] = JS_DupValue(ctx, argv[k]);
	}
	return JS_UNDEFINED;
}


/* ---- JS Promise Integration ---- */

/* converts a finished, failed or suspended promising call for JS */
static JSValue qw_jspi_outcome(qw_realm *r, struct M3Continuation *cont, M3Result res)
{
	JSContext *ctx = r->ctx;
	JSValue out, ex, value;
	IM3Function f;
	u64 vals[QW_MAX_ARGS];
	const void *ptrs[QW_MAX_ARGS];
	u32 nret, i;
	int tok;

	if (res == m3Err_continuationSuspended) {
		for (tok = 0; tok < QW_MAX_JSPI; tok++) {
			if (r->jspi[tok] == NULL) break;
		}
		qw_sync(r);
		if (tok == QW_MAX_JSPI || JS_IsUndefined(r->suspendPromise)) {
			m3_ReleaseSuspendable(cont);
			return qw_throw(ctx, "RangeError", "too many suspended WebAssembly calls", NULL);
		}
		r->jspi[tok] = cont;
		out = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, out, 0, JS_NewInt32(ctx, 1));
		JS_SetPropertyUint32(ctx, out, 1, JS_NewInt32(ctx, tok + 1));
		JS_SetPropertyUint32(ctx, out, 2, r->suspendPromise);
		r->suspendPromise = JS_UNDEFINED;
		return out;
	}
	ex = qw_after_run(r, res);
	if (JS_IsException(ex)) {
		m3_ReleaseSuspendable(cont);
		return ex;
	}
	f = cont->entryFunction;
	nret = m3_GetRetCount(f);
	for (i = 0; i < nret && i < QW_MAX_ARGS; i++) {
		vals[i] = 0;
		ptrs[i] = &vals[i];
	}
	res = m3_GetSuspendableResults(cont, nret, ptrs);
	m3_ReleaseSuspendable(cont);
	if (res != NULL) return qw_throw(ctx, "RuntimeError", res, NULL);
	if (nret == 0) {
		value = JS_UNDEFINED;
	} else if (nret == 1) {
		value = qw_from_wasm(r, &vals[0], m3_GetRetType(f, 0));
	} else {
		value = JS_NewArray(ctx);
		for (i = 0; i < nret; i++) {
			JS_SetPropertyUint32(ctx, value, i, qw_from_wasm(r, &vals[i], m3_GetRetType(f, i)));
		}
	}
	if (JS_IsException(value)) return value;
	out = JS_NewArray(ctx);
	JS_SetPropertyUint32(ctx, out, 0, JS_NewInt32(ctx, 0));
	JS_SetPropertyUint32(ctx, out, 1, value);
	return out;
}

static JSValue qw_jspi_start(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = qw_find_realm(ctx);
	IM3Function f;
	int32_t id = 0;
	u32 narg, i;
	u64 vals[QW_MAX_ARGS];
	const void *ptrs[QW_MAX_ARGS];
	struct M3Continuation *cont = NULL;
	M3Result res;
	(void)this_val;

	if (argc >= 1) JS_ToInt32(ctx, &id, argv[0]);
	f = qw_func(r, id);
	if (f == NULL) return JS_ThrowTypeError(ctx, "not a WebAssembly function");
	if (qw_type_has_v128(f->funcType)) {
		return qw_throw(ctx, "TypeError", "type not usable from JavaScript", "v128");
	}
	narg = m3_GetArgCount(f);
	if (narg > QW_MAX_ARGS || m3_GetRetCount(f) > QW_MAX_ARGS) {
		return qw_throw(ctx, "RangeError", "too many arguments or results", NULL);
	}
	for (i = 0; i < narg; i++) {
		JSValue v = argc >= 2 ? JS_GetPropertyUint32(ctx, argv[1], i) : JS_UNDEFINED;
		int bad;
		if (JS_IsException(v)) return JS_EXCEPTION;
		bad = qw_to_wasm(r, v, m3_GetArgType(f, i), &vals[i]);
		JS_FreeValue(ctx, v);
		if (bad) return JS_EXCEPTION;
		ptrs[i] = &vals[i];
	}
	if (f->compiled == NULL) {
		res = CompileFunction(f);
		if (res != NULL) return qw_throw(ctx, "RuntimeError", res, qw_detail(r->rt));
	}
	r->pending = 0;
	res = m3_CallSuspendable(f, narg, ptrs, &cont);
	if (cont == NULL) {
		qw_sync(r);
		return qw_throw(ctx, "RuntimeError", res ? res : "cannot start the call", NULL);
	}
	return qw_jspi_outcome(r, cont, res);
}

static JSValue qw_jspi_resume(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	qw_realm *r = qw_find_realm(ctx);
	int32_t tok = 0;
	struct M3Continuation *cont;
	IM3Function imp;
	u64 vals[QW_MAX_ARGS];
	const void *ptrs[QW_MAX_ARGS];
	u32 n, i;
	int ok;
	JSValue exc = JS_UNDEFINED;
	M3Result res;
	(void)this_val;

	if (argc >= 1) JS_ToInt32(ctx, &tok, argv[0]);
	if (r == NULL || tok < 1 || tok > QW_MAX_JSPI || r->jspi[tok - 1] == NULL) {
		return JS_ThrowTypeError(ctx, "not a suspended WebAssembly call");
	}
	cont = r->jspi[tok - 1];
	r->jspi[tok - 1] = NULL;
	imp = m3_GetSuspendedImport(cont);
	ok = argc >= 2 && JS_ToBool(ctx, argv[1]);
	n = imp != NULL ? m3_GetRetCount(imp) : 0;
	if (n > QW_MAX_ARGS) n = QW_MAX_ARGS;

	if (ok) {
		/* the value becomes the import's results; a value that won't
		 * convert is thrown in instead */
		for (i = 0; i < n; i++) {
			JSValue v = (n == 1) ? JS_DupValue(ctx, argc >= 3 ? argv[2] : JS_UNDEFINED)
				: JS_GetPropertyUint32(ctx, argc >= 3 ? argv[2] : JS_UNDEFINED, i);
			int bad = JS_IsException(v) || qw_to_wasm(r, v, m3_GetRetType(imp, i), &vals[i]);
			JS_FreeValue(ctx, v);
			if (bad) {
				ok = 0;
				exc = JS_GetException(ctx);
				break;
			}
			ptrs[i] = &vals[i];
		}
	} else {
		exc = JS_DupValue(ctx, argc >= 3 ? argv[2] : JS_UNDEFINED);
	}

	r->pending = 0;
	if (ok) {
		res = m3_ResumeSuspendable(cont, n, ptrs);
	} else {
		/* the reason, as the exception a JS import would have thrown */
		JSValue *classify = qw_get_hook(ctx, QW_HOOK_CLASSIFY);
		JSValue cls = classify ? JS_Call(ctx, *classify, JS_UNDEFINED, 1, &exc) : JS_UNDEFINED;
		IM3Tag tag = NULL;
		int32_t tagid = -1;
		u32 k, nargs;
		if (JS_IsException(cls)) {
			JS_FreeValue(ctx, exc);
			m3_ReleaseSuspendable(cont);
			return JS_EXCEPTION;
		}
		if (JS_IsArray(cls)) {
			JSValue t = JS_GetPropertyUint32(ctx, cls, 0);
			JS_ToInt32(ctx, &tagid, t);
			JS_FreeValue(ctx, t);
		}
		tag = (tagid > 0) ? qw_tag(r, tagid) : qw_jstag(r);
		if (tag == NULL) {
			JS_FreeValue(ctx, cls);
			JS_FreeValue(ctx, exc);
			m3_ReleaseSuspendable(cont);
			return JS_ThrowOutOfMemory(ctx);
		}
		nargs = m3_GetTagArgCount(tag);
		if (nargs > QW_MAX_ARGS) nargs = QW_MAX_ARGS;
		{
			JSValue payload = (tagid > 0) ? JS_GetPropertyUint32(ctx, cls, 1) : JS_UNDEFINED;
			for (k = 0; k < nargs; k++) {
				JSValue v = (tagid > 0) ? JS_GetPropertyUint32(ctx, payload, k)
					: JS_DupValue(ctx, exc);
				vals[k] = 0;
				if (!JS_IsException(v)) qw_to_wasm(r, v, m3_GetTagArgType(tag, k), &vals[k]);
				JS_FreeValue(ctx, v);
				ptrs[k] = &vals[k];
			}
			JS_FreeValue(ctx, payload);
		}
		JS_FreeValue(ctx, cls);
		JS_FreeValue(ctx, exc);
		res = m3_ResumeSuspendableThrow(cont, tag, nargs, ptrs);
	}
	return qw_jspi_outcome(r, cont, res);
}

/* ------------------------------------------------------------------ */
/* install / flush                                                      */
/* ------------------------------------------------------------------ */

static void qw_set(JSContext *ctx, JSValueConst obj, const char *name,
		JSCFunction *fn, int n)
{
	JS_SetPropertyStr(ctx, obj, name, JS_NewCFunction(ctx, fn, name, n));
}

void qjs_wasm_install(JSContext *ctx, JSValueConst global)
{
	JSRuntime *rt = JS_GetRuntime(ctx);

	if (!nsoption_bool(enable_wasm)) return;

	if (s_env == NULL) {
		s_env = m3_NewEnvironment();
		if (s_env == NULL) return;
		s_valrt = m3_NewRuntime(s_env, 64 * 1024, NULL);
		if (s_valrt == NULL) {
			m3_FreeEnvironment(s_env);
			s_env = NULL;
			return;
		}
		m3_SetYieldHook(qw_yield);
	}
	if (qw_code_class == 0) JS_NewClassID(rt, &qw_code_class);
	if (!JS_IsRegisteredClass(rt, qw_code_class)) {
		JS_NewClass(rt, qw_code_class, &qw_code_def);
	}

	qw_set(ctx, global, "__wasmValidate", qw_validate, 1);
	qw_set(ctx, global, "__wasmCompile", qw_compile, 1);
	qw_set(ctx, global, "__wasmInstantiate", qw_instantiate, 2);
	qw_set(ctx, global, "__wasmCall", qw_call, 2);
	qw_set(ctx, global, "__wasmFuncInfo", qw_func_info, 1);
	qw_set(ctx, global, "__wasmMemory", qw_memory, 4);
	qw_set(ctx, global, "__wasmGlobal", qw_global, 5);
	qw_set(ctx, global, "__wasmTable", qw_table, 5);
	qw_set(ctx, global, "__wasmNewMemory", qw_new_memory, 4);
	qw_set(ctx, global, "__wasmNewGlobal", qw_new_global, 3);
	qw_set(ctx, global, "__wasmNewTable", qw_new_table, 4);
	qw_set(ctx, global, "__wasmNewTag", qw_new_tag, 1);
	qw_set(ctx, global, "__wasmTagTypes", qw_tag_types, 1);
	qw_set(ctx, global, "__wasmJSTag", qw_js_tag, 0);
	qw_set(ctx, global, "__wasmSetHooks", qw_set_hooks, 4);
	qw_set(ctx, global, "__wasmJspiStart", qw_jspi_start, 2);
	qw_set(ctx, global, "__wasmJspiResume", qw_jspi_resume, 3);
}

void qjs_wasm_flush(JSContext *ctx)
{
	int i, k;
	u32 e;
	qw_realm *r;
	if (ctx == NULL) return;
	for (k = 0; k < QW_MAX_REALMS; k++) {
		if (s_hooks[k].ctx == ctx) {
			for (i = 0; i < QW_NHOOKS; i++) {
				JS_FreeValue(ctx, s_hooks[k].fn[i]);
				s_hooks[k].fn[i] = JS_UNDEFINED;
			}
			s_hooks[k].ctx = NULL;
		}
	}
	for (k = 0; k < QW_MAX_REALMS; k++) {
		r = s_realms[k];
		if (r == NULL || r->ctx != ctx) continue;
		for (i = 0; i < r->nmems; i++) {
			if (!JS_IsUndefined(r->mems[i].ab)) qw_drop_buffer(r, &r->mems[i]);
		}
		for (i = 0; i < r->nhost; i++) JS_FreeValue(ctx, r->host[i].fn);
		JS_FreeValue(ctx, r->suspendPromise);
		/* the runtime frees the suspended calls with its continuations */
		for (e = 0; e < r->nextern; e++) JS_FreeValue(ctx, r->externs[e]);
		free(r->externs);
		free(r->hash);
		m3_FreeRuntime(r->rt);
		for (i = 0; i < r->ninst; i++) free(r->instbytes[i]);
		free(r);
		s_realms[k] = NULL;
	}
}

#endif /* WITH_QUICKJS && WITH_WASM3 */
