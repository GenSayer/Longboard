/*
 * This file is part of LibCSS.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2026 The MacSurf Project.
 *
 * CSS custom properties ("--name") and var().  See custom_properties.h.
 *
 * MacSurf 2.3's design, with these changes: the environment lives in
 * css_node_data rather than being threaded through the client, so inline
 * definitions need no document-wide table; resolved bytecode is cached per
 * declaration and environment; and a resolved declaration keeps its place
 * among rules of equal specificity.
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "stylesheet.h"
#include "bytecode/opcodes.h"
#include "parse/custom_properties.h"
#include "parse/generic.h"
#include "parse/important.h"
#include "parse/language.h"
#include "parse/propstrings.h"
#include "parse/properties/properties.h"
#include "parse/properties/utils.h"
#include "select/dispatch.h"
#include "select/select.h"

/* Beyond this a chain of references is taken to be a cycle. */
#define CP_MAX_DEPTH 16

/** One custom property in force for an element. */
typedef struct css_cp_binding {
	lwc_string *name;	/**< Ref-owned */
	const css_cp_token *raw; /**< Borrowed from the sheet, until final */
	uint32_t n_raw;
	css_cp_token *tokens;	/**< Substituted value, owned */
	uint32_t n_tokens;
	uint32_t specificity;
	uint32_t seq;
	uint8_t origin;
	uint8_t important;
	uint8_t invalid;	/**< Unresolvable: reads as absent */
} css_cp_binding;

/** The custom properties an element defines, over those it inherits. */
struct css_cp_env {
	css_cp_binding *items;
	uint32_t used;
	uint32_t allocated;
	uint32_t refcount;
	uint32_t id;		/**< Unique: a pointer could be reused */
	struct css_cp_env *inherited;
};

/** Pointers to the tokens of a value being substituted. */
typedef struct cp_scratch {
	const css_cp_token **items;
	uint32_t used;
	uint32_t allocated;
} cp_scratch;

static void cp_tokens_destroy(css_cp_token *tokens, uint32_t n)
{
	uint32_t i;

	if (tokens == NULL)
		return;

	for (i = 0; i < n; i++) {
		if (tokens[i].idata != NULL)
			lwc_string_unref(tokens[i].idata);
	}

	free(tokens);
}

static bool cp_token_is_char(const css_cp_token *t, char ch)
{
	return t->type == CSS_TOKEN_CHAR && t->idata != NULL &&
			lwc_string_length(t->idata) == 1 &&
			lwc_string_data(t->idata)[0] == ch;
}

static bool cp_is_var_name(lwc_string *s)
{
	const char *d;

	if (s == NULL || lwc_string_length(s) != 3)
		return false;

	d = lwc_string_data(s);

	return (d[0] == 'v' || d[0] == 'V') && (d[1] == 'a' || d[1] == 'A') &&
			(d[2] == 'r' || d[2] == 'R');
}

bool css__cp_is_custom_name(const css_token *property)
{
	const char *s;

	if (property == NULL || property->type != CSS_TOKEN_IDENT ||
			property->idata == NULL ||
			lwc_string_length(property->idata) < 3)
		return false;

	s = lwc_string_data(property->idata);

	return s[0] == '-' && s[1] == '-';
}

bool css__cp_value_has_var(const parserutils_vector *vector, int32_t ctx)
{
	const css_token *token;

	while ((token = parserutils_vector_peek(vector, ctx)) != NULL) {
		if (token->type == CSS_TOKEN_FUNCTION &&
				cp_is_var_name(token->idata))
			return true;
		ctx++;
	}

	return false;
}

