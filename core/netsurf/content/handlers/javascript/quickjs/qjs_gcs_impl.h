/*
 * legacy-Windows port: the rest of getComputedStyle.
 *
 * Included at the end of longboard_qjs.c (not a unit of its own, like the
 * other *_impl.h files there; nmake does not track it: delete
 * macsurf_qjs.obj after changing it).
 *
 * __gcsNative gave about twenty properties.  Every computed property is
 * now there, under its CSS name and its camelCase name, from libcss's own
 * computed style dumper (libcss/test/dump_computed.h, which prints each
 * property as "name: value").  Colours become rgb()/rgba(), numbers lose
 * the dumper's trailing zeros.  The values __gcsNative already gave (used
 * widths and heights from the box, display...) are left as they were.
 *
 * And when a script has just changed the element (el.style.x = ...), the
 * box tree is not rebuilt until the script ends, so its style is stale:
 * then the element's style is selected afresh (its style attribute
 * included, the parent's box style to inherit from), which costs one
 * selection and no layout.
 */

#include "../../../../../libcss/test/dump_computed.h"

#define QJS_GCS_DUMP_SIZE 32768

/* "#aarrggbb" -> rgb()/rgba() as browsers serialise; else NULL */
static const char *qjs_gcs_colour(const char *v, char *out)
{
	unsigned long c;
	unsigned int a, r, g, b;
	char *end;

	if (v[0] != '#' || strlen(v) != 9)
		return NULL;
	c = strtoul(v + 1, &end, 16);
	if (*end != '\0')
		return NULL;
	a = (unsigned int) ((c >> 24) & 0xff);
	r = (unsigned int) ((c >> 16) & 0xff);
	g = (unsigned int) ((c >> 8) & 0xff);
	b = (unsigned int) (c & 0xff);
	if (a == 255)
		sprintf(out, "rgb(%u, %u, %u)", r, g, b);
	else if (a == 0)
		sprintf(out, "rgba(%u, %u, %u, 0)", r, g, b);
	else
		sprintf(out, "rgba(%u, %u, %u, %g)", r, g, b,
				(double) a / 255.0);
	return out;
}

/* the dumper writes 1.500 or 2.000px: drop the trailing zeros */
static void qjs_gcs_trim_numbers(char *s)
{
	char *r = s, *w = s;

	while (*r != '\0') {
		if (*r == '.' && r > s && r[-1] >= '0' && r[-1] <= '9' &&
				r[1] >= '0' && r[1] <= '9') {
			char *e = r + 1, *last = r;

			while (*e >= '0' && *e <= '9') {
				if (*e != '0')
					last = e;
				e++;
			}
			/* copy ".d..d" up to the last non-zero digit */
			if (last != r) {
				while (r <= last)
					*w++ = *r++;
			}
			r = e;
			continue;
		}
		*w++ = *r++;
	}
	*w = '\0';
}

/**
 * Put every computed property of s on out.
 *
 * \param override  replace values already there (a fresh selection is
 *                  newer than what the box tree said)
 */
/* A calc() libcss keeps for layout (the dumper prints "...calc()"), as
 * pixels against the containing block's width or height (aw, ah; the
 * lengths alone when that is unknown). False for other properties. */
static bool qjs_gcs_calc(const css_computed_style *s, css_unit_ctx *unit_ctx,
		const char *name, int aw, int ah, char *out, size_t outlen)
{
	static const struct {
		const char *name;
		uint8_t (*get)(const css_computed_style *, css_fixed *,
				css_unit *);
		bool vertical;
	} props[] = {
		{ "top", css_computed_top, true },
		{ "right", css_computed_right, false },
		{ "bottom", css_computed_bottom, true },
		{ "left", css_computed_left, false },
		{ "height", css_computed_height, true },
		{ "min-height", css_computed_min_height, true },
		{ "max-height", css_computed_max_height, true },
		{ "min-width", css_computed_min_width, false },
		{ "max-width", css_computed_max_width, false },
		{ "margin-top", css_computed_margin_top, false },
		{ "margin-right", css_computed_margin_right, false },
		{ "margin-bottom", css_computed_margin_bottom, false },
		{ "margin-left", css_computed_margin_left, false },
		{ "padding-top", css_computed_padding_top, false },
		{ "padding-right", css_computed_padding_right, false },
		{ "padding-bottom", css_computed_padding_bottom, false },
		{ "padding-left", css_computed_padding_left, false },
		{ "flex-basis", css_computed_flex_basis, false }
	};
	size_t i;

	for (i = 0; i < sizeof(props) / sizeof(props[0]); i++) {
		css_fixed len = 0;
		css_unit unit = CSS_UNIT_PX;
		int px = 0, avail;

		if (strcmp(name, props[i].name) != 0)
			continue;
		(void) props[i].get(s, &len, &unit);
		if (unit != CSS_UNIT_CALC)
			return false;
		avail = props[i].vertical ? ah : aw;
		if (css_computed_calc_px(s, unit_ctx, avail < 0 ? 0 : avail,
				len, &px) != CSS_OK)
			return false;
		/* (a basis or padding is never negative: calc(10px - 0.5em)) */
		if (px < 0 && name[0] != 'm' && name[0] != 't' &&
				name[0] != 'r' && name[0] != 'b' && name[0] != 'l')
			px = 0;
		snprintf(out, outlen, "%dpx", px);
		out[outlen - 1] = '\0';
		return true;
	}
	return false;
}

