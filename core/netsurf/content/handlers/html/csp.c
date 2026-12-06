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
 * Content Security Policy (CSP Level 3, the parts a browser without
 * reporting needs), legacy-Windows port. See csp.h.
 *
 * Source lists: 'none', 'self', *, scheme:, host sources (scheme, *.host,
 * port or *, path), 'unsafe-inline', 'unsafe-eval', 'wasm-unsafe-eval',
 * 'unsafe-hashes', 'nonce-...', 'sha256/384/512-...', 'strict-dynamic'.
 * Directives fall back as CSP 3 says (script-src-elem -> script-src ->
 * default-src, worker-src -> child-src -> script-src -> default-src, ...).
 */

#include "bearssl_hash.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>

#include <libwapcaplet/libwapcaplet.h>

#include <dom/dom.h>

#include "utils/log.h"
#include "utils/nsurl.h"

#include "html/csp.h"

#define CSP_MAX_VIOLATIONS 32

static const char *const csp_names[CSP_DIRECTIVE_COUNT] = {
	"default-src", "script-src", "script-src-elem", "script-src-attr",
	"style-src", "style-src-elem", "style-src-attr", "img-src",
	"connect-src", "font-src", "object-src", "media-src", "frame-src",
	"child-src", "worker-src", "manifest-src", "base-uri", "form-action"
};

/* each directive's fallbacks, in order, ending in -1 */
static const int csp_fallback[CSP_DIRECTIVE_COUNT][5] = {
	{ CSP_DEFAULT_SRC, -1 },
	{ CSP_SCRIPT_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_SCRIPT_SRC_ELEM, CSP_SCRIPT_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_SCRIPT_SRC_ATTR, CSP_SCRIPT_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_STYLE_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_STYLE_SRC_ELEM, CSP_STYLE_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_STYLE_SRC_ATTR, CSP_STYLE_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_IMG_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_CONNECT_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_FONT_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_OBJECT_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_MEDIA_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_FRAME_SRC, CSP_CHILD_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_CHILD_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_WORKER_SRC, CSP_CHILD_SRC, CSP_SCRIPT_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_MANIFEST_SRC, CSP_DEFAULT_SRC, -1 },
	{ CSP_BASE_URI, -1 },
	{ CSP_FORM_ACTION, -1 }
};

struct csp_policy {
	struct csp_policy *next;
	bool report_only;
	char *text;				/**< the whole policy */
	char *dir[CSP_DIRECTIVE_COUNT];		/**< source lists, or NULL */
};

struct csp {
	struct csp_policy *policies;
	char self_scheme[16];
	char self_host[256];
	int self_port;
	struct csp_violation v[CSP_MAX_VIOLATIONS];
	int v_head, v_count;
	/** style attributes are read again on every box rebuild: report
	 * the first refused one only */
	bool attr_style_reported;
};


/* ---- helpers ---- */

static int csp_default_port(const char *scheme)
{
	if (strcasecmp(scheme, "http") == 0 || strcasecmp(scheme, "ws") == 0)
		return 80;
	if (strcasecmp(scheme, "https") == 0 || strcasecmp(scheme, "wss") == 0)
		return 443;
	if (strcasecmp(scheme, "ftp") == 0)
		return 21;
	return -1;
}

static void csp_component(struct nsurl *url, nsurl_component part,
		char *buf, size_t size)
{
	lwc_string *s = nsurl_get_component(url, part);
	size_t n;

	buf[0] = '\0';
	if (s == NULL)
		return;
	n = lwc_string_length(s);
	if (n >= size)
		n = size - 1;
	memcpy(buf, lwc_string_data(s), n);
	buf[n] = '\0';
	lwc_string_unref(s);
}

/** URL parts, lower case scheme and host, port resolved */
struct csp_url {
	char scheme[16];
	char host[256];
	int port;
	char path[512];
};

static void csp_split_url(struct nsurl *url, struct csp_url *u)
{
	char port[16];
	size_t i;

	csp_component(url, NSURL_SCHEME, u->scheme, sizeof(u->scheme));
	csp_component(url, NSURL_HOST, u->host, sizeof(u->host));
	csp_component(url, NSURL_PORT, port, sizeof(port));
	csp_component(url, NSURL_PATH, u->path, sizeof(u->path));
	for (i = 0; u->scheme[i] != '\0'; i++)
		if (u->scheme[i] >= 'A' && u->scheme[i] <= 'Z')
			u->scheme[i] = (char) (u->scheme[i] + 32);
	for (i = 0; u->host[i] != '\0'; i++)
		if (u->host[i] >= 'A' && u->host[i] <= 'Z')
			u->host[i] = (char) (u->host[i] + 32);
	u->port = port[0] != '\0' ? atoi(port) : csp_default_port(u->scheme);
	if (u->path[0] == '\0')
		strcpy(u->path, "/");
}