/* Remove a trailing !important, and whitespace at either end. */
static void cp_trim_value(css_cp_token *tokens, uint32_t *start, uint32_t *n,
		uint8_t *important)
{
	uint32_t end = *n;
	uint32_t i;

	*important = 0;

	while (end > 0 && tokens[end - 1].type == CSS_TOKEN_S)
		end--;

	if (end >= 2 && tokens[end - 1].type == CSS_TOKEN_IDENT) {
		const char *d = lwc_string_data(tokens[end - 1].idata);
		size_t len = lwc_string_length(tokens[end - 1].idata);
		static const char imp[] = "important";

		if (len == 9) {
			for (i = 0; i < 9; i++) {
				char ch = d[i];

				if (ch >= 'A' && ch <= 'Z')
					ch += 'a' - 'A';
				if (ch != imp[i])
					break;
			}

			if (i == 9) {
				i = end - 1;
				while (i > 0 && tokens[i - 1].type ==
						CSS_TOKEN_S)
					i--;
				if (i > 0 && cp_token_is_char(&tokens[i - 1],
						'!')) {
					end = i - 1;
					*important = 1;
					while (end > 0 && tokens[end - 1].type
							== CSS_TOKEN_S)
						end--;
				}
			}
		}
	}

	i = 0;
	while (i < end && tokens[i].type == CSS_TOKEN_S)
		i++;

	*start = i;
	*n = end - i;
}

