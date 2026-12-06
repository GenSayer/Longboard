/*
 * This file is part of libdom.
 * Licensed under the MIT License,
 *                http://www.opensource.org/licenses/mit-license.php
 * Copyright 2007 John-Mark Bell <jmb@netsurf-browser.org>
 * Copyright 2009 Bo Yang <struggleyb.nku@gmail.com>
 * Copyright 2012 Daniel Silverstone <dsilvers@netsurf-browser.org>
 */

#include <stdio.h>
#include <string.h>

#include <hubbub/errors.h>
#include <hubbub/hubbub.h>
#include <hubbub/parser.h>

#include <dom/dom.h>

#include "parser.h"
#include "utils.h"

#include "core/document.h"
#include "core/string.h"
#include "core/node.h"

#include "html/html_document.h"
#include "html/html_button_element.h"
#include "html/html_input_element.h"
#include "html/html_select_element.h"
#include "html/html_text_area_element.h"

#include <libwapcaplet/libwapcaplet.h>

#include <expat.h>

/**
 * libdom Hubbub parser context
 */
struct dom_hubbub_parser {
	hubbub_parser *parser;		/**< Hubbub parser instance */
	hubbub_tree_handler tree_handler;
					/**< Hubbub parser tree handler */

	struct dom_document *doc;	/**< DOM Document we're building within */

	dom_hubbub_encoding_source encoding_source;
					/**< The document's encoding source */
	const char *encoding; 		/**< The document's encoding */

	bool complete;			/**< Indicate stream completion */

	dom_msg msg;		/**< Informational messaging function */

	dom_script script;      /**< Script callback function */

	void *mctx;		/**< Pointer to client data */

	struct dom_hubbub_xml *xml;	/**< XHTML (XML) mode, else NULL */
};

/* XHTML mode, at the end of this file */
static void xml_destroy(dom_hubbub_parser *parser);
static dom_hubbub_error xml_parse_chunk(dom_hubbub_parser *parser,
		const uint8_t *data, size_t len);
static dom_hubbub_error xml_completed(dom_hubbub_parser *parser);
static dom_hubbub_error xml_resume(dom_hubbub_parser *parser);

/* Forward declaration to break reference loop */
static hubbub_error add_attributes(void *parser, void *node,
		const hubbub_attribute *attributes, uint32_t n_attributes);





/*--------------------- The callbacks definitions --------------------*/
static hubbub_error create_comment(void *parser, const hubbub_string *data,
		void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	dom_string *str;
	struct dom_comment *comment;

	*result = NULL;

	err = dom_string_create(data->ptr, data->len, &str);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create comment node text");
		return HUBBUB_UNKNOWN;
	}

	err = dom_document_create_comment(dom_parser->doc, str, &comment);
	if (err != DOM_NO_ERR) {
		dom_string_unref(str);
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create comment node with text '%.*s'",
				data->len, data->ptr);
		return HUBBUB_UNKNOWN;
	}

	*result = comment;

	dom_string_unref(str);

	return HUBBUB_OK;
}

static char *parser_strndup(const char *s, size_t n)
{
	size_t len;
	char *s2;

	for (len = 0; len != n && s[len] != '\0'; len++)
		continue;

	s2 = malloc(len + 1);
	if (s2 == NULL)
		return NULL;

	memcpy(s2, s, len);
	s2[len] = '\0';
	return s2;
}

static hubbub_error create_doctype(void *parser, const hubbub_doctype *doctype,
		void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	char *qname, *public_id = NULL, *system_id = NULL;
	struct dom_document_type *dtype;

	*result = NULL;

	qname = parser_strndup((const char *) doctype->name.ptr,
			(size_t) doctype->name.len);
	if (qname == NULL) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create doctype name");
		goto fail;
	}

	if (doctype->public_missing == false) {
		public_id = parser_strndup(
				(const char *) doctype->public_id.ptr,
				(size_t) doctype->public_id.len);
	} else {
		public_id = strdup("");
	}
	if (public_id == NULL) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create doctype public id");
		goto clean1;
	}

	if (doctype->system_missing == false) {
		system_id = parser_strndup(
				(const char *) doctype->system_id.ptr,
				(size_t) doctype->system_id.len);
	} else {
		system_id = strdup("");
	}
	if (system_id == NULL) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create doctype system id");
		goto clean2;
	}

	err = dom_implementation_create_document_type(qname,
			public_id, system_id, &dtype);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create the document type");
		goto clean3;
	}

	*result = dtype;

clean3:
	free(system_id);

clean2:
	free(public_id);

clean1:
	free(qname);

fail:
	if (*result == NULL)
		return HUBBUB_UNKNOWN;
	else
		return HUBBUB_OK;
}

static hubbub_error create_element(void *parser, const hubbub_tag *tag,
		void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	dom_string *name;
	struct dom_element *element = NULL;
	hubbub_error herr;
	dom_html_element_type tag_type;

	*result = NULL;

	err = dom_string_create_interned(tag->name.ptr, tag->name.len, &name);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create element name");
		goto fail;
	}

	if (tag->ns == HUBBUB_NS_NULL) {
		err = dom_document_create_element(dom_parser->doc, name,
				&element);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Can't create the DOM element");
			goto clean1;
		}
	} else {
		err = dom_document_create_element_ns(dom_parser->doc,
				dom_namespaces[tag->ns], name, &element);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Can't create the DOM element");
			goto clean1;
		}
	}

	/* By now, we MUST have constructed an element */
	assert(element != NULL);

	if (tag->n_attributes > 0) {
		herr = add_attributes(parser, element, tag->attributes,
				tag->n_attributes);
		if (herr != HUBBUB_OK)
			goto clean1;
	}

	/* Now do some special per-element-type handling */
	err = dom_html_element_get_tag_type(element, &tag_type);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't get tag type out of element");
		goto clean1;
	}

	switch (tag_type) {
	case DOM_HTML_ELEMENT_TYPE_SCRIPT: {
		/* Kickstart of https://html.spec.whatwg.org/multipage/scripting.html#script-processing-model */
		dom_html_script_element *script = (dom_html_script_element *)element;
		dom_html_script_element_flags flags;
		err = dom_html_script_element_get_flags(script, &flags);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Can't get flags out of script element");
			goto clean1;
		}
		flags |= DOM_HTML_SCRIPT_ELEMENT_FLAG_PARSER_INSERTED;
		err = dom_html_script_element_set_flags(script, flags);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Can't set flags into script element");
			goto clean1;
		}
		break;
	}
	default:
		/* Nothing */
		break;
	}


	*result = element;

clean1:
	dom_string_unref(name);

fail:
	if (*result == NULL)
		return HUBBUB_UNKNOWN;
	else
		return HUBBUB_OK;
}