/** a token of the list starting at *p; false at the end */
static bool csp_token(const char **p, const char **tok, size_t *len)
{
	const char *s = *p;

	while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r' ||
			*s == '\f')
		s++;
	if (*s == '\0')
		return false;
	*tok = s;
	while (*s != '\0' && *s != ' ' && *s != '\t' && *s != '\n' &&
			*s != '\r' && *s != '\f')
		s++;
	*len = (size_t) (s - *tok);
	*p = s;
	return true;
}

static bool csp_tok_is(const char *tok, size_t len, const char *word)
{
	return strlen(word) == len && strncasecmp(tok, word, len) == 0;
}

/** whether the list holds a token (case insensitive) */
static bool csp_list_has(const char *list, const char *word)
{
	const char *p = list, *tok;
	size_t len;

	while (csp_token(&p, &tok, &len))
		if (csp_tok_is(tok, len, word))
			return true;
	return false;
}

/** whether the list holds a nonce or hash source */
static bool csp_list_has_nonce_or_hash(const char *list)
{
	const char *p = list, *tok;
	size_t len;

	while (csp_token(&p, &tok, &len)) {
		if (len > 7 && strncasecmp(tok, "'nonce-", 7) == 0)
			return true;
		if (len > 8 && (strncasecmp(tok, "'sha256-", 8) == 0 ||
				strncasecmp(tok, "'sha384-", 8) == 0 ||
				strncasecmp(tok, "'sha512-", 8) == 0))
			return true;
	}
	return false;
}

/** whether the list holds 'nonce-<nonce>' */
static bool csp_list_has_nonce(const char *list, const char *nonce)
{
	const char *p = list, *tok;
	size_t len, nl;

	if (nonce == NULL || nonce[0] == '\0')
		return false;
	nl = strlen(nonce);
	while (csp_token(&p, &tok, &len)) {
		if (len == nl + 8 && strncasecmp(tok, "'nonce-", 7) == 0 &&
				strncmp(tok + 7, nonce, nl) == 0 &&
				tok[len - 1] == '\'')
			return true;
	}
	return false;
}

