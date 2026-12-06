/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 *
 * legacy-Windows port: recognised properties.  See generic.h.
 *
 * Each grammar is written in the specifications' value definition syntax
 * (css-values-4 section 2): keywords, <types>, <'property'> references,
 * [ ] groups, juxtaposition, && || and |, the ? * + # {A,B} multipliers,
 * literal , / and quoted characters, and name( ... ) functions.  They are
 * compiled the first time they are needed and matched with backtracking,
 * so "a? b" and "[a || b] c" work as the specifications mean them.
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "stylesheet.h"
#include "parse/custom_properties.h"
#include "parse/generic.h"
#include "parse/language.h"
#include "parse/properties/utils.h"

/* ---- Grammar tables ------------------------------------------------- */

typedef struct gentry {
	const char *name;
	const char *grammar;
} gentry;

#include "parse/generic_table.h"

#define N_GPROPS (sizeof(gprops) / sizeof(gprops[0]))
#define N_GTYPES (sizeof(gtypes) / sizeof(gtypes[0]))

/* ---- Compiled grammar ----------------------------------------------- */

enum {
	G_SEQ, G_ALL, G_ANY, G_ONE,	/* juxtaposition, &&, ||, | */
	G_KW, G_CHAR, G_BUILTIN, G_TYPE, G_PROP, G_FUNC, G_NEVER
};

#define G_INF 255

typedef struct gnode {
	uint8_t kind;
	uint8_t min, max;	/* multiplier */
	uint8_t comma;		/* '#': comma separated repetitions */
	uint8_t nonneg;		/* [0,inf] range on a number type */
	const char *s;		/* keyword, function name, character */
	uint16_t len;
	int16_t ref;		/* builtin id, or index into gtypes/gprops */
	uint16_t n;
	struct gnode **kid;
} gnode;

/* Builtin types, matched in code */
enum {
	B_LENGTH, B_PERCENTAGE, B_LENGTH_PERCENTAGE, B_NUMBER, B_INTEGER,
	B_ANGLE, B_ANGLE_PERCENTAGE, B_TIME, B_FREQUENCY, B_RESOLUTION,
	B_FLEX, B_STRING, B_URL, B_IDENT, B_CUSTOM_IDENT, B_DASHED_IDENT,
	B_NS_COLOR, B_ANY, B_HASH, B_UNICODE_RANGE, B_NUMBER_PERCENTAGE,
	B_ZERO, B_ANGLE_ZERO, B_TIME_PERCENTAGE, B_DECIBEL, B_SEMITONES,
	B_COUNT
};

static const char *const builtin_names[B_COUNT] = {
	"length", "percentage", "length-percentage", "number", "integer",
	"angle", "angle-percentage", "time", "frequency", "resolution",
	"flex", "string", "url", "ident", "custom-ident", "dashed-ident",
	"ns-color", "any-value", "hash-token", "unicode-range",
	"number-percentage", "zero", "angle-zero", "time-percentage",
	"decibel", "semitones"
};

static gnode **prop_root;	/* compiled lazily, one per gprops entry */
static gnode **type_root;
static uint8_t *type_busy;
static uint16_t *prop_order;	/* gprops indices sorted by name */

/* ---- Grammar compiler ----------------------------------------------- */

typedef struct gparse {
	const char *p;
	int bad;
} gparse;

static gnode *gnode_new(uint8_t kind)
{
	gnode *n = calloc(1, sizeof(gnode));

	if (n != NULL) {
		n->kind = kind;
		n->min = n->max = 1;
	}
	return n;
}

static void gnode_add(gnode *n, gnode *k, gparse *gp)
{
	gnode **kid;

	if (k == NULL) {
		gp->bad = 1;
		return;
	}
	kid = realloc(n->kid, (n->n + 1) * sizeof(gnode *));
	if (kid == NULL) {
		gp->bad = 1;
		return;
	}
	n->kid = kid;
	n->kid[n->n++] = k;
}

static void gskip(gparse *gp)
{
	while (*gp->p == ' ' || *gp->p == '\t' || *gp->p == '\n')
		gp->p++;
}

static int gisname(char ch)
{
	return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
			(ch >= '0' && ch <= '9') || ch == '-' || ch == '_';
}

static int find_named(const gentry *t, size_t n, const char *s, size_t len)
{
	size_t i;

	for (i = 0; i < n; i++) {
		if (strlen(t[i].name) == len && strncmp(t[i].name, s, len) == 0)
			return (int) i;
	}
	return -1;
}

static gnode *g_alt(gparse *gp);

static unsigned int gnumber(gparse *gp)
{
	unsigned int v = 0;

	while (*gp->p >= '0' && *gp->p <= '9')
		v = v * 10 + (unsigned int) (*gp->p++ - '0');
	return v > 254 ? 254 : v;
}

static void g_multiplier(gparse *gp, gnode *n)
{
	for (;;) {
		switch (*gp->p) {
		case '?': n->min = 0; n->max = 1; gp->p++; continue;
		case '*': n->min = 0; n->max = G_INF; gp->p++; continue;
		case '+': n->min = 1; n->max = G_INF; gp->p++; continue;
		case '!': gp->p++; continue;
		case '#':
			n->comma = 1;
			n->max = G_INF;
			gp->p++;
			continue;
		case '{':
			gp->p++;
			n->min = (uint8_t) gnumber(gp);
			if (*gp->p == ',') {
				gp->p++;
				n->max = (*gp->p == '}') ? G_INF :
						(uint8_t) gnumber(gp);
			} else {
				n->max = n->min;
			}
			if (*gp->p != '}') {
				gp->bad = 1;
				return;
			}
			gp->p++;
			continue;
		default:
			return;
		}
	}
}

