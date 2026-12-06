/*
 * Copyright 2004 James Bursa <bursa@users.sourceforge.net>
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
 * Private data for text/html content.
 */

#ifndef NETSURF_HTML_PRIVATE_H
#define NETSURF_HTML_PRIVATE_H

#include <dom/bindings/hubbub/parser.h>

#include "netsurf/types.h"
#include "content/content_protected.h"
#include "content/handlers/css/utils.h"
#include "content/handlers/css/select.h"


struct gui_layout_table;
struct scrollbar_msg_data;
struct content_redraw_data;
struct selection;

typedef enum {
	HTML_DRAG_NONE,			/** No drag */
	HTML_DRAG_SELECTION,		/** Own; Text selection */
	HTML_DRAG_SCROLLBAR,		/** Not own; drag in scrollbar widget */
	HTML_DRAG_TEXTAREA_SELECTION,	/** Not own; drag in textarea widget */
	HTML_DRAG_TEXTAREA_SCROLLBAR,	/** Not own; drag in textarea widget */
	HTML_DRAG_CONTENT_SELECTION,	/** Not own; drag in child content */
	HTML_DRAG_CONTENT_SCROLL,	/** Not own; drag in child content */
	HTML_DRAG_DND			/** Own; HTML drag and drop (script) */
} html_drag_type;

/**
 * For drags we don't own
 */
union html_drag_owner {
	bool no_owner;
	struct box *content;
	struct scrollbar *scrollbar;
	struct box *textarea;
};

typedef enum {
	HTML_SELECTION_NONE,		/** No selection */
	HTML_SELECTION_TEXTAREA,	/** Selection in one of our textareas */
	HTML_SELECTION_SELF,		/** Selection in this html content */
	HTML_SELECTION_CONTENT		/** Selection in child content */
} html_selection_type;

/**
 * For getting at selections in this content or things in this content
 */
union html_selection_owner {
	bool none;
	struct box *textarea;
	struct box *content;
};

typedef enum {
	HTML_FOCUS_SELF,		/**< Focus is our own */
	HTML_FOCUS_CONTENT,		/**< Focus belongs to child content */
	HTML_FOCUS_TEXTAREA		/**< Focus belongs to textarea */
} html_focus_type;

/**
 * For directing input
 */
union html_focus_owner {
	bool self;
	struct box *textarea;
	struct box *content;
};

/**
 * Data specific to CONTENT_HTML.
 */
