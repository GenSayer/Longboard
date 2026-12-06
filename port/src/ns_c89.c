/*
 * ns_c89.c - implementations behind ns_c89.h.
 *
 * Strict C89.  Built on every target, including the gcc host build that
 * runs port/test/test_ns_c89.c.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>

#include "ns_c89.h"

NS_STATIC_ASSERT(sizeof(ns_int64) == 8, int64_is_8_bytes);
NS_STATIC_ASSERT(sizeof(ns_uint64) == 8, uint64_is_8_bytes);
NS_STATIC_ASSERT(sizeof(double) == 8, double_is_8_bytes);


/* ---- floating point ------------------------------------------------- */

static double bits_to_double(ns_uint64 bits)
{
	union {
		ns_uint64 u;
		double d;
	} v;

	v.u = bits;
	return v.d;
}

double ns_nan(void)
{
	/* Legacy MIPS (all NT-era MIPS) has the quiet bit inverted: the usual
	 * 0x7ff8... pattern is a signalling NaN there. */
#if defined(_M_MRX000) || (defined(__mips__) && !defined(__mips_nan2008))
	return bits_to_double(NS_U64C(0x7ff7ffffffffffff));
#else
	return bits_to_double(NS_U64C(0x7ff8000000000000));
#endif
}

double ns_inf(void)
{
	return bits_to_double(NS_U64C(0x7ff0000000000000));
}

#if defined(_MSC_VER) && defined(_M_IX86)
#include <float.h>
void ns_fpu_set_double_precision(void)
{
	_controlfp(_PC_53, _MCW_PC);
}
#else
void ns_fpu_set_double_precision(void)
{
}
#endif


/* ---- C99 math functions ---------------------------------------------- */

/*
 * These run on MSVC 4/6 too, whose comparisons get NaN wrong, so every
 * NaN or infinity is caught by bit pattern before an ordinary comparison
 * can see it.  The hyperbolics follow fdlibm's choice of formula for each
 * range; expm1 and log1p use Kahan's correction (Higham, "Accuracy and
 * Stability of Numerical Algorithms", 1.14.1), which needs only that
 * doubles round to double precision -- see ns_fpu_set_double_precision.
 */

#define NS_LN2 6.93147180559945286227e-01
#define NS_TWO_P28 268435456.0              /* 2^28 */
#define NS_TWO_M28 3.7252902984619140625e-09 /* 2^-28 */

static ns_uint64 double_bits(double d)
{
	union {
		double d;
		ns_uint64 u;
	} v;

	v.d = d;
	return v.u;
}

static int is_inf(double d)
{
	return (double_bits(d) & NS_U64C(0x7fffffffffffffff)) ==
		NS_U64C(0x7ff0000000000000);
}

double ns_copysign(double x, double y)
{
	ns_uint64 sign = NS_U64C(1) << 63;

	return bits_to_double((double_bits(x) & ~sign) | (double_bits(y) & sign));
}

int ns_signbit(double x)
{
	return (double_bits(x) >> 63) != 0;
}

double ns_scalbn(double x, int n)
{
	return ldexp(x, n);	/* FLT_RADIX is 2 everywhere this runs */
}

double ns_trunc(double x)
{
	double ip;

	if (ns_isnan(x) || is_inf(x))
		return x;
	modf(x, &ip);
	return ns_copysign(ip, x);	/* keep -0 for -0.5 < x <= -0 */
}

double ns_round(double x)
{
	double t;

	if (ns_isnan(x) || is_inf(x))
		return x;
	t = ns_trunc(x);
	/* x - t is exact; halfway cases go away from zero */
	if (fabs(x - t) >= 0.5)
		t += ns_signbit(x) ? -1.0 : 1.0;
	return ns_copysign(t, x);
}

long ns_lrint(double x)
{
	double t, d;

	if (ns_isnan(x) || is_inf(x))
		return LONG_MIN;	/* domain error: the value is unspecified */
	t = floor(x);
	d = x - t;		/* exact */
	/* round half to even, the default rounding mode */
	if (d > 0.5 || (d == 0.5 && fmod(t, 2.0) != 0.0))
		t += 1.0;
	return (long)t;
}

