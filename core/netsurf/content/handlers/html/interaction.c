/*
 * Copyright 2006 James Bursa <bursa@users.sourceforge.net>
 * Copyright 2006 Richard Wilson <info@tinct.net>
 * Copyright 2008 Michael Drake <tlsa@netsurf-browser.org>
 * Copyright 2009 Paul Blokus <paul_pl@users.sourceforge.net>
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
 * implementation of user interaction with a CONTENT_HTML.
 */

#include <assert.h>
#include <stdbool.h>
#include <string.h>

#include <dom/dom.h>

#include "utils/corestrings.h"
#include "utils/messages.h"
#include "utils/utils.h"
#include "utils/log.h"
#include "utils/nsoption.h"
#include "netsurf/content.h"
#include "netsurf/browser_window.h"
#include "netsurf/mouse.h"
#include "netsurf/misc.h"
#include "netsurf/layout.h"
#include "netsurf/keypress.h"
#include "content/hlcache.h"
#include "content/textsearch.h"
#include "desktop/browser_history.h"
#include "desktop/frames.h"
#include "desktop/scrollbar.h"
#include "desktop/selection.h"
#include "desktop/textarea.h"
#include "javascript/js.h"
#include "desktop/gui_internal.h"

#include "html/box.h"
#include "html/box_textarea.h"
#include "html/box_inspect.h"
#include "html/box_construct.h"
#include "html/font.h"
#include "html/form_internal.h"
#include "html/private.h"
#include "html/imagemap.h"
#include "html/interaction.h"
#include "netsurf/clipboard.h"

/* the QuickJS binding (longboard_qjs.c) */
int macsurf_qjs_event_type_live(const char *type);
char *macsurf_qjs_clip_take(void);
void macsurf_qjs_set_event_detail(int x, int y, int button, int key,
		int mods);

/**
 * Get pointer shape for given box
 *
 * \param box       box in question
 * \param imagemap  whether an imagemap applies to the box
 */

static browser_pointer_shape get_pointer_shape(struct box *box, bool imagemap)
{
	browser_pointer_shape pointer;
	css_computed_style *style;
	enum css_cursor_e cursor;
	lwc_string **cursor_uris;

	if (box->type == BOX_FLOAT_LEFT || box->type == BOX_FLOAT_RIGHT)
		style = box->children->style;
	else
		style = box->style;

	if (style == NULL)
		return BROWSER_POINTER_DEFAULT;

	cursor = css_computed_cursor(style, &cursor_uris);

	switch (cursor) {
	case CSS_CURSOR_AUTO:
		if (box->href || (box->gadget &&
				(box->gadget->type == GADGET_IMAGE ||
				box->gadget->type == GADGET_SUBMIT)) ||
				imagemap) {
			/* link */
			pointer = BROWSER_POINTER_POINT;
		} else if (box->gadget &&
				(box->gadget->type == GADGET_TEXTBOX ||
				box->gadget->type == GADGET_PASSWORD ||
				box->gadget->type == GADGET_TEXTAREA)) {
			/* text input */
			pointer = BROWSER_POINTER_CARET;
		} else {
			/* html content doesn't mind */
			pointer = BROWSER_POINTER_AUTO;
		}
		break;
	case CSS_CURSOR_CROSSHAIR:
		pointer = BROWSER_POINTER_CROSS;
		break;
	case CSS_CURSOR_POINTER:
		pointer = BROWSER_POINTER_POINT;
		break;
	case CSS_CURSOR_MOVE:
		pointer = BROWSER_POINTER_MOVE;
		break;
	case CSS_CURSOR_E_RESIZE:
		pointer = BROWSER_POINTER_RIGHT;
		break;
	case CSS_CURSOR_W_RESIZE:
		pointer = BROWSER_POINTER_LEFT;
		break;
	case CSS_CURSOR_N_RESIZE:
		pointer = BROWSER_POINTER_UP;
		break;
	case CSS_CURSOR_S_RESIZE:
		pointer = BROWSER_POINTER_DOWN;
		break;
	case CSS_CURSOR_NE_RESIZE:
		pointer = BROWSER_POINTER_RU;
		break;
	case CSS_CURSOR_SW_RESIZE:
		pointer = BROWSER_POINTER_LD;
		break;
	case CSS_CURSOR_SE_RESIZE:
		pointer = BROWSER_POINTER_RD;
		break;
	case CSS_CURSOR_NW_RESIZE:
		pointer = BROWSER_POINTER_LU;
		break;
	case CSS_CURSOR_TEXT:
		pointer = BROWSER_POINTER_CARET;
		break;
	case CSS_CURSOR_WAIT:
		pointer = BROWSER_POINTER_WAIT;
		break;
	case CSS_CURSOR_PROGRESS:
		pointer = BROWSER_POINTER_PROGRESS;
		break;
	case CSS_CURSOR_HELP:
		pointer = BROWSER_POINTER_HELP;
		break;
	default:
		pointer = BROWSER_POINTER_DEFAULT;
		break;
	}

	return pointer;
}


/**
 * Start drag scrolling the contents of a box
 *
 * \param box	the box to be scrolled
 * \param x	x ordinate of initial mouse position
 * \param y	y ordinate
 */

static void html_box_drag_start(struct box *box, int x, int y)
{
	int box_x, box_y;
	int scroll_mouse_x, scroll_mouse_y;

	box_coords(box, &box_x, &box_y);

	if (box->scroll_x != NULL) {
		scroll_mouse_x = x - box_x ;
		scroll_mouse_y = y - (box_y + box->padding[TOP] +
				box->height + box->padding[BOTTOM] -
				SCROLLBAR_WIDTH);
		scrollbar_start_content_drag(box->scroll_x,
				scroll_mouse_x, scroll_mouse_y);
	} else if (box->scroll_y != NULL) {
		scroll_mouse_x = x - (box_x + box->padding[LEFT] +
				box->width + box->padding[RIGHT] -
				SCROLLBAR_WIDTH);
		scroll_mouse_y = y - box_y;

		scrollbar_start_content_drag(box->scroll_y,
				scroll_mouse_x, scroll_mouse_y);
	}
}


/**
 * End overflow scroll scrollbar drags
 *
 * \param html   html content
 * \param mouse  state of mouse buttons and modifier keys
 * \param x	 coordinate of mouse
 * \param y	 coordinate of mouse
 * \param dir    Direction of drag
 */
static size_t html_selection_drag_end(struct html_content *html,
		browser_mouse_state mouse, int x, int y, int dir)
{
	int pixel_offset;
	struct box *box;
	int dx, dy;
	size_t idx = 0;

	box = box_pick_text_box(html, x, y, dir, &dx, &dy);
	if (box) {
		plot_font_style_t fstyle;

		font_plot_style_from_css(&html->unit_len_ctx, box->style, &fstyle);

		guit->layout->position(&fstyle, box->text, box->length,
				       dx, &idx, &pixel_offset);

		idx += box->byte_offset;
	}

	return idx;
}


/**
 * Helper for file gadgets to store their filename.
 *
 * Stores the filename unencoded on the dom node associated with the
 * gadget.
 *
 * \todo Get rid of this crap eventually
 *
 * \param operation DOM operation
 * \param key DOM node key being considerd
 * \param _data The data assocated with the key
 * \param src The source DOM node.
 * \param dst The destination DOM node.
 */
static void
html__image_coords_dom_user_data_handler(dom_node_operation operation,
					 dom_string *key,
					 void *_data,
					 struct dom_node *src,
					 struct dom_node *dst)
{
	struct image_input_coords *oldcoords, *coords = _data, *newcoords;

	if (!dom_string_isequal(corestring_dom___ns_key_image_coords_node_data,
				key) || coords == NULL) {
		return;
	}

	switch (operation) {
	case DOM_NODE_CLONED:
		newcoords = calloc(1, sizeof(*newcoords));
		if (newcoords != NULL) {
			*newcoords = *coords;
			if (dom_node_set_user_data(dst,
				 corestring_dom___ns_key_image_coords_node_data,
				 newcoords,
				 html__image_coords_dom_user_data_handler,
				 &oldcoords) == DOM_NO_ERR) {
				free(oldcoords);
			}
		}
		break;

	case DOM_NODE_DELETED:
		free(coords);
		break;

	case DOM_NODE_RENAMED:
	case DOM_NODE_IMPORTED:
	case DOM_NODE_ADOPTED:
		break;

	default:
		NSLOG(netsurf, INFO, ("User data operation not handled."));
		assert(0);
	}
}


/**
 * End overflow scroll scrollbar drags
 *
 * \param  scrollbar  scrollbar widget
 * \param  mouse   state of mouse buttons and modifier keys
 * \param  x	   coordinate of mouse
 * \param  y	   coordinate of mouse
 */
static void
html_overflow_scroll_drag_end(struct scrollbar *scrollbar,
			      browser_mouse_state mouse,
			      int x, int y)
{
	int scroll_mouse_x, scroll_mouse_y, box_x, box_y;
	struct html_scrollbar_data *data = scrollbar_get_data(scrollbar);
	struct box *box;

	box = data->box;
	box_coords(box, &box_x, &box_y);

	if (scrollbar_is_horizontal(scrollbar)) {
		scroll_mouse_x = x - box_x;
		scroll_mouse_y = y - (box_y + box->padding[TOP] +
				box->height + box->padding[BOTTOM] -
				SCROLLBAR_WIDTH);
		scrollbar_mouse_drag_end(scrollbar, mouse,
				scroll_mouse_x, scroll_mouse_y);
	} else {
		scroll_mouse_x = x - (box_x + box->padding[LEFT] +
				box->width + box->padding[RIGHT] -
				SCROLLBAR_WIDTH);
		scroll_mouse_y = y - box_y;
		scrollbar_mouse_drag_end(scrollbar, mouse,
				scroll_mouse_x, scroll_mouse_y);
	}
}


/**
 * handle html mouse action when select menu is open
 *
 */
static nserror
mouse_action_select_menu(html_content *html,
			 struct browser_window *bw,
			 browser_mouse_state mouse,
			 int x, int y)
{
	struct box *box;
	int box_x = 0;
	int box_y = 0;
	const char *status;
	int width, height;
	struct hlcache_handle *bw_content;
	browser_drag_type bw_drag_type;

	assert(html->visible_select_menu != NULL);

	bw_drag_type = browser_window_get_drag_type(bw);
	if (bw_drag_type != DRAGGING_NONE && !mouse) {
		/* drag end: select menu */
		form_select_mouse_drag_end(html->visible_select_menu, mouse, x, y);
	}

	box = html->visible_select_menu->box;
	box_coords(box, &box_x, &box_y);

	box_x -= box->border[LEFT].width;
	box_y += box->height + box->border[BOTTOM].width +
		box->padding[BOTTOM] + box->padding[TOP];

	status = form_select_mouse_action(html->visible_select_menu,
					  mouse,
					  x - box_x,
					  y - box_y);
	if (status != NULL) {
		/* set status if menu still open */
		union content_msg_data msg_data;
		msg_data.explicit_status_text = status;
		content_broadcast((struct content *)html,
				  CONTENT_MSG_STATUS,
				  &msg_data);
		return NSERROR_OK;
	}

	/* close menu and redraw where it was */
	form_select_get_dimensions(html->visible_select_menu, &width, &height);

	html->visible_select_menu = NULL;

	bw_content = browser_window_get_content(bw);
	content_request_redraw(bw_content,
			       box_x,
			       box_y,
			       width,
			       height);
	return NSERROR_OK;
}


/**
 * handle html mouse action when a selection drag is being performed
 *
 */
static void ed_drag_focus(html_content *html, struct box *box, size_t idx);

static nserror
mouse_action_drag_selection(html_content *html,
			    struct browser_window *bw,
			    browser_mouse_state mouse,
			    int x, int y)
{
	struct box *box;
	int dir = -1;
	int dx, dy;
	size_t idx;
	union html_drag_owner drag_owner;
	int pixel_offset;
	plot_font_style_t fstyle;

	if (!mouse) {
		/* End of selection drag */
		if (selection_dragging_start(html->sel)) {
			dir = 1;
		}

		idx = html_selection_drag_end(html, mouse, x, y, dir);

		if (idx != 0) {
			selection_track(html->sel, mouse, idx);
		}

		drag_owner.no_owner = true;
		html_set_drag_type(html, HTML_DRAG_NONE, drag_owner, NULL);

		return NSERROR_OK;
	}

	if (selection_dragging_start(html->sel)) {
		dir = 1;
	}

	box = box_pick_text_box(html, x, y, dir, &dx, &dy);
	if (box != NULL) {
		font_plot_style_from_css(&html->unit_len_ctx, box->style, &fstyle);

		guit->layout->position(&fstyle,
				       box->text,
				       box->length,
				       dx,
				       &idx,
				       &pixel_offset);

		selection_track(html->sel, mouse, box->byte_offset + idx);
		/* in an editing host the caret follows the pointer */
		if (html->edit_host != NULL)
			ed_drag_focus(html, box, idx);
	}
	return NSERROR_OK;
}


/**
 * handle html mouse action when a scrollbar drag is being performed
 *
 */
static nserror
mouse_action_drag_scrollbar(html_content *html,
			    struct browser_window *bw,
			    browser_mouse_state mouse,
			    int x, int y)
{
	struct scrollbar *scr;
	struct html_scrollbar_data *data;
	struct box *box;
	int box_x = 0;
	int box_y = 0;
	const char *status;
	int scroll_mouse_x = 0, scroll_mouse_y = 0;
	scrollbar_mouse_status scrollbar_status;

	scr = html->drag_owner.scrollbar;

	if (!mouse) {
		/* drag end: scrollbar */
		html_overflow_scroll_drag_end(scr, mouse, x, y);
	}

	data = scrollbar_get_data(scr);

	box = data->box;

	box_coords(box, &box_x, &box_y);

	if (scrollbar_is_horizontal(scr)) {
		scroll_mouse_x = x - box_x ;
		scroll_mouse_y = y - (box_y + box->padding[TOP] +
				      box->height + box->padding[BOTTOM] -
				      SCROLLBAR_WIDTH);
		scrollbar_status = scrollbar_mouse_action(scr,
							  mouse,
							  scroll_mouse_x,
							  scroll_mouse_y);
	} else {
		scroll_mouse_x = x - (box_x + box->padding[LEFT] +
				      box->width + box->padding[RIGHT] -
				      SCROLLBAR_WIDTH);
		scroll_mouse_y = y - box_y;

		scrollbar_status = scrollbar_mouse_action(scr,
							  mouse,
							  scroll_mouse_x,
							  scroll_mouse_y);
	}
	status = scrollbar_mouse_status_to_message(scrollbar_status);

	if (status != NULL) {
		union content_msg_data msg_data;

		msg_data.explicit_status_text = status;
		content_broadcast((struct content *)html,
				  CONTENT_MSG_STATUS,
				  &msg_data);
	}

	return NSERROR_OK;
}


/**
 * handle mouse actions while dragging in a text area
 */
static nserror
mouse_action_drag_textarea(html_content *html,
			    struct browser_window *bw,
			    browser_mouse_state mouse,
			    int x, int y)
{
	struct box *box;
	int box_x = 0;
	int box_y = 0;

	box = html->drag_owner.textarea;

	assert(box->gadget != NULL);
	assert(box->gadget->type == GADGET_TEXTAREA ||
	       box->gadget->type == GADGET_PASSWORD ||
	       box->gadget->type == GADGET_TEXTBOX);

	box_coords(box, &box_x, &box_y);
	textarea_mouse_action(box->gadget->data.text.ta,
			      mouse,
			      x - box_x,
			      y - box_y);

	/* TODO: Set appropriate statusbar message */
	return NSERROR_OK;
}


/**
 * handle mouse actions while dragging in a content
 */
static nserror
mouse_action_drag_content(html_content *html,
			  struct browser_window *bw,
			  browser_mouse_state mouse,
			  int x, int y)
{
	struct box *box;
	int box_x = 0;
	int box_y = 0;

	box = html->drag_owner.content;
	assert(box->object != NULL);

	box_coords(box, &box_x, &box_y);
	content_mouse_track(box->object,
			    bw, mouse,
			    x - box_x,
			    y - box_y);
	return NSERROR_OK;
}


/**
 * local structure containing all the mouse action state information
 */
struct mouse_action_state {
	struct {
		const char *status; /**< status text */
		browser_pointer_shape pointer; /**< pointer shape */
		enum {
		      ACTION_NONE, /**< default of no action */
		      ACTION_NOSEND, /**< do not send status and pointer message */
		      ACTION_SUBMIT, /**< submit form */
		      ACTION_NAVIGATE, /**< navigate to link url */
		      ACTION_JS, /**< execute link as script */
		      ACTION_BACK, /**< navigate back in history */
		      ACTION_FORWARD  /**< navigate forward in history */
		} action;
	} result;

	/** dom node */
	struct dom_node *node;

	/** html object */
	struct {
		struct box *box;
		int pos_x;
		int pos_y;
	} html_object;

	/** non html object */
	hlcache_handle *object;

	/** iframe */
	struct browser_window *iframe;

	/** link either from href or imagemap */
	struct {
		struct box *box;
		nsurl *url;
		const char *target;
		bool is_imagemap;
	} link;

	/** gadget */
	struct {
		struct form_control *control;
		struct box *box;
		int box_x;
		int box_y;
		const char *target;
	} gadget;

	/** title */
	const char *title;

	/** candidate box for drag operation */
	struct box *drag_candidate;

	/** scrollbar */
	struct {
		struct scrollbar *bar;
		int mouse_x;
		int mouse_y;
	} scroll;

	/** text in box */
	struct {
		struct box *box;
		int box_x;
	} text;
};


/**
 * iterate the box tree for deepest node at coordinates
 *
 * extracts mouse action node information by descending through
 *  visible boxes setting more specific values for:
 *
 * box - deepest box at point
 * html_object_box - html object
 * html_object_pos_x - html object
 * html_object_pos_y - html object
 * object - non html object
 * iframe - iframe
 * url - href or imagemap
 * target - href or imagemap or gadget
 * url_box - href or imagemap
 * imagemap - imagemap
 * gadget - gadget
 * gadget_box - gadget
 * gadget_box_x - gadget
 * gadget_box_y - gadget
 * title - title
 * pointer
 *
 * drag_candidate - first box with scroll
 * padding_left - box with scroll
 * padding_right
 * padding_top
 * padding_bottom
 * scrollbar - inside padding box stops decent
 * scroll_mouse_x - inside padding box stops decent
 * scroll_mouse_y - inside padding box stops decent
 *
 * text_box - text box
 * text_box_x - text_box
 */
static nserror
get_mouse_action_node(html_content *html,
		      int x, int y,
		      struct mouse_action_state *man)
{
	struct box *box;
	int box_x = 0;
	int box_y = 0;

