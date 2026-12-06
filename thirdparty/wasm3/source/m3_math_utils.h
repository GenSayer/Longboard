/* */
/*  m3_math_utils.h */
/* */
/*  Created by Volodymyr Shymanksyy on 8/10/19. */
/*  Copyright © 2019 Volodymyr Shymanskyy. All rights reserved. */
/* */

#ifndef m3_math_utils_h
#define m3_math_utils_h

#include "m3_core.h"

#include <limits.h>

/* netsurf-win9x port: __popcnt is the POPCNT instruction, which no CPU that runs */
/* Windows 9x or NT 3.51 has, and intrin.h only exists from Visual C++ 2005. So */
/* MSVC gets the portable versions below (TinyCC's) unless a build opts in to */
/* the instructions with d_m3UseBitIntrinsics. */
#if defined(M3_COMPILER_MSVC) && defined(d_m3UseBitIntrinsics) && _MSC_VER >= 1400 && (!defined(NS_CRT_VER) || NS_CRT_VER >= 1400)
#  define M3_MSVC_BIT_INTRINSICS 1
#endif

#if defined(M3_MSVC_BIT_INTRINSICS)

#  include <intrin.h>

#  define __builtin_popcount    __popcnt

static inline
int __builtin_ctz (uint32_t x)
{
    unsigned long ret;
    _BitScanForward(&ret, x);
    return (int)ret;
}

static inline
int __builtin_clz (uint32_t x)
{
    unsigned long ret;
    _BitScanReverse(&ret, x);
    return (int)(31 ^ ret);
}


#  ifdef _WIN64

#    define __builtin_popcountll  __popcnt64

static inline
int __builtin_ctzll (uint64_t value)
{
    unsigned long ret;
    _BitScanForward64(&ret, value);
    return (int)ret;
}

static inline
int __builtin_clzll (uint64_t value)
{
    unsigned long ret;
    _BitScanReverse64(&ret, value);
    return (int)(63 ^ ret);
}

#  else /* _WIN64 */

#    define __builtin_popcountll(x)  (__popcnt((x) & 0xFFFFFFFF) + __popcnt((x) >> 32))

static inline
int __builtin_ctzll (uint64_t value)
{
    /*if (value == 0) return 64; // Note: ctz(0) result is undefined anyway */
    uint32_t msh = (uint32_t)(value >> 32);
    uint32_t lsh = (uint32_t)(value & 0xFFFFFFFF);
    if (lsh != 0) {
        return __builtin_ctz(lsh);
    }
    return 32 + __builtin_ctz(msh);
}

static inline
int __builtin_clzll (uint64_t value)
{
    /*if (value == 0) return 64; // Note: clz(0) result is undefined anyway */
    uint32_t msh = (uint32_t)(value >> 32);
    uint32_t lsh = (uint32_t)(value & 0xFFFFFFFF);
    if (msh != 0) {
        return __builtin_clz(msh);
    }
    return 32 + __builtin_clz(lsh);
}

#  endif /* _WIN64 */

#endif /* defined(M3_MSVC_BIT_INTRINSICS) */

#if defined(M3_COMPILER_TCC) || (defined(M3_COMPILER_MSVC) && !defined(M3_MSVC_BIT_INTRINSICS))

/* TinyCC provides none of the bit-counting builtins the interpreter uses */

static inline
int __builtin_popcount (uint32_t x)
{
    x = x - ((x >> 1) & 0x55555555u);
    x = (x & 0x33333333u) + ((x >> 2) & 0x33333333u);
    x = (x + (x >> 4)) & 0x0f0f0f0fu;
    return (int)((x * 0x01010101u) >> 24);
}

static inline
int __builtin_ctz (uint32_t x)
{
    /*if (x == 0) return 32; // Note: ctz(0) result is undefined anyway */
    return __builtin_popcount((x & (~x + 1u)) - 1);
}

static inline
int __builtin_clz (uint32_t x)
{
    /*if (x == 0) return 32; // Note: clz(0) result is undefined anyway */
    x |= x >> 1;
    x |= x >> 2;
    x |= x >> 4;
    x |= x >> 8;
    x |= x >> 16;
    return 32 - __builtin_popcount(x);
}

