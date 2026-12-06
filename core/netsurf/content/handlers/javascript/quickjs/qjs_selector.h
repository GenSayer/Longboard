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
 * port).  Selectors level 4 over libdom: combinators, attribute
 * selectors, the structural and form pseudo-classes, :not, :is, :where
 * and :has.  An invalid selector fails to compile, so the caller can
 * throw a SyntaxError as browsers do (jQuery relies on that to use its
 * own engine for its extensions).
 */

#ifndef NETSURF_QJS_SELECTOR_H
#define NETSURF_QJS_SELECTOR_H

#include <stdbool.h>
#include <dom/dom.h>

struct qsel;

/**
 * Compile a selector list, or find it in a small cache of recent ones.
 * The result stays valid until the next call; don't free it.
 *
 * \return the selector, or NULL if it is invalid
 */
const struct qsel *qsel_get(const char *text);

/**
 * Whether an element matches a selector.
 *
 * \param scope  what :scope matches (NULL: the root element)
 */
bool qsel_match(const struct qsel *s, dom_node *el, dom_node *scope);

#endif
