/*
 * Host test for ns_c89: compares ns_snprintf, ns_strtoll/ns_strtoull and
 * the 64-bit <-> double helpers against the host's C99 library.
 *
 * This file is C99 (it needs the reference functions); ns_c89.c itself is
 * built as C89.  Run with port/tools/run_host_tests.sh.
 */

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ns_c89.h"

static int failures;
static int checks;

static void report(int line, const char *what, const char *got,
		const char *want)
{
	failures++;
	fprintf(stderr, "line %d: %s\n   got:  [%s]\n   want: [%s]\n",
			line, what, got, want);
}

/* Same format and arguments through both implementations. */
#define T(...) do { \
	char a_[256], b_[256]; \
	int ra_ = ns_snprintf(a_, sizeof a_, __VA_ARGS__); \
	int rb_ = snprintf(b_, sizeof b_, __VA_ARGS__); \
	checks++; \
	if (ra_ != rb_ || strcmp(a_, b_) != 0) \
		report(__LINE__, #__VA_ARGS__, a_, b_); \
} while (0)

/* Fixed expectation, for MSVC-only modifiers the host lacks. */
#define E(want, ...) do { \
	char a_[256]; \
	int ra_ = ns_snprintf(a_, sizeof a_, __VA_ARGS__); \
	checks++; \
	if (ra_ != (int)strlen(want) || strcmp(a_, want) != 0) \
		report(__LINE__, #__VA_ARGS__, a_, want); \
} while (0)

static void test_snprintf(void)
{
	char small[8];
	int r;

	T("plain text");
	T("%d|%i|%u", 0, -1, 4000000000u);
	T("%5d|%-5d|%05d|%+d|% d", 42, 42, -42, 42, 42);
	T("%.0d|%.3d|%8.3d|%-8.3d|%08.3d", 0, 7, -7, 7, 7);
	T("%x|%X|%#x|%#X|%#o|%o|%#.0o", 255u, 255u, 255u, 0u, 8u, 0u, 0u);
	T("%hhd|%hhu|%hd|%hu", 300, 300, 70000, 70000);
	T("%ld|%lu|%lx", -123456789L, 123456789UL, 0xdeadbeefUL);
	T("%lld|%llu|%llx", -9223372036854775807LL - 1,
			18446744073709551615ULL, 0x123456789abcdefULL);
	T("%jd|%zu|%zd|%td", (intmax_t)-5, (size_t)99, (ptrdiff_t)-3,
			(ptrdiff_t)7);
	T("%" PRId64 "|%" PRIu64 "|%" PRIx64, (int64_t)-1, (uint64_t)1 << 63,
			(uint64_t)0xfeedfacecafebeefULL);
	T("%c|%3c|%-3c|", 'a', 'b', 'c');
	T("%s|%10s|%-10s|%.2s|%10.2s", "abc", "abc", "abc", "abc", "abc");
	T("%*d|%-*d|%.*d|%*.*s", 6, 1, 6, 1, 4, 1, 6, 2, "xyz");
	T("%*d", -6, 1);
	T("%f|%.2f|%10.3f|%-10.1f|%010.2f|%+.1f", 3.14159, 3.14159, -2.5,
			2.5, -2.5, 2.0);
	T("%e|%E|%.3e|%g|%G|%#g|%g", 12345.678, 0.000123, 1e100, 0.0001,
			1e-10, 1.0, 100000000.0);
	T("%f|%e", 1e300, -1e-300);
	T("%.100f", 1.0);
	T("%%|100%%");
	T("%s", "");

	E("-5|18446744073709551615|ff", "%I64d|%I64u|%I64x",
			NS_I64C(-5), NS_UINT64_MAX, NS_U64C(255));
	E("7|-7", "%I32d|%Id", 7, (ptrdiff_t)-7);

	/* truncation: C99 semantics */
	r = ns_snprintf(small, sizeof small, "%s", "hello world");
	checks++;
	if (r != 11 || strcmp(small, "hello w") != 0)
		report(__LINE__, "truncate", small, "hello w (11)");

	r = ns_snprintf(NULL, 0, "%d-%s", 12345, "abc");
	checks++;
	if (r != 9)
		report(__LINE__, "size 0", "?", "9");

	r = ns_snprintf(small, 1, "abc");
	checks++;
	if (r != 3 || small[0] != '\0')
		report(__LINE__, "size 1", small, "");
}

