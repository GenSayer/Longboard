/*
 * ns_c89.h - portability layer for building NetSurf, its libraries,
 * QuickJS and macTLS with C89 compilers back to MSVC 4.x.
 *
 * Every translation unit sees this first: force-included with /FI (MSVC)
 * or -include (gcc lint), or included explicitly where a compiler has no
 * force-include switch.
 *
 * Nothing here may itself need C99.  The file is checked with
 * gcc -std=c89 -pedantic by port/tools/c89lint.py.
 */

#ifndef NS_C89_H
#define NS_C89_H

/* The AMD64 compiler of the Windows Server 2003 SP1 Platform SDK says it is
 * Visual C++ 2005 (_MSC_VER 1400) but is a pre-release of it, with the
 * language and headers of Visual C++ .NET 2003: no variadic macros, no
 * <intrin.h> or <sal.h>.  The libraries test _MSC_VER >= 1400 for those, so
 * it is told to say 1310 (the 2005 release is 14.00.50727). */
#if defined(_MSC_VER) && (_MSC_VER == 1400) && defined(_MSC_FULL_VER) && \
	(_MSC_FULL_VER < 140050727)
#undef _MSC_VER
#define _MSC_VER 1310
#define NS_MSC_PRE2005 1	/* for what even 13.10 has and it lacks */
#endif

#include <stddef.h>
#include <stdarg.h>

/* The C library's age, which is the compiler's except with the PINT SDK
 * (Windows NT 4.0 on ARM): a current compiler with NT 4.0's headers and
 * run-time, given as /DNS_CRT_VER=1000 by config.mak.  Tests below that
 * are about what the library has use this, not _MSC_VER. */
#if defined(_MSC_VER) && !defined(NS_CRT_VER)
#define NS_CRT_VER _MSC_VER
#endif

/* Anything before Visual C++ .NET 2002 (7.0) */
#if defined(_MSC_VER) && (_MSC_VER < 1300)
#define NS_MSVC_OLD 1
#endif

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 199901L)
#define NS_C99 1
#endif

/* ---- keywords ------------------------------------------------------ */

#if defined(_MSC_VER)
#define NS_INLINE __inline
#elif defined(__GNUC__)
#define NS_INLINE __inline__
#else
#define NS_INLINE
#endif

#if !defined(__cplusplus) && !defined(NS_C99)
#ifndef inline
#define inline NS_INLINE
#endif
#ifndef restrict
#define restrict
#endif
#endif

#if !defined(__GNUC__) && !defined(__attribute__)
#define __attribute__(x)
#endif

/* MSVC 6 has neither __func__ nor __FUNCTION__; 7.0 - 2013 have only the
 * latter. */
#if defined(NS_MSVC_OLD)
#define __func__ "?"
#elif defined(_MSC_VER) && (_MSC_VER < 1900)
#define __func__ __FUNCTION__
#elif defined(__GNUC__) && !defined(NS_C99) && !defined(__cplusplus)
#define __func__ __FUNCTION__
#endif


/* ---- 64-bit integers ------------------------------------------------ */

/*
 * MSVC 4/6 have __int64 but no long long and no LL suffix.  Write 64-bit
 * constants as NS_I64C(123) / NS_U64C(0xffff...) so both spell correctly.
 * The gcc forms carry __extension__, so -pedantic stays quiet; they are
 * expressions, not preprocessor numbers, and cannot be used in #if.
 */
#if defined(_MSC_VER)
typedef __int64 ns_int64;
typedef unsigned __int64 ns_uint64;
#define NS_I64C(x) x##i64
#define NS_U64C(x) x##ui64
#elif defined(__GNUC__)
__extension__ typedef long long ns_int64;
__extension__ typedef unsigned long long ns_uint64;
#define NS_I64C(x) (__extension__ x##LL)
#define NS_U64C(x) (__extension__ x##ULL)
#else
typedef long long ns_int64;
typedef unsigned long long ns_uint64;
#define NS_I64C(x) x##LL
#define NS_U64C(x) x##ULL
#endif

#define NS_INT64_MAX NS_I64C(9223372036854775807)
#define NS_INT64_MIN (-NS_INT64_MAX - NS_I64C(1))
#define NS_UINT64_MAX NS_U64C(0xffffffffffffffff)

