/*
 * Copyright 2009 - 2014 Vincent Sanders <vince@netsurf-browser.org>
 * Copyright 2009 - 2013 Michael Drake <tlsa@netsurf-browser.org>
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
 * Windows font handling and character encoding implementation.
 */

#include "win32legacy/compat.h" /* first: names newer than the SDK */
#include "utils/config.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "netsurf/inttypes.h"
#include "utils/log.h"
#include "utils/nsoption.h"
#include "utils/utf8.h"
#include "netsurf/layout.h"
#include "netsurf/utf8.h"
#include "netsurf/plot_style.h"

#include "win32legacy/font.h"
#include "win32legacy/wide.h"

HWND font_hwnd;

/*
 * Web fonts.  GDI knows each by the family name inside the file, so a CSS
 * family name maps to that.  Windows 2000 and later take the file from
 * memory (AddFontMemResourceEx, looked up at run time so 95 and NT 3.51
 * still load us); before that it goes through a temporary file and
 * AddFontResource, which every 32-bit Windows has.
 */
#define WEBFONT_MAX 64

struct webfont {
	char css[64];		/**< font-family in the page's CSS */
	char face[LF_FACESIZE];	/**< family name GDI knows it by */
	char file[MAX_PATH];	/**< temporary file, when there is one */
};

static struct webfont webfonts[WEBFONT_MAX];
static int webfont_count = 0;

typedef HANDLE (WINAPI *add_font_mem_fn)(PVOID, DWORD, PVOID, DWORD *);

/** The web font for a style's first family that is one, or -1 */
static int webfont_find(const plot_font_style_t *style)
{
	lwc_string * const *f;
	int i;

	if (webfont_count == 0 || style->families == NULL)
		return -1;
	for (f = style->families; *f != NULL; f++) {
		for (i = 0; i < webfont_count; i++) {
			if (stricmp(lwc_string_data(*f), webfonts[i].css) == 0)
				return i;
		}
	}
	return -1;
}

/*
 * NetSurf port: AddFontResource puts a font in the system-wide font table
 * (95/98/ME, NT 3.51 and 4.0 have no private fonts), under the family name
 * inside the file.  A web font named like an installed font then replaces
 * it for every program, and on 9x a broken name table (html5test.com's
 * font has Mac names in UTF-16, read there as an empty family) made
 * ordinary Arial text vanish.  So the temporary file gets a new name
 * table: one unique family name, Windows Unicode records only.
 */
#define BE16(p) ((unsigned) (((p)[0] << 8) | (p)[1]))
#define BE32(p) (((unsigned long) (p)[0] << 24) | ((unsigned long) (p)[1] << 16) | \
		((unsigned long) (p)[2] << 8) | (unsigned long) (p)[3])

static void put16(unsigned char *p, unsigned v)
{
	p[0] = (unsigned char) (v >> 8);
	p[1] = (unsigned char) v;
}

static void put32(unsigned char *p, unsigned long v)
{
	p[0] = (unsigned char) (v >> 24);
	p[1] = (unsigned char) (v >> 16);
	p[2] = (unsigned char) (v >> 8);
	p[3] = (unsigned char) v;
}

static unsigned long sfnt_sum(const unsigned char *p, size_t len)
{
	unsigned long s = 0;
	size_t i;

	for (i = 0; i + 4 <= len; i += 4)
		s = (s + BE32(p + i)) & 0xffffffffUL;
	if (i < len) {
		unsigned char t[4] = { 0, 0, 0, 0 };

		memcpy(t, p + i, len - i);
		s = (s + BE32(t)) & 0xffffffffUL;
	}
	return s;
}