static void test_strto(void)
{
	/* "0x" and "0xg" are not in this list: Cygwin's newlib stops before
	 * the 0, but C99 7.20.1.4 makes "0" the subject sequence, so the
	 * parse must end at the x.  Checked separately below. */
	static const char *const in[] = {
		"0", "123", "-123", "  +42xyz", "0x1F", "0X1f", "017",
		"9223372036854775807", "9223372036854775808",
		"-9223372036854775808", "-9223372036854775809",
		"18446744073709551615", "18446744073709551616",
		"-1", "zz", "", "   ", "99999999999999999999999",
		"1010", "z"
	};
	static const int bases[] = { 0, 10, 16, 8, 2, 36 };
	static const char *const ox[] = { "0x", "0xg" };
	size_t i, b;

	for (i = 0; i < 2; i++) {
		for (b = 0; b < 3; b++) {
			char *e;
			long long s = ns_strtoll(ox[i], &e, bases[b]);
			unsigned long long u = ns_strtoull(ox[i], &e, bases[b]);
			checks++;
			if (s != 0 || u != 0 || e != ox[i] + 1)
				report(__LINE__, ox[i], "wrong end", "0, end+1");
		}
	}

	for (i = 0; i < sizeof in / sizeof in[0]; i++) {
		for (b = 0; b < sizeof bases / sizeof bases[0]; b++) {
			char *e1, *e2;
			int err1, err2;
			char g[96], w[96];
			long long s1, s2;
			unsigned long long u1, u2;

			errno = 0;
			s1 = ns_strtoll(in[i], &e1, bases[b]);
			err1 = errno;
			errno = 0;
			s2 = strtoll(in[i], &e2, bases[b]);
			err2 = errno;
			checks++;
			if (s1 != s2 || e1 != e2 || err1 != err2) {
				sprintf(g, "%lld end+%d errno %d", s1,
						(int)(e1 - in[i]), err1);
				sprintf(w, "%lld end+%d errno %d", s2,
						(int)(e2 - in[i]), err2);
				report(__LINE__, in[i], g, w);
			}

			errno = 0;
			u1 = ns_strtoull(in[i], &e1, bases[b]);
			err1 = errno;
			errno = 0;
			u2 = strtoull(in[i], &e2, bases[b]);
			err2 = errno;
			checks++;
			if (u1 != u2 || e1 != e2 || err1 != err2) {
				sprintf(g, "%llu end+%d errno %d", u1,
						(int)(e1 - in[i]), err1);
				sprintf(w, "%llu end+%d errno %d", u2,
						(int)(e2 - in[i]), err2);
				report(__LINE__, in[i], g, w);
			}
		}
	}
}

static void test_u64_double(void)
{
	static const unsigned long long fixed[] = {
		0, 1, 0x7fffffffffffffffULL, 0x8000000000000000ULL,
		0x8000000000000001ULL, 0x8000000000000400ULL,
		0x8000000000000401ULL, 0x8000000000000800ULL,
		0x8000000000000c00ULL, 0xfffffffffffff800ULL,
		0xfffffffffffffbffULL, 0xfffffffffffffc00ULL,
		0xffffffffffffffffULL, 0x20000000000001ULL
	};
	unsigned long long x = 0x9e3779b97f4a7c15ULL;
	size_t i;
	char g[64], w[64];

	for (i = 0; i < sizeof fixed / sizeof fixed[0] + 100000; i++) {
		unsigned long long v;
		double d1, d2;

		if (i < sizeof fixed / sizeof fixed[0]) {
			v = fixed[i];
		} else {
			x ^= x << 13;
			x ^= x >> 7;
			x ^= x << 17;
			v = x >> (i % 13);
		}

		d1 = ns_u64_to_double_soft(v);
		d2 = (double)v;
		checks++;
		if (d1 != d2) {
			sprintf(g, "%.17g", d1);
			sprintf(w, "%.17g", d2);
			report(__LINE__, "u64->double", g, w);
		}

		/* round trip through values a double holds exactly */
		if (d2 < 18446744073709551616.0) {
			checks++;
			if (ns_double_to_u64_soft(d2) != (unsigned long long)d2) {
				sprintf(g, "%llu", ns_double_to_u64_soft(d2));
				sprintf(w, "%llu", (unsigned long long)d2);
				report(__LINE__, "double->u64", g, w);
			}
		}
	}
}