static hubbub_error create_text(void *parser, const hubbub_string *data,
		void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	dom_string *str;
	struct dom_text *text = NULL;

	*result = NULL;

	err = dom_string_create(data->ptr, data->len, &str);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create text '%.*s'", data->len,
				data->ptr);
		goto fail;
	}

	err = dom_document_create_text_node(dom_parser->doc, str, &text);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't create the DOM text node");
		goto clean1;
	}

	*result = text;
clean1:
	dom_string_unref(str);

fail:
	if (*result == NULL)
		return HUBBUB_UNKNOWN;
	else
		return HUBBUB_OK;

}

static hubbub_error ref_node(void *parser, void *node)
{
	struct dom_node *dnode = (struct dom_node *) node;

	UNUSED(parser);

	dom_node_ref(dnode);

	return HUBBUB_OK;
}

static hubbub_error unref_node(void *parser, void *node)
{
	struct dom_node *dnode = (struct dom_node *) node;

	UNUSED(parser);

	dom_node_unref(dnode);

	return HUBBUB_OK;
}

/* legacy-Windows port: text is added to an adjacent text node, as the HTML
 * spec's "insert a character" does, rather than becoming a node of its own
 * ("&lang;&rang;" is one text node). Returns true if merged into prev
 * (*result then holds a reference to it). */
static bool merge_text(struct dom_node *prev, struct dom_node *child,
		void **result)
{
	dom_node_type type;
	dom_string *data = NULL;

	if (prev == NULL)
		return false;
	if (dom_node_get_node_type(child, &type) != DOM_NO_ERR ||
			type != DOM_TEXT_NODE)
		return false;
	if (dom_node_get_node_type(prev, &type) != DOM_NO_ERR ||
			type != DOM_TEXT_NODE)
		return false;
	/* each append copies the string: past 4 KB start a new node, so a
	 * long run of entities can't go quadratic on a slow machine */
	if (dom_characterdata_get_data((struct dom_characterdata *) prev,
			&data) != DOM_NO_ERR || data == NULL)
		return false;
	if (dom_string_byte_length(data) > 4096) {
		dom_string_unref(data);
		return false;
	}
	dom_string_unref(data);
	data = NULL;
	if (dom_characterdata_get_data((struct dom_characterdata *) child,
			&data) != DOM_NO_ERR || data == NULL)
		return false;
	if (dom_characterdata_append_data((struct dom_characterdata *) prev,
			data) != DOM_NO_ERR) {
		dom_string_unref(data);
		return false;
	}
	dom_string_unref(data);
	*result = dom_node_ref(prev);
	return true;
}

static hubbub_error append_child(void *parser, void *parent, void *child,
		void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	struct dom_node *last = NULL;
	bool merged;

	if (dom_node_get_last_child((struct dom_node *) parent, &last) ==
			DOM_NO_ERR && last != NULL) {
		merged = merge_text(last, (struct dom_node *) child, result);
		dom_node_unref(last);
		if (merged)
			return HUBBUB_OK;
	}

	err = dom_node_append_child((struct dom_node *) parent,
				    (struct dom_node *) child,
				    (struct dom_node **) result);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't append child '%p' for parent '%p'",
				child, parent);
		return HUBBUB_UNKNOWN;
	}

	return HUBBUB_OK;
}

static hubbub_error insert_before(void *parser, void *parent, void *child,
		void *ref_child, void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	struct dom_node *prev = NULL;
	bool merged;

	/* foster-parented text joins text just before the table */
	if (ref_child != NULL && dom_node_get_previous_sibling(
			(struct dom_node *) ref_child, &prev) == DOM_NO_ERR &&
			prev != NULL) {
		merged = merge_text(prev, (struct dom_node *) child, result);
		dom_node_unref(prev);
		if (merged)
			return HUBBUB_OK;
	}

	err = dom_node_insert_before((struct dom_node *) parent,
			(struct dom_node *) child,
			(struct dom_node *) ref_child,
			(struct dom_node **) result);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't insert node '%p' before node '%p'",
				child, ref_child);
		return HUBBUB_UNKNOWN;
	}

	return HUBBUB_OK;
}

static hubbub_error remove_child(void *parser, void *parent, void *child,
		void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;

	err = dom_node_remove_child((struct dom_node *) parent,
			(struct dom_node *) child,
			(struct dom_node **) result);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't remove child '%p'", child);
		return HUBBUB_UNKNOWN;
	}

	return HUBBUB_OK;
}

static hubbub_error clone_node(void *parser, void *node, bool deep,
		void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;

	err = dom_node_clone_node((struct dom_node *) node, deep,
			(struct dom_node **) result);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Can't clone node '%p'", node);
		return HUBBUB_UNKNOWN;
	}

	return HUBBUB_OK;
}

static hubbub_error reparent_children(void *parser, void *node,
		void *new_parent)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	struct dom_node *child, *result;

	while(true) {
		err = dom_node_get_first_child((struct dom_node *) node,
				&child);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Error in dom_note_get_first_child");
			return HUBBUB_UNKNOWN;
		}
		if (child == NULL)
			break;

		err = dom_node_remove_child(node, (struct dom_node *) child,
				&result);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Error in dom_node_remove_child");
			goto fail;
		}
		dom_node_unref(result);

		err = dom_node_append_child((struct dom_node *) new_parent,
				(struct dom_node *) child, &result);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Error in dom_node_append_child");
			goto fail;
		}
		dom_node_unref(result);
		dom_node_unref(child);
	}
	return HUBBUB_OK;

fail:
	dom_node_unref(child);
	return HUBBUB_UNKNOWN;
}

static hubbub_error get_parent(void *parser, void *node, bool element_only,
		void **result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	struct dom_node *parent;
	dom_node_type type = DOM_NODE_TYPE_COUNT;

	err = dom_node_get_parent_node((struct dom_node *) node,
			&parent);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Error in dom_node_get_parent");
		return HUBBUB_UNKNOWN;
	}
	if (element_only == false) {
		*result = parent;
		return HUBBUB_OK;
	}

	err = dom_node_get_node_type(parent, &type);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Error in dom_node_get_type");
		goto fail;
	}
	if (type == DOM_ELEMENT_NODE) {
		*result = parent;
		return HUBBUB_OK;
	} else {
		*result = NULL;
		dom_node_unref(parent);
		return HUBBUB_OK;
	}

	return HUBBUB_OK;
fail:
	dom_node_unref(parent);
	return HUBBUB_UNKNOWN;
}

static hubbub_error has_children(void *parser, void *node, bool *result)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;

	err = dom_node_has_child_nodes((struct dom_node *) node, result);
	if (err != DOM_NO_ERR) {
		dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
				"Error in dom_node_has_child_nodes");
		return HUBBUB_UNKNOWN;
	}
	return HUBBUB_OK;
}

