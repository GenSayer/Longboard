/*
 * t262_run.c - test262 host for the port's QuickJS, on the legacy-Windows
 * toolchains (quickjs-ng's run-test262.c needs quickjs-libc and threads,
 * which the port does not build).
 *
 *   t262_run HARNESSDIR LIST OUT [FIRST]
 *
 * LIST has one test per line, made by port/tools/t262.py:
 *
 *   FLAGS <tab> PATH <tab> INCLUDES <tab> NEGPHASE <tab> NEGTYPE
 *
 * FLAGS: s strict (else sloppy), m module, r raw (no harness), a async,
 * b may block (CanBlockIsTrue: Atomics.wait allowed);
 * INCLUDES: harness files, comma separated ("-" for none); NEGPHASE and
 * NEGTYPE: the expected error ("-" when the test should pass).
 *
 * Each test runs in a runtime of its own: the harness (assert.js, sta.js,
 * doneprintHandle.js for async tests, then the includes) as global
 * scripts, then the test.  One line per test is appended to OUT and
 * flushed, so the driver can start again after a crash from FIRST (the
 * 0-based line of LIST):
 *
 *   PASS|FAIL <tab> FLAGS <tab> PATH <tab> message
 *
 * $262 has global, gc, evalScript, createRealm and detachArrayBuffer;
 * agent (threads) is not provided, and the driver skips its tests.
 *
 * Strict C89, like the rest of the port.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "quickjs.h"

#define T262_TIMEOUT 20	/* seconds a test may run */

static char *load_file(const char *name, size_t *plen)
{
	FILE *f = fopen(name, "rb");
	char *buf;
	long len;

	if (f == NULL)
		return NULL;
	if (fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) < 0) {
		fclose(f);
		return NULL;
	}
	rewind(f);
	buf = malloc((size_t)len + 1);
	if (buf == NULL || fread(buf, 1, (size_t)len, f) != (size_t)len) {
		free(buf);
		fclose(f);
		return NULL;
	}
	fclose(f);
	buf[len] = '\0';
	*plen = (size_t)len;
	return buf;
}

/* ---- print(): kept for the async check, not shown ---------------------- */

static char out_buf[8192];
static size_t out_len;

static void out_add(const char *s)
{
	size_t n = strlen(s);

	if (out_len + n + 2 >= sizeof out_buf)
		return;
	memcpy(out_buf + out_len, s, n);
	out_len += n;
	out_buf[out_len++] = '\n';
	out_buf[out_len] = '\0';
}

static JSValue js_print(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	int i;

	(void)this_val;
	for (i = 0; i < argc; i++) {
		const char *s = JS_ToCString(ctx, argv[i]);
		if (s != NULL) {
			out_add(s);
			JS_FreeCString(ctx, s);
		}
	}
	return JS_UNDEFINED;
}

/* ---- $262 ----------------------------------------------------------- */

static JSContext *new_realm(JSRuntime *rt);

static JSValue js_gc(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	(void)this_val;
	(void)argc;
	(void)argv;
	JS_RunGC(JS_GetRuntime(ctx));
	return JS_UNDEFINED;
}

/* a C function belongs to the realm that made it, so this evaluates in
 * the realm of the $262 it came from */
static JSValue js_eval_script(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	size_t len;
	const char *src;
	JSValue ret;

	(void)this_val;
	if (argc < 1)
		return JS_UNDEFINED;
	src = JS_ToCStringLen(ctx, &len, argv[0]);
	if (src == NULL)
		return JS_EXCEPTION;
	ret = JS_Eval(ctx, src, len, "<evalScript>", JS_EVAL_TYPE_GLOBAL);
	JS_FreeCString(ctx, src);
	return ret;
}

static JSValue js_create_realm(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	JSContext *c2;
	JSValue g, r;

	(void)this_val;
	(void)argc;
	(void)argv;
	c2 = new_realm(JS_GetRuntime(ctx));
	if (c2 == NULL)
		return JS_ThrowInternalError(ctx, "cannot create a realm");
	g = JS_GetGlobalObject(c2);
	r = JS_GetPropertyStr(c2, g, "$262");
	JS_FreeValue(c2, g);
	JS_FreeContext(c2);	/* the realm lives while its objects do */
	return r;
}

static JSValue js_detach(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	(void)this_val;
	if (argc < 1)
		return JS_UNDEFINED;
	JS_DetachArrayBuffer(ctx, argv[0]);
	return JS_UNDEFINED;
}

