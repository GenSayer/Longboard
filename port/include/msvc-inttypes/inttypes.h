/*
 * inttypes.h for MSVC 4.x - 2012, which ship none.  Its own directory,
 * because MSVC 2010 and 2012 have stdint.h but still no inttypes.h;
 * config.mak adds it for _MSC_VER < 1800.
 *
 * The 64-bit conversions use MSVC's I64 modifier.  ns_snprintf accepts
 * it; whether a given compiler's own printf/fprintf does is something to
 * check per CRT before relying on it outside ns_snprintf.
 */

#ifndef NS_MSVC_INTTYPES_H
#define NS_MSVC_INTTYPES_H

#if defined(_MSC_VER) && (NS_CRT_VER >= 1800)
#error "port/include/msvc-inttypes is for MSVC before 2013"
#endif

/* ours before 2010 (port/include/msvc), the compiler's after */
#include <stdint.h>

#define PRId8 "d"
#define PRIi8 "i"
#define PRIu8 "u"
#define PRIo8 "o"
#define PRIx8 "x"
#define PRIX8 "X"
#define PRId16 "d"
#define PRIi16 "i"
#define PRIu16 "u"
#define PRIo16 "o"
#define PRIx16 "x"
#define PRIX16 "X"
#define PRId32 "d"
#define PRIi32 "i"
#define PRIu32 "u"
#define PRIo32 "o"
#define PRIx32 "x"
#define PRIX32 "X"
#define PRId64 "I64d"
#define PRIi64 "I64i"
#define PRIu64 "I64u"
#define PRIo64 "I64o"
#define PRIx64 "I64x"
#define PRIX64 "I64X"
#define PRIdMAX PRId64
#define PRIiMAX PRIi64
#define PRIuMAX PRIu64
#define PRIxMAX PRIx64
#define PRIXMAX PRIX64
#ifdef _WIN64
#define PRIdPTR PRId64
#define PRIiPTR PRIi64
#define PRIuPTR PRIu64
#define PRIxPTR PRIx64
#define PRIXPTR PRIX64
#else
#define PRIdPTR "ld"
#define PRIiPTR "li"
#define PRIuPTR "lu"
#define PRIxPTR "lx"
#define PRIXPTR "lX"
#endif

/* No SCN*8: old MSVC scanf has no hh modifier. */
#define SCNd16 "hd"
#define SCNu16 "hu"
#define SCNx16 "hx"
#define SCNd32 "d"
#define SCNu32 "u"
#define SCNx32 "x"
#define SCNd64 "I64d"
#define SCNu64 "I64u"
#define SCNx64 "I64x"

#define strtoimax ns_strtoll
#define strtoumax ns_strtoull

#endif /* NS_MSVC_INTTYPES_H */