static hubbub_error form_associate(void *parser, void *form, void *node)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_html_form_element *form_ele = form;
	dom_node_internal *ele = node;
	dom_html_document *doc = (dom_html_document *)ele->owner;
	dom_exception err = DOM_NO_ERR;
	
	/* Determine the kind of the node we have here. */
	if (dom_string_caseless_isequal(ele->name,
			doc->elements[DOM_HTML_ELEMENT_TYPE_BUTTON])) {
		err = _dom_html_button_element_set_form(
			(dom_html_button_element *)node, form_ele);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Error in form_associate");
			return HUBBUB_UNKNOWN;
		}
	} else if (dom_string_caseless_isequal(ele->name,
			doc->elements[DOM_HTML_ELEMENT_TYPE_INPUT])) {
		err = _dom_html_input_element_set_form(
			(dom_html_input_element *)node, form_ele);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Error in form_associate");
			return HUBBUB_UNKNOWN;
		}
	} else if (dom_string_caseless_isequal(ele->name,
			doc->elements[DOM_HTML_ELEMENT_TYPE_SELECT])) {
		err = _dom_html_select_element_set_form(
			(dom_html_select_element *)node, form_ele);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Error in form_associate");
			return HUBBUB_UNKNOWN;
		}
	} else if (dom_string_caseless_isequal(ele->name,
			doc->elements[DOM_HTML_ELEMENT_TYPE_TEXTAREA])) {
		err = _dom_html_text_area_element_set_form(
			(dom_html_text_area_element *)node, form_ele);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Error in form_associate");
			return HUBBUB_UNKNOWN;
		}
	}
	
	return HUBBUB_OK;
}

static hubbub_error add_attributes(void *parser, void *node,
		const hubbub_attribute *attributes, uint32_t n_attributes)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_exception err;
	uint32_t i;

	for (i = 0; i < n_attributes; i++) {
		dom_string *name, *value;

		err = dom_string_create_interned(attributes[i].name.ptr,
				attributes[i].name.len, &name);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Can't create attribute name");
			goto fail;
		}

		err = dom_string_create(attributes[i].value.ptr,
				attributes[i].value.len, &value);
		if (err != DOM_NO_ERR) {
			dom_parser->msg(DOM_MSG_CRITICAL, dom_parser->mctx,
					"Can't create attribute value");
			dom_string_unref(name);
			goto fail;
		}

		if (attributes[i].ns == HUBBUB_NS_NULL) {
			err = dom_element_set_attribute(
					(struct dom_element *) node, name,
					value);
			dom_string_unref(name);
			dom_string_unref(value);
			if (err != DOM_NO_ERR) {
				dom_parser->msg(DOM_MSG_CRITICAL,
						dom_parser->mctx,
						"Can't add attribute");
			}
		} else {
			err = dom_element_set_attribute_ns(
					(struct dom_element *) node,
					dom_namespaces[attributes[i].ns], name,
					value);
			dom_string_unref(name);
			dom_string_unref(value);
			if (err != DOM_NO_ERR) {
				dom_parser->msg(DOM_MSG_CRITICAL,
						dom_parser->mctx,
						"Can't add attribute ns");
			}
		}
	}

	return HUBBUB_OK;

fail:
	return HUBBUB_UNKNOWN;
}

static hubbub_error set_quirks_mode(void *parser, hubbub_quirks_mode mode)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;

	switch (mode) {
	case HUBBUB_QUIRKS_MODE_NONE:
		dom_document_set_quirks_mode(dom_parser->doc,
					     DOM_DOCUMENT_QUIRKS_MODE_NONE);
		break;
	case HUBBUB_QUIRKS_MODE_LIMITED:
		dom_document_set_quirks_mode(dom_parser->doc,
					     DOM_DOCUMENT_QUIRKS_MODE_LIMITED);
		break;
	case HUBBUB_QUIRKS_MODE_FULL:
		dom_document_set_quirks_mode(dom_parser->doc,
					     DOM_DOCUMENT_QUIRKS_MODE_FULL);
		break;
	}

	return HUBBUB_OK;
}

static hubbub_error change_encoding(void *parser, const char *charset)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	hubbub_charset_source source;
	const char *name;

	/* If we have an encoding here, it means we are *certain* */
	if (dom_parser->encoding != NULL) {
		return HUBBUB_OK;
	}

	/* Find the confidence otherwise (can only be from a BOM) */
	name = hubbub_parser_read_charset(dom_parser->parser, &source);

	if (source == HUBBUB_CHARSET_CONFIDENT) {
		dom_parser->encoding_source = DOM_HUBBUB_ENCODING_SOURCE_DETECTED;
		dom_parser->encoding = charset;
		return HUBBUB_OK;
	}

	/* So here we have something of confidence tentative... */
	/* http://www.whatwg.org/specs/web-apps/current-work/#change */

	/* 2. "If the new encoding is identical or equivalent to the encoding
	 * that is already being used to interpret the input stream, then set
	 * the confidence to confident and abort these steps." */

	/* Whatever happens, the encoding should be set here; either for
	 * reprocessing with a different charset, or for confirming that the
	 * charset is in fact correct */
	dom_parser->encoding = charset;
	dom_parser->encoding_source = DOM_HUBBUB_ENCODING_SOURCE_META;

	/* Equal encodings will have the same string pointers */
	return (charset == name) ? HUBBUB_OK : HUBBUB_ENCODINGCHANGE;
}

static hubbub_error complete_script(void *parser, void *script)
{
	dom_hubbub_parser *dom_parser = (dom_hubbub_parser *) parser;
	dom_hubbub_error err;

	err = dom_parser->script(dom_parser->mctx, (struct dom_node *)script);

	if (err == DOM_HUBBUB_OK) {
		return HUBBUB_OK;
	}

	if ((err & DOM_HUBBUB_HUBBUB_ERR) != 0) {
		return err & (~DOM_HUBBUB_HUBBUB_ERR);
	}

	return HUBBUB_UNKNOWN;
}

static hubbub_tree_handler tree_handler = {
	create_comment,
	create_doctype,
	create_element,
	create_text,
	ref_node,
	unref_node,
	append_child,
	insert_before,
	remove_child,
	clone_node,
	reparent_children,
	get_parent,
	has_children,
	form_associate,
	add_attributes,
	set_quirks_mode,
	change_encoding,
	complete_script,
	NULL
};

/**
 * Default message callback
 */
static void dom_hubbub_parser_default_msg(uint32_t severity, void *ctx,
		const char *msg, ...)
{
	UNUSED(severity);
	UNUSED(ctx);
	UNUSED(msg);
}

/**
 * Default script callback.
 */
