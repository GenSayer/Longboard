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

/**
 * \file
 * implementation of content handling for text/html scripts.
 */

#include "bearssl_hash.h"
#include <assert.h>
#include <ctype.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

#include "utils/config.h"
#include "utils/corestrings.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "netsurf/content.h"
#include "javascript/js.h"
#include "content/content_protected.h"
#include "content/content_factory.h"
#include "content/fetch.h"
#include "content/hlcache.h"

#include "html/html.h"
#include "html/private.h"
#include "html/csp.h"
#include "netsurf/misc.h"
#include "desktop/gui_internal.h"

typedef bool (script_handler_t)(struct jsthread *jsthread, const uint8_t *data, size_t size, const char *name);

static void module_fire_load(html_content *c, dom_node *node, bool ok);
static bool module_busy(html_content *c);
static bool module_failed(html_content *c, const char *url);
static void module_name(html_content *c, unsigned int i, char *buf,
		size_t len);


static script_handler_t *select_script_handler(content_type ctype)
{
	if (ctype == CONTENT_JS) {
		return js_exec;
	}
	return NULL;
}


/**
 * Run a script, with document.currentScript naming its element meanwhile.
 *
 * \a node is the script entry's own reference, copied out by the caller:
 * the script can add scripts and so reallocate c->scripts under it.
 */
static void
script_run(html_content *c, script_handler_t *handler, dom_node *node,
		const uint8_t *data, size_t size, const char *name)
{
	/* CSP without 'unsafe-eval': eval, Function and string timers are
	 * refused from now on (__nsCspLock in html5_dom.js) */
	if (c->csp != NULL && !c->csp_eval_locked && c->jsthread != NULL &&
			csp_blocks_eval(c->csp)) {
		static const char lock[] =
			"if(typeof __nsCspLock==='function')__nsCspLock();";
		c->csp_eval_locked = true;
		(void) js_exec(c->jsthread, (const uint8_t *) lock,
				sizeof(lock) - 1, "csp");
	}
	/* port: <template> children to template contents first (dom_event.c
	 * sets tpl_pending; __nsTplSweep in html5_dom.js) */
	if (c->tpl_pending && c->jsthread != NULL) {
		static const char sweep[] =
			"if(typeof __nsTplSweep==='function')__nsTplSweep();";
		c->tpl_pending = false;
		(void) js_exec(c->jsthread, (const uint8_t *) sweep,
				sizeof(sweep) - 1, "template");
	}
	if (node != NULL) {
		js_set_current_script(c->jsthread, node);
	}
	handler(c->jsthread, data, size, name);
	if (node != NULL && c->jsthread != NULL) {
		js_set_current_script(c->jsthread, NULL);
	}
}


/* legacy-Windows port: Subresource Integrity.  The strongest of sha256,
 * sha384 and sha512 named in the integrity attribute must match one of
 * its digests (base64); no attribute, or no algorithm we know, passes */
static void sri_b64(const unsigned char *d, size_t n, char *out)
{
	static const char t[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t i;
	for (i = 0; i < n; i += 3) {
		unsigned v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) |
			(i + 2 < n ? d[i + 2] : 0);
		*out++ = t[(v >> 18) & 63];
		*out++ = t[(v >> 12) & 63];
		*out++ = i + 1 < n ? t[(v >> 6) & 63] : '=';
		*out++ = i + 2 < n ? t[v & 63] : '=';
	}
	*out = 0;
}

static bool
script_integrity_ok(dom_node *node, const uint8_t *data, size_t size)
{
	static dom_string *key = NULL;
	static const char *const alg[] = { "sha512-", "sha384-", "sha256-" };
	dom_string *attr = NULL;
	unsigned char dig[64];
	char want[100];
	const char *s, *p;
	int a, best = -1;
	bool ok = false;

	if (node == NULL || (key == NULL && dom_string_create(
			(const uint8_t *) "integrity", 9, &key) != DOM_NO_ERR))
		return true;
	if (dom_element_get_attribute(node, key, &attr) != DOM_NO_ERR ||
			attr == NULL)
		return true;
	s = dom_string_data(attr);
	for (a = 0; a < 3 && best < 0; a++)
		if (strstr(s, alg[a]) != NULL)
			best = a;
	if (best < 0) {
		dom_string_unref(attr);
		return true;
	}
	if (best == 0) {
		br_sha512_context h;
		br_sha512_init(&h); br_sha512_update(&h, data, size);
		br_sha512_out(&h, dig); sri_b64(dig, 64, want);
	} else if (best == 1) {
		br_sha384_context h;
		br_sha384_init(&h); br_sha384_update(&h, data, size);
		br_sha384_out(&h, dig); sri_b64(dig, 48, want);
	} else {
		br_sha256_context h;
		br_sha256_init(&h); br_sha256_update(&h, data, size);
		br_sha256_out(&h, dig); sri_b64(dig, 32, want);
	}
	for (p = s; !ok && (p = strstr(p, alg[best])) != NULL; ) {
		size_t n = strlen(want);
		p += strlen(alg[best]);
		if (strncmp(p, want, n) == 0 && (p[n] == 0 || p[n] == ' ' ||
				p[n] == '\t' || p[n] == '\n' || p[n] == '?'))
			ok = true;
	}
	dom_string_unref(attr);
	if (!ok)
		NSLOG(netsurf, INFO, ("script integrity mismatch: not run"));
	return ok;
}


