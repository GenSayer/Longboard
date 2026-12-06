/*
 * Copyright 2005 James Bursa <bursa@users.sourceforge.net>
 * Copyright 2003 Phil Mellor <monkeyson@users.sourceforge.net>
 * Copyright 2005 John M Bell <jmb202@ecs.soton.ac.uk>
 * Copyright 2006 Richard Wilson <info@tinct.net>
 * Copyright 2008 Michael Drake <tlsa@netsurf-browser.org>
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
 * Implementation of conversion from DOM tree to box tree.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <dom/dom.h>
#include <utf8proc.h>

#include "utils/errors.h"
#include "utils/nsoption.h"
#include "utils/corestrings.h"
#include "utils/talloc.h"
#include "utils/string.h"
#include "utils/ascii.h"
#include "utils/nsurl.h"
#include "utils/utils.h"
#include "netsurf/misc.h"
#include "css/select.h"
#include "desktop/gui_internal.h"

#include "html/private.h"
#include "html/csp.h"
#include "html/object.h"
#include "html/box.h"
#include "html/box_manipulate.h"
#include "html/box_inspect.h"
#include "html/box_construct.h"
#include "html/box_special.h"
#include "html/box_normalise.h"
#include "html/form_internal.h"

/**
 * Context for box tree construction
 */
/**
 * legacy-Windows port: CSS counters (CSS 2.1 12.4, CSS Lists 3).  An
 * instance made by counter-reset on an element is in scope for the
 * element, its descendants and its following siblings, so it is owned by
 * the element's parent (for ::before and ::after, by the element) and
 * dropped when that node's box is finished.  Names are interned, and
 * live as long as the styles that name them.
 */
struct box_counter {
	lwc_string *name;
	int value;
	dom_node *scope;
};

struct box_counters {
	struct box_counter *c;
	int n, alloc;
};

struct box_construct_ctx {
	html_content *content;		/**< Content we're constructing for */

	dom_node *n;			/**< Current node to process */

	struct box *root_box;		/**< Root box in the tree */

	box_construct_complete_cb cb;	/**< Callback to invoke on completion */

	int *bctx;			/**< talloc context */

	bool unbounded;			/**< convert all in one go */

	struct box_counters counters;	/**< CSS counters in scope */
};

/**
 * Transient properties for construction of current node
 */
struct box_construct_props {
	/** Style from which to inherit, or NULL if none */
	const css_computed_style *parent_style;
	/** Current link target, or NULL if none */
	struct nsurl *href;
	/** Current frame target, or NULL if none */
	const char *target;
	/** Current title attribute, or NULL if none */
	const char *title;
	/** Identity of the current block-level container */
	struct box *containing_block;
	/** Current container for inlines, or NULL if none
	 * \note If non-NULL, will be the last child of containing_block */
	struct box *inline_container;
	/** Whether the current node is the root of the DOM tree */
	bool node_is_root;
};

static const content_type image_types = CONTENT_IMAGE;

/* mapping from CSS display to box type
 * this table must be in sync with libcss' css_display enum */
static const box_type box_map[] = {
	BOX_BLOCK,           /* CSS_DISPLAY_INHERIT */
	BOX_INLINE,          /* CSS_DISPLAY_INLINE */
	BOX_BLOCK,           /* CSS_DISPLAY_BLOCK */
	BOX_BLOCK,           /* CSS_DISPLAY_LIST_ITEM */
	BOX_INLINE,          /* CSS_DISPLAY_RUN_IN */
	BOX_INLINE_BLOCK,    /* CSS_DISPLAY_INLINE_BLOCK */
	BOX_TABLE,           /* CSS_DISPLAY_TABLE */
	BOX_TABLE,           /* CSS_DISPLAY_INLINE_TABLE */
	BOX_TABLE_ROW_GROUP, /* CSS_DISPLAY_TABLE_ROW_GROUP */
	BOX_TABLE_ROW_GROUP, /* CSS_DISPLAY_TABLE_HEADER_GROUP */
	BOX_TABLE_ROW_GROUP, /* CSS_DISPLAY_TABLE_FOOTER_GROUP */
	BOX_TABLE_ROW,       /* CSS_DISPLAY_TABLE_ROW */
	BOX_NONE,            /* CSS_DISPLAY_TABLE_COLUMN_GROUP */
	BOX_NONE,            /* CSS_DISPLAY_TABLE_COLUMN */
	BOX_TABLE_CELL,      /* CSS_DISPLAY_TABLE_CELL */
	BOX_INLINE,          /* CSS_DISPLAY_TABLE_CAPTION */
	BOX_NONE,            /* CSS_DISPLAY_NONE */
	BOX_FLEX,            /* CSS_DISPLAY_FLEX */
	BOX_INLINE_FLEX,     /* CSS_DISPLAY_INLINE_FLEX */
	BOX_GRID,            /* CSS_DISPLAY_GRID */
	BOX_INLINE_GRID,     /* CSS_DISPLAY_INLINE_GRID */
	BOX_NONE,            /* CSS_DISPLAY_CONTENTS: no box, children kept */
};


/* ---- shadow DOM (legacy-Windows port, JS phase batch 3) ----
 *
 * html5_dom.js's attachShadow makes a document fragment for the shadow
 * root and registers it here (box_shadow_attach, through the
 * __nsAttachShadow native). Box construction then walks the flat tree:
 * a shadow host's children are its shadow root's children, a <slot>'s
 * are the host's light nodes assigned to it (or its own children when
 * none are), and a light node's parent is its slot. Light nodes no slot
 * takes are not drawn. Slot assignment is by name, first slot in tree
 * order, computed when asked (no stored assignment). */
static bool g_shadow_used = false;
static dom_string *shadow_key_root = NULL, *shadow_key_host = NULL;
static dom_string *shadow_str_slot = NULL, *shadow_str_name = NULL;

static bool shadow_strings(void)
{
	if (shadow_key_root == NULL) {
		dom_string_create((const uint8_t *) "__ns_shadow_root", 16,
				&shadow_key_root);
		dom_string_create((const uint8_t *) "__ns_shadow_host", 16,
				&shadow_key_host);
		dom_string_create((const uint8_t *) "slot", 4, &shadow_str_slot);
		dom_string_create((const uint8_t *) "name", 4, &shadow_str_name);
	}
	return shadow_key_root != NULL && shadow_key_host != NULL &&
		shadow_str_slot != NULL && shadow_str_name != NULL;
}

static void shadow_root_ud(dom_node_operation op, dom_string *key,
		void *data, struct dom_node *src, struct dom_node *dst)
{
	void *old = NULL;

	(void) key; (void) src; (void) dst;
	if (op == DOM_NODE_DELETED && data != NULL) {
		dom_node_set_user_data((dom_node *) data, shadow_key_host,
				NULL, NULL, &old);
		dom_node_unref((dom_node *) data);
	}
}

/* exported interface documented in html/box_construct.h */
void box_shadow_attach(dom_node *host, dom_node *root)
{
	void *old = NULL;

	if (host == NULL || root == NULL || !shadow_strings())
		return;
	if (box_shadow_root(host) != NULL)
		return;
	g_shadow_used = true;
	dom_node_ref(root);
	dom_node_set_user_data(host, shadow_key_root, root, shadow_root_ud,
			&old);
	dom_node_set_user_data(root, shadow_key_host, host, NULL, &old);
}

/* exported interface documented in html/box_construct.h */
dom_node *box_shadow_root(dom_node *host)
{
	void *d = NULL;

	if (!g_shadow_used || host == NULL || shadow_key_root == NULL)
		return NULL;
	if (dom_node_get_user_data(host, shadow_key_root, &d) != DOM_NO_ERR)
		return NULL;
	return (dom_node *) d;
}

/* exported interface documented in html/box_construct.h */
dom_node *box_shadow_host(dom_node *root)
{
	void *d = NULL;

	if (!g_shadow_used || root == NULL || shadow_key_host == NULL)
		return NULL;
	if (dom_node_get_user_data(root, shadow_key_host, &d) != DOM_NO_ERR)
		return NULL;
	return (dom_node *) d;
}

static bool shadow_is_slot(dom_node *n)
{
	dom_string *name = NULL;
	dom_node_type t;
	bool r;

	if (dom_node_get_node_type(n, &t) != DOM_NO_ERR ||
			t != DOM_ELEMENT_NODE)
		return false;
	if (dom_node_get_node_name(n, &name) != DOM_NO_ERR || name == NULL)
		return false;
	r = dom_string_caseless_isequal(name, shadow_str_slot);
	dom_string_unref(name);
	return r;
}

/* attribute value, NULL when absent or empty */
static dom_string *shadow_attr(dom_node *n, dom_string *attr)
{
	dom_string *v = NULL;

	if (dom_element_get_attribute(n, attr, &v) != DOM_NO_ERR)
		return NULL;
	if (v != NULL && dom_string_length(v) == 0) {
		dom_string_unref(v);
		v = NULL;
	}
	return v;
}

static bool shadow_name_eq(dom_string *a, dom_string *b)
{
	if (a == NULL || b == NULL)
		return a == b;
	return dom_string_isequal(a, b);
}

/* the name of the slot a light node goes to: an element's slot
 * attribute, "" (NULL) for text and unnamed elements; false if the node
 * can't be slotted (comments and the like) */
static bool shadow_light_name(dom_node *n, dom_string **name)
{
	dom_node_type t;

	*name = NULL;
	if (dom_node_get_node_type(n, &t) != DOM_NO_ERR)
		return false;
	if (t == DOM_TEXT_NODE)
		return true;
	if (t != DOM_ELEMENT_NODE)
		return false;
	*name = shadow_attr(n, shadow_str_slot);
	return true;
}

/* the first slot named name in the tree under n (ref'd), or NULL */
static dom_node *shadow_find_slot(dom_node *n, dom_string *name, int depth)
{
	dom_node *c = NULL, *next, *r;
	dom_node_type t;

	if (depth > 96 || dom_node_get_first_child(n, &c) != DOM_NO_ERR)
		return NULL;
	while (c != NULL) {
		if (dom_node_get_node_type(c, &t) == DOM_NO_ERR &&
				t == DOM_ELEMENT_NODE) {
			if (shadow_is_slot(c)) {
				dom_string *sn = shadow_attr(c, shadow_str_name);
				bool eq = shadow_name_eq(sn, name);
				if (sn != NULL)
					dom_string_unref(sn);
				if (eq)
					return c;
			}
			r = shadow_find_slot(c, name, depth + 1);
			if (r != NULL) {
				dom_node_unref(c);
				return r;
			}
		}
		next = NULL;
		if (dom_node_get_next_sibling(c, &next) != DOM_NO_ERR)
			next = NULL;
		dom_node_unref(c);
		c = next;
	}
	return NULL;
}

/* the slot a light child n of host takes (ref'd), or NULL */
static dom_node *shadow_slot_for(dom_node *host, dom_node *n)
{
	dom_node *root = box_shadow_root(host), *s;
	dom_string *name;

	if (root == NULL || !shadow_light_name(n, &name))
		return NULL;
	s = shadow_find_slot(root, name, 0);
	if (name != NULL)
		dom_string_unref(name);
	return s;
}

/* the host of the shadow tree a node is in (not ref'd), or NULL */
static dom_node *shadow_tree_host(dom_node *n)
{
	dom_node *p = NULL, *cur = n, *h = NULL;
	dom_node_type t;
	int depth = 0;

	dom_node_ref(cur);
	while (depth++ < 256) {
		if (dom_node_get_parent_node(cur, &p) != DOM_NO_ERR || p == NULL)
			break;
		dom_node_unref(cur);
		cur = p;
		if (dom_node_get_node_type(cur, &t) == DOM_NO_ERR &&
				t == DOM_DOCUMENT_FRAGMENT_NODE) {
			h = box_shadow_host(cur);
			break;
		}
	}
	dom_node_unref(cur);
	return h;
}

