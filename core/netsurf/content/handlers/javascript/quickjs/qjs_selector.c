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
 * Selectors for querySelector(All), matches and closest (legacy-Windows
 * port).
 *
 * The matcher this replaces understood tags, ids, classes, attributes
 * and the descendant combinator, and quietly ignored everything else, so
 * li:first-child matched every li, tr:has(th) every tr, and a + b nothing.
 * A selector is now compiled once into compounds joined by combinators
 * and matched right to left against libdom, and an invalid one is
 * refused (the caller throws).  Not supported: namespaces (prefixes are
 * accepted and ignored) and the user-action pseudo-classes, which never
 * match (:hover, :focus and the like).
 */

#include <stdlib.h>
#include <string.h>
#include <dom/dom.h>
#include <libwapcaplet/libwapcaplet.h>

#include "qjs_selector.h"

enum { K_TAG, K_ID, K_CLASS, K_ATTR, K_PSEUDO, K_NOT, K_IS, K_HAS, K_NTH,
	K_NEVER };

enum { P_ROOT, P_EMPTY, P_FIRST_CHILD, P_LAST_CHILD, P_ONLY_CHILD,
	P_FIRST_OF_TYPE, P_LAST_OF_TYPE, P_ONLY_OF_TYPE, P_SCOPE, P_CHECKED,
	P_DISABLED, P_ENABLED, P_REQUIRED, P_OPTIONAL, P_READ_ONLY,
	P_READ_WRITE, P_LINK, P_PLACEHOLDER_SHOWN, P_DEFAULT, P_LANG, P_DIR,
	P_INDETERMINATE, P_TRUE, P_FALSE };

/* K_NTH variants */
enum { N_CHILD, N_LAST_CHILD, N_OF_TYPE, N_LAST_OF_TYPE };

struct qsimple {
	struct qsimple *next;
	unsigned char kind, sub, op, icase;
	char *name;		/* tag (lower case), id, attribute, lang, dir */
	char *val;		/* attribute value */
	dom_string *dname;	/* attribute name as written, "id" for ids */
	dom_string *dlower;	/* attribute name in lower case, if different */
	lwc_string *lname;	/* class */
	int a, b;		/* An+B */
	struct qsel *list;	/* :not :is :has argument, nth "of S" */
};

struct qcompound {
	struct qsimple *first;
	struct qcompound *prev;	/* the compound to the left */
	char comb;		/* combinator from prev (or the :has anchor)
				 * to this one; 0 on the leftmost of an
				 * absolute selector */
};

struct qcomplex {
	struct qcompound *last;	/* the subject */
	struct qcomplex *next;
	char lead;		/* :has: the leading combinator */
};

struct qsel {
	struct qcomplex *first;
};

struct qctx {
	dom_node *scope;
	dom_node *anchor;	/* the element a :has argument is relative to */
};

/* ---- freeing ---- */

static void free_sel(struct qsel *s);

static void free_compound(struct qcompound *c)
{
	struct qsimple *sm, *nx;

	for (sm = c->first; sm != NULL; sm = nx) {
		nx = sm->next;
		free(sm->name);
		free(sm->val);
		if (sm->dname != NULL)
			dom_string_unref(sm->dname);
		if (sm->dlower != NULL)
			dom_string_unref(sm->dlower);
		if (sm->lname != NULL)
			lwc_string_unref(sm->lname);
		if (sm->list != NULL)
			free_sel(sm->list);
		free(sm);
	}
	free(c);
}

static void free_complex(struct qcomplex *x)
{
	struct qcompound *c, *pv;

	for (c = x->last; c != NULL; c = pv) {
		pv = c->prev;
		free_compound(c);
	}
	free(x);
}

static void free_sel(struct qsel *s)
{
	struct qcomplex *x, *nx;

	if (s == NULL)
		return;
	for (x = s->first; x != NULL; x = nx) {
		nx = x->next;
		free_complex(x);
	}
	free(s);
}

/* ---- parsing ---- */

struct qp {
	const char *s;
	int bad;
};

static char *qdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *d = malloc(n);

	if (d != NULL)
		memcpy(d, s, n);
	return d;
}

static void lower(char *s)
{
	for (; *s != '\0'; s++)
		if (*s >= 'A' && *s <= 'Z')
			*s = (char) (*s + 32);
}

