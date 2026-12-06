/*
 * Copyright 2026 The NetSurf legacy-Windows port contributors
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
 * Rebuilding an HTML document's box tree after scripts change its DOM.
 *
 * NetSurf builds a document's box tree once, from the DOM as the parser
 * left it. Scripts that change the DOM afterwards (the QuickJS binding)
 * mark the content; once the script task ends, or when a script reads
 * geometry, the box tree is rebuilt from the live DOM in one go and laid
 * out again. This is the job MacSurf's "reconvert" did; the design follows
 * it, written against mainline's box construction:
 *
 * - The rebuild is synchronous (dom_to_box_now), so the old tree is
 *   replaced at once and never shown half built.
 * - libcss's per-element cache is dropped first (nscss_reset_node_data):
 *   it shares styles between elements, and would hand the new tree styles
 *   that belong to the old one.
 * - Objects (images) already fetched are adopted by the new boxes with the
 *   same URL, not fetched again (html_object_reconvert_begin/_end).
 * - Form controls are kept: the new boxes find them by DOM node, with
 *   their text widgets and what the user typed.
 * - What else points into the old tree is cleared or moved across: the
 *   DOM nodes' box pointers, focus, selection, text search, image maps.
 *
 * - Iframes: the browser window's iframe windows move to the new boxes of
 *   their elements; iframes the script added get windows and are fetched,
 *   removed ones are closed, and one whose src changed is fetched again
 *   (browser_window_update_iframes).
 *
 * Not rebuilt: framesets and objects that are HTML documents, whose
 * browser windows are tied to their boxes. Their pages keep the box tree
 * they were built with, as before.
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <dom/dom.h>
#include <nsutils/time.h>

#include "utils/log.h"
#include "utils/corestrings.h"
#include "utils/talloc.h"
#include "netsurf/misc.h"
#include "netsurf/content.h"
#include "desktop/gui_internal.h"
#include "desktop/selection.h"
#include "desktop/frames.h"
#include "content/content.h"
#include "content/content_protected.h"
#include "content/textsearch.h"
#include "css/select.h"
#include "javascript/js.h"

#include "html/html.h"
#include "html/private.h"
#include "html/box.h"
#include "html/box_construct.h"
#include "html/object.h"
#include "html/imagemap.h"
#include "html/form_internal.h"

/* javascript/quickjs/longboard_qjs.h (port): counts a DOM change made by the
 * running script task, whose end then asks for the rebuild */
void macsurf_js_note_dom_mutation(void);

/** How long after an unfinished task's DOM change to rebuild anyway (ms) */
#define RECONVERT_IDLE_MS 100

/** How long to wait when a rebuild cannot run yet (ms) */
#define RECONVERT_RETRY_MS 100

/** Deepest DOM nesting the walks below follow */
#define RECONVERT_MAX_DEPTH 1024

/** Most contents handled by one scheduler callback */
#define RECONVERT_BATCH 16

/** Live html contents */
static html_content *live_list = NULL;

/** Bumped whenever an html content comes or goes */
unsigned long html_reconvert_epoch = 0;

/** Callers that hold box pointers while scripts run (html_reconvert_hold) */
static int reconvert_holds = 0;

/** The scheduler callback is outstanding */
static bool reconvert_scheduled = false;

/** Outcome of the rebuild's box construction */
static bool reconvert_built = false;

enum reconvert_result {
	RECONVERT_DONE,		/**< rebuilt, or nothing to rebuild */
	RECONVERT_LATER		/**< cannot run yet; still pending */
};

static void reconvert_callback(void *p);


/* exported function documented in html/private.h */
void html_reconvert_register(html_content *htmlc)
{
	htmlc->live_next = live_list;
	live_list = htmlc;
	html_reconvert_epoch++;
}


/* exported function documented in html/private.h */
void html_reconvert_unregister(html_content *htmlc)
{
	html_content **pp;

	for (pp = &live_list; *pp != NULL; pp = &(*pp)->live_next) {
		if (*pp == htmlc) {
			*pp = htmlc->live_next;
			break;
		}
	}
	htmlc->live_next = NULL;
	htmlc->reconvert_pending = false;
	html_reconvert_epoch++;
}