/* a single relative or absolute length ("2em", "1.5rem", "3pt") as px,
 * which is what getComputedStyle gives (port): the dumper prints lengths
 * in their own units; px and anything else are left alone */
static void qjs_gcs_len_px(const css_computed_style *s,
		css_unit_ctx *unit_ctx, char *val, size_t outlen)
{
	static const struct { const char *u; css_unit unit; } units[] = {
		{ "em", CSS_UNIT_EM }, { "ex", CSS_UNIT_EX },
		{ "ch", CSS_UNIT_CH }, { "rem", CSS_UNIT_REM },
		{ "lh", CSS_UNIT_LH }, { "vh", CSS_UNIT_VH },
		{ "vw", CSS_UNIT_VW }, { "vi", CSS_UNIT_VI },
		{ "vb", CSS_UNIT_VB }, { "vmin", CSS_UNIT_VMIN },
		{ "vmax", CSS_UNIT_VMAX }, { "in", CSS_UNIT_IN },
		{ "cm", CSS_UNIT_CM }, { "mm", CSS_UNIT_MM },
		{ "q", CSS_UNIT_Q }, { "pt", CSS_UNIT_PT },
		{ "pc", CSS_UNIT_PC }
	};
	char *end;
	double d;
	size_t i;
	css_fixed px;

	d = strtod(val, &end);
	if (end == val || *end == '\0')
		return;
	for (i = 0; i < sizeof(units) / sizeof(units[0]); i++) {
		if (strcmp(end, units[i].u) != 0)
			continue;
		/* less libcss's rounding nudge (what a zero length gives) */
		px = css_unit_len2device_px(s, unit_ctx, FLTTOFIX(d),
				units[i].unit) -
			css_unit_len2device_px(s, unit_ctx, 0, units[i].unit);
		snprintf(val, outlen, "%.3fpx", FIXTOFLT(px));
		val[outlen - 1] = '\0';
		qjs_gcs_trim_numbers(val);
		return;
	}
}

