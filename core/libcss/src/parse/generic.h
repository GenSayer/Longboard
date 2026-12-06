/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 *
 * legacy-Windows port: recognised properties.
 *
 * Properties, and values of real properties, that libcss can't compute yet
 * but whose grammar is known.  A declaration that matches its property's
 * grammar (from the CSS specifications, in generic_table.h) is kept on the
 * rule as an inert deferred declaration: the CSSOM sees it, as in a browser
 * that parses but ignores the property, while selection skips it and
 * @supports still says no, so pages keep their fallbacks.
 */

#ifndef css_css__parse_generic_h_
#define css_css__parse_generic_h_

#include <libwapcaplet/libwapcaplet.h>
#include <parserutils/utils/vector.h>

#include <libcss/errors.h>

#include "lex/lex.h"

struct css_language;
struct css_rule;

/** css_deferred_decl.property of an inert (recognised only) declaration */
#define CSS_CP_INERT (-2)

/**
 * Parse a declaration against its recognised grammar
 *
 * \param c         Parsing context
 * \param property  The property's name
 * \param vector    Vector of tokens
 * \param ctx       Pointer to vector iteration context, at the value;
 *                  moved to the end on success
 * \param rule      Rule to add the declaration to
 * \return CSS_OK if kept, CSS_INVALID if the property has no grammar or
 *         the value doesn't match it, CSS_NOMEM on memory exhaustion
 */
css_error css__generic_parse(struct css_language *c,
		const css_token *property, const parserutils_vector *vector,
		int32_t *ctx, struct css_rule *rule);

/** Name of the i'th recognised property that libcss has no parser for,
 * or NULL past the end */
const char *css__generic_extra_name(uint32_t i);

#endif
