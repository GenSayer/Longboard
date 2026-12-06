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
 * Web fonts: @font-face rules fetched and handed to the frontend.
 *
 * Each face is fetched once per run, from its first source this build can
 * use (TrueType, OpenType or WOFF; not WOFF2, which needs Brotli).  The
 * frontend registers it under the CSS family name; pages that asked for
 * fonts are reformatted as each one arrives.  Text shows in a fallback font
 * until then, as browsers with font-display: swap do.
 */

#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libcss/libcss.h>
#include <zlib.h>

#include "utils/errors.h"
#include "utils/log.h"
#include "utils/nsurl.h"
#include "netsurf/layout.h"
#include "content/llcache.h"
#include "content/content_protected.h"
#include "netsurf/misc.h"
#include "desktop/gui_internal.h"
#include "css/css.h"

#include "netsurf/content.h"
#include "content/hlcache.h"
#include "html/html.h"
#include "html/private.h"
#include "html/font_face.h"
#include "html/csp.h"

/** Most faces fetched in a run */
#define FONT_FACE_MAX 64
/** Most pages waiting on fonts */
#define FONT_PAGE_MAX 16
/** Largest font accepted */
#define FONT_FACE_SIZE_MAX (4 * 1024 * 1024)

struct font_face_fetch {
	char *family;
	nsurl *url;
	llcache_handle *handle;
	bool started;
	bool done;
};

static struct font_face_fetch font_faces[FONT_FACE_MAX];
static int font_face_count = 0;
static struct html_content *font_pages[FONT_PAGE_MAX];

static uint32_t be32(const uint8_t *p)
{
	return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) |
			((uint32_t) p[2] << 8) | p[3];
}

static unsigned be16(const uint8_t *p)
{
	return ((unsigned) p[0] << 8) | p[1];
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t) (v >> 24); p[1] = (uint8_t) (v >> 16);
	p[2] = (uint8_t) (v >> 8); p[3] = (uint8_t) v;
}

/**
 * Unpack a WOFF (1.0) file into the TrueType or OpenType file it holds.
 *
 * \return a malloc()ed file, or NULL
 */
static uint8_t *font_face_unwoff(const uint8_t *in, size_t len, size_t *outlen)
{
	unsigned n, i, search = 1, entry = 0;
	size_t total, pos;
	uint8_t *out;

	if (len < 44 || be32(in) != 0x774F4646 /* wOFF */)
		return NULL;
	n = be16(in + 12);
	total = be32(in + 16);
	if (n == 0 || n > 200 || len < 44 + (size_t) n * 20 ||
			total > FONT_FACE_SIZE_MAX * 4 || total < 12 + n * 16)
		return NULL;
	out = calloc(1, total + 4 * n);
	if (out == NULL)
		return NULL;

	while (search * 2 <= n) {
		search *= 2;
		entry++;
	}
	put32(out, be32(in + 4));		/* flavor */
	out[4] = (uint8_t) (n >> 8); out[5] = (uint8_t) n;
	out[6] = (uint8_t) ((search * 16) >> 8); out[7] = (uint8_t) (search * 16);
	out[8] = 0; out[9] = (uint8_t) entry;
	out[10] = (uint8_t) ((n * 16 - search * 16) >> 8);
	out[11] = (uint8_t) (n * 16 - search * 16);

	pos = 12 + (size_t) n * 16;
	for (i = 0; i < n; i++) {
		const uint8_t *d = in + 44 + i * 20;
		uint32_t off = be32(d + 4), clen = be32(d + 8);
		uint32_t olen = be32(d + 12);
		uint8_t *dir = out + 12 + i * 16;

		if ((size_t) off + clen > len || pos + olen > total + 4 * n) {
			free(out);
			return NULL;
		}
		memcpy(dir, d, 4);			/* tag */
		put32(dir + 4, be32(d + 16));		/* checksum */
		put32(dir + 8, (uint32_t) pos);
		put32(dir + 12, olen);
		if (clen < olen) {
			uLongf dlen = olen;

			if (uncompress(out + pos, &dlen, in + off, clen) != Z_OK ||
					dlen != olen) {
				free(out);
				return NULL;
			}
		} else {
			memcpy(out + pos, in + off, olen);
		}
		pos += (olen + 3) & ~3u;
	}
	*outlen = pos;
	return out;
}

/**
 * The family name inside a TrueType or OpenType file, from its name table
 * (Windows names first, as GDI knows the font by those).
 */