static dom_hubbub_error
dom_hubbub_parser_default_script(void *ctx, struct dom_node *node)
{
	UNUSED(ctx);
	UNUSED(node);
	return DOM_HUBBUB_OK;
}

/**
 * Create a Hubbub parser instance
 *
 * \param params The binding creation parameters
 * \param parser Pointer to location to recive instance.
 * \param document Pointer to location to receive document.
 * \return Error code
 */
dom_hubbub_error
dom_hubbub_parser_create(dom_hubbub_parser_params *params,
			 dom_hubbub_parser **parser,
			 dom_document **document)
{
	dom_hubbub_parser *binding;
	hubbub_parser_optparams optparams;
	hubbub_error error;
	dom_exception err;
	dom_string *idname = NULL;

	/* check result parameters */
	if (document == NULL) {
		return DOM_HUBBUB_BADPARM;
	}

	if (parser == NULL) {
		return DOM_HUBBUB_BADPARM;
	}

	/* setup binding parser context */
	binding = malloc(sizeof(dom_hubbub_parser));
	if (binding == NULL) {
		return DOM_HUBBUB_NOMEM;
	}

	binding->parser = NULL;
	binding->xml = NULL;
	binding->doc = NULL;
	binding->encoding = params->enc;

	if (params->enc != NULL) {
		binding->encoding_source = DOM_HUBBUB_ENCODING_SOURCE_HEADER;
	} else {
		binding->encoding_source = DOM_HUBBUB_ENCODING_SOURCE_DETECTED;
	}

	binding->complete = false;

	if (params->msg == NULL) {
		binding->msg = dom_hubbub_parser_default_msg;
	} else {
		binding->msg = params->msg;
	}
	binding->mctx = params->ctx;

	/* ensure script function is valid or use the default */
	if (params->script == NULL) {
		binding->script = dom_hubbub_parser_default_script;
	} else {
		binding->script = params->script;
	}

	/* create hubbub parser */
	error = hubbub_parser_create(binding->encoding,
				     params->fix_enc,
				     &binding->parser);
	if (error != HUBBUB_OK)	 {
		free(binding);
		return (DOM_HUBBUB_HUBBUB_ERR | error);
	}

	/* create DOM document */
	err = dom_implementation_create_document(DOM_IMPLEMENTATION_HTML,
						 NULL,
						 NULL,
						 NULL,
						 params->daf,
						 params->ctx,
						 &binding->doc);
	if (err != DOM_NO_ERR) {
		hubbub_parser_destroy(binding->parser);
		free(binding);
		return DOM_HUBBUB_DOM;
	}

	binding->tree_handler = tree_handler;
	binding->tree_handler.ctx = (void *)binding;

	/* set tree handler on parser */
	optparams.tree_handler = &binding->tree_handler;
	hubbub_parser_setopt(binding->parser,
			     HUBBUB_PARSER_TREE_HANDLER,
			     &optparams);

	/* set document node*/
	optparams.document_node = dom_node_ref((struct dom_node *)binding->doc);
	hubbub_parser_setopt(binding->parser,
			     HUBBUB_PARSER_DOCUMENT_NODE,
			     &optparams);

	/* set scripting state */
	optparams.enable_scripting = params->enable_script;
	hubbub_parser_setopt(binding->parser,
			     HUBBUB_PARSER_ENABLE_SCRIPTING,
			     &optparams);

	/* set the document id parameter before the parse so searches
	 * based on id succeed.
	 */
	err = dom_string_create_interned((const uint8_t *) "id",
					 SLEN("id"),
					 &idname);
	if (err != DOM_NO_ERR) {
		binding->msg(DOM_MSG_ERROR, binding->mctx, "Can't set DOM document id name");
		hubbub_parser_destroy(binding->parser);
		free(binding);
		return DOM_HUBBUB_DOM;
	}
	_dom_document_set_id_name(binding->doc, idname);
	dom_string_unref(idname);

	/* set return parameters */
	*document = (dom_document *)dom_node_ref(binding->doc);
	*parser = binding;

	return DOM_HUBBUB_OK;
}


/**
 * Create a Hubbub parser instance
 *
 * \param params The binding creation parameters
 * \param parser Pointer to location to recive instance.
 * \param document Pointer to location to receive document.
 * \return Error code
 */
dom_hubbub_error
dom_hubbub_fragment_parser_create(dom_hubbub_parser_params *params,
				  dom_document *document,
				  dom_hubbub_parser **parser,
				  dom_document_fragment **fragment)
{
	dom_hubbub_parser *binding;
	hubbub_parser_optparams optparams;
	hubbub_error error;
	dom_exception err;

	if (document == NULL) {
		return DOM_HUBBUB_BADPARM;
	}

	/* check result parameters */
	if (fragment == NULL) {
		return DOM_HUBBUB_BADPARM;
	}

	if (parser == NULL) {
		return DOM_HUBBUB_BADPARM;
	}

	/* setup binding parser context */
	binding = malloc(sizeof(dom_hubbub_parser));
	if (binding == NULL) {
		return DOM_HUBBUB_NOMEM;
	}

	binding->parser = NULL;
	binding->xml = NULL;
	binding->doc = (struct dom_document *)dom_node_ref(document);
	binding->encoding = params->enc;

	if (params->enc != NULL) {
		binding->encoding_source = DOM_HUBBUB_ENCODING_SOURCE_HEADER;
	} else {
		binding->encoding_source = DOM_HUBBUB_ENCODING_SOURCE_DETECTED;
	}

	binding->complete = false;

	if (params->msg == NULL) {
		binding->msg = dom_hubbub_parser_default_msg;
	} else {
		binding->msg = params->msg;
	}
	binding->mctx = params->ctx;

	/* ensure script function is valid or use the default */
	if (params->script == NULL) {
		binding->script = dom_hubbub_parser_default_script;
	} else {
		binding->script = params->script;
	}

	/* create hubbub parser */
	error = hubbub_parser_create(binding->encoding,
				     params->fix_enc,
				     &binding->parser);
	if (error != HUBBUB_OK)	 {
		dom_node_unref(binding->doc);
		free(binding);
		return (DOM_HUBBUB_HUBBUB_ERR | error);
	}

	/* create DOM document fragment */
	err = dom_document_create_document_fragment(binding->doc,
						    fragment);
	if (err != DOM_NO_ERR) {
		hubbub_parser_destroy(binding->parser);
		dom_node_unref(binding->doc);
		free(binding);
		return DOM_HUBBUB_DOM;
	}

	binding->tree_handler = tree_handler;
	binding->tree_handler.ctx = (void *)binding;

	/* set tree handler on parser */
	optparams.tree_handler = &binding->tree_handler;
	hubbub_parser_setopt(binding->parser,
			     HUBBUB_PARSER_TREE_HANDLER,
			     &optparams);

	/* set document node*/
	optparams.document_node = dom_node_ref((struct dom_node *)*fragment);
	hubbub_parser_setopt(binding->parser,
			     HUBBUB_PARSER_DOCUMENT_NODE,
			     &optparams);

	/* set scripting state */
	optparams.enable_scripting = params->enable_script;
	hubbub_parser_setopt(binding->parser,
			     HUBBUB_PARSER_ENABLE_SCRIPTING,
			     &optparams);

	/* set return parameters */
	*parser = binding;
	/* fragment is already set up */

	return DOM_HUBBUB_OK;
}