/*
 * unsigned 64-bit <-> double.
 *
 * MSVC 4/6 reject unsigned __int64 -> double outright (C2520), and their
 * double -> unsigned __int64 goes through the signed conversion, which is
 * wrong from 2^63 up.  The _soft forms work everywhere and are what the
 * old compilers get; they are exported unconditionally so the host tests
 * can check them against a correct compiler.
 */
static NS_INLINE double ns_u64_to_double_soft(ns_uint64 v)
{
	ns_int64 s = (ns_int64)v;

	if (s >= 0)
		return (double)s;
	/* Halve, keeping the low bit sticky so the final rounding matches a
	 * direct conversion, then double back up exactly. */
	return 2.0 * (double)(ns_int64)((v >> 1) | (v & 1));
}

static NS_INLINE ns_uint64 ns_double_to_u64_soft(double d)
{
	const double two63 = 9223372036854775808.0;

	if (d >= two63)
		return (ns_uint64)(ns_int64)(d - two63) + (NS_U64C(1) << 63);
	return (ns_uint64)(ns_int64)d;
}

#if defined(NS_MSVC_OLD)
#define ns_u64_to_double(v) ns_u64_to_double_soft(v)
#define ns_double_to_u64(d) ns_double_to_u64_soft(d)
#else
#define ns_u64_to_double(v) ((double)(ns_uint64)(v))
#define ns_double_to_u64(d) ((ns_uint64)(d))
#endif


/* ---- varargs -------------------------------------------------------- */

#ifndef va_copy
#if defined(__va_copy)
#define va_copy(d, s) __va_copy(d, s)
#else
/* va_list is a pointer on x86, MIPS and PPC NT and a struct on Alpha NT;
 * plain assignment copies either. */
#define va_copy(d, s) ((d) = (s))
#endif
#endif


/* ---- floating point ------------------------------------------------- */

double ns_nan(void);
double ns_inf(void);

/* C99 classification macros and NAN/INFINITY arrived in MSVC 2013 */
#if defined(_MSC_VER) && (NS_CRT_VER < 1800)
#include <float.h>
#ifndef isnan
#define isnan(x) _isnan(x)
#endif
#ifndef isfinite
#define isfinite(x) _finite(x)
#endif
#ifndef isinf
#define isinf(x) (!_finite(x) && !_isnan(x))
#endif
#ifndef NAN
#define NAN (ns_nan())
#endif
#ifndef INFINITY
#define INFINITY (ns_inf())
#endif
#endif

/*
 * IEEE comparisons.  MSVC 4.x and 6 compile x87 floating-point compares
 * without looking at the "unordered" result, so any comparison with a NaN
 * operand gives a wrong answer: NaN == x, NaN < x and NaN <= x come out
 * true and NaN != NaN false, and the result even changes with the
 * optimisation level (4.1 at /O2 swaps < and >).  /Op does not help.
 * Measured with the real compilers in comp/, 2026-11-03.
 *
 * Code that can see a NaN must test with ns_isnan() and compare through
 * these.  ns_isnan() reads the bit pattern, so it relies on neither the
 * compiler's comparisons nor the C library.  Ordered operands compare
 * correctly, so the helpers only add the NaN checks.
 */
static NS_INLINE int ns_isnan(double d)
{
	union {
		double d;
		ns_uint64 u;
	} v;

	v.d = d;
	return (v.u & NS_U64C(0x7ff0000000000000)) ==
			NS_U64C(0x7ff0000000000000) &&
		(v.u & NS_U64C(0x000fffffffffffff)) != 0;
}

#define ns_deq(a, b) (!ns_isnan(a) && !ns_isnan(b) && (a) == (b))
#define ns_dne(a, b) (!ns_deq(a, b))
#define ns_dlt(a, b) (!ns_isnan(a) && !ns_isnan(b) && (a) < (b))
#define ns_dle(a, b) (!ns_isnan(a) && !ns_isnan(b) && (a) <= (b))
#define ns_dgt(a, b) (!ns_isnan(a) && !ns_isnan(b) && (a) > (b))
#define ns_dge(a, b) (!ns_isnan(a) && !ns_isnan(b) && (a) >= (b))