static int is_space(int c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static void ws(struct qp *p)
{
	for (;;) {
		if (is_space((unsigned char) *p->s)) {
			p->s++;
		} else if (p->s[0] == '/' && p->s[1] == '*') {
			const char *e = strstr(p->s + 2, "*/");
			p->s = e != NULL ? e + 2 : p->s + strlen(p->s);
		} else {
			break;
		}
	}
}

static int is_hex(int c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
			(c >= 'A' && c <= 'F');
}

static int hex_val(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return c - 'A' + 10;
}

static int name_start(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
			c >= 0x80 || c == '\\';
}

static int name_char(int c)
{
	return name_start(c) || (c >= '0' && c <= '9') || c == '-';
}

static int ident_start(const char *s)
{
	if (*s == '-') {
		s++;
		if (*s == '-')
			return 1;
	}
	return name_start((unsigned char) *s);
}

/* Put code point v in buf at n as UTF-8; returns the new length. */
static size_t put_utf8(char *buf, size_t n, unsigned long v)
{
	if (v == 0 || v > 0x10FFFF)
		v = 0xFFFD;
	if (v < 0x80) {
		buf[n++] = (char) v;
	} else if (v < 0x800) {
		buf[n++] = (char) (0xC0 | (v >> 6));
		buf[n++] = (char) (0x80 | (v & 0x3F));
	} else if (v < 0x10000) {
		buf[n++] = (char) (0xE0 | (v >> 12));
		buf[n++] = (char) (0x80 | ((v >> 6) & 0x3F));
		buf[n++] = (char) (0x80 | (v & 0x3F));
	} else {
		buf[n++] = (char) (0xF0 | (v >> 18));
		buf[n++] = (char) (0x80 | ((v >> 12) & 0x3F));
		buf[n++] = (char) (0x80 | ((v >> 6) & 0x3F));
		buf[n++] = (char) (0x80 | (v & 0x3F));
	}
	return n;
}

/* An escape after the backslash at p->s; appends to buf. */
static size_t read_escape(struct qp *p, char *buf, size_t n)
{
	unsigned long v = 0;
	int k;

	p->s++;
	if (*p->s == '\0' || *p->s == '\n') {
		p->bad = 1;
		return n;
	}
	if (is_hex((unsigned char) *p->s)) {
		for (k = 0; k < 6 && is_hex((unsigned char) *p->s); k++)
			v = v * 16 + hex_val((unsigned char) *p->s++);
		if (is_space((unsigned char) *p->s))
			p->s++;
		return put_utf8(buf, n, v);
	}
	buf[n++] = *p->s++;
	return n;
}

#define QNAME 256

/* An identifier (ident) or a name (an #id may start with a digit). */
static char *read_name(struct qp *p, int ident)
{
	char buf[QNAME + 8];
	size_t n = 0;

	if (ident ? !ident_start(p->s) : !name_char((unsigned char) *p->s)) {
		p->bad = 1;
		return NULL;
	}
	while (name_char((unsigned char) *p->s)) {
		if (n > QNAME) {
			p->bad = 1;
			return NULL;
		}
		if (*p->s == '\\') {
			n = read_escape(p, buf, n);
			if (p->bad)
				return NULL;
		} else {
			buf[n++] = *p->s++;
		}
	}
	buf[n] = '\0';
	return qdup(buf);
}

static char *read_string(struct qp *p)
{
	char buf[QNAME + 8];
	size_t n = 0;
	char q = *p->s++;

	while (*p->s != q) {
		if (*p->s == '\0' || *p->s == '\n' || n > QNAME) {
			p->bad = 1;
			return NULL;
		}
		if (*p->s == '\\') {
			if (p->s[1] == '\n') {
				p->s += 2;
				continue;
			}
			n = read_escape(p, buf, n);
			if (p->bad)
				return NULL;
		} else {
			buf[n++] = *p->s++;
		}
	}
	p->s++;
	buf[n] = '\0';
	return qdup(buf);
}

static struct qsel *parse_list(struct qp *p, int relative, int nested);

static struct qsimple *new_simple(int kind)
{
	struct qsimple *sm = calloc(1, sizeof(*sm));

	if (sm != NULL)
		sm->kind = (unsigned char) kind;
	return sm;
}

static dom_string *dstr(const char *s)
{
	dom_string *d = NULL;

	if (dom_string_create((const uint8_t *) s, strlen(s), &d) != DOM_NO_ERR)
		return NULL;
	return d;
}

/* [attr], [attr op value i] */
static void parse_attr(struct qp *p, struct qsimple *sm)
{
	char *nm;

	p->s++;
	ws(p);
	if (*p->s == '*' && p->s[1] == '|')
		p->s += 2;
	else if (*p->s == '|' && p->s[1] != '=')
		p->s++;
	nm = read_name(p, 1);
	if (nm == NULL)
		return;
	if (*p->s == '|' && p->s[1] != '=') {
		free(nm);
		p->s++;
		nm = read_name(p, 1);
		if (nm == NULL)
			return;
	}
	sm->name = nm;
	sm->dname = dstr(nm);
	{
		char *lc = qdup(nm);
		if (lc != NULL) {
			lower(lc);
			if (strcmp(lc, nm) != 0)
				sm->dlower = dstr(lc);
			free(lc);
		}
	}
	ws(p);
	if (*p->s == ']') {
		p->s++;
		return;
	}
	if (*p->s == '=') {
		sm->op = '=';
		p->s++;
	} else if (strchr("~|^$*", *p->s) != NULL && *p->s != '\0' &&
			p->s[1] == '=') {
		sm->op = (unsigned char) *p->s;
		p->s += 2;
	} else {
		p->bad = 1;
		return;
	}
	ws(p);
	if (*p->s == '"' || *p->s == '\'')
		sm->val = read_string(p);
	else
		sm->val = read_name(p, 1);
	if (sm->val == NULL) {
		p->bad = 1;
		return;
	}
	ws(p);
	if ((*p->s == 'i' || *p->s == 'I' || *p->s == 's' || *p->s == 'S') &&
			!name_char((unsigned char) p->s[1])) {
		sm->icase = (unsigned char) (*p->s == 'i' || *p->s == 'I');
		p->s++;
		ws(p);
	}
	if (*p->s != ']') {
		p->bad = 1;
		return;
	}
	p->s++;
}

/* An+B, for the nth pseudo-classes */
static void parse_nth(struct qp *p, struct qsimple *sm)
{
	int sign = 1, have = 0;
	long v = 0;

	ws(p);
	if ((p->s[0] == 'o' || p->s[0] == 'O') &&
			(p->s[1] == 'd' || p->s[1] == 'D') &&
			(p->s[2] == 'd' || p->s[2] == 'D') &&
			!name_char((unsigned char) p->s[3])) {
		sm->a = 2;
		sm->b = 1;
		p->s += 3;
		return;
	}
	if ((p->s[0] == 'e' || p->s[0] == 'E') &&
			(p->s[1] == 'v' || p->s[1] == 'V') &&
			(p->s[2] == 'e' || p->s[2] == 'E') &&
			(p->s[3] == 'n' || p->s[3] == 'N') &&
			!name_char((unsigned char) p->s[4])) {
		sm->a = 2;
		sm->b = 0;
		p->s += 4;
		return;
	}
	if (*p->s == '+' || *p->s == '-') {
		sign = *p->s == '-' ? -1 : 1;
		p->s++;
	}
	while (*p->s >= '0' && *p->s <= '9') {
		v = v * 10 + (*p->s++ - '0');
		have = 1;
		if (v > 100000000L)
			v = 100000000L;
	}
	if (*p->s == 'n' || *p->s == 'N') {
		p->s++;
		sm->a = sign * (have ? (int) v : 1);
		ws(p);
		if (*p->s == '+' || *p->s == '-') {
			sign = *p->s == '-' ? -1 : 1;
			p->s++;
			ws(p);
			v = 0;
			have = 0;
			while (*p->s >= '0' && *p->s <= '9') {
				v = v * 10 + (*p->s++ - '0');
				have = 1;
				if (v > 100000000L)
					v = 100000000L;
			}
			if (!have) {
				p->bad = 1;
				return;
			}
			sm->b = sign * (int) v;
		}
		return;
	}
	if (!have) {
		p->bad = 1;
		return;
	}
	sm->a = 0;
	sm->b = sign * (int) v;
}

static const struct {
	const char *name;
	int id;
} plain_pseudo[] = {
	{ "root", P_ROOT }, { "empty", P_EMPTY },
	{ "first-child", P_FIRST_CHILD }, { "last-child", P_LAST_CHILD },
	{ "only-child", P_ONLY_CHILD }, { "first-of-type", P_FIRST_OF_TYPE },
	{ "last-of-type", P_LAST_OF_TYPE }, { "only-of-type", P_ONLY_OF_TYPE },
	{ "scope", P_SCOPE }, { "checked", P_CHECKED },
	{ "disabled", P_DISABLED }, { "enabled", P_ENABLED },
	{ "required", P_REQUIRED }, { "optional", P_OPTIONAL },
	{ "read-only", P_READ_ONLY }, { "read-write", P_READ_WRITE },
	{ "link", P_LINK }, { "any-link", P_LINK },
	{ "-webkit-any-link", P_LINK },
	{ "placeholder-shown", P_PLACEHOLDER_SHOWN }, { "default", P_DEFAULT },
	{ "defined", P_TRUE }, { "valid", P_TRUE }, { "in-range", P_TRUE },
	{ "paused", P_TRUE },
	{ "invalid", P_FALSE }, { "out-of-range", P_FALSE },
	{ "user-invalid", P_FALSE }, { "user-valid", P_FALSE },
	{ "visited", P_FALSE }, { "hover", P_FALSE }, { "active", P_FALSE },
	{ "focus", P_FALSE }, { "focus-visible", P_FALSE },
	{ "focus-within", P_FALSE }, { "target", P_FALSE },
	{ "target-within", P_FALSE }, { "indeterminate", P_INDETERMINATE },
	{ "autofill", P_FALSE }, { "-webkit-autofill", P_FALSE },
	{ "fullscreen", P_FALSE }, { "modal", P_FALSE },
	{ "popover-open", P_FALSE }, { "playing", P_FALSE },
	{ "open", P_FALSE }, { "closed", P_FALSE }, { "blank", P_FALSE },
	{ "local-link", P_FALSE }, { "current", P_FALSE }, { "past", P_FALSE },
	{ "future", P_FALSE },
	{ NULL, 0 }
};

/* :pseudo, :pseudo(arg), ::element */
static void parse_pseudo(struct qp *p, struct qsimple *sm)
{
	char *nm;
	int i;

	p->s++;
	if (*p->s == ':') {
		/* a pseudo-element: valid, matches no element */
		p->s++;
		nm = read_name(p, 1);
		if (nm == NULL)
			return;
		free(nm);
		sm->kind = K_NEVER;
		if (*p->s == '(') {
			int depth = 0;
			do {
				if (*p->s == '(')
					depth++;
				else if (*p->s == ')')
					depth--;
				else if (*p->s == '\0') {
					p->bad = 1;
					return;
				}
				p->s++;
			} while (depth > 0);
		}
		return;
	}
	nm = read_name(p, 1);
	if (nm == NULL)
		return;
	lower(nm);
	if (*p->s != '(') {
		if (strcmp(nm, "before") == 0 || strcmp(nm, "after") == 0 ||
				strcmp(nm, "first-line") == 0 ||
				strcmp(nm, "first-letter") == 0) {
			sm->kind = K_NEVER;
			free(nm);
			return;
		}
		for (i = 0; plain_pseudo[i].name != NULL; i++) {
			if (strcmp(plain_pseudo[i].name, nm) == 0) {
				sm->kind = K_PSEUDO;
				sm->sub = (unsigned char) plain_pseudo[i].id;
				free(nm);
				return;
			}
		}
		free(nm);
		p->bad = 1;
		return;
	}
	p->s++;
	if (strcmp(nm, "not") == 0 || strcmp(nm, "is") == 0 ||
			strcmp(nm, "where") == 0 || strcmp(nm, "matches") == 0 ||
			strcmp(nm, "-webkit-any") == 0 ||
			strcmp(nm, "-moz-any") == 0) {
		sm->kind = (unsigned char) (nm[0] == 'n' ? K_NOT : K_IS);
		sm->list = parse_list(p, 0, 1);
	} else if (strcmp(nm, "has") == 0) {
		sm->kind = K_HAS;
		sm->list = parse_list(p, 1, 1);
	} else if (strcmp(nm, "nth-child") == 0 ||
			strcmp(nm, "nth-last-child") == 0 ||
			strcmp(nm, "nth-of-type") == 0 ||
			strcmp(nm, "nth-last-of-type") == 0) {
		sm->kind = K_NTH;
		sm->sub = (unsigned char) (strcmp(nm, "nth-child") == 0 ?
				N_CHILD : strcmp(nm, "nth-last-child") == 0 ?
				N_LAST_CHILD : strcmp(nm, "nth-of-type") == 0 ?
				N_OF_TYPE : N_LAST_OF_TYPE);
		parse_nth(p, sm);
		ws(p);
		if (!p->bad && sm->sub <= N_LAST_CHILD &&
				(p->s[0] == 'o' || p->s[0] == 'O') &&
				(p->s[1] == 'f' || p->s[1] == 'F') &&
				is_space((unsigned char) p->s[2])) {
			p->s += 2;
			sm->list = parse_list(p, 0, 1);
		}
	} else if (strcmp(nm, "lang") == 0 || strcmp(nm, "dir") == 0) {
		sm->kind = K_PSEUDO;
		sm->sub = (unsigned char) (nm[0] == 'l' ? P_LANG : P_DIR);
		ws(p);
		sm->name = (*p->s == '"' || *p->s == '\'') ?
				read_string(p) : read_name(p, 1);
		if (sm->name != NULL)
			lower(sm->name);
		/* :lang() takes a list; the first is used */
		ws(p);
		while (*p->s == ',') {
			char *more;
			p->s++;
			ws(p);
			more = (*p->s == '"' || *p->s == '\'') ?
					read_string(p) : read_name(p, 1);
			free(more);
			ws(p);
		}
	} else {
		p->bad = 1;
	}
	free(nm);
	if (p->bad)
		return;
	ws(p);
	if (*p->s != ')') {
		p->bad = 1;
		return;
	}
	p->s++;
}

static struct qcompound *parse_compound(struct qp *p)
{
	struct qcompound *c = calloc(1, sizeof(*c));
	struct qsimple **tail, *sm;
	int any = 0;

	if (c == NULL) {
		p->bad = 1;
		return NULL;
	}
	tail = &c->first;
	/* a type selector, with an optional namespace prefix (ignored) */
	if (*p->s == '*' || (*p->s == '|' && p->s[1] != '=') ||
			ident_start(p->s)) {
		char *nm = NULL;

		if (*p->s == '*')
			p->s++;
		else if (*p->s != '|')
			nm = read_name(p, 1);
		if (!p->bad && *p->s == '|' && p->s[1] != '=') {
			free(nm);
			nm = NULL;
			p->s++;
			if (*p->s == '*')
				p->s++;
			else
				nm = read_name(p, 1);
		}
		any = 1;
		if (nm != NULL) {
			lower(nm);
			sm = new_simple(K_TAG);
			if (sm == NULL) {
				free(nm);
				p->bad = 1;
			} else {
				sm->name = nm;
				*tail = sm;
				tail = &sm->next;
			}
		}
	}
	while (!p->bad) {
		char ch = *p->s;

		if (ch != '#' && ch != '.' && ch != '[' && ch != ':')
			break;
		sm = new_simple(K_ID);
		if (sm == NULL) {
			p->bad = 1;
			break;
		}
		*tail = sm;
		tail = &sm->next;
		any = 1;
		if (ch == '#') {
			p->s++;
			sm->val = read_name(p, 0);
			sm->dname = dstr("id");
		} else if (ch == '.') {
			p->s++;
			sm->kind = K_CLASS;
			sm->name = read_name(p, 1);
			if (sm->name != NULL && lwc_intern_string(sm->name,
					strlen(sm->name), &sm->lname) !=
					lwc_error_ok)
				p->bad = 1;
		} else if (ch == '[') {
			sm->kind = K_ATTR;
			parse_attr(p, sm);
		} else {
			parse_pseudo(p, sm);
		}
	}
	if (!any)
		p->bad = 1;
	if (p->bad) {
		free_compound(c);
		return NULL;
	}
	return c;
}

static struct qcomplex *parse_complex(struct qp *p, int relative)
{
	struct qcomplex *x = calloc(1, sizeof(*x));
	struct qcompound *c;
	char comb = (char) (relative ? ' ' : 0);

	if (x == NULL) {
		p->bad = 1;
		return NULL;
	}
	if (relative && (*p->s == '>' || *p->s == '+' || *p->s == '~')) {
		comb = *p->s++;
		ws(p);
	}
	x->lead = comb;
	for (;;) {
		const char *before;
		char ch;

		c = parse_compound(p);
		if (c == NULL)
			break;
		c->prev = x->last;
		c->comb = comb;
		x->last = c;
		before = p->s;
		ws(p);
		ch = *p->s;
		if (ch == '>' || ch == '+' || ch == '~') {
			comb = ch;
			p->s++;
			ws(p);
			continue;
		}
		if (ch == '\0' || ch == ',' || ch == ')')
			break;
		if (p->s != before) {
			comb = ' ';
			continue;
		}
		p->bad = 1;
		break;
	}
	if (p->bad) {
		free_complex(x);
		return NULL;
	}
	return x;
}

static struct qsel *parse_list(struct qp *p, int relative, int nested)
{
	struct qsel *s = calloc(1, sizeof(*s));
	struct qcomplex **tail;

	if (s == NULL) {
		p->bad = 1;
		return NULL;
	}
	tail = &s->first;
	for (;;) {
		struct qcomplex *x;

		ws(p);
		x = parse_complex(p, relative);
		if (x == NULL)
			break;
		*tail = x;
		tail = &x->next;
		ws(p);
		if (*p->s == ',') {
			p->s++;
			continue;
		}
		if (nested ? *p->s == ')' : *p->s == '\0')
			break;
		p->bad = 1;
		break;
	}
	if (p->bad) {
		free_sel(s);
		return NULL;
	}
	return s;
}

/* ---- the DOM ---- */

static bool is_element(dom_node *n)
{
	dom_node_type t;

	return dom_node_get_node_type(n, &t) == DOM_NO_ERR &&
			t == DOM_ELEMENT_NODE;
}

/* Tree walking drops each reference at once: the tree holds the nodes
 * for as long as a match runs, as for libcss's selection callbacks. */
static dom_node *el_parent(dom_node *n)
{
	dom_node *p = NULL;

	if (dom_node_get_parent_node(n, &p) != DOM_NO_ERR || p == NULL)
		return NULL;
	dom_node_unref(p);
	return is_element(p) ? p : NULL;
}

static dom_node *el_prev(dom_node *n)
{
	dom_node *s = NULL;

	for (;;) {
		if (dom_node_get_previous_sibling(n, &s) != DOM_NO_ERR ||
				s == NULL)
			return NULL;
		dom_node_unref(s);
		if (is_element(s))
			return s;
		n = s;
	}
}

static dom_node *el_next(dom_node *n)
{
	dom_node *s = NULL;

	for (;;) {
		if (dom_node_get_next_sibling(n, &s) != DOM_NO_ERR ||
				s == NULL)
			return NULL;
		dom_node_unref(s);
		if (is_element(s))
			return s;
		n = s;
	}
}

static dom_node *el_first_child(dom_node *n)
{
	dom_node *c = NULL;

	if (dom_node_get_first_child(n, &c) != DOM_NO_ERR || c == NULL)
		return NULL;
	dom_node_unref(c);
	return is_element(c) ? c : el_next(c);
}

/* The element after n in document order, inside root (exclusive). */
static dom_node *el_following(dom_node *n, dom_node *root)
{
	dom_node *c = el_first_child(n), *s;

	if (c != NULL)
		return c;
	while (n != NULL && n != root) {
		s = el_next(n);
		if (s != NULL)
			return s;
		n = el_parent(n);
	}
	return NULL;
}

/* Whether a string equals a C string, ignoring ASCII case */
static bool ci_eq(const char *a, size_t al, const char *b)
{
	size_t i;

	for (i = 0; i < al; i++) {
		char x = a[i], y = b[i];

		if (y == '\0')
			return false;
		if (x >= 'A' && x <= 'Z')
			x = (char) (x + 32);
		if (y >= 'A' && y <= 'Z')
			y = (char) (y + 32);
		if (x != y)
			return false;
	}
	return b[al] == '\0';
}

static bool tag_is(dom_node *el, const char *lc)
{
	dom_string *n = NULL;
	bool r;

	if (dom_node_get_node_name(el, &n) != DOM_NO_ERR || n == NULL)
		return false;
	r = ci_eq(dom_string_data(n), dom_string_byte_length(n), lc);
	dom_string_unref(n);
	return r;
}

static bool same_type(dom_node *a, dom_node *b)
{
	dom_string *x = NULL, *y = NULL;
	bool r = false;

	if (dom_node_get_node_name(a, &x) == DOM_NO_ERR && x != NULL &&
			dom_node_get_node_name(b, &y) == DOM_NO_ERR &&
			y != NULL)
		r = dom_string_caseless_isequal(x, y);
	if (x != NULL)
		dom_string_unref(x);
	if (y != NULL)
		dom_string_unref(y);
	return r;
}

/* An attribute's value, or NULL; unref it */
static dom_string *attr(dom_node *el, const char *name)
{
	dom_string *n = dstr(name), *v = NULL;

	if (n == NULL)
		return NULL;
	if (dom_element_get_attribute((dom_element *) el, n, &v) != DOM_NO_ERR)
		v = NULL;
	dom_string_unref(n);
	return v;
}

static bool has_attr(dom_node *el, const char *name)
{
	dom_string *v = attr(el, name);

	if (v == NULL)
		return false;
	dom_string_unref(v);
	return true;
}

static bool attr_is(dom_node *el, const char *name, const char *lc)
{
	dom_string *v = attr(el, name);
	bool r;

	if (v == NULL)
		return false;
	r = ci_eq(dom_string_data(v), dom_string_byte_length(v), lc);
	dom_string_unref(v);
	return r;
}

/* ---- matching ---- */

static bool match_list(const struct qsel *s, dom_node *el,
		const struct qctx *x);
static bool match_complex(const struct qcomplex *c, dom_node *el,
		const struct qctx *x);

static bool form_control(dom_node *el)
{
	return tag_is(el, "input") || tag_is(el, "button") ||
			tag_is(el, "select") || tag_is(el, "textarea") ||
			tag_is(el, "optgroup") || tag_is(el, "option") ||
			tag_is(el, "fieldset");
}

static bool checkable(dom_node *el)
{
	return tag_is(el, "input") && (attr_is(el, "type", "checkbox") ||
			attr_is(el, "type", "radio"));
}

static bool read_write(dom_node *el)
{
	dom_string *ce;

	if (tag_is(el, "textarea"))
		return !has_attr(el, "readonly") && !has_attr(el, "disabled");
	if (tag_is(el, "input")) {
		static const char *const fixed[] = { "checkbox", "radio",
			"button", "submit", "reset", "hidden", "image", "file",
			"color", "range", NULL };
		int i;
		for (i = 0; fixed[i] != NULL; i++)
			if (attr_is(el, "type", fixed[i]))
				return false;
		return !has_attr(el, "readonly") && !has_attr(el, "disabled");
	}
	ce = attr(el, "contenteditable");
	if (ce != NULL) {
		bool r = !ci_eq(dom_string_data(ce),
				dom_string_byte_length(ce), "false");
		dom_string_unref(ce);
		return r;
	}
	return false;
}

static bool is_empty(dom_node *el)
{
	dom_node *c = NULL, *nx = NULL;
	dom_node_type t;
	bool r = true;

	if (dom_node_get_first_child(el, &c) != DOM_NO_ERR)
		return true;
	while (c != NULL && r) {
		if (dom_node_get_node_type(c, &t) == DOM_NO_ERR) {
			if (t == DOM_ELEMENT_NODE) {
				r = false;
			} else if (t == DOM_TEXT_NODE ||
					t == DOM_CDATA_SECTION_NODE) {
				uint32_t len = 0;
				dom_characterdata_get_length(
						(dom_characterdata *) c, &len);
				if (len > 0)
					r = false;
			}
		}
		nx = NULL;
		dom_node_get_next_sibling(c, &nx);
		dom_node_unref(c);
		c = nx;
	}
	if (c != NULL)
		dom_node_unref(c);
	return r;
}

static bool match_lang(dom_node *el, const char *want)
{
	size_t wl;

	if (want == NULL)
		return false;
	wl = strlen(want);
	for (; el != NULL; el = el_parent(el)) {
		dom_string *v = attr(el, "lang");
		const char *d;
		size_t dl;
		bool r;

		if (v == NULL)
			continue;
		d = dom_string_data(v);
		dl = dom_string_byte_length(v);
		/* the nearest lang: want, or want-... (ci_eq on the prefix) */
		if (wl == 1 && want[0] == '*')
			r = dl > 0;
		else
			r = (dl == wl || (dl > wl && d[wl] == '-')) &&
					ci_eq(d, wl, want);
		dom_string_unref(v);
		return r;
	}
	return false;
}

static bool match_pseudo(const struct qsimple *sm, dom_node *el,
		const struct qctx *x)
{
	switch (sm->sub) {
	case P_ROOT: {
		dom_node *p = NULL;
		dom_node_type t;
		if (dom_node_get_parent_node(el, &p) != DOM_NO_ERR ||
				p == NULL)
			return false;
		dom_node_unref(p);
		return dom_node_get_node_type(p, &t) == DOM_NO_ERR &&
				t == DOM_DOCUMENT_NODE;
	}
	case P_EMPTY:
		return is_empty(el);
	case P_FIRST_CHILD:
		return el_prev(el) == NULL;
	case P_LAST_CHILD:
		return el_next(el) == NULL;
	case P_ONLY_CHILD:
		return el_prev(el) == NULL && el_next(el) == NULL;
	case P_FIRST_OF_TYPE:
	case P_LAST_OF_TYPE:
	case P_ONLY_OF_TYPE: {
		dom_node *s;
		if (sm->sub != P_LAST_OF_TYPE)
			for (s = el_prev(el); s != NULL; s = el_prev(s))
				if (same_type(s, el))
					return false;
		if (sm->sub != P_FIRST_OF_TYPE)
			for (s = el_next(el); s != NULL; s = el_next(s))
				if (same_type(s, el))
					return false;
		return true;
	}
	case P_SCOPE:
		if (x->scope != NULL)
			return el == x->scope;
		return el_parent(el) == NULL;
	case P_CHECKED:
		if (checkable(el))
			return has_attr(el, "checked");
		return tag_is(el, "option") && has_attr(el, "selected");
	case P_DEFAULT:
		if (checkable(el))
			return has_attr(el, "checked");
		return tag_is(el, "option") && has_attr(el, "selected");
	case P_DISABLED:
		return form_control(el) && has_attr(el, "disabled");
	case P_ENABLED:
		return form_control(el) && !has_attr(el, "disabled");
	case P_REQUIRED:
	case P_OPTIONAL:
		if (!tag_is(el, "input") && !tag_is(el, "select") &&
				!tag_is(el, "textarea"))
			return false;
		return has_attr(el, "required") == (sm->sub == P_REQUIRED);
	case P_READ_WRITE:
		return read_write(el);
	case P_READ_ONLY:
		return !read_write(el);
	case P_LINK:
		return (tag_is(el, "a") || tag_is(el, "area") ||
				tag_is(el, "link")) && has_attr(el, "href");
	case P_PLACEHOLDER_SHOWN: {
		dom_string *v;
		bool r;
		if ((!tag_is(el, "input") && !tag_is(el, "textarea")) ||
				!has_attr(el, "placeholder"))
			return false;
		if (tag_is(el, "textarea"))
			return is_empty(el);
		v = attr(el, "value");
		if (v == NULL)
			return true;
		r = dom_string_byte_length(v) == 0;
		dom_string_unref(v);
		return r;
	}
	case P_LANG:
		return match_lang(el, sm->name);
	case P_DIR: {
		dom_node *n;
		for (n = el; n != NULL; n = el_parent(n)) {
			if (attr_is(n, "dir", "rtl"))
				return sm->name != NULL &&
						strcmp(sm->name, "rtl") == 0;
			if (attr_is(n, "dir", "ltr"))
				break;
		}
		return sm->name != NULL && strcmp(sm->name, "ltr") == 0;
	}
	case P_INDETERMINATE:
		/* a progress bar without a value (a checkbox's is a script
		 * state the DOM doesn't keep) */
		return tag_is(el, "progress") && !has_attr(el, "value");
	case P_TRUE:
		return true;
	default:
		return false;
	}
}

static bool match_nth(const struct qsimple *sm, dom_node *el,
		const struct qctx *x)
{
	bool last = sm->sub == N_LAST_CHILD || sm->sub == N_LAST_OF_TYPE;
	bool type = sm->sub == N_OF_TYPE || sm->sub == N_LAST_OF_TYPE;
	long pos = 1;
	dom_node *s;

	if (sm->list != NULL && !match_list(sm->list, el, x))
		return false;
	for (s = last ? el_next(el) : el_prev(el); s != NULL;
			s = last ? el_next(s) : el_prev(s)) {
		if (type) {
			if (!same_type(s, el))
				continue;
		} else if (sm->list != NULL) {
			if (!match_list(sm->list, s, x))
				continue;
		}
		pos++;
	}
	if (sm->a == 0)
		return pos == sm->b;
	return (pos - sm->b) / sm->a >= 0 && (pos - sm->b) % sm->a == 0;
}

static bool match_attr(const struct qsimple *sm, dom_node *el)
{
	dom_string *v = NULL;
	const char *d, *w;
	size_t dl, wl, i;
	bool r = false;

	if (sm->dlower != NULL && dom_element_get_attribute(
			(dom_element *) el, sm->dlower, &v) != DOM_NO_ERR)
		v = NULL;
	if (v == NULL && (sm->dname == NULL || dom_element_get_attribute(
			(dom_element *) el, sm->dname, &v) != DOM_NO_ERR))
		v = NULL;
	if (v == NULL)
		return false;
	if (sm->op == 0) {
		dom_string_unref(v);
		return true;
	}
	d = dom_string_data(v);
	dl = dom_string_byte_length(v);
	w = sm->val;
	wl = strlen(w);
	/* ci_eq(d, n, w) with n == strlen(w) compares a prefix of d */
	switch (sm->op) {
	case '=':
		r = dl == wl && (sm->icase ? ci_eq(d, dl, w) :
				memcmp(d, w, wl) == 0);
		break;
	case '^':
		r = wl > 0 && dl >= wl && (sm->icase ? ci_eq(d, wl, w) :
				memcmp(d, w, wl) == 0);
		break;
	case '$':
		r = wl > 0 && dl >= wl && (sm->icase ?
				ci_eq(d + dl - wl, wl, w) :
				memcmp(d + dl - wl, w, wl) == 0);
		break;
	case '*':
		if (wl == 0 || dl < wl)
			break;
		for (i = 0; i + wl <= dl && !r; i++)
			r = sm->icase ? ci_eq(d + i, wl, w) :
					memcmp(d + i, w, wl) == 0;
		break;
	case '~':
		if (wl == 0 || strpbrk(w, " \t\n\r\f") != NULL)
			break;
		for (i = 0; i < dl && !r; ) {
			size_t st;
			while (i < dl && is_space((unsigned char) d[i]))
				i++;
			st = i;
			while (i < dl && !is_space((unsigned char) d[i]))
				i++;
			if (i - st == wl)
				r = sm->icase ? ci_eq(d + st, wl, w) :
						memcmp(d + st, w, wl) == 0;
		}
		break;
	case '|':
		r = (dl == wl || (dl > wl && d[wl] == '-')) &&
				(sm->icase ? ci_eq(d, wl, w) :
				memcmp(d, w, wl) == 0);
		break;
	}
	dom_string_unref(v);
	return r;
}

static bool match_has(const struct qsel *s, dom_node *el,
		const struct qctx *x)
{
	const struct qcomplex *c;
	struct qctx y;
	dom_node *n, *sib;

	y = *x;
	y.anchor = el;
	for (c = s->first; c != NULL; c = c->next) {
		if (c->lead == '+' || c->lead == '~') {
			for (sib = el_next(el); sib != NULL; sib = el_next(sib)) {
				for (n = sib; n != NULL; n = el_following(n, sib))
					if (match_complex(c, n, &y))
						return true;
				if (c->lead == '+' && c->last->prev == NULL)
					break;
			}
		} else {
			for (n = el_first_child(el); n != NULL;
					n = el_following(n, el))
				if (match_complex(c, n, &y))
					return true;
		}
	}
	return false;
}

static bool match_simple(const struct qsimple *sm, dom_node *el,
		const struct qctx *x)
{
	switch (sm->kind) {
	case K_TAG:
		return tag_is(el, sm->name);
	case K_ID: {
		dom_string *v = NULL;
		bool r;
		if (sm->dname == NULL || sm->val == NULL ||
				dom_element_get_attribute((dom_element *) el,
				sm->dname, &v) != DOM_NO_ERR || v == NULL)
			return false;
		r = dom_string_byte_length(v) == strlen(sm->val) &&
				memcmp(dom_string_data(v), sm->val,
				strlen(sm->val)) == 0;
		dom_string_unref(v);
		return r;
	}
	case K_CLASS: {
		bool r = false;
		if (sm->lname == NULL || dom_element_has_class(
				(dom_element *) el, sm->lname, &r) !=
				DOM_NO_ERR)
			return false;
		return r;
	}
	case K_ATTR:
		return match_attr(sm, el);
	case K_PSEUDO:
		return match_pseudo(sm, el, x);
	case K_NOT:
		return !match_list(sm->list, el, x);
	case K_IS:
		return match_list(sm->list, el, x);
	case K_HAS:
		return match_has(sm->list, el, x);
	case K_NTH:
		return match_nth(sm, el, x);
	default:
		return false;
	}
}

static bool match_compound(const struct qcompound *c, dom_node *el,
		const struct qctx *x)
{
	const struct qsimple *sm;

	for (sm = c->first; sm != NULL; sm = sm->next)
		if (!match_simple(sm, el, x))
			return false;
	return true;
}

static bool match_from(const struct qcompound *c, dom_node *el,
		const struct qctx *x);

/* Whether n is what lies to the left of compound c */
static bool left_ok(const struct qcompound *c, dom_node *n,
		const struct qctx *x)
{
	if (c->prev != NULL)
		return match_from(c->prev, n, x);
	return n == x->anchor;
}

static bool match_from(const struct qcompound *c, dom_node *el,
		const struct qctx *x)
{
	dom_node *n;

	if (!match_compound(c, el, x))
		return false;
	switch (c->comb) {
	case '>':
		n = el_parent(el);
		return n != NULL && left_ok(c, n, x);
	case ' ':
		for (n = el_parent(el); n != NULL; n = el_parent(n))
			if (left_ok(c, n, x))
				return true;
		return false;
	case '+':
		n = el_prev(el);
		return n != NULL && left_ok(c, n, x);
	case '~':
		for (n = el_prev(el); n != NULL; n = el_prev(n))
			if (left_ok(c, n, x))
				return true;
		return false;
	default:
		return true;
	}
}

static bool match_complex(const struct qcomplex *c, dom_node *el,
		const struct qctx *x)
{
	return match_from(c->last, el, x);
}

static bool match_list(const struct qsel *s, dom_node *el,
		const struct qctx *x)
{
	const struct qcomplex *c;

	if (s == NULL)
		return false;
	for (c = s->first; c != NULL; c = c->next)
		if (match_complex(c, el, x))
			return true;
	return false;
}

bool qsel_match(const struct qsel *s, dom_node *el, dom_node *scope)
{
	struct qctx x;

	if (s == NULL || el == NULL || !is_element(el))
		return false;
	x.scope = scope;
	x.anchor = NULL;
	return match_list(s, el, &x);
}

/* ---- the cache ---- */

#define QSEL_CACHE 16

static struct {
	char *text;
	struct qsel *sel;	/* NULL: invalid */
} cache[QSEL_CACHE];
static int cache_next;

const struct qsel *qsel_get(const char *text)
{
	struct qp p;
	struct qsel *s;
	int i;

	if (text == NULL)
		return NULL;
	for (i = 0; i < QSEL_CACHE; i++)
		if (cache[i].text != NULL && strcmp(cache[i].text, text) == 0)
			return cache[i].sel;
	p.s = text;
	p.bad = 0;
	s = parse_list(&p, 0, 0);
	i = cache_next;
	cache_next = (cache_next + 1) % QSEL_CACHE;
	free(cache[i].text);
	free_sel(cache[i].sel);
	/* if qdup fails the entry is never found, and freed next time round */
	cache[i].text = qdup(text);
	cache[i].sel = s;
	return s;
}