/** The font with its name table replaced; NULL if it isn't a plain sfnt */
static unsigned char *webfont_rename(const unsigned char *d, size_t size,
		const char *name, size_t *out_size)
{
	unsigned n, m, i, k, nl = (unsigned) strlen(name), sub = 7;
	unsigned char *o, *dir, *nt;
	unsigned long pos, head_at = 0;
	size_t total, ntlen;
	static const char regular[] = "Regular";

	if (size < 12 || (BE32(d) != 0x00010000UL && BE32(d) != 0x74727565UL))
		return NULL; /* 1.0 or 'true' TrueType; CFF fonts are left */
	n = BE16(d + 4);
	if (n == 0 || n > 64 || 12 + 16 * (size_t) n > size)
		return NULL;
	/* the new name table: family, subfamily, unique id (GDI refuses a
	 * font without one), full name, PostScript name */
	ntlen = 6 + 5 * 12 + 2 * (nl + sub);
	total = 12 + 16 * (size_t) (n + 1) + ((ntlen + 3) & ~3u);
	for (i = 0; i < n; i++) {
		const unsigned char *e = d + 12 + 16 * i;
		unsigned long off = BE32(e + 8), len = BE32(e + 12);

		if (off > size || len > size - off)
			return NULL;
		total += (len + 3) & ~3UL;
	}
	o = calloc(1, total);
	if (o == NULL)
		return NULL;
	nt = malloc(ntlen);
	if (nt == NULL) {
		free(o);
		return NULL;
	}
	put16(nt, 0);
	put16(nt + 2, 5);
	put16(nt + 4, 6 + 5 * 12);
	for (k = 0; k < 5; k++) {
		static const unsigned ids[5] = { 1, 2, 3, 4, 6 };
		unsigned char *r = nt + 6 + 12 * k;

		put16(r, 3);		/* Windows */
		put16(r + 2, 1);	/* Unicode BMP */
		put16(r + 4, 0x409);	/* en-US */
		put16(r + 6, ids[k]);
		put16(r + 8, 2 * (ids[k] == 2 ? sub : nl));
		put16(r + 10, ids[k] == 2 ? 2 * nl : 0);
	}
	for (k = 0; k < nl; k++)
		put16(nt + 66 + 2 * k, (unsigned char) name[k]);
	for (k = 0; k < sub; k++)
		put16(nt + 66 + 2 * (nl + k), (unsigned char) regular[k]);

	/* tables in tag order, the new 'name' among them; old name and DSIG
	 * (its signature no longer fits) dropped */
	memcpy(o, d, 4);
	m = 0;
	dir = o + 12;
	pos = 12 + 16 * (unsigned long) (n + 1);
	{
		bool name_done = false;

		for (i = 0; i <= n; i++) {
			const unsigned char *e = (i < n) ? d + 12 + 16 * i : NULL;
			const unsigned char *src;
			unsigned long len;
			unsigned char *de;

			if (e != NULL && (memcmp(e, "name", 4) == 0 ||
					memcmp(e, "DSIG", 4) == 0))
				continue;
			if (!name_done && (e == NULL || memcmp(e, "name", 4) > 0)) {
				de = dir + 16 * m++;
				memcpy(de, "name", 4);
				memcpy(o + pos, nt, ntlen);
				put32(de + 4, sfnt_sum(nt, ntlen));
				put32(de + 8, pos);
				put32(de + 12, (unsigned long) ntlen);
				pos += (ntlen + 3) & ~3UL;
				name_done = true;
			}
			if (e == NULL)
				break;
			src = d + BE32(e + 8);
			len = BE32(e + 12);
			de = dir + 16 * m++;
			memcpy(de, e, 4);
			memcpy(o + pos, src, len);
			if (memcmp(e, "head", 4) == 0 && len >= 12) {
				head_at = pos;
				put32(o + pos + 8, 0); /* checkSumAdjustment */
			}
			put32(de + 4, sfnt_sum(o + pos, len));
			put32(de + 8, pos);
			put32(de + 12, len);
			pos += (len + 3) & ~3UL;
		}
	}
	free(nt);
	put16(o + 4, m);
	{
		unsigned es = 0, sr = 1;

		while (sr * 2 <= m) {
			sr *= 2;
			es++;
		}
		put16(o + 6, sr * 16);
		put16(o + 8, es);
		put16(o + 10, m * 16 - sr * 16);
	}
	if (head_at != 0)
		put32(o + head_at + 8,
			(0xB1B0AFBAUL - sfnt_sum(o, pos)) & 0xffffffffUL);
	*out_size = pos;
	return o;
}