static inline
int __builtin_popcountll (uint64_t value)
{
    return __builtin_popcount((uint32_t)(value & 0xFFFFFFFF)) +
           __builtin_popcount((uint32_t)(value >> 32));
}

static inline
int __builtin_ctzll (uint64_t value)
{
    uint32_t msh = (uint32_t)(value >> 32);
    uint32_t lsh = (uint32_t)(value & 0xFFFFFFFF);
    if (lsh != 0) {
        return __builtin_ctz(lsh);
    }
    return 32 + __builtin_ctz(msh);
}

static inline
int __builtin_clzll (uint64_t value)
{
    uint32_t msh = (uint32_t)(value >> 32);
    uint32_t lsh = (uint32_t)(value & 0xFFFFFFFF);
    if (msh != 0) {
        return __builtin_clz(msh);
    }
    return 32 + __builtin_clz(lsh);
}


/* TinyCC compiles -x on floats as an arithmetic negation, which quiets signaling */
/* NaNs; f32.neg/f64.neg must only flip the sign bit and leave the payload alone */

static inline
f32 m3_negf (f32 x)
{
    u32 bits;
    memcpy(&bits, &x, sizeof(bits));
    bits ^= 0x80000000u;
    memcpy(&x, &bits, sizeof(x));
    return x;
}

static inline
f64 m3_neg (f64 x)
{
    u64 bits;
    memcpy(&bits, &x, sizeof(bits));
    bits ^= M3_U64C(0x8000000000000000);
    memcpy(&x, &bits, sizeof(x));
    return x;
}

#endif /* defined(M3_COMPILER_TCC) || MSVC without the intrinsics */

#if defined(__AVR__)

static inline
float rintf (float arg)
{
    union {
        float    f;
        uint32_t i;
    } u;
    u.f = arg;
    uint32_t ux = u.i & 0x7FFFFFFF;
    if (M3_UNLIKELY(ux == 0 || ux > 0x5A000000)) {
        return arg;
    }
    return (float)lrint(arg);
}

static inline
double rint (double arg)
{
    union {
        double   f;
        uint32_t i[2];
    } u;
    u.f = arg;
    uint32_t ux = u.i[1] & 0x7FFFFFFF;
    if (M3_UNLIKELY((ux == 0 && u.i[0] == 0) || ux > 0x433FFFFF)) {
        return arg;
    }
    return (double)lrint(arg);
}

static inline
uint64_t strtoull (const char* str, char** endptr, int base)
{
    uint64_t    result = 0;
    const char* p = str;

    while (*p == ' ' || *p == '\t') {
        p++;
    }

    if (base == 0) {
        if (*p == '0' && (*(p + 1) == 'x' || *(p + 1) == 'X')) {
            base = 16;
            p += 2;
        } else if (*p == '0') {
            base = 8;
            p++;
        } else {
            base = 10;
        }
    } else if (base == 16 && *p == '0' && (*(p + 1) == 'x' || *(p + 1) == 'X')) {
        p += 2;
    }

    while (*p) {
        int digit;
        if (*p >= '0' && *p <= '9') {
            digit = *p - '0';
        } else if (*p >= 'a' && *p <= 'f') {
            digit = *p - 'a' + 10;
        } else if (*p >= 'A' && *p <= 'F') {
            digit = *p - 'A' + 10;
        } else {
            break;
        }
        if (digit >= base) {
            break;
        }
        result = result * base + digit;
        p++;
    }

    if (endptr) {
        *endptr = (char*)p;
    }
    return result;
}

#endif

/*
 * Rotr, Rotl
 */

static inline
u32 rotl32 (u32 n, unsigned c)
{
    const unsigned mask = CHAR_BIT * sizeof(n) - 1;
    c &= mask & 31;
    return (n << c) | (n >> ((32 - c) & mask));
}

static inline
u32 rotr32 (u32 n, unsigned c)
{
    const unsigned mask = CHAR_BIT * sizeof(n) - 1;
    c &= mask & 31;
    return (n >> c) | (n << ((32 - c) & mask));
}