double ns_log2(double x)
{
	double m;
	int e;

	if (ns_isnan(x) || is_inf(x) || x <= 0.0)
		return log(x) / NS_LN2;	/* NaN, +inf, -inf for 0, NaN below */
	m = frexp(x, &e);	/* x = m * 2^e, 0.5 <= m < 1 */
	/* bring m into [sqrt(1/2), sqrt(2)) so log1p sees m - 1 (exact) near
	 * 0 and nothing cancels against e; powers of two give exactly e */
	if (m < 0.70710678118654752440) {
		m *= 2.0;
		e--;
	}
	return (double)e + ns_log1p(m - 1.0) / NS_LN2;
}

double ns_cbrt(double x)
{
	double a, y;

	if (ns_isnan(x) || is_inf(x) || x == 0.0)
		return x;
	a = fabs(x);
	if (a < 2.2250738585072014e-308) {
		/* denormal: scale by 2^54 so pow and the Newton step keep
		 * their precision, then undo with 2^-18 (the cube root) */
		a *= 18014398509481984.0;
		y = pow(a, 1.0 / 3.0);
		y -= (y * y * y - a) / (3.0 * y * y);
		return ns_copysign(y / 262144.0, x);
	}
	y = pow(a, 1.0 / 3.0);
	y -= (y * y * y - a) / (3.0 * y * y);	/* one Newton step */
	return ns_copysign(y, x);
}

double ns_expm1(double x)
{
	/* volatile: the correction needs u rounded to a double; MSVC 6 would
	 * otherwise keep exp()'s 80-bit x87 result and skip the rounding */
	volatile double u;

	if (ns_isnan(x))
		return x;
	if (is_inf(x))
		return ns_signbit(x) ? -1.0 : x;
	u = exp(x);
	if (x > 40.0)
		return u - 1.0;	/* the 1 is below u's last bit; the correction
				 * below would overflow near the top */
	if (u == 1.0)
		return x;	/* also keeps -0 */
	if (u - 1.0 == -1.0)
		return -1.0;
	return (u - 1.0) * x / log(u);
}

double ns_log1p(double x)
{
	volatile double u;	/* as in ns_expm1: must be a rounded double */

	if (ns_isnan(x))
		return x;
	if (is_inf(x))
		return ns_signbit(x) ? ns_nan() : x;
	u = 1.0 + x;
	if (u == 1.0)
		return x;	/* also keeps -0 */
	return log(u) * x / (u - 1.0);	/* -inf at x = -1, NaN below */
}

double ns_asinh(double x)
{
	double a, t, w;

	if (ns_isnan(x) || is_inf(x))
		return x;
	a = fabs(x);
	if (a < NS_TWO_M28)
		return x;
	if (a > NS_TWO_P28) {
		w = log(a) + NS_LN2;
	} else if (a > 2.0) {
		w = log(2.0 * a + 1.0 / (sqrt(a * a + 1.0) + a));
	} else {
		t = a * a;
		w = ns_log1p(a + t / (1.0 + sqrt(1.0 + t)));
	}
	return ns_copysign(w, x);
}

double ns_acosh(double x)
{
	double t;

	if (ns_isnan(x))
		return x;
	if (x < 1.0)
		return ns_nan();
	if (is_inf(x))
		return x;
	if (x > NS_TWO_P28)
		return log(x) + NS_LN2;
	if (x == 1.0)
		return 0.0;
	if (x > 2.0)
		return log(2.0 * x - 1.0 / (x + sqrt(x * x - 1.0)));
	t = x - 1.0;
	return ns_log1p(t + sqrt(2.0 * t + t * t));
}

double ns_atanh(double x)
{
	double a, t, w;

	if (ns_isnan(x))
		return x;
	a = fabs(x);
	if (a > 1.0)
		return ns_nan();
	if (a == 1.0)
		return ns_copysign(ns_inf(), x);
	if (a < NS_TWO_M28)
		return x;
	if (a < 0.5) {
		t = a + a;
		w = 0.5 * ns_log1p(t + t * a / (1.0 - a));
	} else {
		w = 0.5 * ns_log1p((a + a) / (1.0 - a));
	}
	return ns_copysign(w, x);
}

/* C99 float functions, through the double ones */
float ns_exp2f(float x)
{
	return (float)pow(2.0, (double)x);
}

float ns_log2f(float x)
{
	return (float)ns_log2((double)x);
}

/* C99: a NaN argument is ignored when the other is a number */
float ns_fminf(float x, float y)
{
	if (ns_isnan(x))
		return y;
	if (ns_isnan(y))
		return x;
	return x < y ? x : y;
}

