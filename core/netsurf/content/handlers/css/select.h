/*
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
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

#ifndef NETSURF_CSS_SELECT_H_
#define NETSURF_CSS_SELECT_H_

#include <stdint.h>

#include <dom/dom.h>

#include <libcss/libcss.h>

struct content;
struct nsurl;

/** Probe flags (nscss_dyn_probe_flags): bit k for any test of
 * css_dyn_probe_kind k on the element, bit k + 8 for a test made while
 * styling some other element */
#define NSCSS_DYN_ANY(k) (1u << (k))
#define NSCSS_DYN_OTHER(k) (1u << ((k) + 8))

/**
 * A document's dynamic pseudo-class state (:hover, :active,
 * :focus, :focus-within, :target), and which elements the style sheets test
 * them on. Owned by the html content; the selection handlers read it.
 */
typedef struct nscss_dyn_state
{
	dom_node *hover;	/**< deepest element under the pointer, refed */
	dom_node *active;	/**< element being pressed, refed */
	dom_node *focus;	/**< focused element, refed */
	bool focus_visible;	/**< the focus was moved by keyboard */
	dom_node *fullscreen;	/**< element in fullscreen; compared only */
	lwc_string *target;	/**< the URL fragment, for :target */

	/** Open-addressed table of probed elements (not refed; only
	 * compared against live nodes) */
	struct nscss_dyn_probe *probes;
	unsigned int probes_size;	/**< slots, a power of two */
	unsigned int probes_used;
	unsigned int seen;	/**< every flag recorded, OR'd */
} nscss_dyn_state;

/**
 * Selection context
 */
typedef struct nscss_select_ctx
{
	css_select_ctx *ctx;
	bool quirks;
	struct nsurl *base_url;
	lwc_string *universal;
	const css_computed_style *root_style;
	const css_computed_style *parent_style;
	nscss_dyn_state *dyn;	/**< dynamic state, or NULL for none */
} nscss_select_ctx;

/** Release what a dynamic state holds; it is then empty */
void nscss_dyn_fini(nscss_dyn_state *dyn);

/** The NSCSS_DYN_ flags recorded for an element */
unsigned int nscss_dyn_probe_flags(const nscss_dyn_state *dyn,
		dom_node *node);

css_stylesheet *nscss_create_inline_style(const uint8_t *data, size_t len,
		const char *charset, const char *url, bool allow_quirks);

css_select_results *nscss_get_style(nscss_select_ctx *ctx, dom_node *n,
		const css_media *media,
		const css_unit_ctx *unit_len_ctx,
		const css_stylesheet *inline_style);

css_computed_style *nscss_get_blank_style(nscss_select_ctx *ctx,
		const css_unit_ctx *unit_len_ctx,
		const css_computed_style *parent);


/**
 * Drop an element's cached libcss node data (the bloom filter and partial
 * styles from the last selection), so the next selection for it starts
 * afresh. A box tree rebuild does this to every element first: libcss
 * shares styles between nodes through this cache, and would otherwise hand
 * out styles belonging to the box tree being replaced.
 *
 * \param node  The element
 * \return true if there was cached data to drop
 */
bool nscss_reset_node_data(dom_node *node);

/**
 * Take a node's libcss data off it (to select it again for something
 * else, as ::first-line does) and later put it back, dropping what the
 * other selection left.
 */
void *nscss_detach_node_data(dom_node *node);
void nscss_reattach_node_data(dom_node *node, void *data);

css_error named_ancestor_node(void *pw, void *node,
		const css_qname *qname, void **ancestor);

css_error node_is_visited(void *pw, void *node, bool *match);

#endif