static inline
u64 rotl64 (u64 n, u64 c)
{
    const unsigned mask = CHAR_BIT * sizeof(n) - 1;
    c &= mask & 63;
    return (n << c) | (n >> ((64 - c) & mask));
}

static inline
u64 rotr64 (u64 n, u64 c)
{
    const unsigned mask = CHAR_BIT * sizeof(n) - 1;
    c &= mask & 63;
    return (n >> c) | (n << ((64 - c) & mask));
}

/*
 * Wide multiply: the full 128-bit product of two 64-bit integers, as its low
 * half returned and its high half written through o_high
 */

static inline
u64 mul_wide_u64 (u64 a, u64 b, u64* o_high)
{
#if defined(__SIZEOF_INT128__) && (UINTPTR_MAX > UINT32_MAX || defined(__wasm_wide_arithmetic__))
    /* a 64-bit target multiplies into a register pair in one instruction. A 32-bit */
    /* one that has the type anyway, wasm32 among them, would make a library call, */
    /* unless the target itself provides wide arithmetic instructions. */
    unsigned __int128 product = (unsigned __int128)a * b;

    *o_high = (u64)(product >> 64);
    return (u64)product;
#else
    /* four 32 x 32 partial products of the halves, a1:a0 times b1:b0. The middle */
    /* column collects the carry out of the low one and the low halves of the two */
    /* cross terms, at most 3 * (2^32 - 1). */
    u64 a0 = (u32)a, a1 = a >> 32;
    u64 b0 = (u32)b, b1 = b >> 32;

    u64 ll = a0 * b0;
    u64 lh = a0 * b1;
    u64 hl = a1 * b0;
    u64 hh = a1 * b1;

    u64 middle = (ll >> 32) + (u32)lh + (u32)hl;

    *o_high = hh + (lh >> 32) + (hl >> 32) + (middle >> 32);
    return (middle << 32) | (u32)ll;
#endif
}

/* A negative factor reads 2^64 too large as unsigned, which puts 2^64 times the */
/* other factor too much into the product - one other factor too much in the high */
/* half, which is where it is taken back out */
static inline
u64 mul_wide_i64 (i64 a, i64 b, u64* o_high)
{
    u64 low = mul_wide_u64((u64)a, (u64)b, o_high);

    if (a < 0) {
        *o_high -= (u64)b;
    }
    if (b < 0) {
        *o_high -= (u64)a;
    }

    return low;
}

/*
 * Integer Div, Rem
 */

#define OP_DIV_U(RES, A, B)                                         \
    if (M3_UNLIKELY(B == 0)) newTrap (m3Err_trapDivisionByZero);    \
    RES = A / B;

#define OP_REM_U(RES, A, B)                                         \
    if (M3_UNLIKELY(B == 0)) newTrap (m3Err_trapDivisionByZero);    \
    RES = A % B;

/* 2's complement detection */
#if (INT_MIN != -INT_MAX)

#  define OP_DIV_S(RES, A, B, TYPE_MIN)                             \
      if (M3_UNLIKELY(B == 0)) newTrap (m3Err_trapDivisionByZero);  \
      if (M3_UNLIKELY(B == -1 and A == TYPE_MIN)) {                 \
          newTrap (m3Err_trapIntegerOverflow);                      \
      }                                                             \
      RES = A / B;

#  define OP_REM_S(RES, A, B, TYPE_MIN)                             \
      if (M3_UNLIKELY(B == 0)) newTrap (m3Err_trapDivisionByZero);  \
      if (M3_UNLIKELY(B == -1 and A == TYPE_MIN)) RES = 0;          \
      else RES = A % B;

#else

#  define OP_DIV_S(RES, A, B, TYPE_MIN) OP_DIV_U(RES, A, B)
#  define OP_REM_S(RES, A, B, TYPE_MIN) OP_REM_U(RES, A, B)

#endif