/*
 * C99 <math.h> functions the Visual C++ C library lacked until 2013.
 * Implemented in ns_c89.c on top of the C89 library (fdlibm's formulas
 * for the hyperbolics, Kahan's for expm1/log1p), handling signed zero,
 * NaN and infinities as C99 does; mapped in only for compilers without
 * them.  QuickJS's Math object is the main user.
 */
double ns_trunc(double x);
double ns_round(double x);
long ns_lrint(double x);
double ns_copysign(double x, double y);
int ns_signbit(double x);
double ns_scalbn(double x, int n);
double ns_log2(double x);
double ns_cbrt(double x);
double ns_expm1(double x);
double ns_log1p(double x);
double ns_asinh(double x);
double ns_acosh(double x);
double ns_atanh(double x);
/* C99 float functions libavif's gain map code uses (VS2013 has them) */
float ns_exp2f(float x);
float ns_log2f(float x);
float ns_fminf(float x, float y);
float ns_fmaxf(float x, float y);

#if defined(_MSC_VER) && (NS_CRT_VER < 1800)
#define trunc(x) ns_trunc(x)
#define round(x) ns_round(x)
#define lrint(x) ns_lrint(x)
#define copysign(x, y) ns_copysign(x, y)
#define signbit(x) ns_signbit(x)
#define scalbn(x, n) ns_scalbn(x, n)
#define log2(x) ns_log2(x)
#define cbrt(x) ns_cbrt(x)
#define expm1(x) ns_expm1(x)
#define log1p(x) ns_log1p(x)
#define asinh(x) ns_asinh(x)
#define acosh(x) ns_acosh(x)
#define atanh(x) ns_atanh(x)
#define exp2f(x) ns_exp2f(x)
#define log2f(x) ns_log2f(x)
#define fminf(x, y) ns_fminf(x, y)
#define fmaxf(x, y) ns_fmaxf(x, y)
/* halfway cases away from zero, as C99; out of range is undefined there too */
#define lround(x) ((long)ns_round(x))
#define lroundf(x) ((long)ns_round((double)(x)))
/* strtof is C99 (VS2013); without this it gets an implicit int (C4013) */
#define strtof(s, e) ((float)strtod((s), (e)))
#endif

#if defined(_MSC_VER)
/* POSIX's ssize_t, which no MSVC defines; also in posix/unistd.h (same
 * guard) for code that expects it there */
#ifndef _SSIZE_T_DEFINED
#define _SSIZE_T_DEFINED
#ifdef _WIN64
typedef __int64 ssize_t;
#else
typedef int ssize_t;
#endif
#endif
#ifndef PATH_MAX
#define PATH_MAX 260 /* MAX_PATH */
#endif
/* errno.h has EWOULDBLOCK from VS2010 on; before that, file I/O (all zlib
 * asks about) never reports it, so EAGAIN stands in */
#if NS_CRT_VER < 1600 && !defined(EWOULDBLOCK)
#define EWOULDBLOCK EAGAIN
#endif
/* POSIX stat() mode tests; the values are MSVC's _S_IFMT/_S_IFDIR/_S_IFREG */
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & 0xF000) == 0x4000)
#endif
#ifndef S_ISREG
#define S_ISREG(m) (((m) & 0xF000) == 0x8000)
#endif
/* not ISO C; MSVC 4.x/6 don't define them at all, later versions only
 * with _USE_MATH_DEFINES (the same text, so no clash) */
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_PI_2
#define M_PI_2 1.57079632679489661923
#endif
#define NS_C89_HAVE_LROUND 1
#endif

/*
 * The float functions (powf, fabsf, ceilf, ...), for Visual C++ before
 * 2005, on every CPU.  What the old headers and C libraries offer varies:
 *
 *  - x86: declared only as C++ inlines.  In C, powf(10, n) got an
 *    implicit int declaration (C4013) and returned garbage.
 *  - PPC (MSVC 4.x, NT 4): math.h declares them but LIBC has none, so the
 *    link fails (LNK1594 unresolved ..powf, ..ceilf, ..fabsf).
 *  - MIPS and Alpha (4.x/6) and IA64 (2003 Platform SDK) declare them;
 *    whether every one's library defines them all is unconfirmed.
 *
 * So each name is renamed to a port function, ns_c89_powf() and so on, in
 * ns_c89.c, built on the double functions.  A rename (a function-like
 * macro onto another function, never onto an expression) is safe whether
 * or not a header declares the original: math.h, which comes after this
 * (forced first with /FI), turns its own "float __cdecl powf(float,
 * float);" into a matching prototype for ns_c89_powf.  The program then
 * never needs the C library's versions at all.  math.h is not included
 * here: its non-ANSI DOMAIN/OVERFLOW/... constants clash with libcss names.
 */