static bool font_face_family(const uint8_t *f, size_t len, char *out,
		size_t outlen)
{
	unsigned n, i, count, strings, pass;
	uint32_t off = 0, tlen = 0;

	if (len < 12)
		return false;
	n = be16(f + 4);
	for (i = 0; i < n && 12 + (i + 1) * 16 <= len; i++) {
		if (memcmp(f + 12 + i * 16, "name", 4) == 0) {
			off = be32(f + 12 + i * 16 + 8);
			tlen = be32(f + 12 + i * 16 + 12);
		}
	}
	if (off == 0 || (size_t) off + tlen > len || tlen < 6)
		return false;
	count = be16(f + off + 2);
	strings = be16(f + off + 4);

	for (pass = 0; pass < 2; pass++) {
		for (i = 0; i < count && 6 + (i + 1) * 12 <= tlen; i++) {
			const uint8_t *r = f + off + 6 + i * 12;
			unsigned platform = be16(r), id = be16(r + 6);
			unsigned slen = be16(r + 8), soff = be16(r + 10);
			const uint8_t *s = f + off + strings + soff;
			size_t k, o = 0;

			if (id != 1 || (pass == 0 && platform != 3) ||
					(pass == 1 && platform != 1) ||
					(size_t) strings + soff + slen > tlen)
				continue;
			if (platform == 3) {
				for (k = 0; k + 1 < slen && o + 1 < outlen; k += 2)
					out[o++] = (s[k] == 0) ? (char) s[k + 1] : '?';
			} else {
				for (k = 0; k < slen && o + 1 < outlen; k++)
					out[o++] = (char) s[k];
			}
			out[o] = '\0';
			if (o > 0)
				return true;
		}
	}
	return false;
}

static void font_face_reformat_pages(void)
{
	int i;

	for (i = 0; i < FONT_PAGE_MAX; i++) {
		struct html_content *c = font_pages[i];

		if (c != NULL && (c->base.status == CONTENT_STATUS_READY ||
				c->base.status == CONTENT_STATUS_DONE))
			content__reformat(&c->base, false,
					c->base.available_width,
					c->base.available_height);
	}
}

static nserror font_face_callback(llcache_handle *handle,
		const llcache_event *event, void *pw)
{
	struct font_face_fetch *f = pw;
	const uint8_t *data;
	size_t size = 0;

	switch (event->type) {
	case LLCACHE_EVENT_DONE:
		data = llcache_handle_get_source_data(handle, &size);
		if (data != NULL && size > 0 && size <= FONT_FACE_SIZE_MAX &&
				guit->layout->load_font != NULL) {
			uint8_t *sfnt = font_face_unwoff(data, size, &size);
			char face[64];

			if (sfnt != NULL)
				data = sfnt;
			NSLOG(netsurf, INFO, ("web font '%s': %u bytes%s",
					f->family, (unsigned) size,
					sfnt ? " unpacked from WOFF" : ""));
			if (font_face_family(data, size, face, sizeof(face)) &&
					guit->layout->load_font(f->family, face,
					data, size) == NSERROR_OK) {
				NSLOG(netsurf, INFO, ("web font '%s' is '%s'",
						f->family, face));
				font_face_reformat_pages();
			}
			free(sfnt);
		}
		f->done = true;
		f->handle = NULL;
		llcache_handle_release(handle);
		break;

	case LLCACHE_EVENT_ERROR:
		NSLOG(netsurf, INFO, ("web font '%s' fetch failed", f->family));
		f->done = true;
		f->handle = NULL;
		llcache_handle_release(handle);
		break;

	default:
		break;
	}

	return NSERROR_OK;
}

/* Whether a source is one we can use */
static bool font_face_usable(const css_font_face_src *src, nsurl **url)
{
	lwc_string *location = NULL;
	css_font_face_format format = css_font_face_src_format(src);
	const char *s;
	size_t len;

	if (css_font_face_src_location_type(src) !=
			CSS_FONT_FACE_LOCATION_TYPE_URI)
		return false;
	if (format != CSS_FONT_FACE_FORMAT_UNSPECIFIED &&
			format != CSS_FONT_FACE_FORMAT_WOFF &&
			format != CSS_FONT_FACE_FORMAT_OPENTYPE)
		return false;
	if (css_font_face_src_get_location(src, &location) != CSS_OK ||
			location == NULL)
		return false;

	/* format("woff2") reads as woff: tell by the name */
	s = lwc_string_data(location);
	len = lwc_string_length(location);
	while (len > 0 && (s[len - 1] == '#' || s[len - 1] == '?'))
		len--;
	if ((len > 6 && strncasecmp(s + len - 6, ".woff2", 6) == 0) ||
			strstr(s, ".woff2?") != NULL ||
			strstr(s, ".woff2#") != NULL ||
			(len > 4 && strncasecmp(s + len - 4, ".eot", 4) == 0) ||
			(len > 4 && strncasecmp(s + len - 4, ".svg", 4) == 0))
		return false;

	return nsurl_create(s, url) == NSERROR_OK;
}

