/*
 * Target-side test for ns_c89, in strict C89 with fixed expectations, so
 * it can run on the real systems: build with port/build/msvc/ns_c89.mak
 * and run test_ns_c89.exe on Win95 / NT 3.51 / RISC NT.
 *
 * The host test (test_ns_c89.c) is more thorough but needs a C99 library
 * to compare against; this one checks the same behaviour against literal
 * strings and exact constants.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "ns_c89.h"

static int failures;
static int checks;

static void expect_str(int line, const char *want, int got_len,
		const char *got)
{
	checks++;
	if (got_len != (int)strlen(want) || strcmp(got, want) != 0) {
		failures++;
		printf("line %d: got [%s] (%d), want [%s] (%d)\n", line, got,
				got_len, want, (int)strlen(want));
	}
}

static void expect_true(int line, int cond, const char *what)
{
	checks++;
	if (!cond) {
		failures++;
		printf("line %d: %s\n", line, what);
	}
}

static void test_snprintf(void)
{
	char b[128];
	int r;

	r = ns_snprintf(b, sizeof b, "%d|%5d|%-5d|%05d|%+d", -1, 42, 42, -42, 7);
	expect_str(__LINE__, "-1|   42|42   |-0042|+7", r, b);

	r = ns_snprintf(b, sizeof b, "%x|%X|%#x|%#o|%.3d|%.0d", 255u, 255u,
			255u, 8u, 7, 0);
	expect_str(__LINE__, "ff|FF|0xff|010|007|", r, b);

	r = ns_snprintf(b, sizeof b, "%I64d|%I64u|%I64x", NS_I64C(-5),
			NS_UINT64_MAX, NS_U64C(0xfeedfacecafebeef));
	expect_str(__LINE__, "-5|18446744073709551615|feedfacecafebeef", r, b);

	r = ns_snprintf(b, sizeof b, "%lu|%ld|%hd|%hhu", 4000000000UL,
			-2147483647L, 70000, 300);
	expect_str(__LINE__, "4000000000|-2147483647|4464|44", r, b);

	r = ns_snprintf(b, sizeof b, "%s|%8s|%-8s|%.2s|%c", "abc", "abc",
			"abc", "abc", 'z');
	expect_str(__LINE__, "abc|     abc|abc     |ab|z", r, b);

	r = ns_snprintf(b, sizeof b, "%*d|%.*s", 4, 1, 2, "xyz");
	expect_str(__LINE__, "   1|xy", r, b);

	r = ns_snprintf(b, sizeof b, "%.2f|%8.3f|%010.2f|%e", 3.14159, -2.5,
			-2.5, 12345.678);
	expect_str(__LINE__, "3.14|  -2.500|-000002.50|1.234568e+04", r, b);

	/* MSVC's CRT writes three exponent digits; ns_snprintf trims to C99 */
	r = ns_snprintf(b, sizeof b, "%.1E|%g", 1e-5, 1e100);
	expect_str(__LINE__, "1.0E-05|1e+100", r, b);

	r = ns_snprintf(b, 8, "%s", "hello world");
	expect_true(__LINE__, r == 11 && strcmp(b, "hello w") == 0,
			"truncation keeps 7 chars and returns the full length");

	r = ns_snprintf(NULL, 0, "%d-%s", 12345, "abc");
	expect_true(__LINE__, r == 9, "size 0 returns the full length");
}

static void test_strto(void)
{
	char *end;
	ns_int64 s;
	ns_uint64 u;

	s = ns_strtoll("  -9223372036854775808x", &end, 10);
	expect_true(__LINE__, s == NS_INT64_MIN && *end == 'x', "INT64_MIN");

	errno = 0;
	s = ns_strtoll("9223372036854775808", &end, 10);
	expect_true(__LINE__, s == NS_INT64_MAX && errno == ERANGE,
			"overflow clamps to INT64_MAX");

	u = ns_strtoull("0xFFFFFFFFFFFFFFFF", &end, 0);
	expect_true(__LINE__, u == NS_UINT64_MAX && *end == '\0', "UINT64_MAX");

	errno = 0;
	u = ns_strtoull("18446744073709551616", &end, 10);
	expect_true(__LINE__, u == NS_UINT64_MAX && errno == ERANGE,
			"overflow clamps to UINT64_MAX");

	u = ns_strtoull("0x", &end, 16);
	expect_true(__LINE__, u == 0 && *end == 'x', "\"0x\" parses the 0");
}

