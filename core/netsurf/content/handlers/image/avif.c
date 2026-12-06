/*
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
 * Content handler for image/avif, for the legacy-Windows port.
 *
 * The decoding (libavif and dav1d) lives in lbavif.dll, behind the three
 * functions of port/include/nsavif.h.  At startup only the DLL's presence
 * in netsurf.exe's directory is checked; it is loaded the first time an
 * AVIF is decoded (port/include/nsdll.h).  Without the DLL, image/avif is
 * not registered and not advertised (nsavif_available()), and the browser
 * works as before.  A static build (NS_STATIC_CODECS) links the decoder
 * in and calls it directly.  Modelled on jpegxl.c: the headers are read when the
 * data is complete, the pixels on demand by the image cache.  Only the
 * first frame of an animated AVIF is shown.
 */

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "nsavif.h"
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

#include "image/avif.h"

/** Largest image accepted, in pixels and per side (as jpegxl.c). */
#define AVIF_MAX_PIXELS (16UL * 1024UL * 1024UL)
#define AVIF_MAX_SIDE 32768UL

#if defined(NS_STATIC_CODECS) || !defined(_WIN32)
/* linked in directly */
#define avif_info nsavif_info
#define avif_decode nsavif_decode
#define avif_ensure() true

bool nsavif_available(void)
{
	return true;
}
#else
static nsavif_info_fn avif_info;
static nsavif_decode_fn avif_decode;
static bool avif_present; /* lbavif.dll is there (checked at startup) */
static int avif_state; /* 0 not loaded yet, 1 loaded, -1 failed */

bool nsavif_available(void)
{
	return avif_present && avif_state >= 0;
}

/**
 * Load lbavif.dll and look up its functions, the first time an AVIF is
 * decoded.  It stays loaded for the life of the program.
 */
static bool avif_ensure(void)
{
	void *dll;
	nsavif_version_fn version;

	if (avif_state != 0)
		return avif_state > 0;
	avif_state = -1;
	dll = nsdll_load("lbavif.dll");
	if (dll == NULL) {
		NSLOG(netsurf, WARNING, ("lbavif.dll would not load"));
		return false;
	}
	version = (nsavif_version_fn)nsdll_sym(dll, "nsavif_version");
	avif_info = (nsavif_info_fn)nsdll_sym(dll, "nsavif_info");
	avif_decode = (nsavif_decode_fn)nsdll_sym(dll, "nsavif_decode");
	if (version == NULL || version() != NSAVIF_ABI_VERSION ||
	    avif_info == NULL || avif_decode == NULL) {
		NSLOG(netsurf, WARNING, ("lbavif.dll is the wrong version"));
		avif_info = NULL;
		avif_decode = NULL;
		nsdll_unload(dll);
		return false;
	}
	avif_state = 1;
	return true;
}
#endif

/**
 * Content create entry point.
 */
static nserror
nsavif_create(const content_handler *handler,
		lwc_string *imime_type, const struct http_parameter *params,
		llcache_handle *llcache, const char *fallback_charset,
		bool quirks, struct content **c)
{
	struct content *avif;
	nserror error;

	avif = calloc(1, sizeof(struct content));
	if (avif == NULL)
		return NSERROR_NOMEM;

	error = content__init(avif, handler, imime_type, params,
			      llcache, fallback_charset, quirks);
	if (error != NSERROR_OK) {
		free(avif);
		return error;
	}

	*c = avif;

	return NSERROR_OK;
}

/**
 * Create a bitmap from AVIF content.
 */
static struct bitmap *avif_cache_convert(struct content *c)
{
	struct bitmap *bitmap;
	const uint8_t *src_data;
	size_t src_size;
	uint8_t *output;
	unsigned long width, height;
	int has_alpha;
	int flags = 0;
	int res;
	bitmap_fmt_t avif_fmt;

	if (!avif_ensure())
		return NULL;

	src_data = content__get_source_data(c, &src_size);

	res = avif_info(src_data, src_size, AVIF_MAX_PIXELS, AVIF_MAX_SIDE,
			&width, &height, &has_alpha);
	if (res != NSAVIF_OK || (int)width != c->width ||
	    (int)height != c->height) {
		NSLOG(netsurf, INFO, ("unexpected avif geometry (%d)", res));
		return NULL;
	}

	avif_fmt.layout = BITMAP_LAYOUT_R8G8B8A8;
	avif_fmt.pma = false;
	if (bitmap_fmt.layout == BITMAP_LAYOUT_B8G8R8A8) {
		/* the decoder can write a Windows DIB's order directly */
		flags |= NSAVIF_BGRA;
		avif_fmt.layout = BITMAP_LAYOUT_B8G8R8A8;
	}
	if (!has_alpha) {
		/* no alpha: premultiplication makes no difference */
		avif_fmt.pma = bitmap_fmt.pma;
	}

	bitmap = guit->bitmap->create(c->width, c->height,
			has_alpha ? BITMAP_NONE : BITMAP_OPAQUE);
	if (bitmap == NULL)
		return NULL;