/* the next light child of host after (or from, if first) c that goes to
 * slot (ref'd), or NULL */
static dom_node *shadow_next_assigned(dom_node *host, dom_node *slot,
		dom_node *c, bool first)
{
	dom_node *n = NULL, *next, *s;

	if (first) {
		if (dom_node_get_first_child(host, &n) != DOM_NO_ERR)
			return NULL;
	} else if (dom_node_get_next_sibling(c, &n) != DOM_NO_ERR) {
		return NULL;
	}
	while (n != NULL) {
		s = shadow_slot_for(host, n);
		if (s != NULL) {
			dom_node_unref(s);
			if (s == slot)
				return n;
		}
		next = NULL;
		if (dom_node_get_next_sibling(n, &next) != DOM_NO_ERR)
			next = NULL;
		dom_node_unref(n);
		n = next;
	}
	return NULL;
}

/* flat tree first child (ref'd in *out) */
static dom_exception box_flat_first_child(dom_node *n, dom_node **out)
{
	if (g_shadow_used) {
		dom_node *root = box_shadow_root(n), *host;

		if (root != NULL)
			return dom_node_get_first_child(root, out);
		if (shadow_is_slot(n) && (host = shadow_tree_host(n)) != NULL) {
			dom_node *a = shadow_next_assigned(host, n, NULL, true);
			if (a != NULL) {
				*out = a;
				return DOM_NO_ERR;
			}
		}
	}
	return dom_node_get_first_child(n, out);
}

/* flat tree next sibling (ref'd in *out) */
static dom_exception box_flat_next_sibling(dom_node *n, dom_node **out)
{
	if (g_shadow_used) {
		dom_node *p = NULL;

		if (dom_node_get_parent_node(n, &p) == DOM_NO_ERR && p != NULL) {
			if (box_shadow_root(p) != NULL) {
				/* a light child: the next one its slot takes */
				dom_node *s = shadow_slot_for(p, n);
				*out = NULL;
				if (s != NULL) {
					*out = shadow_next_assigned(p, s, n, false);
					dom_node_unref(s);
				}
				dom_node_unref(p);
				return DOM_NO_ERR;
			}
			dom_node_unref(p);
		}
	}
	return dom_node_get_next_sibling(n, out);
}

/* exported interface documented in html/box_construct.h */
dom_exception box_flat_parent(dom_node *n, dom_node **out)
{
	dom_node *p = NULL;
	dom_exception err;
	dom_node_type t;

	err = dom_node_get_parent_node(n, &p);
	if (err != DOM_NO_ERR || p == NULL || !g_shadow_used) {
		*out = p;
		return err;
	}
	if (dom_node_get_node_type(p, &t) == DOM_NO_ERR) {
		if (t == DOM_DOCUMENT_FRAGMENT_NODE) {
			dom_node *h = box_shadow_host(p);
			if (h != NULL) {
				dom_node_unref(p);
				*out = dom_node_ref(h);
				return DOM_NO_ERR;
			}
		} else if (t == DOM_ELEMENT_NODE && box_shadow_root(p) != NULL) {
			*out = shadow_slot_for(p, n);
			dom_node_unref(p);
			return DOM_NO_ERR;
		}
	}
	*out = p;
	return DOM_NO_ERR;
}

/**
 * determine if a box is the root node
 *
 * \param n node to check
 * \return true if node is root else false.
 */
static inline bool box_is_root(dom_node *n)
{
	dom_node *parent;
	dom_node_type type;
	dom_exception err;

	err = box_flat_parent(n, &parent);
	if (err != DOM_NO_ERR)
		return false;

	if (parent != NULL) {
		err = dom_node_get_node_type(parent, &type);

		dom_node_unref(parent);

		if (err != DOM_NO_ERR)
			return false;

		if (type != DOM_DOCUMENT_NODE)
			return false;
	}

	return true;
}

/**
 * Extract transient construction properties
 *
 * \param n      Current DOM node to convert
 * \param props  Property object to populate
 */
static void
box_extract_properties(dom_node *n, struct box_construct_props *props)
{
	memset(props, 0, sizeof(*props));

	props->node_is_root = box_is_root(n);

	/* Extract properties from containing DOM node */
	if (props->node_is_root == false) {
		dom_node *current_node = n;
		dom_node *parent_node = NULL;
		struct box *parent_box;
		dom_exception err;

		/* Find ancestor node containing parent box */
		while (true) {
			err = box_flat_parent(current_node,
					&parent_node);
			if (err != DOM_NO_ERR || parent_node == NULL)
				break;

			parent_box = box_for_node(parent_node);

			if (parent_box != NULL) {
				props->parent_style = parent_box->style;
				props->href = parent_box->href;
				props->target = parent_box->target;
				props->title = parent_box->title;

				dom_node_unref(parent_node);
				break;
			} else {
				if (current_node != n)
					dom_node_unref(current_node);
				current_node = parent_node;
				parent_node = NULL;
			}
		}

		/* Find containing block (may be parent) */
		while (true) {
			struct box *b;

			err = box_flat_parent(current_node,
					&parent_node);
			if (err != DOM_NO_ERR || parent_node == NULL) {
				if (current_node != n)
					dom_node_unref(current_node);
				break;
			}

			if (current_node != n)
				dom_node_unref(current_node);

			b = box_for_node(parent_node);

			/* Children of nodes that created an inline box
			 * will generate boxes which are attached as
			 * _siblings_ of the box generated for their
			 * parent node. Note, however, that we'll still
			 * use the parent node's styling as the parent
			 * style, above. */
			if (b != NULL && b->type != BOX_INLINE &&
					b->type != BOX_BR) {
				props->containing_block = b;

				dom_node_unref(parent_node);
				break;
			} else {
				current_node = parent_node;
				parent_node = NULL;
			}
		}
	}

	/* Compute current inline container, if any */
	if (props->containing_block != NULL &&
			props->containing_block->last != NULL &&
			props->containing_block->last->type ==
				BOX_INLINE_CONTAINER)
		props->inline_container = props->containing_block->last;
}


/**
 * Get the style for an element.
 *
 * \param  c               content of type CONTENT_HTML that is being processed
 * \param  parent_style    style at this point in xml tree, or NULL for root
 * \param  root_style      root node's style, or NULL for root
 * \param  n               node in xml tree
 * \return  the new style, or NULL on memory exhaustion
 */
static css_select_results *
box_get_style(html_content *c,
	      const css_computed_style *parent_style,
	      const css_computed_style *root_style,
	      dom_node *n)
{
	dom_string *s = NULL;
	css_stylesheet *inline_style = NULL;
	css_select_results *styles;
	nscss_select_ctx ctx;

	/* Firstly, construct inline stylesheet, if any */
	if (nsoption_bool(author_level_css)) {
		dom_exception err;
		err = dom_element_get_attribute(n, corestring_dom_style, &s);
		if (err != DOM_NO_ERR) {
			return NULL;
		}
	}

	if (s != NULL && c->csp != NULL && !csp_allows_inline(c->csp,
			CSP_STYLE_SRC_ATTR, NULL, dom_string_data(s),
			dom_string_byte_length(s))) {
		/* CSP: style attributes need 'unsafe-inline' */
		dom_string_unref(s);
		s = NULL;
	}

	if (s != NULL) {
		inline_style = nscss_create_inline_style(
				(const uint8_t *) dom_string_data(s),
				dom_string_byte_length(s),
				c->encoding,
				nsurl_access(c->base_url),
				c->quirks != DOM_DOCUMENT_QUIRKS_MODE_NONE);

		dom_string_unref(s);

		if (inline_style == NULL)
			return NULL;
	}

	/* Populate selection context */
	ctx.ctx = c->select_ctx;
	ctx.quirks = (c->quirks == DOM_DOCUMENT_QUIRKS_MODE_FULL);
	ctx.base_url = c->base_url;
	ctx.universal = c->universal;
	ctx.dyn = &c->dyn;
	ctx.root_style = root_style;
	ctx.parent_style = parent_style;

	/* Select style for element */
	styles = nscss_get_style(&ctx, n, &c->media, &c->unit_len_ctx,
			inline_style);

	/* No longer need inline style */
	if (inline_style != NULL)
		css_stylesheet_destroy(inline_style);

	return styles;
}


/**
 * The image to fetch as a box's background: its background-image, or,
 * with none, its mask-image. Icon systems (Wikipedia's) paint
 * background-color: currentColor and cut the shape out with a mask; with
 * no masks here that drew solid squares. The mask's image is fetched in
 * the background's place and redraw draws it instead of the colour.
 */
static lwc_string *box_background_url(const css_computed_style *style)
{
	lwc_string *uri = NULL;

	if (css_computed_background_image(style, &uri) ==
			CSS_BACKGROUND_IMAGE_IMAGE && uri != NULL)
		return uri;
	uri = NULL;
	if (css_computed_mask_image(style, &uri) == CSS_MASK_IMAGE_IMAGE &&
			uri != NULL)
		return uri;
	return NULL;
}


/**
 * Construct the box required for a generated element.
 *
 * \param n        XML node of type XML_ELEMENT_NODE
 * \param content  Content of type CONTENT_HTML that is being processed
 * \param box      Box which may have generated content
 * \param style    Complete computed style for pseudo element, or NULL
 *
 * \todo This is currently incomplete. It just does enough to support
 * the clearfix hack. (http://www.positioniseverything.net/easyclearing.html )
 */

/** The counters of the conversion being run (set per chunk) */
static struct box_counters *box_counters_cur = NULL;

static int box_counter_find(const struct box_counters *bc, lwc_string *name)
{
	int i;

	for (i = bc->n - 1; i >= 0; i--)
		if (bc->c[i].name == name)
			return i;
	return -1;
}

static void box_counter_new(struct box_counters *bc, lwc_string *name,
		int value, dom_node *scope)
{
	int i = box_counter_find(bc, name);

	/* a sibling's instance is replaced, not nested (CSS Lists 3) */
	if (i >= 0 && bc->c[i].scope == scope) {
		bc->c[i].value = value;
		return;
	}
	if (bc->n == bc->alloc) {
		int na = bc->alloc ? bc->alloc * 2 : 16;
		struct box_counter *nc = realloc(bc->c, na * sizeof(*nc));
		if (nc == NULL)
			return;
		bc->c = nc;
		bc->alloc = na;
	}
	bc->c[bc->n].name = name;
	bc->c[bc->n].value = value;
	bc->c[bc->n].scope = scope;
	bc->n++;
}

/**
 * Apply a style's counter-reset, then counter-increment.
 *
 * \param style  element or pseudo-element style
 * \param scope  node owning the instances it makes: the element's parent,
 *               or the element itself for its pseudo-elements
 */
static void box_counters_apply(const css_computed_style *style,
		dom_node *scope)
{
	struct box_counters *bc = box_counters_cur;
	const css_computed_counter *cnt = NULL;
	int i;

	if (bc == NULL || style == NULL)
		return;
	if (css_computed_counter_reset(style, &cnt) ==
			CSS_COUNTER_RESET_NAMED && cnt != NULL) {
		for (; cnt->name != NULL; cnt++)
			box_counter_new(bc, cnt->name,
					FIXTOINT(cnt->value), scope);
	}
	cnt = NULL;
	if (css_computed_counter_increment(style, &cnt) ==
			CSS_COUNTER_INCREMENT_NAMED && cnt != NULL) {
		for (; cnt->name != NULL; cnt++) {
			i = box_counter_find(bc, cnt->name);
			if (i < 0) {
				/* none in scope: as if reset here */
				box_counter_new(bc, cnt->name, 0, scope);
				i = box_counter_find(bc, cnt->name);
				if (i < 0)
					continue;
			}
			bc->c[i].value += FIXTOINT(cnt->value);
		}
	}
}

