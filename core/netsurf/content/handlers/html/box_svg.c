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
 * Inline <svg> elements.
 *
 * The element's subtree is written back out as an SVG document and loaded
 * through a data: URL, so it is drawn by the SVG image handler like an
 * <img>.  On the way: currentColor becomes the element's colour, and
 * <use href="#id"> pointing outside the element (icon sprite sheets of
 * <symbol>s) is replaced by a copy of what it points at.  This is the idea
 * of Wisp's html_svg.c, but through the existing data: fetcher.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <dom/dom.h>

#include "utils/config.h"
#include "utils/errors.h"
#include "utils/log.h"
#include "utils/nsurl.h"
#include "utils/corestrings.h"
#include "utils/nsoption.h"
#include "netsurf/types.h"
#include "css/utils.h"

#include "html/box.h"
#include "html/private.h"
#include "html/object.h"
#include "html/box_special.h"

/** Deepest <use> nesting followed */
#define SVG_USE_DEPTH 8

struct svg_buf {
	char *data;
	size_t len, size;
	bool failed;
	char colour[8];		/**< currentColor, as #rrggbb */
	float font_px;		/**< the element's font size, for em */
	bool root_attrs;	/**< writing the root's attributes */
	dom_document *doc;
};

static void svg_put(struct svg_buf *b, const char *s, size_t n)
{
	if (b->failed)
		return;
	if (b->len + n + 1 > b->size) {
		size_t size = b->size ? b->size * 2 : 1024;
		char *d;

		while (size < b->len + n + 1)
			size *= 2;
		d = realloc(b->data, size);
		if (d == NULL) {
			b->failed = true;
			return;
		}
		b->data = d;
		b->size = size;
	}
	memcpy(b->data + b->len, s, n);
	b->len += n;
	b->data[b->len] = '\0';
}

static void svg_puts(struct svg_buf *b, const char *s)
{
	svg_put(b, s, strlen(s));
}

/* Text or an attribute value, escaped; currentColor replaced */
static void svg_put_escaped(struct svg_buf *b, const char *s, size_t n)
{
	size_t i, start = 0;

	for (i = 0; i < n; i++) {
		const char *rep = NULL;
		size_t skip = 1;

		switch (s[i]) {
		case '&': rep = "&amp;"; break;
		case '<': rep = "&lt;"; break;
		case '>': rep = "&gt;"; break;
		case '"': rep = "&quot;"; break;
		case 'c':
		case 'C':
			if (n - i >= 12 && strncasecmp(s + i,
					"currentcolor", 12) == 0) {
				rep = b->colour;
				skip = 12;
			}
			break;
		default:
			break;
		}
		if (rep != NULL) {
			svg_put(b, s + start, i - start);
			svg_puts(b, rep);
			start = i + skip;
			i += skip - 1;
		}
	}
	svg_put(b, s + start, n - start);
}

static void svg_put_dom_string(struct svg_buf *b, dom_string *s,
		bool escape)
{
	if (s == NULL)
		return;
	if (escape)
		svg_put_escaped(b, dom_string_data(s), dom_string_byte_length(s));
	else
		svg_put(b, dom_string_data(s), dom_string_byte_length(s));
}

/* An attribute's value as a C string, or NULL */
static char *svg_attr(dom_node *n, const char *name)
{
	dom_string *ds = NULL, *value = NULL;
	char *out = NULL;

	if (dom_string_create((const uint8_t *) name, strlen(name), &ds) !=
			DOM_NO_ERR)
		return NULL;
	if (dom_element_get_attribute(n, ds, &value) == DOM_NO_ERR &&
			value != NULL) {
		out = strndup(dom_string_data(value),
				dom_string_byte_length(value));
		dom_string_unref(value);
	}
	dom_string_unref(ds);
	return out;
}

static void svg_write_node(struct svg_buf *b, dom_node *n, int depth,
		bool root);