dom_hubbub_error
dom_hubbub_parser_insert_chunk(dom_hubbub_parser *parser,
			       const uint8_t *data,
			       size_t length)
{
	/* document.write has no effect in XML documents */
	if (parser->xml != NULL)
		return DOM_HUBBUB_OK;

	hubbub_parser_insert_chunk(parser->parser, data, length);

	return DOM_HUBBUB_OK;
}


/**
 * Destroy a Hubbub parser instance
 *
 * \param parser  The Hubbub parser object
 */
/* exported interface documented in parser.h */
dom_hubbub_error dom_hubbub_fragment_parser_set_context(
		dom_hubbub_parser *parser, const char *name, size_t len,
		const char *ns_uri, struct dom_element *form)
{
	hubbub_parser_optparams optparams;
	hubbub_error error;
	int ns = HUBBUB_NS_HTML;

	if (parser == NULL || name == NULL)
		return DOM_HUBBUB_BADPARM;
	if (ns_uri != NULL) {
		if (strcmp(ns_uri, "http://www.w3.org/2000/svg") == 0)
			ns = HUBBUB_NS_SVG;
		else if (strcmp(ns_uri,
				"http://www.w3.org/1998/Math/MathML") == 0)
			ns = HUBBUB_NS_MATHML;
	}
	memset(&optparams, 0, sizeof(optparams));
	optparams.fragment_context.name = name;
	optparams.fragment_context.len = len;
	optparams.fragment_context.ns = ns;
	optparams.fragment_context.form = form;
	error = hubbub_parser_setopt(parser->parser,
			HUBBUB_PARSER_FRAGMENT_CONTEXT, &optparams);
	return (error == HUBBUB_OK) ? DOM_HUBBUB_OK :
			(dom_hubbub_error) (DOM_HUBBUB_HUBBUB_ERR | error);
}

void dom_hubbub_parser_destroy(dom_hubbub_parser *parser)
{
	if (parser->xml != NULL)
		xml_destroy(parser);
	if (parser->parser != NULL)
		hubbub_parser_destroy(parser->parser);
	parser->parser = NULL;

	if (parser->doc != NULL) {
		dom_node_unref((struct dom_node *) parser->doc);
		parser->doc = NULL;
	}

	free(parser);
}

/**
 * Parse data with Hubbub parser
 *
 * \param parser  The parser object
 * \param data    The data to be parsed
 * \param len     The length of the data to be parsed
 * \return DOM_HUBBUB_OK on success,
 *         DOM_HUBBUB_HUBBUB_ERR | <hubbub_error> on failure
 */
dom_hubbub_error dom_hubbub_parser_parse_chunk(dom_hubbub_parser *parser,
		const uint8_t *data, size_t len)
{
	hubbub_error err;

	if (parser->xml != NULL)
		return xml_parse_chunk(parser, data, len);

	err = hubbub_parser_parse_chunk(parser->parser, data, len);
	if (err != HUBBUB_OK)
		return DOM_HUBBUB_HUBBUB_ERR | err;

	return DOM_HUBBUB_OK;
}

/**
 * Notify the parser to complete parsing
 *
 * \param parser  The parser object
 * \return DOM_HUBBUB_OK                          on success,
 *         DOM_HUBBUB_HUBBUB_ERR | <hubbub_error> on underlaying parser failure
 *         DOMHUBBUB_UNKNOWN | <lwc_error>        on libwapcaplet failure
 */
dom_hubbub_error dom_hubbub_parser_completed(dom_hubbub_parser *parser)
{
	hubbub_error err;

	if (parser->xml != NULL)
		return xml_completed(parser);

	err = hubbub_parser_completed(parser->parser);
	if (err != HUBBUB_OK) {
		parser->msg(DOM_MSG_ERROR, parser->mctx,
				"hubbub_parser_completed failed: %d", err);
		return DOM_HUBBUB_HUBBUB_ERR | err;
	}

	parser->complete = true;

	return DOM_HUBBUB_OK;
}

/**
 * Retrieve the encoding
 *
 * \param parser  The parser object
 * \param source  The encoding_source
 * \return the encoding name
 */
const char *dom_hubbub_parser_get_encoding(dom_hubbub_parser *parser,
		dom_hubbub_encoding_source *source)
{
	*source = parser->encoding_source;

	return parser->encoding != NULL ? parser->encoding
					: "Windows-1252";
}

/**
 * Set the Parse pause state.
 *
 * \param parser  The parser object
 * \param pause   The pause state to set.
 * \return DOM_HUBBUB_OK on success,
 *         DOM_HUBBUB_HUBBUB_ERR | <hubbub_error> on failure
 */
dom_hubbub_error dom_hubbub_parser_pause(dom_hubbub_parser *parser, bool pause)
{
	hubbub_error err;
	hubbub_parser_optparams params;

	if (parser->xml != NULL)
		return pause ? DOM_HUBBUB_OK : xml_resume(parser);

	params.pause_parse = pause;
	err = hubbub_parser_setopt(parser->parser, HUBBUB_PARSER_PAUSE, &params);
	if (err != HUBBUB_OK)
		return DOM_HUBBUB_HUBBUB_ERR | err;

	return DOM_HUBBUB_OK;
}


/*--------------------- XHTML: application/xhtml+xml ---------------------*/

/*
 * A document served as XML is parsed by expat into the same kind of HTML
 * document the hubbub parser builds (elements in the XHTML namespace are
 * HTML elements), with the same default action fetcher and script
 * callback, so the client sees no difference except the parse rules:
 * CDATA sections, self-closing tags, case and namespaces as in XML, no
 * implied elements, no quirks mode.
 *
 * A script callback that returns DOM_HUBBUB_HUBBUB_ERR_PAUSED (a blocking
 * script being fetched) suspends expat; data arriving meanwhile is kept
 * and fed in after dom_hubbub_parser_pause(parser, false).  Named HTML
 * entities (&nbsp; ...) come from hubbub's table, as browsers use a
 * built-in DTD for them.  After a well-formedness error the document
 * keeps what was parsed up to it.
 */