	/* initialise the mouse action state data */
	memset(man, 0, sizeof(struct mouse_action_state));
	man->node = html->layout->node; /* Default dom node to the <HTML> */
	man->result.pointer = BROWSER_POINTER_DEFAULT;

	/* search the box tree for a link, imagemap, form control, or
	 * box with scrollbars
	 */
	box = html->layout;

	/* Consider the margins of the html page now */
	box_x = box->margin[LEFT];
	box_y = box->margin[TOP];

	do {
		/* skip hidden boxes */
		if ((box->style != NULL) &&
		    ((css_computed_visibility(box->style) ==
			CSS_VISIBILITY_HIDDEN ||
			css_computed_pointer_events(box->style) ==
			CSS_POINTER_EVENTS_NONE))) {
			goto next_box;
		}

		if (box->node != NULL) {
			man->node = box->node;
		}

		if (box->object) {
			if (content_get_type(box->object) == CONTENT_HTML) {
				man->html_object.box = box;
				man->html_object.pos_x = box_x;
				man->html_object.pos_y = box_y;
			} else {
				man->object = box->object;
			}
		}

		if (box->iframe) {
			man->iframe = box->iframe;
		}

		if (box->href) {
			man->link.url = box->href;
			man->link.target = box->target;
			man->link.box = box;
			man->link.is_imagemap = false;
		}

		if (box->usemap) {
			man->link.url = imagemap_get(html,
						     box->usemap,
						     box_x,
						     box_y,
						     x, y,
						     &man->link.target);
			man->link.box = box;
			man->link.is_imagemap = true;
		}

		if (box->gadget) {
			man->gadget.control = box->gadget;
			man->gadget.box = box;
			man->gadget.box_x = box_x;
			man->gadget.box_y = box_y;
			if (box->gadget->form) {
				man->gadget.target = box->gadget->form->target;
			}
		}

		if (box->title) {
			man->title = box->title;
		}

		man->result.pointer = get_pointer_shape(box, false);

		if ((box->scroll_x != NULL) ||
		    (box->scroll_y != NULL)) {
			int padding_left;
			int padding_right;
			int padding_top;
			int padding_bottom;

			if (man->drag_candidate == NULL) {
				man->drag_candidate = box;
			}

			padding_left = box_x +
					scrollbar_get_offset(box->scroll_x);
			padding_right = padding_left + box->padding[LEFT] +
					box->width + box->padding[RIGHT];
			padding_top = box_y +
					scrollbar_get_offset(box->scroll_y);
			padding_bottom = padding_top + box->padding[TOP] +
					box->height + box->padding[BOTTOM];

			if ((x > padding_left) &&
			    (x < padding_right) &&
			    (y > padding_top) &&
			    (y < padding_bottom)) {
				/* mouse inside padding box */

				if ((box->scroll_y != NULL) &&
				    (x > (padding_right - SCROLLBAR_WIDTH))) {
					/* mouse above vertical box scroll */

					man->scroll.bar = box->scroll_y;
					man->scroll.mouse_x = x - (padding_right - SCROLLBAR_WIDTH);
					man->scroll.mouse_y = y - padding_top;
					break;

				} else if ((box->scroll_x != NULL) &&
					   (y > (padding_bottom -
							SCROLLBAR_WIDTH))) {
					/* mouse above horizontal box scroll */

					man->scroll.bar = box->scroll_x;
					man->scroll.mouse_x = x - padding_left;
					man->scroll.mouse_y = y - (padding_bottom - SCROLLBAR_WIDTH);
					break;
				}
			}
		}

		if (box->text && !box->object) {
			man->text.box = box;
			man->text.box_x = box_x;
		}

	next_box:
		/* iterate to next box */
		box = box_at_point(&html->unit_len_ctx, box, x, y, &box_x, &box_y);
	} while (box != NULL);

	/* use of box_x, box_y, or content below this point is probably a
	 * mistake; they will refer to the last box returned by box_at_point */

	assert(man->node != NULL);

	return NSERROR_OK;
}


/**
 * process mouse activity on a form gadget
 */
static nserror
gadget_mouse_action(html_content *html,
		    browser_mouse_state mouse,
		    int x, int y,
		    struct mouse_action_state *mas)
{
	struct content *c = (struct content *)html;
	textarea_mouse_status ta_status;
	union content_msg_data msg_data;
	nserror res;
	bool click;
	click = (mouse & (BROWSER_MOUSE_PRESS_1 | BROWSER_MOUSE_PRESS_2 |
			 BROWSER_MOUSE_CLICK_1 | BROWSER_MOUSE_CLICK_2 |
			 BROWSER_MOUSE_DRAG_1 | BROWSER_MOUSE_DRAG_2)) != 0;

	switch (mas->gadget.control->type) {
	case GADGET_SELECT:
		mas->result.status = messages_get("FormSelect");
		mas->result.pointer = BROWSER_POINTER_MENU;
		if (mouse & BROWSER_MOUSE_CLICK_1 &&
		    nsoption_bool(core_select_menu)) {
			html->visible_select_menu = mas->gadget.control;
			res = form_open_select_menu(c,
						    mas->gadget.control,
						    form_select_menu_callback,
						    c);
			if (res != NSERROR_OK) {
				NSLOG(netsurf, ERROR, ("%s",
				      messages_get_errorcode(res)));
				html->visible_select_menu = NULL;
			}
			mas->result.pointer = BROWSER_POINTER_DEFAULT;
		} else if (mouse & BROWSER_MOUSE_CLICK_1) {
			msg_data.select_menu.gadget = mas->gadget.control;
			content_broadcast(c,
					  CONTENT_MSG_SELECTMENU,
					  &msg_data);
		}
		break;

	case GADGET_CHECKBOX:
		/* toggled with the click event (html_activate_check) */
		mas->result.status = messages_get("FormCheckbox");
		break;

	case GADGET_RADIO:
		mas->result.status = messages_get("FormRadio");
		break;

	case GADGET_IMAGE:
		/* This falls through to SUBMIT */
		if (mouse & BROWSER_MOUSE_CLICK_1) {
			struct image_input_coords *coords, *oldcoords;
			/** \todo Find a way to not ignore errors */
			coords = calloc(1, sizeof(*coords));
			if (coords == NULL) {
				return NSERROR_OK;
			}
			coords->x = x - mas->gadget.box_x;
			coords->y = y - mas->gadget.box_y;
			if (dom_node_set_user_data(
				mas->gadget.control->node,
				corestring_dom___ns_key_image_coords_node_data,
				coords,
				html__image_coords_dom_user_data_handler,
				&oldcoords) != DOM_NO_ERR) {
				return NSERROR_OK;
			}
			free(oldcoords);
		}
		fallthrough;

	case GADGET_SUBMIT:
		if (mas->gadget.control->form) {
			static char status_buffer[200];

			snprintf(status_buffer,
				 sizeof status_buffer,
				 messages_get("FormSubmit"),
				 mas->gadget.control->form->action);
			mas->result.status = status_buffer;
			mas->result.pointer = get_pointer_shape(mas->gadget.box,
								false);
			if (mouse & (BROWSER_MOUSE_CLICK_1 |
				     BROWSER_MOUSE_CLICK_2)) {
				mas->result.action = ACTION_SUBMIT;
			}
		} else {
			/* legacy-Windows port: a button outside any form (a
			 * script's button) does nothing to submit, as in other
			 * browsers; it warned "form can not be submitted" */
			mas->result.pointer = get_pointer_shape(mas->gadget.box,
								false);
		}
		break;

	case GADGET_TEXTBOX:
	case GADGET_PASSWORD:
	case GADGET_TEXTAREA:
		if (mas->gadget.control->type == GADGET_TEXTAREA) {
			mas->result.status = messages_get("FormTextarea");
		} else {
			mas->result.status = messages_get("FormTextbox");
		}

		if (click &&
		    (html->selection_type != HTML_SELECTION_TEXTAREA ||
		     html->selection_owner.textarea != mas->gadget.box)) {
			union html_selection_owner sel_owner;
			sel_owner.none = true;
			html_set_selection(html,
					   HTML_SELECTION_NONE,
					   sel_owner,
					   true);
		}

		ta_status = textarea_mouse_action(mas->gadget.control->data.text.ta,
						  mouse,
						  x - mas->gadget.box_x,
						  y - mas->gadget.box_y);

		if (ta_status & TEXTAREA_MOUSE_EDITOR) {
			mas->result.pointer = get_pointer_shape(mas->gadget.box, false);
		} else {
			mas->result.pointer = BROWSER_POINTER_DEFAULT;
			mas->result.status = scrollbar_mouse_status_to_message(ta_status >> 3);
		}
		break;

	case GADGET_HIDDEN:
		/* not possible: no box generated */
		break;

	case GADGET_RESET:
		mas->result.status = messages_get("FormReset");
		break;

	case GADGET_FILE:
		mas->result.status = messages_get("FormFile");
		if (mouse & BROWSER_MOUSE_CLICK_1) {
			msg_data.gadget_click.gadget = mas->gadget.control;
			content_broadcast(c,
					  CONTENT_MSG_GADGETCLICK,
					  &msg_data);
		}
		break;

	case GADGET_BUTTON:
		/* This gadget cannot be activated */
		mas->result.status = messages_get("FormButton");
		break;
	}

	return NSERROR_OK;
}


/**
 * process mouse activity on an iframe
 */
static nserror
iframe_mouse_action(struct browser_window *bw,
		    browser_mouse_state mouse,
		    int x, int y,
		    struct mouse_action_state *mas)
{
	int pos_x, pos_y;
	float scale;

	scale = browser_window_get_scale(bw);

	browser_window_get_position(mas->iframe, false, &pos_x, &pos_y);

	if (mouse & BROWSER_MOUSE_CLICK_1 ||
	    mouse & BROWSER_MOUSE_CLICK_2) {
		browser_window_mouse_click(mas->iframe,
					   mouse,
					   (x * scale) - pos_x,
					   (y * scale) - pos_y);
	} else {
		browser_window_mouse_track(mas->iframe,
					   mouse,
					   (x * scale) - pos_x,
					   (y * scale) - pos_y);
	}
	mas->result.action = ACTION_NOSEND;

	return NSERROR_OK;
}


/**
 * process mouse activity on an html object
 */
static nserror
html_object_mouse_action(html_content *html,
			 struct browser_window *bw,
			 browser_mouse_state mouse,
			 int x, int y,
			 struct mouse_action_state *mas)
{
	bool click;
	click = (mouse & (BROWSER_MOUSE_PRESS_1 | BROWSER_MOUSE_PRESS_2 |
			 BROWSER_MOUSE_CLICK_1 | BROWSER_MOUSE_CLICK_2 |
			 BROWSER_MOUSE_DRAG_1 | BROWSER_MOUSE_DRAG_2)) != 0;

	if (click &&
	    (html->selection_type != HTML_SELECTION_CONTENT ||
	     html->selection_owner.content != mas->html_object.box)) {
		union html_selection_owner sel_owner;
		sel_owner.none = true;
		html_set_selection(html, HTML_SELECTION_NONE, sel_owner, true);
	}

	if (mouse & BROWSER_MOUSE_CLICK_1 ||
	    mouse & BROWSER_MOUSE_CLICK_2) {
		content_mouse_action(mas->html_object.box->object,
				     bw,
				     mouse,
				     x - mas->html_object.pos_x,
				     y - mas->html_object.pos_y);
	} else {
		content_mouse_track(mas->html_object.box->object,
				    bw,
				    mouse,
				    x - mas->html_object.pos_x,
				    y - mas->html_object.pos_y);
	}

	mas->result.action = ACTION_NOSEND;
	return NSERROR_OK;
}


/**
 * determine if a url has a javascript scheme
 *
 * \param urm The url to check.
 * \return true if the url is a javascript scheme else false
 */
static bool is_javascript_navigate_url(nsurl *url)
{
	bool is_js = false;
	lwc_string *scheme;

	scheme = nsurl_get_component(url, NSURL_SCHEME);
	if (scheme != NULL) {
		if (scheme == corestring_lwc_javascript) {
			is_js = true;
		}
		lwc_string_unref(scheme);
	}
	return is_js;
}


/**
 * process mouse activity on a link
 */
static nserror
link_mouse_action(html_content *html,
		  struct browser_window *bw,
		  browser_mouse_state mouse,
		  int x, int y,
		  struct mouse_action_state *mas)
{
	nserror res;
	char *url_s = NULL;
	size_t url_l = 0;
	static char status_buffer[200];
	union content_msg_data msg_data;

	if (nsoption_bool(display_decoded_idn) == true) {
		res = nsurl_get_utf8(mas->link.url, &url_s, &url_l);
		if (res != NSERROR_OK) {
			/* Unable to obtain a decoded IDN. This is not
			 *  a fatal error.  Ensure the string pointer
			 *  is NULL so we use the encoded version.
			 */
			url_s = NULL;
		}
	}

	if (mas->title) {
		snprintf(status_buffer,
			 sizeof status_buffer,
			 "%s: %s",
			 url_s ? url_s : nsurl_access(mas->link.url),
			 mas->title);
	} else {
		snprintf(status_buffer,
			 sizeof status_buffer,
			 "%s",
			 url_s ? url_s : nsurl_access(mas->link.url));
	}

	if (url_s != NULL) {
		free(url_s);
	}

	mas->result.status = status_buffer;

	mas->result.pointer = get_pointer_shape(mas->link.box,
						mas->link.is_imagemap);

	if (mouse & BROWSER_MOUSE_CLICK_1 &&
	    mouse & BROWSER_MOUSE_MOD_1) {
		/* force download of link */
		browser_window_navigate(bw,
					mas->link.url,
					content_get_url((struct content *)html),
					BW_NAVIGATE_DOWNLOAD,
					NULL,
					NULL,
					NULL);

	} else if (mouse & BROWSER_MOUSE_CLICK_2 &&
		   mouse & BROWSER_MOUSE_MOD_1) {
		msg_data.savelink.url = mas->link.url;
		msg_data.savelink.title = mas->title;
		content_broadcast((struct content *)html,
				  CONTENT_MSG_SAVELINK,
				  &msg_data);

	} else if (mouse & (BROWSER_MOUSE_CLICK_1 | BROWSER_MOUSE_CLICK_2)) {
		if (is_javascript_navigate_url(mas->link.url)) {
			mas->result.action = ACTION_JS;
		} else {
			mas->result.action = ACTION_NAVIGATE;
		}
	}

	return NSERROR_OK;
}


static nserror
default_mouse_action_focus(html_content *html, browser_mouse_state mouse)
{
	if (mouse && mouse < BROWSER_MOUSE_MOD_1) {
		/* ensure key presses still act on the browser window */
		union html_focus_owner fo;
		fo.self = true;
		html_set_focus(html, HTML_FOCUS_SELF, fo, true, 0, 0, 0, NULL);
	}

	return NSERROR_OK;
}


/**
 * process mouse activity if it is not anything else
 */
static nserror
default_mouse_action(html_content *html,
		  struct browser_window *bw,
		  browser_mouse_state mouse,
		  int x, int y,
		  struct mouse_action_state *mas)
{
	bool click;
	union html_selection_owner sel_owner;
	struct content *c = (struct content *)html;

	/* frame resizing */
	if (browser_window_frame_resize_start(bw, mouse, x, y, &mas->result.pointer)) {
		if (mouse & (BROWSER_MOUSE_DRAG_1 | BROWSER_MOUSE_DRAG_2)) {
			mas->result.status = messages_get("FrameDrag");
		}
		return default_mouse_action_focus(html, mouse);
	}

	/* clicking in the main page removes the selection from any text areas.
	 */
	
	
	click = (mouse & (BROWSER_MOUSE_PRESS_1 | BROWSER_MOUSE_PRESS_2 |
			 BROWSER_MOUSE_CLICK_1 | BROWSER_MOUSE_CLICK_2 |
			 BROWSER_MOUSE_DRAG_1 | BROWSER_MOUSE_DRAG_2)) != 0;

	if (click && html->focus_type != HTML_FOCUS_SELF) {
		union html_focus_owner fo;
		fo.self = true;
		html_set_focus(html, HTML_FOCUS_SELF, fo, true, 0, 0, 0, NULL);
	}
	if (click && html->selection_type != HTML_SELECTION_SELF) {
		sel_owner.none = true;
		html_set_selection(html, HTML_SELECTION_NONE, sel_owner, true);
	}

	if (mas->text.box) {
		int pixel_offset;
		size_t idx;
		plot_font_style_t fstyle;

		font_plot_style_from_css(&html->unit_len_ctx,
					 mas->text.box->style,
					 &fstyle);

		guit->layout->position(&fstyle,
				       mas->text.box->text,
				       mas->text.box->length,
				       x - mas->text.box_x,
				       &idx,
				       &pixel_offset);

		if (selection_click(html->sel,
				    html->bw,
				    mouse,
				    mas->text.box->byte_offset + idx)) {
			/* key presses must be directed at the
			 * main browser window, paste text
			 * operations ignored */
			html_drag_type drag_type;
			union html_drag_owner drag_owner;

			if (selection_dragging(html->sel)) {
				drag_type = HTML_DRAG_SELECTION;
				drag_owner.no_owner = true;
				html_set_drag_type(html,
						   drag_type,
						   drag_owner,
						   NULL);
				mas->result.status = messages_get("Selecting");
			}

			if (selection_active(html->sel)) {
				sel_owner.none = false;
				html_set_selection(html, HTML_SELECTION_SELF,
						   sel_owner, true);
			} else if (click && html->selection_type != HTML_SELECTION_NONE) {
				sel_owner.none = true;
				html_set_selection(html, HTML_SELECTION_NONE,
						   sel_owner, true);
			}

			return default_mouse_action_focus(html, mouse);
		}

	} else if (mouse & BROWSER_MOUSE_PRESS_1) {
		sel_owner.none = true;
		selection_clear(html->sel, true);
	}

	if (selection_active(html->sel)) {
		sel_owner.none = false;
		html_set_selection(html, HTML_SELECTION_SELF, sel_owner, true);
	} else if (click && html->selection_type != HTML_SELECTION_NONE) {
		sel_owner.none = true;
		html_set_selection(html, HTML_SELECTION_NONE, sel_owner, true);
	}

	if (mas->title) {
		mas->result.status = mas->title;
	}

	if (mouse & BROWSER_MOUSE_DRAG_1) {
		if (mouse & BROWSER_MOUSE_MOD_2) {
			union content_msg_data msg_data;
			msg_data.dragsave.type = CONTENT_SAVE_COMPLETE;
			msg_data.dragsave.content = NULL;
			content_broadcast(c, CONTENT_MSG_DRAGSAVE, &msg_data);
		} else {
			if (mas->drag_candidate == NULL) {
				browser_window_page_drag_start(bw, x, y);
			} else {
				html_box_drag_start(mas->drag_candidate, x, y);
			}
			mas->result.pointer = BROWSER_POINTER_MOVE;
		}
	} else if (mouse & BROWSER_MOUSE_DRAG_2) {
		if (mouse & BROWSER_MOUSE_MOD_2) {
			union content_msg_data msg_data;
			msg_data.dragsave.type = CONTENT_SAVE_SOURCE;
			msg_data.dragsave.content = NULL;
			content_broadcast(c, CONTENT_MSG_DRAGSAVE, &msg_data);
		} else {
			if (mas->drag_candidate == NULL) {
				browser_window_page_drag_start(bw, x, y);
			} else {
				html_box_drag_start(mas->drag_candidate, x, y);
			}
			mas->result.pointer = BROWSER_POINTER_MOVE;
		}
	}


