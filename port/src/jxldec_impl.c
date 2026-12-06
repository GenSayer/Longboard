/*
 * jxldec_impl.c - builds the jxldec JPEG XL decoder (jxldec/dist/jxldec.h,
 * the stb-style single header made by jxldec/cmd/build-stb.py) as the
 * port's "jxldec" component.  NetSurf's image/jpegxl.c includes the same
 * header for the declarations only.
 *
 * JXLDEC_HAVE_STDINT (a public define of the component) makes the header use
 * the port's <stdint.h> on MSVC before 2010 instead of its own typedefs.
 *
 * JXLDEC_NO_INTRIN_H: the PINT build (NT 4 on ARM) pairs MSVC 14.x with the
 * NT 4 SDK, which has no <intrin.h>; NS_CRT_VER (ns_c89.h, forced first)
 * says how old the headers are.
 */

#if defined(NS_CRT_VER) && (NS_CRT_VER < 1400)
#define JXLDEC_NO_INTRIN_H
#endif

#define JXLDEC_IMPLEMENTATION
#include "jxldec.h"