/* One component: keyword, <type>, function, [ group ], or a character */
static gnode *g_atom(gparse *gp)
{
	gnode *n = NULL;
	const char *s;

	gskip(gp);
	s = gp->p;

	if (*s == '[') {
		gp->p++;
		n = g_alt(gp);
		gskip(gp);
		if (*gp->p != ']') {
			gp->bad = 1;
			return n;
		}
		gp->p++;
		if (n != NULL && (n->min != 1 || n->max != 1 ||
				n->comma != 0)) {
			/* "[ a+ ]#": wrap, so each keeps its multiplier */
			gnode *w = gnode_new(G_SEQ);
			if (w == NULL) {
				gp->bad = 1;
				return n;
			}
			gnode_add(w, n, gp);
			n = w;
		}
	} else if (*s == '<') {
		const char *name;
		size_t len;
		int prop = 0, i;

		gp->p++;
		if (*gp->p == '\'') {
			prop = 1;
			gp->p++;
		}
		name = gp->p;
		while (gisname(*gp->p))
			gp->p++;
		len = (size_t) (gp->p - name);
		/* A trailing "()" names a function's own type */
		if (gp->p[0] == '(' && gp->p[1] == ')') {
			gp->p += 2;
			len += 2;
		}
		if (prop && *gp->p == '\'')
			gp->p++;
		n = gnode_new(G_BUILTIN);
		if (n == NULL) {
			gp->bad = 1;
			return NULL;
		}
		gskip(gp);
		if (*gp->p == '[') {
			/* A range: only [0,inf] is enforced */
			gp->p++;
			gskip(gp);
			if (*gp->p == '0')
				n->nonneg = 1;
			while (*gp->p != ']' && *gp->p != '\0')
				gp->p++;
			if (*gp->p == ']')
				gp->p++;
			gskip(gp);
		}
		if (*gp->p != '>') {
			gp->bad = 1;
			return n;
		}
		gp->p++;
		n->s = name;
		n->len = (uint16_t) len;
		if (prop) {
			n->kind = G_PROP;
			n->ref = (int16_t) find_named(gprops, N_GPROPS,
					name, len);
		} else {
			n->ref = -1;
			for (i = 0; i < B_COUNT; i++) {
				if (strlen(builtin_names[i]) == len &&
						strncmp(builtin_names[i], name,
							len) == 0) {
					n->ref = (int16_t) i;
					break;
				}
			}
			if (n->ref < 0) {
				n->kind = G_TYPE;
				n->ref = (int16_t) find_named(gtypes, N_GTYPES,
						name, len);
			}
		}
		if (n->ref < 0)
			n->kind = G_NEVER;
	} else if (*s == '\'') {
		n = gnode_new(G_CHAR);
		if (n == NULL || s[1] == '\0' || s[2] != '\'') {
			gp->bad = 1;
			return n;
		}
		n->s = s + 1;
		n->len = 1;
		gp->p += 3;
	} else if (gisname(*s)) {
		while (gisname(*gp->p))
			gp->p++;
		if (*gp->p == '(') {
			n = gnode_new(G_FUNC);
			if (n == NULL) {
				gp->bad = 1;
				return NULL;
			}
			n->s = s;
			n->len = (uint16_t) (gp->p - s);
			gp->p++;
			gskip(gp);
			if (*gp->p != ')')
				gnode_add(n, g_alt(gp), gp);
			gskip(gp);
			if (*gp->p != ')') {
				gp->bad = 1;
				return n;
			}
			gp->p++;
		} else {
			n = gnode_new(G_KW);
			if (n == NULL) {
				gp->bad = 1;
				return NULL;
			}
			n->s = s;
			n->len = (uint16_t) (gp->p - s);
		}
	} else if (*s == ',' || *s == '/' || *s == ':' || *s == ';' ||
			*s == '=') {
		n = gnode_new(G_CHAR);
		if (n == NULL) {
			gp->bad = 1;
			return NULL;
		}
		n->s = s;
		n->len = 1;
		gp->p++;
	} else {
		gp->bad = 1;
		return NULL;
	}

	if (n != NULL)
		g_multiplier(gp, n);
	return n;
}

static int g_at_end(gparse *gp)
{
	gskip(gp);
	return *gp->p == '\0' || *gp->p == ']' || *gp->p == ')' ||
			*gp->p == '|' || (gp->p[0] == '&' && gp->p[1] == '&');
}

/* Collapse a one-child group made by the levels below */
static gnode *g_single(gnode *n)
{
	gnode *k;

	if (n == NULL || n->n != 1 || n->min != 1 || n->max != 1 ||
			n->comma != 0)
		return n;
	k = n->kid[0];
	free(n->kid);
	free(n);
	return k;
}

static gnode *g_seq(gparse *gp)
{
	gnode *n = gnode_new(G_SEQ);

	if (n == NULL) {
		gp->bad = 1;
		return NULL;
	}
	while (!gp->bad && !g_at_end(gp))
		gnode_add(n, g_atom(gp), gp);
	return g_single(n);
}

static gnode *g_level(gparse *gp, uint8_t kind, const char *op,
		gnode *(*below)(gparse *))
{
	gnode *n = gnode_new(kind);
	size_t ol = strlen(op);

	if (n == NULL) {
		gp->bad = 1;
		return NULL;
	}
	gnode_add(n, below(gp), gp);
	for (;;) {
		gskip(gp);
		if (gp->bad || strncmp(gp->p, op, ol) != 0)
			break;
		/* '|' is not the start of '||' */
		if (ol == 1 && gp->p[1] == '|')
			break;
		gp->p += ol;
		gnode_add(n, below(gp), gp);
	}
	return g_single(n);
}

static gnode *g_all(gparse *gp)
{
	return g_level(gp, G_ALL, "&&", g_seq);
}

static gnode *g_any(gparse *gp)
{
	return g_level(gp, G_ANY, "||", g_all);
}

static gnode *g_alt(gparse *gp)
{
	return g_level(gp, G_ONE, "|", g_any);
}

static gnode *g_compile(const char *grammar)
{
	gparse gp;
	gnode *n;

	gp.p = grammar;
	gp.bad = 0;
	n = g_alt(&gp);
	gskip(&gp);
	if (gp.bad || *gp.p != '\0') {
		/* A grammar this compiler can't read never matches; the
		 * table is fixed, so this is caught when it is written. */
		n = gnode_new(G_NEVER);
	}
	return n;
}