float ns_fmaxf(float x, float y)
{
	if (ns_isnan(x))
		return y;
	if (ns_isnan(y))
		return x;
	return x > y ? x : y;
}


/* ---- snprintf ------------------------------------------------------- */

struct out {
	char *buf;
	size_t size;
	size_t len;
};

static void out_char(struct out *o, char c)
{
	if (o->len + 1 < o->size)
		o->buf[o->len] = c;
	o->len++;
}

static void out_mem(struct out *o, const char *s, size_t n)
{
	while (n-- > 0)
		out_char(o, *s++);
}

static void out_pad(struct out *o, char c, long n)
{
	while (n-- > 0)
		out_char(o, c);
}

enum length {
	LEN_NONE, LEN_HH, LEN_H, LEN_L, LEN_LL, LEN_J, LEN_Z, LEN_T,
	LEN_BIGL, LEN_I32, LEN_I64, LEN_PTR
};

struct spec {
	int left, plus, space, alt, zero;
	long width;
	long prec;		/* -1 when not given */
	enum length len;
	char conv;
};

static ns_int64 arg_signed(va_list *ap, enum length len)
{
	switch (len) {
	case LEN_HH: return (signed char)va_arg(*ap, int);
	case LEN_H: return (short)va_arg(*ap, int);
	case LEN_L: return va_arg(*ap, long);
	case LEN_LL:
	case LEN_J:
	case LEN_I64: return va_arg(*ap, ns_int64);
	case LEN_Z:
	case LEN_T:
	case LEN_PTR:
		if (sizeof(ptrdiff_t) == sizeof(ns_int64))
			return va_arg(*ap, ns_int64);
		return va_arg(*ap, long);
	default: return va_arg(*ap, int);
	}
}

static ns_uint64 arg_unsigned(va_list *ap, enum length len)
{
	switch (len) {
	case LEN_HH: return (unsigned char)va_arg(*ap, unsigned int);
	case LEN_H: return (unsigned short)va_arg(*ap, unsigned int);
	case LEN_L: return va_arg(*ap, unsigned long);
	case LEN_LL:
	case LEN_J:
	case LEN_I64: return va_arg(*ap, ns_uint64);
	case LEN_Z:
	case LEN_T:
	case LEN_PTR:
		if (sizeof(size_t) == sizeof(ns_uint64))
			return va_arg(*ap, ns_uint64);
		return va_arg(*ap, unsigned long);
	default: return va_arg(*ap, unsigned int);
	}
}

static void fmt_integer(struct out *o, const struct spec *sp,
		ns_uint64 mag, int negative)
{
	char digits[72];
	const char *set = (sp->conv == 'X') ? "0123456789ABCDEF"
			: "0123456789abcdef";
	unsigned int base = 10;
	int ndig = 0;
	char sign = 0;
	const char *prefix = "";
	long zeros, total;

	if (sp->conv == 'o')
		base = 8;
	else if (sp->conv == 'x' || sp->conv == 'X' || sp->conv == 'p')
		base = 16;

	while (mag != 0) {
		digits[ndig++] = set[(unsigned int)(mag % base)];
		mag /= base;
	}

	if (negative)
		sign = '-';
	else if (sp->plus && (sp->conv == 'd' || sp->conv == 'i'))
		sign = '+';
	else if (sp->space && (sp->conv == 'd' || sp->conv == 'i'))
		sign = ' ';

	if (ndig != 0 || sp->conv == 'p') {
		if (sp->conv == 'p' || (sp->alt && base == 16))
			prefix = (sp->conv == 'X') ? "0X" : "0x";
	}

	/* precision is the minimum digit count; default 1, and an explicit
	 * zero precision prints nothing for a zero value */
	zeros = (sp->prec < 0 ? 1 : sp->prec) - ndig;
	if (zeros < 0)
		zeros = 0;
	if (sp->alt && base == 8 && zeros == 0 &&
			(ndig == 0 || digits[ndig - 1] != '0'))
		zeros = 1;

	total = (sign ? 1 : 0) + (long)strlen(prefix) + zeros + ndig;

	if (sp->width > total && !sp->left &&
			!(sp->zero && sp->prec < 0))
		out_pad(o, ' ', sp->width - total);
	if (sign)
		out_char(o, sign);
	out_mem(o, prefix, strlen(prefix));
	if (sp->width > total && !sp->left && sp->zero && sp->prec < 0)
		out_pad(o, '0', sp->width - total);
	out_pad(o, '0', zeros);
	while (ndig > 0)
		out_char(o, digits[--ndig]);
	if (sp->width > total && sp->left)
		out_pad(o, ' ', sp->width - total);
}