/*
 * netsurf-win9x port: Visual C++ before .NET 2002 (MSVC 4.x, 6) lacks the C99
 * float functions the operations name (rint, rintf, truncf, copysignf), rejects
 * unsigned __int64 -> double (C2520), and converts double -> unsigned __int64
 * through the signed conversion, which is wrong from 2^63 up.  Its x87
 * comparisons also get NaN operands wrong (see ns_c89.h), so these helpers
 * test for NaN by bit pattern before comparing.  The port's ns_c89.h, which
 * is force-included in that build, already maps trunc, copysign, floorf,
 * ceilf, sqrtf and fabsf.  The .NET 2003 (13.10) libraries of the IA64 and
 * AMD64 Platform SDK compilers still lack the four float functions, so they
 * take this path too (the other workarounds are correct there, if slower).
 */
#if defined(_MSC_VER) && (_MSC_VER < 1400 || NS_CRT_VER < 1400)
#  define M3_MSVC_OLD 1
#endif

#if defined(M3_MSVC_OLD) && d_m3HasFloat

#  include <math.h>

static inline
int m3_isnan_f64 (f64 x)
{
    u64 bits;
    memcpy(&bits, &x, sizeof(bits));
    return (bits & M3_U64C(0x7ff0000000000000)) == M3_U64C(0x7ff0000000000000) and
           (bits & M3_U64C(0x000fffffffffffff)) != 0;
}

/* round to nearest, ties to even, without leaning on the FPU's precision */
/* control (the 2^52 trick double-rounds at the x87's default 64-bit mantissa) */
static inline
f64 m3_rint (f64 x)
{
    f64 a, f, d;
    if (m3_isnan_f64(x)) {
        return x;
    }
    a = fabs(x);
    if (a >= 4503599627370496.0) {      /* 2^52 and up, and infinity: integral */
        return x;
    }
    f = floor(a);
    d = a - f;                          /* exact */
    if (d > 0.5 or (d == 0.5 and (f - 2.0 * floor(f * 0.5)) != 0.0)) {
        f += 1.0;
    }
    return copysign(f, x);              /* -0.4 -> -0 */
}

static inline
f32 m3_rintf (f32 x)
{
    return (f32)m3_rint((f64)x);        /* the result is a float again: exact */
}

static inline
f32 m3_truncf (f32 x)
{
    return (f32)trunc((f64)x);
}

/* bitwise, as the spec defines f32.copysign */
static inline
f32 m3_copysignf (f32 x, f32 y)
{
    u32 bx, by;
    memcpy(&bx, &x, sizeof(bx));
    memcpy(&by, &y, sizeof(by));
    bx = (bx & 0x7fffffffu) | (by & 0x80000000u);
    memcpy(&x, &bx, sizeof(x));
    return x;
}

#  define rint(X)           m3_rint(X)
#  define rintf(X)          m3_rintf(X)
#  define truncf(X)         m3_truncf(X)
#  define copysignf(X, Y)   m3_copysignf(X, Y)

/* u64 -> float: halve with the low bit kept sticky, so the one rounding the */
/* signed conversion does matches a direct one, then double back (exact) */
static inline
f64 m3_u64_to_f64 (u64 v)
{
    if ((i64)v >= 0) {
        return (f64)(i64)v;
    }
    return 2.0 * (f64)(i64)((v >> 1) | (v & 1));
}

static inline
f32 m3_u64_to_f32 (u64 v)
{
    if ((i64)v >= 0) {
        return (f32)(i64)v;
    }
    return 2.0f * (f32)(i64)((v >> 1) | (v & 1));
}

/* float -> u64 for a value already range-checked to [0, 2^64) */
static inline
u64 m3_f64_to_u64 (f64 d)
{
    if (d >= 9223372036854775808.0) {
        return (u64)(i64)(d - 9223372036854775808.0) + (M3_U64C(1) << 63);
    }
    return (u64)(i64)d;
}

#  define M3_U64_TO_F64(V)  m3_u64_to_f64(V)
#  define M3_U64_TO_F32(V)  m3_u64_to_f32(V)
#  define M3_F_TO_U64(D)    m3_f64_to_u64((f64)(D))

#else

#  define M3_U64_TO_F64(V)  ((f64)(V))
#  define M3_U64_TO_F32(V)  ((f32)(V))
#  define M3_F_TO_U64(D)    ((u64)(D))