static int g_tables_init(void)
{
	size_t i, j;

	if (prop_root != NULL)
		return 1;
	prop_root = calloc(N_GPROPS, sizeof(gnode *));
	type_root = calloc(N_GTYPES, sizeof(gnode *));
	type_busy = calloc(N_GTYPES, 1);
	prop_order = malloc(N_GPROPS * sizeof(uint16_t));
	if (prop_root == NULL || type_root == NULL || type_busy == NULL ||
			prop_order == NULL) {
		free(prop_root);
		free(type_root);
		free(type_busy);
		free(prop_order);
		prop_root = NULL;
		type_root = NULL;
		type_busy = NULL;
		prop_order = NULL;
		return 0;
	}
	/* Insertion sort: the table is small and this runs once */
	for (i = 0; i < N_GPROPS; i++) {
		uint16_t v = (uint16_t) i;
		j = i;
		while (j > 0 && strcmp(gprops[prop_order[j - 1]].name,
				gprops[v].name) > 0) {
			prop_order[j] = prop_order[j - 1];
			j--;
		}
		prop_order[j] = v;
	}
	return 1;
}

static gnode *g_prop(int i)
{
	if (prop_root[i] == NULL)
		prop_root[i] = g_compile(gprops[i].grammar);
	return prop_root[i];
}

static gnode *g_type(int i)
{
	if (type_root[i] == NULL)
		type_root[i] = g_compile(gtypes[i].grammar);
	return type_root[i];
}

/* ---- Matching ------------------------------------------------------- */

typedef struct gmatch {
	css_language *c;
	const parserutils_vector *vector;
	const css_token **tok;	/* value tokens, whitespace left out */
	int32_t *vix;		/* each one's index in the vector */
	int ntok;
	int limit;		/* tokens at or past this are out of reach */
	long steps;
} gmatch;

static gmatch *M;

#define G_MAX_STEPS 200000L

typedef struct gk gk;
struct gk {
	int (*fn)(const gk *k, int pos);
	const gk *next;
	const gnode *n;
	int a, b;
	unsigned long mask;
};

static int g_match(const gnode *n, int pos, const gk *k);

static const css_token *T(int pos)
{
	return (pos >= 0 && pos < M->limit) ? M->tok[pos] : NULL;
}

static int ieq(lwc_string *s, const char *t, size_t len)
{
	return s != NULL && lwc_string_length(s) == len &&
			strncasecmp(lwc_string_data(s), t, len) == 0;
}

static int is_char(const css_token *t, char ch)
{
	return t != NULL && t->type == CSS_TOKEN_CHAR && t->idata != NULL &&
			lwc_string_length(t->idata) == 1 &&
			lwc_string_data(t->idata)[0] == ch;
}

/* Index of the ')' (or ']') closing the block opened at pos */
static int g_close(int pos)
{
	int depth = 0, i;

	for (i = pos; i < M->limit; i++) {
		const css_token *t = M->tok[i];
		if (t->type == CSS_TOKEN_FUNCTION || is_char(t, '(') ||
				is_char(t, '['))
			depth++;
		else if (is_char(t, ')') || is_char(t, ']')) {
			if (--depth == 0)
				return i;
			if (depth < 0)
				return -1;
		}
	}
	return -1;
}

/* Numbers and dimensions */

enum {
	T_NUM = 1, T_LEN = 2, T_PCT = 4, T_ANG = 8, T_TIME = 16,
	T_FREQ = 32, T_RES = 64, T_FLEX = 128, T_DB = 256, T_ST = 512,
	T_LP = T_LEN | T_PCT, T_ANY = 1023
};

/* Length of the number at the start of s, or 0 */
static size_t num_prefix(const char *s, size_t len, int *integer, int *neg,
		int *zero)
{
	size_t i = 0, d = 0;

	*integer = 1;
	*neg = 0;
	*zero = 1;
	if (i < len && (s[i] == '+' || s[i] == '-')) {
		*neg = (s[i] == '-');
		i++;
	}
	while (i < len && s[i] >= '0' && s[i] <= '9') {
		if (s[i] != '0')
			*zero = 0;
		i++;
		d++;
	}
	if (i + 1 < len && s[i] == '.' && s[i + 1] >= '0' && s[i + 1] <= '9') {
		*integer = 0;
		i++;
		while (i < len && s[i] >= '0' && s[i] <= '9') {
			if (s[i] != '0')
				*zero = 0;
			i++;
			d++;
		}
	}
	if (d == 0)
		return 0;
	if (i + 1 < len && (s[i] == 'e' || s[i] == 'E') &&
			((s[i + 1] >= '0' && s[i + 1] <= '9') ||
			(i + 2 < len && (s[i + 1] == '+' || s[i + 1] == '-') &&
			s[i + 2] >= '0' && s[i + 2] <= '9'))) {
		*integer = 0;
		i += 2;
		while (i < len && s[i] >= '0' && s[i] <= '9')
			i++;
	}
	if (*zero)
		*neg = 0;
	return i;
}

static const char *const len_units[] = {
	"px", "em", "ex", "ch", "rem", "lh", "rlh", "vw", "vh", "vmin",
	"vmax", "vi", "vb", "cm", "mm", "q", "in", "pt", "pc", "cap",
	"rcap", "ic", "ric", "rex", "rch", "svw", "svh", "svi", "svb",
	"svmin", "svmax", "lvw", "lvh", "lvi", "lvb", "lvmin", "lvmax",
	"dvw", "dvh", "dvi", "dvb", "dvmin", "dvmax", "cqw", "cqh", "cqi",
	"cqb", "cqmin", "cqmax", NULL
};
static const char *const ang_units[] = { "deg", "grad", "rad", "turn", NULL };
static const char *const time_units[] = { "s", "ms", NULL };
static const char *const freq_units[] = { "hz", "khz", NULL };
static const char *const res_units[] = { "dpi", "dpcm", "dppx", "x", NULL };

static int unit_in(const char *u, size_t len, const char *const *list)
{
	for (; *list != NULL; list++) {
		if (strlen(*list) == len && strncasecmp(*list, u, len) == 0)
			return 1;
	}
	return 0;
}

