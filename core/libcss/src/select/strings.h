/*
 * This file is part of LibCSS
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2009 John-Mark Bell <jmb@netsurf-browser.org>
 */

#ifndef css_select_strings_h_
#define css_select_strings_h_

#include <libcss/errors.h>

/** Useful interned strings */
typedef struct {
	lwc_string *universal;
	lwc_string *first_child;
	lwc_string *link;
	lwc_string *visited;
	lwc_string *hover;
	lwc_string *active;
	lwc_string *focus;
	lwc_string *nth_child;
	lwc_string *nth_last_child;
	lwc_string *nth_of_type;
	lwc_string *nth_last_of_type;
	lwc_string *last_child;
	lwc_string *first_of_type;
	lwc_string *last_of_type;
	lwc_string *only_child;
	lwc_string *only_of_type;
	lwc_string *root;
	lwc_string *empty;
	lwc_string *target;
	lwc_string *lang;
	lwc_string *enabled;
	lwc_string *disabled;
	lwc_string *checked;
	lwc_string *focus_visible;
	lwc_string *fullscreen;
	lwc_string *focus_within;
	lwc_string *any_link;
	lwc_string *defined;
	lwc_string *scope;
	lwc_string *indeterminate;
	lwc_string *progress;
	lwc_string *value;
	/* legacy-Windows port: form pseudo-classes and the names they test */
	lwc_string *required;
	lwc_string *optional;
	lwc_string *read_only;
	lwc_string *read_write;
	lwc_string *placeholder_shown;
	lwc_string *input;
	lwc_string *textarea;
	lwc_string *select;
	lwc_string *readonly;
	lwc_string *placeholder;
	lwc_string *contenteditable;
	lwc_string *type;
	lwc_string *dir;
	lwc_string *ltr;
	lwc_string *rtl;
	lwc_string *first_line;
	lwc_string *first_letter;
	lwc_string *before;
	lwc_string *after;

	lwc_string *width;
	lwc_string *height;
	lwc_string *prefers_color_scheme;
} css_select_strings;

css_error css_select_strings_intern(css_select_strings *str);
void css_select_strings_unref(css_select_strings *str);

#endif