/**
 * legacy-Windows port: a blob: URL (URL.createObjectURL in the page's
 * script; old Reddit's login page adds one as a script) can't be fetched,
 * so its Blob's bytes become a data: URL and the usual fetch path runs it,
 * async with load and error events, classic or module. Called after the
 * CSP check, which sees the blob: URL.
 *
 * \param c    The page
 * \param url  The script's URL; replaced (the old one unreferenced) when it
 *             is a blob: URL the page made
 */
static void script_blob_to_data(html_content *c, nsurl **url)
{
	const char *u = nsurl_access(*url);
	char *bytes, *type, *d;
	size_t len, tl;
	nsurl *du;

	if (strncasecmp(u, "blob:", 5) != 0 || c->jsthread == NULL)
		return;
	bytes = js_blob_bytes(c->jsthread, u, &len, &type);
	if (bytes == NULL) {
		NSLOG(netsurf, INFO, ("no blob for %s", u));
		return;
	}
	if (type[0] == 0) {
		free(type);
		type = strdup("text/javascript");
	}
	tl = type != NULL ? strlen(type) : 0;
	d = malloc(5 + tl + 8 + (len + 2) / 3 * 4 + 1);
	if (d != NULL && type != NULL) {
		memcpy(d, "data:", 5);
		memcpy(d + 5, type, tl);
		memcpy(d + 5 + tl, ";base64,", 8);
		sri_b64((const unsigned char *) bytes, len, d + 5 + tl + 8);
		if (nsurl_create(d, &du) == NSERROR_OK) {
			NSLOG(netsurf, INFO, ("blob script %s: %u bytes", u,
					(unsigned int) len));
			nsurl_unref(*url);
			*url = du;
		}
	}
	free(d);
	free(type);
	free(bytes);
}


/**
 * Fire load (\a ok) or error at an external script's element, once it has
 * run or failed. A loader that inserted the script waits on these.
 */
static void
script_fire_load(html_content *c, dom_node *node, bool ok)
{
	if (node != NULL && c->jsthread != NULL) {
		js_fire_script_load(c->jsthread, node, ok ? 1 : 0);
	}
}


struct script_error_entry {
	html_content *c;
	dom_node *node;
};

static void script_error_cb(void *p)
{
	struct script_error_entry *e = p;

	if (html_reconvert_is_live(&e->c->base)) {
		script_fire_load(e->c, e->node, false);
	}
	dom_node_unref(e->node);
	free(e);
}

/** Fire error at \a node's script element once the current task is over */
static void script_error_later(html_content *c, dom_node *node)
{
	struct script_error_entry *e;

	if (node == NULL || c->jsthread == NULL)
		return;
	e = malloc(sizeof(*e));
	if (e == NULL)
		return;
	e->c = c;
	e->node = dom_node_ref(node);
	if (guit->misc->schedule(0, script_error_cb, e) != NSERROR_OK) {
		dom_node_unref(e->node);
		free(e);
	}
}


/* exported internal interface documented in html/html_internal.h */
nserror html_script_exec(html_content *c, bool allow_defer)
{
	unsigned int i;
	struct html_script *s;
	script_handler_t *script_handler;
	bool have_run_something = false;

	if (c->jsthread == NULL) {
		return NSERROR_BAD_PARAMETER;
	}

	for (i = 0, s = c->scripts; i != c->scripts_count; i++, s++) {
		if (s->already_started) {
			continue;
		}

		if (s->type == HTML_SCRIPT_MODULE) {
			/* deferred, in order with defer scripts, once
			 * every module the page asked for is compiled */
			char name[600];
			const char *url;
			dom_node *node = s->node;
			bool external = s->defer;
			int ok;

			if (!(allow_defer || c->conversion_begun) ||
					module_busy(c))
				continue;
			s->already_started = true;
			if (external) {
				url = dom_string_data(s->data.string);
			} else {
				module_name(c, i, name, sizeof(name));
				url = name;
			}
			if (external && module_failed(c, url)) {
				module_fire_load(c, node, false);
			} else {
				/* an import that failed fails the script
				 * (error); one that throws still loaded */
				ok = js_module_run(c->jsthread, url);
				if (external || ok < 0)
					module_fire_load(c, node, ok >= 0);
			}
			have_run_something = true;
			s = &(c->scripts[i]);
			continue;
		}

		if ((s->type == HTML_SCRIPT_ASYNC) ||
		    (allow_defer && (s->type == HTML_SCRIPT_DEFER))) {
			/* ensure script content is present */
			if (s->data.handle == NULL)
				continue;

			/* ensure script content fetch status is not an error */
			if (content_get_status(s->data.handle) ==
					CONTENT_STATUS_ERROR)
				continue;

			/* ensure script handler for content type */
			script_handler = select_script_handler(
					content_get_type(s->data.handle));
			if (script_handler == NULL)
				continue; /* unsupported type */

			if (content_get_status(s->data.handle) ==
					CONTENT_STATUS_DONE) {
				/* external script is now available */
				const uint8_t *data;
				size_t size;
				dom_node *node = s->node;
				bool sri;
				data = content_get_source_data(
						s->data.handle, &size );
				/* mark it first: the script can re-enter here */
				s->already_started = true;
				sri = script_integrity_ok(node, data, size);
				if (sri)
					script_run(c, script_handler, node, data, size,
					       nsurl_access(hlcache_handle_get_url(s->data.handle)));
				have_run_something = true;
				script_fire_load(c, node, sri);
				/* We have to re-acquire this here since the
				 * c->scripts array may have been reallocated
				 * as a result of executing this script.
				 */
				s = &(c->scripts[i]);
			}
		}
	}

	if (have_run_something) {
		return html_proceed_to_done(c);
	}

	return NSERROR_OK;
}

