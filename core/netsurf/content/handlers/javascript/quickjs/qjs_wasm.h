/*
 * qjs_wasm.h - WebAssembly for QuickJS over wasm3 (netsurf-win9x port)
 *
 * See qjs_wasm.c for the design.  html5_dom.js builds the WebAssembly
 * namespace on the __wasm* natives installed here.
 */

#ifndef QJS_WASM_H
#define QJS_WASM_H

#if defined(WITH_QUICKJS) && defined(WITH_WASM3)

#include "quickjs.h"

/* Registers the __wasm* natives on `global` when the enable_wasm option is
 * on (otherwise WebAssembly stays undefined, so pages take their asm.js or
 * plain JS paths).  Called once per realm from register_browser_globals(). */
void qjs_wasm_install(JSContext *ctx, JSValueConst global);

/* Frees everything WebAssembly the realm made: its wasm3 runtime with every
 * instance, the JS functions imports hold, and the ArrayBuffers over linear
 * memories.  Must be called BEFORE ctx is freed, from the same teardown
 * points as macos9_js_fetch_flush(). */
void qjs_wasm_flush(JSContext *ctx);

#endif /* WITH_QUICKJS && WITH_WASM3 */

#endif /* QJS_WASM_H */
