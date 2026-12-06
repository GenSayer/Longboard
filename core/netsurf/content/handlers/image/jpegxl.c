/*
 * Copyright 2023 Vincent Sanders <vince@netsurf-browser.org>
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
 * implementation of content handling for image/jpegxl
 *
 * NetSurf legacy-Windows port: this implementation uses jxldec, a plain-C
 * JPEG XL decoder (jxldec/dist/jxldec.h, MIT), instead of libjxl, which is
 * C++ and needs a far newer compiler.  jxldec takes the whole file in
 * memory, which is what the content layer has by data_complete anyway.
 * Only the first frame of an animation is shown.
 *
 * jxldec lives in lbjxl.dll, behind the three functions of
 * port/include/nsjxl.h, loaded the first time a JPEG XL is decoded
 * (port/include/nsdll.h).  Without the DLL, image/jxl is not registered
 * and not advertised (nsjpegxl_available()).  A static build
 * (NS_STATIC_CODECS) links the decoder in and calls it directly.
 */

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "nsjxl.h"
#include "nsdll.h"

#include "utils/utils.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "netsurf/bitmap.h"
#include "content/llcache.h"
#include "content/content.h"
#include "content/content_protected.h"
#include "content/content_factory.h"
#include "desktop/gui_internal.h"
#include "desktop/bitmap.h"

#include "image/image_cache.h"

#include "image/jpegxl.h"

/**
 * Largest image accepted, in pixels (and per side).  The decoder holds
 * float planes for the whole frame, several times the 4 bytes a pixel of
 * the bitmap needs; past this a page could exhaust a small machine.
 */
#define JPEGXL_MAX_PIXELS (16UL * 1024UL * 1024UL)
#define JPEGXL_MAX_SIDE 32768UL

#if defined(NS_STATIC_CODECS) || !defined(_WIN32)
/* linked in directly */
#define jxl_info nsjxl_info
#define jxl_decode nsjxl_decode
#define jxl_ensure() true

bool nsjpegxl_available(void)
{
	return true;
}
#else
static nsjxl_info_fn jxl_info;
static nsjxl_decode_fn jxl_decode;
static bool jxl_present; /* lbjxl.dll is there (checked at startup) */
static int jxl_state; /* 0 not loaded yet, 1 loaded, -1 failed */

bool nsjpegxl_available(void)
{
	return jxl_present && jxl_state >= 0;
}

/**
 * Load lbjxl.dll and look up its functions, the first time a JPEG XL is
 * decoded.  It stays loaded for the life of the program.
 */
static bool jxl_ensure(void)
{
	void *dll;
	nsjxl_version_fn version;

	if (jxl_state != 0)
		return jxl_state > 0;
	jxl_state = -1;
	dll = nsdll_load("lbjxl.dll");
	if (dll == NULL) {
		NSLOG(netsurf, WARNING, ("lbjxl.dll would not load"));
		return false;
	}
	version = (nsjxl_version_fn)nsdll_sym(dll, "nsjxl_version");
	jxl_info = (nsjxl_info_fn)nsdll_sym(dll, "nsjxl_info");
	jxl_decode = (nsjxl_decode_fn)nsdll_sym(dll, "nsjxl_decode");
	if (version == NULL || version() != NSJXL_ABI_VERSION ||
	    jxl_info == NULL || jxl_decode == NULL) {
		NSLOG(netsurf, WARNING, ("lbjxl.dll is the wrong version"));
		jxl_info = NULL;
		jxl_decode = NULL;
		nsdll_unload(dll);
		return false;
	}
	jxl_state = 1;
	return true;
}
#endif

/**
 * Content create entry point.
 */