static void fmt_string(struct out *o, const struct spec *sp,
		const char *s, size_t n)
{
	long pad = sp->width - (long)n;

	if (pad > 0 && !sp->left)
		out_pad(o, ' ', pad);
	out_mem(o, s, n);
	if (pad > 0 && sp->left)
		out_pad(o, ' ', pad);
}

/* Floating point goes to the C library's sprintf, one conversion at a
 * time.  Precision is capped so the result always fits the scratch
 * buffer (DBL_MAX in %f is 309 digits); width is applied here. */
static void fmt_float(struct out *o, const struct spec *sp, va_list *ap)
{
	char spec[16];
	char tmp[512];
	char *p = spec;
	long prec = sp->prec > 100 ? 100 : sp->prec;
	long n;

	*p++ = '%';
	if (sp->plus) *p++ = '+';
	if (sp->space) *p++ = ' ';
	if (sp->alt) *p++ = '#';
	if (prec >= 0) {
		*p++ = '.';
		*p++ = '*';
	}
	if (sp->len == LEN_BIGL)
		*p++ = 'L';
	*p++ = sp->conv;
	*p = '\0';

	if (sp->len == LEN_BIGL) {
		long double v = va_arg(*ap, long double);
		if (prec >= 0)
			sprintf(tmp, spec, (int)prec, v);
		else
			sprintf(tmp, spec, v);
	} else {
		double v = va_arg(*ap, double);
		if (prec >= 0)
			sprintf(tmp, spec, (int)prec, v);
		else
			sprintf(tmp, spec, v);
	}

	/* MSVC's CRT always writes three exponent digits (1e+004); C99 asks
	 * for at least two.  Drop leading exponent zeros down to two. */
	if (sp->conv != 'a' && sp->conv != 'A') {
		char *e = strchr(tmp, 'e');
		if (e == NULL)
			e = strchr(tmp, 'E');
		if (e != NULL && (e[1] == '+' || e[1] == '-')) {
			char *d = e + 2;
			while (d[0] == '0' && strlen(d) > 2)
				memmove(d, d + 1, strlen(d));
		}
	}

	n = (long)strlen(tmp);
	if (sp->width > n && !sp->left && sp->zero &&
			tmp[n - 1] >= '0' && tmp[n - 1] <= '9') {
		/* zero padding goes after any sign */
		const char *t = tmp;
		if (*t == '-' || *t == '+' || *t == ' ')
			out_char(o, *t++);
		out_pad(o, '0', sp->width - n);
		out_mem(o, t, strlen(t));
	} else {
		fmt_string(o, sp, tmp, (size_t)n);
	}
}

static const char *parse_spec(const char *f, struct spec *sp, va_list *ap)
{
	sp->left = sp->plus = sp->space = sp->alt = sp->zero = 0;
	sp->width = 0;
	sp->prec = -1;
	sp->len = LEN_NONE;

	for (;; f++) {
		if (*f == '-') sp->left = 1;
		else if (*f == '+') sp->plus = 1;
		else if (*f == ' ') sp->space = 1;
		else if (*f == '#') sp->alt = 1;
		else if (*f == '0') sp->zero = 1;
		else break;
	}

	if (*f == '*') {
		int w = va_arg(*ap, int);
		if (w < 0) {
			sp->left = 1;
			w = -w;
		}
		sp->width = w;
		f++;
	} else {
		while (*f >= '0' && *f <= '9')
			sp->width = sp->width * 10 + (*f++ - '0');
	}

	if (*f == '.') {
		f++;
		sp->prec = 0;
		if (*f == '*') {
			int pr = va_arg(*ap, int);
			sp->prec = pr < 0 ? -1 : pr;
			f++;
		} else {
			while (*f >= '0' && *f <= '9')
				sp->prec = sp->prec * 10 + (*f++ - '0');
		}
	}

	switch (*f) {
	case 'h':
		if (f[1] == 'h') { sp->len = LEN_HH; f += 2; }
		else { sp->len = LEN_H; f++; }
		break;
	case 'l':
		if (f[1] == 'l') { sp->len = LEN_LL; f += 2; }
		else { sp->len = LEN_L; f++; }
		break;
	case 'j': sp->len = LEN_J; f++; break;
	case 'z': sp->len = LEN_Z; f++; break;
	case 't': sp->len = LEN_T; f++; break;
	case 'L': sp->len = LEN_BIGL; f++; break;
	case 'I':
		if (f[1] == '6' && f[2] == '4') { sp->len = LEN_I64; f += 3; }
		else if (f[1] == '3' && f[2] == '2') { sp->len = LEN_I32; f += 3; }
		else { sp->len = LEN_PTR; f++; }
		break;
	default:
		break;
	}

	sp->conv = *f;
	return f;
}