/* Type of a NUMBER, PERCENTAGE or DIMENSION token, 0 if none */
static int tok_numtype(const css_token *t, int *integer, int *neg, int *zero)
{
	const char *s;
	size_t len, n;

	if (t == NULL || t->idata == NULL)
		return 0;
	s = lwc_string_data(t->idata);
	len = lwc_string_length(t->idata);
	if (t->type == CSS_TOKEN_NUMBER) {
		n = num_prefix(s, len, integer, neg, zero);
		return n == len ? T_NUM : 0;
	}
	if (t->type == CSS_TOKEN_PERCENTAGE) {
		if (len > 0 && s[len - 1] == '%')
			len--;
		n = num_prefix(s, len, integer, neg, zero);
		return n == len ? T_PCT : 0;
	}
	if (t->type != CSS_TOKEN_DIMENSION)
		return 0;
	n = num_prefix(s, len, integer, neg, zero);
	if (n == 0 || n == len)
		return 0;
	s += n;
	len -= n;
	if (unit_in(s, len, len_units))
		return T_LEN;
	if (unit_in(s, len, ang_units))
		return T_ANG;
	if (unit_in(s, len, time_units))
		return T_TIME;
	if (unit_in(s, len, freq_units))
		return T_FREQ;
	if (unit_in(s, len, res_units))
		return T_RES;
	if (len == 2 && strncasecmp(s, "fr", 2) == 0)
		return T_FLEX;
	if (len == 2 && strncasecmp(s, "db", 2) == 0)
		return T_DB;
	if (len == 2 && strncasecmp(s, "st", 2) == 0)
		return T_ST;
	/* "1.5--bs": a custom unit, substituted later, so it could be any */
	if (len > 2 && s[0] == '-' && s[1] == '-')
		return T_ANY;
	return 0;
}

/* Math functions: the type of the expression in [pos, end), or -1 */
static int m_sum(int *pos, int end);
static int is_math_func(const css_token *t);

static int m_combine_add(int a, int b)
{
	if (a < 0 || b < 0)
		return -1;
	if (a == b)
		return a;
	if ((a | b) == T_LP || ((a | b) & ~T_LP) == 0)
		return ((a | b) & T_LP) == (a | b) ? (a | b) : -1;
	return -1;
}

static int m_args(int pos, int end, int *types, int max)
{
	int n = 0;

	while (pos < end) {
		int t = m_sum(&pos, end);
		if (t < 0 || n == max)
			return -1;
		types[n++] = t;
		if (pos < end) {
			if (!is_char(M->tok[pos], ','))
				return -1;
			pos++;
			if (pos == end)
				return -1;
		}
	}
	return n;
}

static int m_same(const int *types, int n)
{
	int i, t;

	if (n < 1)
		return -1;
	t = types[0];
	for (i = 1; i < n; i++)
		t = m_combine_add(t, types[i]);
	return t;
}

static int m_is_func(const css_token *t, const char *name)
{
	return t != NULL && t->type == CSS_TOKEN_FUNCTION &&
			ieq(t->idata, name, strlen(name));
}

/* A math function at pos: its type, *after set past its ')'; -1 if not */
static int m_function(int pos, int *after)
{
	const css_token *t = T(pos);
	int types[16], n, close, start;

	if (t == NULL || t->type != CSS_TOKEN_FUNCTION)
		return -1;
	close = g_close(pos);
	if (close < 0)
		return -1;
	start = pos + 1;
	*after = close + 1;

	if (m_is_func(t, "calc") || m_is_func(t, "abs")) {
		n = m_args(start, close, types, 1);
		return n == 1 ? types[0] : -1;
	}
	if (m_is_func(t, "-webkit-calc") || m_is_func(t, "-moz-calc")) {
		n = m_args(start, close, types, 1);
		return n == 1 ? types[0] : -1;
	}
	if (m_is_func(t, "min") || m_is_func(t, "max") ||
			m_is_func(t, "hypot")) {
		n = m_args(start, close, types, 16);
		return m_same(types, n);
	}
	if (m_is_func(t, "clamp")) {
		/* clamp(none | min, val, none | max) */
		int i, p = start, k = 0, ty = 0;
		for (i = 0; i < 3; i++) {
			if (T(p) != NULL && T(p)->type == CSS_TOKEN_IDENT &&
					i != 1 && ieq(T(p)->idata, "none", 4)) {
				p++;
			} else {
				int tt = m_sum(&p, close);
				if (tt < 0)
					return -1;
				ty = k++ ? m_combine_add(ty, tt) : tt;
			}
			if (i < 2) {
				if (p >= close || !is_char(M->tok[p], ','))
					return -1;
				p++;
			}
		}
		return p == close ? ty : -1;
	}
	if (m_is_func(t, "round")) {
		int p = start;
		const css_token *s = T(p);
		if (s != NULL && s->type == CSS_TOKEN_IDENT &&
				(ieq(s->idata, "nearest", 7) ||
				ieq(s->idata, "up", 2) ||
				ieq(s->idata, "down", 4) ||
				ieq(s->idata, "to-zero", 7))) {
			p++;
			if (p >= close || !is_char(M->tok[p], ','))
				return -1;
			p++;
		}
		n = m_args(p, close, types, 2);
		if (n == 1)
			return types[0];
		return n == 2 ? m_same(types, 2) : -1;
	}
	if (m_is_func(t, "mod") || m_is_func(t, "rem")) {
		n = m_args(start, close, types, 2);
		return n == 2 ? m_same(types, 2) : -1;
	}
	if (m_is_func(t, "sin") || m_is_func(t, "cos") ||
			m_is_func(t, "tan")) {
		n = m_args(start, close, types, 1);
		return (n == 1 && (types[0] == T_NUM || types[0] == T_ANG)) ?
				T_NUM : -1;
	}
	if (m_is_func(t, "asin") || m_is_func(t, "acos") ||
			m_is_func(t, "atan")) {
		n = m_args(start, close, types, 1);
		return (n == 1 && types[0] == T_NUM) ? T_ANG : -1;
	}
	if (m_is_func(t, "atan2")) {
		n = m_args(start, close, types, 2);
		return (n == 2 && m_same(types, 2) >= 0) ? T_ANG : -1;
	}
	if (m_is_func(t, "pow") || m_is_func(t, "log")) {
		n = m_args(start, close, types, 2);
		return ((n == 2 || (n == 1 && m_is_func(t, "log"))) &&
				types[0] == T_NUM &&
				(n == 1 || types[1] == T_NUM)) ? T_NUM : -1;
	}
	if (m_is_func(t, "sqrt") || m_is_func(t, "exp")) {
		n = m_args(start, close, types, 1);
		return (n == 1 && types[0] == T_NUM) ? T_NUM : -1;
	}
	if (m_is_func(t, "sign")) {
		n = m_args(start, close, types, 1);
		return n == 1 ? T_NUM : -1;
	}
	if (m_is_func(t, "progress")) {
		n = m_args(start, close, types, 3);
		return (n == 3 && m_same(types, 3) >= 0) ? T_NUM : -1;
	}
	if (m_is_func(t, "media-progress") ||
			m_is_func(t, "container-progress")) {
		/* feature [of name]?, start, end */
		int p = start;
		if (T(p) == NULL || T(p)->type != CSS_TOKEN_IDENT)
			return -1;
		p++;
		if (T(p) != NULL && T(p)->type == CSS_TOKEN_IDENT &&
				ieq(T(p)->idata, "of", 2))
			p += 2;
		if (p >= close || !is_char(M->tok[p], ','))
			return -1;
		n = m_args(p + 1, close, types, 2);
		return (n == 2 && m_same(types, 2) >= 0) ? T_NUM : -1;
	}
	if (m_is_func(t, "sibling-count") || m_is_func(t, "sibling-index"))
		return close == start ? T_NUM : -1;
	if (m_is_func(t, "random") || m_is_func(t, "calc-mix")) {
		/* random([ident... ,]? a, b [, by? step]?), calc-mix(p, a, b) */
		int p = start;
		if (m_is_func(t, "calc-mix") || (T(p) != NULL &&
				(T(p)->type == CSS_TOKEN_IDENT ||
				T(p)->type == CSS_TOKEN_FUNCTION) &&
				!is_math_func(T(p)))) {
			while (p < close && !is_char(M->tok[p], ','))
				p++;
			if (p == close)
				return -1;
			p++;
		}
		n = m_args(p, close, types, 3);
		return (n >= 2 && m_same(types, 2) >= 0) ? m_same(types, 2) :
				-1;
	}
	return -1;
}

