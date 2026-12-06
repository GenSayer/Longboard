/*
 * Copyright 2019 Vincent Sanders <vince@netsurf-browser.org>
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
 * implementation of content handling for image/webp
 *
 * This implementation uses the google webp library.
 * Image cache handling is performed by the generic NetSurf handler.
 *
 * Legacy-Windows port: libwebp lives in lbwebp.dll, behind the three
 * functions of port/include/nswebp.h, loaded the first time a WebP is
 * decoded (port/include/nsdll.h).  Without the DLL, image/webp is not
 * registered and not advertised (nswebp_available()).  A static build
 * (NS_STATIC_CODECS) links the decoder in and calls it directly.
 */

#include <stdbool.h>
#include <stdlib.h>

#include "nswebp.h"
#include "nsdll.h"

#include "utils/utils.h"
#include "utils/log.h"
#include "utils/messages.h"
#include "netsurf/bitmap.h"
#include "content/llcache.h"
#include "content/content_protected.h"
#include "content/content_factory.h"
#include "desktop/gui_internal.h"
#include "desktop/bitmap.h"

#include "image/image_cache.h"

#include "webp.h"

/** Largest image accepted, in pixels and per side (as jpegxl.c). */
#define WEBP_MAX_PIXELS (16UL * 1024UL * 1024UL)
#define WEBP_MAX_SIDE 32768UL

#if defined(NS_STATIC_CODECS) || !defined(_WIN32)
/* linked in directly */
#define webp_info nswebp_info
#define webp_decode nswebp_decode
#define webp_ensure() true

bool nswebp_available(void)
{
	return true;
}
#else
static nswebp_info_fn webp_info;
static nswebp_decode_fn webp_decode;
static bool webp_present; /* lbwebp.dll is there (checked at startup) */
static int webp_state; /* 0 not loaded yet, 1 loaded, -1 failed */

bool nswebp_available(void)
{
	return webp_present && webp_state >= 0;
}

/**
 * Load lbwebp.dll and look up its functions, the first time a WebP is
 * decoded.  It stays loaded for the life of the program.
 */
static bool webp_ensure(void)
{
	void *dll;
	nswebp_version_fn version;

	if (webp_state != 0)
		return webp_state > 0;
	webp_state = -1;
	dll = nsdll_load("lbwebp.dll");
	if (dll == NULL) {
		NSLOG(netsurf, WARNING, ("lbwebp.dll would not load"));
		return false;
	}
	version = (nswebp_version_fn)nsdll_sym(dll, "nswebp_version");
	webp_info = (nswebp_info_fn)nsdll_sym(dll, "nswebp_info");
	webp_decode = (nswebp_decode_fn)nsdll_sym(dll, "nswebp_decode");
	if (version == NULL || version() != NSWEBP_ABI_VERSION ||
	    webp_info == NULL || webp_decode == NULL) {
		NSLOG(netsurf, WARNING, ("lbwebp.dll is the wrong version"));
		webp_info = NULL;
		webp_decode = NULL;
		nsdll_unload(dll);
		return false;
	}
	webp_state = 1;
	return true;
}
#endif

/**
 * Content create entry point.
 *
 * create a content object for the webp
 */
static nserror
webp_create(const content_handler *handler,
	      lwc_string *imime_type,
	      const struct http_parameter *params,
	      llcache_handle *llcache,
	      const char *fallback_charset,
	      bool quirks,
	      struct content **c)
{
	struct content *webp_c; /* webp content object */
	nserror res;

	webp_c = calloc(1, sizeof(struct content));
	if (webp_c == NULL) {
		return NSERROR_NOMEM;
	}

	res = content__init(webp_c,
			    handler,
			    imime_type,
			    params,
			    llcache,
			    fallback_charset,
			    quirks);
	if (res != NSERROR_OK) {
		free(webp_c);
		return res;
	}

	*c = webp_c;

	return NSERROR_OK;
}

/**
 * create a bitmap from webp content.
 */