	output = guit->bitmap->get_buffer(bitmap);
	if (output == NULL) {
		guit->bitmap->destroy(bitmap);
		return NULL;
	}

	res = avif_decode(src_data, src_size, output,
			guit->bitmap->get_rowstride(bitmap),
			width, height, flags);
	if (res != NSAVIF_OK) {
		NSLOG(netsurf, INFO, ("avif decode failed (%d)", res));
		guit->bitmap->destroy(bitmap);
		return NULL;
	}

	bitmap_format_to_client(bitmap, &avif_fmt);
	guit->bitmap->modified(bitmap);

	return bitmap;
}

/**
 * Report failure.
 */
static bool avif_report_fail(struct content *c, const char *msg)
{
	union content_msg_data msg_data;
	NSLOG(netsurf, INFO, ("%s", msg));
	msg_data.errordata.errorcode = NSERROR_UNKNOWN;
	msg_data.errordata.errormsg = msg;
	content_broadcast(c, CONTENT_MSG_ERROR, &msg_data);
	return false;
}

/**
 * Convert a CONTENT_AVIF for display: read the size only; the pixels are
 * decoded by the image cache (avif_cache_convert).
 */
static bool nsavif_convert(struct content *c)
{
	const uint8_t *data;
	size_t size;
	unsigned long width, height;
	int has_alpha;
	int res;
	char *title;

	if (!avif_ensure())
		return avif_report_fail(c, "lbavif.dll would not load");

	data = content__get_source_data(c, &size);

	res = avif_info(data, size, AVIF_MAX_PIXELS, AVIF_MAX_SIDE,
			&width, &height, &has_alpha);
	if (res == NSAVIF_ERR_SIZE)
		return avif_report_fail(c, "image too large");
	if (res == NSAVIF_ERR_NOMEM)
		return avif_report_fail(c, "Unable to allocate decoder");
	if (res != NSAVIF_OK)
		return avif_report_fail(c, "unable to read image header");

	NSLOG(netsurf, INFO, ("got basic info x:%lu y:%lu", width, height));

	c->width = (int)width;
	c->height = (int)height;
	c->size = c->width * c->height * 4;

	image_cache_add(c, NULL, avif_cache_convert);

	title = messages_get_buff("AVIFTitle",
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
static nserror nsavif_clone(const struct content *old, struct content **newc)
{
	struct content *avif_c;
	nserror error;

	avif_c = calloc(1, sizeof(struct content));
	if (avif_c == NULL)
		return NSERROR_NOMEM;

	error = content__clone(old, avif_c);
	if (error != NSERROR_OK) {
		content_destroy(avif_c);
		return error;
	}

	/* re-convert if the content is ready */
	if ((old->status == CONTENT_STATUS_READY) ||
	    (old->status == CONTENT_STATUS_DONE)) {
		if (nsavif_convert(avif_c) == false) {
			content_destroy(avif_c);
			return NSERROR_CLONE_FAILED;
		}
	}

	*newc = avif_c;

	return NSERROR_OK;
}

static const content_handler nsavif_content_handler = {
	/* .fini = */ 0, /* .create = */ nsavif_create, /* .process_data = */ 0, /* .data_complete = */ nsavif_convert,
	/* .reformat = */ 0, /* .destroy = */ image_cache_destroy, /* .stop = */ 0, /* .mouse_track = */ 0,
	/* .mouse_action = */ 0, /* .keypress = */ 0, /* .redraw = */ image_cache_redraw, /* .open = */ 0,
	/* .close = */ 0, /* .clear_selection = */ 0, /* .get_selection = */ 0, /* .get_contextual_content = */ 0,
	/* .scroll_at_point = */ 0, /* .drop_file_at_point = */ 0, /* .debug_dump = */ 0, /* .debug = */ 0,
	/* .clone = */ nsavif_clone, /* .matches_quirks = */ 0, /* .get_encoding = */ 0, /* .type = */ image_cache_content_type,
	/* .add_user = */ 0, /* .remove_user = */ 0, /* .exec = */ 0, /* .saw_insecure_objects = */ 0,
	/* .textsearch_find = */ 0, /* .textsearch_bounds = */ 0, /* .textselection_redraw = */ 0, /* .textselection_copy = */ 0,
	/* .textselection_get_end = */ 0, /* .get_internal = */ image_cache_get_internal, /* .is_opaque = */ image_cache_is_opaque, /* .no_share = */ false,
};

nserror nsavif_init(void)
{
#if !defined(NS_STATIC_CODECS) && defined(_WIN32)
	avif_present = nsdll_present("lbavif.dll") != 0;
	if (!avif_present)
		NSLOG(netsurf, INFO, ("no lbavif.dll: no AVIF support"));
#endif
	if (!nsavif_available())
		return NSERROR_OK; /* no AVIF, nothing else lost */
	return content_factory_register_handler("image/avif",
			&nsavif_content_handler);
}