static void qjs_gcs_dump_all(JSContext *ctx, JSValue out,
		const css_computed_style *s, bool override,
		css_unit_ctx *unit_ctx, int aw, int ah)
{
	static char *buf = NULL;
	static const css_computed_style *last = NULL;
	char *line, *next;
	size_t len;

	if (s == NULL)
		return;
	if (buf == NULL) {
		buf = malloc(QJS_GCS_DUMP_SIZE);
		if (buf == NULL)
			return;
		last = NULL;
	}
	/* computed styles are shared: the same one twice in a row (a loop
	 * over an element's properties) is dumped once */
	if (s != last) {
		len = QJS_GCS_DUMP_SIZE - 1;
		buf[0] = '\0';
		dump_computed_style(s, buf, &len, unit_ctx);
		buf[QJS_GCS_DUMP_SIZE - 1 - len] = '\0';
		last = s;
	}

	for (line = buf; line != NULL && *line != '\0'; line = next) {
		char name[64], camel[64], val[256], col[48];
		const char *v, *colon;
		size_t nl, vl, i, j;
		JSAtom atom;
		int has;

		next = strchr(line, '\n');
		if (next != NULL)
			next++;
		colon = strstr(line, ": ");
		if (colon == NULL || (next != NULL && colon > next))
			continue;
		nl = (size_t) (colon - line);
		if (nl == 0 || nl >= sizeof(name))
			continue;
		memcpy(name, line, nl);
		name[nl] = '\0';
		v = colon + 2;
		vl = (next != NULL) ? (size_t) (next - 1 - v) : strlen(v);
		if (vl >= sizeof(val))
			vl = sizeof(val) - 1;
		memcpy(val, v, vl);
		val[vl] = '\0';
		if (strcmp(val, "inherit") == 0)
			continue;
		if (vl >= 6 && strcmp(val + vl - 6, "calc()") == 0 &&
				!qjs_gcs_calc(s, unit_ctx, name, aw, ah, val,
						sizeof(val)))
			continue;	/* nothing better than "calc()" */
		qjs_gcs_trim_numbers(val);
		qjs_gcs_len_px(s, unit_ctx, val, sizeof(val));
		v = qjs_gcs_colour(val, col);
		if (v == NULL)
			v = val;

		/* camelCase: text-align -> textAlign */
		for (i = 0, j = 0; name[i] != '\0' && j < sizeof(camel) - 1;
				i++) {
			if (name[i] == '-' && name[i + 1] != '\0' && j > 0) {
				i++;
				camel[j++] = (char) toupper(
						(unsigned char) name[i]);
			} else {
				camel[j++] = name[i];
			}
		}
		camel[j] = '\0';

		atom = JS_NewAtom(ctx, camel);
		has = JS_HasProperty(ctx, out, atom);
		JS_FreeAtom(ctx, atom);
		if (override || has <= 0) {
			JS_SetPropertyStr(ctx, out, camel, JS_NewString(ctx, v));
			if (strcmp(camel, name) != 0)
				JS_SetPropertyStr(ctx, out, name,
						JS_NewString(ctx, v));
		}
	}
}

/**
 * The element's style selected now, for an element changed since the box
 * tree was built (or without a box).  NULL if it can't be had.
 */
static css_select_results *qjs_gcs_fresh(html_content *c, dom_node *n)
{
	nscss_select_ctx sctx;
	css_select_results *res;
	css_stylesheet *inline_style = NULL;
	dom_string *st = NULL;
	dom_node *p = NULL, *q;
	struct box *pb = NULL;
	css_select_ctx *temp_ctx = NULL;

	/* the selection context is made when parsing ends: a script that
	 * runs before then gets a temporary one */
	if (c->select_ctx == NULL &&
			html_css_new_selection_context(c, &temp_ctx) != NSERROR_OK)
		return NULL;

	/* the nearest ancestor with a box gives the inherited values */
	if (dom_node_get_parent_node(n, &p) == DOM_NO_ERR) {
		while (p != NULL) {
			dom_node_type t;

			if (dom_node_get_node_type(p, &t) != DOM_NO_ERR ||
					t != DOM_ELEMENT_NODE)
				break;
			pb = box_for_node(p);
			if (pb != NULL && pb->style != NULL &&
					macsurf_ptr_is_heap((const void *) pb))
				break;
			pb = NULL;
			q = NULL;
			if (dom_node_get_parent_node(p, &q) != DOM_NO_ERR)
				q = NULL;
			dom_node_unref(p);
			p = q;
		}
		if (p != NULL)
			dom_node_unref(p);
	}

	if (dom_element_get_attribute(n, corestring_dom_style, &st) ==
			DOM_NO_ERR && st != NULL) {
		inline_style = nscss_create_inline_style(
				(const uint8_t *) dom_string_data(st),
				dom_string_byte_length(st), c->encoding,
				nsurl_access(c->base_url),
				c->quirks != DOM_DOCUMENT_QUIRKS_MODE_NONE);
		dom_string_unref(st);
	}

	memset(&sctx, 0, sizeof(sctx));
	sctx.ctx = (temp_ctx != NULL) ? temp_ctx : c->select_ctx;
	sctx.quirks = (c->quirks == DOM_DOCUMENT_QUIRKS_MODE_FULL);
	sctx.base_url = c->base_url;
	sctx.universal = c->universal;
	sctx.dyn = &c->dyn;
	sctx.root_style = (c->layout != NULL) ? c->layout->style : NULL;
	sctx.parent_style = (pb != NULL) ? pb->style : NULL;

	res = nscss_get_style(&sctx, n, &c->media, &c->unit_len_ctx,
			inline_style);
	if (inline_style != NULL)
		css_stylesheet_destroy(inline_style);
	if (temp_ctx != NULL)
		css_select_ctx_destroy(temp_ctx);
	return res;
}