int ns_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap_in)
{
	struct out o;
	struct spec sp;
	va_list ap;
	const char *f;

	o.buf = buf;
	o.size = size;
	o.len = 0;

	va_copy(ap, ap_in);

	for (f = fmt; *f != '\0'; f++) {
		if (*f != '%') {
			out_char(&o, *f);
			continue;
		}

		f = parse_spec(f + 1, &sp, &ap);

		switch (sp.conv) {
		case 'd':
		case 'i': {
			ns_int64 v = arg_signed(&ap, sp.len);
			ns_uint64 mag = v < 0 ? (ns_uint64)0 - (ns_uint64)v
					: (ns_uint64)v;
			fmt_integer(&o, &sp, mag, v < 0);
			break;
		}
		case 'u':
		case 'o':
		case 'x':
		case 'X':
			fmt_integer(&o, &sp, arg_unsigned(&ap, sp.len), 0);
			break;
		case 'p': {
			void *v = va_arg(ap, void *);
			sp.prec = -1;
			fmt_integer(&o, &sp, (ns_uint64)(size_t)v, 0);
			break;
		}
		case 'c': {
			char c = (char)va_arg(ap, int);
			fmt_string(&o, &sp, &c, 1);
			break;
		}
		case 's': {
			const char *s = va_arg(ap, const char *);
			size_t n = 0;
			if (s == NULL)
				s = "(null)";
			while (s[n] != '\0' && (sp.prec < 0 || (long)n < sp.prec))
				n++;
			fmt_string(&o, &sp, s, n);
			break;
		}
		case 'f':
		case 'F':
		case 'e':
		case 'E':
		case 'g':
		case 'G':
		case 'a':
		case 'A':
			fmt_float(&o, &sp, &ap);
			break;
		case 'n':
			switch (sp.len) {
			case LEN_HH: *va_arg(ap, signed char *) = (signed char)o.len; break;
			case LEN_H: *va_arg(ap, short *) = (short)o.len; break;
			case LEN_L: *va_arg(ap, long *) = (long)o.len; break;
			case LEN_LL:
			case LEN_J:
			case LEN_I64: *va_arg(ap, ns_int64 *) = (ns_int64)o.len; break;
			default: *va_arg(ap, int *) = (int)o.len; break;
			}
			break;
		case '%':
			out_char(&o, '%');
			break;
		case '\0':
			/* format ended inside a conversion */
			f--;
			break;
		default:
			out_char(&o, '%');
			out_char(&o, sp.conv);
			break;
		}
	}

	va_end(ap);

	if (size > 0)
		buf[o.len < size ? o.len : size - 1] = '\0';

	if (o.len > (size_t)INT_MAX)
		return -1;
	return (int)o.len;
}

char *ns_strdup(const char *s)
{
	char *d;
	size_t len;

	if (s == NULL)
		return NULL;
	len = strlen(s) + 1;
	d = malloc(len);
	if (d != NULL)
		memcpy(d, s, len);
	return d;
}

int ns_snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int r;

	va_start(ap, fmt);
	r = ns_vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return r;
}


/* ---- strtoll / strtoull --------------------------------------------- */

/* Parses the magnitude; sign, overflow and end position are reported
 * separately so both entry points can apply their own limits. */