	return default_mouse_action_focus(html, mouse);
}


/* ---- dynamic pseudo-classes, labels and details ----------------------
 *
 * :hover, :active, :focus, :focus-within, :target and :checked are
 * matched from html->dyn (css/select.c), which also records which
 * elements the style sheets test each state on, and whether a test was
 * made while styling another element. When a state changes:
 * - if a changed element's state styles another element (li:hover > ul),
 *   the box tree is rebuilt (html_reconvert_mark, at most every
 *   RECONVERT_IDLE_MS): that can show or hide boxes;
 * - if only its own rules test it (a:hover { color: red }), it and what
 *   it contains are restyled in place (html_restyle_in_place), which
 *   costs no layout; a style that would change layout rebuilds instead.
 */

/** Longest ancestor chain compared */
#define DYN_CHAIN_MAX 512

/** Most radios one click unchecks that are tracked for restyling */
#define DYN_GROUP_MAX 64

/**
 * Fill \a out with \a n and its ancestors, nearest first.
 *
 * The pointers are not refed: the tree holds them, and nothing runs
 * while they are used.
 *
 * \return how many were stored
 */
static int dyn_chain(dom_node *n, dom_node **out)
{
	dom_node *parent;
	int count = 0;

	while (n != NULL && count < DYN_CHAIN_MAX) {
		out[count++] = n;
		if (dom_node_get_parent_node(n, &parent) != DOM_NO_ERR)
			break;
		if (parent != NULL)
			dom_node_unref(parent);
		n = parent;
	}
	return count;
}


/**
 * Restyle after a state moved from \a old to \a now (dyn already holds
 * the new state). The elements whose state changed are those in one
 * ancestor chain and not the other; \a chain_any and \a chain_other are
 * the probe flags that matter on them, \a leaf_any and \a leaf_other
 * those that matter on \a old and \a now themselves (for :focus, which
 * doesn't cover ancestors).
 */
static void dyn_update(html_content *html, dom_node *old, dom_node *now,
		unsigned int chain_any, unsigned int chain_other,
		unsigned int leaf_any, unsigned int leaf_other)
{
	static dom_node *a[DYN_CHAIN_MAX];
	static dom_node *b[DYN_CHAIN_MAX];
	dom_node **list[2];
	dom_node *target[2];
	int count[2];
	int na;
	int nb;
	int k;
	int i;
	bool rebuild = false;

	if ((html->dyn.seen & (chain_any | leaf_any)) == 0)
		return;
	/* legacy-Windows port: no box tree yet (a script focused an element
	 * while the page parses): nothing to restyle, the first build reads
	 * the new state; a rebuild now would style the page before its
	 * stylesheets are in */
	if (html->layout == NULL)
		return;

	na = dyn_chain(old, a);
	nb = dyn_chain(now, b);
	while (na > 0 && nb > 0 && a[na - 1] == b[nb - 1]) {
		na--;
		nb--;
	}
	list[0] = a;
	list[1] = b;
	count[0] = na;
	count[1] = nb;

	for (k = 0; k < 2; k++) {
		target[k] = NULL;
		for (i = 0; i < count[k]; i++) {
			unsigned int f = nscss_dyn_probe_flags(&html->dyn,
					list[k][i]);
			unsigned int any = chain_any | (i == 0 ? leaf_any : 0);
			unsigned int other = chain_other |
					(i == 0 ? leaf_other : 0);

			if ((f & other) != 0)
				rebuild = true;
			if ((f & any) != 0)
				target[k] = list[k][i];	/* the outermost */
		}
	}

	for (k = 0; k < 2 && !rebuild; k++) {
		if (target[k] != NULL &&
				!html_restyle_in_place(html, target[k]))
			rebuild = true;
	}
	if (rebuild)
		html_reconvert_mark(html);
}


/**
 * Set a refed state node to \a node, restyling what changed.
 *
 * \return the previous node, still refed: the caller unrefs it
 */
static dom_node *dyn_swap(dom_node **slot, dom_node *node)
{
	dom_node *old = *slot;

	if (node != NULL)
		dom_node_ref(node);
	*slot = node;
	return old;
}


/**
 * The element under the pointer is now \a node.
 */
static void html_dyn_set_hover(html_content *html, dom_node *node)
{
	dom_node *old;

	if (node == html->dyn.hover)
		return;

	old = dyn_swap(&html->dyn.hover, node);
	dyn_update(html, old, node, NSCSS_DYN_ANY(CSS_DYN_PROBE_HOVER),
			NSCSS_DYN_OTHER(CSS_DYN_PROBE_HOVER), 0, 0);
	if (old != NULL)
		dom_node_unref(old);
}


/**
 * The element being pressed is now \a node (NULL when released).
 */
static void html_dyn_set_active(html_content *html, dom_node *node)
{
	dom_node *old;

	if (node == html->dyn.active)
		return;

	old = dyn_swap(&html->dyn.active, node);
	dyn_update(html, old, node, NSCSS_DYN_ANY(CSS_DYN_PROBE_ACTIVE),
			NSCSS_DYN_OTHER(CSS_DYN_PROBE_ACTIVE), 0, 0);
	if (old != NULL)
		dom_node_unref(old);
}


/* exported function documented in html/private.h */
void html_dyn_set_focus(html_content *html, dom_node *node)
{
	dom_node *old;

	if (node == html->dyn.focus)
		return;

	old = dyn_swap(&html->dyn.focus, node);
	dyn_update(html, old, node,
			NSCSS_DYN_ANY(CSS_DYN_PROBE_FOCUS_WITHIN),
			NSCSS_DYN_OTHER(CSS_DYN_PROBE_FOCUS_WITHIN),
			NSCSS_DYN_ANY(CSS_DYN_PROBE_FOCUS),
			NSCSS_DYN_OTHER(CSS_DYN_PROBE_FOCUS));

	/* blur and focusout, then focus and focusin, as browsers send
	 * them; only built when a script listens */
	if (old != NULL) {
		if (macsurf_qjs_event_type_live("blur"))
			(void) fire_generic_dom_event(corestring_dom_blur,
					old, false, false);
		if (macsurf_qjs_event_type_live("focusout"))
			(void) fire_generic_dom_event(corestring_dom_focusout,
					old, true, false);
	}
	/* a listener may have moved the focus again */
	if (node != NULL && node == html->dyn.focus) {
		if (macsurf_qjs_event_type_live("focus"))
			(void) fire_generic_dom_event(corestring_dom_focus,
					node, false, false);
		if (macsurf_qjs_event_type_live("focusin"))
			(void) fire_generic_dom_event(corestring_dom_focusin,
					node, true, false);
	}
	if (old != NULL)
		dom_node_unref(old);
}


/* exported function documented in html/private.h */
void html_dyn_set_target(html_content *html, lwc_string *frag)
{
	nscss_dyn_state *dyn = &html->dyn;

	if (frag != NULL && lwc_string_length(frag) == 0)
		frag = NULL;
	if (frag == dyn->target)
		return;

	if ((dyn->seen & NSCSS_DYN_ANY(CSS_DYN_PROBE_TARGET)) != 0)
		html_reconvert_mark(html);

	if (frag != NULL)
		lwc_string_ref(frag);
	if (dyn->target != NULL)
		lwc_string_unref(dyn->target);
	dyn->target = frag;
}


/** An element's HTML type, or DOM_HTML_ELEMENT_TYPE__UNKNOWN */
static dom_html_element_type dyn_tag(dom_node *node)
{
	dom_node_type type;
	dom_html_element_type tag;

	if (node == NULL ||
			dom_node_get_node_type(node, &type) != DOM_NO_ERR ||
			type != DOM_ELEMENT_NODE ||
			dom_html_element_get_tag_type(node, &tag) != DOM_NO_ERR)
		return DOM_HTML_ELEMENT_TYPE__UNKNOWN;
	return tag;
}


/** An input's type: 1 checkbox, 2 radio, 3 hidden, 0 anything else */
static int dyn_input_kind(dom_node *node)
{
	dom_string *type = NULL;
	int kind = 0;

	if (dyn_tag(node) != DOM_HTML_ELEMENT_TYPE_INPUT)
		return 0;
	if (dom_element_get_attribute(node, corestring_dom_type,
			&type) != DOM_NO_ERR || type == NULL)
		return 0;
	if (dom_string_caseless_isequal(type, corestring_dom_checkbox))
		kind = 1;
	else if (dom_string_caseless_isequal(type, corestring_dom_radio))
		kind = 2;
	else if (dom_string_caseless_isequal(type, corestring_dom_hidden))
		kind = 3;
	dom_string_unref(type);
	return kind;
}


/** Whether an element is interactive content, which keeps a click on
 * it from activating an enclosing label or summary */
static bool dyn_interactive(dom_node *node)
{
	bool has = false;

	switch (dyn_tag(node)) {
	case DOM_HTML_ELEMENT_TYPE_A:
		return dom_element_has_attribute(node, corestring_dom_href,
				&has) == DOM_NO_ERR && has;
	case DOM_HTML_ELEMENT_TYPE_BUTTON:
	case DOM_HTML_ELEMENT_TYPE_SELECT:
	case DOM_HTML_ELEMENT_TYPE_TEXTAREA:
		return true;
	case DOM_HTML_ELEMENT_TYPE_INPUT:
		return dyn_input_kind(node) != 3;
	default:
		return false;
	}
}


/**
 * The element a click on \a node focuses: the nearest focusable one at
 * or above it, or NULL.
 */
static int ed_attr(dom_node *n);

static dom_node *dyn_focusable(dom_node *node)
{
	dom_node *parent;
	int depth = 0;
	bool has;

	while (node != NULL && depth++ < DYN_CHAIN_MAX) {
		switch (dyn_tag(node)) {
		case DOM_HTML_ELEMENT_TYPE_AREA:
		case DOM_HTML_ELEMENT_TYPE_SUMMARY:
			return node;
		case DOM_HTML_ELEMENT_TYPE__UNKNOWN:
			break;
		default:
			if (dyn_interactive(node))
				return node;
			has = false;
			if (dom_element_has_attribute(node,
					corestring_dom_tabindex,
					&has) == DOM_NO_ERR && has)
				return node;
			/* an editing host (contenteditable) is focusable */
			if (ed_attr(node) == 1)
				return node;
			break;
		}
		if (dom_node_get_parent_node(node, &parent) != DOM_NO_ERR)
			return NULL;
		if (parent != NULL)
			dom_node_unref(parent);
		node = parent;
	}
	return NULL;
}


/**
 * The nearest ancestor-or-self of \a node of type \a tag, stopping at
 * interactive content. Not refed.
 */
static dom_node *dyn_activating(dom_node *node, dom_html_element_type tag)
{
	dom_node *parent;
	int depth = 0;

	while (node != NULL && depth++ < DYN_CHAIN_MAX) {
		if (dyn_tag(node) == tag)
			return node;
		if (dyn_interactive(node))
			return NULL;
		if (dom_node_get_parent_node(node, &parent) != DOM_NO_ERR)
			return NULL;
		if (parent != NULL)
			dom_node_unref(parent);
		node = parent;
	}
	return NULL;
}


/** Keep a checkbox or radio's form control in step with its DOM state */
static void dyn_sync_control(html_content *html, dom_node *input,
		bool checked)
{
	struct form_control *ctl;

	(void) dom_html_input_element_set_checked(
			(dom_html_input_element *) input, checked);
	ctl = html_forms_control_for_node(html, input);
	if (ctl != NULL) {
		ctl->selected = checked;
		if (ctl->box != NULL)
			html__redraw_a_box(html, ctl->box);
	}
}


/**
 * Check \a radio and uncheck the others in its group (same name, same
 * form), formless ones included.
 *
 * \return how many were unchecked and stored in \a changed
 */
static int dyn_radio_set(html_content *html, dom_node *radio,
		dom_node **changed, int max)
{
	dom_string *name = NULL;
	dom_html_form_element *form = NULL;
	dom_nodelist *list = NULL;
	uint32_t len = 0;
	uint32_t i;
	int n = 0;

	if (dom_element_get_attribute(radio, corestring_dom_name,
			&name) != DOM_NO_ERR || name == NULL ||
			dom_string_length(name) == 0) {
		goto done;
	}
	(void) dom_html_input_element_get_form(
			(dom_html_input_element *) radio, &form);
	if (dom_document_get_elements_by_tag_name(html->document,
			corestring_dom_input, &list) != DOM_NO_ERR ||
			list == NULL) {
		goto done;
	}
	(void) dom_nodelist_get_length(list, &len);
	for (i = 0; i < len; i++) {
		dom_node *o = NULL;
		dom_string *oname = NULL;
		dom_html_form_element *oform = NULL;
		bool checked = false;

		if (dom_nodelist_item(list, i, &o) != DOM_NO_ERR || o == NULL)
			continue;
		if (o != radio && dyn_input_kind(o) == 2 &&
				dom_element_get_attribute(o,
				corestring_dom_name, &oname) == DOM_NO_ERR &&
				oname != NULL &&
				dom_string_isequal(oname, name) &&
				dom_html_input_element_get_form(
				(dom_html_input_element *) o,
				&oform) == DOM_NO_ERR && oform == form &&
				dom_html_input_element_get_checked(
				(dom_html_input_element *) o,
				&checked) == DOM_NO_ERR && checked) {
			dyn_sync_control(html, o, false);
			if (n < max) {
				dom_node_ref(o);
				changed[n++] = o;
			}
		}
		if (oform != NULL)
			dom_node_unref(oform);
		if (oname != NULL)
			dom_string_unref(oname);
		dom_node_unref(o);
	}
	dom_nodelist_unref(list);

done:
	if (form != NULL)
		dom_node_unref(form);
	if (name != NULL)
		dom_string_unref(name);
	dyn_sync_control(html, radio, true);
	return n;
}


/**
 * Activate a checkbox or radio, by a click on it or on its label: toggle
 * it, send the click (unless \a fire_click is false), put it back if a
 * listener cancelled that, else send input and change, and restyle if a
 * style sheet tests :checked on what changed.
 */
static void html_activate_check(html_content *html, dom_node *input,
		int kind, bool fire_click)
{
	dom_node *changed[DYN_GROUP_MAX];
	unsigned int mask = NSCSS_DYN_ANY(CSS_DYN_PROBE_CHECKED);
	bool was = false;
	bool need;
	int n = 0;
	int i;

	(void) dom_html_input_element_get_checked(
			(dom_html_input_element *) input, &was);
	if (kind == 1) {
		dyn_sync_control(html, input, !was);
	} else if (!was) {
		n = dyn_radio_set(html, input, changed, DYN_GROUP_MAX);
	}

	if (fire_click && !fire_generic_dom_event(corestring_dom_click,
			input, true, true)) {
		/* cancelled */
		dyn_sync_control(html, input, was);
		for (i = 0; i < n; i++)
			dyn_sync_control(html, changed[i], true);
		goto out;
	}

	if (kind == 2 && was)
		goto out;

	(void) fire_generic_dom_event(corestring_dom_input, input, true,
			false);
	(void) fire_generic_dom_event(corestring_dom_change, input, true,
			false);

	need = (nscss_dyn_probe_flags(&html->dyn, input) & mask) != 0;
	for (i = 0; i < n && !need; i++)
		need = (nscss_dyn_probe_flags(&html->dyn, changed[i]) &
				mask) != 0;
	if (need)
		html_reconvert_mark(html);

out:
	for (i = 0; i < n; i++)
		dom_node_unref(changed[i]);
}


/**
 * The control a label stands for: its for= element, else the first
 * labelable element inside it. Refed.
 */
static dom_node *dyn_label_control(html_content *html, dom_node *node,
		int depth)
{
	dom_node *child = NULL;
	dom_node *next;
	dom_node *found = NULL;
	dom_string *id = NULL;

	if (depth == 0) {
		if (dom_element_get_attribute(node, corestring_dom_for,
				&id) == DOM_NO_ERR && id != NULL) {
			dom_element *el = NULL;

			if (dom_string_length(id) > 0)
				(void) dom_document_get_element_by_id(
						html->document, id, &el);
			dom_string_unref(id);
			return (dom_node *) el;
		}
	} else {
		switch (dyn_tag(node)) {
		case DOM_HTML_ELEMENT_TYPE_INPUT:
			if (dyn_input_kind(node) == 3)
				break;
			/* fall through */
		case DOM_HTML_ELEMENT_TYPE_BUTTON:
		case DOM_HTML_ELEMENT_TYPE_SELECT:
		case DOM_HTML_ELEMENT_TYPE_TEXTAREA:
			dom_node_ref(node);
			return node;
		default:
			break;
		}
	}
	if (depth > 64)
		return NULL;

	if (dom_node_get_first_child(node, &child) != DOM_NO_ERR)
		return NULL;
	while (child != NULL && found == NULL) {
		found = dyn_label_control(html, child, depth + 1);
		if (dom_node_get_next_sibling(child, &next) != DOM_NO_ERR)
			next = NULL;
		dom_node_unref(child);
		child = next;
	}
	if (child != NULL)
		dom_node_unref(child);
	return found;
}


/**
 * Open or close a details element, as a click on its summary does.
 */
static void dyn_toggle_details(html_content *html, dom_node *details)
{
	bool open = false;
	dom_string *empty = NULL;

	if (dom_element_has_attribute(details, corestring_dom_open,
			&open) != DOM_NO_ERR)
		return;
	if (open) {
		(void) dom_element_remove_attribute(details,
				corestring_dom_open);
	} else if (dom_string_create((const uint8_t *) "", 0,
			&empty) == DOM_NO_ERR) {
		(void) dom_element_set_attribute(details,
				corestring_dom_open, empty);
		dom_string_unref(empty);
	}
	html_reconvert_mark(html);
	(void) fire_generic_dom_event(corestring_dom_toggle, details, false,
			false);
}


static void html_click_default(html_content *html, dom_node *node,
		bool move_focus);

/* ---- focus by keyboard and script ------------------------------------ */