static int m_factor(int *pos, int end)
{
	const css_token *t;
	int ty, i, z, ng, after;

	if (*pos >= end)
		return -1;
	t = M->tok[*pos];
	ty = tok_numtype(t, &i, &ng, &z);
	if (ty != 0) {
		(*pos)++;
		return ty;
	}
	if (t->type == CSS_TOKEN_IDENT) {
		if (ieq(t->idata, "e", 1) || ieq(t->idata, "pi", 2) ||
				ieq(t->idata, "infinity", 8) ||
				ieq(t->idata, "-infinity", 9) ||
				ieq(t->idata, "nan", 3)) {
			(*pos)++;
			return T_NUM;
		}
		/* a relative colour's channel ("calc(h + 180)") */
		(*pos)++;
		return T_NUM;
	}
	if (is_char(t, '(')) {
		int close = g_close(*pos), p = *pos + 1;
		if (close < 0 || close >= end)
			return -1;
		ty = m_sum(&p, close);
		if (ty < 0 || p != close)
			return -1;
		*pos = close + 1;
		return ty;
	}
	if (m_is_func(t, "env")) {
		int close = g_close(*pos);
		if (close < 0 || close >= end)
			return -1;
		*pos = close + 1;
		return T_LEN;
	}
	if (t->type == CSS_TOKEN_FUNCTION) {
		int save = M->limit;
		ty = m_function(*pos, &after);
		M->limit = save;
		if (ty < 0 || after > end)
			return -1;
		*pos = after;
		return ty;
	}
	return -1;
}

static int m_product(int *pos, int end)
{
	int ty = m_factor(pos, end);

	while (ty >= 0 && *pos < end && (is_char(M->tok[*pos], '*') ||
			is_char(M->tok[*pos], '/'))) {
		int div = is_char(M->tok[*pos], '/'), r;
		(*pos)++;
		r = m_factor(pos, end);
		if (r < 0)
			return -1;
		if (r == T_NUM)
			continue;
		if (div)
			ty = (r == ty) ? T_NUM : -1;
		else
			ty = (ty == T_NUM) ? r : -1;
	}
	return ty;
}

static int m_sum(int *pos, int end)
{
	int ty = m_product(pos, end);

	while (ty >= 0 && *pos < end && (is_char(M->tok[*pos], '+') ||
			is_char(M->tok[*pos], '-'))) {
		(*pos)++;
		ty = m_combine_add(ty, m_product(pos, end));
	}
	/* "1px -2px": a signed number straight after a term is no operator */
	return ty;
}

static int is_math_func(const css_token *t)
{
	static const char *const names[] = {
		"calc", "min", "max", "clamp", "round", "mod", "rem", "sin",
		"cos", "tan", "asin", "acos", "atan", "atan2", "pow", "sqrt",
		"hypot", "log", "exp", "abs", "sign", "-webkit-calc",
		"-moz-calc", "progress", "media-progress",
		"container-progress", "sibling-count", "sibling-index",
		"random", "calc-mix", NULL
	};
	int i;

	if (t == NULL || t->type != CSS_TOKEN_FUNCTION)
		return 0;
	for (i = 0; names[i] != NULL; i++) {
		if (ieq(t->idata, names[i], strlen(names[i])))
			return 1;
	}
	return 0;
}

/* A number-like builtin at pos whose type is in want: end, or -1 */
static int b_numeric(int pos, int want, int need_int, int nonneg,
		int zero_ok)
{
	const css_token *t = T(pos);
	int ty, integer, neg, zero, after;

	if (t == NULL)
		return -1;
	if (m_is_func(t, "env")) {
		/* env() stands for whatever the user agent gives */
		after = g_close(pos);
		return after < 0 ? -1 : after + 1;
	}
	if (is_math_func(t)) {
		ty = m_function(pos, &after);
		if (ty > 0 && (ty & ~want) == 0 && after <= M->limit)
			return after;
		return -1;
	}
	ty = tok_numtype(t, &integer, &neg, &zero);
	if (ty == 0)
		return -1;
	if (ty == T_NUM && (want & T_NUM) == 0) {
		/* unitless zero is a length, and an angle where allowed */
		if (!zero || !(zero_ok))
			return -1;
	} else if ((ty & want) == 0) {
		return -1;
	}
	if (need_int && !integer)
		return -1;
	if (nonneg && neg)
		return -1;
	return pos + 1;
}

static int css_wide(const css_token *t)
{
	return t != NULL && t->type == CSS_TOKEN_IDENT &&
			(ieq(t->idata, "initial", 7) ||
			ieq(t->idata, "inherit", 7) ||
			ieq(t->idata, "unset", 5) ||
			ieq(t->idata, "revert", 6) ||
			ieq(t->idata, "revert-layer", 12) ||
			ieq(t->idata, "default", 7));
}