static JSContext *new_realm(JSRuntime *rt)
{
	JSContext *ctx = JS_NewContext(rt);
	JSValue g, d;

	if (ctx == NULL)
		return NULL;
	g = JS_GetGlobalObject(ctx);
	JS_SetPropertyStr(ctx, g, "print",
			JS_NewCFunction(ctx, js_print, "print", 1));
	d = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, d, "global", JS_DupValue(ctx, g));
	JS_SetPropertyStr(ctx, d, "gc",
			JS_NewCFunction(ctx, js_gc, "gc", 0));
	JS_SetPropertyStr(ctx, d, "evalScript",
			JS_NewCFunction(ctx, js_eval_script, "evalScript", 1));
	JS_SetPropertyStr(ctx, d, "createRealm",
			JS_NewCFunction(ctx, js_create_realm, "createRealm", 0));
	JS_SetPropertyStr(ctx, d, "detachArrayBuffer",
			JS_NewCFunction(ctx, js_detach, "detachArrayBuffer", 1));
	JS_SetPropertyStr(ctx, g, "$262", d);
	JS_FreeValue(ctx, g);
	return ctx;
}

/* ---- modules: files relative to the importing file ------------------- */

static int json_init(JSContext *ctx, JSModuleDef *m)
{
	JS_SetModuleExport(ctx, m, "default", JS_GetModulePrivateValue(ctx, m));
	return 0;
}

static int has_suffix(const char *s, const char *suffix)
{
	size_t ls = strlen(s), lx = strlen(suffix);

	return ls >= lx && strcmp(s + ls - lx, suffix) == 0;
}