/** Whether an element is a text field with its own caret widget */
static struct form_control *dyn_text_control(html_content *html,
		dom_node *el)
{
	struct form_control *ctl;
	dom_html_element_type tag = dyn_tag(el);

	if (tag != DOM_HTML_ELEMENT_TYPE_INPUT &&
			tag != DOM_HTML_ELEMENT_TYPE_TEXTAREA)
		return NULL;
	ctl = html_forms_control_for_node(html, el);
	if (ctl == NULL || ctl->box == NULL ||
			(ctl->type != GADGET_TEXTBOX &&
			ctl->type != GADGET_PASSWORD &&
			ctl->type != GADGET_TEXTAREA) ||
			ctl->data.text.ta == NULL)
		return NULL;
	return ctl;
}


/**
 * Move the focus to \a el (NULL for none). \a visible: moved by keyboard,
 * so :focus-visible shows it. \a caret: put the caret in a text field.
 */
static void html_focus_element(html_content *html, dom_node *el,
		bool visible, bool caret)
{
	struct form_control *ctl = (el != NULL) ?
			dyn_text_control(html, el) : NULL;
	bool was_visible = html->dyn.focus_visible;
	bool keep_text = false;

	html->dyn.focus_visible = visible;

	if (ctl != NULL) {
		if (html->focus_type == HTML_FOCUS_TEXTAREA &&
				html->focus_owner.textarea == ctl->box) {
			keep_text = true;
		} else if (caret) {
			/* the widget takes the html focus (box_textarea.c) */
			textarea_set_caret(ctl->data.text.ta, 0);
			keep_text = true;
		}
	}
	if (!keep_text && html->focus_type == HTML_FOCUS_TEXTAREA) {
		struct box *tb = html->focus_owner.textarea;
		union html_focus_owner fo;

		if (tb != NULL && tb->gadget != NULL &&
				tb->gadget->data.text.ta != NULL)
			textarea_set_caret(tb->gadget->data.text.ta, -1);
		fo.self = true;
		html_set_focus(html, HTML_FOCUS_SELF, fo, true, 0, 0, 0, NULL);
	}

	if (el != NULL && el == html->dyn.focus && was_visible != visible &&
			(nscss_dyn_probe_flags(&html->dyn, el) &
			NSCSS_DYN_ANY(CSS_DYN_PROBE_FOCUS)) != 0) {
		/* the same element, shown or no longer shown */
		if (!html_restyle_in_place(html, el))
			html_reconvert_mark(html);
	}
	html_dyn_set_focus(html, el);
}


/** Scroll the window to show an element's box, if it has one */
static void dyn_scroll_to(html_content *html, dom_node *el)
{
	struct box *box = box_for_node(el);
	union content_msg_data msg_data;
	int x, y;

	if (box == NULL)
		return;
	box_coords(box, &x, &y);
	msg_data.scroll.area = true;
	msg_data.scroll.x0 = x;
	msg_data.scroll.y0 = y;
	msg_data.scroll.x1 = x + box->padding[LEFT] + box->width +
			box->padding[RIGHT];
	msg_data.scroll.y1 = y + box->padding[TOP] + box->height +
			box->padding[BOTTOM];
	content_broadcast(&html->base, CONTENT_MSG_SCROLL, &msg_data);
}


/**
 * Whether an element can take the focus: links, form controls that
 * aren't disabled, summaries, and anything with tabindex; \a sequential
 * leaves out tabindex="-1" (Tab skips it, script and clicks don't).
 * It must also be shown.
 */
/* legacy-Windows port: need_box false lets a script focus an element whose
 * box is not built yet (focus() while the page parses, or right after a
 * script added it), as browsers do */
static bool media_ui_node(dom_node *node);

static bool dyn_can_focus_ex(dom_node *el, bool sequential, bool need_box)
{
	dom_string *ti = NULL;
	struct box *box;
	bool ok = false;
	bool has = false;

	switch (dyn_tag(el)) {
	case DOM_HTML_ELEMENT_TYPE_A:
	case DOM_HTML_ELEMENT_TYPE_AREA:
		ok = dom_element_has_attribute(el, corestring_dom_href,
				&has) == DOM_NO_ERR && has;
		break;
	case DOM_HTML_ELEMENT_TYPE_BUTTON:
	case DOM_HTML_ELEMENT_TYPE_SELECT:
	case DOM_HTML_ELEMENT_TYPE_TEXTAREA:
	case DOM_HTML_ELEMENT_TYPE_SUMMARY:
		ok = true;
		break;
	case DOM_HTML_ELEMENT_TYPE_INPUT:
		ok = dyn_input_kind(el) != 3;
		break;
	case DOM_HTML_ELEMENT_TYPE_AUDIO:
	case DOM_HTML_ELEMENT_TYPE_VIDEO:
		/* <audio controls> and <video controls> when their controls
		 * are drawn (a replaced box: scripting is on), so keys can
		 * drive them (legacy-Windows port, html/media_ui.h) */
		box = box_for_node(el);
		ok = box != NULL && (box->flags & REPLACE_DIM) &&
				media_ui_node(el);
		break;
	case DOM_HTML_ELEMENT_TYPE__UNKNOWN:
		return false;
	default:
		break;
	}

	if (dom_element_get_attribute(el, corestring_dom_tabindex,
			&ti) == DOM_NO_ERR && ti != NULL) {
		ok = !(sequential && dom_string_length(ti) > 0 &&
				dom_string_data(ti)[0] == '-');
		dom_string_unref(ti);
	}
	if (!ok)
		return false;

	has = false;
	if (dom_element_has_attribute(el, corestring_dom_disabled,
			&has) == DOM_NO_ERR && has)
		return false;

	box = box_for_node(el);
	if (box == NULL && !need_box)
		return true;
	return box != NULL && box->style != NULL &&
		css_computed_visibility(box->style) != CSS_VISIBILITY_HIDDEN;
}

static bool dyn_can_focus(dom_node *el, bool sequential)
{
	return dyn_can_focus_ex(el, sequential, true);
}


/** State of a walk for the next or previous focusable element */
struct dyn_tab_walk {
	dom_node *cur;
	bool seen;
	dom_node *prev;
	dom_node *next;
	dom_node *first;
	dom_node *last;
};

static void dyn_tab_walk(dom_node *n, struct dyn_tab_walk *w, int depth)
{
	dom_node *child = NULL;
	dom_node *next;

	if (depth > DYN_CHAIN_MAX || dyn_tag(n) ==
			DOM_HTML_ELEMENT_TYPE__UNKNOWN)
		return;

	if (dyn_can_focus(n, true)) {
		if (w->first == NULL)
			w->first = n;
		if (n == w->cur)
			w->seen = true;
		else if (!w->seen)
			w->prev = n;
		else if (w->next == NULL)
			w->next = n;
		w->last = n;
	}

	if (dom_node_get_first_child(n, &child) != DOM_NO_ERR)
		return;
	while (child != NULL) {
		dyn_tab_walk(child, w, depth + 1);
		if (dom_node_get_next_sibling(child, &next) != DOM_NO_ERR)
			next = NULL;
		dom_node_unref(child);
		child = next;
	}
}


/* exported function documented in html/private.h */
bool html_focus_move(html_content *html, bool forward)
{
	struct dyn_tab_walk w;
	dom_node *root = NULL;
	dom_node *to;

	if (html->document == NULL ||
			dom_document_get_document_element(html->document,
			(void *) &root) != DOM_NO_ERR || root == NULL)
		return false;

	memset(&w, 0, sizeof(w));
	w.cur = html->dyn.focus;
	dyn_tab_walk(root, &w, 0);
	dom_node_unref(root);

	if (forward)
		to = (w.next != NULL) ? w.next : w.first;
	else
		to = (w.seen && w.prev != NULL) ? w.prev : w.last;
	if (to == NULL)
		return false;

	html_focus_element(html, to, true, true);
	dyn_scroll_to(html, to);
	return true;
}


/**
 * Enter or Space on the focused element: what a click on it does.
 *
 * \return true if the key was used
 */
