/*
 * qjs_run.c - minimal QuickJS host for running quickjs-ng's test scripts
 * on the legacy-Windows toolchains, where quickjs-libc (POSIX-heavy) is
 * not built.
 *
 *   qjs_run FILE.js
 *
 * Runs FILE as a module if it looks like one (JS_DetectModule), otherwise
 * as a global script, then drains the job queue.  Exit status 0 if nothing
 * threw and the module's evaluation promise was not rejected; 1 otherwise,
 * after printing the exception and its stack.
 *
 * Provides only what the tests use: print(), console.log(), modules from
 * files relative to the importing file, JSON modules, and two stubs --
 * "qjs:std" (gc, evalScript) and "qjs:os" (platform).
 *
 * Strict C89, like the rest of the port.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quickjs.h"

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

static void print_args(JSContext *ctx, int argc, JSValueConst *argv)
{
	int i;

	for (i = 0; i < argc; i++) {
		const char *s = JS_ToCString(ctx, argv[i]);
		if (i > 0)
			fputc(' ', stdout);
		fputs(s != NULL ? s : "<exception>", stdout);
		if (s != NULL)
			JS_FreeCString(ctx, s);
	}
	fputc('\n', stdout);
	fflush(stdout);
}

static JSValue js_print(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	(void)this_val;
	print_args(ctx, argc, argv);
	return JS_UNDEFINED;
}

static void dump_exception(JSContext *ctx, JSValueConst exc)
{
	const char *s = JS_ToCString(ctx, exc);

	printf("Uncaught: %s\n", s != NULL ? s : "<unprintable>");
	if (s != NULL)
		JS_FreeCString(ctx, s);
	if (JS_IsError(exc)) {
		JSValue stack = JS_GetPropertyStr(ctx, exc, "stack");
		if (!JS_IsUndefined(stack)) {
			const char *st = JS_ToCString(ctx, stack);
			if (st != NULL) {
				printf("%s\n", st);
				JS_FreeCString(ctx, st);
			}
		}
		JS_FreeValue(ctx, stack);
	}
	fflush(stdout);
}

/* ---- the "qjs:std" and "qjs:os" stubs ------------------------------- */

static JSValue js_std_gc(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	(void)this_val;
	(void)argc;
	(void)argv;
	JS_RunGC(JS_GetRuntime(ctx));
	return JS_UNDEFINED;
}

static JSValue js_std_eval_script(JSContext *ctx, JSValueConst this_val,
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

static int std_init(JSContext *ctx, JSModuleDef *m)
{
	JS_SetModuleExport(ctx, m, "gc",
			JS_NewCFunction(ctx, js_std_gc, "gc", 0));
	JS_SetModuleExport(ctx, m, "evalScript",
			JS_NewCFunction(ctx, js_std_eval_script, "evalScript", 1));
	return 0;
}

static int os_init(JSContext *ctx, JSModuleDef *m)
{
	JS_SetModuleExport(ctx, m, "platform", JS_NewString(ctx, "win32"));
	return 0;
}

/* A JSON module exports one "default" binding: the parsed value, kept as
 * the module's private value until the module is initialised. */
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

	if (strcmp(name, "qjs:std") == 0) {
		m = JS_NewCModule(ctx, name, std_init);
		if (m != NULL) {
			JS_AddModuleExport(ctx, m, "gc");
			JS_AddModuleExport(ctx, m, "evalScript");
		}
		return m;
	}
	if (strcmp(name, "qjs:os") == 0) {
		m = JS_NewCModule(ctx, name, os_init);
		if (m != NULL)
			JS_AddModuleExport(ctx, m, "platform");
		return m;
	}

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
	JS_FreeValue(ctx, val);	/* the module stays referenced */
	return m;
}

static int check_attributes(JSContext *ctx, void *opaque,
		JSValueConst attributes)
{
	(void)ctx;
	(void)opaque;
	(void)attributes;
	return 0;	/* accept any; the loader goes by file suffix */
}

int main(int argc, char **argv)
{
	JSRuntime *rt;
	JSContext *ctx;
	JSValue global, console, ret;
	JSContext *job_ctx;
	size_t len;
	char *src;
	int failed = 0;

	if (argc != 2) {
		fprintf(stderr, "usage: %s FILE.js\n", argv[0]);
		return 2;
	}
	src = load_file(argv[1], &len);
	if (src == NULL) {
		fprintf(stderr, "%s: cannot read %s\n", argv[0], argv[1]);
		return 2;
	}

	rt = JS_NewRuntime();
	ctx = JS_NewContext(rt);
	JS_SetModuleLoaderFunc2(rt, NULL, module_loader, check_attributes,
			NULL);

	global = JS_GetGlobalObject(ctx);
	JS_SetPropertyStr(ctx, global, "print",
			JS_NewCFunction(ctx, js_print, "print", 1));
	console = JS_NewObject(ctx);
	JS_SetPropertyStr(ctx, console, "log",
			JS_NewCFunction(ctx, js_print, "log", 1));
	JS_SetPropertyStr(ctx, global, "console", console);
	/* test_language.js can't import qjs:std (it needs non-strict mode)
	 * and calls a global gc(), as the qjs shell defines */
	JS_SetPropertyStr(ctx, global, "gc",
			JS_NewCFunction(ctx, js_std_gc, "gc", 0));
	JS_FreeValue(ctx, global);

	if (JS_DetectModule(src, len))
		ret = JS_Eval(ctx, src, len, argv[1], JS_EVAL_TYPE_MODULE);
	else
		ret = JS_Eval(ctx, src, len, argv[1], JS_EVAL_TYPE_GLOBAL);
	free(src);

	if (JS_IsException(ret)) {
		JSValue exc = JS_GetException(ctx);
		dump_exception(ctx, exc);
		JS_FreeValue(ctx, exc);
		failed = 1;
	}

	/* drain promise jobs; a job that throws is a failure too */
	for (;;) {
		int r = JS_ExecutePendingJob(rt, &job_ctx);
		if (r == 0)
			break;
		if (r < 0) {
			JSValue exc = JS_GetException(job_ctx);
			dump_exception(job_ctx, exc);
			JS_FreeValue(job_ctx, exc);
			failed = 1;
		}
	}

	/* a module's evaluation is a promise: rejected means it threw */
	if (!failed && JS_PromiseState(ctx, ret) == JS_PROMISE_REJECTED) {
		JSValue reason = JS_PromiseResult(ctx, ret);
		dump_exception(ctx, reason);
		JS_FreeValue(ctx, reason);
		failed = 1;
	}
	JS_FreeValue(ctx, ret);

	JS_FreeContext(ctx);
	JS_FreeRuntime(rt);
	return failed;
}