static void test_u64_double(void)
{
	/* 2^64 - 1 rounds up to 2^64; 2^63 + 1 rounds down to 2^63 */
	expect_true(__LINE__, ns_u64_to_double_soft(NS_UINT64_MAX) ==
			18446744073709551616.0, "2^64-1 -> 2^64");
	expect_true(__LINE__, ns_u64_to_double_soft(
			NS_U64C(0x8000000000000001)) == 9223372036854775808.0,
			"2^63+1 -> 2^63");
	/* halfway case, ties to even: 2^63 + 1024 -> 2^63 */
	expect_true(__LINE__, ns_u64_to_double_soft(
			NS_U64C(0x8000000000000400)) == 9223372036854775808.0,
			"2^63+1024 ties to even");
	/* just above halfway: 2^63 + 1025 -> 2^63 + 2048 */
	expect_true(__LINE__, ns_u64_to_double_soft(
			NS_U64C(0x8000000000000401)) == 9223372036854777856.0,
			"2^63+1025 rounds up");
	expect_true(__LINE__, ns_double_to_u64_soft(9223372036854777856.0) ==
			NS_U64C(0x8000000000000800), "double -> u64 above 2^63");
	expect_true(__LINE__, ns_double_to_u64_soft(12345.0) == 12345,
			"double -> u64 small");
}

static void test_float(void)
{
	/* volatile: these must be computed at run time, where MSVC 4/6 get
	 * NaN comparisons wrong; constant folding would hide it. */
	volatile double n = ns_nan();
	volatile double i = ns_inf();
	volatile double one = 1.0;
	volatile double two = 2.0;

	expect_true(__LINE__, ns_isnan(n), "ns_isnan(NaN)");
	expect_true(__LINE__, !ns_isnan(one) && !ns_isnan(i),
			"ns_isnan of numbers and infinity");
	expect_true(__LINE__, i > 1e308 && i == i * 2.0, "+inf");

	/* NaN-safe comparisons: every one involving NaN is false except
	 * "not equal" */
	expect_true(__LINE__, !ns_deq(n, n) && ns_dne(n, n), "NaN vs NaN");
	expect_true(__LINE__, !ns_deq(n, one) && ns_dne(n, one), "NaN == 1");
	expect_true(__LINE__, !ns_dlt(n, one) && !ns_dle(n, one) &&
			!ns_dgt(n, one) && !ns_dge(n, one), "NaN ordered vs 1");
	expect_true(__LINE__, !ns_dlt(one, n) && !ns_dle(one, n) &&
			!ns_dgt(one, n) && !ns_dge(one, n), "1 ordered vs NaN");

	/* and ordered values still compare normally */
	expect_true(__LINE__, ns_dlt(one, two) && ns_dle(one, one) &&
			ns_dgt(two, one) && ns_dge(two, two) &&
			ns_deq(one, one) && ns_dne(one, two) &&
			!ns_dlt(two, one) && !ns_deq(one, two), "ordered compares");
}

/* The C99 math stand-ins, on the compiler and C library they will run on.
 * Values come through volatile so nothing is folded at compile time. */