/* exported function documented in html/private.h */
bool html_reconvert_is_live(const struct content *c)
{
	html_content *h;

	for (h = live_list; h != NULL; h = h->live_next) {
		if (&h->base == c)
			return true;
	}
	return false;
}


/* exported function documented in html/private.h */
void html_reconvert_hold(bool hold)
{
	if (hold) {
		reconvert_holds++;
	} else if (reconvert_holds > 0) {
		reconvert_holds--;
	}
}


/**
 * Ask for the scheduler callback in \a ms, or sooner if it is already due.
 */
static void reconvert_schedule(int ms, bool sooner)
{
	if (reconvert_scheduled && !sooner)
		return;
	reconvert_scheduled = true;
	guit->misc->schedule(ms, reconvert_callback, NULL);
}


/* exported function documented in html/private.h */
void html_reconvert_mark(html_content *htmlc)
{
	htmlc->reconvert_pending = true;
	/* normally the end of the script task schedules the rebuild (port:
	 * counting the change is what makes the task's end do so; nothing
	 * did, so every script change waited RECONVERT_IDLE_MS, and an
	 * iframe added by a message handler started 100 ms late); this
	 * covers a change made outside one */
	macsurf_js_note_dom_mutation();
	reconvert_schedule(RECONVERT_IDLE_MS, false);
}


/* exported function documented in html/private.h */
void html_reconvert_task_done(void)
{
	html_content *h;

	for (h = live_list; h != NULL; h = h->live_next) {
		if (h->reconvert_pending) {
			reconvert_schedule(0, true);
			return;
		}
	}
}


/* exported function documented in html/private.h */
bool html_reconvert_tree_stable(html_content *htmlc)
{
	content_status status = content__get_status(&htmlc->base);

	return (status == CONTENT_STATUS_READY ||
			status == CONTENT_STATUS_DONE) &&
		htmlc->layout != NULL &&
		htmlc->reflowing == false &&
		htmlc->reconverting == false &&
		htmlc->box_conversion_context == NULL;
}


/* legacy-Windows port: shadow DOM. Call f on each child of node's shadow
 * root, if it has one: the box tree draws shadow trees, so their nodes
 * hold styles and box pointers too, and the DOM child walks below would
 * never reach them (their boxes outlived the old tree: a use after free
 * in layout on archive.org). */
static void reconvert_shadow_children(dom_node *node, int depth,
		void (*f)(dom_node *, int))
{
	dom_node *root = box_shadow_root(node);
	dom_node *child = NULL;
	dom_node *next = NULL;

	if (root == NULL || dom_node_get_first_child(root, &child) != DOM_NO_ERR)
		return;
	while (child != NULL) {
		f(child, depth + 1);
		if (dom_node_get_next_sibling(child, &next) != DOM_NO_ERR)
			next = NULL;
		dom_node_unref(child);
		child = next;
	}
}


/**
 * Drop libcss's cached node data and the box pointer on every element at
 * or under \a node, so the rebuild starts as a first build does. Box
 * construction takes a node's box pointer to mean it made a box for the
 * node this time (next_node, box_construct_element_after): an element
 * that gets none now (display: none since) would otherwise hand on its
 * old box, and a new inline end would point at it once the old tree is
 * freed. A rollback points the nodes back (reconvert_walk_old).
 */
static void reconvert_reset_css(dom_node *node, int depth)
{
	dom_node_type type;
	dom_node *child = NULL;
	dom_node *next = NULL;
	void *old = NULL;

	if (depth > RECONVERT_MAX_DEPTH)
		return;

	if (dom_node_get_node_type(node, &type) != DOM_NO_ERR ||
			type != DOM_ELEMENT_NODE)
		return;

	(void) nscss_reset_node_data(node);
	(void) dom_node_set_user_data(node,
			corestring_dom___ns_key_box_node_data, NULL, NULL, &old);

	reconvert_shadow_children(node, depth, reconvert_reset_css);
	if (dom_node_get_first_child(node, &child) != DOM_NO_ERR)
		return;
	while (child != NULL) {
		reconvert_reset_css(child, depth + 1);
		if (dom_node_get_next_sibling(child, &next) != DOM_NO_ERR)
			next = NULL;
		dom_node_unref(child);
		child = next;
	}
}


