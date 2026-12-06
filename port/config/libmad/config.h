/*
 * config.h for libmad 0.15.1b (NetSurf legacy-Windows port), in place of
 * the one configure writes.  The sizes must agree with the prebuilt mad.h,
 * which says SIZEOF_INT 4: mad_fixed_t is then an int in the library and
 * in its users alike (without this file the library sources fall back to
 * long, which is 64 bits on LP64 hosts such as the gcc reference build).
 *
 * The fixed-point mode (FPM_64BIT) and NDEBUG come from the build flags.
 */

#define HAVE_ASSERT_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1

#define SIZEOF_INT 4
#define SIZEOF_LONG 4
#define SIZEOF_LONG_LONG 8

#define PACKAGE "libmad"
#define VERSION "0.15.1b"

#if defined(_MSC_VER) && !defined(__cplusplus)
#define inline __inline
#endif