/** Drop the instances owned by a node whose box is finished */
static void box_counters_pop(dom_node *scope)
{
	struct box_counters *bc = box_counters_cur;

	if (bc == NULL)
		return;
	while (bc->n > 0 && bc->c[bc->n - 1].scope == scope)
		bc->n--;
}

static void box_construct_ctx_free(struct box_construct_ctx *ctx)
{
	if (box_counters_cur == &ctx->counters)
		box_counters_cur = NULL;
	free(ctx->counters.c);
	free(ctx);
}

/**
 * Text for counter() or counters(): the innermost instance, or all of
 * them from the outermost, joined by sep; with none in scope it is 0.
 */
static char *box_counter_text(html_content *content, lwc_string *name,
		lwc_string *sep, uint8_t style, size_t *len_out)
{
	struct box_counters *bc = box_counters_cur;
	char *out = NULL;
	size_t len = 0;
	int i, first = 1;
	/* the content item's style is the bytecode value, one less than
	 * the computed CSS_LIST_STYLE_TYPE_* */
	uint8_t type = (uint8_t) (style + 1);

	if (type == CSS_LIST_STYLE_TYPE_NONE) {
		/* counter(x, none) is empty */
		*len_out = 0;
		return NULL;
	}

	for (i = 0; bc != NULL && i < bc->n; i++) {
		char buf[64];
		size_t n = 0, sl;
		char *grown;

		if (bc->c[i].name != name)
			continue;
		if (sep == NULL && box_counter_find(bc, name) != i)
			continue;	/* counter(): the innermost only */
		if (css_format_counter(type, bc->c[i].value, buf,
				sizeof(buf), &n) != CSS_OK || n > sizeof(buf))
			n = sprintf(buf, "%d", bc->c[i].value);
		sl = (sep != NULL && !first) ? lwc_string_length(sep) : 0;
		grown = talloc_realloc(content->bctx, out, char,
				len + sl + n + 1);
		if (grown == NULL)
			break;
		out = grown;
		if (sl > 0) {
			memcpy(out + len, lwc_string_data(sep), sl);
			len += sl;
		}
		memcpy(out + len, buf, n);
		len += n;
		out[len] = '\0';
		first = 0;
	}
	if (out == NULL) {
		char buf[64];
		size_t n = 0;

		if (css_format_counter(type, 0, buf, sizeof(buf), &n) !=
				CSS_OK || n > sizeof(buf))
			n = sprintf(buf, "0");
		out = talloc_strndup(content->bctx, buf, n);
		len = (out != NULL) ? n : 0;
	}
	*len_out = len;
	return out;
}

/**
 * Make the box for one item of a pseudo-element's content.
 *
 * \param item     content item
 * \param style    the pseudo-element's style
 * \param n        the element, for attr()
 * \param content  html content
 * \return the box, or NULL if the item makes none
 */
static struct box *
box_generate_item(const css_computed_content_item *item,
		const css_computed_style *style, dom_node *n,
		html_content *content)
{
	struct box *b = NULL;
	const char *text = NULL;
	size_t len = 0;
	dom_string *value = NULL;

	switch (item->type) {
	case CSS_COMPUTED_CONTENT_STRING:
		text = lwc_string_data(item->data.string);
		len = lwc_string_length(item->data.string);
		break;
	case CSS_COMPUTED_CONTENT_ATTR: {
		dom_string *name = NULL;

		if (dom_string_create_interned(
				(const uint8_t *)lwc_string_data(item->data.attr),
				lwc_string_length(item->data.attr),
				&name) == DOM_NO_ERR) {
			if (dom_element_get_attribute(n, name, &value) !=
					DOM_NO_ERR)
				value = NULL;
			dom_string_unref(name);
		}
		if (value != NULL) {
			text = dom_string_data(value);
			len = dom_string_byte_length(value);
		}
		break;
	}
	case CSS_COMPUTED_CONTENT_OPEN_QUOTE:
		text = "\342\200\234";	/* U+201C */
		len = 3;
		break;
	case CSS_COMPUTED_CONTENT_CLOSE_QUOTE:
		text = "\342\200\235";	/* U+201D */
		len = 3;
		break;
	case CSS_COMPUTED_CONTENT_URI: {
		nsurl *url;

		if (nsurl_create(lwc_string_data(item->data.uri), &url) !=
				NSERROR_OK)
			return NULL;

		b = box_create(NULL, (css_computed_style *) style, false,
				NULL, NULL, NULL, NULL, content->bctx);
		if (b != NULL) {
			b->type = BOX_INLINE;
			b->flags |= IS_REPLACED;
			if (html_fetch_object(content, url, b, image_types,
					false) == false)
				b = NULL;
		}
		nsurl_unref(url);
		return b;
	}
	case CSS_COMPUTED_CONTENT_COUNTER:
		text = box_counter_text(content, item->data.counter.name,
				NULL, item->data.counter.style, &len);
		break;
	case CSS_COMPUTED_CONTENT_COUNTERS:
		text = box_counter_text(content, item->data.counters.name,
				item->data.counters.sep,
				item->data.counters.style, &len);
		break;
	default:
		return NULL;
	}

	if (text != NULL && len > 0) {
		b = box_create(NULL, (css_computed_style *) style, false,
				NULL, NULL, NULL, NULL, content->bctx);
		if (b != NULL) {
			b->type = BOX_TEXT;
			b->text = talloc_strndup(content->bctx, text, len);
			b->length = len;
			if (b->text == NULL)
				b = NULL;
		}
	}

	if (value != NULL)
		dom_string_unref(value);

	return b;
}


/**
 * Construct the box required for a generated element.
 *
 * \param n        XML node of type XML_ELEMENT_NODE
 * \param content  Content of type CONTENT_HTML that is being processed
 * \param box      Box which may have generated content
 * \param style    Complete computed style for pseudo element, or NULL
 *
 * Text, attr(), quotes and images in content are made into boxes.  An inline
 * pseudo-element goes into its parent's inline content, between an inline
 * box and its end, as an element's would; a block one holds its own inline
 * container.  After Wisp, which added inline and floated pseudo-elements.
 * Counters are not done.
 */
static void
box_construct_generate(dom_node *n,
		       html_content *content,
		       struct box *box,
		       const css_computed_style *style,
		       struct box *inline_parent)
{
	struct box *gen = NULL;
	struct box *container = NULL;
	struct box *items = NULL;
	struct box *last_item = NULL;
	struct box *b;
	struct box *next;
	enum css_display_e computed_display;
	const css_computed_content_item *c_item;
	uint8_t content_type;
	uint8_t float_type;
	bool inline_gen;
	lwc_string *bgimage_uri;

	switch (box->type) {
	case BOX_INLINE:
		/* legacy-Windows port: ::before and ::after of an inline
		 * element (a::after, icon fonts' i::before) go into the line
		 * at the inline's start and end; they were never made */
		if (inline_parent == NULL)
			return;
		break;
	case BOX_BLOCK:
	case BOX_INLINE_BLOCK:
	case BOX_FLEX:
	case BOX_INLINE_FLEX:
	case BOX_GRID:
	case BOX_INLINE_GRID:
	case BOX_TABLE_CELL:
		break;
	default:
		return;
	}

	/* appearance: none drops a select's drop-down arrow */
	if (box->gadget != NULL && box->gadget->type == GADGET_SELECT &&
			box->style != NULL &&
			css_computed_appearance(box->style) ==
					CSS_APPEARANCE_NONE)
		return;

	/* To determine if an element has a pseudo element, we select
	 * for it and test to see if the returned style's content
	 * property is set to normal. */
	if (style == NULL)
		return;
	content_type = css_computed_content(style, &c_item);
	if (content_type == CSS_CONTENT_NORMAL ||
			content_type == CSS_CONTENT_NONE)
		return;

	computed_display = ns_computed_display(style, box_is_root(n));
	if (box_map[computed_display] == BOX_NONE)
		return;

	/* the pseudo-element's own counters, in the element's scope */
	box_counters_apply(style, n);

	/* The content first, so nothing is added for content that makes no
	 * boxes, except the empty string the clearfix hack uses */
	if (c_item != NULL) {
		for (; c_item->type != CSS_COMPUTED_CONTENT_NONE; c_item++) {
			b = box_generate_item(c_item, style, n, content);
			if (b == NULL)
				continue;
			if (items == NULL)
				items = b;
			else
				last_item->next = b;
			b->prev = last_item;
			last_item = b;
		}
	}

	/** \todo Not wise to drop const from the computed style */
	gen = box_create(NULL, (css_computed_style *) style,
			false, NULL, NULL, NULL, NULL, content->bctx);
	if (gen == NULL)
		return;
	gen->type = box_map[computed_display];

	/* In an inline element a block-level pseudo-element becomes
	 * inline-level (browsers would split the inline around it) */
	if (box->type == BOX_INLINE) {
		if (gen->type == BOX_BLOCK || gen->type == BOX_TABLE)
			gen->type = BOX_INLINE_BLOCK;
		else if (gen->type == BOX_FLEX)
			gen->type = BOX_INLINE_FLEX;
		else if (gen->type == BOX_GRID)
			gen->type = BOX_INLINE_GRID;
	}

	/* Inside flex and grid containers everything is a block */
	if (box->type == BOX_FLEX || box->type == BOX_INLINE_FLEX ||
			box->type == BOX_GRID || box->type == BOX_INLINE_GRID) {
		if (gen->type == BOX_INLINE || gen->type == BOX_INLINE_BLOCK)
			gen->type = BOX_BLOCK;
		else if (gen->type == BOX_INLINE_FLEX)
			gen->type = BOX_FLEX;
		else if (gen->type == BOX_INLINE_GRID)
			gen->type = BOX_GRID;
	}

	bgimage_uri = box_background_url(style);
	if (bgimage_uri != NULL &&
			nsoption_bool(background_images) == true) {
		nsurl *url;

		if (nsurl_create(lwc_string_data(bgimage_uri), &url) ==
				NSERROR_OK) {
			html_fetch_object(content, url, gen, image_types, true);
			nsurl_unref(url);
		}
	}

	float_type = css_computed_float(style);
	if (gen->type == BOX_FLEX || gen->type == BOX_GRID ||
			box->type == BOX_FLEX || box->type == BOX_GRID ||
			box->type == BOX_INLINE_FLEX ||
			box->type == BOX_INLINE_GRID)
		float_type = CSS_FLOAT_NONE;

	inline_gen = (gen->type == BOX_INLINE);

	if (inline_gen || gen->type == BOX_INLINE_BLOCK ||
			gen->type == BOX_INLINE_FLEX ||
			gen->type == BOX_INLINE_GRID ||
			float_type == CSS_FLOAT_LEFT ||
			float_type == CSS_FLOAT_RIGHT) {
		/* Inline level: into the parent's inline content */
		if (box->type == BOX_INLINE) {
			container = inline_parent;
		} else if (box->last != NULL &&
				box->last->type == BOX_INLINE_CONTAINER) {
			container = box->last;
		} else {
			container = box_create(NULL, NULL, false, NULL, NULL,
					NULL, NULL, content->bctx);
			if (container == NULL)
				return;
			container->type = BOX_INLINE_CONTAINER;
			box_add_child(box, container);
		}

		if (float_type == CSS_FLOAT_LEFT ||
				float_type == CSS_FLOAT_RIGHT) {
			struct box *flt = box_create(NULL, NULL, false, NULL,
					NULL, NULL, NULL, content->bctx);
			if (flt == NULL)
				return;
			flt->type = (float_type == CSS_FLOAT_LEFT) ?
					BOX_FLOAT_LEFT : BOX_FLOAT_RIGHT;
			if (inline_gen)
				gen->type = BOX_BLOCK;
			inline_gen = false;
			box_add_child(container, flt);
			box_add_child(flt, gen);
		} else {
			box_add_child(container, gen);
		}
	} else {
		box_add_child(box, gen);
	}