static nserror
nsjpegxl_create(const content_handler *handler,
		lwc_string *imime_type, const struct http_parameter *params,
		llcache_handle *llcache, const char *fallback_charset,
		bool quirks, struct content **c)
{
	struct content *jpeg;
	nserror error;

	jpeg = calloc(1, sizeof(struct content));
	if (jpeg == NULL)
		return NSERROR_NOMEM;

	error = content__init(jpeg, handler, imime_type, params,
			      llcache, fallback_charset, quirks);
	if (error != NSERROR_OK) {
		free(jpeg);
		return error;
	}

	*c = jpeg;

	return NSERROR_OK;
}

/**
 * create a bitmap from jpeg xl content.
 */
static struct bitmap *
jpegxl_cache_convert(struct content *c)
{
	struct bitmap *bitmap = NULL;
	const uint8_t *src_data;
	size_t src_size;
	uint8_t *output;
	unsigned long width, height;
	int has_alpha, premultiplied;
	int flags = 0;
	int res;
	bitmap_fmt_t jxl_fmt;

	if (!jxl_ensure())
		return NULL;

	src_data = content__get_source_data(c, &src_size);

	res = jxl_info(src_data, src_size, JPEGXL_MAX_PIXELS, JPEGXL_MAX_SIDE,
			&width, &height, &has_alpha, &premultiplied);
	if (res != NSJXL_OK || (int)width != c->width ||
	    (int)height != c->height) {
		NSLOG(netsurf, INFO, ("unexpected jxl render geometry (%d)", res));
		return NULL;
	}

	jxl_fmt.layout = BITMAP_LAYOUT_R8G8B8A8;
	if (bitmap_fmt.layout == BITMAP_LAYOUT_B8G8R8A8) {
		/* the decoder can write a Windows DIB's order directly */
		flags |= NSJXL_BGRA;
		jxl_fmt.layout = BITMAP_LAYOUT_B8G8R8A8;
	}
	if (!has_alpha) {
		/* no alpha: premultiplication makes no difference, so skip
		 * the conversion by matching the client's format */
		jxl_fmt.pma = bitmap_fmt.pma;
	} else {
		jxl_fmt.pma = premultiplied ? true : false;
	}

	bitmap = guit->bitmap->create(c->width, c->height,
			has_alpha ? BITMAP_NONE : BITMAP_OPAQUE);
	if (bitmap == NULL) {
		/* empty bitmap could not be created */
		return NULL;
	}

	output = guit->bitmap->get_buffer(bitmap);
	if (output == NULL) {
		/* bitmap with no buffer available */
		guit->bitmap->destroy(bitmap);
		return NULL;
	}

	res = jxl_decode(src_data, src_size, output,
			guit->bitmap->get_rowstride(bitmap),
			width, height, flags);
	if (res != NSJXL_OK) {
		NSLOG(netsurf, INFO, ("jxl frame render failed (%d)", res));
		guit->bitmap->destroy(bitmap);
		return NULL;
	}

	bitmap_format_to_client(bitmap, &jxl_fmt);
	guit->bitmap->modified(bitmap);

	return bitmap;
}

/**
 * report failure
 */
static bool jxl_report_fail(struct content *c, const char *msg)
{
	union content_msg_data msg_data;
	NSLOG(netsurf, INFO, ("%s", msg));
	msg_data.errordata.errorcode = NSERROR_UNKNOWN;
	msg_data.errordata.errormsg = msg;
	content_broadcast(c, CONTENT_MSG_ERROR, &msg_data);
	return false;
}

/**
 * Convert a CONTENT_JPEGXL for display.
 *
 * Only the headers are read here; the pixels are decoded on demand by the
 * image cache (jpegxl_cache_convert).
 */