/* libcss's colour parser, on the vector itself */
static int b_ns_color(int pos)
{
	int32_t ctx;
	uint16_t value;
	uint32_t colour;
	int i;

	if (T(pos) == NULL)
		return -1;
	ctx = M->vix[pos];
	if (css__parse_colour_specifier(M->c, M->vector, &ctx, &value,
			&colour) != CSS_OK)
		return -1;
	for (i = pos + 1; i < M->ntok; i++) {
		if (M->vix[i] >= ctx)
			break;
	}
	return i <= M->limit ? i : -1;
}

/* Run a builtin at pos and hand its end to k */
static int g_builtin(const gnode *n, int pos, const gk *k)
{
	const css_token *t = T(pos);
	int end = -1;

	switch (n->ref) {
	case B_LENGTH:
		end = b_numeric(pos, T_LEN, 0, n->nonneg, 1);
		break;
	case B_PERCENTAGE:
		end = b_numeric(pos, T_PCT, 0, n->nonneg, 0);
		break;
	case B_LENGTH_PERCENTAGE:
		end = b_numeric(pos, T_LP, 0, n->nonneg, 1);
		break;
	case B_NUMBER:
		end = b_numeric(pos, T_NUM, 0, n->nonneg, 0);
		break;
	case B_INTEGER:
		end = b_numeric(pos, T_NUM, 1, n->nonneg, 0);
		break;
	case B_NUMBER_PERCENTAGE:
		end = b_numeric(pos, T_NUM | T_PCT, 0, n->nonneg, 0);
		break;
	case B_ANGLE:
		end = b_numeric(pos, T_ANG, 0, 0, 0);
		break;
	case B_ANGLE_ZERO:
		end = b_numeric(pos, T_ANG, 0, 0, 1);
		break;
	case B_ANGLE_PERCENTAGE:
		end = b_numeric(pos, T_ANG | T_PCT, 0, 0, 1);
		break;
	case B_TIME:
		end = b_numeric(pos, T_TIME, 0, n->nonneg, 0);
		break;
	case B_TIME_PERCENTAGE:
		end = b_numeric(pos, T_TIME | T_PCT, 0, n->nonneg, 0);
		break;
	case B_FREQUENCY:
		end = b_numeric(pos, T_FREQ, 0, 0, 0);
		break;
	case B_RESOLUTION:
		end = b_numeric(pos, T_RES, 0, 0, 0);
		break;
	case B_FLEX:
		end = b_numeric(pos, T_FLEX, 0, 1, 0);
		break;
	case B_DECIBEL:
		end = b_numeric(pos, T_DB, 0, 0, 0);
		break;
	case B_SEMITONES:
		end = b_numeric(pos, T_ST, 0, 0, 0);
		break;
	case B_ZERO:
		if (t != NULL && t->type == CSS_TOKEN_NUMBER) {
			int i, ng, z;
			if (tok_numtype(t, &i, &ng, &z) == T_NUM && z)
				end = pos + 1;
		}
		break;
	case B_STRING:
		if (t != NULL && t->type == CSS_TOKEN_STRING)
			end = pos + 1;
		break;
	case B_URL:
		if (t != NULL && t->type == CSS_TOKEN_URI)
			end = pos + 1;
		else if (t != NULL && (m_is_func(t, "url") ||
				m_is_func(t, "src")) &&
				T(pos + 1) != NULL &&
				T(pos + 1)->type == CSS_TOKEN_STRING) {
			int close = g_close(pos);
			if (close >= 0)
				end = close + 1;
		}
		break;
	case B_IDENT:
		if (t != NULL && t->type == CSS_TOKEN_IDENT)
			end = pos + 1;
		break;
	case B_CUSTOM_IDENT:
		if (t != NULL && t->type == CSS_TOKEN_IDENT && !css_wide(t) &&
				!ieq(t->idata, "none", 4))
			end = pos + 1;
		break;
	case B_DASHED_IDENT:
		if (t != NULL && t->type == CSS_TOKEN_IDENT &&
				lwc_string_length(t->idata) > 2 &&
				lwc_string_data(t->idata)[0] == '-' &&
				lwc_string_data(t->idata)[1] == '-')
			end = pos + 1;
		break;
	case B_HASH:
		if (t != NULL && t->type == CSS_TOKEN_HASH)
			end = pos + 1;
		break;
	case B_UNICODE_RANGE:
		if (t != NULL && t->type == CSS_TOKEN_UNICODE_RANGE)
			end = pos + 1;
		break;
	case B_NS_COLOR:
		end = b_ns_color(pos);
		break;
	case B_ANY: {
		/* One or more tokens, longest first, blocks kept whole */
		int e, i, depth;
		for (e = M->limit; e > pos; e--) {
			depth = 0;
			for (i = pos; i < e; i++) {
				const css_token *u = M->tok[i];
				if (u->type == CSS_TOKEN_FUNCTION ||
						is_char(u, '(') ||
						is_char(u, '['))
					depth++;
				else if (is_char(u, ')') || is_char(u, ']'))
					if (--depth < 0)
						break;
				if (depth == 0 && is_char(u, ';'))
					break;
			}
			if (i == e && depth == 0 && k->fn(k, e))
				return 1;
		}
		return 0;
	}
	default:
		break;
	}
	return end > pos ? k->fn(k, end) : 0;
}

/* Continuations */

static int k_rep(const gk *k, int pos);
static int g_rep(const gnode *n, int pos, int count, int start,
		const gk *k);
static int g_one(const gnode *n, int pos, const gk *k);

static int k_rep(const gk *k, int pos)
{
	/* no progress: stop repeating, or "a*" would loop */
	if (pos == k->b)
		return 0;
	return g_rep(k->n, pos, k->a + 1, pos, k->next);
}

static int g_rep(const gnode *n, int pos, int count, int start,
		const gk *k)
{
	gk kk;
	int p = pos;

	(void) start;
	if (++M->steps > G_MAX_STEPS)
		return 0;
	if (count < n->max) {
		int ok = 1;
		if (n->comma && count > 0) {
			if (is_char(T(pos), ','))
				p = pos + 1;
			else
				ok = 0;
		}
		if (ok) {
			kk.fn = k_rep;
			kk.next = k;
			kk.n = n;
			kk.a = count;
			kk.b = pos;
			kk.mask = 0;
			if (g_one(n, p, &kk))
				return 1;
		}
	}
	if (count >= n->min)
		return k->fn(k, pos);
	return 0;
}

