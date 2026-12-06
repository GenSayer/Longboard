/*
 * nswebp.h - the WebP decoder DLL's interface (NetSurf legacy-Windows
 * port)
 *
 * lbwebp.dll holds libwebp's decoder (BSD-3-Clause) behind these three
 * functions, shaped like nsavif.h's, so netsurf.exe stays small and runs
 * without the DLL (WebP is then simply not supported).  The DLL writes
 * the pixels into the caller's buffer and frees whatever it allocates:
 * the exe and the DLL each have their own static C library.
 *
 * netsurf/content/handlers/image/webp.c loads the DLL on first use
 * (port/include/nsdll.h) and looks the functions up by name; the typedefs
 * are for that.  A static build (NS_STATIC_CODECS) links nswebp.c into
 * the exe and calls the functions directly.  __cdecl, exported
 * undecorated through port/src/nswebp/nswebp.def.
 */

#ifndef NSWEBP_H
#define NSWEBP_H

#include <stddef.h>

/* bump when a function's meaning or signature changes */
#define NSWEBP_ABI_VERSION 1

/* results */
#define NSWEBP_OK 0
#define NSWEBP_ERR_DECODE 1    /* not WebP, corrupt, or unsupported */
#define NSWEBP_ERR_NOMEM 2
#define NSWEBP_ERR_SIZE 3      /* larger than the caller's limits */
#define NSWEBP_ERR_ARGS 4

/* nswebp_decode byte orders (R, G, B, A when neither) */
#define NSWEBP_BGRA 1
#define NSWEBP_ARGB 2

/* returns NSWEBP_ABI_VERSION */
typedef int (*nswebp_version_fn)(void);

/*
 * Reads the headers of the WebP in data[0..len): the size and whether it
 * has alpha.  max_pixels and max_side are the largest image accepted.
 */
typedef int (*nswebp_info_fn)(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height, int *has_alpha);

/*
 * Decodes the image into out: width x height pixels as nswebp_info gives
 * them, 4 bytes each (alpha not premultiplied), rows rowstride bytes
 * apart.
 */
typedef int (*nswebp_decode_fn)(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags);

int nswebp_version(void);
int nswebp_info(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height, int *has_alpha);
int nswebp_decode(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags);

#endif