static const char *const svg_camel[] = {
	"linearGradient",
	"radialGradient",
	"clipPath",
	"textPath",
	"foreignObject",
	"gradientUnits",
	"gradientTransform",
	"preserveAspectRatio",
	"spreadMethod",
	"patternUnits",
	"patternContentUnits",
	"patternTransform",
	"viewBox",
	"markerWidth",
	"markerHeight",
	"markerUnits",
	"refX",
	"refY",
	"clipPathUnits",
	"maskUnits",
	"maskContentUnits",
	"pathLength",
	"startOffset",
	"textLength",
	"lengthAdjust",
	"baseFrequency",
	"stdDeviation",
	"fePosition",
	"feGaussianBlur",
	"feOffset",
	"feBlend",
	"feColorMatrix",
	"feFlood",
	"feMerge",
	"feMergeNode",
	"feComposite",
	"animateTransform",
	"attributeName",
	"repeatCount",
	"keyTimes",
	"keySplines",
	"calcMode",
	"numOctaves",
	"kernelMatrix",
	"tableValues",
	"primitiveUnits",
	"filterUnits",
	"xChannelSelector",
	"yChannelSelector",
	"zoomAndPan",
	NULL
};

/* SVG names are case sensitive, and hubbub may hand them over in lower
 * case: write the ones with capitals as SVG spells them */
static void svg_put_name(struct svg_buf *b, dom_string *name)
{
	const char *const *k;

	if (name == NULL)
		return;
	for (k = svg_camel; *k != NULL; k++) {
		if (strlen(*k) == dom_string_byte_length(name) &&
				strcasecmp(*k, dom_string_data(name)) == 0) {
			svg_puts(b, *k);
			return;
		}
	}
	/* libdom gives HTML documents' tag names in capitals */
	{
		const char *d = dom_string_data(name);
		size_t n = dom_string_byte_length(name), i;
		char ch;

		for (i = 0; i < n; i++) {
			ch = d[i];
			if (ch >= 'A' && ch <= 'Z')
				ch = (char) (ch - 'A' + 'a');
			svg_put(b, &ch, 1);
		}
	}
}

/* The value of href or xlink:href, however it is named, or NULL */
static char *svg_href(dom_node *n)
{
	dom_namednodemap *attrs = NULL;
	dom_ulong count = 0, i;
	char *out = NULL;

	if (dom_node_get_attributes(n, &attrs) != DOM_NO_ERR || attrs == NULL)
		return NULL;
	dom_namednodemap_get_length(attrs, &count);
	for (i = 0; i < count && out == NULL; i++) {
		dom_attr *a = NULL;
		dom_string *name = NULL, *value = NULL;

		if (dom_namednodemap_item(attrs, i, (void *) &a) != DOM_NO_ERR ||
				a == NULL)
			continue;
		dom_attr_get_name(a, &name);
		if (name != NULL) {
			size_t len = dom_string_byte_length(name);
			const char *d = dom_string_data(name);

			if (len >= 4 && strcasecmp(d + len - 4, "href") == 0 &&
					(len == 4 || d[len - 5] == ':') &&
					dom_attr_get_value(a, &value) ==
					DOM_NO_ERR && value != NULL) {
				out = strndup(dom_string_data(value),
						dom_string_byte_length(value));
				dom_string_unref(value);
			}
			dom_string_unref(name);
		}
		dom_node_unref(a);
	}
	dom_namednodemap_unref(attrs);
	return out;
}

static void svg_write_children(struct svg_buf *b, dom_node *n, int depth)
{
	dom_node *c = NULL, *next;

	if (dom_node_get_first_child(n, &c) != DOM_NO_ERR)
		return;
	while (c != NULL) {
		svg_write_node(b, c, depth, false);
		next = NULL;
		dom_node_get_next_sibling(c, &next);
		dom_node_unref(c);
		c = next;
	}
}

/* The root's width or height in em/ex/rem as pixels: an SVG document
 * has no font size of its own (BBC's 7em x 2em logo) */