static int k_seq(const gk *k, int pos);

static int g_seq_from(const gnode *n, int i, int pos, const gk *k)
{
	gk kk;

	if (i == n->n)
		return k->fn(k, pos);
	kk.fn = k_seq;
	kk.next = k;
	kk.n = n;
	kk.a = i + 1;
	kk.b = 0;
	kk.mask = 0;
	return g_match(n->kid[i], pos, &kk);
}

static int k_seq(const gk *k, int pos)
{
	return g_seq_from(k->n, k->a, pos, k->next);
}

static int k_combo(const gk *k, int pos);

static int g_combo(const gnode *n, int pos, unsigned long mask, const gk *k)
{
	gk kk;
	unsigned int i;
	unsigned long all = (n->n >= 32) ? 0xffffffffUL :
			((1UL << n->n) - 1);

	if (++M->steps > G_MAX_STEPS)
		return 0;
	for (i = 0; i < n->n && i < 32; i++) {
		if (mask & (1UL << i))
			continue;
		kk.fn = k_combo;
		kk.next = k;
		kk.n = n;
		kk.a = pos;
		kk.b = 0;
		kk.mask = mask | (1UL << i);
		if (g_match(n->kid[i], pos, &kk))
			return 1;
	}
	if (n->kind == G_ANY ? (mask != 0) : (mask == all))
		return k->fn(k, pos);
	return 0;
}

static int k_combo(const gk *k, int pos)
{
	/* An optional member of && may match nothing; one of || must not */
	if (pos == k->a && k->n->kind == G_ANY)
		return 0;
	return g_combo(k->n, pos, k->mask, k->next);
}

static int k_func(const gk *k, int pos)
{
	int save, r;

	if (pos != k->a)
		return 0;
	/* Back out to the function's caller for the rest */
	save = M->limit;
	M->limit = k->b;
	r = k->next->fn(k->next, k->a + 1);
	M->limit = save;
	return r;
}

/* One occurrence of n, ignoring its multiplier */
static int g_one(const gnode *n, int pos, const gk *k)
{
	const css_token *t = T(pos);
	unsigned int i;

	if (++M->steps > G_MAX_STEPS)
		return 0;

	switch (n->kind) {
	case G_KW:
		if (t != NULL && t->type == CSS_TOKEN_IDENT &&
				ieq(t->idata, n->s, n->len))
			return k->fn(k, pos + 1);
		return 0;
	case G_CHAR:
		if (is_char(t, n->s[0]))
			return k->fn(k, pos + 1);
		return 0;
	case G_BUILTIN:
		return g_builtin(n, pos, k);
	case G_TYPE: {
		int r;
		if (type_busy[n->ref] > 8)
			return 0;
		type_busy[n->ref]++;
		r = g_match(g_type(n->ref), pos, k);
		type_busy[n->ref]--;
		return r;
	}
	case G_PROP:
		return g_match(g_prop(n->ref), pos, k);
	case G_FUNC: {
		int close, save, r;
		gk kk;
		if (t == NULL || t->type != CSS_TOKEN_FUNCTION ||
				!ieq(t->idata, n->s, n->len))
			return 0;
		close = g_close(pos);
		if (close < 0)
			return 0;
		if (n->n == 0) {
			if (close != pos + 1)
				return 0;
			return k->fn(k, close + 1);
		}
		kk.fn = k_func;
		kk.next = k;
		kk.n = n;
		kk.a = close;
		kk.b = M->limit;
		kk.mask = 0;
		save = M->limit;
		M->limit = close;
		r = g_match(n->kid[0], pos + 1, &kk);
		M->limit = save;
		return r;
	}
	case G_SEQ:
		return g_seq_from(n, 0, pos, k);
	case G_ONE:
		for (i = 0; i < n->n; i++) {
			if (g_match(n->kid[i], pos, k))
				return 1;
		}
		return 0;
	case G_ANY:
	case G_ALL:
		return g_combo(n, pos, 0, k);
	default:
		return 0;
	}
}

static int g_match(const gnode *n, int pos, const gk *k)
{
	if (n->min == 1 && n->max == 1 && !n->comma)
		return g_one(n, pos, k);
	return g_rep(n, pos, 0, pos, k);
}

static int k_end(const gk *k, int pos)
{
	(void) k;
	return pos == M->limit;
}

/* ---- Entry points --------------------------------------------------- */

/* A ')' for blocks a value leaves open */
static css_token close_paren;

static int g_close_token(void)
{
	if (close_paren.idata == NULL) {
		if (lwc_intern_string(")", 1, &close_paren.idata) !=
				lwc_error_ok)
			return 0;
		close_paren.type = CSS_TOKEN_CHAR;
		close_paren.data.data = (uint8_t *) ")";
		close_paren.data.len = 1;
	}
	return 1;
}

/* Arbitrary substitution functions (css-values-5): like var(), the value
 * can only be checked once they are replaced */
static int g_substitutes(const gmatch *m)
{
	static const char *const names[] = {
		"attr", "if", "inherit", "first-valid", "toggle", "mix",
		"random-item", "transform-mix", NULL
	};
	int j, k;

	for (j = 0; j < m->ntok; j++) {
		const css_token *t = m->tok[j];
		if (t->type != CSS_TOKEN_FUNCTION)
			continue;
		for (k = 0; names[k] != NULL; k++) {
			if (ieq(t->idata, names[k], strlen(names[k])))
				return 1;
		}
	}
	return 0;
}

static int g_lookup(lwc_string *name)
{
	const char *s = lwc_string_data(name);
	size_t len = lwc_string_length(name);
	int lo = 0, hi = (int) N_GPROPS - 1;

	while (lo <= hi) {
		int mid = (lo + hi) / 2, r;
		const char *e = gprops[prop_order[mid]].name;
		size_t el = strlen(e);
		r = strncasecmp(e, s, el < len ? el : len);
		if (r == 0)
			r = (el < len) ? -1 : (el > len) ? 1 : 0;
		if (r == 0)
			return prop_order[mid];
		if (r < 0)
			lo = mid + 1;
		else
			hi = mid - 1;
	}
	return -1;
}