	if (inline_gen) {
		/* Its content follows it in the line, then its end */
		struct box *end;

		for (b = items; b != NULL; b = next) {
			next = b->next;
			b->next = b->prev = NULL;
			box_add_child(container, b);
		}

		end = box_create(NULL, (css_computed_style *) style, false,
				NULL, NULL, NULL, NULL, content->bctx);
		if (end == NULL)
			return;
		end->type = BOX_INLINE_END;
		box_add_child(container, end);
		gen->inline_end = end;
		end->inline_end = gen;
	} else if (items != NULL) {
		/* A block level pseudo-element holds its own line */
		struct box *line = box_create(NULL, NULL, false, NULL, NULL,
				NULL, NULL, content->bctx);
		if (line == NULL)
			return;
		line->type = BOX_INLINE_CONTAINER;
		box_add_child(gen, line);

		for (b = items; b != NULL; b = next) {
			next = b->next;
			b->next = b->prev = NULL;
			box_add_child(line, b);
		}
	}
}


/**
 * Construct a list marker box
 *
 * \param box      Box to attach marker to
 * \param title    Current title attribute
 * \param ctx      Box construction context
 * \param parent   Current block-level container
 * \return true on success, false on memory exhaustion
 */
static bool
box_construct_marker(struct box *box,
		     const char *title,
		     struct box_construct_ctx *ctx,
		     struct box *parent)
{
	lwc_string *image_uri;
	struct box *marker;
	enum css_list_style_type_e list_style_type;

	marker = box_create(NULL, box->style, false, NULL, NULL, title,
			NULL, ctx->bctx);
	if (marker == false)
		return false;

	marker->type = BOX_BLOCK;

	list_style_type = css_computed_list_style_type(box->style);

	/** \todo marker content (list-style-type) */
	switch (list_style_type) {
	case CSS_LIST_STYLE_TYPE_DISC:
		/* 2022 BULLET */
		marker->text = (char *) "\342\200\242";
		marker->length = 3;
		break;

	case CSS_LIST_STYLE_TYPE_CIRCLE:
		/* 25CB WHITE CIRCLE */
		marker->text = (char *) "\342\227\213";
		marker->length = 3;
		break;

	case CSS_LIST_STYLE_TYPE_SQUARE:
		/* 25AA BLACK SMALL SQUARE */
		marker->text = (char *) "\342\226\252";
		marker->length = 3;
		break;

	default:
		/* Numerical list counters get handled in layout. */
		/* Fall through. */
	case CSS_LIST_STYLE_TYPE_NONE:
		marker->text = NULL;
		marker->length = 0;
		break;
	}

	if (css_computed_list_style_image(box->style, &image_uri) == CSS_LIST_STYLE_IMAGE_URI &&
	    (image_uri != NULL) &&
	    (nsoption_bool(foreground_images) == true)) {
		nsurl *url;
		nserror error;

		/* TODO: we get a url out of libcss as a lwc string, but
		 *       earlier we already had it as a nsurl after we
		 *       nsurl_joined it.  Can this be improved?
		 *       For now, just making another nsurl. */
		error = nsurl_create(lwc_string_data(image_uri), &url);
		if (error != NSERROR_OK)
			return false;

		if (html_fetch_object(ctx->content,
				      url,
				      marker,
				      image_types,
				      false) ==	false) {
			nsurl_unref(url);
			return false;
		}
		nsurl_unref(url);
	}

	box->list_marker = marker;
	marker->parent = box;

	return true;
}

static inline bool box__style_is_float(const struct box *box)
{
	return css_computed_float(box->style) == CSS_FLOAT_LEFT ||
	       css_computed_float(box->style) == CSS_FLOAT_RIGHT;
}

static inline bool box__is_flex(const struct box *box)
{
	return box->type == BOX_FLEX || box->type == BOX_INLINE_FLEX ||
		box->type == BOX_GRID || box->type == BOX_INLINE_GRID;
}

static inline bool box__containing_block_is_flex(
		const struct box_construct_props *props)
{
	return props->containing_block != NULL &&
	       box__is_flex(props->containing_block);
}

/**
 * The anonymous inline-block an inline-level table goes in, for
 * display: inline-table and for table parts whose parent is inline (CSS
 * 2.1 17.2.1: their anonymous table is then an inline table). NetSurf's
 * tables are block-level boxes, so these broke the line ("a bc d" came
 * out on three lines). Adjacent table parts share one wrapper, so they
 * end up in one anonymous table when the tree is normalised.
 *
 * \return the wrapper to add box to, or NULL when box stays block-level
 */
static struct box *box_inline_table_wrapper(struct box_construct_ctx *ctx,
		struct box_construct_props *props, struct box *box)
{
	bool part = box->type == BOX_TABLE_CELL ||
			box->type == BOX_TABLE_ROW ||
			box->type == BOX_TABLE_ROW_GROUP;
	struct box *last, *wrap;
	css_computed_style *style;
	nscss_select_ctx sctx;

	if (props->node_is_root || props->containing_block == NULL ||
			box__containing_block_is_flex(props) ||
			box->style == NULL)
		return NULL;
	if (box->type == BOX_TABLE) {
		if (ns_computed_display(box->style, false) !=
				CSS_DISPLAY_INLINE_TABLE)
			return NULL;
		part = false;
	} else if (part) {
		/* only when the element's parent is an inline */
		dom_node *parent = NULL;
		struct box *pb = NULL;

		if (box_flat_parent(ctx->n, &parent) != DOM_NO_ERR ||
				parent == NULL)
			return NULL;
		pb = box_for_node(parent);
		dom_node_unref(parent);
		if (pb == NULL || pb->type != BOX_INLINE)
			return NULL;
	} else {
		return NULL;
	}

	if (props->inline_container == NULL) {
		props->inline_container = box_create(NULL, NULL, false, NULL,
				NULL, NULL, NULL, ctx->bctx);
		if (props->inline_container == NULL)
			return NULL;
		props->inline_container->type = BOX_INLINE_CONTAINER;
		box_add_child(props->containing_block,
				props->inline_container);
	}

	/* the previous table part's wrapper, if nothing came between */
	last = props->inline_container->last;
	if (part && last != NULL && last->type == BOX_INLINE_BLOCK &&
			last->node == NULL && last->children != NULL &&
			(last->children->type == BOX_TABLE_CELL ||
			 last->children->type == BOX_TABLE_ROW ||
			 last->children->type == BOX_TABLE_ROW_GROUP))
		return last;

	sctx.ctx = ctx->content->select_ctx;
	sctx.quirks = (ctx->content->quirks == DOM_DOCUMENT_QUIRKS_MODE_FULL);
	sctx.base_url = ctx->content->base_url;
	sctx.universal = ctx->content->universal;
	sctx.dyn = NULL;
	style = nscss_get_blank_style(&sctx, &ctx->content->unit_len_ctx,
			props->parent_style);
	if (style == NULL)
		return NULL;
	wrap = box_create(NULL, style, true, props->href, props->target,
			NULL, NULL, ctx->bctx);
	if (wrap == NULL) {
		css_computed_style_destroy(style);
		return NULL;
	}
	wrap->type = BOX_INLINE_BLOCK;
	box_add_child(props->inline_container, wrap);
	return wrap;
}

/**
 * Construct the box tree for an XML element.
 *
 * \param ctx               Tree construction context
 * \param convert_children  Whether to convert children
 * \return  true on success, false on memory exhaustion
 */