static bool svg_write_em(struct svg_buf *b, dom_string *name,
		dom_string *value)
{
	const char *v = dom_string_data(value);
	char *end, num[32];
	double d;

	if (b->font_px <= 0 || (strcmp(dom_string_data(name), "width") != 0 &&
			strcmp(dom_string_data(name), "height") != 0))
		return false;
	d = strtod(v, &end);
	if (end == v)
		return false;
	if (strcasecmp(end, "em") == 0 || strcasecmp(end, "rem") == 0)
		d *= b->font_px;	/* rem: near enough */
	else if (strcasecmp(end, "ex") == 0)
		d *= b->font_px / 2;
	else
		return false;
	sprintf(num, "%.2f", d);
	svg_puts(b, " ");
	svg_put_name(b, name);
	svg_puts(b, "=\"");
	svg_puts(b, num);
	svg_puts(b, "\"");
	return true;
}

/* Write the attributes of an element, except the ones named in skip */
/** set by svg_write_attributes when the element had a fill attribute */
static bool svg_seen_fill = false;

static void svg_write_attributes(struct svg_buf *b, dom_node *n,
		const char *const *skip, bool *has_xmlns)
{
	dom_namednodemap *attrs = NULL;
	dom_ulong count = 0, i;

	if (dom_node_get_attributes(n, &attrs) != DOM_NO_ERR || attrs == NULL)
		return;
	dom_namednodemap_get_length(attrs, &count);

	for (i = 0; i < count; i++) {
		dom_attr *a = NULL;
		dom_string *name = NULL, *value = NULL;
		const char *const *k;
		bool skipped = false;

		if (dom_namednodemap_item(attrs, i, (void *) &a) != DOM_NO_ERR ||
				a == NULL)
			continue;
		dom_attr_get_name(a, &name);
		dom_attr_get_value(a, &value);
		if (name != NULL) {
			for (k = skip; k != NULL && *k != NULL; k++) {
				if (strcasecmp(dom_string_data(name), *k) == 0)
					skipped = true;
			}
			if (strcmp(dom_string_data(name), "xmlns") == 0 &&
					has_xmlns != NULL)
				*has_xmlns = true;
			if (strcmp(dom_string_data(name), "fill") == 0)
				svg_seen_fill = true;
		}
		if (name != NULL && !skipped && b->root_attrs &&
				value != NULL && svg_write_em(b, name, value))
			skipped = true;
		if (name != NULL && !skipped) {
			svg_puts(b, " ");
			svg_put_name(b, name);
			svg_puts(b, "=\"");
			svg_put_dom_string(b, value, true);
			svg_puts(b, "\"");
		}
		if (name != NULL) dom_string_unref(name);
		if (value != NULL) dom_string_unref(value);
		dom_node_unref(a);
	}
	dom_namednodemap_unref(attrs);
}

/* <use href="#id">: a copy of what it names, when that is in the page */
static bool svg_write_use(struct svg_buf *b, dom_node *n, int depth)
{
	char *href = svg_href(n);
	dom_string *id = NULL;
	dom_element *target = NULL;
	dom_string *tname = NULL;
	char *x, *y, *w, *h, *vb;
	bool done = false;

	if (href == NULL || href[0] != '#' || depth >= SVG_USE_DEPTH ||
			b->doc == NULL) {
		free(href);
		return false;
	}

	if (dom_string_create((const uint8_t *) href + 1, strlen(href + 1),
			&id) == DOM_NO_ERR &&
			dom_document_get_element_by_id(b->doc, id, &target) ==
			DOM_NO_ERR && target != NULL &&
			dom_node_get_node_name(target, &tname) == DOM_NO_ERR &&
			tname != NULL) {
		x = svg_attr(n, "x");
		y = svg_attr(n, "y");
		w = svg_attr(n, "width");
		h = svg_attr(n, "height");

		if (strcasecmp(dom_string_data(tname), "symbol") == 0) {
			/* A symbol is an svg of its own: keep its viewBox */
			vb = svg_attr((dom_node *) target, "viewBox");
			svg_puts(b, "<svg");
			if (x) { svg_puts(b, " x=\""); svg_puts(b, x); svg_puts(b, "\""); }
			if (y) { svg_puts(b, " y=\""); svg_puts(b, y); svg_puts(b, "\""); }
			svg_puts(b, " width=\"");
			svg_puts(b, w ? w : "100%");
			svg_puts(b, "\" height=\"");
			svg_puts(b, h ? h : "100%");
			svg_puts(b, "\"");
			if (vb) {
				svg_puts(b, " viewBox=\"");
				svg_put_escaped(b, vb, strlen(vb));
				svg_puts(b, "\"");
			}
			svg_puts(b, ">");
			svg_write_children(b, (dom_node *) target, depth + 1);
			svg_puts(b, "</svg>");
			free(vb);
		} else {
			svg_puts(b, "<g transform=\"translate(");
			svg_puts(b, x ? x : "0");
			svg_puts(b, ",");
			svg_puts(b, y ? y : "0");
			svg_puts(b, ")\">");
			svg_write_node(b, (dom_node *) target, depth + 1,
					false);
			svg_puts(b, "</g>");
		}
		free(x); free(y); free(w); free(h);
		done = true;
	}

	if (tname != NULL) dom_string_unref(tname);
	if (target != NULL) dom_node_unref(target);
	if (id != NULL) dom_string_unref(id);
	free(href);
	return done;
}

