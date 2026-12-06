/*
 * Copyright 2020 Vincent Sanders <vince@netsurf-browser.org>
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
 * HTML Box tree construction interface.
 *
 * This stage of rendering converts a tree of dom_nodes (produced by libdom)
 * to a tree of struct box. The box tree represents the structure of the
 * document as given by the CSS display and float properties.
 *
 * For example, consider the following HTML:
 * \code
 *   <h1>Example Heading</h1>
 *   <p>Example paragraph <em>with emphasised text</em> etc.</p>       \endcode
 *
 * This would produce approximately the following box tree with default CSS
 * rules:
 * \code
 *   BOX_BLOCK (corresponds to h1)
 *     BOX_INLINE_CONTAINER
 *       BOX_INLINE "Example Heading"
 *   BOX_BLOCK (p)
 *     BOX_INLINE_CONTAINER
 *       BOX_INLINE "Example paragraph "
 *       BOX_INLINE "with emphasised text" (em)
 *       BOX_INLINE "etc."                                             \endcode
 *
 * Note that the em has been collapsed into the INLINE_CONTAINER.
 *
 * If these CSS rules were applied:
 * \code
 *   h1 { display: table-cell }
 *   p { display: table-cell }
 *   em { float: left; width: 5em }                                    \endcode
 *
 * then the box tree would instead look like this:
 * \code
 *   BOX_TABLE
 *     BOX_TABLE_ROW_GROUP
 *       BOX_TABLE_ROW
 *         BOX_TABLE_CELL (h1)
 *           BOX_INLINE_CONTAINER
 *             BOX_INLINE "Example Heading"
 *         BOX_TABLE_CELL (p)
 *           BOX_INLINE_CONTAINER
 *             BOX_INLINE "Example paragraph "
 *             BOX_FLOAT_LEFT (em)
 *               BOX_BLOCK
 *                 BOX_INLINE_CONTAINER
 *                   BOX_INLINE "with emphasised text"
 *             BOX_INLINE "etc."                                       \endcode
 *
 * Here implied boxes have been added and a float is present.
 */

#ifndef NETSURF_HTML_BOX_CONSTRUCT_H
#define NETSURF_HTML_BOX_CONSTRUCT_H

/**
 * Construct a box tree from a dom and html content
 *
 * \param n dom document
 * \param c content of type CONTENT_HTML to construct box tree in
 * \param cb callback to report conversion completion
 * \param box_conversion_context pointer that recives the conversion context
 * \return netsurf error code indicating status of call
 */
nserror dom_to_box(struct dom_node *n, struct html_content *c, box_construct_complete_cb cb, void **box_conversion_context);


/**
 * aborts any ongoing box construction
 */
nserror cancel_dom_to_box(void *box_conversion_context);

/**
 * Construct a box tree from a dom and html content in one go, without
 * yielding to the scheduler: \a cb has been called by the time this
 * returns NSERROR_OK. For rebuilding the box tree of a document that is
 * already displayed (reconvert.c), so the old tree is replaced at once.
 *
 * \param n The dom node to convert
 * \param c The content to convert into a box tree
 * \param cb callback to report conversion completion
 * \return netsurf error code indicating status of call
 */
nserror dom_to_box_now(struct dom_node *n, struct html_content *c,
		box_construct_complete_cb cb);


/**
 * Retrieve the box for a dom node, if there is one
 *
 * \param node The DOM node
 * \return The box if there is one
 */
struct box *box_for_node(struct dom_node *node);

/**
 * An inline element's style re-selected under a ::first-line style.
 *
 * \return a new computed style (the caller owns it), or NULL
 */
struct css_computed_style;
struct css_computed_style *box_first_line_restyle(struct html_content *c,
		struct box *b, const struct css_computed_style *parent);

/**
 * Restyle an element and everything under it in place, after a change of
 * dynamic state (:hover, :active, :focus) that only its own rules test,
 * without rebuilding or laying out the box tree. Applies nothing, and
 * returns false, when a new style differs in more than how it is painted:
 * the caller then rebuilds the tree.
 *
 * \param c     The content
 * \param node  The element
 * \return true if the element's boxes were restyled and redraw requested
 */
bool html_restyle_in_place(struct html_content *c, struct dom_node *node);

/**
 * Extract a URL from a relative link, handling junk like whitespace and
 * attempting to read a real URL from "javascript:" links.
 *
 * \param content html content
 * \param dsrel relative URL text taken from page
 * \param base base for relative URLs
 * \param result updated to target URL on heap, unchanged if extract failed
 * \return true on success, false on memory exhaustion
 */
bool box_extract_link(const struct html_content *content, const struct dom_string *dsrel, struct nsurl *base, struct nsurl **result);

/* shadow DOM (legacy-Windows port): register root (a document fragment)
 * as host's shadow root; the root, or the host of a root, or NULL (not
 * ref'd); a node's parent in the flat tree (ref'd in *out: a shadow
 * root's children have the host, a host's light children their slot). */
void box_shadow_attach(dom_node *host, dom_node *root);
dom_node *box_shadow_root(dom_node *host);
dom_node *box_shadow_host(dom_node *root);
dom_exception box_flat_parent(dom_node *n, dom_node **out);

#endif