static bool
box_construct_element(struct box_construct_ctx *ctx, bool *convert_children)
{
	dom_string *title0, *s;
	lwc_string *id = NULL;
	enum css_display_e css_display;
	struct box *box = NULL, *old_box;
	css_select_results *styles = NULL;
	lwc_string *bgimage_uri;
	dom_exception err;
	struct box_construct_props props;
	const css_computed_style *root_style = NULL;
	bool contents;

	assert(ctx->n != NULL);

	box_extract_properties(ctx->n, &props);

	if (props.containing_block != NULL) {
		/* In case the containing block is a pre block, we clear
		 * the PRE_STRIP flag since it is not used if we follow
		 * the pre with a tag */
		props.containing_block->flags &= ~PRE_STRIP;
	}

	if (props.node_is_root == false) {
		root_style = ctx->root_box->style;
	}

	styles = box_get_style(ctx->content, props.parent_style, root_style,
			ctx->n);
	if (styles == NULL)
		return false;

	/* legacy-Windows port: libcss resolves rem font sizes against the
	 * unit context's root style, which was set only after the build
	 * (html.c) and cleared for a rebuild (reconvert.c): every rem font
	 * size took the 16px default, not the root's (archive.org sets 10px
	 * on html and sized its text in rem). The root comes first, so the
	 * rest of the build sees its style. */
	if (props.node_is_root) {
		ctx->content->unit_len_ctx.root_style =
				styles->styles[CSS_PSEUDO_ELEMENT_NONE];
	}

	/* Extract title attribute, if present */
	err = dom_element_get_attribute(ctx->n, corestring_dom_title, &title0);
	if (err != DOM_NO_ERR)
		return false;

	if (title0 != NULL) {
		char *t = squash_whitespace(dom_string_data(title0));

		dom_string_unref(title0);

		if (t == NULL)
			return false;

		props.title = talloc_strdup(ctx->bctx, t);

		free(t);

		if (props.title == NULL)
			return false;
	}

	/* Extract id attribute, if present */
	err = dom_element_get_attribute(ctx->n, corestring_dom_id, &s);
	if (err != DOM_NO_ERR)
		return false;

	if (s != NULL) {
		err = dom_string_intern(s, &id);
		if (err != DOM_NO_ERR)
			id = NULL;

		dom_string_unref(s);
	}

	box = box_create(styles, styles->styles[CSS_PSEUDO_ELEMENT_NONE], false,
			props.href, props.target, props.title, id,
			ctx->bctx);
	if (box == NULL)
		return false;

	/* If this is the root box, add it to the context */
	if (props.node_is_root)
		ctx->root_box = box;

	/* Deal with colspan/rowspan */
	err = dom_element_get_attribute(ctx->n, corestring_dom_colspan, &s);
	if (err != DOM_NO_ERR)
		return false;

	if (s != NULL) {
		const char *val = dom_string_data(s);

		/* Convert to a number, clamping to [1,1000] according to 4.9.11 */
		if ('0' <= val[0] && val[0] <= '9')
			box->columns = clamp(strtol(val, NULL, 10), 1, 1000);

		dom_string_unref(s);
	}

	err = dom_element_get_attribute(ctx->n, corestring_dom_rowspan, &s);
	if (err != DOM_NO_ERR)
		return false;

	if (s != NULL) {
		const char *val = dom_string_data(s);

		/* Convert to a number, clamping to [0,65534] according to 4.9.11 */
		if ('0' <= val[0] && val[0] <= '9')
			box->rows = clamp(strtol(val, NULL, 10), 0, 65534);

		dom_string_unref(s);
	}

	css_display = ns_computed_display_static(box->style);

	if (css_computed_position(box->style) == CSS_POSITION_STICKY)
		ctx->content->has_sticky = true;

	/* Set box type from computed display */
	if ((css_computed_position(box->style) == CSS_POSITION_ABSOLUTE ||
	     css_computed_position(box->style) == CSS_POSITION_FIXED) &&
			(css_display == CSS_DISPLAY_INLINE ||
			 css_display == CSS_DISPLAY_INLINE_BLOCK ||
			 css_display == CSS_DISPLAY_INLINE_TABLE ||
			 css_display == CSS_DISPLAY_INLINE_FLEX)) {
		/* Special case for absolute positioning: make absolute inlines
		 * into inline block so that the boxes are constructed in an
		 * inline container as if they were not absolutely positioned.
		 * Layout expects and handles this. */
		box->type = box_map[CSS_DISPLAY_INLINE_BLOCK];
	} else if (props.node_is_root) {
		/* Special case for root element: force it to BLOCK, or the
		 * rest of the layout will break. */
		box->type = BOX_BLOCK;
	} else {
		/* Normal mapping */
		box->type = box_map[ns_computed_display(box->style,
				props.node_is_root)];

		if (props.containing_block->type == BOX_FLEX ||
		props.containing_block->type == BOX_GRID ||
		    props.containing_block->type == BOX_INLINE_FLEX ||
		    props.containing_block->type == BOX_INLINE_GRID) {
			/* Blockification */
			switch (box->type) {
			case BOX_INLINE_FLEX:
				box->type = BOX_FLEX;
				break;
			case BOX_INLINE_GRID:
				box->type = BOX_GRID;
				break;
			case BOX_INLINE:
			case BOX_INLINE_BLOCK:
				box->type = BOX_BLOCK;
				break;
			default:
				break;
			}
		}
	}

	if (convert_special_elements(ctx->n,
				     ctx->content,
				     box,
				     convert_children) == false) {
		return false;
	}

	/* Form controls' handlers make them inline-block again; inside a
	 * flex or grid container they must stay blockified, or they become
	 * inline content of an anonymous block instead of items, and an
	 * input with width: 100% pushes the next item onto a new line. */
	if (box->type == BOX_INLINE_BLOCK && !props.node_is_root &&
			props.containing_block != NULL &&
			(props.containing_block->type == BOX_FLEX ||
			 props.containing_block->type == BOX_GRID ||
			 props.containing_block->type == BOX_INLINE_FLEX ||
			 props.containing_block->type == BOX_INLINE_GRID) &&
			(css_computed_position(box->style) !=
					CSS_POSITION_ABSOLUTE &&
			 css_computed_position(box->style) !=
					CSS_POSITION_FIXED)) {
		box->type = BOX_BLOCK;
	}

	/* display: contents makes no box of its own: its children are
	 * built as if they were its parent's (box_extract_properties walks
	 * past nodes with no box). CNN shows its header nav this way.
	 * Replaced elements and form controls have no such children, so
	 * for them it is display: none. Children inherit from the nearest
	 * ancestor with a box, not from this element. */
	contents = !props.node_is_root &&
			ns_computed_display(box->style, false) ==
					CSS_DISPLAY_CONTENTS;

	if (contents || box->type == BOX_NONE ||
			(ns_computed_display(box->style,
			props.node_is_root) == CSS_DISPLAY_NONE &&
			props.node_is_root == false)) {
		bool keep_children = contents && *convert_children &&
				!(box->flags & IS_REPLACED) &&
				box->gadget == NULL;

		/* legacy-Windows port: iframes below still load
		 * (box_special.c); not below replaced elements (an iframe's
		 * or object's fallback content) */
		if (!keep_children && *convert_children &&
				!(box->flags & IS_REPLACED) &&
				box_hidden_iframes(ctx->n, ctx->content) == false)
			return false;

		css_select_results_destroy(styles);
		box->styles = NULL;
		box->style = NULL;

		/* Invalidate associated gadget, if any */
		if (box->gadget != NULL) {
			box->gadget->box = NULL;
			box->gadget = NULL;
		}

		/* Can't do this, because the lifetimes of boxes and gadgets
		 * are inextricably linked. Fortunately, talloc will save us
		 * (for now) */
		/* box_free_box(box); */

		*convert_children = keep_children;

		return true;
	}

	/* Attach DOM node to box */
	err = dom_node_set_user_data(ctx->n,
			corestring_dom___ns_key_box_node_data, box, NULL,
			(void *) &old_box);
	if (err != DOM_NO_ERR)
		return false;

	/* Attach box to DOM node */
	box->node = dom_node_ref(ctx->n);

	if (props.inline_container == NULL &&
			(box->type == BOX_INLINE ||
			 box->type == BOX_BR ||
			 box->type == BOX_INLINE_BLOCK ||
			 box->type == BOX_INLINE_FLEX ||
			 box->type == BOX_INLINE_GRID ||
			 (box__style_is_float(box) &&
			  !box__containing_block_is_flex(&props))) &&
			props.node_is_root == false) {
		/* Found an inline child of a block without a current container
		 * (i.e. this box is the first child of its parent, or was
		 * preceded by block-level siblings) */
		assert(props.containing_block != NULL &&
				"Box must have containing block.");

		props.inline_container = box_create(NULL, NULL, false, NULL,
				NULL, NULL, NULL, ctx->bctx);
		if (props.inline_container == NULL)
			return false;

		props.inline_container->type = BOX_INLINE_CONTAINER;

		box_add_child(props.containing_block, props.inline_container);
	}

	/* Kick off fetch for any background image */
	bgimage_uri = box_background_url(box->style);
	if (bgimage_uri != NULL &&
			nsoption_bool(background_images) == true) {
		nsurl *url;
		nserror error;

		/* TODO: we get a url out of libcss as a lwc string, but
		 *       earlier we already had it as a nsurl after we
		 *       nsurl_joined it.  Can this be improved?
		 *       For now, just making another nsurl. */
		error = nsurl_create(lwc_string_data(bgimage_uri), &url);
		if (error == NSERROR_OK) {
			/* Fetch image if we got a valid URL */
			if (html_fetch_object(ctx->content,
					      url,
					      box,
					      image_types,
					      true) == false) {
				nsurl_unref(url);
				return false;
			}
			nsurl_unref(url);
		}
	}

	if (*convert_children)
		box->flags |= CONVERT_CHILDREN;

	if (box->type == BOX_INLINE || box->type == BOX_BR ||
			box->type == BOX_INLINE_FLEX ||
			box->type == BOX_INLINE_GRID ||
			box->type == BOX_INLINE_BLOCK) {
		/* Inline container must exist, as we'll have
		 * created it above if it didn't */
		assert(props.inline_container != NULL);

		box_add_child(props.inline_container, box);
	} else {
		if (ns_computed_display(box->style, props.node_is_root) ==
				CSS_DISPLAY_LIST_ITEM) {
			/* List item: compute marker */
			if (box_construct_marker(box, props.title, ctx,
					props.containing_block) == false)
				return false;
		}

		if (props.node_is_root == false &&
				box__containing_block_is_flex(&props) == false &&
				(css_computed_float(box->style) ==
				CSS_FLOAT_LEFT ||
				css_computed_float(box->style) ==
				CSS_FLOAT_RIGHT)) {
			/* Float: insert a float between the parent and box. */
			struct box *flt = box_create(NULL, NULL, false,
					props.href, props.target, props.title,
					NULL, ctx->bctx);
			if (flt == NULL)
				return false;

			if (css_computed_float(box->style) == CSS_FLOAT_LEFT)
				flt->type = BOX_FLOAT_LEFT;
			else
				flt->type = BOX_FLOAT_RIGHT;

			box_add_child(props.inline_container, flt);
			box_add_child(flt, box);
		} else {
			struct box *wrap = box_inline_table_wrapper(ctx,
					&props, box);

			if (wrap != NULL) {
				/* inline-level table: in the line */
				box_add_child(wrap, box);
			} else if (props.containing_block != NULL) {
				/* Non-floated block-level box: add to
				 * containing block if there is one. If we're
				 * the root box, then there won't be. */
				box_add_child(props.containing_block, box);
			}
		}
	}

	/* legacy-Windows port: the element's counters, then its ::before.
	 * Both come once the box is placed (it was made before the
	 * display: none test, and before an inline was in its line). */
	{
		dom_node *parent = NULL;

		if (box_flat_parent(ctx->n, &parent) == DOM_NO_ERR) {
			box_counters_apply(box->style, parent);
			if (parent != NULL)
				dom_node_unref(parent);
		}
	}
	if (!(box->flags & IS_REPLACED)) {
		box_construct_generate(ctx->n, ctx->content, box,
				box->styles->styles[CSS_PSEUDO_ELEMENT_BEFORE],
				(box->type == BOX_INLINE &&
				 box->parent != NULL &&
				 box->parent->type == BOX_INLINE_CONTAINER) ?
						box->parent : NULL);
	}

	return true;
}


/**
 * Complete construction of the box tree for an element.
 *
 * \param n        DOM node to construct for
 * \param content  Containing document
 *
 * This will be called after all children of an element have been processed
 */
static void box_construct_element_after_(dom_node *n, html_content *content);

static void box_construct_element_after(dom_node *n, html_content *content)
{
	box_construct_element_after_(n, content);
	/* the counters its children and pseudo-elements made end here */
	box_counters_pop(n);
}

static void box_construct_element_after_(dom_node *n, html_content *content)
{
	struct box_construct_props props;
	struct box *box = box_for_node(n);

	assert(box != NULL);

	box_extract_properties(n, &props);

	if (box->type == BOX_INLINE || box->type == BOX_BR) {
		/* Insert INLINE_END into containing block */
		struct box *inline_end;
		bool has_children;
		dom_exception err;

		err = dom_node_has_child_nodes(n, &has_children);
		if (err != DOM_NO_ERR)
			return;

		if (has_children == false ||
				(box->flags & CONVERT_CHILDREN) == 0) {
			/* No children, or didn't want children converted:
			 * the ::after follows the inline in its line */
			if (box->type == BOX_INLINE &&
					!(box->flags & IS_REPLACED) &&
					box->parent != NULL &&
					box->parent->type ==
						BOX_INLINE_CONTAINER)
				box_construct_generate(n, content, box,
					box->styles->styles[
						CSS_PSEUDO_ELEMENT_AFTER],
					box->parent);
			return;
		}

		if (props.inline_container == NULL) {
			/* Create inline container if we don't have one */
			props.inline_container = box_create(NULL, NULL, false,
					NULL, NULL, NULL, NULL, content->bctx);
			if (props.inline_container == NULL)
				return;

			props.inline_container->type = BOX_INLINE_CONTAINER;

			box_add_child(props.containing_block,
					props.inline_container);
		}

		/* the ::after, last in the inline */
		if (box->type == BOX_INLINE && !(box->flags & IS_REPLACED))
			box_construct_generate(n, content, box,
				box->styles->styles[CSS_PSEUDO_ELEMENT_AFTER],
				props.inline_container);

		inline_end = box_create(NULL, box->style, false,
				box->href, box->target, box->title,
				box->id == NULL ? NULL :
				lwc_string_ref(box->id), content->bctx);
		if (inline_end != NULL) {
			inline_end->type = BOX_INLINE_END;

			assert(props.inline_container != NULL);

			box_add_child(props.inline_container, inline_end);

			box->inline_end = inline_end;
			inline_end->inline_end = box;
		}
	} else if (!(box->flags & IS_REPLACED)) {
		/* Handle the :after pseudo element */
		box_construct_generate(n, content, box,
				box->styles->styles[CSS_PSEUDO_ELEMENT_AFTER],
				NULL);
	}
}


/**
 * Find the next node in the DOM tree, completing element construction
 * where appropriate.
 *
 * \param n                 Current node
 * \param content           Containing content
 * \param convert_children  Whether to consider children of \a n
 * \return Next node to process, or NULL if complete
 *
 * \note \a n will be unreferenced
 */