#endif /* M3_MSVC_OLD && d_m3HasFloat */

/*
 * Trunc
 */

#define OP_TRUNC_CV(RES, A, CVT, RMIN, RMAX)                 \
    if (M3_UNLIKELY(isnan(A))) {                            \
        newTrap (m3Err_trapIntegerConversion);              \
    }                                                       \
    if (M3_UNLIKELY(A <= RMIN or A >= RMAX)) {              \
        newTrap (m3Err_trapIntegerOverflow);                \
    }                                                       \
    RES = CVT(A);
#define OP_TRUNC(RES, A, TYPE, RMIN, RMAX)  OP_TRUNC_CV(RES, A, (TYPE), RMIN, RMAX)


#define OP_I32_TRUNC_F32(RES, A)    OP_TRUNC(RES, A, i32, -2147483904.0f, 2147483648.0f)
#define OP_U32_TRUNC_F32(RES, A)    OP_TRUNC(RES, A, u32,          -1.0f, 4294967296.0f)
#define OP_I32_TRUNC_F64(RES, A)    OP_TRUNC(RES, A, i32, -2147483649.0 , 2147483648.0 )
#define OP_U32_TRUNC_F64(RES, A)    OP_TRUNC(RES, A, u32,          -1.0 , 4294967296.0 )

#define OP_I64_TRUNC_F32(RES, A)    OP_TRUNC(RES, A, i64, -9223373136366403584.0f,  9223372036854775808.0f)
#define OP_U64_TRUNC_F32(RES, A)    OP_TRUNC_CV(RES, A, M3_F_TO_U64,                   -1.0f, 18446744073709551616.0f)
#define OP_I64_TRUNC_F64(RES, A)    OP_TRUNC(RES, A, i64, -9223372036854777856.0 ,  9223372036854775808.0 )
#define OP_U64_TRUNC_F64(RES, A)    OP_TRUNC_CV(RES, A, M3_F_TO_U64,                   -1.0 , 18446744073709551616.0 )

#define OP_TRUNC_SAT_CV(RES, A, CVT, RMIN, RMAX, IMIN, IMAX) \
    if (M3_UNLIKELY(isnan(A))) {                            \
        RES = 0;                                            \
    } else if (M3_UNLIKELY(A <= RMIN)) {                    \
        RES = IMIN;                                         \
    } else if (M3_UNLIKELY(A >= RMAX)) {                    \
        RES = IMAX;                                         \
    } else {                                                \
        RES = CVT(A);                                       \
    }
#define OP_TRUNC_SAT(RES, A, TYPE, RMIN, RMAX, IMIN, IMAX)  OP_TRUNC_SAT_CV(RES, A, (TYPE), RMIN, RMAX, IMIN, IMAX)

#define OP_I32_TRUNC_SAT_F32(RES, A)    OP_TRUNC_SAT(RES, A, i32, -2147483904.0f, 2147483648.0f,   INT32_MIN,  INT32_MAX)
#define OP_U32_TRUNC_SAT_F32(RES, A)    OP_TRUNC_SAT(RES, A, u32,          -1.0f, 4294967296.0f,         0UL, UINT32_MAX)
#define OP_I32_TRUNC_SAT_F64(RES, A)    OP_TRUNC_SAT(RES, A, i32, -2147483649.0 , 2147483648.0,    INT32_MIN,  INT32_MAX)
#define OP_U32_TRUNC_SAT_F64(RES, A)    OP_TRUNC_SAT(RES, A, u32,          -1.0 , 4294967296.0,          0UL, UINT32_MAX)