/* Whether any element below n carries its own fill or stroke */
static bool svg_has_own_paint(dom_node *n, int depth)
{
	dom_node *c = NULL, *next;
	bool found = false;

	if (depth > 32 || dom_node_get_first_child(n, &c) != DOM_NO_ERR)
		return false;
	while (c != NULL && !found) {
		dom_node_type type;

		if (dom_node_get_node_type(c, &type) == DOM_NO_ERR &&
				type == DOM_ELEMENT_NODE) {
			char *f = svg_attr(c, "fill");
			char *s = svg_attr(c, "stroke");

			found = (f != NULL || s != NULL ||
					svg_has_own_paint(c, depth + 1));
			free(f);
			free(s);
		}
		next = NULL;
		dom_node_get_next_sibling(c, &next);
		dom_node_unref(c);
		c = next;
	}
	if (c != NULL)
		dom_node_unref(c);
	return found;
}

static void svg_write_node(struct svg_buf *b, dom_node *n, int depth,
		bool root)
{
	static const char *const skip_fill[] = { "fill", NULL };
	bool css_fill = false;
	dom_node_type type;
	dom_string *name = NULL;
	bool has_xmlns = false;
	size_t mark;

	if (b->failed || dom_node_get_node_type(n, &type) != DOM_NO_ERR)
		return;

	if (type == DOM_TEXT_NODE || type == DOM_CDATA_SECTION_NODE) {
		dom_string *data = NULL;

		if (dom_characterdata_get_data(n, &data) == DOM_NO_ERR &&
				data != NULL) {
			svg_put_dom_string(b, data, true);
			dom_string_unref(data);
		}
		return;
	}
	if (type != DOM_ELEMENT_NODE ||
			dom_node_get_node_name(n, &name) != DOM_NO_ERR ||
			name == NULL)
		return;

	if (strcasecmp(dom_string_data(name), "use") == 0 &&
			svg_write_use(b, n, depth)) {
		dom_string_unref(name);
		return;
	}
	/* scripts never run in an image */
	if (strcasecmp(dom_string_data(name), "script") == 0) {
		dom_string_unref(name);
		return;
	}

	svg_puts(b, "<");
	svg_put_name(b, name);
	mark = b->len;
	if (root && b->colour[0] != '\0') {
		/* fill="none" on the root with nothing painted below it
		 * (no fill or stroke anywhere, nor a root stroke) can only
		 * be coloured by the page's CSS `fill` on the svg: CNN's
		 * logo drew as nothing. */
		char *f = svg_attr(n, "fill");
		char *s = svg_attr(n, "stroke");

		css_fill = f != NULL && strcasecmp(f, "none") == 0 &&
				s == NULL && !svg_has_own_paint(n, 0);
		free(f);
		free(s);
	}
	svg_seen_fill = false;
	b->root_attrs = root;
	svg_write_attributes(b, n, css_fill ? skip_fill : NULL, &has_xmlns);
	b->root_attrs = false;
	if (css_fill)
		svg_seen_fill = false;
	if (root && !has_xmlns) {
		svg_puts(b, " xmlns=\"http://www.w3.org/2000/svg\""
				" xmlns:xlink=\"http://www.w3.org/1999/xlink\"");
	}
	if (root && !svg_seen_fill && b->colour[0] != '\0') {
		/* CSS on SVG isn't applied here, and icons and logos are
		 * nearly always coloured by `fill: currentColor` in the
		 * page's CSS (BBC's white "NEWS" logo drew black). With no
		 * fill attribute on the root, take the text colour; shapes
		 * with their own fill keep it. */
		svg_puts(b, " fill=\"");
		svg_puts(b, b->colour);
		svg_puts(b, "\"");
	}
	(void) mark;
	svg_puts(b, ">");
	svg_write_children(b, n, depth);
	svg_puts(b, "</");
	svg_put_name(b, name);
	svg_puts(b, ">");
	dom_string_unref(name);
}

