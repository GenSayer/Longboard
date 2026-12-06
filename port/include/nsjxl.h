/*
 * nsjxl.h - the JPEG XL decoder DLL's interface (NetSurf legacy-Windows
 * port)
 *
 * lbjxl.dll holds jxldec (MIT) behind these three functions, shaped like
 * nsavif.h's, so netsurf.exe stays small and runs without the DLL (JPEG
 * XL is then simply not supported).  The DLL allocates and frees
 * everything it uses itself and writes the pixels into the caller's
 * buffer: the exe and the DLL each have their own static C library.
 *
 * netsurf/content/handlers/image/jpegxl.c loads the DLL on first use
 * (port/include/nsdll.h) and looks the functions up by name; the typedefs
 * are for that.  A static build (NS_STATIC_CODECS) links nsjxl.c into the
 * exe and calls the functions directly.  __cdecl, exported undecorated
 * through port/src/nsjxl/nsjxl.def.
 */

#ifndef NSJXL_H
#define NSJXL_H

#include <stddef.h>

/* bump when a function's meaning or signature changes */
#define NSJXL_ABI_VERSION 1

/* results */
#define NSJXL_OK 0
#define NSJXL_ERR_DECODE 1    /* corrupt or unsupported */
#define NSJXL_ERR_NOMEM 2
#define NSJXL_ERR_SIZE 3      /* larger than the caller's limits */
#define NSJXL_ERR_ARGS 4
#define NSJXL_ERR_SIGNATURE 5 /* not JPEG XL at all */

/* nsjxl_decode flags */
#define NSJXL_BGRA 1          /* B, G, R, A byte order instead of R, G, B, A */

/* returns NSJXL_ABI_VERSION */
typedef int (*nsjxl_version_fn)(void);

/*
 * Reads the headers of the JPEG XL in data[0..len) and gives the size of
 * the first frame as rendered (orientation applied), whether it has alpha
 * and whether that alpha is premultiplied.  max_pixels and max_side are
 * the largest image accepted.
 */
typedef int (*nsjxl_info_fn)(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height,
		int *has_alpha, int *premultiplied);

/*
 * Decodes the first frame into out as display-referred sRGB: width x
 * height pixels as nsjxl_info gives them, 4 bytes each, rows rowstride
 * bytes apart.
 */
typedef int (*nsjxl_decode_fn)(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags);

int nsjxl_version(void);
int nsjxl_info(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height,
		int *has_alpha, int *premultiplied);
int nsjxl_decode(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags);

#endif