static bool nsjpegxl_convert(struct content *c)
{
	const uint8_t *data;
	size_t size;
	unsigned long width, height;
	int has_alpha, premultiplied;
	char *title;
	int res;

	if (!jxl_ensure())
		return jxl_report_fail(c, "lbjxl.dll would not load");

	/* check image header is valid and get width/height */
	data = content__get_source_data(c, &size);

	res = jxl_info(data, size, JPEGXL_MAX_PIXELS, JPEGXL_MAX_SIDE,
			&width, &height, &has_alpha, &premultiplied);
	if (res == NSJXL_ERR_SIGNATURE)
		return jxl_report_fail(c, "Signature failed");
	if (res == NSJXL_ERR_NOMEM)
		return jxl_report_fail(c, "Unable to allocate decoder");
	if (res == NSJXL_ERR_SIZE)
		return jxl_report_fail(c, "image too large");
	if (res != NSJXL_OK)
		return jxl_report_fail(c, "unable to read image header");

	NSLOG(netsurf, INFO, ("got basic info x:%lu y:%lu", width, height));

	c->width = (int)width;
	c->height = (int)height;
	c->size = c->width * c->height * 4;

	image_cache_add(c, NULL, jpegxl_cache_convert);

	/* set title text */
	title = messages_get_buff("JPEGXLTitle",
			nsurl_access_leaf(llcache_handle_get_url(c->llcache)),
			c->width, c->height);
	if (title != NULL) {
		content__set_title(c, title);
		free(title);
	}

	content_set_ready(c);
	content_set_done(c);
	content_set_status(c, ""); /* Done: update status bar */

	return true;
}


/**
 * Clone content.
 */
static nserror nsjpegxl_clone(const struct content *old, struct content **newc)
{
	struct content *jpegxl_c;
	nserror error;

	jpegxl_c = calloc(1, sizeof(struct content));
	if (jpegxl_c == NULL)
		return NSERROR_NOMEM;

	error = content__clone(old, jpegxl_c);
	if (error != NSERROR_OK) {
		content_destroy(jpegxl_c);
		return error;
	}

	/* re-convert if the content is ready */
	if ((old->status == CONTENT_STATUS_READY) ||
	    (old->status == CONTENT_STATUS_DONE)) {
		if (nsjpegxl_convert(jpegxl_c) == false) {
			content_destroy(jpegxl_c);
			return NSERROR_CLONE_FAILED;
		}
	}

	*newc = jpegxl_c;

	return NSERROR_OK;
}

static const content_handler nsjpegxl_content_handler = {
	/* .fini = */ 0, /* .create = */ nsjpegxl_create, /* .process_data = */ 0, /* .data_complete = */ nsjpegxl_convert,
	/* .reformat = */ 0, /* .destroy = */ image_cache_destroy, /* .stop = */ 0, /* .mouse_track = */ 0,
	/* .mouse_action = */ 0, /* .keypress = */ 0, /* .redraw = */ image_cache_redraw, /* .open = */ 0,
	/* .close = */ 0, /* .clear_selection = */ 0, /* .get_selection = */ 0, /* .get_contextual_content = */ 0,
	/* .scroll_at_point = */ 0, /* .drop_file_at_point = */ 0, /* .debug_dump = */ 0, /* .debug = */ 0,
	/* .clone = */ nsjpegxl_clone, /* .matches_quirks = */ 0, /* .get_encoding = */ 0, /* .type = */ image_cache_content_type,
	/* .add_user = */ 0, /* .remove_user = */ 0, /* .exec = */ 0, /* .saw_insecure_objects = */ 0,
	/* .textsearch_find = */ 0, /* .textsearch_bounds = */ 0, /* .textselection_redraw = */ 0, /* .textselection_copy = */ 0,
	/* .textselection_get_end = */ 0, /* .get_internal = */ image_cache_get_internal, /* .is_opaque = */ image_cache_is_opaque, /* .no_share = */ false,
};

nserror nsjpegxl_init(void)
{
#if !defined(NS_STATIC_CODECS) && defined(_WIN32)
	jxl_present = nsdll_present("lbjxl.dll") != 0;
	if (!jxl_present)
		NSLOG(netsurf, INFO, ("no lbjxl.dll: no JPEG XL support"));
#endif
	if (!nsjpegxl_available())
		return NSERROR_OK; /* no JPEG XL, nothing else lost */
	return content_factory_register_handler("image/jxl",
			&nsjpegxl_content_handler);
}