/* exported interface documented in html/font_face.h */
int html_font_faces_pending(void)
{
	int k, n = 0;

	for (k = 0; k < font_face_count; k++) {
		if (!font_faces[k].done)
			n++;
	}
	return n;
}

static void font_face_start(void *p)
{
	int k;

	(void) p;
	for (k = 0; k < font_face_count; k++) {
		struct font_face_fetch *f = &font_faces[k];

		if (f->started)
			continue;
		f->started = true;
		if (llcache_handle_retrieve(f->url, 0, NULL, NULL,
				font_face_callback, f, &f->handle) != NSERROR_OK) {
			f->handle = NULL;
			f->done = true;
			continue;
		}
		NSLOG(netsurf, INFO, ("fetching web font '%s' from %s",
				f->family, nsurl_access(f->url)));
	}
}

static void font_face_found(void *pw, const css_font_face *face)
{
	lwc_string *family = NULL;
	const css_font_face_src *src = NULL;
	nsurl *url = NULL;
	struct font_face_fetch *f;
	uint32_t i;
	int k;

	(void) pw;

	if (font_face_count >= FONT_FACE_MAX ||
			css_font_face_get_font_family(face, &family) != CSS_OK ||
			family == NULL)
		return;

	for (i = 0; css_font_face_get_src(face, i, &src) == CSS_OK &&
			src != NULL; i++) {
		if (font_face_usable(src, &url))
			break;
	}
	if (url == NULL)
		return;

	for (k = 0; k < font_face_count; k++) {
		if (nsurl_compare(font_faces[k].url, url, NSURL_COMPLETE)) {
			nsurl_unref(url);
			return;
		}
	}

	/* CSP font-src */
	if (pw != NULL && ((struct html_content *) pw)->csp != NULL &&
	    !csp_allows_url(((struct html_content *) pw)->csp, CSP_FONT_SRC,
			url, NULL, true)) {
		nsurl_unref(url);
		return;
	}

	f = &font_faces[font_face_count];
	f->family = strdup(lwc_string_data(family));
	if (f->family == NULL) {
		nsurl_unref(url);
		return;
	}
	f->url = url;
	f->done = false;
	f->handle = NULL;
	f->started = false;
	font_face_count++;
	/* Started from the scheduler, outside the page's own conversion */
	guit->misc->schedule(0, font_face_start, NULL);
}

/* exported interface documented in html/font_face.h */
void html_font_faces_scan(struct html_content *c)
{
	uint32_t i;
	int k, free_slot = -1;
	bool any = false;

	if (guit->layout->load_font == NULL)
		return;

	for (i = 0; i != c->stylesheet_count; i++) {
		struct html_stylesheet *s = &c->stylesheets[i];
		css_stylesheet *sheet;
		int before = font_face_count;

		if (s->sheet == NULL || s->unused)
			continue;
		sheet = nscss_get_stylesheet(s->sheet);
		if (sheet == NULL)
			continue;
		css_stylesheet_font_faces(sheet, font_face_found, c);
		if (font_face_count != before)
			any = true;
	}

	if (!any)
		return;

	/* Remember the page, to reformat it as fonts arrive */
	for (k = 0; k < FONT_PAGE_MAX; k++) {
		if (font_pages[k] == c)
			return;
		if (font_pages[k] == NULL && free_slot < 0)
			free_slot = k;
	}
	if (free_slot >= 0)
		font_pages[free_slot] = c;
}

/* exported interface documented in html/font_face.h */
void html_font_faces_forget(struct html_content *c)
{
	int k;

	for (k = 0; k < FONT_PAGE_MAX; k++) {
		if (font_pages[k] == c)
			font_pages[k] = NULL;
	}
}