static ns_uint64 parse_u64(const char *nptr, char **endptr, int base,
		int *negative, int *overflow)
{
	const char *s = nptr;
	ns_uint64 acc = 0;
	ns_uint64 cutoff;
	int cutlim;
	int any = 0;

	*negative = 0;
	*overflow = 0;

	while (isspace((unsigned char)*s))
		s++;
	if (*s == '-') {
		*negative = 1;
		s++;
	} else if (*s == '+') {
		s++;
	}

	if ((base == 0 || base == 16) && s[0] == '0' &&
			(s[1] == 'x' || s[1] == 'X') &&
			isxdigit((unsigned char)s[2])) {
		s += 2;
		base = 16;
	} else if (base == 0) {
		base = (s[0] == '0') ? 8 : 10;
	}

	if (base < 2 || base > 36) {
		errno = EINVAL;
		if (endptr != NULL)
			*endptr = (char *)nptr;
		return 0;
	}

	cutoff = NS_UINT64_MAX / (unsigned int)base;
	cutlim = (int)(NS_UINT64_MAX % (unsigned int)base);

	for (;; s++) {
		int c = (unsigned char)*s;
		int d;

		if (c >= '0' && c <= '9')
			d = c - '0';
		else if (c >= 'a' && c <= 'z')
			d = c - 'a' + 10;
		else if (c >= 'A' && c <= 'Z')
			d = c - 'A' + 10;
		else
			break;
		if (d >= base)
			break;

		any = 1;
		if (*overflow)
			continue;
		if (acc > cutoff || (acc == cutoff && d > cutlim)) {
			*overflow = 1;
			continue;
		}
		acc = acc * (unsigned int)base + (unsigned int)d;
	}

	if (endptr != NULL)
		*endptr = (char *)(any ? s : nptr);
	if (!any)
		*negative = 0;
	return acc;
}

ns_uint64 ns_strtoull(const char *nptr, char **endptr, int base)
{
	int negative, overflow;
	ns_uint64 v = parse_u64(nptr, endptr, base, &negative, &overflow);

	if (overflow) {
		errno = ERANGE;
		return NS_UINT64_MAX;
	}
	return negative ? (ns_uint64)0 - v : v;
}

ns_int64 ns_strtoll(const char *nptr, char **endptr, int base)
{
	int negative, overflow;
	ns_uint64 v = parse_u64(nptr, endptr, base, &negative, &overflow);
	const ns_uint64 limit = (ns_uint64)NS_INT64_MAX;

	if (!negative) {
		if (overflow || v > limit) {
			errno = ERANGE;
			return NS_INT64_MAX;
		}
		return (ns_int64)v;
	}

	if (overflow || v > limit + 1) {
		errno = ERANGE;
		return NS_INT64_MIN;
	}
	if (v == limit + 1)
		return NS_INT64_MIN;
	return -(ns_int64)v;
}

/*
 * The float functions ns_c89.h renames for Visual C++ before 2005 (see
 * there): the double functions, rounded back to float.  Defined on every
 * CPU, so nothing depends on which ones the old C libraries have (PPC's
 * has none).
 */
#if defined(_MSC_VER) && (NS_CRT_VER < 1400) && !defined(__cplusplus)
float ns_c89_acosf(float x) { return (float)acos((double)x); }
float ns_c89_asinf(float x) { return (float)asin((double)x); }
float ns_c89_atanf(float x) { return (float)atan((double)x); }
float ns_c89_atan2f(float y, float x)
{
	return (float)atan2((double)y, (double)x);
}
float ns_c89_ceilf(float x) { return (float)ceil((double)x); }
float ns_c89_cosf(float x) { return (float)cos((double)x); }
float ns_c89_expf(float x) { return (float)exp((double)x); }
/* Clears the sign bit rather than calling fabs, which on x86 saves and
   restores the x87 control word every time (jxldec spent over half a lossy
   decode in it before inlining its own). */
float ns_c89_fabsf(float x)
{
	unsigned int b;

	memcpy(&b, &x, sizeof(b));
	b &= 0x7fffffffU;
	memcpy(&x, &b, sizeof(x));
	return x;
}
float ns_c89_floorf(float x) { return (float)floor((double)x); }
float ns_c89_fmodf(float x, float y)
{
	return (float)fmod((double)x, (double)y);
}
float ns_c89_logf(float x) { return (float)log((double)x); }
float ns_c89_log10f(float x) { return (float)log10((double)x); }
float ns_c89_modff(float x, float *ip)
{
	double whole;
	double fraction = modf((double)x, &whole);

	*ip = (float)whole;
	return (float)fraction;
}
float ns_c89_powf(float x, float y)
{
	return (float)pow((double)x, (double)y);
}
float ns_c89_sinf(float x) { return (float)sin((double)x); }
float ns_c89_sqrtf(float x) { return (float)sqrt((double)x); }
float ns_c89_tanf(float x) { return (float)tan((double)x); }
#endif