static void csp_b64(const unsigned char *d, size_t n, char *out)
{
	static const char t[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
		"0123456789+/";
	size_t i;
	unsigned long v;

	for (i = 0; i + 2 < n; i += 3) {
		v = ((unsigned long) d[i] << 16) |
			((unsigned long) d[i + 1] << 8) | d[i + 2];
		*out++ = t[(v >> 18) & 63]; *out++ = t[(v >> 12) & 63];
		*out++ = t[(v >> 6) & 63]; *out++ = t[v & 63];
	}
	if (n - i == 1) {
		v = (unsigned long) d[i] << 16;
		*out++ = t[(v >> 18) & 63]; *out++ = t[(v >> 12) & 63];
	} else if (n - i == 2) {
		v = ((unsigned long) d[i] << 16) |
			((unsigned long) d[i + 1] << 8);
		*out++ = t[(v >> 18) & 63]; *out++ = t[(v >> 12) & 63];
		*out++ = t[(v >> 6) & 63];
	}
	*out = '\0';	/* no '=' padding: compared without it */
}

/** compare a hash source's base64 (or base64url) with ours, unpadded */
static bool csp_b64_equal(const char *src, size_t len, const char *ours)
{
	size_t i;

	while (len > 0 && src[len - 1] == '=')
		len--;
	if (len != strlen(ours))
		return false;
	for (i = 0; i < len; i++) {
		char c = src[i];
		if (c == '-') c = '+';
		else if (c == '_') c = '/';
		if (c != ours[i])
			return false;
	}
	return true;
}

/** whether the list holds a hash of text */
static bool csp_list_has_hash(const char *list, const char *text, size_t n)
{
	const char *p = list, *tok;
	size_t len;
	unsigned char dig[64];
	char b[96];
	bool have256 = false, have384 = false, have512 = false;
	char h256[48], h384[72], h512[96];

	while (csp_token(&p, &tok, &len)) {
		const char *v;
		size_t vl;

		if (len < 10 || tok[0] != '\'' || tok[len - 1] != '\'')
			continue;
		v = tok + 8;
		vl = len - 9;
		if (strncasecmp(tok, "'sha256-", 8) == 0) {
			if (!have256) {
				br_sha256_context h;
				br_sha256_init(&h);
				br_sha256_update(&h, text, n);
				br_sha256_out(&h, dig);
				csp_b64(dig, 32, h256);
				have256 = true;
			}
			if (csp_b64_equal(v, vl, h256))
				return true;
		} else if (strncasecmp(tok, "'sha384-", 8) == 0) {
			if (!have384) {
				br_sha384_context h;
				br_sha384_init(&h);
				br_sha384_update(&h, text, n);
				br_sha384_out(&h, dig);
				csp_b64(dig, 48, h384);
				have384 = true;
			}
			if (csp_b64_equal(v, vl, h384))
				return true;
		} else if (strncasecmp(tok, "'sha512-", 8) == 0) {
			if (!have512) {
				br_sha512_context h;
				br_sha512_init(&h);
				br_sha512_update(&h, text, n);
				br_sha512_out(&h, dig);
				csp_b64(dig, 64, h512);
				have512 = true;
			}
			if (csp_b64_equal(v, vl, h512))
				return true;
		}
	}
	(void) b;
	return false;
}

/** scheme part of a source matches the URL's (with secure upgrades) */
static bool csp_scheme_ok(const char *src, size_t len, const char *url)
{
	if (strlen(url) == len && strncasecmp(src, url, len) == 0)
		return true;
	if (len == 4 && strncasecmp(src, "http", 4) == 0 &&
			strcmp(url, "https") == 0)
		return true;
	if (len == 2 && strncasecmp(src, "ws", 2) == 0 &&
			strcmp(url, "wss") == 0)
		return true;
	return false;
}

/** a host source: [scheme://]host[:port][/path] */
static bool csp_host_source(const struct csp *csp, const char *tok,
		size_t len, const struct csp_url *u)
{
	const char *end = tok + len, *p = tok, *h, *he, *s;
	char host[256];
	size_t hl, i;
	int port = -2;		/* -2 none given, -1 '*' */

	/* scheme */
	for (s = tok; s < end && *s != ':' && *s != '/'; s++)
		;
	if (s + 2 < end && s[0] == ':' && s[1] == '/' && s[2] == '/') {
		if (!csp_scheme_ok(tok, (size_t) (s - tok), u->scheme))
			return false;
		p = s + 3;
	} else {
		/* no scheme: the document's, or a secure upgrade of it;
		 * ws and wss from http(s) documents */
		if (!csp_scheme_ok(csp->self_scheme, strlen(csp->self_scheme),
				u->scheme) &&
		    !((strcmp(csp->self_scheme, "http") == 0 ||
		       strcmp(csp->self_scheme, "https") == 0) &&
		      (strcmp(u->scheme, "ws") == 0 ||
		       strcmp(u->scheme, "wss") == 0)))
			return false;
	}

	/* host */
	h = p;
	while (p < end && *p != ':' && *p != '/')
		p++;
	he = p;
	hl = (size_t) (he - h);
	if (hl == 0 || hl >= sizeof(host))
		return false;
	for (i = 0; i < hl; i++)
		host[i] = (char) ((h[i] >= 'A' && h[i] <= 'Z') ? h[i] + 32 :
				h[i]);
	host[hl] = '\0';
	if (host[0] == '*' && host[1] == '\0') {
		/* any host */
	} else if (host[0] == '*' && host[1] == '.') {
		size_t ul = strlen(u->host), sl = hl - 1;	/* ".example" */
		if (ul <= sl || strcmp(u->host + ul - sl, host + 1) != 0)
			return false;
	} else if (strcmp(host, u->host) != 0) {
		return false;
	}

	/* port */
	if (p < end && *p == ':') {
		p++;
		if (p < end && *p == '*') {
			port = -1;
			p++;
		} else {
			port = atoi(p);
			while (p < end && *p >= '0' && *p <= '9')
				p++;
		}
	}
	if (port == -2) {
		if (u->port != csp_default_port(u->scheme))
			return false;
	} else if (port != -1 && port != u->port) {
		/* an http:80 source still covers https:443 */
		if (!(port == 80 && u->port == 443 &&
				strcmp(u->scheme, "https") == 0))
			return false;
	}

	/* path */
	if (p < end && *p == '/') {
		size_t pl = (size_t) (end - p);
		if (p[pl - 1] == '/') {
			if (strncmp(u->path, p, pl) != 0)
				return false;
		} else if (strlen(u->path) != pl ||
				strncmp(u->path, p, pl) != 0) {
			return false;
		}
	}
	return true;
}

/** whether a source list allows a URL (nonce for elements) */
static bool csp_list_allows_url(const struct csp *csp, const char *list,
		const struct csp_url *u, const char *nonce)
{
	const char *p = list, *tok;
	size_t len;

	while (csp_token(&p, &tok, &len)) {
		if (csp_tok_is(tok, len, "'none'"))
			continue;
		if (len == 1 && tok[0] == '*') {
			/* any URL but data:, blob: and filesystem: unless the
			 * document's own scheme */
			if (strcmp(u->scheme, "data") != 0 &&
			    strcmp(u->scheme, "blob") != 0 &&
			    strcmp(u->scheme, "filesystem") != 0)
				return true;
			continue;
		}
		if (csp_tok_is(tok, len, "'self'")) {
			bool sch = csp_scheme_ok(csp->self_scheme,
					strlen(csp->self_scheme), u->scheme) ||
				((strcmp(csp->self_scheme, "http") == 0 ||
				  strcmp(csp->self_scheme, "https") == 0) &&
				 (strcmp(u->scheme, "ws") == 0 ||
				  strcmp(u->scheme, "wss") == 0));
			int sp = csp->self_port;
			if (sch && strcmp(csp->self_host, u->host) == 0 &&
			    (sp == u->port || (sp == 80 && u->port == 443)))
				return true;
			continue;
		}
		if (tok[0] == '\'') {
			if (nonce != NULL && len > 7 &&
			    strncasecmp(tok, "'nonce-", 7) == 0 &&
			    len == strlen(nonce) + 8 &&
			    strncmp(tok + 7, nonce, len - 8) == 0)
				return true;
			continue;	/* other keywords say nothing of URLs */
		}
		if (tok[len - 1] == ':') {
			/* scheme source */
			if (csp_scheme_ok(tok, len - 1, u->scheme))
				return true;
			continue;
		}
		if (csp_host_source(csp, tok, len, u))
			return true;
	}
	return false;
}

/** the source list in force for d in a policy, and which directive */
static const char *csp_effective(const struct csp_policy *pol,
		enum csp_directive d, int *which)
{
	int i;

	for (i = 0; csp_fallback[d][i] >= 0; i++) {
		if (pol->dir[csp_fallback[d][i]] != NULL) {
			*which = csp_fallback[d][i];
			return pol->dir[csp_fallback[d][i]];
		}
	}
	return NULL;
}

/** record a violation of pol for d */
static void csp_record(struct csp *csp, const struct csp_policy *pol,
		enum csp_directive d, int which, const char *blocked,
		const char *sample, size_t sample_len)
{
	struct csp_violation *v;
	size_t n;

	if (d == CSP_STYLE_SRC_ATTR) {
		if (csp->attr_style_reported)
			return;
		csp->attr_style_reported = true;
	}
	NSLOG(netsurf, INFO, ("CSP %s %s: %s (policy \"%.120s\")",
	      pol->report_only ? "would block" : "blocked", csp_names[d],
	      blocked, pol->text));
	if (csp->v_count == CSP_MAX_VIOLATIONS)
		return;
	v = &csp->v[(csp->v_head + csp->v_count) % CSP_MAX_VIOLATIONS];
	csp->v_count++;
	memset(v, 0, sizeof(*v));
	strncpy(v->effective, csp_names[d], sizeof(v->effective) - 1);
	strncpy(v->violated, csp_names[which], sizeof(v->violated) - 1);
	strncpy(v->blocked, blocked, sizeof(v->blocked) - 1);
	strncpy(v->policy, pol->text, sizeof(v->policy) - 1);
	if (sample != NULL) {
		n = sample_len < 40 ? sample_len : 40;
		memcpy(v->sample, sample, n);
		v->sample[n] = '\0';
	}
	v->report_only = pol->report_only;
}


/* ---- interface ---- */

/* exported interface documented in html/csp.h */
struct csp *csp_create(struct nsurl *self)
{
	struct csp *csp = calloc(1, sizeof(*csp));
	struct csp_url u;

	if (csp == NULL)
		return NULL;
	if (self != NULL) {
		csp_split_url(self, &u);
		strcpy(csp->self_scheme, u.scheme);
		strcpy(csp->self_host, u.host);
		csp->self_port = u.port;
	}
	return csp;
}

/* exported interface documented in html/csp.h */
void csp_destroy(struct csp *csp)
{
	struct csp_policy *p, *next;
	int i;

	if (csp == NULL)
		return;
	for (p = csp->policies; p != NULL; p = next) {
		next = p->next;
		for (i = 0; i < CSP_DIRECTIVE_COUNT; i++)
			free(p->dir[i]);
		free(p->text);
		free(p);
	}
	free(csp);
}

/* exported interface documented in html/csp.h */
void csp_add_policy(struct csp *csp, const char *text, size_t len,
		bool report_only, bool from_meta)
{
	const char *s, *e, *end = text + len;
	struct csp_policy *pol, **tail;
	int i, any = 0;

	if (csp == NULL || text == NULL)
		return;
	/* a header may hold several policies, separated by commas */
	for (s = text; s < end; s = e + 1) {
		const char *ps, *pe;

		e = memchr(s, ',', (size_t) (end - s));
		if (e == NULL)
			e = end;
		pol = calloc(1, sizeof(*pol));
		if (pol == NULL)
			return;
		pol->report_only = report_only;
		pol->text = malloc((size_t) (e - s) + 1);
		if (pol->text == NULL) {
			free(pol);
			return;
		}
		memcpy(pol->text, s, (size_t) (e - s));
		pol->text[e - s] = '\0';

		/* directives: name value...; the first of a name counts */
		for (ps = pol->text; *ps != '\0'; ps = (*pe == ';') ? pe + 1 :
				pe) {
			const char *ns, *ne;
			size_t nl;

			pe = strchr(ps, ';');
			if (pe == NULL)
				pe = ps + strlen(ps);
			ns = ps;
			while (ns < pe && (*ns == ' ' || *ns == '\t' ||
					*ns == '\n' || *ns == '\r'))
				ns++;
			ne = ns;
			while (ne < pe && *ne != ' ' && *ne != '\t' &&
					*ne != '\n' && *ne != '\r')
				ne++;
			nl = (size_t) (ne - ns);
			if (nl == 0)
				continue;
			for (i = 0; i < CSP_DIRECTIVE_COUNT; i++) {
				if (strlen(csp_names[i]) == nl &&
				    strncasecmp(ns, csp_names[i], nl) == 0)
					break;
			}
			/* <meta> may not set report-uri, frame-ancestors
			 * or sandbox; none of those is enforced here */
			(void) from_meta;
			if (i == CSP_DIRECTIVE_COUNT || pol->dir[i] != NULL)
				continue;
			pol->dir[i] = malloc((size_t) (pe - ne) + 1);
			if (pol->dir[i] != NULL) {
				memcpy(pol->dir[i], ne, (size_t) (pe - ne));
				pol->dir[i][pe - ne] = '\0';
				any = 1;
			}
		}
		if (!any) {
			free(pol->text);
			free(pol);
		} else {
			for (tail = &csp->policies; *tail != NULL;
					tail = &(*tail)->next)
				;
			*tail = pol;
			NSLOG(netsurf, INFO, ("CSP %s policy: %.200s",
			      report_only ? "report-only" : "enforced",
			      pol->text));
		}
		any = 0;
		if (e == end)
			break;
	}
}

/* exported interface documented in html/csp.h */
bool csp_active(const struct csp *csp)
{
	return csp != NULL && csp->policies != NULL;
}

/* exported interface documented in html/csp.h */
bool csp_allows_url(struct csp *csp, enum csp_directive d,
		struct nsurl *url, const char *nonce, bool parser_inserted)
{
	struct csp_policy *pol;
	struct csp_url u;
	bool allowed = true, ok;
	const char *list;
	int which = d;

	if (!csp_active(csp) || url == NULL)
		return true;
	csp_split_url(url, &u);
	/* about:blank, about:srcdoc and the like are never blocked */
	if (strcmp(u.scheme, "about") == 0)
		return true;
	for (pol = csp->policies; pol != NULL; pol = pol->next) {
		list = csp_effective(pol, d, &which);
		if (list == NULL)
			continue;
		if ((d == CSP_SCRIPT_SRC_ELEM || d == CSP_WORKER_SRC) &&
				csp_list_has(list, "'strict-dynamic'")) {
			/* trust flows from nonces and from scripts that
			 * are already trusted, not from the URL */
			ok = csp_list_has_nonce(list, nonce) || !parser_inserted;
		} else {
			ok = csp_list_allows_url(csp, list, &u, nonce);
		}
		if (!ok) {
			csp_record(csp, pol, d, which, nsurl_access(url),
					NULL, 0);
			if (!pol->report_only)
				allowed = false;
		}
	}
	return allowed;
}

/* exported interface documented in html/csp.h */
bool csp_allows_inline(struct csp *csp, enum csp_directive d,
		const char *nonce, const char *text, size_t len)
{
	struct csp_policy *pol;
	bool allowed = true, ok;
	bool attr = (d == CSP_SCRIPT_SRC_ATTR || d == CSP_STYLE_SRC_ATTR);
	bool script = (d == CSP_SCRIPT_SRC_ELEM || d == CSP_SCRIPT_SRC_ATTR);
	const char *list;
	int which = d;

	if (!csp_active(csp))
		return true;
	for (pol = csp->policies; pol != NULL; pol = pol->next) {
		list = csp_effective(pol, d, &which);
		if (list == NULL)
			continue;
		/* 'unsafe-inline' counts only without nonces, hashes and
		 * (for scripts) 'strict-dynamic' */
		ok = csp_list_has(list, "'unsafe-inline'") &&
			!csp_list_has_nonce_or_hash(list) &&
			!(script && csp_list_has(list, "'strict-dynamic'"));
		if (!ok && !attr && csp_list_has_nonce(list, nonce))
			ok = true;
		if (!ok && text != NULL &&
		    (!attr || csp_list_has(list, "'unsafe-hashes'")) &&
		    csp_list_has_hash(list, text, len))
			ok = true;
		if (!ok) {
			csp_record(csp, pol, d, which, "inline", text, len);
			if (!pol->report_only)
				allowed = false;
		}
	}
	return allowed;
}

/* exported interface documented in html/csp.h */
bool csp_allows_eval(struct csp *csp, bool wasm)
{
	struct csp_policy *pol;
	bool allowed = true;
	const char *list;
	int which = CSP_SCRIPT_SRC;

	if (!csp_active(csp))
		return true;
	for (pol = csp->policies; pol != NULL; pol = pol->next) {
		list = csp_effective(pol, CSP_SCRIPT_SRC, &which);
		if (list == NULL || csp_list_has(list, "'unsafe-eval'") ||
		    (wasm && csp_list_has(list, "'wasm-unsafe-eval'")))
			continue;
		csp_record(csp, pol, CSP_SCRIPT_SRC, which,
				wasm ? "wasm-eval" : "eval", NULL, 0);
		if (!pol->report_only)
			allowed = false;
	}
	return allowed;
}

/* exported interface documented in html/csp.h */
bool csp_blocks_eval(const struct csp *csp)
{
	const struct csp_policy *pol;
	const char *list;
	int which;

	if (!csp_active(csp))
		return false;
	for (pol = csp->policies; pol != NULL; pol = pol->next) {
		if (pol->report_only)
			continue;
		list = csp_effective(pol, CSP_SCRIPT_SRC, &which);
		if (list != NULL && !csp_list_has(list, "'unsafe-eval'"))
			return true;
	}
	return false;
}

/* exported interface documented in html/csp.h */
bool csp_next_violation(struct csp *csp, struct csp_violation *out)
{
	if (csp == NULL || csp->v_count == 0)
		return false;
	*out = csp->v[csp->v_head];
	csp->v_head = (csp->v_head + 1) % CSP_MAX_VIOLATIONS;
	csp->v_count--;
	return true;
}

/* exported interface documented in html/csp.h */
char *csp_node_nonce(struct dom_node *node)
{
	dom_string *name = NULL, *val = NULL;
	char *out = NULL;

	if (dom_string_create((const uint8_t *) "nonce", 5, &name) !=
			DOM_NO_ERR)
		return NULL;
	if (dom_element_get_attribute(node, name, &val) == DOM_NO_ERR &&
			val != NULL) {
		size_t n = dom_string_byte_length(val);
		out = malloc(n + 1);
		if (out != NULL) {
			memcpy(out, dom_string_data(val), n);
			out[n] = '\0';
		}
		dom_string_unref(val);
	}
	dom_string_unref(name);
	return out;
}

/* exported interface documented in html/csp.h */
bool csp_node_parser_inserted(struct dom_node *node)
{
	dom_html_script_element_flags flags = 0;

	if (dom_html_script_element_get_flags(
			(dom_html_script_element *) node, &flags) != DOM_NO_ERR)
		return true;
	return (flags & DOM_HTML_SCRIPT_ELEMENT_FLAG_PARSER_INSERTED) != 0;
}
