/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#include <string.h>
#include <libwapcaplet/libwapcaplet.h>

#include "select/strings.h"
#include "utils/utils.h"

css_error css_select_strings_intern(css_select_strings *str)
{
	lwc_error error;

	/* Universal selector */
	error = lwc_intern_string("*", SLEN("*"), &str->universal);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	/* Pseudo classes */
	error = lwc_intern_string(
			"first-child", SLEN("first-child"),
			&str->first_child);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"link", SLEN("link"),
			&str->link);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"visited", SLEN("visited"),
			&str->visited);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"hover", SLEN("hover"),
			&str->hover);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"active", SLEN("active"),
			&str->active);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"focus", SLEN("focus"),
			&str->focus);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"focus-visible", SLEN("focus-visible"),
			&str->focus_visible);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"fullscreen", SLEN("fullscreen"),
			&str->fullscreen);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"focus-within", SLEN("focus-within"),
			&str->focus_within);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"any-link", SLEN("any-link"),
			&str->any_link);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"defined", SLEN("defined"),
			&str->defined);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"scope", SLEN("scope"),
			&str->scope);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string("indeterminate", SLEN("indeterminate"),
			&str->indeterminate);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);
	error = lwc_intern_string("progress", SLEN("progress"),
			&str->progress);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);
	error = lwc_intern_string("value", SLEN("value"), &str->value);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);
	{
		static const char *const form_names[] = {
			"required", "optional", "read-only", "read-write",
			"placeholder-shown", "input", "textarea", "select",
			"readonly", "placeholder", "contenteditable", "type",
			"dir", "ltr", "rtl"
		};
		lwc_string **const form_strs[] = {
			&str->required, &str->optional, &str->read_only,
			&str->read_write, &str->placeholder_shown,
			&str->input, &str->textarea, &str->select,
			&str->readonly, &str->placeholder,
			&str->contenteditable, &str->type,
			&str->dir, &str->ltr, &str->rtl
		};
		size_t k;

		for (k = 0; k < sizeof(form_names) / sizeof(form_names[0]);
				k++) {
			error = lwc_intern_string(form_names[k],
					strlen(form_names[k]), form_strs[k]);
			if (error != lwc_error_ok)
				return css_error_from_lwc_error(error);
		}
	}

	error = lwc_intern_string(
			"nth-child", SLEN("nth-child"),
			&str->nth_child);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"nth-last-child", SLEN("nth-last-child"),
			&str->nth_last_child);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"nth-of-type", SLEN("nth-of-type"),
			&str->nth_of_type);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"nth-last-of-type", SLEN("nth-last-of-type"),
			&str->nth_last_of_type);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"last-child", SLEN("last-child"),
			&str->last_child);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"first-of-type", SLEN("first-of-type"),
			&str->first_of_type);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"last-of-type", SLEN("last-of-type"),
			&str->last_of_type);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"only-child", SLEN("only-child"),
			&str->only_child);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"only-of-type", SLEN("only-of-type"),
			&str->only_of_type);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"root", SLEN("root"),
			&str->root);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"empty", SLEN("empty"),
			&str->empty);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"target", SLEN("target"),
			&str->target);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"lang", SLEN("lang"),
			&str->lang);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"enabled", SLEN("enabled"),
			&str->enabled);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"disabled", SLEN("disabled"),
			&str->disabled);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"checked", SLEN("checked"),
			&str->checked);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	/* Pseudo elements */
	error = lwc_intern_string(
			"first-line", SLEN("first-line"),
			&str->first_line);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"first-letter", SLEN("first-letter"),
			&str->first_letter);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"before", SLEN("before"),
			&str->before);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"after", SLEN("after"),
			&str->after);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"width", SLEN("width"),
			&str->width);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"height", SLEN("height"),
			&str->height);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	error = lwc_intern_string(
			"prefers-color-scheme", SLEN("prefers-color-scheme"),
			&str->prefers_color_scheme);
	if (error != lwc_error_ok)
		return css_error_from_lwc_error(error);

	return CSS_OK;
}

void css_select_strings_unref(css_select_strings *str)
{
	lwc_string_unref(str->universal);
	lwc_string_unref(str->first_child);
	lwc_string_unref(str->link);
	lwc_string_unref(str->visited);
	lwc_string_unref(str->hover);
	lwc_string_unref(str->active);
	lwc_string_unref(str->focus);
	lwc_string_unref(str->nth_child);
	lwc_string_unref(str->nth_last_child);
	lwc_string_unref(str->nth_of_type);
	lwc_string_unref(str->nth_last_of_type);
	lwc_string_unref(str->last_child);
	lwc_string_unref(str->first_of_type);
	lwc_string_unref(str->last_of_type);
	lwc_string_unref(str->only_child);
	lwc_string_unref(str->only_of_type);
	lwc_string_unref(str->root);
	lwc_string_unref(str->empty);
	lwc_string_unref(str->target);
	lwc_string_unref(str->lang);
	lwc_string_unref(str->enabled);
	lwc_string_unref(str->disabled);
	lwc_string_unref(str->checked);
	lwc_string_unref(str->focus_visible);
	lwc_string_unref(str->fullscreen);
	lwc_string_unref(str->focus_within);
	lwc_string_unref(str->any_link);
	lwc_string_unref(str->defined);
	lwc_string_unref(str->scope);
	if (str->indeterminate != NULL)
		lwc_string_unref(str->indeterminate);
	if (str->progress != NULL)
		lwc_string_unref(str->progress);
	if (str->value != NULL)
		lwc_string_unref(str->value);
	{
		lwc_string *const form_strs[] = {
			str->required, str->optional, str->read_only,
			str->read_write, str->placeholder_shown, str->input,
			str->textarea, str->select, str->readonly,
			str->placeholder, str->contenteditable, str->type,
			str->dir, str->ltr, str->rtl
		};
		size_t k;

		for (k = 0; k < sizeof(form_strs) / sizeof(form_strs[0]); k++)
			if (form_strs[k] != NULL)
				lwc_string_unref(form_strs[k]);
	}
	lwc_string_unref(str->first_line);
	lwc_string_unref(str->first_letter);
	lwc_string_unref(str->before);
	lwc_string_unref(str->after);

	lwc_string_unref(str->width);
	lwc_string_unref(str->height);
	lwc_string_unref(str->prefers_color_scheme);
}