static char *svg_base64(const char *in, size_t len)
{
	static const char tab[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
		"0123456789+/";
	char *out = malloc(((len + 2) / 3) * 4 + 1);
	size_t i, o = 0;

	if (out == NULL)
		return NULL;
	for (i = 0; i + 2 < len; i += 3) {
		unsigned v = ((unsigned char) in[i] << 16) |
				((unsigned char) in[i + 1] << 8) |
				(unsigned char) in[i + 2];
		out[o++] = tab[(v >> 18) & 63];
		out[o++] = tab[(v >> 12) & 63];
		out[o++] = tab[(v >> 6) & 63];
		out[o++] = tab[v & 63];
	}
	if (i < len) {
		unsigned v = (unsigned char) in[i] << 16;

		if (i + 1 < len)
			v |= (unsigned char) in[i + 1] << 8;
		out[o++] = tab[(v >> 18) & 63];
		out[o++] = tab[(v >> 12) & 63];
		out[o++] = (i + 1 < len) ? tab[(v >> 6) & 63] : '=';
		out[o++] = '=';
	}
	out[o] = '\0';
	return out;
}

/* exported interface documented in html/box_special.h */
bool box_svg(dom_node *n, html_content *content, struct box *box,
		bool *convert_children)
{
	static const char prefix[] = "data:image/svg+xml;base64,";
	struct svg_buf b;
	css_color col = 0;
	char *b64, *urlstr;
	nsurl *url = NULL;
	bool ok = true;

	/* The children are the image, not boxes */
	*convert_children = false;

	if (box->style != NULL && ns_computed_display(box->style, false) ==
			CSS_DISPLAY_NONE)
		return true;
	if (nsoption_bool(foreground_images) == false)
		return true;

	memset(&b, 0, sizeof(b));
	if (box->style != NULL) {
		css_fixed fs = 0;
		css_unit fu = CSS_UNIT_PX;

		css_computed_color(box->style, &col);
		css_computed_font_size(box->style, &fs, &fu);
		if (fu == CSS_UNIT_PX)
			b.font_px = (float) FIXTOFLT(fs);
	}
	sprintf(b.colour, "#%02x%02x%02x", (unsigned) ((col >> 16) & 0xff),
			(unsigned) ((col >> 8) & 0xff),
			(unsigned) (col & 0xff));
	if (dom_node_get_owner_document(n, &b.doc) != DOM_NO_ERR)
		b.doc = NULL;

	svg_write_node(&b, n, 0, true);
	if (b.doc != NULL)
		dom_node_unref(b.doc);
	if (b.failed || b.data == NULL) {
		free(b.data);
		return !b.failed;
	}

	b64 = svg_base64(b.data, b.len);
	free(b.data);
	if (b64 == NULL)
		return false;
	urlstr = malloc(sizeof(prefix) + strlen(b64));
	if (urlstr == NULL) {
		free(b64);
		return false;
	}
	strcpy(urlstr, prefix);
	strcat(urlstr, b64);
	free(b64);

	if (nsurl_create(urlstr, &url) == NSERROR_OK) {
		box->flags |= IS_REPLACED;
		ok = html_fetch_object(content, url, box, CONTENT_IMAGE, false);
		nsurl_unref(url);
	}
	free(urlstr);
	return ok;
}