/**
 * Clear the box pointer of every element at or under \a node: after a
 * failed rebuild they may point into the tree being thrown away.
 */
static void reconvert_clear_node_boxes(dom_node *node, int depth)
{
	dom_node_type type;
	dom_node *child = NULL;
	dom_node *next = NULL;
	void *old = NULL;

	if (depth > RECONVERT_MAX_DEPTH)
		return;

	if (dom_node_get_node_type(node, &type) != DOM_NO_ERR ||
			type != DOM_ELEMENT_NODE)
		return;

	(void) dom_node_set_user_data(node,
			corestring_dom___ns_key_box_node_data, NULL, NULL,
			&old);

	reconvert_shadow_children(node, depth, reconvert_clear_node_boxes);
	if (dom_node_get_first_child(node, &child) != DOM_NO_ERR)
		return;
	while (child != NULL) {
		reconvert_clear_node_boxes(child, depth + 1);
		if (dom_node_get_next_sibling(child, &next) != DOM_NO_ERR)
			next = NULL;
		dom_node_unref(child);
		child = next;
	}
}


/** The next box after \a b in a depth-first walk of the tree under \a root */
static struct box *reconvert_next_box(struct box *b, struct box *root)
{
	if (b->children != NULL)
		return b->children;
	while (b != root && b->next == NULL)
		b = b->parent;
	if (b == root)
		return NULL;
	return b->next;
}


/**
 * Visit one box of the old tree and its list marker.
 *
 * \param b        The box
 * \param restore  true: point its node and control back at it (rollback);
 *                 false: clear its node's pointer if still at it (success)
 */
static void reconvert_visit_old(struct box *b, bool restore)
{
	struct box *v = b;
	void *old = NULL;
	int i;

	for (i = 0; i < 2 && v != NULL; i++, v = b->list_marker) {
		if (v->node != NULL) {
			if (restore) {
				(void) dom_node_set_user_data(v->node,
					corestring_dom___ns_key_box_node_data,
					v, NULL, &old);
			} else if (box_for_node(v->node) == v) {
				(void) dom_node_set_user_data(v->node,
					corestring_dom___ns_key_box_node_data,
					NULL, NULL, &old);
			}
		}
		if (restore && v->gadget != NULL) {
			v->gadget->box = v;
		}
	}
}


/** Visit every box in the old tree (see reconvert_visit_old) */
static void reconvert_walk_old(struct box *root, bool restore)
{
	struct box *b;

	for (b = root; b != NULL; b = reconvert_next_box(b, root)) {
		reconvert_visit_old(b, restore);
	}
}


/** Detach every form control from its box */
static void reconvert_detach_controls(html_content *c)
{
	struct form *f;
	struct form_control *ctl;

	for (f = c->forms; f != NULL; f = f->prev) {
		for (ctl = f->controls; ctl != NULL; ctl = ctl->next) {
			ctl->box = NULL;
		}
	}
	for (ctl = c->loose_controls; ctl != NULL; ctl = ctl->next) {
		ctl->box = NULL;
	}
}


/**
 * The box that now stands for an old textarea box: its control's new box.
 */
static struct box *reconvert_textarea_box(struct box *old)
{
	if (old == NULL || old->gadget == NULL)
		return NULL;
	return old->gadget->box;
}


/** dom_to_box_now's completion callback */
static void reconvert_built_cb(html_content *c, bool success)
{
	c->box_conversion_context = NULL;
	reconvert_built = success;
}


/**
 * Rebuild the box tree of \a c from its DOM, and lay it out.
 *
 * \return true if the new tree replaced the old one
 */