static dom_node *
next_node(dom_node *n, html_content *content, bool convert_children)
{
	dom_node *next = NULL;
	bool has_children;
	dom_exception err;

	/* legacy-Windows port: the flat tree (shadow roots, slots) */
	has_children = false;
	if (convert_children) {
		err = box_flat_first_child(n, &next);
		if (err != DOM_NO_ERR) {
			dom_node_unref(n);
			return NULL;
		}
		has_children = next != NULL;
	}

	if (convert_children && has_children) {
		dom_node_unref(n);
	} else {
		err = box_flat_next_sibling(n, &next);
		if (err != DOM_NO_ERR) {
			dom_node_unref(n);
			return NULL;
		}

		if (next != NULL) {
			if (box_for_node(n) != NULL)
				box_construct_element_after(n, content);
			dom_node_unref(n);
		} else {
			if (box_for_node(n) != NULL)
				box_construct_element_after(n, content);

			while (box_is_root(n) == false) {
				dom_node *parent = NULL;
				dom_node *parent_next = NULL;

				err = box_flat_parent(n, &parent);
				if (err != DOM_NO_ERR) {
					dom_node_unref(n);
					return NULL;
				}

				assert(parent != NULL);

				err = box_flat_next_sibling(parent,
						&parent_next);
				if (err != DOM_NO_ERR) {
					dom_node_unref(parent);
					dom_node_unref(n);
					return NULL;
				}

				if (parent_next != NULL) {
					dom_node_unref(parent_next);
					dom_node_unref(parent);
					break;
				}

				dom_node_unref(n);
				n = parent;
				parent = NULL;

				if (box_for_node(n) != NULL) {
					box_construct_element_after(
							n, content);
				}
			}

			if (box_is_root(n) == false) {
				dom_node *parent = NULL;

				err = box_flat_parent(n, &parent);
				if (err != DOM_NO_ERR) {
					dom_node_unref(n);
					return NULL;
				}

				assert(parent != NULL);

				err = box_flat_next_sibling(parent, &next);
				if (err != DOM_NO_ERR) {
					dom_node_unref(parent);
					dom_node_unref(n);
					return NULL;
				}

				if (box_for_node(parent) != NULL) {
					box_construct_element_after(parent,
							content);
				}

				dom_node_unref(parent);
			}

			dom_node_unref(n);
		}
	}

	return next;
}


/**
 * Apply the CSS text-transform property to given text for its ASCII chars.
 *
 * \param  s	string to transform
 * \param  len  length of s
 * \param  tt	transform type
 */
static void
box_text_transform(char *s, unsigned int len, enum css_text_transform_e tt);

/**
 * Remove soft hyphens (U+00AD) from a string, in place.  They would show
 * as hyphens wherever they are, and lines are not broken at them, so
 * dropping them is the lesser fault.  (After MacSurf's fixes811.)
 */
static void box_text_strip_shy(char *text)
{
	char *in = text, *out = text;

	if (strstr(text, "\302\255") == NULL)
		return;
	while (*in != '\0') {
		if ((unsigned char) in[0] == 0xC2 &&
				(unsigned char) in[1] == 0xAD) {
			in += 2;
			continue;
		}
		*out++ = *in++;
	}
	*out = '\0';
}

/**
 * Preformatted text: tabs to the next 8-column stop, and for pre-line,
 * runs of spaces collapsed (newlines kept).  After MacSurf's fixes307 and
 * fixes804.
 *
 * \return a new string, or NULL on memory exhaustion
 */
static char *box_text_preformat(const char *in, size_t len, bool pre_line)
{
	size_t tabs = 0, i, o = 0, col = 0;
	char *out;
	bool space = false;

	for (i = 0; i < len; i++)
		if (in[i] == '\t')
			tabs++;
	out = malloc(len + tabs * 7 + 1);
	if (out == NULL)
		return NULL;

	for (i = 0; i < len; i++) {
		char c = in[i];

		if (pre_line && (c == ' ' || c == '\t')) {
			if (!space)
				out[o++] = ' ';
			space = true;
			continue;
		}
		space = false;
		if (c == '\t') {
			do {
				out[o++] = ' ';
				col++;
			} while (col % 8 != 0);
			continue;
		}
		out[o++] = c;
		if (c == '\n' || c == '\r')
			col = 0;
		else if (((unsigned char) c & 0xC0) != 0x80)
			col++;	/* UTF-8 continuation bytes take no column */
	}
	out[o] = '\0';
	return out;
}

static void
box_text_transform(char *s, unsigned int len, enum css_text_transform_e tt)
{
	unsigned int i;
	if (len == 0)
		return;
	switch (tt) {
		case CSS_TEXT_TRANSFORM_UPPERCASE:
			for (i = 0; i < len; ++i)
				if ((unsigned char) s[i] < 0x80)
					s[i] = ascii_to_upper(s[i]);
			break;
		case CSS_TEXT_TRANSFORM_LOWERCASE:
			for (i = 0; i < len; ++i)
				if ((unsigned char) s[i] < 0x80)
					s[i] = ascii_to_lower(s[i]);
			break;
		case CSS_TEXT_TRANSFORM_CAPITALIZE:
			if ((unsigned char) s[0] < 0x80)
				s[0] = ascii_to_upper(s[0]);
			for (i = 1; i < len; ++i)
				if ((unsigned char) s[i] < 0x80 &&
						ascii_is_space(s[i - 1]))
					s[i] = ascii_to_upper(s[i]);
			break;
		default:
			break;
	}
}


/**
 * Construct the box tree for an XML text node.
 *
 * \param  ctx  Tree construction context
 * \return  true on success, false on memory exhaustion
 */
/* Unicode punctuation as ::first-letter counts it: Ps Pe Pi Pf Po */
static bool box_first_letter_punct(utf8proc_int32_t cp)
{
	utf8proc_category_t cat = utf8proc_category(cp);

	return cat == UTF8PROC_CATEGORY_PS || cat == UTF8PROC_CATEGORY_PE ||
			cat == UTF8PROC_CATEGORY_PI ||
			cat == UTF8PROC_CATEGORY_PF ||
			cat == UTF8PROC_CATEGORY_PO;
}

/**
 * Bytes of text a ::first-letter takes (CSS 2.1 5.12.2): punctuation
 * before, the first other character, and punctuation right after it.
 * 0 if the text has no such character before a space.
 */
static size_t box_first_letter_len(const char *text, size_t len)
{
	size_t i = 0;
	utf8proc_int32_t cp;
	utf8proc_ssize_t n;
	bool letter = false;

	while (i < len) {
		n = utf8proc_iterate((const utf8proc_uint8_t *) text + i,
				(utf8proc_ssize_t) (len - i), &cp);
		if (n <= 0 || cp == ' ')
			return 0;
		i += (size_t) n;
		if (!box_first_letter_punct(cp)) {
			letter = true;
			break;
		}
	}
	if (!letter)
		return 0;
	while (i < len) {
		n = utf8proc_iterate((const utf8proc_uint8_t *) text + i,
				(utf8proc_ssize_t) (len - i), &cp);
		if (n <= 0 || !box_first_letter_punct(cp))
			break;
		i += (size_t) n;
	}
	return i;
}

/**
 * The ::first-letter style for text going into inline_container, if this
 * is the first text of its block (nothing in flow before it).  Only the
 * block's own ::first-letter rules count.
 */
static const css_computed_style *box_first_letter_style(
		const struct box *block, const struct box *inline_container,
		const struct box *text)
{
	const struct box *b;

	if (block == NULL || block->styles == NULL ||
			block->styles->styles[CSS_PSEUDO_ELEMENT_FIRST_LETTER] ==
			NULL || inline_container == NULL)
		return NULL;
	for (b = block->children; b != NULL && b != inline_container;
			b = b->next) {
		if (b->style == NULL ||
				(css_computed_float(b->style) == CSS_FLOAT_NONE &&
				css_computed_position(b->style) !=
				CSS_POSITION_ABSOLUTE &&
				css_computed_position(b->style) !=
				CSS_POSITION_FIXED))
			return NULL;
	}
	if (b == NULL)
		return NULL;
	for (b = inline_container->children; b != NULL && b != text;
			b = b->next) {
		if ((b->type == BOX_TEXT && b->length > 0) ||
				b->object != NULL ||
				(b->flags & (IS_REPLACED | REPLACE_DIM)) ||
				b->type == BOX_INLINE_BLOCK ||
				b->type == BOX_BR)
			return NULL;
	}
	return block->styles->styles[CSS_PSEUDO_ELEMENT_FIRST_LETTER];
}

/* exported, box_construct.h */
css_computed_style *box_first_line_restyle(struct html_content *c,
		struct box *b, const css_computed_style *parent)
{
	css_select_results *r;
	css_computed_style *s;
	void *nd;

	if (b->node == NULL)
		return NULL;
	/* the node's own selection data stays as it is: siblings share
	 * styles through it */
	nd = nscss_detach_node_data(b->node);
	r = box_get_style(c, parent, (c->layout != NULL) ?
			c->layout->style : NULL, b->node);
	nscss_reattach_node_data(b->node, nd);
	if (r == NULL)
		return NULL;
	s = r->styles[CSS_PSEUDO_ELEMENT_NONE];
	r->styles[CSS_PSEUDO_ELEMENT_NONE] = NULL;
	css_select_results_destroy(r);
	return s;
}