static void test_float_consts(void)
{
	checks += 3;
	if (!isnan(ns_nan()))
		report(__LINE__, "ns_nan", "not NaN", "NaN");
	if (!isinf(ns_inf()) || ns_inf() < 0)
		report(__LINE__, "ns_inf", "not +inf", "+inf");
	if (NS_INT64_MIN != INT64_MIN || NS_UINT64_MAX != UINT64_MAX)
		report(__LINE__, "64-bit limits", "mismatch", "match");
}

/* Distance in units in the last place, for finite doubles of one sign. */
static long long ulp_diff(double a, double b)
{
	long long ia, ib;

	memcpy(&ia, &a, sizeof(a));
	memcpy(&ib, &b, sizeof(b));
	if (ia < 0)
		ia = LLONG_MIN - ia;
	if (ib < 0)
		ib = LLONG_MIN - ib;
	return ia > ib ? ia - ib : ib - ia;
}

/* got matches want: same NaN-ness, same sign (so -0 vs +0 counts), and
 * within max_ulp. */
static int same_value(double got, double want, long long max_ulp)
{
	if (isnan(want))
		return isnan(got);
	if (isnan(got) || signbit(got) != signbit(want))
		return 0;
	if (isinf(want) || isinf(got))
		return got == want;
	return ulp_diff(got, want) <= max_ulp;
}

typedef double (*fn1)(double);

static void check_fn(const char *name, fn1 mine, fn1 ref, double x,
		long long max_ulp)
{
	double g = mine(x), w = ref(x);

	checks++;
	if (!same_value(g, w, max_ulp)) {
		char gs[64], ws[64], what[96];
		sprintf(gs, "%.17g", g);
		sprintf(ws, "%.17g (ulp %lld)", w,
				(isnan(g) || isnan(w)) ? -1LL : ulp_diff(g, w));
		sprintf(what, "%s(%.17g)", name, x);
		report(__LINE__, what, gs, ws);
	}
}

static double lrint_d(double x) { return (double)ns_lrint(x); }
static double lrint_ref(double x) { return (double)lrint(x); }
static double copysign_m(double x) { return ns_copysign(3.0, x); }
static double copysign_r(double x) { return copysign(3.0, x); }
static double signbit_m(double x) { return ns_signbit(x) ? 1.0 : 0.0; }
static double signbit_r(double x) { return signbit(x) ? 1.0 : 0.0; }
static double scalbn_m(double x) { return ns_scalbn(x, 7); }
static double scalbn_r(double x) { return scalbn(x, 7); }