typedef struct html_content {
	struct content base;

	dom_hubbub_parser *parser; /**< Parser object handle */
	bool parse_completed; /**< Whether the parse has been completed */
	bool conversion_begun; /**< Whether or not the conversion has begun */

	/** Document tree */
	dom_document *document;
	/** Quirkyness of document */
	dom_document_quirks_mode quirks;

	/** Encoding of source, NULL if unknown. */
	char *encoding;
	/** Source of encoding information. */
	dom_hubbub_encoding_source encoding_source;

	/** Base URL (may be a copy of content->url). */
	struct nsurl *base_url;
	/** Base target */
	char *base_target;

	/** Content has been aborted in the LOADING state */
	bool aborted;

	/** Whether a meta refresh has been handled */
	bool refresh;

	/** Whether a layout (reflow) is in progress */
	bool reflowing;

	/** Whether an initial layout has been done */
	bool had_initial_layout;

	/** Whether scripts are enabled for this content */
	bool enable_scripting;

	/** A box is position: sticky, so scrolling must redraw it all */
	bool has_sticky;

	/* Title element node */
	dom_node *title;

	/** A talloc context purely for the render box tree */
	int *bctx;
	/** A context pointer for the box conversion, NULL if no conversion
	 * is in progress.
	 */
	void *box_conversion_context;
	/** Box tree, or NULL. */
	struct box *layout;
	/** Document background colour. */
	colour background_colour;

	/** Font callback table */
	const struct gui_layout_table *font_func;

	/** Number of entries in scripts */
	unsigned int scripts_count;
	/** Scripts */
	struct html_script *scripts;
	/** javascript thread in use */
	struct jsthread *jsthread;

	/** Number of entries in stylesheet_content. */
	unsigned int stylesheet_count;
	/** Stylesheets. Each may be NULL. */
	struct html_stylesheet *stylesheets;
	/**< Style selection context */
	css_select_ctx *select_ctx;
	/**< Style selection media specification */
	css_media media;
	/** CSS length conversion context for document. */
	css_unit_ctx unit_len_ctx;
	/**< Universal selector */
	lwc_string *universal;

	/** Number of entries in object_list. */
	unsigned int num_objects;
	/** List of objects. */
	struct content_html_object *object_list;
	/** Forms, in reverse order to document. */
	struct form *forms;
	/** Hash table of imagemaps. */
	struct imagemap **imagemaps;

	/** Browser window containing this document, or NULL if not open. */
	struct browser_window *bw;

	/** Frameset information */
	struct content_html_frames *frameset;

	/** Inline frame information */
	struct content_html_iframe *iframe;

	/** legacy-Windows port: iframes (without src or srcdoc) whose
	 * placeholder blank document script wrote into (html5_dom.js): the
	 * page to load in them, a data: URL (html_iframe_written) */
	struct html_written_frame {
		struct html_written_frame *next;
		struct dom_node *node;	/* referenced */
		struct nsurl *url;
	} *written_frames;

	/** Content of type CONTENT_HTML containing this, or NULL if not an
	 * object within a page. */
	struct html_content *page;

	/** Current drag type */
	html_drag_type drag_type;
	/** Widget capturing all mouse events */
	union html_drag_owner drag_owner;

	/** HTML drag and drop (HTML_DRAG_DND): the element dragged, the
	 * element under the pointer, and whether its last dragover was
	 * cancelled (it accepts the drop); both nodes are referenced */
	struct dom_node *dnd_source;
	struct dom_node *dnd_target;
	bool dnd_drop_ok;

	/** Editing (contenteditable, designMode): the editing host with
	 * the caret, the text node it is in (NULL in a host with no text
	 * yet) and its byte offset there; nodes referenced */
	struct dom_node *edit_host;
	struct dom_node *edit_node;
	size_t edit_off;
	/** document.designMode is "on" */
	bool design_mode;
	/** where the caret was last drawn, for up and down */
	int edit_x, edit_y, edit_h;

	/** Current selection state */
	html_selection_type selection_type;
	/** Current selection owner */
	union html_selection_owner selection_owner;

	/** Current input focus target type */
	html_focus_type focus_type;
	/** Current input focus target */
	union html_focus_owner focus_owner;

	/** HTML content's own text selection object */
	struct selection *sel;

	/**
	 * Open core-handled form SELECT menu, or NULL if none
	 *  currently open.
	 */
	struct form_control *visible_select_menu;

	/* Box tree rebuilds after script DOM changes (reconvert.c) */
	/** Live html contents (reconvert.c's registry) */
	struct html_content *live_next;
	/** The DOM has changed since the box tree was built */
	bool reconvert_pending;
	/** A rebuild is running */
	bool reconverting;
	/** Earliest time (ms) for the next rebuild, to bound their cost */
	uint64_t reconvert_due;
	/** Head of object_list when the running rebuild started */
	struct content_html_object *reconvert_objects;
	/** Form controls outside any form, linked through their next
	 * pointers, so a rebuild finds them again and html_destroy frees
	 * them */
	struct form_control *loose_controls;

	/** :hover, :focus, :target state and which elements the style
	 * sheets test it on (interaction.c, css/select.c) */
	nscss_dyn_state dyn;

	/** Content Security Policy (html/csp.h), or NULL */
	struct csp *csp;
	/** eval and Function are already refused in the page's script */
	bool csp_eval_locked;
	/** a <template> went in since scripts last ran: its children are to
	 * move to its content first (port; __nsTplSweep in html5_dom.js) */
	bool tpl_pending;

} html_content;

/**
 * Render padding and margin box outlines in html_redraw().
 */
extern bool html_redraw_debug;


/* in html/html.c */

/**
 * redraw a box
 *
 * \param htmlc HTML content
 * \param box The box to redraw.
 */
void html__redraw_a_box(html_content *htmlc, struct box *box);

/* in html/interaction.c */
/**
 * The document's URL fragment, for :target, is now frag (NULL or empty
 * for none). Restyles when a style sheet tests :target.
 */
void html_dyn_set_target(html_content *html, lwc_string *frag);

/**
 * The focused element is now node (NULL for none): restyles what :focus
 * and :focus-within rules depend on, and sends blur, focusout, focus and
 * focusin to scripts listening for them.
 */
void html_dyn_set_focus(html_content *html, dom_node *node);

/**
 * Move the focus to the next (forward) or previous focusable element in
 * document order, as Tab and Shift+Tab do; wraps around.
 *
 * Returns true if the focus moved
 */
bool html_focus_move(html_content *html, bool forward);

/** el.focus() (on true) and el.blur() from script */
void html_script_focus(html_content *html, dom_node *node, bool on);

/** el.click() from script: the click, then what a click activates
 * (checkboxes, radios, labels, summaries), but not links */
void html_script_click(html_content *html, dom_node *node);

/** form.submit() (fire false) and form.requestSubmit() (fire true: the
 * submit event first, which may cancel it) from script; submitter is the
 * submit button or NULL. False if node is no form of this page. */
bool html_script_submit(html_content *html, dom_node *form_node,
		dom_node *submitter, bool fire);


/**
 * Complete conversion of an HTML document
 *
 * \param htmlc Content to convert
 */
void html_finish_conversion(html_content *htmlc);


/**
 * Test if an HTML content conversion can begin
 *
 * \param htmlc		html content to test
 * \return true iff the html content conversion can begin
 */
bool html_can_begin_conversion(html_content *htmlc);

/**
 * Fill in htmlc's length unit context (viewport, dpi, font sizes) if box
 * conversion has not yet done so: a script asking getComputedStyle while
 * the page is still parsing (legacy-Windows port).
 */
void html_unit_ctx_ensure(html_content *htmlc);


/**
 * Begin conversion of an HTML document
 *
 * \param htmlc Content to convert
 */