/* create new html script entry */
static struct html_script *
html_process_new_script(html_content *c,
			dom_node *node,
			dom_string *mimetype,
			enum html_script_type type)
{
	struct html_script *nscript;
	/* add space for new script entry */
	nscript = realloc(c->scripts,
			  sizeof(struct html_script) * (c->scripts_count + 1));
	if (nscript == NULL) {
		return NULL;
	}

	c->scripts = nscript;

	/* increment script entry count */
	nscript = &c->scripts[c->scripts_count];
	c->scripts_count++;

	nscript->already_started = false;
	nscript->parser_inserted = false;
	nscript->force_async = true;
	nscript->ready_exec = false;
	nscript->async = false;
	nscript->defer = false;

	nscript->type = type;

	/* legacy-Windows port: a failed fetch (blob: src, which old Reddit's
	 * login page adds) left the handle unset, and html_saw_insecure_scripts
	 * read it when the page info changed */
	memset(&nscript->data, 0, sizeof(nscript->data));

	nscript->mimetype = dom_string_ref(mimetype); /* reference mimetype */
	nscript->node = dom_node_ref(node);

	return nscript;
}

/**
 * Callback for asyncronous scripts
 */
static nserror
convert_script_async_cb(hlcache_handle *script,
			  const hlcache_event *event,
			  void *pw)
{
	html_content *parent = pw;
	unsigned int i;
	struct html_script *s;

	/* Find script */
	for (i = 0, s = parent->scripts; i != parent->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_ASYNC && s->data.handle == script)
			break;
	}

	assert(i != parent->scripts_count);

	switch (event->type) {
	case CONTENT_MSG_LOADING:
		break;

	case CONTENT_MSG_READY:
		break;

	case CONTENT_MSG_DONE:
		NSLOG(netsurf, INFO, ("script %d done '%s'", i,
		      nsurl_access(hlcache_handle_get_url(script))));
		parent->base.active--;
		NSLOG(netsurf, INFO, ("%d fetches active", parent->base.active));

		break;

	case CONTENT_MSG_ERROR:
		NSLOG(netsurf, INFO, ("script %s failed: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg));
		js_diag_writef("script %s failed to load: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg);

		hlcache_handle_release(script);
		s->data.handle = NULL;
		parent->base.active--;
		script_fire_load(parent, s->node, false);
		/* the error handler may have reallocated parent->scripts */
		s = &(parent->scripts[i]);
		NSLOG(netsurf, INFO, ("%d fetches active", parent->base.active));

		break;

	default:
		break;
	}

	/* if there are no active fetches remaining begin post parse
	 * conversion
	 */
	if (html_can_begin_conversion(parent)) {
		html_begin_conversion(parent);
	}

	/* if we have already started converting though, then we can handle the
	 * scripts as they come in.
	 */
	else if (parent->conversion_begun) {
		return html_script_exec(parent, false);
	}

	return NSERROR_OK;
}

/**
 * Callback for defer scripts
 */
static nserror
convert_script_defer_cb(hlcache_handle *script,
			  const hlcache_event *event,
			  void *pw)
{
	html_content *parent = pw;
	unsigned int i;
	struct html_script *s;

	/* Find script */
	for (i = 0, s = parent->scripts; i != parent->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_DEFER && s->data.handle == script)
			break;
	}

	assert(i != parent->scripts_count);

	switch (event->type) {

	case CONTENT_MSG_DONE:
		NSLOG(netsurf, INFO, ("script %d done '%s'", i,
		      nsurl_access(hlcache_handle_get_url(script))));
		parent->base.active--;
		NSLOG(netsurf, INFO, ("%d fetches active", parent->base.active));

		break;

	case CONTENT_MSG_ERROR:
		NSLOG(netsurf, INFO, ("script %s failed: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg));
		js_diag_writef("script %s failed to load: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg);

		hlcache_handle_release(script);
		s->data.handle = NULL;
		parent->base.active--;
		script_fire_load(parent, s->node, false);
		/* the error handler may have reallocated parent->scripts */
		s = &(parent->scripts[i]);
		NSLOG(netsurf, INFO, ("%d fetches active", parent->base.active));

		break;

	default:
		break;
	}

	/* if there are no active fetches remaining begin post parse
	 * conversion
	 */
	if (html_can_begin_conversion(parent)) {
		html_begin_conversion(parent);
	}

	return NSERROR_OK;
}

/**
 * Callback for syncronous scripts
 */
static nserror
convert_script_sync_cb(hlcache_handle *script,
			  const hlcache_event *event,
			  void *pw)
{
	html_content *parent = pw;
	unsigned int i;
	struct html_script *s;
	script_handler_t *script_handler;
	dom_hubbub_error err;
	unsigned int active_sync_scripts = 0;

	/* Count sync scripts which have yet to complete (other than us) */
	for (i = 0, s = parent->scripts; i != parent->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_SYNC &&
		    s->data.handle != script && s->already_started == false) {
			active_sync_scripts++;
		}
	}

	/* Find script */
	for (i = 0, s = parent->scripts; i != parent->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_SYNC && s->data.handle == script)
			break;
	}

	assert(i != parent->scripts_count);

	switch (event->type) {
	case CONTENT_MSG_DONE:
		NSLOG(netsurf, INFO, ("script %d done '%s'", i,
		      nsurl_access(hlcache_handle_get_url(script))));
		parent->base.active--;
		NSLOG(netsurf, INFO, ("%d fetches active", parent->base.active));

		s->already_started = true;

		/* attempt to execute script */
		script_handler = select_script_handler(content_get_type(s->data.handle));
		if (script_handler != NULL && parent->jsthread != NULL) {
			/* script has a handler */
			const uint8_t *data;
			size_t size;
			dom_node *node = s->node;
			bool sri;
			data = content_get_source_data(s->data.handle, &size );
			sri = script_integrity_ok(node, data, size);
			if (sri)
				script_run(parent, script_handler, node, data, size,
				       nsurl_access(hlcache_handle_get_url(s->data.handle)));
			script_fire_load(parent, node, sri);
			/* the script may have reallocated parent->scripts */
			s = &(parent->scripts[i]);
		}

		/* continue parse */
		if (parent->parser != NULL && active_sync_scripts == 0) {
			err = dom_hubbub_parser_pause(parent->parser, false);
			if (err != DOM_HUBBUB_OK) {
				NSLOG(netsurf, INFO, ("unpause returned 0x%x", err));
			}
		}

		break;

	case CONTENT_MSG_ERROR:
		NSLOG(netsurf, INFO, ("script %s failed: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg));
		js_diag_writef("script %s failed to load: %s",
		      nsurl_access(hlcache_handle_get_url(script)),
		      event->data.errordata.errormsg);

		hlcache_handle_release(script);
		s->data.handle = NULL;
		parent->base.active--;
		script_fire_load(parent, s->node, false);
		/* the error handler may have reallocated parent->scripts */
		s = &(parent->scripts[i]);

		NSLOG(netsurf, INFO, ("%d fetches active", parent->base.active));

		s->already_started = true;

		/* continue parse */
		if (parent->parser != NULL && active_sync_scripts == 0) {
			err = dom_hubbub_parser_pause(parent->parser, false);
			if (err != DOM_HUBBUB_OK) {
				NSLOG(netsurf, INFO, ("unpause returned 0x%x", err));
			}
		}

		break;

	default:
		break;
	}

	/* if there are no active fetches remaining begin post parse
	 * conversion
	 */
	if (html_can_begin_conversion(parent)) {
		html_begin_conversion(parent);
	}

	return NSERROR_OK;
}

/**
 * process a script with a src tag
 */
static dom_hubbub_error
exec_src_script(html_content *c,
		dom_node *node,
		dom_string *mimetype,
		dom_string *src)
{
	nserror ns_error;
	nsurl *joined;
	hlcache_child_context child;
	struct html_script *nscript;
	bool async;
	bool defer;
	enum html_script_type script_type;
	hlcache_handle_callback script_cb;
	dom_hubbub_error ret = DOM_HUBBUB_OK;
	dom_exception exc; /* returned by libdom functions */

	/* src url */
	ns_error = nsurl_join(c->base_url, dom_string_data(src), &joined);
	if (ns_error != NSERROR_OK) {
		content_broadcast_error(&c->base, NSERROR_NOMEM, NULL);
		return DOM_HUBBUB_NOMEM;
	}

	NSLOG(netsurf, INFO, ("script %i '%s'", c->scripts_count,
	      nsurl_access(joined)));

	if (c->csp != NULL) {
		char *nonce = csp_node_nonce(node);
		bool ok = csp_allows_url(c->csp, CSP_SCRIPT_SRC_ELEM, joined,
				nonce, csp_node_parser_inserted(node));
		free(nonce);
		if (!ok) {
			/* refused: the element's error event, no fetch */
			nsurl_unref(joined);
			script_fire_load(c, node, false);
			return DOM_HUBBUB_OK;
		}
	}
	script_blob_to_data(c, &joined);

	/* there are three ways to process the script tag at this point:
	 *
	 * Syncronously  pause the parent parse and continue after
	 *                 the script has downloaded and executed. (default)
	 * Async         Start the script downloading and execute it when it
	 *                 becomes available.
	 * Defered       Start the script downloading and execute it when
	 *                 the page has completed parsing, may be set along
	 *                 with async where it is ignored.
	 */

	/* we interpret the presence of the async and defer attribute
	 * as true and ignore its value, technically only the empty
	 * value or the attribute name itself are valid. However
	 * various browsers interpret this in various ways the most
	 * compatible approach is to be liberal and accept any
	 * value. Note setting the values to "false" still makes them true!
	 */
	exc = dom_element_has_attribute(node, corestring_dom_async, &async);
	if (exc != DOM_NO_ERR) {
		return DOM_HUBBUB_OK; /* dom error */
	}

	if (c->parse_completed) {
		/* After parse completed, all scripts are essentially async */
		async = true;
		defer = false;
	}

	if (async) {
		/* asyncronous script */
		script_type = HTML_SCRIPT_ASYNC;
		script_cb = convert_script_async_cb;

	} else {
		exc = dom_element_has_attribute(node,
						corestring_dom_defer, &defer);
		if (exc != DOM_NO_ERR) {
			return DOM_HUBBUB_OK; /* dom error */
		}

		if (defer) {
			/* defered script */
			script_type = HTML_SCRIPT_DEFER;
			script_cb = convert_script_defer_cb;
		} else {
			/* syncronous script */
			script_type = HTML_SCRIPT_SYNC;
			script_cb = convert_script_sync_cb;
		}
	}

	nscript = html_process_new_script(c, node, mimetype, script_type);
	if (nscript == NULL) {
		nsurl_unref(joined);
		content_broadcast_error(&c->base, NSERROR_NOMEM, NULL);
		return DOM_HUBBUB_NOMEM;
	}

	/* set up child fetch encoding and quirks */
	child.charset = c->encoding;
	child.quirks = c->base.quirks;

	ns_error = hlcache_handle_retrieve(joined,
					   0,
					   content_get_url(&c->base),
					   NULL,
					   script_cb,
					   c,
					   &child,
					   CONTENT_SCRIPT,
					   &nscript->data.handle);


	nsurl_unref(joined);

	if (ns_error != NSERROR_OK) {
		/* @todo Deal with fetch error better. currently assume
		 * fetch never became active
		 */
		/* mark duff script fetch as already started */
		nscript->already_started = true;
		nscript->data.handle = NULL;
		/* legacy-Windows port: the element's error event, from the
		 * scheduler as a failed fetch's would be (a revoked blob:
		 * URL, an unknown scheme); mainline fired nothing */
		script_error_later(c, node);
		NSLOG(netsurf, INFO, ("Fetch failed with error %d", ns_error));
	} else {
		/* update base content active fetch count */
		c->base.active++;
		NSLOG(netsurf, INFO, ("%d fetches active", c->base.active));

		switch (script_type) {
		case HTML_SCRIPT_SYNC:
			ret =  DOM_HUBBUB_HUBBUB_ERR | HUBBUB_PAUSED;
			break;

		case HTML_SCRIPT_ASYNC:
			break;

		case HTML_SCRIPT_DEFER:
			break;

		default:
			assert(0);
		}
	}

	return ret;
}

static dom_hubbub_error
exec_inline_script(html_content *c, dom_node *node, dom_string *mimetype)
{
	dom_string *script;
	dom_exception exc; /* returned by libdom functions */
	struct lwc_string_s *lwcmimetype;
	script_handler_t *script_handler;
	struct html_script *nscript;

	/* does not appear to be a src so script is inline content */
	exc = dom_node_get_text_content(node, &script);
	if ((exc != DOM_NO_ERR) || (script == NULL)) {
		return DOM_HUBBUB_OK; /* no contents, skip */
	}

	nscript = html_process_new_script(c, node, mimetype, HTML_SCRIPT_INLINE);
	if (nscript == NULL) {
		dom_string_unref(script);

		content_broadcast_error(&c->base, NSERROR_NOMEM, NULL);
		return DOM_HUBBUB_NOMEM;

	}

	nscript->data.string = script;
	nscript->already_started = true;

	/* ensure script handler for content type */
	exc = dom_string_intern(mimetype, &lwcmimetype);
	if (exc != DOM_NO_ERR) {
		return DOM_HUBBUB_DOM;
	}

	script_handler = select_script_handler(content_factory_type_from_mime_type(lwcmimetype));
	lwc_string_unref(lwcmimetype);

	/* CSP judges only script that would run: not JSON data blocks,
	 * import maps or other types without a handler */
	if (script_handler != NULL && c->csp != NULL) {
		char *nonce = csp_node_nonce(node);
		bool ok = csp_allows_inline(c->csp, CSP_SCRIPT_SRC_ELEM, nonce,
				dom_string_data(script),
				dom_string_byte_length(script));
		free(nonce);
		if (!ok)
			script_handler = NULL;
	}

	if (script_handler != NULL) {
		script_run(c, script_handler, node,
			       (const uint8_t *)dom_string_data(script),
			       dom_string_byte_length(script),
			       "?inline script?");
	}
	return DOM_HUBBUB_OK;
}


/* ---- module scripts ------------------------------------------------
 *
 * <script type="module"> was run as a classic script, so its first import
 * was a syntax error (css3test.com and browserscore.dev run all their
 * tests from modules). Now each module the page needs, entry or import,
 * is fetched once (keyed by absolute URL) and compiled as it arrives
 * (js_module_compile), which names what it imports; those are fetched in
 * turn. Every fetch counts in base.active, so conversion, and with it the
 * deferred scripts and the module scripts in document order, waits for
 * the whole graph. A module script added later runs once nothing is being
 * fetched. Classic scripts with nomodule are skipped.
 */
struct html_module {
	struct html_module *next;
	html_content *c;
	char *url;		/* absolute; the module's name in QuickJS */
	hlcache_handle *h;	/* its fetch, released with the page */
	bool pending;		/* still fetching */
	bool failed;		/* fetch failed */
};
static struct html_module *html_modules = NULL;

static struct html_module *module_find(html_content *c, const char *url)
{
	struct html_module *m;

	for (m = html_modules; m != NULL; m = m->next) {
		if (m->c == c && strcmp(m->url, url) == 0)
			return m;
	}
	return NULL;
}

static bool module_busy(html_content *c)
{
	struct html_module *m;

	for (m = html_modules; m != NULL; m = m->next) {
		if (m->c == c && m->pending)
			return true;
	}
	return false;
}

static bool module_failed(html_content *c, const char *url)
{
	struct html_module *m = module_find(c, url);

	return m == NULL || m->failed;
}

/* the name an inline module is compiled under: the base URL, which its
 * imports resolve against, with a fragment to tell it apart */
static void module_name(html_content *c, unsigned int i, char *buf,
		size_t len)
{
	snprintf(buf, len, "%s#inline-module-%u",
			c->base_url != NULL ? nsurl_access(c->base_url) : "",
			i);
	buf[len - 1] = '\0';
}

static void module_fire_load(html_content *c, dom_node *node, bool ok)
{
	script_fire_load(c, node, ok);
}

static void module_fetch(html_content *c, const char *url);

/* compile one module and fetch what it imports */
static void module_compile(html_content *c, const char *url,
		const uint8_t *data, size_t size)
{
	char **reqs = NULL;
	int n = 0, i;

	if (c->jsthread == NULL)
		return;
	if (js_module_compile(c->jsthread, data, size, url, &reqs, &n)) {
		for (i = 0; i < n; i++) {
			nsurl *iu = NULL;

			/* an import comes from a trusted module: with
			 * 'strict-dynamic' that is enough */
			if (c->csp != NULL &&
			    nsurl_create(reqs[i], &iu) == NSERROR_OK) {
				bool ok = csp_allows_url(c->csp,
						CSP_SCRIPT_SRC_ELEM, iu,
						NULL, false);
				nsurl_unref(iu);
				if (!ok) {
					free(reqs[i]);
					continue;
				}
			}
			module_fetch(c, reqs[i]);
			free(reqs[i]);
		}
		free(reqs);
	}
}

/* run whatever can run now that a fetch has settled */
static void module_settled(html_content *c)
{
	if (c->jsthread != NULL)
		js_module_imports_settle(c->jsthread, module_busy(c));
	if (html_can_begin_conversion(c)) {
		html_begin_conversion(c);
	} else if (c->conversion_begun && !module_busy(c)) {
		(void) html_script_exec(c, false);
	}
	/* a module fetched for import() may be the last thing the page
	 * waited for: nothing else would then fire load and finish it */
	if (c->conversion_begun)
		(void) html_proceed_to_done(c);
}

static nserror
module_fetch_cb(hlcache_handle *handle, const hlcache_event *event, void *pw)
{
	struct html_module *m = pw;
	html_content *c = m->c;
	const uint8_t *data;
	size_t size;

	switch (event->type) {
	case CONTENT_MSG_DONE:
		m->pending = false;
		c->base.active--;
		data = content_get_source_data(handle, &size);
		module_compile(c, m->url, data, size);
		break;

	case CONTENT_MSG_ERROR:
		NSLOG(netsurf, INFO, ("module %s failed: %s", m->url,
		      event->data.errordata.errormsg));
		js_diag_writef("module %s failed to load: %s", m->url,
		      event->data.errordata.errormsg);
		m->pending = false;
		m->failed = true;
		c->base.active--;
		break;

	default:
		return NSERROR_OK;
	}

	module_settled(c);
	return NSERROR_OK;
}

static void module_fetch(html_content *c, const char *url)
{
	struct html_module *m;
	hlcache_child_context child;
	nsurl *nu;
	nserror err;

	if (module_find(c, url) != NULL)
		return;
	m = calloc(1, sizeof(*m));
	if (m == NULL)
		return;
	m->url = strdup(url);
	if (m->url == NULL) {
		free(m);
		return;
	}
	m->c = c;
	m->failed = true;
	m->next = html_modules;
	html_modules = m;

	if (nsurl_create(url, &nu) != NSERROR_OK)
		return;
	child.charset = c->encoding;
	child.quirks = c->base.quirks;
	err = hlcache_handle_retrieve(nu, 0, content_get_url(&c->base), NULL,
			module_fetch_cb, m, &child, CONTENT_SCRIPT, &m->h);
	nsurl_unref(nu);
	if (err != NSERROR_OK) {
		m->h = NULL;
		return;
	}
	m->failed = false;
	m->pending = true;
	c->base.active++;
	NSLOG(netsurf, INFO, ("module '%s', %d fetches active", url,
	      c->base.active));
}

/* import() of modules already fetched (or failed): settle it outside
 * the job that asked */
static void module_imports_later(void *p)
{
	html_content *c = p;

	if (html_reconvert_is_live(&c->base) && c->jsthread != NULL)
		js_module_imports_settle(c->jsthread, module_busy(c));
}

/* exported interface documented in html/private.h */
void html_module_import(html_content *c, const char *url)
{
	nsurl *iu = NULL;

	if (c->csp != NULL && nsurl_create(url, &iu) == NSERROR_OK) {
		bool ok = csp_allows_url(c->csp, CSP_SCRIPT_SRC_ELEM, iu,
				NULL, false);
		nsurl_unref(iu);
		if (!ok) {
			(void) guit->misc->schedule(0, module_imports_later, c);
			return;
		}
	}
	module_fetch(c, url);
	if (!module_busy(c))
		(void) guit->misc->schedule(0, module_imports_later, c);
}

/* a module script added after the page converted, with nothing to fetch */
static void module_run_later(void *p)
{
	html_content *c = p;

	if (html_reconvert_is_live(&c->base) && c->conversion_begun &&
			!module_busy(c))
		(void) html_script_exec(c, false);
}

static dom_hubbub_error
exec_module_script(html_content *c, dom_node *node, dom_string *mimetype,
		dom_string *src)
{
	struct html_script *nscript;
	dom_string *text = NULL;
	unsigned int idx = c->scripts_count;
	nsurl *joined = NULL;
	dom_exception exc;

	if (src != NULL) {
		if (nsurl_join(c->base_url, dom_string_data(src), &joined) !=
				NSERROR_OK)
			return DOM_HUBBUB_OK;
		if (c->csp != NULL) {
			char *nonce = csp_node_nonce(node);
			bool ok = csp_allows_url(c->csp, CSP_SCRIPT_SRC_ELEM,
					joined, nonce,
					csp_node_parser_inserted(node));
			free(nonce);
			if (!ok) {
				nsurl_unref(joined);
				return DOM_HUBBUB_OK;
			}
		}
		script_blob_to_data(c, &joined);
		exc = dom_string_create((const uint8_t *) nsurl_access(joined),
				nsurl_length(joined), &text);
		if (exc != DOM_NO_ERR) {
			nsurl_unref(joined);
			return DOM_HUBBUB_NOMEM;
		}
	} else {
		exc = dom_node_get_text_content(node, &text);
		if (exc != DOM_NO_ERR || text == NULL)
			return DOM_HUBBUB_OK;
		if (c->csp != NULL) {
			char *nonce = csp_node_nonce(node);
			bool ok = csp_allows_inline(c->csp,
					CSP_SCRIPT_SRC_ELEM, nonce,
					dom_string_data(text),
					dom_string_byte_length(text));
			free(nonce);
			if (!ok) {
				dom_string_unref(text);
				return DOM_HUBBUB_OK;
			}
		}
	}

	nscript = html_process_new_script(c, node, mimetype,
			HTML_SCRIPT_MODULE);
	if (nscript == NULL) {
		dom_string_unref(text);
		if (joined != NULL)
			nsurl_unref(joined);
		return DOM_HUBBUB_NOMEM;
	}
	nscript->data.string = text;
	nscript->defer = (src != NULL);

	if (joined != NULL) {
		NSLOG(netsurf, INFO, ("module script %u '%s'", idx,
		      nsurl_access(joined)));
		module_fetch(c, nsurl_access(joined));
		nsurl_unref(joined);
	} else {
		char name[600];

		module_name(c, idx, name, sizeof(name));
		module_compile(c, name, (const uint8_t *) dom_string_data(text),
				dom_string_byte_length(text));
	}
	if (c->conversion_begun && !module_busy(c))
		(void) guit->misc->schedule(0, module_run_later, c);
	return DOM_HUBBUB_OK;
}

/* whether a script element's type attribute says "module" */
static bool script_is_module(dom_string *type)
{
	const char *s = dom_string_data(type);
	size_t n = dom_string_byte_length(type);

	while (n > 0 && isspace((unsigned char) *s)) {
		s++;
		n--;
	}
	while (n > 0 && isspace((unsigned char) s[n - 1]))
		n--;
	return n == 6 && strncasecmp(s, "module", 6) == 0;
}

/* whether a script element's type attribute says "importmap" */
static bool script_is_importmap(dom_string *type)
{
	const char *s = dom_string_data(type);
	size_t n = dom_string_byte_length(type);

	while (n > 0 && isspace((unsigned char) *s)) {
		s++;
		n--;
	}
	while (n > 0 && isspace((unsigned char) s[n - 1]))
		n--;
	return n == 9 && strncasecmp(s, "importmap", 9) == 0;
}

/**
 * The type a script element is run as (port; HTML "prepare the script
 * element" steps 8-9): an empty type, or none with an empty or no
 * language, is JavaScript; with no type, a language L means "text/L";
 * a type matching one of the JavaScript MIME type essences (ASCII
 * whitespace trimmed, case ignored) becomes text/javascript.  Anything
 * else is returned as it is (module, importmap, data blocks).
 *
 * \param node  the script element
 * \return the type (a reference the caller unrefs)
 */
static dom_string *script_effective_type(dom_node *node)
{
	static const char * const js_types[] = {
		"application/ecmascript", "application/javascript",
		"application/x-ecmascript", "application/x-javascript",
		"text/ecmascript", "text/javascript", "text/javascript1.0",
		"text/javascript1.1", "text/javascript1.2", "text/javascript1.3",
		"text/javascript1.4", "text/javascript1.5", "text/jscript",
		"text/livescript", "text/x-ecmascript", "text/x-javascript"
	};
	static dom_string *language = NULL;
	dom_string *type = NULL, *lang = NULL;
	const char *s;
	size_t n, k;
	char buf[40];

	if (dom_element_get_attribute(node, corestring_dom_type, &type) !=
			DOM_NO_ERR)
		type = NULL;
	if (type == NULL) {
		if (language == NULL)
			(void) dom_string_create((const uint8_t *) "language",
					8, &language);
		if (language != NULL && dom_element_get_attribute(node,
				language, &lang) == DOM_NO_ERR && lang != NULL) {
			n = dom_string_byte_length(lang);
			if (n > 0 && n + 5 < sizeof(buf)) {
				memcpy(buf, "text/", 5);
				memcpy(buf + 5, dom_string_data(lang), n);
				(void) dom_string_create((const uint8_t *) buf,
						n + 5, &type);
			} else if (n > 0) {
				/* too long to be a JavaScript type */
				type = dom_string_ref(lang);
			}
			dom_string_unref(lang);
		}
		if (type == NULL)
			return dom_string_ref(corestring_dom_text_javascript);
	}

	s = dom_string_data(type);
	n = dom_string_byte_length(type);
	while (n > 0 && (*s == ' ' || *s == '\t' || *s == '\n' ||
			*s == '\f' || *s == '\r')) {
		s++;
		n--;
	}
	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
			s[n - 1] == '\n' || s[n - 1] == '\f' ||
			s[n - 1] == '\r'))
		n--;
	if (n == 0) {
		dom_string_unref(type);
		return dom_string_ref(corestring_dom_text_javascript);
	}
	for (k = 0; k < sizeof(js_types) / sizeof(js_types[0]); k++) {
		if (strlen(js_types[k]) == n &&
				strncasecmp(s, js_types[k], n) == 0) {
			dom_string_unref(type);
			return dom_string_ref(corestring_dom_text_javascript);
		}
	}
	return type;
}

/**
 * process script node parser callback
 *
 *
 */
dom_hubbub_error
html_process_script(void *ctx, dom_node *node)
{
	html_content *c = (html_content *)ctx;
	dom_exception exc; /* returned by libdom functions */
	dom_string *src, *mimetype;
	dom_hubbub_error err = DOM_HUBBUB_OK;

	/* ensure javascript context is available */
	/* We should only ever be here if scripting was enabled for this
	 * content so it's correct to make a javascript context if there
	 * isn't one already. */
	if (c->jsthread == NULL) {
		union content_msg_data msg_data;

		msg_data.jsthread = &c->jsthread;
		content_broadcast(&c->base, CONTENT_MSG_GETTHREAD, &msg_data);
		NSLOG(netsurf, INFO, ("javascript context %p ", c->jsthread));
		if (c->jsthread == NULL) {
			/* no context and it could not be created, abort */
			return DOM_HUBBUB_OK;
		}
	}

	NSLOG(netsurf, INFO, ("content %p parser %p node %p", c, c->parser,
	      node));

	mimetype = script_effective_type(node);

	exc = dom_element_get_attribute(node, corestring_dom_src, &src);
	if (exc != DOM_NO_ERR) {
		src = NULL;
	}
	if (src == NULL && script_is_importmap(mimetype)) {
		dom_string *text = NULL;

		if (dom_node_get_text_content(node, &text) == DOM_NO_ERR &&
				text != NULL) {
			js_module_importmap(c->jsthread,
					dom_string_data(text),
					dom_string_byte_length(text),
					c->base_url != NULL ?
					nsurl_access(c->base_url) : NULL);
			dom_string_unref(text);
		}
	} else if (script_is_module(mimetype)) {
		err = exec_module_script(c, node, mimetype, src);
	} else {
		/* a classic script for browsers without modules */
		static dom_string *nomodule = NULL;
		bool skip = false;

		if (nomodule == NULL) {
			(void) dom_string_create((const uint8_t *) "nomodule",
					8, &nomodule);
		}
		if (nomodule != NULL) {
			(void) dom_element_has_attribute(node, nomodule, &skip);
		}
		if (skip) {
			NSLOG(netsurf, INFO, ("nomodule script skipped"));
		} else if (src == NULL) {
			err = exec_inline_script(c, node, mimetype);
		} else {
			err = exec_src_script(c, node, mimetype, src);
		}
	}
	if (src != NULL) {
		dom_string_unref(src);
	}

	dom_string_unref(mimetype);

	return err;
}

/* exported internal interface documented in html/html_internal.h */
bool html_saw_insecure_scripts(html_content *htmlc)
{
	struct html_script *s;
	unsigned int i;

	for (i = 0, s = htmlc->scripts; i != htmlc->scripts_count; i++, s++) {
		if (s->type == HTML_SCRIPT_INLINE ||
				s->type == HTML_SCRIPT_MODULE) {
			/* Inline scripts are no less secure than their
			 * containing HTML content; module scripts' fetches
			 * are the page's modules, below */
			continue;
		}
		if (s->data.handle == NULL) {
			/* We've not begun loading this? */
			continue;
		}
		if (content_saw_insecure_objects(s->data.handle)) {
			return true;
		}
	}

	return false;
}

/* exported internal interface documented in html/html_internal.h */
nserror html_script_free(html_content *html)
{
	unsigned int i;
	struct html_module **pm = &html_modules, *m;

	/* the page's modules: releasing a fetch aborts it */
	while ((m = *pm) != NULL) {
		if (m->c == html) {
			*pm = m->next;
			if (m->h != NULL) {
				hlcache_handle_release(m->h);
			}
			if (m->pending) {
				html->base.active--;
			}
			free(m->url);
			free(m);
		} else {
			pm = &m->next;
		}
	}

	for (i = 0; i != html->scripts_count; i++) {
		if (html->scripts[i].mimetype != NULL) {
			dom_string_unref(html->scripts[i].mimetype);
		}
		if (html->scripts[i].node != NULL) {
			dom_node_unref(html->scripts[i].node);
		}

		switch (html->scripts[i].type) {
		case HTML_SCRIPT_INLINE:
			/* fallthrough */
		case HTML_SCRIPT_MODULE:
			if (html->scripts[i].data.string != NULL) {
				dom_string_unref(html->scripts[i].data.string);
			}
			break;
		case HTML_SCRIPT_SYNC:
			/* fallthrough */
		case HTML_SCRIPT_ASYNC:
			/* fallthrough */
		case HTML_SCRIPT_DEFER:
			if (html->scripts[i].data.handle != NULL) {
				hlcache_handle_release(html->scripts[i].data.handle);
			}
			break;
		}
	}
	free(html->scripts);

	return NSERROR_OK;
}
