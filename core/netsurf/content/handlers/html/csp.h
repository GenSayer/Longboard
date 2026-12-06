/*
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
 * Content Security Policy for HTML documents (legacy-Windows port).
 *
 * Policies come from Content-Security-Policy (enforced) and
 * Content-Security-Policy-Report-Only headers and from
 * <meta http-equiv="Content-Security-Policy"> in the head. The checks say
 * whether a load or an inline script/style may go ahead; every policy that
 * objects records a violation, which the page's script pump turns into a
 * securitypolicyviolation event. Reports are not sent anywhere.
 */

#ifndef NETSURF_HTML_CSP_H
#define NETSURF_HTML_CSP_H

#include <stdbool.h>
#include <stddef.h>

struct nsurl;

/** The directives that are checked (fetch directives and two others) */
enum csp_directive {
	CSP_DEFAULT_SRC,
	CSP_SCRIPT_SRC,
	CSP_SCRIPT_SRC_ELEM,
	CSP_SCRIPT_SRC_ATTR,
	CSP_STYLE_SRC,
	CSP_STYLE_SRC_ELEM,
	CSP_STYLE_SRC_ATTR,
	CSP_IMG_SRC,
	CSP_CONNECT_SRC,
	CSP_FONT_SRC,
	CSP_OBJECT_SRC,
	CSP_MEDIA_SRC,
	CSP_FRAME_SRC,
	CSP_CHILD_SRC,
	CSP_WORKER_SRC,
	CSP_MANIFEST_SRC,
	CSP_BASE_URI,
	CSP_FORM_ACTION,
	CSP_DIRECTIVE_COUNT
};

/** A recorded violation, for the securitypolicyviolation event */
struct csp_violation {
	char effective[24];	/**< effectiveDirective */
	char violated[24];	/**< violatedDirective (the one that applied) */
	char blocked[256];	/**< blockedURI: a URL, "inline" or "eval" */
	char sample[44];	/**< start of the inline text, if any */
	char policy[384];	/**< originalPolicy (may be cut short) */
	bool report_only;	/**< disposition "report" rather than "enforce" */
};

struct csp;

/** A document's policies; self is the document's URL */
struct csp *csp_create(struct nsurl *self);
void csp_destroy(struct csp *csp);

/** Add a policy. from_meta drops what <meta> may not set. */
void csp_add_policy(struct csp *csp, const char *text, size_t len,
		bool report_only, bool from_meta);

/** Whether any policy is in force (or reporting) */
bool csp_active(const struct csp *csp);

/**
 * May url be loaded for directive d? nonce is the element's nonce
 * attribute (or NULL); parser_inserted matters to 'strict-dynamic'.
 */
bool csp_allows_url(struct csp *csp, enum csp_directive d,
		struct nsurl *url, const char *nonce, bool parser_inserted);

/** May inline script/style text run (d: *_ELEM or *_ATTR)? */
bool csp_allows_inline(struct csp *csp, enum csp_directive d,
		const char *nonce, const char *text, size_t len);

/** May script compile strings (eval, Function; wasm for WebAssembly)? */
bool csp_allows_eval(struct csp *csp, bool wasm);

/** Whether an enforced policy forbids eval (without recording anything) */
bool csp_blocks_eval(const struct csp *csp);

/** Take the oldest recorded violation; false if none */
bool csp_next_violation(struct csp *csp, struct csp_violation *out);

struct dom_node;

/** an element's nonce attribute (malloc'd), or NULL */
char *csp_node_nonce(struct dom_node *node);

/** whether a script element was put there by the parser */
bool csp_node_parser_inserted(struct dom_node *node);

#endif