/* hubbub's entity search (libhubbub src/tokeniser/entities.c) */
extern hubbub_error hubbub_entities_search_step(uint8_t c, uint32_t *result,
		int32_t *context);

static const char xhtml_ns_uri[] = "http://www.w3.org/1999/xhtml";

struct dom_hubbub_xml {
	XML_Parser xp;			/**< expat instance */
	struct dom_node *cur;		/**< node being built */
	uint8_t *text;			/**< character data not yet added */
	size_t text_len, text_alloc;
	uint8_t *pend;			/**< data that came while suspended */
	size_t pend_len, pend_alloc;
	bool suspended;			/**< a script stopped the parse */
	bool failed;			/**< well-formedness error */
	bool finished;			/**< final XML_Parse done */
};

static bool xml_buf_add(uint8_t **buf, size_t *len, size_t *alloc,
		const uint8_t *data, size_t n)
{
	if (*len + n > *alloc) {
		size_t na = (*alloc == 0) ? 1024 : *alloc;
		uint8_t *nb;
		while (na < *len + n)
			na *= 2;
		nb = realloc(*buf, na);
		if (nb == NULL)
			return false;
		*buf = nb;
		*alloc = na;
	}
	memcpy(*buf + *len, data, n);
	*len += n;
	return true;
}

/* Append the pending character data to the current node as text */
static void xml_flush_text(dom_hubbub_parser *p)
{
	struct dom_hubbub_xml *x = p->xml;
	dom_string *str;
	struct dom_text *text;
	struct dom_node *last = NULL, *ins;
	dom_node_type type;
	dom_exception err;

	if (x->text_len == 0)
		return;
	err = dom_string_create(x->text, x->text_len, &str);
	x->text_len = 0;
	if (err != DOM_NO_ERR)
		return;
	/* join a text node right before (after a comment was skipped...) */
	if (dom_node_get_last_child(x->cur, &last) == DOM_NO_ERR &&
			last != NULL) {
		if (dom_node_get_node_type(last, &type) == DOM_NO_ERR &&
				type == DOM_TEXT_NODE) {
			dom_characterdata_append_data(
					(struct dom_characterdata *) last, str);
			dom_node_unref(last);
			dom_string_unref(str);
			return;
		}
		dom_node_unref(last);
	}
	err = dom_document_create_text_node(p->doc, str, &text);
	dom_string_unref(str);
	if (err != DOM_NO_ERR)
		return;
	if (dom_node_append_child(x->cur, (struct dom_node *) text, &ins) ==
			DOM_NO_ERR)
		dom_node_unref(ins);
	dom_node_unref((struct dom_node *) text);
}

/* expat's names come as "uri\nlocal\nprefix" (or just "local") */
static dom_exception xml_split_name(const XML_Char *name, dom_string **ns,
		dom_string **qname, dom_string **local)
{
	const char *a = strchr(name, '\n'), *b;
	char buf[256];
	size_t ll, pl;
	dom_exception err;

	*ns = NULL;
	if (local != NULL)
		*local = NULL;
	if (a == NULL)
		return dom_string_create_interned((const uint8_t *) name,
				strlen(name), qname);
	err = dom_string_create_interned((const uint8_t *) name, a - name, ns);
	if (err != DOM_NO_ERR)
		return err;
	a++;
	b = strchr(a, '\n');
	ll = (b == NULL) ? strlen(a) : (size_t) (b - a);
	if (local != NULL) {
		err = dom_string_create_interned((const uint8_t *) a, ll, local);
		if (err != DOM_NO_ERR)
			return err;
	}
	if (b == NULL || b[1] == '\0')
		return dom_string_create_interned((const uint8_t *) a, ll,
				qname);
	pl = strlen(b + 1);
	if (pl + 1 + ll >= sizeof(buf))
		return dom_string_create_interned((const uint8_t *) a, ll,
				qname);
	memcpy(buf, b + 1, pl);
	buf[pl] = ':';
	memcpy(buf + pl + 1, a, ll);
	return dom_string_create_interned((const uint8_t *) buf, pl + 1 + ll,
			qname);
}

static bool xml_is_xhtml(dom_string *ns)
{
	return ns != NULL && dom_string_length(ns) == sizeof(xhtml_ns_uri) - 1
			&& memcmp(dom_string_data(ns), xhtml_ns_uri,
					sizeof(xhtml_ns_uri) - 1) == 0;
}

static void XMLCALL xml_start_element(void *ud, const XML_Char *name,
		const XML_Char **atts)
{
	dom_hubbub_parser *p = ud;
	struct dom_hubbub_xml *x = p->xml;
	dom_string *ns, *qname, *value;
	struct dom_element *elem = NULL;
	struct dom_node *ins;
	dom_html_element_type tag_type;
	dom_exception err;

	xml_flush_text(p);
	if (xml_split_name(name, &ns, &qname, NULL) != DOM_NO_ERR)
		return;
	if (ns == NULL)
		err = dom_document_create_element(p->doc, qname, &elem);
	else
		err = dom_document_create_element_ns(p->doc, ns, qname, &elem);
	dom_string_unref(qname);
	if (err != DOM_NO_ERR || elem == NULL) {
		if (ns != NULL)
			dom_string_unref(ns);
		p->msg(DOM_MSG_CRITICAL, p->mctx, "Can't create element");
		XML_StopParser(x->xp, XML_FALSE);
		return;
	}

	for (; atts[0] != NULL; atts += 2) {
		dom_string *ans, *aq;
		if (xml_split_name(atts[0], &ans, &aq, NULL) != DOM_NO_ERR)
			continue;
		if (dom_string_create((const uint8_t *) atts[1],
				strlen(atts[1]), &value) == DOM_NO_ERR) {
			if (ans == NULL)
				dom_element_set_attribute(elem, aq, value);
			else
				dom_element_set_attribute_ns(elem, ans, aq,
						value);
			dom_string_unref(value);
		}
		dom_string_unref(aq);
		if (ans != NULL)
			dom_string_unref(ans);
	}

	/* parser-inserted scripts run from the end tag, as with hubbub */
	if ((ns == NULL || xml_is_xhtml(ns)) &&
			dom_html_element_get_tag_type((dom_html_element *) elem,
					&tag_type) == DOM_NO_ERR &&
			tag_type == DOM_HTML_ELEMENT_TYPE_SCRIPT) {
		dom_html_script_element_flags flags;
		dom_html_script_element *script =
				(dom_html_script_element *) elem;
		if (dom_html_script_element_get_flags(script, &flags) ==
				DOM_NO_ERR)
			dom_html_script_element_set_flags(script, flags |
				DOM_HTML_SCRIPT_ELEMENT_FLAG_PARSER_INSERTED);
	}
	if (ns != NULL)
		dom_string_unref(ns);

	err = dom_node_append_child(x->cur, (struct dom_node *) elem, &ins);
	if (err != DOM_NO_ERR) {
		dom_node_unref((struct dom_node *) elem);
		XML_StopParser(x->xp, XML_FALSE);
		return;
	}
	dom_node_unref(ins);
	dom_node_unref(x->cur);
	x->cur = (struct dom_node *) elem;	/* takes the creation ref */
}