#if defined(_MSC_VER) && (NS_CRT_VER < 1400) && !defined(__cplusplus)
float ns_c89_acosf(float x);
float ns_c89_asinf(float x);
float ns_c89_atanf(float x);
float ns_c89_atan2f(float y, float x);
float ns_c89_ceilf(float x);
float ns_c89_cosf(float x);
float ns_c89_expf(float x);
float ns_c89_fabsf(float x);
float ns_c89_floorf(float x);
float ns_c89_fmodf(float x, float y);
float ns_c89_logf(float x);
float ns_c89_log10f(float x);
float ns_c89_modff(float x, float *ip);
float ns_c89_powf(float x, float y);
float ns_c89_sinf(float x);
float ns_c89_sqrtf(float x);
float ns_c89_tanf(float x);
#define acosf(x) ns_c89_acosf(x)
#define asinf(x) ns_c89_asinf(x)
#define atanf(x) ns_c89_atanf(x)
#define atan2f(y, x) ns_c89_atan2f(y, x)
#define ceilf(x) ns_c89_ceilf(x)
#define cosf(x) ns_c89_cosf(x)
#define expf(x) ns_c89_expf(x)
#define fabsf(x) ns_c89_fabsf(x)
#define floorf(x) ns_c89_floorf(x)
#define fmodf(x, y) ns_c89_fmodf(x, y)
#define logf(x) ns_c89_logf(x)
#define log10f(x) ns_c89_log10f(x)
#define modff(x, ip) ns_c89_modff(x, ip)
#define powf(x, y) ns_c89_powf(x, y)
#define sinf(x) ns_c89_sinf(x)
#define sqrtf(x) ns_c89_sqrtf(x)
#define tanf(x) ns_c89_tanf(x)
#define NS_C89_HAVE_FLOAT_MATH 1
#endif

/*
 * x87 keeps intermediates at 64-bit mantissa precision unless told not
 * to, which double-rounds and breaks exact IEEE results (JS number
 * printing, dtoa).  Call once at startup on x86; a no-op elsewhere.
 */
void ns_fpu_set_double_precision(void);


/* ---- C99 library functions MSVC lacks ------------------------------- */

/* C99 semantics: always NUL-terminated when size > 0, and the return
 * value is the length the full output would have had.  Accepts the C99
 * length modifiers (hh h l ll j z t L) and MSVC's I64 / I32 / I. */
int ns_snprintf(char *buf, size_t size, const char *fmt, ...);
int ns_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);

ns_int64 ns_strtoll(const char *nptr, char **endptr, int base);
ns_uint64 ns_strtoull(const char *nptr, char **endptr, int base);

/* MSVC 2015's stdio.h defines a conforming snprintf inline, and 2013 has
 * strtoll; renaming those would collide with their definitions. */
#if defined(_MSC_VER)
#if (NS_CRT_VER < 1900)
#define snprintf ns_snprintf
#define vsnprintf ns_vsnprintf
#endif
#if (NS_CRT_VER < 1800)
#define strtoll ns_strtoll
#define strtoull ns_strtoull
#endif
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#endif

/* strdup(NULL) gives NULL, as the C library from Visual C++ 6 on does and
 * NetSurf relies on (an unset font option, for one). The LIBCMT strdup
 * that ships with Visual C++ 4.x calls strlen(NULL) and faults. */
char *ns_strdup(const char *s);
#if defined(_MSC_VER) && (NS_CRT_VER < 1100)
#define strdup ns_strdup
#define _strdup ns_strdup
#endif


/* ---- misc ----------------------------------------------------------- */

#define NS_STATIC_ASSERT(cond, name) \
	typedef char ns_static_assert_##name[(cond) ? 1 : -1]

#endif /* NS_C89_H */