static css_error g_keep(css_language *c, const css_token *property,
		css_rule *rule, int anim)
{
	css_deferred_decl *dd;
	css_style *style = NULL;
	css_error error;

	dd = calloc(1, sizeof(css_deferred_decl));
	if (dd == NULL)
		return CSS_NOMEM;
	dd->name = lwc_string_ref(property->idata);
	dd->property = CSS_CP_INERT;
	dd->anim = (uint8_t) anim;

	error = css__stylesheet_style_create(c->sheet, &style);
	if (error != CSS_OK) {
		css__deferred_decl_list_destroy(dd);
		return error;
	}
	style->deferred = dd;

	error = css__stylesheet_rule_append_style(c->sheet, rule, style);
	if (error != CSS_OK) {
		css__stylesheet_style_destroy(style);
		return error;
	}
	return CSS_OK;
}

css_error css__generic_parse(css_language *c, const css_token *property,
		const parserutils_vector *vector, int32_t *ctx, css_rule *rule)
{
	gmatch m;
	gk fin;
	const css_token *t;
	int32_t i;
	int idx, ok, n = 0, cap = 0;
	int anim = 0;

	if (!g_tables_init())
		return CSS_NOMEM;
	idx = g_lookup(property->idata);
	if (idx < 0)
		return CSS_INVALID;

	m.c = c;
	m.vector = vector;
	m.tok = NULL;
	m.vix = NULL;
	m.steps = 0;
	for (i = *ctx; (t = parserutils_vector_peek(vector, i)) != NULL; i++) {
		if (t->type == CSS_TOKEN_S || t->type == CSS_TOKEN_COMMENT)
			continue;
		if (n == cap) {
			int nc = cap ? cap * 2 : 16;
			const css_token **nt = realloc((void *) m.tok,
					nc * sizeof(css_token *));
			int32_t *nv;
			if (nt == NULL) {
				free((void *) m.tok);
				free(m.vix);
				return CSS_NOMEM;
			}
			m.tok = nt;
			nv = realloc(m.vix, nc * sizeof(int32_t));
			if (nv == NULL) {
				free((void *) m.tok);
				free(m.vix);
				return CSS_NOMEM;
			}
			m.vix = nv;
			cap = nc;
		}
		m.tok[n] = t;
		m.vix[n] = i;
		n++;
	}
	/* flex: libcss's own parser takes every valid all-number value;
	 * here the grammar would read a leading unitless 0 as the basis
	 * ("0 2 3"), which CSS Flexbox 7.2 forbids */
	if (n > 0 && lwc_string_length(property->idata) == 4 &&
			strncasecmp(lwc_string_data(property->idata),
				"flex", 4) == 0) {
		int j, all = 1;
		for (j = 0; j < n; j++)
			if (m.tok[j]->type != CSS_TOKEN_NUMBER)
				all = 0;
		if (all) {
			free((void *) m.tok);
			free(m.vix);
			return CSS_INVALID;
		}
	}
	/* As at the end of a style sheet, open blocks close themselves */
	{
		int depth = 0, j;
		for (j = 0; j < n; j++) {
			const css_token *u = m.tok[j];
			if (u->type == CSS_TOKEN_FUNCTION || is_char(u, '('))
				depth++;
			else if (is_char(u, ')') && depth > 0)
				depth--;
		}
		if (depth > 0 && !g_close_token())
			depth = 0;
		while (depth-- > 0) {
			if (n == cap) {
				int nc = cap * 2 + 1;
				const css_token **nt = realloc((void *) m.tok,
						nc * sizeof(css_token *));
				int32_t *nv;
				if (nt == NULL) {
					free((void *) m.tok);
					free(m.vix);
					return CSS_NOMEM;
				}
				m.tok = nt;
				nv = realloc(m.vix, nc * sizeof(int32_t));
				if (nv == NULL) {
					free((void *) m.tok);
					free(m.vix);
					return CSS_NOMEM;
				}
				m.vix = nv;
				cap = nc;
			}
			m.tok[n] = &close_paren;
			m.vix[n] = i;
			n++;
		}
	}
	m.ntok = n;
	/* "! important" at the end is no part of the value */
	if (n >= 2 && is_char(m.tok[n - 2], '!') &&
			m.tok[n - 1]->type == CSS_TOKEN_IDENT &&
			ieq(m.tok[n - 1]->idata, "important", 9))
		n -= 2;
	m.limit = n;

	if (n == 0) {
		ok = 0;
	} else if (n == 1 && css_wide(m.tok[0])) {
		ok = 1;
	} else if (css__cp_value_has_var(vector, *ctx) || g_substitutes(&m)) {
		/* As in a browser, anything goes until var() is resolved */
		ok = 1;
	} else {
		M = &m;
		fin.fn = k_end;
		fin.next = NULL;
		fin.n = NULL;
		fin.a = fin.b = 0;
		fin.mask = 0;
		ok = g_match(g_prop(idx), 0, &fin);
		M = NULL;
	}
	/* legacy-Windows port: we run no CSS animations, but note whether
	 * animation / animation-name names one, so that an element faded
	 * in from opacity 0 is not left invisible (select.c) */
	{
		const char *pn = lwc_string_data(property->idata);
		size_t pl = lwc_string_length(property->idata);

		if (ok && ((pl == 9 && strncasecmp(pn, "animation", 9) == 0) ||
				(pl == 14 && strncasecmp(pn,
					"animation-name", 14) == 0))) {
			anim = 1;
			if (n >= 1 && m.tok[0]->type == CSS_TOKEN_IDENT) {
				const char *v = lwc_string_data(
						m.tok[0]->idata);
				size_t vl = lwc_string_length(
						m.tok[0]->idata);

				if ((vl == 4 && strncasecmp(v, "none", 4) == 0) ||
						(vl == 7 && strncasecmp(v,
							"initial", 7) == 0) ||
						(vl == 5 && strncasecmp(v,
							"unset", 5) == 0))
					anim = 2;
			}
		}
	}
	free((void *) m.tok);
	free(m.vix);
	if (!ok)
		return CSS_INVALID;

	while (parserutils_vector_iterate(vector, ctx) != NULL)
		;
	return g_keep(c, property, rule, anim);
}

const char *css__generic_extra_name(uint32_t i)
{
	return i < N_GPROPS ? gprops[i].name : NULL;
}