static void test_math(void)
{
	static const double special[] = {
		0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 1.5, -1.5, 2.5, -2.5,
		0.49999999999999994, -0.49999999999999994, 2.0, 8.0, 27.0,
		-27.0, 1024.0, 3.0, 1e-300, -1e-300, 4.9e-324, -4.9e-324,
		1e300, -1e300, 1e-20, -1e-20, 1e-9, 0.25, 0.75, 0.9999999,
		-0.9999999, 1.0000001, 2.0000001, 709.0, -709.0, 710.0,
		-745.0, 4503599627370495.5, 4503599627370497.0,
		INFINITY, -INFINITY, NAN
	};
	static const struct {
		const char *name;
		fn1 mine, ref;
		long long ulp;
		double lo, hi;	/* range for random inputs */
	} fns[] = {
		{ "trunc", ns_trunc, trunc, 0, -1e17, 1e17 },
		{ "round", ns_round, round, 0, -1e17, 1e17 },
		{ "copysign", copysign_m, copysign_r, 0, -1e10, 1e10 },
		{ "signbit", signbit_m, signbit_r, 0, -1e10, 1e10 },
		{ "scalbn", scalbn_m, scalbn_r, 0, -1e10, 1e10 },
		{ "log2", ns_log2, log2, 2, 1e-300, 1e300 },
		{ "cbrt", ns_cbrt, cbrt, 2, -1e300, 1e300 },
		{ "expm1", ns_expm1, expm1, 2, -50.0, 50.0 },
		{ "log1p", ns_log1p, log1p, 2, -0.999, 1e10 },
		{ "asinh", ns_asinh, asinh, 2, -1e10, 1e10 },
		{ "acosh", ns_acosh, acosh, 2, 1.0, 1e10 },
		{ "atanh", ns_atanh, atanh, 2, -0.999999, 0.999999 },
	};
	unsigned long long seed = 0x2545F4914F6CDD1DULL;
	size_t f, i;
	int r;

	for (f = 0; f < sizeof fns / sizeof fns[0]; f++) {
		for (i = 0; i < sizeof special / sizeof special[0]; i++)
			check_fn(fns[f].name, fns[f].mine, fns[f].ref,
					special[i], fns[f].ulp);
		for (r = 0; r < 20000; r++) {
			double t, x;
			seed ^= seed << 13;
			seed ^= seed >> 7;
			seed ^= seed << 17;
			t = (double)(seed >> 11) / 9007199254740992.0;
			/* half the samples spread logarithmically, so small
			 * magnitudes get as much attention as large ones */
			if ((r & 1) && fns[f].lo > 0)
				x = fns[f].lo * pow(fns[f].hi / fns[f].lo, t);
			else
				x = fns[f].lo + (fns[f].hi - fns[f].lo) * t;
			if (r % 7 == 0)
				x /= 1e6;
			if (x < fns[f].lo || x > fns[f].hi)
				continue;
			check_fn(fns[f].name, fns[f].mine, fns[f].ref, x,
					fns[f].ulp);
		}
	}

	/* lrint: in long's range only (otherwise unspecified) */
	for (i = 0; i < sizeof special / sizeof special[0]; i++) {
		double x = special[i];
		if (isnan(x) || fabs(x) > 2e9)
			continue;
		check_fn("lrint", lrint_d, lrint_ref, x, 0);
	}
	{
		static const double halves[] = { 0.5, 1.5, 2.5, -0.5, -1.5,
			-2.5, 1e9 + 0.5, 3.4999999, -3.5 };
		for (i = 0; i < sizeof halves / sizeof halves[0]; i++)
			check_fn("lrint", lrint_d, lrint_ref, halves[i], 0);
	}

	/* exact answers JavaScript tests expect */
	checks += 4;
	if (ns_log2(8.0) != 3.0 || ns_log2(1024.0) != 10.0 ||
			ns_log2(0.125) != -3.0)
		report(__LINE__, "log2 powers of two", "inexact", "exact");
	if (ns_cbrt(27.0) != 3.0 || ns_cbrt(-8.0) != -2.0 ||
			ns_cbrt(1000.0) != 10.0)
		report(__LINE__, "cbrt perfect cubes", "inexact", "exact");
	if (ns_round(-0.4) != 0.0 || !signbit(ns_round(-0.4)))
		report(__LINE__, "round(-0.4)", "not -0", "-0");
	if (ns_round(0.49999999999999994) != 0.0)
		report(__LINE__, "round(0.49999999999999994)", "1", "0");
}

int main(void)
{
	test_snprintf();
	test_strto();
	test_u64_double();
	test_float_consts();
	test_math();

	printf("%d checks, %d failures\n", checks, failures);
	return failures != 0;
}