static bool html_focus_activate(html_content *html, uint32_t key)
{
	dom_node *el = html->dyn.focus;
	struct form_control *ctl;
	dom_html_element_type tag;
	int kind;
	bool enter = (key == NS_KEY_CR || key == NS_KEY_NL);

	if (el == NULL || (!enter && key != ' '))
		return false;

	tag = dyn_tag(el);
	kind = dyn_input_kind(el);

	if (kind == 1 || kind == 2) {
		if (enter)
			return false;
		html_activate_check(html, el, kind, true);
		return true;
	}

	if (tag == DOM_HTML_ELEMENT_TYPE_A ||
			tag == DOM_HTML_ELEMENT_TYPE_AREA) {
		struct box *box = box_for_node(el);

		if (!enter)
			return false;
		if (fire_generic_dom_event(corestring_dom_click, el, true,
				true) && box != NULL && box->href != NULL &&
				html->bw != NULL) {
			(void) browser_window_navigate(
					browser_window_find_target(html->bw,
					box->target, 0),
					box->href, content_get_url(&html->base),
					BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
		}
		return true;
	}

	if (tag == DOM_HTML_ELEMENT_TYPE_SUMMARY ||
			tag == DOM_HTML_ELEMENT_TYPE_BUTTON ||
			tag == DOM_HTML_ELEMENT_TYPE_INPUT) {
		if (tag == DOM_HTML_ELEMENT_TYPE_INPUT &&
				dyn_text_control(html, el) != NULL)
			return false;
		if (!fire_generic_dom_event(corestring_dom_click, el, true,
				true))
			return true;
		if (tag == DOM_HTML_ELEMENT_TYPE_SUMMARY) {
			html_click_default(html, el, false);
			return true;
		}
		ctl = html_forms_control_for_node(html, el);
		if (ctl != NULL && ctl->form != NULL && html->bw != NULL &&
				(ctl->type == GADGET_SUBMIT ||
				ctl->type == GADGET_IMAGE) &&
				form_fire_submit(ctl->form)) {
			(void) form_submit(content_get_url(&html->base),
					html->bw, ctl->form, ctl);
		}
		return true;
	}

	return false;
}


/* exported function documented in html/private.h */
void html_script_focus(html_content *html, dom_node *node, bool on)
{
	if (!on) {
		if (node == html->dyn.focus)
			html_focus_element(html, NULL, false, false);
		return;
	}
	if (node == NULL || !dyn_can_focus_ex(node, false,
			html->layout != NULL && !html->reconvert_pending))
		return;
	html_focus_element(html, node, html->dyn.focus_visible, true);
	dyn_scroll_to(html, node);
}


/* exported function documented in html/private.h */
/* exported interface documented in html/private.h */
bool html_script_submit(html_content *html, dom_node *form_node,
		dom_node *submitter, bool fire)
{
	struct form *f;
	struct form_control *ctl = NULL;

	if (html == NULL || form_node == NULL || html->bw == NULL)
		return false;
	for (f = html->forms; f != NULL; f = f->prev) {
		if (f->node == form_node)
			break;
	}
	if (f == NULL)
		return false;
	if (submitter != NULL) {
		ctl = html_forms_control_for_node(html, submitter);
		if (ctl != NULL && ctl->form != f)
			ctl = NULL;
	}
	if (fire && !form_fire_submit(f))
		return true;
	(void) form_submit(content_get_url(&html->base), html->bw, f, ctl);
	return true;
}


void html_script_click(html_content *html, dom_node *node)
{
	int kind = dyn_input_kind(node);

	if (kind == 1 || kind == 2) {
		html_activate_check(html, node, kind, true);
	} else if (fire_generic_dom_event(corestring_dom_click, node, true,
			true)) {
		html_click_default(html, node, false);
	}
}


/**
 * What an uncancelled click on \a node does besides its listeners and
 * links: a label activates its control, a summary opens or closes its
 * details. Moves the focus.
 */
static void html_click_default(html_content *html, dom_node *node,
		bool move_focus)
{
	dom_node *el;
	dom_node *focus;

	focus = dyn_focusable(node);

	el = dyn_activating(node, DOM_HTML_ELEMENT_TYPE_LABEL);
	if (el != NULL) {
		dom_node *ctl = dyn_label_control(html, el, 0);

		if (ctl != NULL) {
			int kind = dyn_input_kind(ctl);

			if (kind == 1 || kind == 2) {
				html_activate_check(html, ctl, kind, true);
			} else {
				(void) fire_generic_dom_event(
						corestring_dom_click, ctl,
						true, true);
			}
			if (move_focus)
				html_focus_element(html, ctl, false, true);
			dom_node_unref(ctl);
			return;
		}
	}

	el = dyn_activating(node, DOM_HTML_ELEMENT_TYPE_SUMMARY);
	if (el != NULL) {
		dom_node *parent = NULL;

		if (dom_node_get_parent_node(el, &parent) == DOM_NO_ERR &&
				parent != NULL) {
			if (dyn_tag(parent) == DOM_HTML_ELEMENT_TYPE_DETAILS)
				dyn_toggle_details(html, parent);
			dom_node_unref(parent);
		}
	}

	if (move_focus)
		html_focus_element(html, focus, false, false);
}


/* ---- HTML drag and drop ------------------------------------------------
 *
 * legacy-Windows port.  A button-1 drag that starts on a draggable element
 * fires dragstart there; unless that is cancelled, the drag belongs to the
 * page (HTML_DRAG_DND) instead of selecting text.  Each move fires drag at
 * the source, dragleave/dragenter as the element under the pointer changes,
 * and dragover at it; a dragover that is cancelled means that element takes
 * the drop.  Release fires drop there (if it did) and dragend at the source.
 * html5_dom.js gives every one of these events the drag's DataTransfer.
 * Each type is fired only if the page listens for it (cheap on slow
 * machines), except that with no dragover listener nothing takes a drop.
 */
void macsurf_qjs_dnd_begin(void);
static bool ed_click(html_content *html, dom_node *target, int x, int y);
static bool ed_key(html_content *html, uint32_t key);

static bool dnd_fire(dom_string *type, dom_node *node, bool cancelable,
		int x, int y)
{
	bool r;
	char name[16];
	size_t len = dom_string_byte_length(type);

	if (node == NULL || len >= sizeof(name))
		return true;
	memcpy(name, dom_string_data(type), len);
	name[len] = '\0';
	if (!macsurf_qjs_event_type_live(name))
		return true;
	macsurf_qjs_set_event_detail(x, y, 0, 0, 0);
	r = fire_generic_dom_event(type, node, true, cancelable);
	macsurf_qjs_set_event_detail(0, 0, 0, 0, 0);
	return r;
}

/* ASCII case-insensitive comparison of a DOM string with s */
static bool dnd_ieq(dom_string *ds, const char *s)
{
	const char *d = dom_string_data(ds);
	size_t i, len = dom_string_byte_length(ds);

	if (len != strlen(s))
		return false;
	for (i = 0; i < len; i++) {
		char c = d[i];
		if (c >= 'A' && c <= 'Z') c = (char) (c - 'A' + 'a');
		if (c != s[i]) return false;
	}
	return true;
}

/* the element a drag starting at node drags (referenced), or NULL: the
 * nearest one with draggable="true", or an image or link, which are
 * draggable by default (only when the page listens for dragstart, so
 * dragging over links still selects text on other pages) */
static dom_node *dnd_find_source(dom_node *start)
{
	dom_node *n, *parent;
	dom_string *attr = NULL, *v, *tag;
	dom_node_type t;
	dom_node *found = NULL;
	bool stop = false, has;

	if (start == NULL ||
			dom_string_create((const uint8_t *) "draggable", 9,
				&attr) != DOM_NO_ERR)
		return NULL;
	n = dom_node_ref(start);
	while (n != NULL && !stop) {
		if (dom_node_get_node_type(n, &t) == DOM_NO_ERR &&
				t == DOM_ELEMENT_NODE) {
			v = NULL;
			if (dom_element_get_attribute(n, attr, &v) ==
					DOM_NO_ERR && v != NULL) {
				if (dnd_ieq(v, "true")) {
					found = dom_node_ref(n);
					stop = true;
				} else if (dnd_ieq(v, "false")) {
					stop = true;
				}
				dom_string_unref(v);
			}
			tag = NULL;
			if (!stop && dom_node_get_node_name(n, &tag) ==
					DOM_NO_ERR && tag != NULL) {
				has = false;
				if (dom_string_caseless_lwc_isequal(tag,
						corestring_lwc_a))
					(void) dom_element_has_attribute(n,
							corestring_dom_href,
							&has);
				else if (dom_string_caseless_lwc_isequal(tag,
						corestring_lwc_img))
					has = true;
				if (has) {
					stop = true;
					if (macsurf_qjs_event_type_live(
							"dragstart"))
						found = dom_node_ref(n);
				}
				dom_string_unref(tag);
			}
		}
		parent = NULL;
		if (!stop)
			(void) dom_node_get_parent_node(n, &parent);
		dom_node_unref(n);
		n = parent;
	}
	if (n != NULL)
		dom_node_unref(n);
	dom_string_unref(attr);
	return found;
}

static void dnd_set_target(html_content *html, dom_node *node)
{
	if (html->dnd_target != NULL)
		dom_node_unref(html->dnd_target);
	html->dnd_target = (node != NULL) ? dom_node_ref(node) : NULL;
}

/* drops the drag state (also used when the content goes away) */
void html_dnd_reset(html_content *html)
{
	if (html->dnd_source != NULL)
		dom_node_unref(html->dnd_source);
	html->dnd_source = NULL;
	dnd_set_target(html, NULL);
	html->dnd_drop_ok = false;
}

/* true if node is an <audio controls> or <video controls>
 * (legacy-Windows port) */
static bool media_ui_node(dom_node *node)
{
	dom_node_type type;
	dom_html_element_type tag;
	bool has = false;

	if (dom_node_get_node_type(node, &type) != DOM_NO_ERR ||
			type != DOM_ELEMENT_NODE ||
			dom_html_element_get_tag_type((dom_html_element *) node,
					&tag) != DOM_NO_ERR ||
			(tag != DOM_HTML_ELEMENT_TYPE_AUDIO &&
			 tag != DOM_HTML_ELEMENT_TYPE_VIDEO))
		return false;
	return dom_element_has_attribute(node, corestring_dom_controls,
			&has) == DOM_NO_ERR && has;
}

/* a button-1 drag starting over node: true if the page took it */
static bool dnd_try_start(html_content *html, dom_node *node, int x, int y)
{
	dom_node *src = dnd_find_source(node);
	union html_drag_owner drag_owner;

	if (src == NULL)
		return false;
	macsurf_qjs_dnd_begin();
	if (!dnd_fire(corestring_dom_dragstart, src, true, x, y)) {
		dom_node_unref(src);	/* cancelled: no drag */
		return true;
	}
	html_dnd_reset(html);
	html->dnd_source = src;
	drag_owner.no_owner = true;
	html_set_drag_type(html, HTML_DRAG_DND, drag_owner, NULL);
	return true;
}

static nserror
mouse_action_drag_dnd(html_content *html, struct browser_window *bw,
		browser_mouse_state mouse, int x, int y)
{
	static struct mouse_action_state mas;
	union content_msg_data msg_data;
	union html_drag_owner drag_owner;
	dom_node *src = html->dnd_source;
	nserror res;

	(void) bw;
	res = get_mouse_action_node(html, x, y, &mas);
	if (res != NSERROR_OK)
		return res;

	if (!(mouse & (BROWSER_MOUSE_HOLDING_1 | BROWSER_MOUSE_DRAG_1 |
			BROWSER_MOUSE_HOLDING_2 | BROWSER_MOUSE_DRAG_2))) {
		/* released */
		if (src != NULL) dom_node_ref(src);
		if (html->dnd_drop_ok && html->dnd_target != NULL)
			(void) dnd_fire(corestring_dom_drop, html->dnd_target,
					true, x, y);
		else if (html->dnd_target != NULL)
			(void) dnd_fire(corestring_dom_dragleave,
					html->dnd_target, false, x, y);
		(void) dnd_fire(corestring_dom_dragend, src, false, x, y);
		if (src != NULL) dom_node_unref(src);
		html_dnd_reset(html);
		drag_owner.no_owner = true;
		html_set_drag_type(html, HTML_DRAG_NONE, drag_owner, NULL);
		msg_data.pointer = BROWSER_POINTER_AUTO;
		content_broadcast((struct content *) html, CONTENT_MSG_POINTER,
				&msg_data);
		return NSERROR_OK;
	}

	(void) dnd_fire(corestring_dom_drag, src, true, x, y);
	if (mas.node != html->dnd_target) {
		dom_node *old = html->dnd_target;
		if (old != NULL) dom_node_ref(old);
		dnd_set_target(html, mas.node);
		html->dnd_drop_ok = false;
		(void) dnd_fire(corestring_dom_dragenter, mas.node, true, x, y);
		if (old != NULL) {
			(void) dnd_fire(corestring_dom_dragleave, old, false,
					x, y);
			dom_node_unref(old);
		}
	}
	/* no dragover listener: nothing can take the drop */
	html->dnd_drop_ok = html->dnd_target != NULL &&
			macsurf_qjs_event_type_live("dragover") &&
			!dnd_fire(corestring_dom_dragover, html->dnd_target,
					true, x, y);
	msg_data.pointer = html->dnd_drop_ok ? BROWSER_POINTER_MOVE :
			BROWSER_POINTER_NO_DROP;
	content_broadcast((struct content *) html, CONTENT_MSG_POINTER,
			&msg_data);
	return NSERROR_OK;
}


/**
 * handle non dragging mouse actions
 */
static nserror
mouse_action_drag_none(html_content *html,
		       struct browser_window *bw,
		       browser_mouse_state mouse,
		       int x, int y)
{
	nserror res;
	struct content *c = (struct content *)html;
	union content_msg_data msg_data;
	lwc_string *path;

	/**
	 * computed state
	 *
	 * not on heap to avoid allocation or stack because it is large
	 */
	static struct mouse_action_state mas;

	res = get_mouse_action_node(html, x, y, &mas);
	if (res != NSERROR_OK) {
		return res;
	}

	/* a button-1 drag over <audio controls> moves its knob: the page
	 * script (html5_dom.js) seeks on mousemove, which is sent only here
	 * (legacy-Windows port, html/media_ui.h) */
	if ((mouse & (BROWSER_MOUSE_DRAG_1 | BROWSER_MOUSE_HOLDING_1)) &&
			mas.node != NULL && media_ui_node(mas.node) &&
			macsurf_qjs_event_type_live("mousemove")) {
		macsurf_qjs_set_event_detail(x, y, 0, 0, 0);
		(void) fire_generic_dom_event(corestring_dom_mousemove,
				mas.node, true, true);
		return NSERROR_OK;
	}

	/* HTML drag and drop takes a plain button-1 drag that starts on a
	 * draggable element, before text selection sees it */
	if ((mouse & BROWSER_MOUSE_DRAG_1) && !(mouse & BROWSER_MOUSE_MOD_2) &&
			mas.scroll.bar == NULL && mas.gadget.control == NULL &&
			mas.iframe == NULL &&
			dnd_try_start(html, mas.node, x, y)) {
		return NSERROR_OK;
	}

	html_dyn_set_hover(html, mas.node);
	html_dyn_set_active(html, (mouse & (BROWSER_MOUSE_PRESS_1 |
			BROWSER_MOUSE_PRESS_2 | BROWSER_MOUSE_HOLDING_1 |
			BROWSER_MOUSE_HOLDING_2)) ? mas.node : NULL);

	if (mouse & BROWSER_MOUSE_CLICK_4) {
		mas.result.action = ACTION_BACK;
	} else if (mouse & BROWSER_MOUSE_CLICK_5) {
		mas.result.action = ACTION_FORWARD;
	} else if (mas.scroll.bar) {
		mas.result.status = scrollbar_mouse_status_to_message(
				scrollbar_mouse_action(mas.scroll.bar,
						       mouse,
						       mas.scroll.mouse_x,
						       mas.scroll.mouse_y));
		mas.result.pointer = BROWSER_POINTER_DEFAULT;

	} else if (mas.gadget.control) {
		res = gadget_mouse_action(html, mouse, x, y, &mas);

	} else if ((mas.object != NULL) && (mouse & BROWSER_MOUSE_MOD_2)) {

		if (mouse & BROWSER_MOUSE_DRAG_2) {
			msg_data.dragsave.type = CONTENT_SAVE_NATIVE;
			msg_data.dragsave.content = mas.object;
			content_broadcast(c, CONTENT_MSG_DRAGSAVE, &msg_data);

		} else if (mouse & BROWSER_MOUSE_DRAG_1) {
			msg_data.dragsave.type = CONTENT_SAVE_ORIG;
			msg_data.dragsave.content = mas.object;
			content_broadcast(c, CONTENT_MSG_DRAGSAVE, &msg_data);
		}

		/* \todo should have a drag-saving object msg */

	} else if (mas.iframe != NULL) {
		res = iframe_mouse_action(bw, mouse, x, y, &mas);

	} else if (mas.html_object.box != NULL) {
		res = html_object_mouse_action(html, bw, mouse, x, y, &mas);

	} else if (mas.link.url != NULL) {
		res = link_mouse_action(html, bw, mouse, x, y, &mas);

	} else {
		res = default_mouse_action(html, bw, mouse, x, y, &mas);

	}
	if (res != NSERROR_OK) {
		return res;
	}

	/* send status and pointer message */
	if (mas.result.action != ACTION_NOSEND) {
		msg_data.explicit_status_text = mas.result.status;
		content_broadcast(c, CONTENT_MSG_STATUS, &msg_data);

		msg_data.pointer = mas.result.pointer;
		content_broadcast(c, CONTENT_MSG_POINTER, &msg_data);
	}

	/* button 1 puts the caret into an editing host, or takes it out;
	 * links in one are edited, not followed */
	if ((mouse & BROWSER_MOUSE_PRESS_1) && mas.scroll.bar == NULL &&
			mas.gadget.control == NULL && mas.iframe == NULL) {
		(void) ed_click(html, mas.node, x, y);
	}
	if ((mouse & BROWSER_MOUSE_CLICK_1) && html->edit_host != NULL &&
			mas.result.action == ACTION_NAVIGATE) {
		mas.result.action = ACTION_NONE;
	}

	/* fire dom mouse events. Only click was fired, so menus opened on
	 * mousedown or pointerdown, and anything on mouseup, dblclick or
	 * contextmenu, did nothing (after MacSurf fixes1008). Each type is
	 * skipped unless the page listens for it, as building the event
	 * costs a lot on slow machines. */
	if (mas.node != NULL && (mouse & (BROWSER_MOUSE_PRESS_1 |
			BROWSER_MOUSE_PRESS_2 | BROWSER_MOUSE_CLICK_1 |
			BROWSER_MOUSE_CLICK_2 | BROWSER_MOUSE_DOUBLE_CLICK))) {
		int mods = ((mouse & BROWSER_MOUSE_MOD_1) ? 1 : 0) |
			((mouse & BROWSER_MOUSE_MOD_2) ? 2 : 0) |
			((mouse & BROWSER_MOUSE_MOD_3) ? 4 : 0);
		int button = (mouse & (BROWSER_MOUSE_PRESS_2 |
				BROWSER_MOUSE_CLICK_2)) ? 2 : 0;

		macsurf_qjs_set_event_detail(x, y, button, 0, mods);

		if (mouse & (BROWSER_MOUSE_PRESS_1 | BROWSER_MOUSE_PRESS_2)) {
			if (macsurf_qjs_event_type_live("pointerdown"))
				fire_generic_dom_event(corestring_dom_pointerdown,
						mas.node, true, true);
			if (macsurf_qjs_event_type_live("mousedown"))
				fire_generic_dom_event(corestring_dom_mousedown,
						mas.node, true, true);
		}
		if (mouse & (BROWSER_MOUSE_CLICK_1 | BROWSER_MOUSE_CLICK_2)) {
			if (macsurf_qjs_event_type_live("pointerup"))
				fire_generic_dom_event(corestring_dom_pointerup,
						mas.node, true, true);
			if (macsurf_qjs_event_type_live("mouseup"))
				fire_generic_dom_event(corestring_dom_mouseup,
						mas.node, true, true);
		}
		if (mouse & BROWSER_MOUSE_CLICK_1) {
			struct form_control *ctl = mas.gadget.control;

			if (ctl != NULL && ctl->node != NULL &&
					(ctl->type == GADGET_CHECKBOX ||
					ctl->type == GADGET_RADIO)) {
				html_activate_check(html, ctl->node,
						ctl->type == GADGET_CHECKBOX ?
						1 : 2, true);
				html_focus_element(html, ctl->node, false,
						false);
			} else if (fire_generic_dom_event(corestring_dom_click,
					mas.node, true, true)) {
				html_click_default(html, mas.node, true);
			} else if (mas.result.action == ACTION_NAVIGATE ||
					mas.result.action == ACTION_SUBMIT ||
					mas.result.action == ACTION_JS) {
				/* cancelled: no navigation or submit, to
				 * this page or another (as MacSurf does) */
				mas.result.action = ACTION_NONE;
			}
		}
		if ((mouse & BROWSER_MOUSE_DOUBLE_CLICK) &&
				macsurf_qjs_event_type_live("dblclick"))
			fire_generic_dom_event(corestring_dom_dblclick,
					mas.node, true, true);
		if ((mouse & BROWSER_MOUSE_CLICK_2) &&
				macsurf_qjs_event_type_live("contextmenu"))
			fire_generic_dom_event(corestring_dom_contextmenu,
					mas.node, true, true);

		macsurf_qjs_set_event_detail(0, 0, 0, 0, 0);
	}

	/* deferred actions that can cause this browser_window to be destroyed
	 * and must therefore be done after set_status/pointer
	 */
	switch (mas.result.action) {
	case ACTION_SUBMIT:
		/* a submit listener may cancel it (MacSurf fixes997) */
		if (!form_fire_submit(mas.gadget.control->form))
			break;
		res = form_submit(content_get_url(c),
				  browser_window_find_target(bw,
							     mas.gadget.target,
							     mouse),
				  mas.gadget.control->form,
				  mas.gadget.control);
		break;

	case ACTION_NAVIGATE:
		res = browser_window_navigate(
				browser_window_find_target(bw,
							   mas.link.target,
							   mouse),
				mas.link.url,
				content_get_url(c),
				BW_NAVIGATE_HISTORY,
				NULL,
				NULL,
				NULL);
		break;

	case ACTION_JS:
		path = nsurl_get_component(mas.link.url, NSURL_PATH);
		if (path != NULL) {
			html_exec(c,
				  lwc_string_data(path),
				  lwc_string_length(path));
			lwc_string_unref(path);
		}
		break;

	case ACTION_BACK:
		res = browser_window_history_back(bw, false);
		break;

	case ACTION_FORWARD:
		res = browser_window_history_forward(bw, false);
		break;

	case ACTION_NOSEND:
	case ACTION_NONE:
		res = NSERROR_OK;
		break;
	}

	return res;
}


/* exported interface documented in html/interaction.h */
nserror html_mouse_track(struct content *c,
			 struct browser_window *bw,
			 browser_mouse_state mouse,
			 int x, int y)
{
	return html_mouse_action(c, bw, mouse, x, y);
}


/* exported interface documented in html/interaction.h */
nserror
html_mouse_action(struct content *c,
		  struct browser_window *bw,
		  browser_mouse_state mouse,
		  int x, int y)
{
	html_content *html = (html_content *)c;
	nserror res = NSERROR_OK;

	/* handle open select menu */
	if (html->visible_select_menu != NULL) {
		return mouse_action_select_menu(html, bw, mouse, x, y);
	}

	/* handle content drag */
	switch (html->drag_type) {
	case HTML_DRAG_SELECTION:
		res = mouse_action_drag_selection(html, bw, mouse, x, y);
		break;

	case HTML_DRAG_SCROLLBAR:
		res = mouse_action_drag_scrollbar(html, bw, mouse, x, y);
		break;

	case HTML_DRAG_TEXTAREA_SELECTION:
	case HTML_DRAG_TEXTAREA_SCROLLBAR:
		res = mouse_action_drag_textarea(html, bw, mouse, x, y);
		break;

	case HTML_DRAG_CONTENT_SELECTION:
	case HTML_DRAG_CONTENT_SCROLL:
		res = mouse_action_drag_content(html, bw, mouse, x, y);
		break;

	case HTML_DRAG_NONE:
		res = mouse_action_drag_none(html, bw, mouse, x, y);
		break;

	case HTML_DRAG_DND:
		res = mouse_action_drag_dnd(html, bw, mouse, x, y);
		break;

	default:
		/* Unknown content related drag type */
		assert(0 && "Unknown content related drag type");
	}

	if (res != NSERROR_OK) {
		NSLOG(netsurf, ERROR, ("%s", messages_get_errorcode(res)));
	}

	return res;
}


/* ---- Editing: contenteditable and designMode ---------------------------
 *
 * legacy-Windows port.  The caret is a DOM position: a text node in the
 * editing host and a byte offset in its UTF-8 data (html->edit_*), so it
 * survives the box tree being rebuilt after every edit.  Edits change the
 * DOM and mark the page for reconversion; html_reformat then calls
 * html_edit_caret_update to draw the caret where the position now is.
 *
 * Text boxes keep their node (box->dom_text) and hold the node's data
 * with white space squashed (box_construct_text), so offsets are mapped
 * through the same squashing.  Enter inserts <br>; a space that would be
 * collapsed is typed as a no-break space, as browsers do.  Each edit fires
 * beforeinput (cancelable) and input at the host, with inputType and data.
 * Only white-space normal/nowrap text maps exactly; formatting commands
 * (bold and so on) aren't done.
 */
void macsurf_qjs_set_input_detail(const char *input_type, const char *data);

static bool ed_ws(char c)
{
	return c == ' ' || c == '\n' || c == '\r' || c == '\t';
}

/* the node's text (malloc'd, NUL-terminated) and its length */
static char *ed_data(dom_node *n, size_t *len)
{
	dom_string *s = NULL;
	char *r;

	*len = 0;
	if (dom_characterdata_get_data(n, &s) != DOM_NO_ERR)
		return NULL;
	*len = (s != NULL) ? dom_string_byte_length(s) : 0;
	r = malloc(*len + 1);
	if (r != NULL) {
		if (*len > 0) memcpy(r, dom_string_data(s), *len);
		r[*len] = '\0';
	}
	if (s != NULL) dom_string_unref(s);
	return r;
}

static bool ed_set_data(dom_node *n, const char *d, size_t len)
{
	dom_string *s;
	bool ok;

	if (dom_string_create((const uint8_t *) d, len, &s) != DOM_NO_ERR)
		return false;
	ok = dom_characterdata_set_data(n, s) == DOM_NO_ERR;
	dom_string_unref(s);
	return ok;
}

/* squash white space as box_construct_text does (squash_whitespace, then
 * soft hyphens removed); map[j] is the data offset of squashed byte j,
 * map[result] the data length.  Both buffers hold len + 1 entries. */
static size_t ed_squash(const char *d, size_t len, char *sq, size_t *map)
{
	size_t i = 0, j = 0;

	while (i < len) {
		if (ed_ws(d[i])) {
			sq[j] = ' '; map[j++] = i;
			while (i < len && ed_ws(d[i])) i++;
		} else if ((unsigned char) d[i] == 0xC2 && i + 1 < len &&
				(unsigned char) d[i + 1] == 0xAD) {
			i += 2;
		} else {
			sq[j] = d[i]; map[j++] = i++;
		}
	}
	sq[j] = '\0';
	map[j] = len;
	return j;
}

static size_t ed_prev_char(const char *d, size_t off)
{
	if (off == 0) return 0;
	off--;
	while (off > 0 && ((unsigned char) d[off] & 0xC0) == 0x80) off--;
	return off;
}

static size_t ed_next_char(const char *d, size_t len, size_t off)
{
	if (off >= len) return len;
	off++;
	while (off < len && ((unsigned char) d[off] & 0xC0) == 0x80) off++;
	return off;
}

static bool ed_is_text(dom_node *n)
{
	dom_node_type t;
	return n != NULL && dom_node_get_node_type(n, &t) == DOM_NO_ERR &&
			t == DOM_TEXT_NODE;
}

static bool ed_is_tag(dom_node *n, const char *tag)
{
	dom_node_type t;
	dom_string *name = NULL;
	bool r = false;

	if (n == NULL || dom_node_get_node_type(n, &t) != DOM_NO_ERR ||
			t != DOM_ELEMENT_NODE)
		return false;
	if (dom_node_get_node_name(n, &name) == DOM_NO_ERR && name != NULL) {
		r = dnd_ieq(name, tag);
		dom_string_unref(name);
	}
	return r;
}

/* document order within root, referenced results; NULL at the ends */
static dom_node *ed_next_node(dom_node *n, dom_node *root, bool descend)
{
	dom_node *r = NULL, *p;

	if (descend && dom_node_get_first_child(n, &r) == DOM_NO_ERR &&
			r != NULL)
		return r;
	n = dom_node_ref(n);
	while (n != NULL && n != root) {
		r = NULL;
		if (dom_node_get_next_sibling(n, &r) == DOM_NO_ERR &&
				r != NULL) {
			dom_node_unref(n);
			return r;
		}
		p = NULL;
		(void) dom_node_get_parent_node(n, &p);
		dom_node_unref(n);
		n = p;
	}
	if (n != NULL) dom_node_unref(n);
	return NULL;
}

static dom_node *ed_prev_node(dom_node *n, dom_node *root)
{
	dom_node *r = NULL, *c;

	if (n == root)
		return NULL;
	if (dom_node_get_previous_sibling(n, &r) == DOM_NO_ERR && r != NULL) {
		c = NULL;
		while (dom_node_get_last_child(r, &c) == DOM_NO_ERR &&
				c != NULL) {
			dom_node_unref(r);
			r = c;
			c = NULL;
		}
		return r;
	}
	r = NULL;
	(void) dom_node_get_parent_node(n, &r);
	if (r == root) {
		if (r != NULL) dom_node_unref(r);
		return NULL;
	}
	return r;
}

/* contenteditable value of an element: 1 true, 0 false, -1 none */
static int ed_attr(dom_node *n)
{
	dom_string *attr = NULL, *v = NULL;
	dom_node_type t;
	int r = -1;

	if (dom_node_get_node_type(n, &t) != DOM_NO_ERR ||
			t != DOM_ELEMENT_NODE)
		return -1;
	if (dom_string_create((const uint8_t *) "contenteditable", 15,
			&attr) != DOM_NO_ERR)
		return -1;
	if (dom_element_get_attribute(n, attr, &v) == DOM_NO_ERR &&
			v != NULL) {
		if (dnd_ieq(v, "false"))
			r = 0;
		else if (dom_string_byte_length(v) == 0 ||
				dnd_ieq(v, "true") ||
				dnd_ieq(v, "plaintext-only"))
			r = 1;
		dom_string_unref(v);
	}
	dom_string_unref(attr);
	return r;
}

/* the editing host containing n (referenced), or NULL */
static dom_node *ed_host_of(html_content *html, dom_node *n)
{
	dom_node *host = NULL, *p;
	int a;
	bool stopped = false;

	if (n == NULL)
		return NULL;
	n = dom_node_ref(n);
	while (n != NULL) {
		a = ed_attr(n);
		if (a == 0) {
			stopped = true;
			dom_node_unref(n);
			break;
		}
		if (a == 1) {
			if (host != NULL) dom_node_unref(host);
			host = dom_node_ref(n);
		}
		p = NULL;
		(void) dom_node_get_parent_node(n, &p);
		dom_node_unref(n);
		n = p;
	}
	if (host == NULL && !stopped && html->design_mode &&
			html->layout != NULL && html->layout->node != NULL)
		host = dom_node_ref(html->layout->node);
	return host;
}

/* ---- boxes for a position ---- */

struct ed_find {
	dom_node *node;
	size_t sq;		/* squashed offset wanted */
	size_t lead;		/* leading space dropped from the first box */
	struct box *first;	/* the box holding the buffer start */
	struct box *best;
	size_t best_k;		/* byte offset in best->text */
};

static void ed_walk(struct box *b, struct ed_find *f, bool want_first)
{
	struct box *c;
	size_t s;

	for (; b != NULL; b = b->next) {
		if (b->type == BOX_TEXT && b->dom_text == f->node &&
				b->text != NULL) {
			if (want_first) {
				if (!(b->flags & CLONE) && f->first == NULL)
					f->first = b;
			} else if (f->first != NULL) {
				s = (size_t) (b->text - f->first->text) + f->lead;
				if (f->sq >= s && f->sq <= s + b->length &&
						(f->best == NULL ||
						f->sq < s + b->length)) {
					if (f->best == NULL ||
							f->best_k == f->best->length) {
						f->best = b;
						f->best_k = f->sq - s;
					}
				}
			}
		}
		c = b->children;
		if (c != NULL)
			ed_walk(c, f, want_first);	/* and its siblings */
	}
}

/* the box and byte in its text for a DOM position, or false */
static bool ed_locate(html_content *html, dom_node *node, size_t off,
		struct box **box, size_t *k)
{
	struct ed_find f;
	char *d, *sq;
	size_t len, n, j, *map;

	if (html->layout == NULL || node == NULL)
		return false;
	d = ed_data(node, &len);
	if (d == NULL)
		return false;
	sq = malloc(len + 1);
	map = malloc((len + 1) * sizeof(size_t));
	if (sq == NULL || map == NULL) {
		free(d); free(sq); free(map);
		return false;
	}
	n = ed_squash(d, len, sq, map);
	for (j = 0; j < n && map[j] < off; j++)
		;
	memset(&f, 0, sizeof f);
	f.node = node;
	f.lead = (n > 1 && sq[0] == ' ') ? 1 : 0;
	f.sq = (j < f.lead) ? f.lead : j;
	free(d); free(sq); free(map);

	ed_walk(html->layout, &f, true);
	if (f.first == NULL)
		return false;
	ed_walk(html->layout, &f, false);
	if (f.best == NULL)
		return false;
	*box = f.best;
	*k = f.best_k;
	return true;
}

/* the DOM offset in node for byte k of box b's text */
static size_t ed_box_to_dom(html_content *html, struct box *b, size_t k)
{
	struct ed_find f;
	char *d, *sq;
	size_t len, n, s, *map, r;

	d = ed_data(b->dom_text, &len);
	if (d == NULL)
		return 0;
	sq = malloc(len + 1);
	map = malloc((len + 1) * sizeof(size_t));
	if (sq == NULL || map == NULL) {
		free(d); free(sq); free(map);
		return 0;
	}
	n = ed_squash(d, len, sq, map);
	memset(&f, 0, sizeof f);
	f.node = b->dom_text;
	ed_walk(html->layout, &f, true);
	s = (f.first != NULL) ? (size_t) (b->text - f.first->text) : 0;
	s += (n > 1 && sq[0] == ' ') ? 1 : 0;
	s += k;
	r = map[s > n ? n : s];
	free(d); free(sq); free(map);
	return r;
}

static void ed_caret_msg(html_content *html, int x, int y, int h)
{
	union content_msg_data msg_data;

	html->focus_type = HTML_FOCUS_SELF;
	html->focus_owner.self = true;
	html->edit_x = x; html->edit_y = y; html->edit_h = h;
	msg_data.caret.type = CONTENT_CARET_SET_POS;
	msg_data.caret.pos.x = x;
	msg_data.caret.pos.y = y;
	msg_data.caret.pos.height = h;
	msg_data.caret.pos.clip = NULL;
	content_broadcast((struct content *) html, CONTENT_MSG_CARET,
			&msg_data);
}

/* the first box made for node n or a descendant (non-clone), or NULL */
static struct box *ed_box_for(struct box *b, dom_node *n)
{
	struct box *r;

	for (; b != NULL; b = b->next) {
		if (!(b->flags & CLONE) && (b->node == n || b->dom_text == n))
			return b;
		if (b->children != NULL &&
				(r = ed_box_for(b->children, n)) != NULL)
			return r;
	}
	return NULL;
}

/* exported interface documented in html/interaction.h */
void html_edit_caret_update(html_content *html)
{
	struct box *b = NULL;
	size_t k = 0;
	int x, y, w = 0;
	plot_font_style_t fstyle;

	if (html->edit_host == NULL || html->layout == NULL)
		return;
	if (html->edit_node != NULL &&
			ed_locate(html, html->edit_node, html->edit_off, &b, &k)) {
		font_plot_style_from_css(&html->unit_len_ctx, b->style,
				&fstyle);
		if (k > 0)
			guit->layout->width(&fstyle, b->text, k, &w);
		box_coords(b, &x, &y);
		ed_caret_msg(html, x + w, y, b->height);
		return;
	}
	/* no text box here (an empty node, after a <br>): the next box in
	 * the document, else the host's content edge */
	if (html->edit_node != NULL) {
		dom_node *n = ed_next_node(html->edit_node, html->edit_host,
				false);
		while (n != NULL) {
			b = ed_box_for(html->layout, n);
			if (b != NULL) {
				dom_node_unref(n);
				box_coords(b, &x, &y);
				ed_caret_msg(html, x, y, b->height > 0 ?
						b->height : 16);
				return;
			}
			{
				dom_node *nx = ed_next_node(n, html->edit_host,
						true);
				dom_node_unref(n);
				n = nx;
			}
		}
	}
	b = ed_box_for(html->layout, html->edit_host);
	if (b != NULL) {
		box_coords(b, &x, &y);
		ed_caret_msg(html, x + b->padding[LEFT] + b->border[LEFT].width,
				y + b->padding[TOP] + b->border[TOP].width,
				16);
	}
}

static void ed_set(html_content *html, dom_node *host, dom_node *node,
		size_t off)
{
	if (host != html->edit_host) {
		if (html->edit_host != NULL) dom_node_unref(html->edit_host);
		html->edit_host = (host != NULL) ? dom_node_ref(host) : NULL;
	}
	if (node != html->edit_node) {
		if (html->edit_node != NULL) dom_node_unref(html->edit_node);
		html->edit_node = (node != NULL) ? dom_node_ref(node) : NULL;
	}
	html->edit_off = off;
}

/* exported interface documented in html/interaction.h */
void html_edit_end(html_content *html)
{
	ed_set(html, NULL, NULL, 0);
}

static void ed_end_remove_caret(html_content *html)
{
	union content_msg_data msg_data;

	if (html->edit_host == NULL)
		return;
	html_edit_end(html);
	msg_data.caret.type = CONTENT_CARET_REMOVE;
	content_broadcast((struct content *) html, CONTENT_MSG_CARET,
			&msg_data);
}

/* the last text node in host (referenced), or NULL */
static dom_node *ed_last_text(dom_node *host)
{
	dom_node *n = NULL, *c;

	if (dom_node_get_last_child(host, &n) != DOM_NO_ERR)
		return NULL;
	while (n != NULL) {
		if (ed_is_text(n))
			return n;
		c = NULL;
		if (dom_node_get_last_child(n, &c) == DOM_NO_ERR && c != NULL) {
			dom_node_unref(n);
			n = c;
			continue;
		}
		c = ed_prev_node(n, host);
		dom_node_unref(n);
		n = c;
	}
	return NULL;
}

/* a click at x, y (button 1): caret into an editing host there, or out.
 * True if the click went into one. */
static bool ed_click(html_content *html, dom_node *target, int x, int y)
{
	dom_node *host = ed_host_of(html, target);
	struct box *b;
	int dx, dy;
	size_t idx = 0, off;
	int pixel_offset;
	plot_font_style_t fstyle;
	bool inside = false;

	if (host == NULL) {
		ed_end_remove_caret(html);
		return false;
	}
	b = box_pick_text_box(html, x, y, 0, &dx, &dy);
	if (b != NULL && b->dom_text != NULL && b->text != NULL &&
			dom_node_contains(host, b->dom_text, &inside) ==
			DOM_NO_ERR && inside) {
		font_plot_style_from_css(&html->unit_len_ctx, b->style,
				&fstyle);
		guit->layout->position(&fstyle, b->text, b->length, dx, &idx,
				&pixel_offset);
		off = ed_box_to_dom(html, b, idx);
		ed_set(html, host, b->dom_text, off);
	} else {
		dom_node *t = ed_last_text(host);
		size_t len = 0;
		char *d = (t != NULL) ? ed_data(t, &len) : NULL;
		free(d);
		ed_set(html, host, t, len);
		if (t != NULL) dom_node_unref(t);
	}
	if (html->dyn.focus != host)
		html_focus_element(html, host, false, false);
	dom_node_unref(host);
	html_edit_caret_update(html);
	return true;
}

/* ---- edits ---- */

static bool ed_before(html_content *html, const char *type, const char *data);
static void ed_after(html_content *html, const char *type, const char *data);

/* ---- range selection ----
 *
 * A range in an editing host is NetSurf's own text selection (html->sel,
 * offsets into the box tree's text), so it is drawn and copied as any
 * selection is; the caret is its moving end.  A mouse drag makes one (the
 * caret follows the pointer), as do Shift with the movement keys, Ctrl+A
 * and scripts.  Edits turn its ends into DOM positions and delete what is
 * between them first.  Blocks the range crosses are not merged. */

static void ed_remove(dom_node *n);

#define ED_ALL 0xFFFFFFFFu

/* the first text box whose text (with its trailing space) reaches idx;
 * for a range's start (!end) one that ends at idx is passed over */
static struct box *ed_idx_box(struct box *b, unsigned idx, bool end)
{
	struct box *r;
	unsigned e;

	for (; b != NULL; b = b->next) {
		if (b->type == BOX_TEXT && b->dom_text != NULL &&
				b->text != NULL) {
			e = b->byte_offset + b->length + (b->space ? 1 : 0);
			if (end ? idx <= e : idx < e)
				return b;
		}
		if (b->children != NULL &&
				(r = ed_idx_box(b->children, idx, end)) != NULL)
			return r;
	}
	return NULL;
}

/* the DOM position of selection offset idx */
static bool ed_idx_to_dom(html_content *html, unsigned idx, bool end,
		dom_node **node, size_t *off)
{
	struct box *b;
	size_t k;

	if (html->layout == NULL ||
			(b = ed_idx_box(html->layout, idx, end)) == NULL)
		return false;
	k = (idx > b->byte_offset) ? idx - b->byte_offset : 0;
	if (k > b->length)
		k = b->length;
	*node = b->dom_text;
	*off = ed_box_to_dom(html, b, k);
	return true;
}

/* the selection offset of a DOM position in a text node */
static bool ed_dom_to_idx(html_content *html, dom_node *node, size_t off,
		unsigned *idx)
{
	struct box *b;
	size_t k;

	if (node == NULL || !ed_locate(html, node, off, &b, &k))
		return false;
	*idx = b->byte_offset + (unsigned) k;
	return true;
}

static bool ed_sel_get(html_content *html, unsigned *s, unsigned *e)
{
	return html->sel != NULL &&
		selection_highlighted(html->sel, 0, ED_ALL, s, e) && *s < *e;
}

static void ed_sel_clear(html_content *html)
{
	union html_selection_owner o;

	if (html->sel != NULL)
		selection_clear(html->sel, true);
	if (html->selection_type == HTML_SELECTION_SELF) {
		o.none = true;
		html_set_selection(html, HTML_SELECTION_NONE, o, true);
	}
}

/* the range from anchor a to focus f (selection offsets) */
static void ed_sel_set(html_content *html, unsigned a, unsigned f)
{
	union html_selection_owner o;
	unsigned s = a < f ? a : f, e = a < f ? f : a;

	if (s == e) {
		ed_sel_clear(html);
		return;
	}
	if (html->selection_type != HTML_SELECTION_SELF) {
		o.none = false;
		html_set_selection(html, HTML_SELECTION_SELF, o, false);
	}
	selection_clear(html->sel, true);
	selection_set_position(html->sel, s, e);
}

/* the range's ends as DOM positions in the editing host, or false */
static bool ed_range(html_content *html, dom_node **sn, size_t *so,
		dom_node **en, size_t *eo)
{
	unsigned s, e;
	bool in1 = false, in2 = false;

	if (html->edit_host == NULL || !ed_sel_get(html, &s, &e))
		return false;
	if (!ed_idx_to_dom(html, s, false, sn, so) ||
			!ed_idx_to_dom(html, e, true, en, eo))
		return false;
	return dom_node_contains(html->edit_host, *sn, &in1) == DOM_NO_ERR &&
		in1 && dom_node_contains(html->edit_host, *en, &in2) ==
		DOM_NO_ERR && in2;
}

/* delete the range, if there is one, leaving the caret at its start;
 * no events.  True if there was one. */
static bool ed_take_range(html_content *html)
{
	dom_node *sn, *en, *n, *nx;
	size_t so, eo, len;
	char *d;
	bool inside;

	if (!ed_range(html, &sn, &so, &en, &eo)) {
		if (html->sel != NULL && selection_active(html->sel))
			ed_sel_clear(html);
		return false;
	}
	sn = dom_node_ref(sn);
	en = dom_node_ref(en);
	ed_sel_clear(html);
	if (sn == en) {
		d = ed_data(sn, &len);
		if (d != NULL) {
			if (eo > len) eo = len;
			if (so < eo) {
				memmove(d + so, d + eo, len - eo);
				(void) ed_set_data(sn, d, len - (eo - so));
			}
			free(d);
		}
	} else {
		/* the nodes between go whole, but for those holding the end */
		n = ed_next_node(sn, html->edit_host, false);
		while (n != NULL && n != en) {
			inside = false;
			(void) dom_node_contains(n, en, &inside);
			if (inside) {
				nx = ed_next_node(n, html->edit_host, true);
			} else {
				nx = ed_next_node(n, html->edit_host, false);
				ed_remove(n);
			}
			dom_node_unref(n);
			n = nx;
		}
		if (n != NULL)
			dom_node_unref(n);
		d = ed_data(sn, &len);
		if (d != NULL) {
			if (so > len) so = len;
			(void) ed_set_data(sn, d, so);
			free(d);
		}
		d = ed_data(en, &len);
		if (d != NULL) {
			if (eo > len) eo = len;
			(void) ed_set_data(en, d + eo, len - eo);
			free(d);
		}
	}
	ed_set(html, html->edit_host, sn, so);
	dom_node_unref(sn);
	dom_node_unref(en);
	return true;
}

/* a selection drag in the host: the caret goes where the pointer is */
static void ed_drag_focus(html_content *html, struct box *box, size_t idx)
{
	bool inside = false;

	if (box->dom_text == NULL || box->text == NULL ||
			dom_node_contains(html->edit_host, box->dom_text,
			&inside) != DOM_NO_ERR || !inside)
		return;
	ed_set(html, html->edit_host, box->dom_text,
			ed_box_to_dom(html, box, idx));
	html_edit_caret_update(html);
}

/* the selection offsets of the text in a box subtree */
static void ed_extent(struct box *b, unsigned *lo, unsigned *hi)
{
	struct box *c;

	if (b->type == BOX_TEXT && b->dom_text != NULL && b->text != NULL) {
		if (b->byte_offset < *lo)
			*lo = b->byte_offset;
		if (b->byte_offset + b->length > *hi)
			*hi = b->byte_offset + b->length;
	}
	for (c = b->children; c != NULL; c = c->next)
		ed_extent(c, lo, hi);
}

/* Ctrl+A in a host: all of its text, the caret at the end */
static void ed_select_all(html_content *html)
{
	struct box *b = ed_box_for(html->layout, html->edit_host);
	unsigned lo = ED_ALL, hi = 0;
	dom_node *n;
	size_t off;

	if (b == NULL)
		return;
	ed_extent(b, &lo, &hi);
	if (lo >= hi || !ed_idx_to_dom(html, hi, true, &n, &off))
		return;
	ed_set(html, html->edit_host, n, off);
	html_edit_caret_update(html);
	ed_sel_set(html, lo, hi);
}

static void ed_move(html_content *html, bool left);
static void ed_vertical(html_content *html, bool up);
static void ed_line_edge(html_content *html, bool end);

/* Shift with a movement key: the caret moves and the range runs from
 * the end it was not at (or from where the caret was) */
static void ed_extend(html_content *html, uint32_t key)
{
	unsigned f0, f1, a, s, e;

	if (html->edit_node == NULL ||
			!ed_dom_to_idx(html, html->edit_node, html->edit_off,
			&f0))
		return;
	if (ed_sel_get(html, &s, &e)) {
		long ds = (long) f0 - (long) s, de = (long) e - (long) f0;
		if (ds < 0) ds = -ds;
		if (de < 0) de = -de;
		a = (ds <= de) ? e : s;
	} else {
		a = f0;
	}
	switch (key) {
	case NS_KEY_SEL_LEFT: ed_move(html, true); break;
	case NS_KEY_SEL_RIGHT: ed_move(html, false); break;
	case NS_KEY_SEL_UP: ed_vertical(html, true); break;
	case NS_KEY_SEL_DOWN: ed_vertical(html, false); break;
	case NS_KEY_SEL_LINE_START: ed_line_edge(html, false); break;
	default: ed_line_edge(html, true); break;
	}
	if (html->edit_node != NULL &&
			ed_dom_to_idx(html, html->edit_node, html->edit_off,
			&f1))
		ed_sel_set(html, a, f1);
}

/* a movement key with a range: Left and Right go to its start or end,
 * the others move from where the caret is; the range goes.  True if
 * there was one and the key is done. */
static bool ed_collapse(html_content *html, uint32_t key)
{
	dom_node *sn, *en;
	size_t so, eo;

	if (!ed_range(html, &sn, &so, &en, &eo)) {
		if (html->sel != NULL && selection_active(html->sel))
			ed_sel_clear(html);
		return false;
	}
	if (key == NS_KEY_LEFT || key == NS_KEY_RIGHT) {
		if (key == NS_KEY_LEFT)
			ed_set(html, html->edit_host, sn, so);
		else
			ed_set(html, html->edit_host, en, eo);
		ed_sel_clear(html);
		html_edit_caret_update(html);
		return true;
	}
	ed_sel_clear(html);
	return false;
}

/* ---- clipboard ---- */

/* fire copy, cut or paste (data: the text pasted); false if a listener
 * cancelled it, with *custom the text it gave clipboardData.setData
 * (malloc'd), if any */
static bool ed_clip_event(html_content *html, const char *type,
		const char *data, char **custom)
{
	dom_node *t = html->edit_host != NULL ? html->edit_host :
		html->dyn.focus != NULL ? html->dyn.focus :
		html->layout != NULL ? html->layout->node : NULL;
	dom_string *s;
	bool r = true;

	*custom = NULL;
	if (t == NULL || !macsurf_qjs_event_type_live(type))
		return true;
	if (dom_string_create((const uint8_t *) type, strlen(type), &s) !=
			DOM_NO_ERR)
		return true;
	free(macsurf_qjs_clip_take());
	macsurf_qjs_set_input_detail(type, data != NULL ? data : "");
	r = fire_generic_dom_event(s, t, true, true);
	macsurf_qjs_set_input_detail(NULL, NULL);
	dom_string_unref(s);
	*custom = macsurf_qjs_clip_take();
	return r;
}

/* copy (or cut, deleting the range in a host); true if handled */
static bool ed_copy(html_content *html, bool cut)
{
	char *custom = NULL;

	if (!ed_clip_event(html, cut ? "cut" : "copy", NULL, &custom)) {
		if (custom != NULL)
			guit->clipboard->set(custom, strlen(custom), NULL, 0);
		free(custom);
		return true;
	}
	free(custom);
	if (html->sel == NULL || !selection_active(html->sel))
		return false;
	selection_copy_to_clipboard(html->sel);
	if (cut && html->edit_host != NULL &&
			ed_before(html, "deleteByCut", NULL)) {
		if (ed_take_range(html))
			ed_after(html, "deleteByCut", NULL);
	}
	return true;
}


static bool ed_before(html_content *html, const char *type, const char *data)
{
	bool r = true;

	if (macsurf_qjs_event_type_live("beforeinput")) {
		dom_string *s;
		if (dom_string_create((const uint8_t *) "beforeinput", 11,
				&s) == DOM_NO_ERR) {
			macsurf_qjs_set_input_detail(type, data);
			r = fire_generic_dom_event(s, html->edit_host, true,
					true);
			macsurf_qjs_set_input_detail(NULL, NULL);
			dom_string_unref(s);
		}
	}
	return r;
}

static void ed_after(html_content *html, const char *type, const char *data)
{
	html_reconvert_mark(html);
	html_reconvert_task_done();
	if (html->edit_host != NULL &&
			macsurf_qjs_event_type_live("input")) {
		macsurf_qjs_set_input_detail(type, data);
		(void) fire_generic_dom_event(corestring_dom_input,
				html->edit_host, true, false);
		macsurf_qjs_set_input_detail(NULL, NULL);
	}
}

/* text in at the caret; no events */
static bool ed_insert(html_content *html, const char *text)
{
	char *d, *nd;
	size_t len, tl, off;
	dom_node *n;
	char buf[8];
	const char *ins = text;

	tl = strlen(text);
	if (tl == 0)
		return true;
	n = html->edit_node;
	if (n == NULL) {
		dom_document *doc = NULL;
		dom_text *t = NULL;
		dom_node *added = NULL;
		dom_string *empty;

		if (dom_node_get_owner_document(html->edit_host, &doc) !=
				DOM_NO_ERR || doc == NULL)
			return false;
		if (dom_string_create((const uint8_t *) "", 0, &empty) ==
				DOM_NO_ERR) {
			(void) dom_document_create_text_node(doc, empty, &t);
			dom_string_unref(empty);
		}
		dom_node_unref(doc);
		if (t == NULL)
			return false;
		(void) dom_node_append_child(html->edit_host, t, &added);
		if (added != NULL) dom_node_unref(added);
		ed_set(html, html->edit_host, (dom_node *) t, 0);
		dom_node_unref(t);
		n = html->edit_node;
	}
	d = ed_data(n, &len);
	if (d == NULL)
		return false;
	off = html->edit_off > len ? len : html->edit_off;
	/* a typed space that white space would collapse: no-break space */
	if (tl == 1 && text[0] == ' ' && (off == 0 || off == len ||
			ed_ws(d[off - 1]) || ed_ws(d[off]) ||
			(off >= 2 && (unsigned char) d[off - 2] == 0xC2 &&
			 (unsigned char) d[off - 1] == 0xA0))) {
		strcpy(buf, "\xC2\xA0");
		ins = buf;
		tl = 2;
	}
	nd = malloc(len + tl + 1);
	if (nd == NULL) {
		free(d);
		return false;
	}
	memcpy(nd, d, off);
	memcpy(nd + off, ins, tl);
	memcpy(nd + off + tl, d + off, len - off);
	/* a no-break space typed before this text needn't stay one */
	if (!(tl == 1 && ins[0] == ' ') && ins != buf && off >= 2 &&
			(unsigned char) nd[off - 2] == 0xC2 &&
			(unsigned char) nd[off - 1] == 0xA0 &&
			(off == 2 || !ed_ws(nd[off - 3]))) {
		memmove(nd + off - 1, nd + off, len + tl - off);
		nd[off - 2] = ' ';
		off--;
		len--;
	}
	(void) ed_set_data(n, nd, len + tl);
	html->edit_off = off + tl;
	free(d);
	free(nd);
	return true;
}

/* exported interface documented in html/interaction.h */
bool html_edit_insert_text(html_content *html, const char *text)
{
	if (html->edit_host == NULL || text == NULL)
		return false;
	if (text[0] == 0 && !(html->sel != NULL && selection_active(html->sel)))
		return true;
	if (!ed_before(html, "insertText", text))
		return true;
	(void) ed_take_range(html);
	(void) ed_insert(html, text);
	ed_after(html, "insertText", text);
	return true;
}

/* <br> after the caret, splitting its text node; no events */
static bool ed_break(html_content *html)
{
	dom_document *doc = NULL;
	dom_element *br = NULL, *br2 = NULL;
	dom_text *rest = NULL;
	dom_node *parent = NULL, *next = NULL, *tmp = NULL, *n;
	dom_string *s = NULL, *tag = NULL;
	char *d;
	size_t len, off;

	if (html->edit_node == NULL && !ed_insert(html, "\xC2\xA0"))
		return false;
	n = html->edit_node;
	d = ed_data(n, &len);
	if (d == NULL)
		return false;
	off = html->edit_off > len ? len : html->edit_off;
	if (dom_node_get_owner_document(n, &doc) != DOM_NO_ERR || doc == NULL ||
			dom_node_get_parent_node(n, &parent) != DOM_NO_ERR ||
			parent == NULL ||
			dom_string_create((const uint8_t *) "br", 2, &tag) !=
			DOM_NO_ERR ||
			dom_string_create((const uint8_t *) d + off, len - off,
			&s) != DOM_NO_ERR)
		goto out;
	(void) dom_document_create_element(doc, tag, &br);
	(void) dom_document_create_text_node(doc, s, &rest);
	if (br == NULL || rest == NULL)
		goto out;
	(void) ed_set_data(n, d, off);
	(void) dom_node_get_next_sibling(n, &next);
	(void) dom_node_insert_before(parent, br, next, &tmp);
	if (tmp != NULL) { dom_node_unref(tmp); tmp = NULL; }
	(void) dom_node_insert_before(parent, rest, next, &tmp);
	if (tmp != NULL) { dom_node_unref(tmp); tmp = NULL; }
	/* a line ending the block needs a second <br> to be shown */
	if (next == NULL && off == len) {
		(void) dom_document_create_element(doc, tag, &br2);
		if (br2 != NULL) {
			(void) dom_node_append_child(parent, br2, &tmp);
			if (tmp != NULL) dom_node_unref(tmp);
		}
	}
	ed_set(html, html->edit_host, (dom_node *) rest, 0);
out:
	free(d);
	if (doc != NULL) dom_node_unref(doc);
	if (parent != NULL) dom_node_unref(parent);
	if (next != NULL) dom_node_unref(next);
	if (s != NULL) dom_string_unref(s);
	if (tag != NULL) dom_string_unref(tag);
	if (br != NULL) dom_node_unref(br);
	if (br2 != NULL) dom_node_unref(br2);
	if (rest != NULL) dom_node_unref(rest);
	return true;
}

static bool ed_line_break(html_content *html)
{
	if (!ed_before(html, "insertLineBreak", NULL))
		return true;
	(void) ed_take_range(html);
	(void) ed_break(html);
	ed_after(html, "insertLineBreak", NULL);
	return true;
}

/* paste the clipboard's text at the caret, over the range: lines become
 * <br>s, and spaces that white space would collapse no-break spaces */
static bool ed_paste(html_content *html)
{
	char *buf = NULL, *t, *custom = NULL, *line, *q;
	size_t len = 0, i, j;

	guit->clipboard->get(&buf, &len);
	t = malloc(len + 1);
	if (t == NULL) {
		free(buf);
		return true;
	}
	if (buf != NULL)
		memcpy(t, buf, len);
	t[len] = 0;
	free(buf);
	if (!ed_clip_event(html, "paste", t, &custom) || len == 0 ||
			!ed_before(html, "insertFromPaste", t)) {
		free(custom);
		free(t);
		return true;
	}
	free(custom);
	(void) ed_take_range(html);
	line = malloc(len * 2 + 1);
	if (line != NULL) {
		i = 0;
		while (i <= len) {
			/* one line, tabs as spaces */
			q = line;
			for (j = i; j < len && t[j] != '\r' && t[j] != '\n';
					j++) {
				char c = (t[j] == '\t') ? ' ' : t[j];
				if (c == ' ' && (j == i || q == line ||
						q[-1] == ' ' || j + 1 == len ||
						t[j + 1] == '\r' ||
						t[j + 1] == '\n' ||
						(q - line >= 2 &&
						(unsigned char) q[-2] == 0xC2 &&
						(unsigned char) q[-1] == 0xA0))) {
					*q++ = (char) 0xC2;
					*q++ = (char) 0xA0;
				} else {
					*q++ = c;
				}
			}
			*q = 0;
			if (line[0] != 0)
				(void) ed_insert(html, line);
			if (j >= len)
				break;
			if (t[j] == '\r' && j + 1 < len && t[j + 1] == '\n')
				j++;
			(void) ed_break(html);
			i = j + 1;
		}
		free(line);
	}
	ed_after(html, "insertFromPaste", t);
	free(t);
	return true;
}

static void ed_remove(dom_node *n)
{
	dom_node *parent = NULL, *gone = NULL;

	if (dom_node_get_parent_node(n, &parent) == DOM_NO_ERR &&
			parent != NULL) {
		(void) dom_node_remove_child(parent, n, &gone);
		if (gone != NULL) dom_node_unref(gone);
		dom_node_unref(parent);
	}
}

/* delete one character before (back) or after the caret, across text
 * nodes and <br>s in the host */
static bool ed_delete(html_content *html, bool back)
{
	dom_node *n = html->edit_node, *p, *q;
	char *d;
	size_t len, off, a, b;

	if (!ed_before(html, back ? "deleteContentBackward" :
			"deleteContentForward", NULL))
		return true;
	if (ed_take_range(html)) {
		ed_after(html, back ? "deleteContentBackward" :
				"deleteContentForward", NULL);
		return true;
	}
	if (n == NULL)
		return true;
	d = ed_data(n, &len);
	if (d == NULL)
		return false;
	off = html->edit_off > len ? len : html->edit_off;
	if ((back && off > 0) || (!back && off < len)) {
		a = back ? ed_prev_char(d, off) : off;
		b = back ? off : ed_next_char(d, len, off);
		memmove(d + a, d + b, len - b);
		(void) ed_set_data(n, d, len - (b - a));
		html->edit_off = a;
		free(d);
		ed_after(html, back ? "deleteContentBackward" :
				"deleteContentForward", NULL);
		return true;
	}
	free(d);
	/* at the edge: the neighbouring <br> or character */
	p = back ? ed_prev_node(n, html->edit_host) :
			ed_next_node(n, html->edit_host, false);
	while (p != NULL) {
		if (ed_is_tag(p, "br")) {
			ed_remove(p);
			dom_node_unref(p);
			break;
		}
		if (ed_is_text(p)) {
			d = ed_data(p, &len);
			if (d != NULL && len > 0) {
				a = back ? ed_prev_char(d, len) : 0;
				b = back ? len : ed_next_char(d, len, 0);
				memmove(d + a, d + b, len - b);
				(void) ed_set_data(p, d, len - (b - a));
				if (back)
					ed_set(html, html->edit_host, p, a);
				free(d);
				dom_node_unref(p);
				break;
			}
			free(d);
		}
		q = back ? ed_prev_node(p, html->edit_host) :
				ed_next_node(p, html->edit_host, true);
		dom_node_unref(p);
		p = q;
	}
	ed_after(html, back ? "deleteContentBackward" :
			"deleteContentForward", NULL);
	return true;
}

/* one visible character left or right: over collapsed white space in one
 * step, onto the neighbouring text node at an edge */
static void ed_move(html_content *html, bool left)
{
	dom_node *n = html->edit_node, *p, *q;
	char *d, *sq;
	size_t len, off, cnt, j, *map;

	if (n == NULL)
		return;
	d = ed_data(n, &len);
	if (d == NULL)
		return;
	off = html->edit_off > len ? len : html->edit_off;
	sq = malloc(len + 1);
	map = malloc((len + 1) * sizeof(size_t));
	if (sq != NULL && map != NULL) {
		cnt = ed_squash(d, len, sq, map);
		for (j = 0; j < cnt && map[j] < off; j++)
			;
		if (left && j > 0 && !(j == 1 && sq[0] == ' ')) {
			html->edit_off = map[j - 1];
			goto done;
		}
		if (!left && j < cnt && !(j == cnt - 1 && sq[j] == ' ' &&
				cnt > 1)) {
			html->edit_off = map[j + 1];
			goto done;
		}
	}
	/* the neighbouring text node */
	p = left ? ed_prev_node(n, html->edit_host) :
			ed_next_node(n, html->edit_host, false);
	while (p != NULL && !ed_is_text(p)) {
		q = left ? ed_prev_node(p, html->edit_host) :
				ed_next_node(p, html->edit_host, true);
		dom_node_unref(p);
		p = q;
	}
	if (p != NULL) {
		size_t plen = 0;
		char *pd = ed_data(p, &plen);
		free(pd);
		ed_set(html, html->edit_host, p, left ? plen : 0);
		dom_node_unref(p);
	}
done:
	free(d); free(sq); free(map);
	html_edit_caret_update(html);
}

/* up or down a line: the text at the caret's x on the line above/below */
static void ed_vertical(html_content *html, bool up)
{
	int x = html->edit_x, y, dx, dy, pixel_offset;
	struct box *b;
	size_t idx = 0;
	bool inside = false;
	plot_font_style_t fstyle;

	y = up ? html->edit_y - 2 : html->edit_y + html->edit_h + 2;
	if (y < 0)
		return;
	b = box_pick_text_box(html, x, y, 0, &dx, &dy);
	if (b == NULL || b->dom_text == NULL ||
			dom_node_contains(html->edit_host, b->dom_text,
			&inside) != DOM_NO_ERR || !inside)
		return;
	{
		int bx, by;
		box_coords(b, &bx, &by);
		if ((up && by >= html->edit_y) ||
				(!up && by <= html->edit_y))
			return;	/* still this line */
	}
	font_plot_style_from_css(&html->unit_len_ctx, b->style, &fstyle);
	guit->layout->position(&fstyle, b->text, b->length, dx, &idx,
			&pixel_offset);
	ed_set(html, html->edit_host, b->dom_text, ed_box_to_dom(html, b, idx));
	html_edit_caret_update(html);
}

/* start or end of the caret's line (its text box) */
static void ed_line_edge(html_content *html, bool end)
{
	struct box *b;
	size_t k;

	if (html->edit_node == NULL ||
			!ed_locate(html, html->edit_node, html->edit_off, &b, &k))
		return;
	html->edit_off = ed_box_to_dom(html, b, end ? b->length : 0);
	html_edit_caret_update(html);
}

/* exported interface documented in html/interaction.h */
bool html_edit_command(html_content *html, const char *cmd)
{
	if (strcmp(cmd, "copy") == 0)
		return ed_copy(html, false);
	if (html->edit_host == NULL)
		return false;
	if (strcmp(cmd, "cut") == 0)
		return ed_copy(html, true);
	if (strcmp(cmd, "selectAll") == 0) {
		ed_select_all(html);
		return true;
	}
	if (strcmp(cmd, "delete") == 0)
		return ed_delete(html, true);
	if (strcmp(cmd, "forwardDelete") == 0)
		return ed_delete(html, false);
	if (strcmp(cmd, "insertLineBreak") == 0 ||
			strcmp(cmd, "insertParagraph") == 0)
		return ed_line_break(html);
	return false;
}

/* exported interface documented in html/interaction.h */
bool html_edit_get_caret(html_content *html, dom_node **node, size_t *off)
{
	if (html->edit_host == NULL)
		return false;
	*node = html->edit_node != NULL ? html->edit_node : html->edit_host;
	*off = html->edit_node != NULL ? html->edit_off : 0;
	return true;
}

/* exported interface documented in html/interaction.h */
bool html_edit_set_caret(html_content *html, dom_node *node, size_t off)
{
	dom_node *host = ed_host_of(html, node);

	if (host == NULL)
		return false;
	if (ed_is_text(node)) {
		ed_set(html, host, node, off);
	} else {
		dom_node *t = ed_last_text(node);
		size_t len = 0;
		char *d = (t != NULL) ? ed_data(t, &len) : NULL;
		free(d);
		/* offset 0 in an element: its start; else its end */
		ed_set(html, host, t, off == 0 ? 0 : len);
		if (t != NULL) dom_node_unref(t);
	}
	dom_node_unref(host);
	html_edit_caret_update(html);
	return true;
}

/* a text node and byte offset for a DOM boundary point (node, off):
 * itself for text, else the text before child off (or the first text
 * in node for 0); referenced, or NULL */
static dom_node *ed_norm(dom_node *n, size_t *off)
{
	dom_nodelist *kids = NULL;
	dom_node *c = NULL, *t = NULL, *nx;
	size_t len = 0;
	char *d;

	if (ed_is_text(n))
		return dom_node_ref(n);
	if (*off > 0 && dom_node_get_child_nodes(n, &kids) == DOM_NO_ERR &&
			kids != NULL) {
		(void) dom_nodelist_item(kids, (uint32_t) (*off - 1), &c);
		dom_nodelist_unref(kids);
	}
	if (c != NULL) {
		t = ed_is_text(c) ? dom_node_ref(c) : ed_last_text(c);
		dom_node_unref(c);
	}
	if (t == NULL && *off > 0)
		t = ed_last_text(n);
	if (t != NULL) {
		d = ed_data(t, &len);
		free(d);
		*off = len;
		return t;
	}
	/* the first text in n */
	t = ed_next_node(n, n, true);
	while (t != NULL && !ed_is_text(t)) {
		nx = ed_next_node(t, n, true);
		dom_node_unref(t);
		t = nx;
	}
	*off = 0;
	return t;
}

/* exported interface documented in html/interaction.h */
bool html_edit_get_range(html_content *html, dom_node **an, size_t *ao,
		dom_node **fn, size_t *fo, bool *fwd)
{
	unsigned s, e, f;
	dom_node *sn, *en;
	size_t so, eo;

	*fwd = true;
	if (ed_sel_get(html, &s, &e) &&
			ed_idx_to_dom(html, s, false, &sn, &so) &&
			ed_idx_to_dom(html, e, true, &en, &eo)) {
		/* the caret is the focus; backwards if it is at the start */
		if (html->edit_node != NULL &&
				ed_dom_to_idx(html, html->edit_node,
				html->edit_off, &f) &&
				(f > s ? f - s : s - f) < (e > f ? e - f : f - e))
			*fwd = false;
		*an = *fwd ? sn : en; *ao = *fwd ? so : eo;
		*fn = *fwd ? en : sn; *fo = *fwd ? eo : so;
		return true;
	}
	if (!html_edit_get_caret(html, an, ao))
		return false;
	*fn = *an;
	*fo = *ao;
	return true;
}

/* exported interface documented in html/interaction.h */
bool html_edit_set_range(html_content *html, dom_node *an, size_t ao,
		dom_node *fn, size_t fo)
{
	dom_node *a, *f, *host;
	unsigned ai, fi;
	bool ok = false;

	a = ed_norm(an, &ao);
	f = ed_norm(fn, &fo);
	if (a != NULL && f != NULL && ed_dom_to_idx(html, a, ao, &ai) &&
			ed_dom_to_idx(html, f, fo, &fi)) {
		host = ed_host_of(html, f);
		if (host != NULL) {
			ed_set(html, host, f, fo);
			if (html->dyn.focus != host)
				html_focus_element(html, host, false, false);
			dom_node_unref(host);
			html_edit_caret_update(html);
		}
		ed_sel_set(html, ai, fi);
		ok = true;
	}
	if (a != NULL) dom_node_unref(a);
	if (f != NULL) dom_node_unref(f);
	return ok;
}

/* exported interface documented in html/interaction.h */
void html_edit_clear_range(html_content *html)
{
	if (html->sel != NULL && selection_active(html->sel))
		ed_sel_clear(html);
}

/* exported interface documented in html/interaction.h */
char *html_edit_selected_text(html_content *html)
{
	if (html->sel == NULL || !selection_active(html->sel))
		return NULL;
	return selection_get_copy(html->sel);
}

/* exported interface documented in html/interaction.h */
void html_edit_set_design_mode(html_content *html, bool on)
{
	html->design_mode = on;
	if (!on && html->edit_host != NULL && ed_attr(html->edit_host) != 1)
		ed_end_remove_caret(html);
}

/* a key while the caret is in an editing host; true if used */
static bool ed_key(html_content *html, uint32_t key)
{
	char buf[5];

	if (key >= NS_KEY_SEL_LEFT && key <= NS_KEY_SEL_LINE_END) {
		ed_extend(html, key);
		return true;
	}
	switch (key) {
	case NS_KEY_LEFT:
	case NS_KEY_RIGHT:
	case NS_KEY_UP:
	case NS_KEY_DOWN:
	case NS_KEY_LINE_START:
	case NS_KEY_LINE_END:
		if (ed_collapse(html, key))
			return true;
		break;
	case NS_KEY_SELECT_ALL:
		ed_select_all(html);
		return true;
	case NS_KEY_COPY_SELECTION:
		(void) ed_copy(html, false);
		return true;
	case NS_KEY_CUT_SELECTION:
		(void) ed_copy(html, true);
		return true;
	case NS_KEY_PASTE:
		return ed_paste(html);
	}

	switch (key) {
	case NS_KEY_DELETE_LEFT:
		return ed_delete(html, true);
	case NS_KEY_DELETE_RIGHT:
		return ed_delete(html, false);
	case NS_KEY_CR:
	case NS_KEY_NL:
		return ed_line_break(html);
	case NS_KEY_LEFT:
	case NS_KEY_RIGHT:
		ed_move(html, key == NS_KEY_LEFT);
		return true;
	case NS_KEY_UP:
	case NS_KEY_DOWN:
		ed_vertical(html, key == NS_KEY_UP);
		return true;
	case NS_KEY_LINE_START:
	case NS_KEY_LINE_END:
		ed_line_edge(html, key == NS_KEY_LINE_END);
		return true;
	case NS_KEY_ESCAPE:
		ed_sel_clear(html);
		ed_end_remove_caret(html);
		return true;
	case NS_KEY_TAB:
	case NS_KEY_SHIFT_TAB:
		ed_end_remove_caret(html);
		return false;	/* moves the focus */
	}
	if (key < 32 || (key >= 127 && key < 160) || key > 0x10FFFF)
		return false;
	/* UTF-8 */
	if (key < 0x80) {
		buf[0] = (char) key; buf[1] = 0;
	} else if (key < 0x800) {
		buf[0] = (char) (0xC0 | (key >> 6));
		buf[1] = (char) (0x80 | (key & 0x3F)); buf[2] = 0;
	} else if (key < 0x10000) {
		buf[0] = (char) (0xE0 | (key >> 12));
		buf[1] = (char) (0x80 | ((key >> 6) & 0x3F));
		buf[2] = (char) (0x80 | (key & 0x3F)); buf[3] = 0;
	} else {
		buf[0] = (char) (0xF0 | (key >> 18));
		buf[1] = (char) (0x80 | ((key >> 12) & 0x3F));
		buf[2] = (char) (0x80 | ((key >> 6) & 0x3F));
		buf[3] = (char) (0x80 | (key & 0x3F)); buf[4] = 0;
	}
	return html_edit_insert_text(html, buf);
}

/**
 * Handle keypresses.
 *
 * \param  c	content of type HTML
 * \param  key	The UCS4 character codepoint
 * \return true if key handled, false otherwise
 */
bool html_keypress(struct content *c, uint32_t key)
{
	html_content *html = (html_content *) c;
	struct selection *sel = html->sel;

	/** \todo
	 * At the moment, the front end interface for keypress only gives
	 * us a UCS4 key value.  This doesn't doesn't have all the information
	 * we need to fill out the event properly.  We don't get to know about
	 * modifier keys, and things like CTRL+C are passed in as
	 * \ref NS_KEY_COPY_SELECTION, a magic value outside the valid Unicode
	 * range.
	 *
	 * We need to:
	 *
	 * 1. Update the front end interface so that both press and release
	 *    events reach the core.
	 * 2. Stop encoding the special keys like \ref NS_KEY_COPY_SELECTION as
	 *    magic values in the front ends, so we just get the events, e.g.:
	 *    1. Press ctrl
	 *    2. Press c
	 *    3. Release c
	 *    4. Release ctrl
	 * 3. Pass all the new info to the DOM KeyboardEvent events.
	 * 4. If there is a focused element, fire the event at that, instead of
	 *    `html->layout->node`.
	 * 5. Rebuild the \ref NS_KEY_COPY_SELECTION values from the info we
	 *    now get given, and use that for the code below this
	 *    \ref fire_dom_keyboard_event call.
	 * 6. Move the code after this \ref fire_dom_keyboard_event call into
	 *    the default action handler for DOM events.
	 *
	 * This will mean that if the JavaScript event listener does
	 * `event.preventDefault()` then we won't handle the event when
	 * we're not supposed to.
	 */
	bool key_ok = true;

	/* at the focused element, if any (scripts' keyboard menus) */
	if (html->dyn.focus != NULL) {
		key_ok = fire_dom_keyboard_event(corestring_dom_keydown,
				html->dyn.focus, true, true, key);
	} else if (html->layout != NULL && html->layout->node != NULL) {
		key_ok = fire_dom_keyboard_event(corestring_dom_keydown,
				html->layout->node, true, true, key);
	}

	switch (html->focus_type) {
	case HTML_FOCUS_CONTENT:
		return content_keypress(html->focus_owner.content->object, key);

	case HTML_FOCUS_TEXTAREA:
		if (box_textarea_keypress(html, html->focus_owner.textarea, key) == NSERROR_OK) {
			return true;
		} else {
			return false;
		}

	default:
		/* Deal with it below */
		break;
	}

	/* the caret is in an editing host (contenteditable, designMode) */
	if (html->edit_host != NULL) {
		if (!key_ok)
			return true;
		if (ed_key(html, key))
			return true;
	}

	/* Tab moves the focus; Enter and Space act on the focused element.
	 * A keydown listener that cancels them keeps them for itself. */
	if (key == NS_KEY_TAB || key == NS_KEY_SHIFT_TAB) {
		return !key_ok || html_focus_move(html, key == NS_KEY_TAB);
	}
	if (html->dyn.focus != NULL && (key == NS_KEY_CR ||
			key == NS_KEY_NL || key == ' ')) {
		if (!key_ok)
			return true;
		if (html_focus_activate(html, key))
			return true;
	}
	/* a cancelled keydown of a scrolling key doesn't scroll the page
	 * (a focused <audio controls> seeks with the arrows; games) */
	if (!key_ok && (key == NS_KEY_LEFT || key == NS_KEY_RIGHT ||
			key == NS_KEY_UP || key == NS_KEY_DOWN ||
			key == NS_KEY_PAGE_UP || key == NS_KEY_PAGE_DOWN ||
			key == NS_KEY_LINE_START || key == NS_KEY_LINE_END ||
			key == NS_KEY_TEXT_START || key == NS_KEY_TEXT_END ||
			key == ' '))
		return true;

	switch (key) {
	case NS_KEY_COPY_SELECTION:
		if (!ed_copy(html, false))
			selection_copy_to_clipboard(sel);
		return true;

	case NS_KEY_CLEAR_SELECTION:
		selection_clear(sel, true);
		return true;

	case NS_KEY_SELECT_ALL:
		selection_select_all(sel);
		return true;

	case NS_KEY_ESCAPE:
		/* if there's no selection, leave Escape for the caller */
		return selection_clear(sel, true);
	}

	return false;
}


/**
 * Callback for in-page scrollbars.
 */
void html_overflow_scroll_callback(void *client_data,
		struct scrollbar_msg_data *scrollbar_data)
{
	struct html_scrollbar_data *data = client_data;
	html_content *html = (html_content *)data->c;
	struct box *box = data->box;
	union content_msg_data msg_data;
	html_drag_type drag_type;
	union html_drag_owner drag_owner;

	switch(scrollbar_data->msg) {
	case SCROLLBAR_MSG_MOVED:

		if (html->reflowing == true) {
			/* Can't redraw during layout, and it will
			 * be redrawn after layout anyway. */
			break;
		}

		html__redraw_a_box(html, box);
		break;
	case SCROLLBAR_MSG_SCROLL_START:
	{
		struct rect rect = { 0 };
			rect.x0 = scrollbar_data->x0;
			rect.y0 = scrollbar_data->y0;
			rect.x1 = scrollbar_data->x1;
			rect.y1 = scrollbar_data->y1;
		drag_type = HTML_DRAG_SCROLLBAR;
		drag_owner.scrollbar = scrollbar_data->scrollbar;
		html_set_drag_type(html, drag_type, drag_owner, &rect);
	}
		break;
	case SCROLLBAR_MSG_SCROLL_FINISHED:
		drag_type = HTML_DRAG_NONE;
		drag_owner.no_owner = true;
		html_set_drag_type(html, drag_type, drag_owner, NULL);

		msg_data.pointer = BROWSER_POINTER_AUTO;
		content_broadcast(data->c, CONTENT_MSG_POINTER, &msg_data);
		break;
	}
}


/* Documented in html_internal.h */
void html_set_drag_type(html_content *html, html_drag_type drag_type,
		union html_drag_owner drag_owner, const struct rect *rect)
{
	union content_msg_data msg_data;

	assert(html != NULL);

	html->drag_type = drag_type;
	html->drag_owner = drag_owner;

	switch (drag_type) {
	case HTML_DRAG_NONE:
		assert(drag_owner.no_owner == true);
		msg_data.drag.type = CONTENT_DRAG_NONE;
		break;

	case HTML_DRAG_SCROLLBAR:
	case HTML_DRAG_TEXTAREA_SCROLLBAR:
	case HTML_DRAG_CONTENT_SCROLL:
		msg_data.drag.type = CONTENT_DRAG_SCROLL;
		break;

	case HTML_DRAG_SELECTION:
	case HTML_DRAG_DND:	/* routes moves and the release here */
		assert(drag_owner.no_owner == true);
		fallthrough;
	case HTML_DRAG_TEXTAREA_SELECTION:
	case HTML_DRAG_CONTENT_SELECTION:
		msg_data.drag.type = CONTENT_DRAG_SELECTION;
		break;
	}
	msg_data.drag.rect = rect;

	/* Inform of the content's drag status change */
	content_broadcast((struct content *)html, CONTENT_MSG_DRAG, &msg_data);
}

/* Documented in html_internal.h */
void html_set_focus(html_content *html, html_focus_type focus_type,
		union html_focus_owner focus_owner, bool hide_caret,
		int x, int y, int height, const struct rect *clip)
{
	union content_msg_data msg_data;
	int x_off = 0;
	int y_off = 0;
	struct rect cr;
	bool textarea_lost_focus = html->focus_type == HTML_FOCUS_TEXTAREA &&
			focus_type != HTML_FOCUS_TEXTAREA;

	assert(html != NULL);

	/* a text field or child content takes the keys: leave editing */
	if (focus_type != HTML_FOCUS_SELF)
		html_edit_end(html);

	switch (focus_type) {
	case HTML_FOCUS_SELF:
		assert(focus_owner.self == true);
		if (html->focus_type == HTML_FOCUS_SELF)
			/* Don't need to tell anyone anything */
			return;
		break;

	case HTML_FOCUS_CONTENT:
		box_coords(focus_owner.content, &x_off, &y_off);
		break;

	case HTML_FOCUS_TEXTAREA:
		box_coords(focus_owner.textarea, &x_off, &y_off);
		break;
	}

	html->focus_type = focus_type;
	html->focus_owner = focus_owner;

	if (textarea_lost_focus) {
		msg_data.caret.type = CONTENT_CARET_REMOVE;
	} else if (focus_type != HTML_FOCUS_SELF && hide_caret) {
		msg_data.caret.type = CONTENT_CARET_HIDE;
	} else {
		if (clip != NULL) {
			cr = *clip;
			cr.x0 += x_off;
			cr.y0 += y_off;
			cr.x1 += x_off;
			cr.y1 += y_off;
		}

		msg_data.caret.type = CONTENT_CARET_SET_POS;
		msg_data.caret.pos.x = x + x_off;
		msg_data.caret.pos.y = y + y_off;
		msg_data.caret.pos.height = height;
		msg_data.caret.pos.clip = (clip == NULL) ? NULL : &cr;
	}

	/* Inform of the content's drag status change */
	content_broadcast((struct content *)html, CONTENT_MSG_CARET, &msg_data);
}

/* Documented in html_internal.h */
void html_set_selection(html_content *html, html_selection_type selection_type,
		union html_selection_owner selection_owner, bool read_only)
{
	union content_msg_data msg_data;
	struct box *box;
	bool changed = false;
	bool same_type = html->selection_type == selection_type;

	assert(html != NULL);

	if ((selection_type == HTML_SELECTION_NONE &&
			html->selection_type != HTML_SELECTION_NONE) ||
			(selection_type != HTML_SELECTION_NONE &&
			html->selection_type == HTML_SELECTION_NONE))
		/* Existance of selection has changed, and we'll need to
		 * inform our owner */
		changed = true;

	/* Clear any existing selection */
	if (html->selection_type != HTML_SELECTION_NONE) {
		switch (html->selection_type) {
		case HTML_SELECTION_SELF:
			if (same_type)
				break;
			selection_clear(html->sel, true);
			break;
		case HTML_SELECTION_TEXTAREA:
			if (same_type && html->selection_owner.textarea ==
					selection_owner.textarea)
				break;
			box = html->selection_owner.textarea;
			textarea_clear_selection(box->gadget->data.text.ta);
			break;
		case HTML_SELECTION_CONTENT:
			if (same_type && html->selection_owner.content ==
					selection_owner.content)
				break;
			box = html->selection_owner.content;
			content_clear_selection(box->object);
			break;
		default:
			break;
		}
	}

	html->selection_type = selection_type;
	html->selection_owner = selection_owner;

	if (!changed)
		/* Don't need to report lack of change to owner */
		return;

	/* Prepare msg */
	switch (selection_type) {
	case HTML_SELECTION_NONE:
		assert(selection_owner.none == true);
		msg_data.selection.selection = false;
		break;
	case HTML_SELECTION_SELF:
		assert(selection_owner.none == false);
		fallthrough;
	case HTML_SELECTION_TEXTAREA:
	case HTML_SELECTION_CONTENT:
		msg_data.selection.selection = true;
		break;
	default:
		break;
	}
	msg_data.selection.read_only = read_only;

	/* Inform of the content's selection status change */
	content_broadcast((struct content *)html, CONTENT_MSG_SELECTION,
			&msg_data);
}
