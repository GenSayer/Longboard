/*
 * Copyright 2012 Vincent Sanders <vince@netsurf-browser.org>
 *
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

/** \file
 * Interface to javascript engine functions.
 */

#ifndef NETSURF_JAVASCRIPT_JS_H_
#define NETSURF_JAVASCRIPT_JS_H_

#include "utils/errors.h"

struct dom_event;
struct dom_document;
struct dom_node;
struct dom_element;
struct dom_string;

/**
 * JavaScript interpreter heap
 *
 * In order to try and be moderately performant, we create a heap
 * per browser window.  This heap is shared by all browsing contexts
 * we end up creating in that window.
 */
typedef struct jsheap jsheap;

/**
 * JavaScript interpreter thread
 *
 * When we create a browsing context itself (window+content) we have
 * to create a JS thread to attach to the browsing context.
 *
 * JS threads are associated with heaps and will be destroyed when
 * the heap is destroyed.  They can be shut down manually though
 * and should be for object lifetime safety reasons.
 */
typedef struct jsthread jsthread;

/**
 * Initialise javascript interpreter
 */
void js_initialise(void);

/**
 * finalise javascript interpreter
 */
void js_finalise(void);

/**
 * Create a new javascript heap.
 *
 * There is usually one heap per browser window.
 *
 * \param timeout elapsed wallclock time (in seconds) before \a callback is called
 * \param heap Updated to the created JS heap
 * \return NSERROR_OK on success, appropriate error otherwise.
 */
nserror js_newheap(int timeout, jsheap **heap);

/**
 * Destroy a previously created heap.
 *
 * \param heap The heap to destroy
 */
void js_destroyheap(jsheap *heap);

/**
 * Create a new javascript thread
 *
 * This is called once for a page with javascript script tags on
 * it. It constructs a fresh global window object and prepares the JS
 * browsing context.  It's important that threads are shut down cleanly
 * when the browsing context is going to be cleaned up.
 *
 * \param heap The heap to create the thread within
 * \param win_priv The value to give to the Window constructor as the window
 * \param doc_priv The value to give to the Document constructor as the document
 * \param thread Updated to the created thread
 * \return NSERROR_OK on success, appropriate error otherwise
 */
nserror js_newthread(jsheap *heap, void *win_priv, void *doc_priv, jsthread **thread);

/**
 * Close a javascript thread
 *
 * This should be called when the HTML content which owns the thread is
 * being closed.  This is a separate process from destroying the thread
 * and merely disconnects any callbacks and thus hopefully stops
 * additional JS things from triggering.  If any code runs and attempts to
 * register callbacks after closedown, they will fail.
 *
 * \param thread The thread to close down
 * \return NSERROR_OK on success, appropriate error otherwise
 */
nserror js_closethread(jsthread *thread);

/**
 * Destroy a javascript thread
 *
 * This should be called when the browsing context is done with the thread.
 *
 * This will be called when the HTML content associated with the browsing
 * context is being destroyed.  The thread should have already been closed
 * down during the HTML content close.
 *
 * \param thread The thread to be destroyed
 */
void js_destroythread(jsthread *thread);

/**
 * execute some javascript in a context
 */
bool js_exec(jsthread *thread, const uint8_t *txt, size_t txtlen, const char *name);

/**
 * fire an event at a dom node
 */
bool js_fire_event(jsthread *thread, const char *type, struct dom_document *doc, struct dom_node *target);

bool
js_dom_event_add_listener(jsthread *thread,
			  struct dom_document *document,
			  struct dom_node *node,
			  struct dom_string *event_type_dom,
			  void *js_funcval);

/*** New Events ***/

/**
 * Handle a new element being created.
 *
 * This is called once an element is inserted into the DOM document handled
 * by the context provided.  The JS implementation must then scan the element
 * for on* attributes and register appropriate listeners for those handlers.
 */
void js_handle_new_element(jsthread *thread, struct dom_element *node);

/**
 * Handle an event propagation finished callback.
 *
 * This is called once an event finishes propagating, no matter how it
 * finishes.  The intent here is that the JS context can perform any cleanups
 * it may need to perform before the DOM finishes and the event may end up
 * freed.
 */
void js_event_cleanup(jsthread *thread, struct dom_event *evt);

/*
 * Legacy-Windows port: the QuickJS binding (from MacSurf) adds these to
 * the interface; the HTML handler calls them.
 */
struct content;

/** Fire DOMContentLoaded (and run what waited for it) once the initial
 * box tree exists. */
unsigned char js_fire_dom_ready(jsthread *thread, struct dom_document *doc);

/** Set document.readyState to "complete" and fire `load` at document and
 * window, once every subresource has settled. */
unsigned char js_fire_window_load(jsthread *thread, struct dom_document *doc);

/** Fire `load` (ok != 0) or `error` at a <script> element once it has
 * been fetched and run. */
unsigned char js_fire_script_load(jsthread *thread, struct dom_node *node,
		int ok);

/** Fire `load` (ok != 0) or `error` at an <img>, after recording its
 * natural size (w, h) for naturalWidth, naturalHeight and complete. */
void js_fire_img_load(jsthread *thread, struct dom_node *node,
		int ok, int w, int h);

/** Set document.currentScript while a script runs (NULL clears it). */
void js_set_current_script(jsthread *thread, struct dom_node *node);

/** legacy-Windows port: the bytes and type of the Blob a blob: URL made
 * by URL.createObjectURL in  thread names (both malloc'd; type may be
 * empty), or NULL if there is none (never made, or revoked). */
char *js_blob_bytes(jsthread *thread, const char *url, size_t *len,
		char **type);

/** Compile an ES module named \a url without running it. On success
 * (true), *reqs is a malloc'd array of *nreqs malloc'd absolute URLs: the
 * modules it imports, which must be compiled before js_module_run. A
 * module already compiled under \a url is not compiled again (and gives no
 * imports). False on a syntax error, which is logged. */
bool js_module_compile(jsthread *thread, const uint8_t *txt, size_t txtlen,
		const char *url, char ***reqs, int *nreqs);

/** Take the page's import map (the JSON of an inline
 * <script type="importmap">): its "imports" entries name the URLs bare
 * module specifiers stand for. Relative URLs are against  base_url. */
void js_module_importmap(jsthread *thread, const char *json, size_t len,
		const char *base_url);

/** A module fetch for the page settled: run the import()s waiting on
 * modules that are now all compiled, and reject the others when \a busy
 * (more module fetches still running) is false. */
void js_module_imports_settle(jsthread *thread, bool busy);

/** Append a line to the script diagnostics log (option js_diag_log);
 * does nothing when it is unset. */
void js_diag_writef(const char *fmt, ...);

/** Whether the script diagnostics log is on. */
int js_diag_enabled(void);

/** Link and run the module compiled as \a url with all it imports:
 * 1 if it ran, 0 if it threw while running, -1 if it couldn't be linked
 * (an import missing or failed); failures are logged. */
int js_module_run(jsthread *thread, const char *url);

/** Deliver the queued MutationObserver records. */
void js_fire_mutation_batch(jsthread *thread);

/** Generation counters, so a callback for a page (or realm) that has
 * since been replaced can tell and do nothing. */
unsigned long js_realm_generation(jsthread *thread);
unsigned long js_thread_generation(jsthread *thread);
int js_realm_valid_for_content(jsthread *thread, struct content *content,
		unsigned long generation);
int js_thread_valid_for_content(jsthread *thread, unsigned long thread_token,
		struct content *content, unsigned long realm_generation);

#endif /* NETSURF_JAVASCRIPT_JS_H_ */