static bool box_construct_text(struct box_construct_ctx *ctx)
{
	struct box_construct_props props;
	struct box *box = NULL;
	dom_string *content;
	dom_exception err;

	assert(ctx->n != NULL);

	/* A closed details shows only its summary; the UA sheet hides the
	 * other elements, but text directly inside has no style of its own */
	{
		dom_node *parent = NULL;
		dom_html_element_type tag;
		dom_node_type ptype;
		bool open = true;

		if (box_flat_parent(ctx->n, &parent) == DOM_NO_ERR &&
				parent != NULL) {
			if (dom_node_get_node_type(parent, &ptype) ==
					DOM_NO_ERR &&
					ptype == DOM_ELEMENT_NODE &&
					dom_html_element_get_tag_type(parent,
					&tag) == DOM_NO_ERR &&
					tag == DOM_HTML_ELEMENT_TYPE_DETAILS &&
					dom_element_has_attribute(parent,
					corestring_dom_open,
					&open) == DOM_NO_ERR && !open) {
				dom_node_unref(parent);
				return true;
			}
			dom_node_unref(parent);
		}
	}

	box_extract_properties(ctx->n, &props);

	assert(props.containing_block != NULL);

	err = dom_characterdata_get_data(ctx->n, &content);
	if (err != DOM_NO_ERR || content == NULL)
		return false;

	if (css_computed_white_space(props.parent_style) ==
			CSS_WHITE_SPACE_NORMAL ||
			css_computed_white_space(props.parent_style) ==
			CSS_WHITE_SPACE_NOWRAP) {
		char *text;

		text = squash_whitespace(dom_string_data(content));

		dom_string_unref(content);

		if (text == NULL)
			return false;

		box_text_strip_shy(text);

		/* empty text (a script set data = '') makes no box: in a
		 * table it became an anonymous row a line high */
		if (text[0] == '\0') {
			free(text);
			return true;
		}

		/* if the text is just a space, combine it with the preceding
		 * text node, if any */
		if (text[0] == ' ' && text[1] == 0) {
			if (props.inline_container != NULL) {
				assert(props.inline_container->last != NULL);

				props.inline_container->last->space =
						UNKNOWN_WIDTH;
			}

			free(text);

			return true;
		}

		if (props.inline_container == NULL) {
			/* Child of a block without a current container
			 * (i.e. this box is the first child of its parent, or
			 * was preceded by block-level siblings) */
			props.inline_container = box_create(NULL, NULL, false,
					NULL, NULL, NULL, NULL, ctx->bctx);
			if (props.inline_container == NULL) {
				free(text);
				return false;
			}

			props.inline_container->type = BOX_INLINE_CONTAINER;

			box_add_child(props.containing_block,
					props.inline_container);
		}

		/** \todo Dropping const here is not clever */
		box = box_create(NULL,
				(css_computed_style *) props.parent_style,
				false, props.href, props.target, props.title,
				NULL, ctx->bctx);
		if (box == NULL) {
			free(text);
			return false;
		}

		box->type = BOX_TEXT;
		box->dom_text = dom_node_ref(ctx->n);

		box->text = talloc_strdup(ctx->bctx, text);
		free(text);
		if (box->text == NULL)
			return false;

		box->length = strlen(box->text);

		/* strip ending space char off */
		if (box->length > 1 && box->text[box->length - 1] == ' ') {
			box->space = UNKNOWN_WIDTH;
			box->length--;
		}

		if (css_computed_text_transform(props.parent_style) !=
				CSS_TEXT_TRANSFORM_NONE)
			box_text_transform(box->text, box->length,
				css_computed_text_transform(
					props.parent_style));

		box_add_child(props.inline_container, box);

		if (box->text[0] == ' ') {
			box->length--;

			memmove(box->text, &box->text[1], box->length);

			if (box->prev != NULL)
				box->prev->space = UNKNOWN_WIDTH;
		}

		/* ::first-letter: the letter and its punctuation get a text
		 * box of their own in that style, just before the rest */
		{
			const css_computed_style *fl = box_first_letter_style(
					props.containing_block,
					props.inline_container, box);
			size_t fn = (fl != NULL) ?
					box_first_letter_len(box->text,
					box->length) : 0;

			if (fn > 0) {
				struct box *lb = box_create(NULL,
						(css_computed_style *) fl, false,
						props.href, props.target,
						props.title, NULL, ctx->bctx);

				if (lb == NULL)
					return false;
				lb->type = BOX_TEXT;
				lb->text = talloc_strndup(ctx->bctx, box->text,
						fn);
				if (lb->text == NULL)
					return false;
				lb->length = fn;
				if (css_computed_text_transform(fl) !=
						CSS_TEXT_TRANSFORM_NONE)
					box_text_transform(lb->text, lb->length,
						css_computed_text_transform(fl));

				/* before box in its container */
				lb->parent = box->parent;
				lb->prev = box->prev;
				lb->next = box;
				if (box->prev != NULL)
					box->prev->next = lb;
				else
					box->parent->children = lb;
				box->prev = lb;

				memmove(box->text, box->text + fn,
						box->length - fn);
				box->length -= fn;
				box->text[box->length] = '\0';
				/* a space after the letter belongs to the
				 * letter's box, as everywhere in text boxes,
				 * so the line can break there */
				if (box->length > 0 && box->text[0] == ' ') {
					box->length--;
					memmove(box->text, box->text + 1,
							box->length);
					box->text[box->length] = '\0';
					lb->space = UNKNOWN_WIDTH;
				}
			}
		}
	} else {
		/* white-space: pre */
		char *text;
		size_t text_len = dom_string_byte_length(content);
		size_t i;
		char *current;
		enum css_white_space_e white_space =
				css_computed_white_space(props.parent_style);

		assert(white_space == CSS_WHITE_SPACE_PRE ||
				white_space == CSS_WHITE_SPACE_PRE_LINE ||
				white_space == CSS_WHITE_SPACE_PRE_WRAP ||
				white_space == CSS_WHITE_SPACE_BREAK_SPACES);

		/* tabs to tab stops; pre-line collapses spaces */
		text = box_text_preformat(dom_string_data(content), text_len,
				white_space == CSS_WHITE_SPACE_PRE_LINE);
		dom_string_unref(content);

		if (text == NULL)
			return false;
		(void) i;

		box_text_strip_shy(text);

		if (css_computed_text_transform(props.parent_style) !=
				CSS_TEXT_TRANSFORM_NONE)
			box_text_transform(text, strlen(text),
				css_computed_text_transform(
						props.parent_style));

		current = text;

		/* swallow a single leading new line */
		if (props.containing_block->flags & PRE_STRIP) {
			switch (*current) {
			case '\n':
				current++;
				break;
			case '\r':
				current++;
				if (*current == '\n')
					current++;
				break;
			}
			props.containing_block->flags &= ~PRE_STRIP;
		}

		do {
			size_t len = strcspn(current, "\r\n");

			char old = current[len];

			current[len] = 0;

			if (props.inline_container == NULL) {
				/* Child of a block without a current container
				 * (i.e. this box is the first child of its
				 * parent, or was preceded by block-level
				 * siblings) */
				props.inline_container = box_create(NULL, NULL,
						false, NULL, NULL, NULL, NULL,
						ctx->bctx);
				if (props.inline_container == NULL) {
					free(text);
					return false;
				}

				props.inline_container->type =
						BOX_INLINE_CONTAINER;

				box_add_child(props.containing_block,
						props.inline_container);
			}

			/** \todo Dropping const isn't clever */
			box = box_create(NULL,
				(css_computed_style *) props.parent_style,
				false, props.href, props.target, props.title,
				NULL, ctx->bctx);
			if (box == NULL) {
				free(text);
				return false;
			}

			box->type = BOX_TEXT;

			box->text = talloc_strdup(ctx->bctx, current);
			if (box->text == NULL) {
				free(text);
				return false;
			}

			box->length = strlen(box->text);

			box_add_child(props.inline_container, box);

			current[len] = old;

			current += len;

			if (current[0] != '\0') {
				/* Linebreak: create new inline container */
				props.inline_container = box_create(NULL, NULL,
						false, NULL, NULL, NULL, NULL,
						ctx->bctx);
				if (props.inline_container == NULL) {
					free(text);
					return false;
				}

				props.inline_container->type =
						BOX_INLINE_CONTAINER;

				box_add_child(props.containing_block,
						props.inline_container);

				if (current[0] == '\r' && current[1] == '\n')
					current += 2;
				else
					current++;
			}
		} while (*current);

		free(text);
	}

	return true;
}


/**
 * Convert an ELEMENT node to a box tree fragment,
 * then schedule conversion of the next ELEMENT node
 */
static void convert_xml_to_box(struct box_construct_ctx *ctx)
{
	dom_node *next;
	bool convert_children;
	uint32_t num_processed = 0;
	const uint32_t max_processed_before_yield = 10;

	box_counters_cur = &ctx->counters;
	do {
		convert_children = true;

		assert(ctx->n != NULL);

		if (box_construct_element(ctx, &convert_children) == false) {
			ctx->cb(ctx->content, false);
			dom_node_unref(ctx->n);
			box_construct_ctx_free(ctx);
			return;
		}

		/* Find next element to process, converting text nodes as we go */
		next = next_node(ctx->n, ctx->content, convert_children);
		while (next != NULL) {
			dom_node_type type;
			dom_exception err;

			err = dom_node_get_node_type(next, &type);
			if (err != DOM_NO_ERR) {
				ctx->cb(ctx->content, false);
				dom_node_unref(next);
				box_construct_ctx_free(ctx);
				return;
			}

			if (type == DOM_ELEMENT_NODE)
				break;

			if (type == DOM_TEXT_NODE) {
				ctx->n = next;
				if (box_construct_text(ctx) == false) {
					ctx->cb(ctx->content, false);
					dom_node_unref(ctx->n);
					box_construct_ctx_free(ctx);
					return;
				}
			}

			next = next_node(next, ctx->content, true);
		}

		ctx->n = next;

		if (next == NULL) {
			/* Conversion complete */
			struct box root;

			memset(&root, 0, sizeof(root));

			root.type = BOX_BLOCK;
			root.children = root.last = ctx->root_box;
			root.children->parent = &root;

			/** \todo Remove box_normalise_block */
			if (box_normalise_block(&root, ctx->root_box,
					ctx->content) == false) {
				ctx->cb(ctx->content, false);
			} else {
				ctx->content->layout = root.children;
				ctx->content->layout->parent = NULL;

				ctx->cb(ctx->content, true);
			}

			assert(ctx->n == NULL);

			box_construct_ctx_free(ctx);
			return;
		}
	} while (ctx->unbounded ||
			++num_processed < max_processed_before_yield);

	/* More work to do: schedule a continuation */
	guit->misc->schedule(0, (void *)convert_xml_to_box, ctx);
}


/* exported function documented in html/box_construct.h */
nserror
dom_to_box(dom_node *n,
	   html_content *c,
	   box_construct_complete_cb cb,
	   void **box_conversion_context)
{
	struct box_construct_ctx *ctx;

	assert(box_conversion_context != NULL);

	if (c->bctx == NULL) {
		/* create a context allocation for this box tree */
		c->bctx = talloc_zero(0, int);
		if (c->bctx == NULL) {
			return NSERROR_NOMEM;
		}
	}

	ctx = malloc(sizeof(*ctx));
	if (ctx != NULL)
		memset(&ctx->counters, 0, sizeof(ctx->counters));
	if (ctx == NULL) {
		return NSERROR_NOMEM;
	}

	ctx->content = c;
	ctx->n = dom_node_ref(n);
	ctx->root_box = NULL;
	ctx->cb = cb;
	ctx->bctx = c->bctx;
	ctx->unbounded = false;

	*box_conversion_context = ctx;

	return guit->misc->schedule(0, (void *)convert_xml_to_box, ctx);
}


/* exported function documented in html/box_construct.h */
nserror
dom_to_box_now(dom_node *n, html_content *c, box_construct_complete_cb cb)
{
	struct box_construct_ctx *ctx;

	if (c->bctx == NULL) {
		c->bctx = talloc_zero(0, int);
		if (c->bctx == NULL) {
			return NSERROR_NOMEM;
		}
	}

	ctx = malloc(sizeof(*ctx));
	if (ctx != NULL)
		memset(&ctx->counters, 0, sizeof(ctx->counters));
	if (ctx == NULL) {
		return NSERROR_NOMEM;
	}

	ctx->content = c;
	ctx->n = dom_node_ref(n);
	ctx->root_box = NULL;
	ctx->cb = cb;
	ctx->bctx = c->bctx;
	ctx->unbounded = true;

	/* runs to completion, calling cb and freeing ctx */
	convert_xml_to_box(ctx);

	return NSERROR_OK;
}


/* exported function documented in html/box_construct.h */
nserror cancel_dom_to_box(void *box_conversion_context)
{
	struct box_construct_ctx *ctx = box_conversion_context;
	nserror err;

	err = guit->misc->schedule(-1, (void *)convert_xml_to_box, ctx);
	if (err != NSERROR_OK) {
		return err;
	}

	dom_node_unref(ctx->n);
	box_construct_ctx_free(ctx);

	return NSERROR_OK;
}


/* exported function documented in html/box_construct.h */
struct box *box_for_node(dom_node *n)
{
	struct box *box = NULL;
	dom_exception err;

	err = dom_node_get_user_data(n, corestring_dom___ns_key_box_node_data,
			(void *) &box);
	if (err != DOM_NO_ERR)
		return NULL;

	return box;
}

/* exported function documented in html/box_construct.h */
bool
box_extract_link(const html_content *content,
		 const dom_string *dsrel,
		 nsurl *base,
		 nsurl **result)
{
	char *s, *s1, *apos0 = 0, *apos1 = 0, *quot0 = 0, *quot1 = 0;
	unsigned int i, j, end;
	nserror error;
	const char *rel;

	rel = dom_string_data(dsrel);

	s1 = s = malloc(3 * strlen(rel) + 1);
	if (!s)
		return false;

	/* copy to s, removing white space and control characters */
	for (i = 0; rel[i] && ascii_is_space(rel[i]); i++)
		;
	for (end = strlen(rel);
	     (end != i) && ascii_is_space(rel[end - 1]);
	     end--)
		;
	for (j = 0; i != end; i++) {
		if ((unsigned char) rel[i] < 0x20) {
			; /* skip control characters */
		} else if (rel[i] == ' ') {
			s[j++] = '%';
			s[j++] = '2';
			s[j++] = '0';
		} else {
			s[j++] = rel[i];
		}
	}
	s[j] = 0;

	if (content->enable_scripting == false) {
		/* extract first quoted string out of "javascript:" link */
		if (strncmp(s, "javascript:", 11) == 0) {
			apos0 = strchr(s, '\'');
			if (apos0)
				apos1 = strchr(apos0 + 1, '\'');
			quot0 = strchr(s, '"');
			if (quot0)
				quot1 = strchr(quot0 + 1, '"');
			if (apos0 && apos1 &&
					(!quot0 || !quot1 || apos0 < quot0)) {
				*apos1 = 0;
				s1 = apos0 + 1;
			} else if (quot0 && quot1) {
				*quot1 = 0;
				s1 = quot0 + 1;
			}
		}
	}

	/* construct absolute URL */
	error = nsurl_join(base, s1, result);
	free(s);
	if (error != NSERROR_OK) {
		*result = NULL;
		return false;
	}

	return true;
}