static JSModuleDef *module_loader(JSContext *ctx, const char *name,
		void *opaque, JSValueConst attributes)
{
	JSModuleDef *m;
	JSValue val;
	size_t len;
	char *buf;

	(void)opaque;
	(void)attributes;
	buf = load_file(name, &len);
	if (buf == NULL) {
		JS_ThrowReferenceError(ctx, "could not load module '%s'", name);
		return NULL;
	}
	if (has_suffix(name, ".json")) {
		val = JS_ParseJSON(ctx, buf, len, name);
		free(buf);
		if (JS_IsException(val))
			return NULL;
		m = JS_NewCModule(ctx, name, json_init);
		if (m == NULL) {
			JS_FreeValue(ctx, val);
			return NULL;
		}
		JS_AddModuleExport(ctx, m, "default");
		JS_SetModulePrivateValue(ctx, m, val);
		return m;
	}
	val = JS_Eval(ctx, buf, len, name,
			JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
	free(buf);
	if (JS_IsException(val))
		return NULL;
	m = JS_VALUE_GET_PTR(val);
	JS_FreeValue(ctx, val);
	return m;
}

static int check_attributes(JSContext *ctx, void *opaque,
		JSValueConst attributes)
{
	(void)ctx;
	(void)opaque;
	(void)attributes;
	return 0;
}

/* ---- one test --------------------------------------------------------- */

static time_t deadline;

static int interrupt(JSContext *ctx, void *opaque)
{
	(void)ctx;
	(void)opaque;
	return time(NULL) > deadline;
}

/* the exception's name and message, as "Name: message" in buf */
static void describe(JSContext *ctx, JSValueConst exc, char *buf,
		size_t size, char *name, size_t nsize)
{
	JSValue v;
	const char *s;

	buf[0] = '\0';
	name[0] = '\0';
	if (JS_IsObject(exc)) {
		/* the constructor's name, as run-test262.c compares
		 * (sta.js's Test262Error has no name property) */
		v = JS_GetPropertyStr(ctx, exc, "constructor");
		if (JS_IsObject(v)) {
			JSValue c = v;
			v = JS_GetPropertyStr(ctx, c, "name");
			JS_FreeValue(ctx, c);
		}
		if (!JS_IsString(v)) {
			JS_FreeValue(ctx, v);
			v = JS_GetPropertyStr(ctx, exc, "name");
		}
		s = JS_IsString(v) ? JS_ToCString(ctx, v) : NULL;
		if (s != NULL) {
			strncpy(name, s, nsize - 1);
			name[nsize - 1] = '\0';
			JS_FreeCString(ctx, s);
		}
		JS_FreeValue(ctx, v);
	}
	s = JS_ToCString(ctx, exc);
	if (s != NULL) {
		strncpy(buf, s, size - 1);
		buf[size - 1] = '\0';
		JS_FreeCString(ctx, s);
	} else {
		JS_FreeValue(ctx, JS_GetException(ctx));
		strcpy(buf, "<unprintable exception>");
	}
}

/* harness files are read once */
#define T262_MAX_HARNESS 128
static struct {
	char name[96];
	char *src;
	size_t len;
} harness[T262_MAX_HARNESS];
static int n_harness;
static const char *harness_dir;

static int run_harness_file(JSContext *ctx, const char *name, char *msg,
		size_t msize)
{
	char path[1024];
	JSValue r;
	int i;

	for (i = 0; i < n_harness; i++)
		if (strcmp(harness[i].name, name) == 0)
			break;
	if (i == n_harness) {
		if (n_harness == T262_MAX_HARNESS ||
				strlen(name) >= sizeof harness[0].name) {
			sprintf(msg, "harness table full (%.60s)", name);
			return -1;
		}
		sprintf(path, "%.900s/%.100s", harness_dir, name);
		harness[i].src = load_file(path, &harness[i].len);
		if (harness[i].src == NULL) {
			sprintf(msg, "cannot read harness %.100s", name);
			return -1;
		}
		strcpy(harness[i].name, name);
		n_harness++;
	}
	r = JS_Eval(ctx, harness[i].src, harness[i].len, name,
			JS_EVAL_TYPE_GLOBAL);
	if (JS_IsException(r)) {
		char ename[64];
		JSValue exc = JS_GetException(ctx);
		describe(ctx, exc, msg, msize, ename, sizeof ename);
		JS_FreeValue(ctx, exc);
		return -1;
	}
	JS_FreeValue(ctx, r);
	return 0;
}

/* run one test; 1 pass, 0 fail (msg says why) */
static int run_test(const char *flags, const char *path, char *includes,
		const char *negphase, const char *negtype, char *msg,
		size_t msize)
{
	JSRuntime *rt;
	JSContext *ctx, *job_ctx;
	JSValue ret = JS_UNDEFINED, exc;
	char *src, *code, *inc, *next;
	size_t len, clen;
	int strict = strchr(flags, 's') != NULL;
	int module = strchr(flags, 'm') != NULL;
	int raw = strchr(flags, 'r') != NULL;
	int async = strchr(flags, 'a') != NULL;
	int negative = strcmp(negtype, "-") != 0;
	int parse_neg = negative && strcmp(negphase, "parse") == 0;
	int threw = 0, pass = 0;
	char ename[64], emsg[512];

	msg[0] = '\0';
	ename[0] = '\0';
	emsg[0] = '\0';
	src = load_file(path, &len);
	if (src == NULL) {
		sprintf(msg, "cannot read test");
		return 0;
	}
	/* "use strict" ahead of the test, as run-test262.c does */
	code = malloc(len + 16);
	if (code == NULL) {
		free(src);
		sprintf(msg, "out of memory");
		return 0;
	}
	if (strict && !module) {
		strcpy(code, "'use strict';\n");
		memcpy(code + 14, src, len + 1);
		clen = len + 14;
	} else {
		memcpy(code, src, len + 1);
		clen = len;
	}
	free(src);

	out_len = 0;
	out_buf[0] = '\0';
	rt = JS_NewRuntime();
	JS_SetMaxStackSize(rt, 4 * 1024 * 1024);
	/* CanBlockIsTrue tests: Atomics.wait may block (else it throws) */
	JS_SetCanBlock(rt, strchr(flags, 'b') != NULL);
	JS_SetModuleLoaderFunc2(rt, NULL, module_loader, check_attributes,
			NULL);
	deadline = time(NULL) + T262_TIMEOUT;
	JS_SetInterruptHandler(rt, interrupt, NULL);
	ctx = new_realm(rt);

	if (!raw) {
		if (run_harness_file(ctx, "assert.js", msg, msize) ||
				run_harness_file(ctx, "sta.js", msg, msize) ||
				(async && run_harness_file(ctx,
					"doneprintHandle.js", msg, msize)))
			goto done;
		for (inc = includes; strcmp(includes, "-") != 0 && inc != NULL;
				inc = next) {
			next = strchr(inc, ',');
			if (next != NULL)
				*next++ = '\0';
			if (*inc != '\0' &&
					run_harness_file(ctx, inc, msg, msize))
				goto done;
		}
	}

	if (parse_neg) {
		/* compiling alone must fail, with the given error */
		ret = JS_Eval(ctx, code, clen, path, (module ?
				JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL) |
				JS_EVAL_FLAG_COMPILE_ONLY);
		if (JS_IsException(ret)) {
			exc = JS_GetException(ctx);
			describe(ctx, exc, emsg, sizeof emsg, ename,
					sizeof ename);
			JS_FreeValue(ctx, exc);
			threw = 1;
		}
		goto judge;
	}

	ret = JS_Eval(ctx, code, clen, path, module ? JS_EVAL_TYPE_MODULE :
			JS_EVAL_TYPE_GLOBAL);
	if (JS_IsException(ret)) {
		exc = JS_GetException(ctx);
		describe(ctx, exc, emsg, sizeof emsg, ename, sizeof ename);
		JS_FreeValue(ctx, exc);
		threw = 1;
	}
	for (;;) {
		int r = JS_ExecutePendingJob(rt, &job_ctx);
		if (r == 0)
			break;
		if (r < 0) {
			exc = JS_GetException(job_ctx);
			if (!threw)
				describe(job_ctx, exc, emsg, sizeof emsg, ename,
						sizeof ename);
			JS_FreeValue(job_ctx, exc);
			threw = 1;
		}
	}
	if (!threw && module &&
			JS_PromiseState(ctx, ret) == JS_PROMISE_REJECTED) {
		exc = JS_PromiseResult(ctx, ret);
		describe(ctx, exc, emsg, sizeof emsg, ename, sizeof ename);
		JS_FreeValue(ctx, exc);
		threw = 1;
	}

judge:
	if (negative) {
		if (!threw)
			sprintf(msg, "expected %.40s (%.10s), nothing thrown",
					negtype, negphase);
		else if (strcmp(ename, negtype) != 0)
			sprintf(msg, "expected %.40s, got %.400s", negtype,
					emsg);
		else
			pass = 1;
	} else if (threw) {
		sprintf(msg, "%.500s", emsg);
	} else if (async) {
		if (strstr(out_buf, "Test262:AsyncTestComplete") != NULL)
			pass = 1;
		else if (strstr(out_buf, "Test262:AsyncTestFailure") != NULL)
			sprintf(msg, "%.500s", strstr(out_buf,
					"Test262:AsyncTestFailure"));
		else
			sprintf(msg, "async test did not finish");
	} else {
		pass = 1;
	}

done:
	JS_FreeValue(ctx, ret);
	JS_FreeContext(ctx);
	JS_FreeRuntime(rt);
	free(code);
	/* one line per result: no tabs or newlines in the message */
	for (next = msg; *next != '\0'; next++)
		if (*next == '\t' || *next == '\n' || *next == '\r')
			*next = ' ';
	return pass;
}

int main(int argc, char **argv)
{
	FILE *list, *out;
	static char line[4096], msg[1024];
	char *f[5], *p;
	long first = 0, n = 0;
	int i, pass;

	if (argc < 4) {
		fprintf(stderr, "usage: %s HARNESSDIR LIST OUT [FIRST]\n",
				argv[0]);
		return 2;
	}
	harness_dir = argv[1];
	if (argc > 4)
		first = atol(argv[4]);
	list = fopen(argv[2], "r");
	if (list == NULL) {
		fprintf(stderr, "cannot read %s\n", argv[2]);
		return 2;
	}
	out = fopen(argv[3], first > 0 ? "a" : "w");
	if (out == NULL) {
		fprintf(stderr, "cannot write %s\n", argv[3]);
		return 2;
	}
	while (fgets(line, sizeof line, list) != NULL) {
		if (n++ < first)
			continue;
		p = strchr(line, '\n');
		if (p != NULL)
			*p = '\0';
		p = line;
		for (i = 0; i < 5; i++) {
			f[i] = p;
			p = strchr(p, '\t');
			if (p == NULL && i < 4)
				break;
			if (p != NULL)
				*p++ = '\0';
		}
		if (i < 4)
			continue;
		pass = run_test(f[0], f[1], f[2], f[3], f[4], msg, sizeof msg);
		fprintf(out, "%s\t%s\t%s\t%s\n", pass ? "PASS" : "FAIL", f[0],
				f[1], msg);
		fflush(out);
	}
	fclose(list);
	fclose(out);
	return 0;
}
