/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2026 The MacSurf Project.
 *
 * CSS custom properties ("--name") and var().
 *
 * Declarations with no var() in them stay on the bytecode path and cost
 * nothing here.  A "--name" definition, or a declaration that uses var(),
 * can't be compiled when it is parsed, so its value tokens are kept on the
 * rule's css_style as a css_deferred_decl.
 *
 * During selection each rule that matches adds its definitions to the
 * element's environment, and queues its var() declarations.  Once every
 * rule has been cascaded the environment is made final, then the queue is
 * replayed: substitute, run the property's parser, and cascade the result
 * from the position of the rule it came from.
 *
 * An element's environment is kept in its css_node_data, where its
 * children find it, so the client has nothing to do.
 */

#ifndef css_css__parse_custom_properties_h_
#define css_css__parse_custom_properties_h_

#include <libwapcaplet/libwapcaplet.h>
#include <parserutils/utils/vector.h>

#include <libcss/errors.h>

#include "bytecode/bytecode.h"
#include "lex/lex.h"

struct css_style;
struct css_rule;
struct css_language;
struct css_select_state;
struct css_cp_env;

/** A value token that outlives the parser's token buffer. */
typedef struct css_cp_token {
	uint16_t type;		/**< css_token_type */
	lwc_string *idata;	/**< Interned text, ref-owned, or NULL */
} css_cp_token;

/** A declaration held on a rule until selection. */
typedef struct css_deferred_decl {
	lwc_string *name;	/**< "--name" if a definition, else NULL */
	int32_t property;	/**< Otherwise, index of the property */
	css_cp_token *tokens;	/**< Value tokens */
	uint32_t n_tokens;
	uint8_t important;	/**< Definition was !important */
	uint8_t anim;		/**< legacy-Windows port: an inert
				 * animation / animation-name: 1 an
				 * animation, 2 none (select.c) */

	/* The compiled result for the last environment it was resolved
	 * against: most elements use the same one, the root's. */
	uint32_t cache_env;	/**< Environment's id; 0 if nothing cached */
	css_code_t *cache_code;	/**< Bytecode; NULL if it was invalid */
	uint32_t cache_used;

	struct css_deferred_decl *next;
} css_deferred_decl;

/** A queued var() declaration: where its rule sat in the cascade. */
typedef struct css_cp_pending {
	const css_deferred_decl *dd;
	struct css_stylesheet *sheet;
	void *computed;		/**< css_computed_style to populate */
	uint32_t specificity;
	uint32_t seq;		/**< Rule's position in the cascade */
	uint8_t origin;
	uint8_t pseudo;
} css_cp_pending;

/** Is this declaration's name a custom property's? */
bool css__cp_is_custom_name(const css_token *property);

/** Is there a var() in the rest of the vector? */
bool css__cp_value_has_var(const parserutils_vector *vector, int32_t ctx);

/**
 * Keep a declaration's value tokens on the rule
 *
 * \param c         Parsing context
 * \param property  Custom property's name, or NULL
 * \param index     Otherwise, index of the property
 * \param vector    Vector of tokens to process
 * \param ctx       Pointer to vector iteration context; moved to the end
 * \param rule      Rule the declaration is in
 * \return CSS_OK on success, CSS_NOMEM on memory exhaustion.
 */
css_error css__cp_capture(struct css_language *c, const css_token *property,
		int32_t index, const parserutils_vector *vector, int32_t *ctx,
		struct css_rule *rule);

void css__deferred_decl_list_destroy(css_deferred_decl *head);

struct css_cp_env *css__cp_env_ref(struct css_cp_env *env);
void css__cp_env_unref(struct css_cp_env *env);

/**
 * Take a matched rule's definitions and queue its var() declarations
 */
css_error css__cp_cascade_rule(const struct css_style *style,
		struct css_select_state *state);

/**
 * With every rule cascaded, finish the element's environment and apply
 * the queued declarations.
 */
css_error css__cp_finish(struct css_select_state *state);

/** Release what selection held, whether it finished or not. */
void css__cp_state_finalise(struct css_select_state *state);

#endif