static bool html_reconvert(html_content *c)
{
	dom_node *html = NULL;
	int *old_bctx;
	struct box *old_layout;
	struct content_html_iframe *old_iframe;
	struct box *nb;
	uint64_t t0 = 0;
	uint64_t t1 = 0;
	nserror err;

	if (dom_document_get_document_element(c->document,
			(void *) &html) != DOM_NO_ERR || html == NULL) {
		return false;
	}

	nsu_getmonotonic_ms(&t0);
	c->reconverting = true;
	c->reconvert_pending = false;

	/* What points into the old tree and cannot follow it across */
	if (c->selection_type == HTML_SELECTION_SELF) {
		selection_clear(c->sel, false);
	} else if (c->selection_type == HTML_SELECTION_CONTENT) {
		c->selection_type = HTML_SELECTION_NONE;
		c->selection_owner.none = true;
	}
	if (c->focus_type == HTML_FOCUS_CONTENT) {
		c->focus_type = HTML_FOCUS_SELF;
		c->focus_owner.self = true;
	}
	free(c->base.textsearch.string);
	c->base.textsearch.string = NULL;
	if (c->base.textsearch.context != NULL) {
		content_textsearch_destroy(c->base.textsearch.context);
		c->base.textsearch.context = NULL;
	}
	imagemap_destroy(c);

	/* Styles are selected afresh; the root style belongs to the old
	 * tree (html_reformat sets it from the new one) */
	reconvert_reset_css(html, 0);
	c->unit_len_ctx.root_style = NULL;

	reconvert_detach_controls(c);
	html_object_reconvert_begin(c);

	old_bctx = c->bctx;
	old_layout = c->layout;
	old_iframe = c->iframe;
	c->bctx = NULL;
	c->layout = NULL;
	c->iframe = NULL;	/* the build lists the iframes afresh */

	reconvert_built = false;
	err = dom_to_box_now(html, c, reconvert_built_cb);
	if (err != NSERROR_OK) {
		reconvert_built = false;
	}

	if (reconvert_built == false) {
		NSLOG(netsurf, INFO, ("box tree rebuild failed (%p)", c));

		/* nodes the failed build reached point into its tree */
		reconvert_clear_node_boxes(html, 0);
		dom_node_unref(html);

		if (c->bctx != NULL) {
			talloc_free(c->bctx);
		}
		c->iframe = old_iframe;
		c->bctx = old_bctx;
		c->layout = old_layout;
		reconvert_walk_old(old_layout, true);
		html_object_reconvert_end(c, false);
		(void) imagemap_extract(c);
		c->unit_len_ctx.root_style = old_layout->style;
		c->reconverting = false;
		return false;
	}
	dom_node_unref(html);

	/* Owners that move to the control's new box */
	if (c->focus_type == HTML_FOCUS_TEXTAREA) {
		nb = reconvert_textarea_box(c->focus_owner.textarea);
		if (nb != NULL) {
			c->focus_owner.textarea = nb;
		} else {
			c->focus_type = HTML_FOCUS_SELF;
			c->focus_owner.self = true;
		}
	}
	if (c->selection_type == HTML_SELECTION_TEXTAREA) {
		nb = reconvert_textarea_box(c->selection_owner.textarea);
		if (nb != NULL) {
			c->selection_owner.textarea = nb;
		} else {
			c->selection_type = HTML_SELECTION_NONE;
			c->selection_owner.none = true;
		}
	}

	/* Nodes no longer in the tree (removed by the script) still point
	 * at their old boxes */
	reconvert_walk_old(old_layout, false);

	html_object_reconvert_end(c, true);
	(void) imagemap_extract(c);

	/* Iframe windows follow their elements to the new boxes (before
	 * the old ones go, and before layout positions them) */
	if (c->bw != NULL) {
		(void) browser_window_update_iframes(c->bw);
	}

	talloc_free(old_bctx);
	c->reconverting = false;

	/* Lay out the new tree; the browser window redraws on the
	 * reformat message */
	content__reformat(&c->base, false, c->base.available_width,
			c->base.available_height);

	/* Bound the cost on slow machines: the next scheduled rebuild waits
	 * at least twice as long as this one took */
	nsu_getmonotonic_ms(&t1);
	c->reconvert_due = t1 + (t1 - t0) * 2;

	NSLOG(netsurf, INFO, ("box tree rebuilt (%p) in %u ms", c,
			(unsigned int) (t1 - t0)));
	return true;
}


