/*
 * nsavif.h - the AVIF decoder DLL's interface (NetSurf legacy-Windows port)
 *
 * lbavif.dll holds dav1d and libavif (both BSD-2-Clause) behind these
 * three functions, so netsurf.exe stays small and runs without the DLL
 * (AVIF is then simply not supported).  The DLL allocates and frees
 * everything it uses itself and writes the pixels into the caller's
 * buffer: the exe and the DLL each have their own static C library, so
 * nothing allocated on one side is freed on the other.
 *
 * The exe loads the DLL with LoadLibrary and looks the functions up by
 * name (see netsurf/content/handlers/image/avif.c); the typedefs below are
 * for that.  The functions are __cdecl and exported undecorated through
 * port/src/nsavif/nsavif.def.
 */

#ifndef NSAVIF_H
#define NSAVIF_H

#include <stddef.h>

/* bump when a function's meaning or signature changes */
#define NSAVIF_ABI_VERSION 1

/* results */
#define NSAVIF_OK 0
#define NSAVIF_ERR_DECODE 1    /* not AVIF, corrupt, or unsupported */
#define NSAVIF_ERR_NOMEM 2
#define NSAVIF_ERR_SIZE 3      /* larger than the caller's limits */
#define NSAVIF_ERR_ARGS 4

/* nsavif_decode flags */
#define NSAVIF_BGRA 1          /* B, G, R, A byte order instead of R, G, B, A */

/* returns NSAVIF_ABI_VERSION */
typedef int (*nsavif_version_fn)(void);

/*
 * Reads the headers of the AVIF in data[0..len) and gives the size of the
 * first image as displayed (the irot rotation and imir mirror applied, so
 * a quarter turn swaps width and height) and whether it has alpha.
 * max_pixels and max_side are the largest image accepted.
 */
typedef int (*nsavif_info_fn)(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height, int *has_alpha);

/*
 * Decodes the first image into out: width x height pixels as nsavif_info
 * gives them, 4 bytes each (8 bits per channel, alpha not premultiplied,
 * 255 when the image has none), rows rowstride bytes apart.
 */
typedef int (*nsavif_decode_fn)(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags);

int nsavif_version(void);
int nsavif_info(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height, int *has_alpha);
int nsavif_decode(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags);

#endif