/* ---- restyling in place (dynamic pseudo-classes) ------------------------
 *
 * After :hover, :active or :focus changes on an element whose own rules
 * are the only ones testing it (a:hover { color: red }), its subtree is
 * selected again and the new styles swapped into the existing boxes, when
 * they differ from the old only in how they paint. A box tree rebuild and
 * layout per link the pointer crosses would be far too slow on old
 * machines. Boxes that share an element's style without owning it (text,
 * inline ends, generated content, list markers) are pointed at the new
 * one by walking the element's boxes, as libcss interns equal styles and
 * a pointer alone doesn't say whose style it is.
 */

/** Most elements one restyle handles before rebuilding instead */
#define RESTYLE_MAX 2048

/** An element whose boxes take new styles */
struct restyle_entry {
	struct box *box;		/**< the element's own box */
	css_select_results *nr;		/**< its new styles */
	css_computed_style *old[5];	/**< none, before, after, first-letter,
					     first-line */
};

struct restyle_state {
	struct restyle_entry *e;
	unsigned int n;
	unsigned int size;	/**< hash slots, a power of two */
	unsigned int *hash;	/**< entry index + 1, by box */
	int x0, y0, x1, y1;	/**< area to redraw */
};

static const int restyle_pe[5] = {
	CSS_PSEUDO_ELEMENT_NONE,
	CSS_PSEUDO_ELEMENT_BEFORE,
	CSS_PSEUDO_ELEMENT_AFTER,
	CSS_PSEUDO_ELEMENT_FIRST_LETTER,
	CSS_PSEUDO_ELEMENT_FIRST_LINE
};

static unsigned int restyle_slot(const struct box *b, unsigned int size)
{
	unsigned long v = (unsigned long) (uintptr_t) b;

	return (unsigned int) (((v >> 4) * 2654435761UL) & (size - 1));
}

static struct restyle_entry *restyle_find(struct restyle_state *st,
		const struct box *b)
{
	unsigned int i = restyle_slot(b, st->size);

	while (st->hash[i] != 0) {
		if (st->e[st->hash[i] - 1].box == b)
			return &st->e[st->hash[i] - 1];
		i = (i + 1) & (st->size - 1);
	}
	return NULL;
}


/**
 * Select new styles for an element and the elements under it, checking
 * each against its box's current ones.
 *
 * \return false to give up (layout would change, or out of memory)
 */
static bool restyle_collect(html_content *c, struct restyle_state *st,
		dom_node *n, const css_computed_style *parent_style,
		const css_computed_style *root_style, int depth)
{
	dom_node_type type;
	dom_node *child = NULL;
	dom_node *next;
	struct box *box;
	const css_computed_style *child_parent = parent_style;
	bool ok = true;

	if (depth > 512)
		return false;
	if (dom_node_get_node_type(n, &type) != DOM_NO_ERR ||
			type != DOM_ELEMENT_NODE)
		return true;

	box = box_for_node(n);
	if (box != NULL && box->styles != NULL && box->style != NULL) {
		css_select_results *nr;
		struct restyle_entry *e;
		int i;

		if (st->n >= RESTYLE_MAX)
			return false;

		/* An inline split by a block has its text and inline end in
		 * another inline container, which the sibling walk in
		 * restyle_apply_list never reaches; they would keep the old
		 * (freed) style, so rebuild instead. */
		if (box->type == BOX_INLINE && box->inline_end != NULL &&
				box->inline_end->parent != box->parent)
			return false;

		(void) nscss_reset_node_data(n);
		nr = box_get_style(c, parent_style,
				box_is_root(n) ? NULL : root_style, n);
		if (nr == NULL)
			return false;

		for (i = 0; i < 5; i++) {
			const css_computed_style *o =
					box->styles->styles[restyle_pe[i]];
			const css_computed_style *w = nr->styles[restyle_pe[i]];

			if ((o == NULL) != (w == NULL) || (o != NULL &&
					!css_computed_style_equal_but_paint(
					o, w))) {
				css_select_results_destroy(nr);
				return false;
			}
		}

		e = &st->e[st->n++];
		e->box = box;
		e->nr = nr;
		for (i = 0; i < 5; i++)
			e->old[i] = box->styles->styles[restyle_pe[i]];
		child_parent = nr->styles[CSS_PSEUDO_ELEMENT_NONE];
	}

	if (dom_node_get_first_child(n, &child) != DOM_NO_ERR)
		return false;
	while (child != NULL && ok) {
		ok = restyle_collect(c, st, child, child_parent, root_style,
				depth + 1);
		if (dom_node_get_next_sibling(child, &next) != DOM_NO_ERR)
			next = NULL;
		dom_node_unref(child);
		child = next;
	}
	if (child != NULL)
		dom_node_unref(child);
	return ok;
}


/** Add a box's area, with room for outlines and shadows, to the redraw */
static void restyle_dirty(struct restyle_state *st, struct box *b)
{
	int x, y;
	int x0, y0, x1, y1;

	box_coords(b, &x, &y);
	x0 = x - b->border[LEFT].width - 16;
	y0 = y - b->border[TOP].width - 16;
	x1 = x + b->padding[LEFT] + b->width + b->padding[RIGHT] +
			b->border[RIGHT].width + 16;
	y1 = y + b->padding[TOP] + b->height + b->padding[BOTTOM] +
			b->border[BOTTOM].width + 16;
	if (st->x1 <= st->x0) {
		st->x0 = x0;
		st->y0 = y0;
		st->x1 = x1;
		st->y1 = y1;
		return;
	}
	if (x0 < st->x0)
		st->x0 = x0;
	if (y0 < st->y0)
		st->y0 = y0;
	if (x1 > st->x1)
		st->x1 = x1;
	if (y1 > st->y1)
		st->y1 = y1;
}


/** The new style for a box that shares the owner's old style */
static css_computed_style *restyle_map(const struct restyle_entry *owner,
		css_computed_style *style)
{
	int i;

	if (owner == NULL)
		return style;
	for (i = 0; i < 5; i++) {
		if (style == owner->old[i])
			return owner->nr->styles[restyle_pe[i]];
	}
	return style;
}

static void restyle_apply_list(struct restyle_state *st, struct box *first,
		struct box *last, struct restyle_entry *owner);

/** Point a box, and the boxes under it, at their new styles */
static void restyle_apply_box(struct restyle_state *st, struct box *b,
		struct restyle_entry *owner)
{
	struct restyle_entry *own = NULL;

	if (b->styles != NULL)
		own = restyle_find(st, b);
	if (own != NULL) {
		if (b->fl_normal != NULL) {
			/* on the first line: keep its first-line style (it
			 * is re-derived at the next layout) */
			b->fl_normal = own->nr->styles[CSS_PSEUDO_ELEMENT_NONE];
			b->fl_parent = NULL;
		} else {
			b->style = own->nr->styles[CSS_PSEUDO_ELEMENT_NONE];
		}
		owner = own;
	} else if (!(b->flags & STYLE_OWNED) && b->style != NULL) {
		b->style = restyle_map(owner, b->style);
		if (b->fl_normal != NULL)
			b->fl_normal = restyle_map(owner, b->fl_normal);
	}
	restyle_dirty(st, b);

	if (b->list_marker != NULL)
		restyle_apply_box(st, b->list_marker, owner);
	if (b->children != NULL)
		restyle_apply_list(st, b->children, NULL, owner);
}

/**
 * Restyle the sibling boxes from first to last (or the end). Text and
 * inline ends inside an inline element are its siblings, so open inlines
 * are tracked to know whose style they share.
 */
static void restyle_apply_list(struct restyle_state *st, struct box *first,
		struct box *last, struct restyle_entry *owner)
{
	struct restyle_entry *open[64];
	int top = 0;
	struct box *b;

	for (b = first; b != NULL; b = b->next) {
		struct restyle_entry *cur = (top > 0) ? open[top - 1] : owner;

		if (b->type == BOX_INLINE_END) {
			if (!(b->flags & STYLE_OWNED) && b->style != NULL)
				b->style = restyle_map(cur, b->style);
			if (top > 0 && open[top - 1]->box->inline_end == b)
				top--;
		} else {
			restyle_apply_box(st, b, cur);
			if (b->type == BOX_INLINE && b->inline_end != NULL &&
					b->styles != NULL) {
				struct restyle_entry *e = restyle_find(st, b);

				if (e != NULL && top < 64)
					open[top++] = e;
			}
		}
		if (b == last)
			break;
	}
}


/* exported function documented in html/box_construct.h */
bool html_restyle_in_place(html_content *c, dom_node *node)
{
	struct restyle_state st;
	struct box *box;
	struct box *root_box = NULL;
	dom_node *root = NULL;
	struct box_construct_props props;
	const css_computed_style *root_style = NULL;
	unsigned int i;
	bool ok;

	if (!html_reconvert_tree_stable(c) || c->reconvert_pending ||
			c->select_ctx == NULL)
		return false;

	box = box_for_node(node);
	if (box == NULL || box->styles == NULL || box->style == NULL) {
		/* no box (display: contents or none): rebuild */
		return false;
	}

	if (dom_document_get_document_element(c->document,
			(void *) &root) == DOM_NO_ERR && root != NULL) {
		root_box = box_for_node(root);
		if (root_box != NULL)
			root_style = root_box->style;
		dom_node_unref(root);
	}

	box_extract_properties(node, &props);

	memset(&st, 0, sizeof(st));
	st.e = malloc(RESTYLE_MAX * sizeof(*st.e));
	if (st.e == NULL)
		return false;

	ok = restyle_collect(c, &st, node, props.parent_style, root_style, 0);
	if (ok && st.n == 0)
		ok = false;
	if (ok) {
		st.size = 16;
		while (st.size < st.n * 2)
			st.size *= 2;
		st.hash = calloc(st.size, sizeof(*st.hash));
		ok = (st.hash != NULL);
	}
	if (!ok) {
		for (i = 0; i < st.n; i++)
			css_select_results_destroy(st.e[i].nr);
		free(st.e);
		return false;
	}
	for (i = 0; i < st.n; i++) {
		unsigned int h = restyle_slot(st.e[i].box, st.size);

		while (st.hash[h] != 0)
			h = (h + 1) & (st.size - 1);
		st.hash[h] = i + 1;
	}

	/* An inline element's text and inline end are its siblings */
	if (box->type == BOX_INLINE && box->inline_end != NULL)
		restyle_apply_list(&st, box, box->inline_end, NULL);
	else
		restyle_apply_box(&st, box, NULL);

	for (i = 0; i < st.n; i++) {
		css_select_results *old = st.e[i].box->styles;

		if (c->unit_len_ctx.root_style == st.e[i].old[0])
			c->unit_len_ctx.root_style = st.e[i].nr->styles[
					CSS_PSEUDO_ELEMENT_NONE];
		st.e[i].box->styles = st.e[i].nr;
		css_select_results_destroy(old);
	}

	if (st.x1 > st.x0)
		content__request_redraw(&c->base, st.x0, st.y0,
				st.x1 - st.x0, st.y1 - st.y0);

	free(st.hash);
	free(st.e);
	return true;
}