static void test_math(void)
{
	volatile double zero = 0.0, half = 0.5, one = 1.0;
	volatile double nz = -0.0;
	double n = ns_nan();

	nz = -zero;	/* some old compilers fold the literal -0.0 to +0 */

	expect_true(__LINE__, ns_trunc(-half) == 0.0 &&
			ns_signbit(ns_trunc(-half)), "trunc(-0.5) is -0");
	expect_true(__LINE__, ns_trunc(2.75) == 2.0 && ns_trunc(-2.75) == -2.0,
			"trunc");
	expect_true(__LINE__, ns_round(2.5) == 3.0 && ns_round(-2.5) == -3.0 &&
			ns_round(0.49999999999999994) == 0.0, "round halfway cases");
	expect_true(__LINE__, ns_signbit(ns_round(-0.4)), "round(-0.4) is -0");
	expect_true(__LINE__, ns_lrint(2.5) == 2 && ns_lrint(3.5) == 4 &&
			ns_lrint(-2.5) == -2, "lrint rounds half to even");
	expect_true(__LINE__, ns_copysign(3.0, nz) == -3.0 &&
			ns_signbit(nz) && !ns_signbit(zero), "copysign/signbit");
	expect_true(__LINE__, ns_scalbn(one, 10) == 1024.0, "scalbn");
	expect_true(__LINE__, ns_log2(8.0) == 3.0 && ns_log2(0.125) == -3.0,
			"log2 exact for powers of two");
	expect_true(__LINE__, ns_isnan(ns_log2(-one)) &&
			ns_signbit(ns_log2(zero)), "log2 of -1 and 0");
	expect_true(__LINE__, ns_cbrt(27.0) == 3.0 && ns_cbrt(-8.0) == -2.0,
			"cbrt exact for cubes");
	expect_true(__LINE__, ns_expm1(zero) == 0.0 &&
			ns_signbit(ns_expm1(nz)), "expm1(+-0)");
	expect_true(__LINE__, ns_expm1(-ns_inf()) == -1.0, "expm1(-inf)");
	expect_true(__LINE__, ns_log1p(-one) == -ns_inf() &&
			ns_isnan(ns_log1p(-2.0)), "log1p(-1), log1p(-2)");
	expect_true(__LINE__, ns_atanh(one) == ns_inf() &&
			ns_isnan(ns_atanh(2.0)), "atanh(1), atanh(2)");
	expect_true(__LINE__, ns_isnan(ns_acosh(half)) && ns_acosh(one) == 0.0,
			"acosh(0.5), acosh(1)");
	expect_true(__LINE__, ns_signbit(ns_asinh(nz)) && ns_asinh(zero) == 0.0,
			"asinh(+-0)");
	expect_true(__LINE__, ns_isnan(ns_round(n)) && ns_isnan(ns_cbrt(n)) &&
			ns_isnan(ns_expm1(n)) && ns_isnan(ns_log1p(n)) &&
			ns_isnan(ns_asinh(n)) && ns_isnan(ns_acosh(n)) &&
			ns_isnan(ns_atanh(n)) && ns_isnan(ns_log2(n)),
			"NaN in, NaN out");
	/* a few values against known results, to a relative 1e-15 */
	expect_true(__LINE__, fabs(ns_expm1(1e-10) - 1.00000000005e-10) <
			1e-25, "expm1 near 0 keeps precision");
	expect_true(__LINE__, fabs(ns_log1p(1e-10) - 9.9999999995e-11) <
			1e-25, "log1p near 0 keeps precision");
	expect_true(__LINE__, fabs(ns_asinh(1.0) - 0.88137358701954305) <
			1e-15, "asinh(1)");
	expect_true(__LINE__, fabs(ns_atanh(0.5) - 0.54930614433405489) <
			1e-15, "atanh(0.5)");
/* only where the functions exist: mapped by ns_c89.h, or C99 / VS2005+
   (the host run builds this as strict C89, which has none of them) */
#if defined(NS_C89_HAVE_FLOAT_MATH) || \
	(defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L) || \
	(defined(_MSC_VER) && _MSC_VER >= 1400)
	/* the float functions ns_c89.h maps for old MSVC (C4013 otherwise) */
	/* not ==: MSVC 4.1 compares the unrounded x87 result of the (float)
	 * cast, which is a hair off 100 */
	expect_true(__LINE__, fabs(powf(10.0f, 2.0f) - 100.0) < 1e-4, "powf");
	expect_true(__LINE__, fabsf(-2.5f) == 2.5f, "fabsf");
	expect_true(__LINE__, ceilf(1.25f) == 2.0f && floorf(1.75f) == 1.0f,
			"ceilf/floorf");
	expect_true(__LINE__, fabs(sqrtf(16.0f) - 4.0) < 1e-6, "sqrtf");
#endif
#if defined(NS_C89_HAVE_LROUND) || \
	(defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L) || \
	(defined(_MSC_VER) && _MSC_VER >= 1800)
	expect_true(__LINE__, lroundf(2.5f) == 3 && lroundf(-2.5f) == -3 &&
			lround(1.4) == 1, "lround/lroundf");
#endif
}

static void test_strdup(void)
{
	char *d = ns_strdup("abc");

	expect_true(__LINE__, ns_strdup(NULL) == NULL, "ns_strdup(NULL) is NULL");
	expect_true(__LINE__, d != NULL && strcmp(d, "abc") == 0, "ns_strdup");
	free(d);
}

int main(void)
{
	ns_fpu_set_double_precision();

	test_snprintf();
	test_strto();
	test_u64_double();
	test_float();
	test_math();
	test_strdup();

	printf("%d checks, %d failures\n", checks, failures);
	return failures != 0;
}