css_error css__cp_capture(css_language *c, const css_token *property,
		int32_t index, const parserutils_vector *vector, int32_t *ctx,
		css_rule *rule)
{
	int32_t start_ctx = *ctx;
	const css_token *token;
	css_deferred_decl *dd;
	css_style *style = NULL;
	css_cp_token *tokens = NULL;
	uint32_t total;
	uint32_t count;
	uint32_t i;
	uint32_t start = 0;
	uint8_t important = 0;
	css_error error;

	while (parserutils_vector_iterate(vector, ctx) != NULL)
		;

	dd = calloc(1, sizeof(css_deferred_decl));
	if (dd == NULL)
		return CSS_NOMEM;

	dd->name = (property != NULL) ? lwc_string_ref(property->idata) : NULL;
	dd->property = index;

	total = (uint32_t)(*ctx - start_ctx);
	count = total;

	if (total > 0) {
		tokens = malloc(total * sizeof(css_cp_token));
		if (tokens == NULL) {
			css__deferred_decl_list_destroy(dd);
			return CSS_NOMEM;
		}

		for (i = 0; i < total; i++) {
			token = parserutils_vector_peek(vector, start_ctx + i);
			tokens[i].type = (uint16_t)token->type;
			tokens[i].idata = (token->idata != NULL) ?
					lwc_string_ref(token->idata) : NULL;
		}

		cp_trim_value(tokens, &start, &count, &important);

		/* Keep only the value */
		for (i = 0; i < total; i++) {
			if ((i < start || i >= start + count) &&
					tokens[i].idata != NULL) {
				lwc_string_unref(tokens[i].idata);
			}
		}
		memmove(tokens, tokens + start, count * sizeof(css_cp_token));
	}

	dd->tokens = tokens;
	dd->n_tokens = count;
	dd->important = important;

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

void css__deferred_decl_list_destroy(css_deferred_decl *head)
{
	while (head != NULL) {
		css_deferred_decl *next = head->next;

		if (head->name != NULL)
			lwc_string_unref(head->name);
		cp_tokens_destroy(head->tokens, head->n_tokens);
		free(head->cache_code);
		free(head);
		head = next;
	}
}

/* Environment */

struct css_cp_env *css__cp_env_ref(struct css_cp_env *env)
{
	if (env != NULL)
		env->refcount++;
	return env;
}

void css__cp_env_unref(struct css_cp_env *env)
{
	/* A chain of these is as deep as the document, so no recursion. */
	while (env != NULL) {
		struct css_cp_env *up;
		uint32_t i;

		if (env->refcount > 1) {
			env->refcount--;
			return;
		}

		for (i = 0; i < env->used; i++) {
			lwc_string_unref(env->items[i].name);
			cp_tokens_destroy(env->items[i].tokens,
					env->items[i].n_tokens);
		}

		up = env->inherited;
		free(env->items);
		free(env);
		env = up;
	}
}

/* css__outranks_existing's rules, for a binding: origin and importance,
 * then the later of equal specificity. */
static bool cp_binding_outranked(const css_cp_binding *existing,
		uint8_t origin, uint8_t important, uint32_t specificity)
{
	if (existing->origin < origin) {
		return existing->important == 0 ||
				existing->origin != CSS_ORIGIN_USER;
	}

	if (existing->origin == origin) {
		if (origin == CSS_ORIGIN_UA)
			return specificity >= existing->specificity;
		if (existing->important == 0 && important != 0)
			return true;
		if (existing->important != 0 && important == 0)
			return false;
		return specificity >= existing->specificity;
	}

	return origin == CSS_ORIGIN_USER && important != 0;
}

static css_error cp_env_add(struct css_cp_env **env, css_deferred_decl *dd,
		const css_select_state *state)
{
	static uint32_t next_id = 0;
	struct css_cp_env *e = *env;
	css_cp_binding *b;
	uint32_t i;

	if (e == NULL) {
		e = calloc(1, sizeof(struct css_cp_env));
		if (e == NULL)
			return CSS_NOMEM;
		e->refcount = 1;
		e->id = ++next_id;
		*env = e;
	}

	for (i = 0; i < e->used; i++) {
		b = &e->items[i];
		if (b->name != dd->name)
			continue;

		if (cp_binding_outranked(b, (uint8_t)state->current_origin,
				dd->important, state->current_specificity)) {
			b->raw = dd->tokens;
			b->n_raw = dd->n_tokens;
			b->specificity = state->current_specificity;
			b->origin = (uint8_t)state->current_origin;
			b->important = dd->important;
		}

		return CSS_OK;
	}

	if (e->used == e->allocated) {
		uint32_t size = (e->allocated == 0) ? 8 : e->allocated * 2;
		css_cp_binding *items = realloc(e->items,
				size * sizeof(css_cp_binding));

		if (items == NULL)
			return CSS_NOMEM;

		e->items = items;
		e->allocated = size;
	}

	b = &e->items[e->used++];
	memset(b, 0, sizeof(*b));
	b->name = lwc_string_ref(dd->name);
	b->raw = dd->tokens;
	b->n_raw = dd->n_tokens;
	b->specificity = state->current_specificity;
	b->origin = (uint8_t)state->current_origin;
	b->important = dd->important;

	return CSS_OK;
}

css_error css__cp_cascade_rule(const css_style *style,
		css_select_state *state)
{
	css_deferred_decl *dd;

	for (dd = style->deferred; dd != NULL; dd = dd->next) {
		css_cp_pending *slot;

		/* recognised but not computed (parse/generic.c) */
		if (dd->property == CSS_CP_INERT) {
			if (dd->anim != 0 && state->current_pseudo ==
					CSS_PSEUDO_ELEMENT_NONE)
				state->anim = dd->anim;
			continue;
		}

		if (dd->name != NULL) {
			css_error error = cp_env_add(&state->custom_env, dd,
					state);
			if (error != CSS_OK)
				return error;
			continue;
		}

		if (state->n_pending == state->pending_alloc) {
			uint32_t size = (state->pending_alloc == 0) ?
					16 : state->pending_alloc * 2;
			css_cp_pending *pending = realloc(state->pending,
					size * sizeof(css_cp_pending));

			if (pending == NULL)
				return CSS_NOMEM;

			state->pending = pending;
			state->pending_alloc = size;
		}

		slot = &state->pending[state->n_pending++];
		slot->dd = dd;
		slot->sheet = style->sheet;
		slot->computed = state->computed;
		slot->specificity = state->current_specificity;
		slot->seq = state->rule_seq;
		slot->origin = (uint8_t)state->current_origin;
		slot->pseudo = (uint8_t)state->current_pseudo;
	}

	return CSS_OK;
}

/* The binding for a name, the element's own first. */
static const css_cp_binding *cp_find(const struct css_cp_env *env,
		lwc_string *name)
{
	for (; env != NULL; env = env->inherited) {
		uint32_t i;

		for (i = 0; i < env->used; i++) {
			if (env->items[i].name != name)
				continue;
			/* Invalid still hides what is inherited. */
			return env->items[i].invalid ? NULL : &env->items[i];
		}
	}

	return NULL;
}

static css_error cp_scratch_append(cp_scratch *s, const css_cp_token *t)
{
	if (s->used == s->allocated) {
		uint32_t size = (s->allocated == 0) ? 32 : s->allocated * 2;
		const css_cp_token **items = realloc((void *)s->items,
				size * sizeof(*items));

		if (items == NULL)
			return CSS_NOMEM;

		s->items = items;
		s->allocated = size;
	}

	s->items[s->used++] = t;

	return CSS_OK;
}

/* Copy tokens to out with each var() replaced.  ok is cleared if that
 * can't be done. */
static css_error cp_substitute(const css_cp_token *arr, uint32_t n,
		const struct css_cp_env *env, int depth, cp_scratch *out,
		bool *ok)
{
	css_error error;
	uint32_t i = 0;

	if (depth > CP_MAX_DEPTH) {
		*ok = false;
		return CSS_OK;
	}

	while (i < n) {
		const css_cp_binding *binding;
		lwc_string *name;
		uint32_t close;
		uint32_t fallback;
		uint32_t j;
		int nest = 1;

		if (arr[i].type != CSS_TOKEN_FUNCTION ||
				!cp_is_var_name(arr[i].idata)) {
			error = cp_scratch_append(out, &arr[i]);
			if (error != CSS_OK)
				return error;
			i++;
			continue;
		}

		/* Find the matching bracket */
		for (close = i + 1; close < n; close++) {
			if (arr[close].type == CSS_TOKEN_FUNCTION ||
					cp_token_is_char(&arr[close], '(')) {
				nest++;
			} else if (cp_token_is_char(&arr[close], ')')) {
				nest--;
				if (nest == 0)
					break;
			}
		}
		if (close >= n) {
			*ok = false;
			return CSS_OK;
		}

		/* The name, and maybe a comma and fallback */
		j = i + 1;
		while (j < close && arr[j].type == CSS_TOKEN_S)
			j++;
		if (j >= close || arr[j].type != CSS_TOKEN_IDENT) {
			*ok = false;
			return CSS_OK;
		}
		name = arr[j].idata;
		j++;
		while (j < close && arr[j].type == CSS_TOKEN_S)
			j++;

		fallback = close;
		if (j < close) {
			if (!cp_token_is_char(&arr[j], ',')) {
				*ok = false;
				return CSS_OK;
			}
			fallback = j + 1;
		}

		binding = cp_find(env, name);
		if (binding != NULL) {
			error = cp_substitute(binding->tokens != NULL ?
					binding->tokens : binding->raw,
					binding->tokens != NULL ?
					binding->n_tokens : binding->n_raw,
					env, depth + 1, out, ok);
		} else if (j < close) {
			/* An empty fallback is allowed */
			error = cp_substitute(arr + fallback, close - fallback,
					env, depth + 1, out, ok);
		} else {
			*ok = false;
			return CSS_OK;
		}

		if (error != CSS_OK || *ok == false)
			return error;

		i = close + 1;
	}

	return CSS_OK;
}

/* Substitute each binding's value.  A custom property's computed value has
 * its var()s replaced where it is declared, so children inherit the result
 * and a child's redefinition of a name it uses changes nothing. */
static css_error cp_env_finalise(struct css_cp_env *env)
{
	uint32_t i;

	for (i = 0; i < env->used; i++) {
		css_cp_binding *b = &env->items[i];
		cp_scratch scratch;
		css_cp_token *flat = NULL;
		bool ok = true;
		css_error error;
		uint32_t j;

		memset(&scratch, 0, sizeof(scratch));

		error = cp_substitute(b->raw, b->n_raw, env, 0, &scratch, &ok);
		if (error != CSS_OK) {
			free((void *)scratch.items);
			return error;
		}

		if (ok && scratch.used > 0) {
			flat = malloc(scratch.used * sizeof(css_cp_token));
			if (flat == NULL) {
				free((void *)scratch.items);
				return CSS_NOMEM;
			}

			for (j = 0; j < scratch.used; j++) {
				flat[j] = *scratch.items[j];
				if (flat[j].idata != NULL)
					(void)lwc_string_ref(flat[j].idata);
			}
		}

		free((void *)scratch.items);

		b->raw = NULL;
		b->n_raw = 0;

		if (ok) {
			b->tokens = flat;
			b->n_tokens = scratch.used;
		} else {
			/* A missing name or a cycle: invalid at computed
			 * value time, so var() takes its fallback. */
			b->invalid = 1;
		}
	}

	return CSS_OK;
}

/* Compile a declaration for this environment, into its cache. */
static css_error cp_resolve(css_deferred_decl *dd, css_stylesheet *sheet,
		const struct css_cp_env *env, uint32_t env_id)
{
	cp_scratch scratch;
	parserutils_vector *vector;
	css_language lang;
	css_style *style = NULL;
	css_error error;
	bool ok = true;
	uint32_t i;
	int32_t ctx = 0;
	uint8_t flags = 0;

	free(dd->cache_code);
	dd->cache_code = NULL;
	dd->cache_used = 0;
	dd->cache_env = env_id;

	memset(&scratch, 0, sizeof(scratch));

	error = cp_substitute(dd->tokens, dd->n_tokens, env, 0, &scratch, &ok);
	if (error != CSS_OK || ok == false) {
		free((void *)scratch.items);
		return error;
	}

	if (parserutils_vector_create(sizeof(css_token), 16, &vector) !=
			PARSERUTILS_OK) {
		free((void *)scratch.items);
		return CSS_NOMEM;
	}

	for (i = 0; i < scratch.used; i++) {
		const css_cp_token *cp = scratch.items[i];
		css_token t;

		memset(&t, 0, sizeof(t));
		t.type = (css_token_type)cp->type;
		t.idata = cp->idata;
		if (cp->idata != NULL) {
			t.data.data = (uint8_t *)lwc_string_data(cp->idata);
			t.data.len = lwc_string_length(cp->idata);
		}

		if (parserutils_vector_append(vector, &t) != PARSERUTILS_OK) {
			free((void *)scratch.items);
			parserutils_vector_destroy(vector);
			return CSS_NOMEM;
		}
	}

	free((void *)scratch.items);

	/* Property parsers use only the sheet and the strings. */
	memset(&lang, 0, sizeof(lang));
	lang.sheet = sheet;
	lang.strings = sheet->propstrings;

	error = css__stylesheet_style_create(sheet, &style);
	if (error != CSS_OK) {
		parserutils_vector_destroy(vector);
		return error;
	}

	consumeWhitespace(vector, &ctx);

	error = property_handlers[dd->property](&lang, vector, &ctx, style);
	if (error == CSS_OK)
		error = css__parse_important(&lang, vector, &ctx, &flags);
	if (error == CSS_OK) {
		consumeWhitespace(vector, &ctx);
		if (parserutils_vector_peek(vector, ctx) != NULL)
			error = CSS_INVALID;
	}

	if (error == CSS_NOMEM) {
		css__stylesheet_style_destroy(style);
		parserutils_vector_destroy(vector);
		return error;
	}

	/* An invalid result leaves the cache empty, and the declaration
	 * is dropped. */
	if (error == CSS_OK) {
		if (flags != 0 || dd->important != 0)
			css__make_style_important(style);

		if (style->used > 0) {
			size_t size = style->used * sizeof(css_code_t);

			dd->cache_code = malloc(size);
			if (dd->cache_code == NULL) {
				css__stylesheet_style_destroy(style);
				parserutils_vector_destroy(vector);
				dd->cache_env = 0;
				return CSS_NOMEM;
			}

			memcpy(dd->cache_code, style->bytecode, size);
			dd->cache_used = style->used;
		}
	}

	css__stylesheet_style_destroy(style);
	parserutils_vector_destroy(vector);

	return CSS_OK;
}

css_error css__cp_finish(css_select_state *state)
{
	struct css_cp_env *env = state->parent_env;
	uint32_t env_id;
	uint32_t i;
	css_error error;

	if (state->custom_env != NULL) {
		env = state->custom_env;
		env->inherited = css__cp_env_ref(state->parent_env);

		error = cp_env_finalise(env);
		if (error != CSS_OK)
			return error;
	}

	env_id = (env != NULL) ? env->id : UINT32_MAX;

	state->replaying = true;

	for (i = 0; i < state->n_pending; i++) {
		const css_cp_pending *p = &state->pending[i];
		css_deferred_decl *dd = (css_deferred_decl *)p->dd;
		css_style walker;

		if (dd->cache_env != env_id) {
			error = cp_resolve(dd, p->sheet, env, env_id);
			if (error != CSS_OK)
				return error;
		}

		if (dd->cache_code == NULL)
			continue;

		/* Its own rule's place in the cascade */
		state->current_specificity = p->specificity;
		state->current_origin = (css_origin)p->origin;
		state->current_pseudo = (css_pseudo_element)p->pseudo;
		state->computed = p->computed;
		state->rule_seq = p->seq;

		walker.bytecode = dd->cache_code;
		walker.used = dd->cache_used;
		walker.allocated = dd->cache_used;
		walker.sheet = p->sheet;
		walker.deferred = NULL;

		while (walker.used > 0) {
			css_code_t opv = *walker.bytecode;

			advance_bytecode(&walker, sizeof(opv));

			error = prop_dispatch[getOpcode(opv)].cascade(opv,
					&walker, state);
			if (error != CSS_OK)
				return error;
		}
	}

	state->replaying = false;

	state->node_data->custom_env = css__cp_env_ref(env);

	return CSS_OK;
}

void css__cp_state_finalise(css_select_state *state)
{
	css__cp_env_unref(state->custom_env);
	free(state->pending);
}


/* Exported function documented in public select.h header. */
css_error css_libcss_node_data_custom_property(void *libcss_node_data,
		const char *name, size_t len, char *buf, size_t size)
{
	const struct css_node_data *nd = libcss_node_data;
	const css_cp_binding *b;
	const css_cp_token *t;
	lwc_string *key;
	uint32_t i, n;
	size_t used = 0;
	bool cut = false;

	if (buf == NULL || size == 0)
		return CSS_BADPARM;
	buf[0] = '\0';
	if (nd == NULL || nd->custom_env == NULL)
		return CSS_INVALID;
	if (lwc_intern_string(name, len, &key) != lwc_error_ok)
		return CSS_NOMEM;
	b = cp_find(nd->custom_env, key);
	lwc_string_unref(key);
	if (b == NULL)
		return CSS_INVALID;

	t = b->tokens != NULL ? b->tokens : b->raw;
	n = b->tokens != NULL ? b->n_tokens : b->n_raw;
	for (i = 0; i < n; i++) {
		const char *pre = "", *post = "", *d = "";
		size_t dl = 0, pl, ql;

		if (t[i].idata != NULL) {
			d = lwc_string_data(t[i].idata);
			dl = lwc_string_length(t[i].idata);
		}
		switch (t[i].type) {
		case CSS_TOKEN_S:
			d = " ";
			dl = 1;
			break;
		case CSS_TOKEN_PERCENTAGE:
			post = "%";
			break;
		case CSS_TOKEN_HASH:
			pre = "#";
			break;
		case CSS_TOKEN_STRING:
			pre = post = "\"";
			break;
		case CSS_TOKEN_URI:
			pre = "url(";
			post = ")";
			break;
		case CSS_TOKEN_FUNCTION:
			post = "(";
			break;
		case CSS_TOKEN_ATKEYWORD:
			pre = "@";
			break;
		default:
			break;
		}
		/* leading and trailing white space don't count */
		if (t[i].type == CSS_TOKEN_S && (used == 0 || i == n - 1))
			continue;
		pl = strlen(pre);
		ql = strlen(post);
		if (used + pl + dl + ql + 1 > size) {
			cut = true;
			break;
		}
		memcpy(buf + used, pre, pl);
		used += pl;
		memcpy(buf + used, d, dl);
		used += dl;
		memcpy(buf + used, post, ql);
		used += ql;
	}
	while (used > 0 && buf[used - 1] == ' ')
		used--;
	buf[used] = '\0';
	return cut ? CSS_NOMEM : CSS_OK;
}
