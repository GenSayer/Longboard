/*
 * config.h for libmpeg2 0.5.1 (NetSurf legacy-Windows port), in place of
 * the one configure writes.  Only nsmpeg2.dll uses it.
 *
 * Plain C on every CPU: no ARCH_* and no ACCEL_DETECT, so cpu_accel.c
 * asks for no acceleration and idct.c / motion_comp.c use their C code
 * (the MMX, AltiVec, VIS, Alpha and ARM files are not compiled).  The
 * output is then the same bit for bit on every build.
 */

#ifndef NS_LIBMPEG2_CONFIG_H
#define NS_LIBMPEG2_CONFIG_H

/* ns_c89.h (force-included) knows each compiler's spelling */
#ifndef __cplusplus
#undef inline
#define inline NS_INLINE
#endif

#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define STDC_HEADERS 1

#define PACKAGE "libmpeg2"
#define VERSION "0.5.1"

#endif