#define OP_I64_TRUNC_SAT_F32(RES, A)    OP_TRUNC_SAT(RES, A, i64, -9223373136366403584.0f,  9223372036854775808.0f, INT64_MIN,  INT64_MAX)
#define OP_U64_TRUNC_SAT_F32(RES, A)    OP_TRUNC_SAT_CV(RES, A, M3_F_TO_U64,                   -1.0f, 18446744073709551616.0f,      M3_U64C(0), UINT64_MAX)
#define OP_I64_TRUNC_SAT_F64(RES, A)    OP_TRUNC_SAT(RES, A, i64, -9223372036854777856.0 ,  9223372036854775808.0,  INT64_MIN,  INT64_MAX)
#define OP_U64_TRUNC_SAT_F64(RES, A)    OP_TRUNC_SAT_CV(RES, A, M3_F_TO_U64,                   -1.0 , 18446744073709551616.0,       M3_U64C(0), UINT64_MAX)

/*
 * Min, Max
 */

#if d_m3HasFloat

#  include <math.h>

/* Propagate a NaN operand the way the arithmetic ops do. */
/* keep its sign and payload, but force the quiet bit, since the spec requires */
/* min/max to produce an arithmetic NaN. */

static inline
f32 quiet_nan_f32 (f32 arg)
{
    union {
        f32 f;
        u32 i;
    } u;
    u.f = arg;
    u.i |= 0x00400000;
    return u.f;
}

static inline
f64 quiet_nan_f64 (f64 arg)
{
    union {
        f64 f;
        u64 i;
    } u;
    u.f = arg;
    u.i |= M3_U64C(0x0008000000000000);
    return u.f;
}

static inline
f32 min_f32 (f32 a, f32 b)
{
    if (M3_UNLIKELY(isnan(a) or isnan(b))) {
        return quiet_nan_f32(isnan(a) ? a : b);
    }
    if (M3_UNLIKELY(a == 0 and a == b)) {
        return signbit(a) ? a : b;
    }
    return a > b ? b : a;
}

static inline
f32 max_f32 (f32 a, f32 b)
{
    if (M3_UNLIKELY(isnan(a) or isnan(b))) {
        return quiet_nan_f32(isnan(a) ? a : b);
    }
    if (M3_UNLIKELY(a == 0 and a == b)) {
        return signbit(a) ? b : a;
    }
    return a > b ? a : b;
}

static inline
f64 min_f64 (f64 a, f64 b)
{
    if (M3_UNLIKELY(isnan(a) or isnan(b))) {
        return quiet_nan_f64(isnan(a) ? a : b);
    }
    if (M3_UNLIKELY(a == 0 and a == b)) {
        return signbit(a) ? a : b;
    }
    return a > b ? b : a;
}

static inline
f64 max_f64 (f64 a, f64 b)
{
    if (M3_UNLIKELY(isnan(a) or isnan(b))) {
        return quiet_nan_f64(isnan(a) ? a : b);
    }
    if (M3_UNLIKELY(a == 0 and a == b)) {
        return signbit(a) ? b : a;
    }
    return a > b ? a : b;
}

/* The NaN the spec calls canonical: quiet, positive, and with nothing in its */
/* payload. Where an operation's result is a NaN, the spec allows any payload and any */
/* sign, and the hardware picks - differently on different architectures. These pin */
/* that down, so that a module's results are the same wherever it runs. */
/* */
/* Only operations the spec says produce an *arithmetic* NaN go through this. abs, */
/* neg and copysign are defined bitwise and carry their operand's payload through by */
/* design; canonicalizing them would be wrong, not merely stricter. */
#  if d_m3CanonicalNaN

static inline
f32 canon_nan_f32 (f32 arg)
{
    /* arg != arg is the NaN test that does not need <math.h> to have been told to */
    /* keep it, and it is the whole of the cost when the value is not a NaN */
    if (M3_UNLIKELY(arg != arg)) {
        union {
            f32 f;
            u32 i;
        } u;
        u.i = 0x7FC00000u;
        return u.f;
    }
    return arg;
}

static inline
f64 canon_nan_f64 (f64 arg)
{
    if (M3_UNLIKELY(arg != arg)) {
        union {
            f64 f;
            u64 i;
        } u;
        u.i = M3_U64C(0x7FF8000000000000);
        return u.f;
    }
    return arg;
}

#  else

#    define canon_nan_f32(ARG)  (ARG)
#    define canon_nan_f64(ARG)  (ARG)

#  endif /* d_m3CanonicalNaN */

#endif

#endif /* m3_math_utils_h */