bool html_begin_conversion(html_content *htmlc);


/**
 * execute some text as a script element
 */
bool html_exec(struct content *c, const char *src, size_t srclen);


/**
 * Attempt script execution for defer and async scripts
 *
 * execute scripts using algorithm found in:
 * http://www.whatwg.org/specs/web-apps/current-work/multipage/scripting-1.html#the-script-element
 *
 * \param htmlc html content.
 * \param allow_defer allow deferred execution, if not, only async scripts.
 * \return NSERROR_OK error code.
 */
nserror html_script_exec(html_content *htmlc, bool allow_defer);

/**
 * Fetch and compile a module, and what it imports, for import(); the
 * JS side is told through js_module_imports_settle as fetches settle.
 */
void html_module_import(html_content *htmlc, const char *url);


/**
 * Free all script resources and references for a html content.
 *
 * \param htmlc html content.
 * \return NSERROR_OK or error code.
 */
nserror html_script_free(html_content *htmlc);


/**
 * Check if any of the scripts loaded were insecure
 */
bool html_saw_insecure_scripts(html_content *htmlc);


/**
 * Complete the HTML content state machine *iff* all scripts are finished
 */
nserror html_proceed_to_done(html_content *html);


/* in html/reconvert.c */
void html_reconvert_register(html_content *htmlc);
void html_reconvert_unregister(html_content *htmlc);
bool html_reconvert_is_live(const struct content *c);
void html_reconvert_mark(html_content *htmlc);

/**
 * legacy-Windows port: script wrote \a html into the placeholder blank
 * document of iframe element \a node (no src or srcdoc): load it in the
 * frame, with the page's origin, from the next box tree rebuild on.
 */
nserror html_iframe_written(html_content *htmlc, struct dom_node *node,
		const char *html, size_t len);

/** the page script wrote for iframe element \a node, or NULL (no ref) */
struct nsurl *html_iframe_written_url(html_content *htmlc,
		struct dom_node *node);
void html_reconvert_task_done(void);
bool html_reconvert_flush(html_content *htmlc);
bool html_reconvert_tree_stable(html_content *htmlc);
void html_reconvert_hold(bool hold);
extern unsigned long html_reconvert_epoch;

/* in html/redraw.c */
bool html_redraw(struct content *c, struct content_redraw_data *data,
		const struct rect *clip, const struct redraw_context *ctx);


/**
 * Scale a border width, keeping a border that exists at least a pixel wide.
 *
 * \param width The width of the border.
 * \param scale The scale for the redraw.
 * \return The scaled width.
 */
int html_redraw_scaled_border(int width, float scale);

/* in html/redraw_border.c */
bool html_redraw_borders(struct box *box, int x_parent, int y_parent,
		int p_width, int p_height, const struct rect *clip, float scale,
		const struct redraw_context *ctx);


bool html_redraw_inline_borders(struct box *box, struct rect b,
		const struct rect *clip, float scale, bool first, bool last,
		const struct redraw_context *ctx);


/* in html/script.c */
dom_hubbub_error html_process_script(void *ctx, dom_node *node);


/* in html/forms.c */
struct form *html_forms_get_forms(const char *docenc, dom_html_document *doc);
struct form_control *html_forms_get_control_for_node(struct form *forms,
		dom_node *node);
struct form_control *html_forms_control_for_node(html_content *htmlc,
		dom_node *node);


/* in html/css_fetcher.c */
/**
 * Register the fetcher for the pseudo x-ns-css scheme.
 *
 * \return NSERROR_OK on successful registration or error code on failure.
 */
nserror html_css_fetcher_register(void);
nserror html_css_fetcher_add_item(dom_string *data, struct nsurl *base_url,
		uint32_t *key);


/* Events */
/**
 * Construct an event and fire it at the DOM
 *
 */
bool fire_generic_dom_event(dom_string *type, dom_node *target,
		    bool bubbles, bool cancelable);

/**
 * Construct a keyboard event and fire it at the DOM
 */
bool fire_dom_keyboard_event(dom_string *type, dom_node *target,
		bool bubbles, bool cancelable, uint32_t key);

/* Useful dom_string pointers */
struct dom_string;

extern struct dom_string *html_dom_string_map;
extern struct dom_string *html_dom_string_id;
extern struct dom_string *html_dom_string_name;
extern struct dom_string *html_dom_string_area;
extern struct dom_string *html_dom_string_a;
extern struct dom_string *html_dom_string_nohref;
extern struct dom_string *html_dom_string_href;
extern struct dom_string *html_dom_string_target;
extern struct dom_string *html_dom_string_shape;
extern struct dom_string *html_dom_string_default;
extern struct dom_string *html_dom_string_rect;
extern struct dom_string *html_dom_string_rectangle;
extern struct dom_string *html_dom_string_coords;
extern struct dom_string *html_dom_string_circle;
extern struct dom_string *html_dom_string_poly;
extern struct dom_string *html_dom_string_polygon;
extern struct dom_string *html_dom_string_text_javascript;
extern struct dom_string *html_dom_string_type;
extern struct dom_string *html_dom_string_src;

#endif