static void XMLCALL xml_end_element(void *ud, const XML_Char *name)
{
	dom_hubbub_parser *p = ud;
	struct dom_hubbub_xml *x = p->xml;
	struct dom_node *elem = x->cur, *parent = NULL;
	dom_html_element_type tag_type;
	dom_string *ns = NULL;
	bool script = false;

	UNUSED(name);
	xml_flush_text(p);
	if (dom_node_get_parent_node(elem, &parent) != DOM_NO_ERR ||
			parent == NULL)
		return;
	if (dom_node_get_namespace(elem, &ns) == DOM_NO_ERR &&
			(ns == NULL || xml_is_xhtml(ns)) &&
			dom_html_element_get_tag_type((dom_html_element *) elem,
					&tag_type) == DOM_NO_ERR &&
			tag_type == DOM_HTML_ELEMENT_TYPE_SCRIPT)
		script = true;
	if (ns != NULL)
		dom_string_unref(ns);
	x->cur = parent;	/* the ref from get_parent_node */
	if (script) {
		dom_hubbub_error r = p->script(p->mctx, elem);
		if (r == DOM_HUBBUB_HUBBUB_ERR_PAUSED &&
				XML_StopParser(x->xp, XML_TRUE) ==
						XML_STATUS_OK)
			x->suspended = true;
	}
	dom_node_unref(elem);
}

static void XMLCALL xml_char_data(void *ud, const XML_Char *s, int len)
{
	dom_hubbub_parser *p = ud;
	struct dom_hubbub_xml *x = p->xml;

	if (len > 0)
		xml_buf_add(&x->text, &x->text_len, &x->text_alloc,
				(const uint8_t *) s, len);
}

static void XMLCALL xml_comment(void *ud, const XML_Char *data)
{
	dom_hubbub_parser *p = ud;
	struct dom_hubbub_xml *x = p->xml;
	dom_string *str;
	struct dom_comment *c;
	struct dom_node *ins;

	xml_flush_text(p);
	if (dom_string_create((const uint8_t *) data, strlen(data), &str) !=
			DOM_NO_ERR)
		return;
	if (dom_document_create_comment(p->doc, str, &c) == DOM_NO_ERR) {
		if (dom_node_append_child(x->cur, (struct dom_node *) c,
				&ins) == DOM_NO_ERR)
			dom_node_unref(ins);
		dom_node_unref((struct dom_node *) c);
	}
	dom_string_unref(str);
}

static void XMLCALL xml_doctype(void *ud, const XML_Char *name,
		const XML_Char *sysid, const XML_Char *pubid,
		int has_internal_subset)
{
	dom_hubbub_parser *p = ud;
	struct dom_hubbub_xml *x = p->xml;
	struct dom_document_type *dt;
	struct dom_node *ins;

	UNUSED(has_internal_subset);
	if (dom_implementation_create_document_type(name,
			pubid ? pubid : "", sysid ? sysid : "", &dt) !=
			DOM_NO_ERR)
		return;
	if (dom_node_append_child(x->cur, (struct dom_node *) dt, &ins) ==
			DOM_NO_ERR)
		dom_node_unref(ins);
	dom_node_unref((struct dom_node *) dt);
}

/* An entity the (unread) DTD would define: the HTML named references */
static void XMLCALL xml_skipped_entity(void *ud, const XML_Char *name,
		int is_param)
{
	dom_hubbub_parser *p = ud;
	struct dom_hubbub_xml *x = p->xml;
	int32_t ctx = -1;
	uint32_t cp = 0xFFFD;
	hubbub_error e = HUBBUB_INVALID;
	const char *c;
	uint8_t u[4];
	size_t n;

	if (is_param)
		return;
	for (c = name; ; c++) {
		uint8_t ch = (*c == '\0') ? ';' : (uint8_t) *c;
		e = hubbub_entities_search_step(ch, &cp, &ctx);
		if (e == HUBBUB_INVALID || *c == '\0')
			break;
	}
	if (e != HUBBUB_OK)
		return;		/* unknown: dropped, as Firefox would fail */
	if (cp < 0x80) {
		u[0] = (uint8_t) cp; n = 1;
	} else if (cp < 0x800) {
		u[0] = 0xC0 | (cp >> 6); u[1] = 0x80 | (cp & 0x3F); n = 2;
	} else if (cp < 0x10000) {
		u[0] = 0xE0 | (cp >> 12); u[1] = 0x80 | ((cp >> 6) & 0x3F);
		u[2] = 0x80 | (cp & 0x3F); n = 3;
	} else {
		u[0] = 0xF0 | (cp >> 18); u[1] = 0x80 | ((cp >> 12) & 0x3F);
		u[2] = 0x80 | ((cp >> 6) & 0x3F); u[3] = 0x80 | (cp & 0x3F);
		n = 4;
	}
	xml_buf_add(&x->text, &x->text_len, &x->text_alloc, u, n);
}

/* Single-byte encodings expat lacks: windows-1252, else ISO 8859-1 */
static int XMLCALL xml_unknown_encoding(void *data, const XML_Char *name,
		XML_Encoding *info)
{
	static const unsigned short cp1252[32] = {
		0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
		0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD,
		0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
		0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178
	};
	int i;

	UNUSED(data);
	UNUSED(name);
	for (i = 0; i < 256; i++)
		info->map[i] = i;
	for (i = 0; i < 32; i++)
		info->map[0x80 + i] = cp1252[i];
	info->data = NULL;
	info->convert = NULL;
	info->release = NULL;
	return XML_STATUS_OK;
}

static void xml_destroy(dom_hubbub_parser *parser)
{
	struct dom_hubbub_xml *x = parser->xml;

	XML_ParserFree(x->xp);
	if (x->cur != NULL)
		dom_node_unref(x->cur);
	free(x->text);
	free(x->pend);
	free(x);
	parser->xml = NULL;
}