/** Whether \a c's page is one this file can rebuild */
static bool reconvert_supported(html_content *c)
{
	struct content_html_object *o;

	if (c->frameset != NULL)
		return false;

	for (o = c->object_list; o != NULL; o = o->next) {
		if (o->content != NULL &&
				content_get_type(o->content) == CONTENT_HTML)
			return false;
	}
	return true;
}


/**
 * Rebuild \a c's box tree if it is pending and can be.
 *
 * \param c         The content
 * \param now       The time (ms)
 * \param throttle  Whether to wait for c->reconvert_due
 * \param wait      Updated with how long to wait (ms) on RECONVERT_LATER
 */
static enum reconvert_result
reconvert_try(html_content *c, uint64_t now, bool throttle, int *wait)
{
	content_status status;

	if (c->reconvert_pending == false)
		return RECONVERT_DONE;

	status = content__get_status(&c->base);
	if (status == CONTENT_STATUS_LOADING) {
		if (c->box_conversion_context != NULL) {
			/* the initial build is running and may have passed
			 * the change: rebuild once it is done */
			*wait = RECONVERT_RETRY_MS;
			return RECONVERT_LATER;
		}
		/* the initial build, still to come, will see it */
		c->reconvert_pending = false;
		return RECONVERT_DONE;
	}

	if ((status != CONTENT_STATUS_READY &&
			status != CONTENT_STATUS_DONE) ||
			c->aborted || c->layout == NULL ||
			c->select_ctx == NULL || !reconvert_supported(c)) {
		c->reconvert_pending = false;
		return RECONVERT_DONE;
	}

	if (c->reflowing || c->reconverting || c->base.locked ||
			c->box_conversion_context != NULL ||
			c->drag_type != HTML_DRAG_NONE ||
			c->visible_select_menu != NULL) {
		*wait = RECONVERT_RETRY_MS;
		return RECONVERT_LATER;
	}

	if (throttle && now < c->reconvert_due) {
		*wait = (int) (c->reconvert_due - now);
		return RECONVERT_LATER;
	}

	(void) html_reconvert(c);
	/* failed or not, the change has been dealt with */
	c->reconvert_pending = false;
	return RECONVERT_DONE;
}


/* exported function documented in html/private.h */
bool html_reconvert_flush(html_content *htmlc)
{
	int wait = 0;
	uint64_t now = 0;

	if (htmlc->reconvert_pending == false)
		return true;

	if (reconvert_holds > 0) {
		/* the caller holds box pointers: the scheduled rebuild
		 * will do it */
		return false;
	}

	nsu_getmonotonic_ms(&now);
	return reconvert_try(htmlc, now, false, &wait) == RECONVERT_DONE;
}


/**
 * Scheduler callback: rebuild what is pending, then deliver the
 * MutationObserver records the changes queued.
 */
static void reconvert_callback(void *p)
{
	html_content *batch[RECONVERT_BATCH];
	html_content *h;
	int n = 0;
	int i;
	int wait;
	int next_wait = -1;
	uint64_t now = 0;

	reconvert_scheduled = false;

	for (h = live_list; h != NULL && n < RECONVERT_BATCH;
			h = h->live_next) {
		if (h->reconvert_pending) {
			batch[n++] = h;
		}
	}

	for (i = 0; i < n; i++) {
		h = batch[i];
		/* scripts run below; a content may have gone meanwhile */
		if (!html_reconvert_is_live(&h->base))
			continue;

		nsu_getmonotonic_ms(&now);
		wait = 0;
		if (reconvert_try(h, now, true, &wait) == RECONVERT_LATER) {
			if (next_wait < 0 || wait < next_wait)
				next_wait = wait;
		}

		if (html_reconvert_is_live(&h->base) && h->jsthread != NULL) {
			js_fire_mutation_batch(h->jsthread);
		}
	}

	if (next_wait >= 0) {
		reconvert_schedule(next_wait, true);
	} else if (n == RECONVERT_BATCH) {
		reconvert_schedule(0, true);
	}
}