static nserror win32_load_font(const char *family, const char *face,
		const unsigned char *data, size_t size)
{
	char unique[LF_FACESIZE];
	struct webfont *w;
	HMODULE gdi;
	add_font_mem_fn add_mem = NULL;
	int i;
	bool loaded = false;

	if (!nsoption_bool(web_fonts))
		return NSERROR_NOT_IMPLEMENTED;
	if (webfont_count >= WEBFONT_MAX || strlen(family) >= sizeof(w->css) ||
			strlen(face) >= sizeof(w->face))
		return NSERROR_INVALID;
	w = &webfonts[webfont_count];
	w->file[0] = '\0';

	gdi = GetModuleHandleA("gdi32.dll");
	if (gdi != NULL)
		add_mem = (add_font_mem_fn) GetProcAddress(gdi,
				"AddFontMemResourceEx");
	/* NETSURF_WEBFONT_FILE=1 takes the temporary file path (95 to NT 4)
	 * on later Windows too, for testing */
	if (getenv("NETSURF_WEBFONT_FILE") != NULL)
		add_mem = NULL;
	if (add_mem != NULL) {
		DWORD n = 0;

		loaded = add_mem((PVOID) data, (DWORD) size, NULL, &n) != NULL &&
				n > 0;
	}
	if (!loaded) {
		char dir[MAX_PATH];
		HANDLE fh;
		DWORD written = 0;
		unsigned char *renamed;
		size_t rsize = 0;

		/* a family name of our own (see webfont_rename) */
		sprintf(unique, "NSWF%lx_%d",
				(unsigned long) GetCurrentProcessId() & 0xffffUL,
				webfont_count);
		renamed = webfont_rename(data, size, unique, &rsize);
		if (renamed == NULL) {
			/* not TrueType outlines: on 9x a broken or
			 * clashing name could spoil installed fonts */
			NSLOG(netsurf, INFO, ("web font %s not loaded: not a "
					"TrueType sfnt", family));
			return NSERROR_INVALID;
		}
		if (GetTempPathA(sizeof(dir), dir) == 0 ||
				GetTempFileNameA(dir, "nsf", 0, w->file) == 0) {
			free(renamed);
			return NSERROR_INVALID;
		}
		fh = CreateFileA(w->file, GENERIC_WRITE, 0, NULL,
				CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
		if (fh == INVALID_HANDLE_VALUE) {
			free(renamed);
			return NSERROR_INVALID;
		}
		WriteFile(fh, renamed, (DWORD) rsize, &written, NULL);
		CloseHandle(fh);
		free(renamed);
		if (written != rsize || AddFontResourceA(w->file) == 0) {
			NSLOG(netsurf, INFO, ("web font %s: AddFontResource "
					"failed (%s, %lu bytes)", family, w->file,
					(unsigned long) rsize));
			DeleteFileA(w->file);
			return NSERROR_INVALID;
		}
		NSLOG(netsurf, INFO, ("web font %s loaded from %s as %s",
				family, w->file, unique));
		face = unique;
		loaded = true;
	}

	strcpy(w->css, family);
	strcpy(w->face, face);
	/* a family loaded again (another weight) maps the same way */
	for (i = 0; i < webfont_count; i++) {
		if (stricmp(webfonts[i].css, family) == 0 &&
				webfonts[i].file[0] == '\0' &&
				w->file[0] == '\0') {
			strcpy(webfonts[i].face, face);
			win32_font_cache_flush();
			return NSERROR_OK;
		}
	}
	webfont_count++;
	win32_font_cache_flush();
	return NSERROR_OK;
}

/* Remove the temporary font files */
static void webfont_finalise(void)
{
	int i;

	for (i = 0; i < webfont_count; i++) {
		if (webfonts[i].file[0] != '\0') {
			RemoveFontResourceA(webfonts[i].file);
			DeleteFileA(webfonts[i].file);
		}
	}
	webfont_count = 0;
}

/* exported interface documented in windows/font.h */
nserror
utf8_to_font_encoding(const struct font_desc* font,
		      const char *string,
		      size_t len,
		      char **result)
{
	return utf8_to_enc(string, font->encoding, len, result);
}


/**
 * Convert a string to UCS2 from UTF8
 *
 * \param[in] string source string
 * \param[in] len source string length
 * \param[out] result The UCS2 string
 */
static nserror
utf8_to_local_encoding(const char *string, size_t len, char **result)
{
	/* NetSurf port: the system code page, not UCS-2: the core treats the
	   result as a C string, and writes it to files with fputs */
	char *copy;

	if (len == 0) {
		len = strlen(string);
	}
	copy = malloc(len + 1);
	if (copy == NULL) {
		return NSERROR_NOMEM;
	}
	memcpy(copy, string, len);
	copy[len] = '\0';
	*result = nsws_utf8_to_local(copy);
	free(copy);

	return (*result != NULL) ? NSERROR_OK : NSERROR_NOMEM;
}


/**
 * Convert a string to UTF8 from local encoding
 *
 * \param[in] string source string
 * \param[in] len source string length
 * \param[out] result The UTF8 string
 */
static nserror
utf8_from_local_encoding(const char *string, size_t len, char **result)
{
	assert(string && result);

	if (len == 0) {
		len = strlen(string);
	}

	*result = strndup(string, len);
	if (!(*result)) {
		return NSERROR_NOMEM;
	}

	return NSERROR_OK;
}


/*
 * legacy-Windows port: installed fonts named in font-family.  Only the
 * generic families (and web fonts) were used, so "Verdana, Georgia, ..."
 * all came out in the configured sans font.  The installed families are
 * listed once (EnumFontFamilies, on every Win32); each family name the
 * cascade hands us is an interned string, so its answer is cached by
 * pointer and the hot path (a font key per measured string) stays cheap.
 */
#define INST_MAX 1024
#define INST_CACHE 512	/* power of 2 */

static char (*inst_faces)[LF_FACESIZE] = NULL;
static int inst_count = -1;
static struct {
	lwc_string *name;
	int face;	/* index in inst_faces, or -1 */
} inst_cache[INST_CACHE];

static int CALLBACK inst_enum(CONST LOGFONTA *lf, CONST TEXTMETRICA *tm,
		DWORD type, LPARAM lp)
{
	(void) tm; (void) type; (void) lp;
	if (inst_count >= INST_MAX)
		return 0;
	/* '@' faces are the vertical forms of CJK fonts */
	if (lf->lfFaceName[0] == '@' || lf->lfFaceName[0] == '\0')
		return 1;
	memcpy(inst_faces[inst_count], lf->lfFaceName, LF_FACESIZE);
	inst_faces[inst_count][LF_FACESIZE - 1] = '\0';
	inst_count++;
	return 1;
}

static int installed_face(lwc_string *name)
{
	unsigned int h = (unsigned int) lwc_string_hash_value(name);
	unsigned int i, n;
	int k, face = -1;

	if (inst_count < 0) {
		HDC hdc = GetDC(NULL);

		inst_count = 0;
		inst_faces = malloc(INST_MAX * sizeof(*inst_faces));
		if (inst_faces != NULL && hdc != NULL)
			EnumFontFamiliesA(hdc, NULL,
					(FONTENUMPROCA) inst_enum, 0);
		if (hdc != NULL)
			ReleaseDC(NULL, hdc);
	}
	for (n = 0; n < 8; n++) {
		i = (h + n) & (INST_CACHE - 1);
		if (inst_cache[i].name == name)
			return inst_cache[i].face;
		if (inst_cache[i].name == NULL)
			break;
	}
	for (k = 0; k < inst_count; k++) {
		if (stricmp(inst_faces[k], lwc_string_data(name)) == 0) {
			face = k;
			break;
		}
	}
	if (n < 8) {
		i = (h + n) & (INST_CACHE - 1);
		/* the name stays valid as long as the cache holds a ref */
		inst_cache[i].name = lwc_string_ref(name);
		inst_cache[i].face = face;
	}
	return face;
}

/**
 * The first family in font-family that is a web font or an installed
 * font: a font key family (100 + web font, 1000 + installed face), or -1
 * for none (the generic family is used).
 */
static int font_pick(const plot_font_style_t *style)
{
	lwc_string * const *f;
	int i;

	if (style->families == NULL)
		return -1;
	for (f = style->families; *f != NULL; f++) {
		for (i = 0; i < webfont_count; i++) {
			if (stricmp(lwc_string_data(*f), webfonts[i].css) == 0)
				return 100 + i;
		}
		i = installed_face(*f);
		if (i >= 0)
			return 1000 + i;
	}
	return -1;
}

/* NetSurf port: the generic families had no face unless set in Options,
 * so GDI chose one from family and pitch alone, and on 9x that could be
 * a web font in the system-wide table (html5test's icon font drew <code>
 * as nothing).  The usual Windows faces are named instead; one that is
 * missing still falls back by family and pitch. */
static char *font_default(const char *opt, const char *fallback)
{
	return strdup((opt != NULL && opt[0] != '\0') ? opt : fallback);
}

/* exported interface documented in windows/font.h */
HFONT get_font(const plot_font_style_t *style)
{
	char *face = NULL;
	DWORD family;
	int nHeight;
	HDC hdc;
	HFONT font;
	int pick = font_pick(style);
	int web = (pick >= 100 && pick < 1000) ? pick - 100 : -1;
	int weight = style->weight;
	static int win9x = -1;

	/* NetSurf port: Windows 95/98/ME draw nothing for a TrueType font
	 * asked for in a weight other than 400 or 700 (it is measured, but
	 * ExtTextOut draws no glyphs), so html5test.com's weight 200 text
	 * vanished.  Round as browsers do for a missing weight. */
	if (win9x < 0)
		win9x = (GetVersion() & 0x80000000UL) != 0;
	if (win9x)
		weight = (weight >= 600) ? 700 : 400;

	switch(style->family) {
	case PLOT_FONT_FAMILY_SERIF:
		face = font_default(nsoption_charp(font_serif),
				"Times New Roman");
		family = FF_ROMAN | VARIABLE_PITCH;
		break;

	case PLOT_FONT_FAMILY_MONOSPACE:
		face = font_default(nsoption_charp(font_mono), "Courier New");
		family = FF_MODERN | FIXED_PITCH;
		break;

	case PLOT_FONT_FAMILY_CURSIVE:
		face = font_default(nsoption_charp(font_cursive),
				"Comic Sans MS");
		family = FF_SCRIPT | DEFAULT_PITCH;
		break;

	case PLOT_FONT_FAMILY_FANTASY:
		face = font_default(nsoption_charp(font_fantasy), "Impact");
		family = FF_DECORATIVE | DEFAULT_PITCH;
		break;

	case PLOT_FONT_FAMILY_SANS_SERIF:
	default:
		face = font_default(nsoption_charp(font_sans), "Arial");
		family = FF_SWISS | VARIABLE_PITCH;
		break;
	}

	if (web >= 0) {
		free(face);
		face = strdup(webfonts[web].face);
	} else if (pick >= 1000) {
		free(face);
		face = strdup(inst_faces[pick - 1000]);
	}

	nHeight = -10;

	/* the screen, as font_hwnd may be a window that has since closed, and
	 * GetDC fails on that and the font comes out with no height */
	hdc = GetDC(NULL);
	nHeight = -MulDiv(style->size, GetDeviceCaps(hdc, LOGPIXELSY), 72 * PLOT_STYLE_SCALE);
	ReleaseDC(NULL, hdc);

	font = CreateFont(nHeight, /* height */
			  0, /* width */
			  0, /* escapement*/
			  0, /* orientation */
			  weight,
			  (style->flags & FONTF_ITALIC) ? TRUE : FALSE,
			  FALSE, /* underline */
			  FALSE, /* strike */
			  DEFAULT_CHARSET, /* for locale */
			  OUT_DEFAULT_PRECIS, /* general 'best match' */
			  CLIP_DEFAULT_PRECIS,
			  (nsoption_int(text_smoothing) == 1) ? 4 :
				/* ANTIALIASED_QUALITY: not in every SDK */
			  (nsoption_int(text_smoothing) == 2) ?
				NONANTIALIASED_QUALITY : DEFAULT_QUALITY,
			  family,
			  face); /* name of font face */

	if (face != NULL) {
		free(face);
	}

	if (font == NULL) {
		if (style->family == PLOT_FONT_FAMILY_MONOSPACE) {
			font = (HFONT) GetStockObject(ANSI_FIXED_FONT);
		} else {
			font = (HFONT) GetStockObject(ANSI_VAR_FONT);
		}
	}

	if (font == NULL) {
		font = (HFONT) GetStockObject(SYSTEM_FONT);
	}

	return font;
}

/* size of temporary wide character string for computing string width */
#define WSTRLEN 4096

/*
 * NetSurf port: layout measures text one word at a time, and each measurement
 * created and deleted a font.  A box rebuild repeats nearly all of them, so on
 * a 486 this was most of a rebuild.  There are two caches:
 *
 * Fonts: the last few HFONTs stay alive.  Win9x's GDI heap is small and shared
 * between programs, so this is a handful and win32_font_cache_finalise() has
 * to release them.
 *
 * Widths: a hash table of (font, exact text) to width, for win32_font_width()
 * alone.  Text is compared in full, so a hash collision can't give the wrong
 * width.  It has a byte budget and is emptied when that runs out.
 *
 * The key is everything get_font() uses from the style, and the font names
 * from the options are covered by win32_font_cache_flush().  Everything else in
 * a style (colours, and families, which get_font() ignores) can't affect a
 * width.
 *
 * Build with NS_FONT_CACHE_CHECK to measure every string the old way as well
 * and log any difference.
 */
#define FONT_SLOTS 8
#define WIDTH_BUCKETS 2048u /* power of 2 */
#define WIDTH_MAX_TEXT 256  /* longer text is measured every time */
#define WIDTH_BUDGET (256 * 1024L)

struct font_key {
	int family;
	int size;
	int weight;
	int italic;
};

struct font_slot {
	HFONT font;
	struct font_key key;
};

struct width_entry {
	struct width_entry *next;
	struct font_key key;
	unsigned int hash;
	size_t len;
	int width;
	char text[1]; /* len bytes */
};

static struct font_slot font_slots[FONT_SLOTS];
static unsigned int font_slot_last;
static unsigned int font_slot_next;
static struct width_entry *width_buckets[WIDTH_BUCKETS];
static float measure_scale = 1.0f;
static const struct gui_layout_table *measure_table;
static long width_bytes;
static unsigned long font_cache_hits, font_cache_misses;

static void font_key_make(const plot_font_style_t *style, struct font_key *key)
{
	int pick = font_pick(style);

	/* a web font or an installed font is a family of its own */
	key->family = (pick >= 0) ? pick : style->family;
	key->size = style->size;
	key->weight = style->weight;
	key->italic = (style->flags & FONTF_ITALIC) ? 1 : 0;
}

static bool font_key_equal(const struct font_key *a, const struct font_key *b)
{
	return a->size == b->size && a->family == b->family &&
		a->weight == b->weight && a->italic == b->italic;
}

/**
 * Get a font for measuring.  It stays owned by the cache, and must be
 * deselected before the next call.
 */
static HFONT font_cache_get(const plot_font_style_t *style)
{
	struct font_key key;
	unsigned int i;

	font_key_make(style, &key);

	if (font_slots[font_slot_last].font != NULL &&
	    font_key_equal(&font_slots[font_slot_last].key, &key)) {
		return font_slots[font_slot_last].font;
	}

	for (i = 0; i < FONT_SLOTS; i++) {
		if (font_slots[i].font != NULL &&
		    font_key_equal(&font_slots[i].key, &key)) {
			font_slot_last = i;
			return font_slots[i].font;
		}
	}

	i = font_slot_next;
	font_slot_next = (i + 1) % FONT_SLOTS;
	if (font_slots[i].font != NULL) {
		DeleteObject(font_slots[i].font);
	}
	font_slots[i].font = get_font(style);
	font_slots[i].key = key;
	font_slot_last = i;

	return font_slots[i].font;
}

static void width_cache_empty(void)
{
	unsigned int i;

	for (i = 0; i < WIDTH_BUCKETS; i++) {
		struct width_entry *e = width_buckets[i];

		while (e != NULL) {
			struct width_entry *next = e->next;

			free(e);
			e = next;
		}
		width_buckets[i] = NULL;
	}
	width_bytes = 0;
}

static unsigned int
width_hash(const struct font_key *key, const char *text, size_t len)
{
	unsigned int h = key->size + key->weight * 7 + key->family * 31 +
		key->italic * 127;
	size_t i;

	for (i = 0; i < len; i++) {
		h = ((h << 5) + h) ^ (unsigned char)text[i];
	}
	return h;
}

static struct width_entry *
width_cache_find(const struct font_key *key, unsigned int hash,
		 const char *text, size_t len)
{
	struct width_entry *e = width_buckets[hash & (WIDTH_BUCKETS - 1)];

	for (; e != NULL; e = e->next) {
		if (e->hash == hash && e->len == len &&
		    font_key_equal(&e->key, key) &&
		    memcmp(e->text, text, len) == 0) {
			return e;
		}
	}
	return NULL;
}

static void
width_cache_add(const struct font_key *key, unsigned int hash,
		const char *text, size_t len, int width)
{
	size_t size = sizeof(struct width_entry) + len;
	unsigned int b = hash & (WIDTH_BUCKETS - 1);
	struct width_entry *e;

	if (width_bytes + (long)size > WIDTH_BUDGET) {
		width_cache_empty();
	}
	e = malloc(size);
	if (e == NULL) {
		return;
	}
	e->key = *key;
	e->hash = hash;
	e->len = len;
	e->width = width;
	memcpy(e->text, text, len);
	e->next = width_buckets[b];
	width_buckets[b] = e;
	width_bytes += (long)size;
}

/* Vertical metrics, the last few fonts' kept (layout asks for every box) */
#define METRICS_CACHE 16
static struct {
	struct font_key key;
	bool used;
	int ascent, descent, xheight;
} metrics_cache[METRICS_CACHE];
static int metrics_next = 0;

/* exported interface documented in windows/font.h */
void win32_font_cache_flush(void)
{
	unsigned int i;

	for (i = 0; i < FONT_SLOTS; i++) {
		if (font_slots[i].font != NULL) {
			DeleteObject(font_slots[i].font);
			font_slots[i].font = NULL;
		}
	}
	width_cache_empty();
	/* web fonts change what a family name gives */
	for (i = 0; i < METRICS_CACHE; i++)
		metrics_cache[i].used = false;
}

/* exported interface documented in windows/font.h */
void win32_font_set_measure_scale(float scale)
{
	if (scale != measure_scale) {
		measure_scale = scale;
		win32_font_cache_flush();
	}
}

/* exported interface documented in windows/font.h */
void win32_font_set_measure_table(const struct gui_layout_table *table)
{
	if (table != measure_table) {
		measure_table = table;
		win32_font_cache_flush();
	}
}

/**
 * Turn a width measured at the print scale into layout units.
 *
 * Rounded up: words a fraction apart are fine, overlapping ones are not.
 */
static int measure_unscale(int width)
{
	return (measure_scale == 1.0f) ? width :
		(int)ceil((double)width / measure_scale);
}

/* exported interface documented in windows/font.h */
void win32_font_cache_finalise(void)
{
	NSLOG(netsurf, INFO, ("font width cache: %lu hits, %lu misses, %ld bytes",
			      font_cache_hits, font_cache_misses, width_bytes));
	win32_font_cache_flush();
	webfont_finalise();
}


#ifdef NS_FONT_CACHE_CHECK
static unsigned long font_check_count, font_check_bad;

/** Measures as win32_font_width() did before the caches, and compares. */
static void
font_cache_check(const plot_font_style_t *style, const char *utf8str,
		 size_t utf8len, int width)
{
	static WCHAR wstr[WSTRLEN];
	HDC hdc = GetDC(NULL);
	HFONT font = get_font(style);
	HFONT fontbak = SelectObject(hdc, font);
	int wclen = nsws_utf8_to_wide(utf8str, utf8len, wstr, WSTRLEN);
	SIZE sizl;

	sizl.cx = -1;
	if (wclen != 0) {
		GetTextExtentPoint32W(hdc, wstr, wclen, &sizl);
	}
	font = SelectObject(hdc, fontbak);
	DeleteObject(font);
	ReleaseDC(NULL, hdc);

	font_check_count++;
	if (sizl.cx != width) {
		font_check_bad++;
		NSLOG(netsurf, ERROR, ("FONTCHECK %.*s: %d, should be %d",
				       (int)utf8len, utf8str, width,
				       (int)sizl.cx));
	}
	if ((font_check_count % 1024) == 0) {
		NSLOG(netsurf, ERROR, ("FONTCHECK %lu checked, %lu bad",
				       font_check_count, font_check_bad));
	}
}
#endif


/**
 * legacy-Windows port: the extra width CSS letter-spacing and word-spacing
 * (plot_style.h) give the first len bytes of a string: letter-spacing
 * after every character, word-spacing after every space.
 */
static int font_spacing(const plot_font_style_t *style, const char *s,
		size_t len)
{
	int ls = FONTF_LETTER_SPACING(style->flags);
	int ws = FONTF_WORD_SPACING(style->flags);
	int extra = 0;
	size_t i;

	if (ls == 0 && ws == 0)
		return 0;
	for (i = 0; i < len; i++) {
		unsigned char c = (unsigned char) s[i];
		if ((c & 0xc0) != 0x80)
			extra += ls;
		if (c == ' ')
			extra += ws;
	}
	return extra;
}

/**
 * Measure the width of a string.
 *
 * \param[in] style plot style for this text
 * \param[in] utf8str string encoded in UTF-8 to measure
 * \param[in] utf8len length of string, in bytes
 * \param[out] width updated to width of string[0..length)
 * \return NSERROR_OK on success otherwise appropriate error code
 */
static nserror
win32_font_width(const plot_font_style_t *style,
		 const char *utf8str,
		 size_t utf8len,
		 int *width)
{
	nserror ret = NSERROR_OK;
	HDC hdc;
	HFONT font;
	HFONT fontbak;
	SIZE sizl; /* size in logical units */
	BOOL wres;
	int wclen; /* wide char length */
	static WCHAR wstr[WSTRLEN]; /* temporary wide char string */
	struct font_key key;
	struct width_entry *e;
	unsigned int hash = 0;
	plot_font_style_t scaled;

	/* font-size 0: no width (GDI would use its default size) */
	if (utf8len == 0 || style->size <= 0) {
		*width = 0;
		return ret;
	}

	if (measure_table != NULL) {
		return measure_table->width(style, utf8str, utf8len, width);
	}

	if (measure_scale != 1.0f) {
		scaled = *style;
		scaled.size = (plot_style_fixed)(style->size * measure_scale);
		style = &scaled;
	}

	if (utf8len <= WIDTH_MAX_TEXT) {
		font_key_make(style, &key);
		hash = width_hash(&key, utf8str, utf8len);
		e = width_cache_find(&key, hash, utf8str, utf8len);
		if (e != NULL) {
			font_cache_hits++;
			*width = e->width;
#ifdef NS_FONT_CACHE_CHECK
			font_cache_check(style, utf8str, utf8len, *width);
#endif
			*width += font_spacing(style, utf8str, utf8len);
			return ret;
		}
		font_cache_misses++;
	}

	hdc = GetDC(NULL);
	font = font_cache_get(style);
	fontbak = SelectObject(hdc, font);

	wclen = nsws_utf8_to_wide(utf8str, utf8len, wstr, WSTRLEN);
	if (wclen != 0) {
		wres = GetTextExtentPoint32W(hdc, wstr, wclen, &sizl);
		if (wres == FALSE) {
			ret = NSERROR_INVALID;
		} else {
			*width = measure_unscale(sizl.cx);
		}
	} else {
		ret = NSERROR_NOSPACE;
	}

	SelectObject(hdc, fontbak);
	ReleaseDC(NULL, hdc);

	if (ret == NSERROR_OK) {
		if (utf8len <= WIDTH_MAX_TEXT) {
			width_cache_add(&key, hash, utf8str, utf8len, *width);
		}
#ifdef NS_FONT_CACHE_CHECK
		font_cache_check(style, utf8str, utf8len, *width);
#endif
		/* the cache holds widths without spacing */
		*width += font_spacing(style, utf8str, utf8len);
	}

	return ret;
}


/**
 * Find the position in a string where an x coordinate falls.
 *
 * \param  style css_style for this text, with style->font_size.size ==
 *			CSS_FONT_SIZE_LENGTH
 * \param  utf8str string to measure encoded in UTF-8
 * \param  utf8len length of string
 * \param  x coordinate to search for
 * \param  char_offset updated to offset in string of actual_x, [0..length]
 * \param  actual_x updated to x coordinate of character closest to x
 * \return NSERROR_OK on success otherwise appropriate error code
 */
static nserror
win32_font_position(const plot_font_style_t *style,
		    const char *utf8str,
		    size_t utf8len,
		    int x,
		    size_t *char_offset,
		    int *actual_x)
{
	HDC hdc;
	HFONT font;
	HFONT fontbak;
	SIZE s;
	int offset;
	nserror ret = NSERROR_OK;
	plot_font_style_t scaled;

	/* deal with zero length input or invalid search co-ordiate */
	if ((utf8len == 0) || (x < 1)) {
		*char_offset = 0;
		*actual_x = 0;
		return ret;
	}

	/* font-size 0: everything fits in no width */
	if (style->size <= 0) {
		*char_offset = utf8len;
		*actual_x = 0;
		return ret;
	}

	if (measure_table != NULL) {
		return measure_table->position(style, utf8str, utf8len, x,
					       char_offset, actual_x);
	}

	if (measure_scale != 1.0f) {
		scaled = *style;
		scaled.size = (plot_style_fixed)(style->size * measure_scale);
		style = &scaled;
		x = (int)(x * measure_scale);
	}

	hdc = GetDC(NULL);
	font = font_cache_get(style);
	fontbak = SelectObject(hdc, font);

	/* legacy-Windows port: with letter- or word-spacing, add it to
	 * the partial extents and take the last that fits */
	if ((FONTF_LETTER_SPACING(style->flags) != 0 ||
			FONTF_WORD_SPACING(style->flags) != 0) &&
			utf8len < 4096) {
		int *dx = malloc(utf8len * sizeof(int));
		int fit = 0, i;

		if (dx != NULL && GetTextExtentExPointA(hdc, utf8str,
				utf8len, 0, NULL, dx, &s) != 0) {
			int scaled_x = x;
			for (i = 0; i < (int) utf8len; i++) {
				int w = measure_unscale(dx[i]) +
						font_spacing(style, utf8str,
						i + 1);
				if (w > (measure_scale != 1.0f ?
						(int) (scaled_x /
						measure_scale) : scaled_x))
					break;
				fit = i + 1;
			}
			*char_offset = (size_t) fit;
			*actual_x = fit == 0 ? 0 : measure_unscale(
					dx[fit - 1]) + font_spacing(style,
					utf8str, fit);
		} else {
			ret = NSERROR_UNKNOWN;
		}
		free(dx);
		SelectObject(hdc, fontbak);
		ReleaseDC(NULL, hdc);
		return ret;
	}

	if ((GetTextExtentExPointA(hdc, utf8str, utf8len, x, &offset, NULL, &s) != 0) &&
	    (GetTextExtentPoint32A(hdc, utf8str, offset, &s) != 0)) {
		*char_offset = (size_t)offset;
		*actual_x = measure_unscale(s.cx);
	} else {
		ret = NSERROR_UNKNOWN;
	}

	SelectObject(hdc, fontbak);
	ReleaseDC(NULL, hdc);

	return ret;
}


/**
 * Find where to split a string to make it fit a width.
 *
 * \param  style	css_style for this text, with style->font_size.size ==
 *			CSS_FONT_SIZE_LENGTH
 * \param  string	UTF-8 string to measure
 * \param  length	length of string
 * \param  x		width available
 * \param[out] offset updated to offset in string of actual_x, [0..length]
 * \param  actual_x	updated to x coordinate of character closest to x
 * \return NSERROR_OK on success otherwise appropriate error code
 *
 * On exit, [char_offset == 0 ||
 *	   string[char_offset] == ' ' ||
 *	   char_offset == length]
 */
static nserror
win32_font_split(const plot_font_style_t *style,
		 const char *string,
		 size_t length,
		 int x,
		 size_t *offset,
		 int *actual_x)
{
	nserror res;
	int c_off;

	/* get the offset into the string on the proposed position */
	res = win32_font_position(style, string, length, x, offset, actual_x);
	if (res != NSERROR_OK) {
		return res;
	}

	/* return the whole string fits in the proposed length */
	if (*offset == length) {
		return NSERROR_OK;
	}

	c_off = *offset;

	/* walk backwards through string looking for space to break on */
	while ((string[*offset] != ' ') &&
	       (*offset > 0)) {
		(*offset)--;
	}

	/* walk forwards through string looking for space if back failed */
	if (*offset == 0) {
		*offset = c_off;
		while ((*offset < length) &&
		       (string[*offset] != ' ')) {
			(*offset)++;
		}
	}

	/* find the actual string width of the break */
	res = win32_font_width(style, string, *offset, actual_x);

	NSLOG(netsurf, DEEPDEBUG,
	      ("ret %d Split %u chars at %ipx: Split at char %i (%ipx) - %.*s",
	      res, length, x, *offset, *actual_x, *offset, string));

	return res;
}


static nserror win32_font_metrics(const plot_font_style_t *style,
		int *ascent, int *descent, int *xheight)
{
	HDC hdc;
	HFONT font, fontbak;
	TEXTMETRIC tm;
	GLYPHMETRICS gm;
	MAT2 mat;
	struct font_key key;
	int i;

	if (measure_table != NULL)
		return NSERROR_NOT_IMPLEMENTED;
	if (style->size <= 0) {
		*ascent = *descent = *xheight = 0;
		return NSERROR_OK;
	}

	font_key_make(style, &key);
	for (i = 0; i < METRICS_CACHE; i++) {
		if (metrics_cache[i].used &&
				memcmp(&metrics_cache[i].key, &key,
				sizeof(key)) == 0) {
			*ascent = metrics_cache[i].ascent;
			*descent = metrics_cache[i].descent;
			*xheight = metrics_cache[i].xheight;
			return NSERROR_OK;
		}
	}

	font = font_cache_get(style);
	if (font == NULL)
		return NSERROR_INVALID;
	hdc = GetDC(NULL);
	fontbak = SelectObject(hdc, font);
	if (!GetTextMetrics(hdc, &tm)) {
		SelectObject(hdc, fontbak);
		ReleaseDC(NULL, hdc);
		return NSERROR_INVALID;
	}
	*ascent = tm.tmAscent;
	*descent = tm.tmDescent;

	/* x-height: the top of a lower case x (TrueType); else half the
	 * ascent */
	memset(&mat, 0, sizeof(mat));
	mat.eM11.value = 1;
	mat.eM22.value = 1;
	if (GetGlyphOutlineA(hdc, 'x', GGO_METRICS, &gm, 0, NULL, &mat) !=
			GDI_ERROR && gm.gmptGlyphOrigin.y > 0 &&
			gm.gmptGlyphOrigin.y <= tm.tmAscent)
		*xheight = gm.gmptGlyphOrigin.y;
	else
		*xheight = tm.tmAscent / 2;

	SelectObject(hdc, fontbak);
	ReleaseDC(NULL, hdc);

	metrics_cache[metrics_next].key = key;
	metrics_cache[metrics_next].used = true;
	metrics_cache[metrics_next].ascent = *ascent;
	metrics_cache[metrics_next].descent = *descent;
	metrics_cache[metrics_next].xheight = *xheight;
	metrics_next = (metrics_next + 1) % METRICS_CACHE;
	return NSERROR_OK;
}

/** win32 font operations table */
static struct gui_layout_table layout_table = {
	/* .width = */ win32_font_width,
	/* .position = */ win32_font_position,
	/* .split = */ win32_font_split,
	/* .load_font = */ win32_load_font,
	/* .metrics = */ win32_font_metrics,
};

struct gui_layout_table *win32_layout_table = &layout_table;

/** win32 utf8 encoding operations table */
static struct gui_utf8_table utf8_table = {
	/* .utf8_to_local = */ utf8_to_local_encoding,
	/* .local_to_utf8 = */ utf8_from_local_encoding,
};

struct gui_utf8_table *win32_utf8_table = &utf8_table;


/* legacy-Windows port: text for <canvas> (html/canvas2d.c), as a coverage
 * mask.  GDI draws it white on black into a DIB section, the cell's top at
 * the top; the grey level is the coverage (anti-aliased where the system
 * smooths fonts, the colour fringes of ClearType averaged out). */
bool win32_canvas_text(const plot_font_style_t *fs, const char *utf8,
		size_t len, uint8_t **mask, int *w, int *h, int *ascent,
		int *descent)
{
	HDC dc;
	HFONT font, oldfont;
	HBITMAP bm, oldbm;
	TEXTMETRIC tm;
	SIZE sz;
	BITMAPINFO bi;
	void *bits = NULL;
	WCHAR *ws;
	int wl = 0, x, y, bw, bh;
	uint8_t *m;
	const uint8_t *p;
	bool ok = false;

	ws = nsws_utf8_to_wide_dup(utf8, (int) len, &wl);
	if (ws == NULL)
		return false;
	dc = CreateCompatibleDC(NULL);
	if (dc == NULL) {
		free(ws);
		return false;
	}
	font = get_font(fs);
	if (font == NULL) {
		DeleteDC(dc);
		free(ws);
		return false;
	}
	oldfont = (HFONT) SelectObject(dc, font);
	GetTextMetrics(dc, &tm);
	if (!GetTextExtentPoint32W(dc, ws, wl, &sz))
		sz.cx = 0;
	bw = sz.cx + tm.tmOverhang + tm.tmAveCharWidth / 2 + 2;
	bh = tm.tmHeight;
	if (bw < 1) bw = 1;
	if (bh < 1) bh = 1;
	if (bw > 8192) bw = 8192;
	if (bh > 8192) bh = 8192;
	memset(&bi, 0, sizeof bi);
	bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bi.bmiHeader.biWidth = bw;
	bi.bmiHeader.biHeight = -bh;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (bm != NULL && bits != NULL) {
		oldbm = (HBITMAP) SelectObject(dc, bm);
		memset(bits, 0, (size_t) bw * bh * 4);
		SetTextColor(dc, RGB(255, 255, 255));
		SetBkMode(dc, TRANSPARENT);
		SetTextAlign(dc, TA_TOP | TA_LEFT);
		TextOutW(dc, 0, 0, ws, wl);
		GdiFlush();
		m = malloc((size_t) bw * bh);
		if (m != NULL) {
			for (y = 0; y < bh; y++) {
				p = (const uint8_t *) bits + (size_t) y * bw * 4;
				for (x = 0; x < bw; x++, p += 4)
					m[(size_t) y * bw + x] = (uint8_t)
						((p[0] + p[1] + p[2]) / 3);
			}
			*mask = m;
			*w = bw;
			*h = bh;
			*ascent = tm.tmAscent;
			*descent = tm.tmDescent;
			ok = true;
		}
		SelectObject(dc, oldbm);
	}
	if (bm != NULL)
		DeleteObject(bm);
	SelectObject(dc, oldfont);
	DeleteObject(font);
	DeleteDC(dc);
	free(ws);
	return ok;
}