/* Run expat over data; final for the last call */
static dom_hubbub_error xml_feed(dom_hubbub_parser *parser,
		const uint8_t *data, size_t len, bool final)
{
	struct dom_hubbub_xml *x = parser->xml;
	enum XML_Status st;

	st = XML_Parse(x->xp, (const char *) data, (int) len, final);
	if (st == XML_STATUS_SUSPENDED || x->suspended) {
		x->suspended = true;
		xml_flush_text(parser);
		return DOM_HUBBUB_HUBBUB_ERR_PAUSED;
	}
	xml_flush_text(parser);
	if (st == XML_STATUS_ERROR) {
		parser->msg(DOM_MSG_ERROR, parser->mctx,
				"XML error at line %d: %s",
				(int) XML_GetCurrentLineNumber(x->xp),
				XML_ErrorString(XML_GetErrorCode(x->xp)));
		x->failed = true;
		return DOM_HUBBUB_OK;
	}
	if (final)
		x->finished = true;
	return DOM_HUBBUB_OK;
}

static dom_hubbub_error xml_parse_chunk(dom_hubbub_parser *parser,
		const uint8_t *data, size_t len)
{
	struct dom_hubbub_xml *x = parser->xml;

	if (x->failed || x->finished)
		return DOM_HUBBUB_OK;
	if (x->suspended) {
		if (!xml_buf_add(&x->pend, &x->pend_len, &x->pend_alloc,
				data, len))
			return DOM_HUBBUB_NOMEM;
		return DOM_HUBBUB_HUBBUB_ERR_PAUSED;
	}
	return xml_feed(parser, data, len, false);
}

static dom_hubbub_error xml_resume(dom_hubbub_parser *parser)
{
	struct dom_hubbub_xml *x = parser->xml;
	enum XML_Status st;
	uint8_t *pend;
	size_t n;
	dom_hubbub_error r;

	if (!x->suspended || x->failed)
		return DOM_HUBBUB_OK;
	x->suspended = false;
	st = XML_ResumeParser(x->xp);
	if (st == XML_STATUS_SUSPENDED || x->suspended) {
		x->suspended = true;
		xml_flush_text(parser);
		return DOM_HUBBUB_OK;
	}
	xml_flush_text(parser);
	if (st == XML_STATUS_ERROR) {
		x->failed = true;
		return DOM_HUBBUB_OK;
	}
	{
		XML_ParsingStatus ps;
		XML_GetParsingStatus(x->xp, &ps);
		if (ps.parsing == XML_FINISHED) {
			x->finished = true;
			return DOM_HUBBUB_OK;
		}
	}
	if (x->pend_len == 0)
		return DOM_HUBBUB_OK;
	/* expat keeps what it hasn't read of a buffer, so hand it all */
	pend = x->pend;
	n = x->pend_len;
	x->pend = NULL;
	x->pend_len = x->pend_alloc = 0;
	r = xml_feed(parser, pend, n, false);
	free(pend);
	return (r == DOM_HUBBUB_HUBBUB_ERR_PAUSED) ? DOM_HUBBUB_OK : r;
}

static dom_hubbub_error xml_completed(dom_hubbub_parser *parser)
{
	struct dom_hubbub_xml *x = parser->xml;
	dom_hubbub_error r;

	if (x->suspended)
		return DOM_HUBBUB_HUBBUB_ERR_PAUSED;
	if (!x->failed && !x->finished) {
		r = xml_feed(parser, (const uint8_t *) "", 0, true);
		if (r != DOM_HUBBUB_OK)
			return r;
	}
	parser->complete = true;
	return DOM_HUBBUB_OK;
}

/* exported interface documented in parser.h */
dom_hubbub_error dom_hubbub_xhtml_parser_create(
		dom_hubbub_parser_params *params,
		dom_hubbub_parser **parser,
		dom_document **document)
{
	dom_hubbub_parser *binding;
	struct dom_hubbub_xml *x;
	dom_exception err;
	dom_string *idname = NULL;
	const char *enc = NULL;

	if (document == NULL || parser == NULL)
		return DOM_HUBBUB_BADPARM;

	binding = calloc(1, sizeof(dom_hubbub_parser));
	x = calloc(1, sizeof(struct dom_hubbub_xml));
	if (binding == NULL || x == NULL) {
		free(binding);
		free(x);
		return DOM_HUBBUB_NOMEM;
	}

	/* expat knows these; anything else is left to the XML declaration
	 * (and xml_unknown_encoding) */
	if (params->enc != NULL && (
			strcasecmp(params->enc, "utf-8") == 0 ||
			strcasecmp(params->enc, "utf-16") == 0 ||
			strcasecmp(params->enc, "iso-8859-1") == 0 ||
			strcasecmp(params->enc, "us-ascii") == 0))
		enc = params->enc;
	binding->encoding = (enc != NULL) ? enc : "UTF-8";
	binding->encoding_source = (enc != NULL) ?
			DOM_HUBBUB_ENCODING_SOURCE_HEADER :
			DOM_HUBBUB_ENCODING_SOURCE_DETECTED;
	binding->msg = (params->msg == NULL) ?
			dom_hubbub_parser_default_msg : params->msg;
	binding->mctx = params->ctx;
	binding->script = (params->script == NULL) ?
			dom_hubbub_parser_default_script : params->script;
	binding->xml = x;

	x->xp = XML_ParserCreateNS(enc, '\n');
	if (x->xp == NULL) {
		free(x);
		free(binding);
		return DOM_HUBBUB_NOMEM;
	}
	XML_SetReturnNSTriplet(x->xp, 1);
	XML_SetUserData(x->xp, binding);
	XML_SetElementHandler(x->xp, xml_start_element, xml_end_element);
	XML_SetCharacterDataHandler(x->xp, xml_char_data);
	XML_SetCommentHandler(x->xp, xml_comment);
	XML_SetStartDoctypeDeclHandler(x->xp, xml_doctype);
	XML_SetSkippedEntityHandler(x->xp, xml_skipped_entity);
	XML_SetUnknownEncodingHandler(x->xp, xml_unknown_encoding, NULL);
	/* the external DTD is never read, and a document without one still
	 * gets the HTML entities */
	XML_SetParamEntityParsing(x->xp, XML_PARAM_ENTITY_PARSING_NEVER);
	XML_UseForeignDTD(x->xp, XML_TRUE);

	err = dom_implementation_create_document(DOM_IMPLEMENTATION_HTML,
			NULL, NULL, NULL, params->daf, params->ctx,
			&binding->doc);
	if (err != DOM_NO_ERR) {
		XML_ParserFree(x->xp);
		free(x);
		free(binding);
		return DOM_HUBBUB_DOM;
	}
	x->cur = dom_node_ref((struct dom_node *) binding->doc);

	err = dom_string_create_interned((const uint8_t *) "id", SLEN("id"),
			&idname);
	if (err == DOM_NO_ERR) {
		_dom_document_set_id_name(binding->doc, idname);
		dom_string_unref(idname);
	}

	*document = (dom_document *) dom_node_ref(binding->doc);
	*parser = binding;
	return DOM_HUBBUB_OK;
}