static struct bitmap *
webp_cache_convert(struct content *c)
{
	const uint8_t *source_data; /* webp source data */
	size_t source_size; /* length of webp source data */
	unsigned long width, height;
	int has_alpha;
	int flags;
	int res;
	unsigned int bmap_flags;
	uint8_t *pixels = NULL;
	struct bitmap *bitmap = NULL;
	bitmap_fmt_t webp_fmt = { 0 };
		webp_fmt.layout = bitmap_fmt.layout;

	if (!webp_ensure())
		return NULL;

	source_data = content__get_source_data(c, &source_size);

	res = webp_info(source_data, source_size, WEBP_MAX_PIXELS,
			WEBP_MAX_SIDE, &width, &height, &has_alpha);
	if (res != NSWEBP_OK) {
		return NULL;
	}

	if (has_alpha == 0) {
		bmap_flags = BITMAP_OPAQUE;
		/* Image has no alpha. Premultiplied alpha makes no difference.
		 * Optimisation: Avoid unnecessary conversion by copying format.
		 */
		webp_fmt.pma = bitmap_fmt.pma;
	} else {
		bmap_flags = BITMAP_NONE;
	}

	/* create bitmap */
	bitmap = guit->bitmap->create((int)width, (int)height, bmap_flags);
	if (bitmap == NULL) {
		/* empty bitmap could not be created */
		return NULL;
	}

	pixels = guit->bitmap->get_buffer(bitmap);
	if (pixels == NULL) {
		/* bitmap with no buffer available */
		guit->bitmap->destroy(bitmap);
		return NULL;
	}

	switch (webp_fmt.layout) {
	default:
		/* WebP has no ABGR function, fall back to default. */
		webp_fmt.layout = BITMAP_LAYOUT_R8G8B8A8;
		fallthrough;
	case BITMAP_LAYOUT_R8G8B8A8:
		flags = 0;
		break;

	case BITMAP_LAYOUT_B8G8R8A8:
		flags = NSWEBP_BGRA;
		break;

	case BITMAP_LAYOUT_A8R8G8B8:
		flags = NSWEBP_ARGB;
		break;
	}
	res = webp_decode(source_data, source_size, pixels,
			guit->bitmap->get_rowstride(bitmap),
			width, height, flags);
	if (res != NSWEBP_OK) {
		/* decode failed */
		guit->bitmap->destroy(bitmap);
		return NULL;
	}

	bitmap_format_to_client(bitmap, &webp_fmt);
	guit->bitmap->modified(bitmap);

	return bitmap;
}

/**
 * Convert the webp source data content.
 *
 * This ensures there is valid webp source data in the content object
 *  and then adds it to the image cache ready to be converted on
 *  demand.
 *
 * \param c The webp content object
 * \return true on successful processing of the webp content else false
 */
static bool webp_convert(struct content *c)
{
	int res;
	const uint8_t* data;
	size_t data_size;
	unsigned long width;
	unsigned long height;
	int has_alpha;

	if (!webp_ensure())
		return false;

	data = content__get_source_data(c, &data_size);

	res = webp_info(data, data_size, WEBP_MAX_PIXELS, WEBP_MAX_SIDE,
			&width, &height, &has_alpha);
	if (res != NSWEBP_OK) {
		NSLOG(netsurf, INFO, ("nswebp_info failed (%d):%p", res, c));
		return false;
	}

	c->width = (int)width;
	c->height = (int)height;
	c->size = c->width * c->height * 4;

	image_cache_add(c, NULL, webp_cache_convert);

	content_set_ready(c);
	content_set_done(c);

	return true;
}

/**
 * Clone content.
 */
static nserror webp_clone(const struct content *old, struct content **new_c)
{
	struct content *webp_c; /* cloned webp content */
	nserror res;

	webp_c = calloc(1, sizeof(struct content));
	if (webp_c == NULL) {
		return NSERROR_NOMEM;
	}

	res = content__clone(old, webp_c);
	if (res != NSERROR_OK) {
		content_destroy(webp_c);
		return res;
	}

	/* re-convert if the content is ready */
	if ((old->status == CONTENT_STATUS_READY) ||
	    (old->status == CONTENT_STATUS_DONE)) {
		if (webp_convert(webp_c) == false) {
			content_destroy(webp_c);
			return NSERROR_CLONE_FAILED;
		}
	}

	*new_c = webp_c;

	return NSERROR_OK;
}

static const content_handler webp_content_handler = {
	/* .fini = */ 0, /* .create = */ webp_create, /* .process_data = */ 0, /* .data_complete = */ webp_convert,
	/* .reformat = */ 0, /* .destroy = */ image_cache_destroy, /* .stop = */ 0, /* .mouse_track = */ 0,
	/* .mouse_action = */ 0, /* .keypress = */ 0, /* .redraw = */ image_cache_redraw, /* .open = */ 0,
	/* .close = */ 0, /* .clear_selection = */ 0, /* .get_selection = */ 0, /* .get_contextual_content = */ 0,
	/* .scroll_at_point = */ 0, /* .drop_file_at_point = */ 0, /* .debug_dump = */ 0, /* .debug = */ 0,
	/* .clone = */ webp_clone, /* .matches_quirks = */ 0, /* .get_encoding = */ 0, /* .type = */ image_cache_content_type,
	/* .add_user = */ 0, /* .remove_user = */ 0, /* .exec = */ 0, /* .saw_insecure_objects = */ 0,
	/* .textsearch_find = */ 0, /* .textsearch_bounds = */ 0, /* .textselection_redraw = */ 0, /* .textselection_copy = */ 0,
	/* .textselection_get_end = */ 0, /* .get_internal = */ image_cache_get_internal, /* .is_opaque = */ image_cache_is_opaque, /* .no_share = */ false,
};

nserror nswebp_init(void)
{
#if !defined(NS_STATIC_CODECS) && defined(_WIN32)
	webp_present = nsdll_present("lbwebp.dll") != 0;
	if (!webp_present)
		NSLOG(netsurf, INFO, ("no lbwebp.dll: no WebP support"));
#endif
	if (!nswebp_available())
		return NSERROR_OK; /* no WebP, nothing else lost */
	return content_factory_register_handler("image/webp",
			&webp_content_handler);
}
