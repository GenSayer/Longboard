/* */
/*  m3_exec_simd.h */
/* */
/*  Fixed-width SIMD (the 128-bit proposal, part of Wasm 2.0) and relaxed SIMD, */
/*  included from m3_exec.h. Written for the netsurf-win9x port (2026-11-30): */
/*  upstream wasm3 has no SIMD. Plain C89 lane loops, so that it builds with */
/*  every compiler the port uses and on every CPU; no host vector instructions. */
/* */
/*  A v128 never lives in a register: every operand and result is a slot (four */
/*  32-bit slots, or two 64-bit ones). Each kind of operand shape is one */
/*  operation whose first immediate is the sub-opcode; Compile_Simd emits them. */
/*  Results are computed into a local and copied out, so a destination may be */
/*  the same slot as an operand. Lanes are in memory order, which the little- */
/*  endian hosts the port runs on share with Wasm. */
/* */
/*  The relaxed instructions take their deterministic counterparts' results */
/*  (swizzle, trunc_sat, bitselect, min/max, q15mulr_sat), which the relaxed */
/*  SIMD proposal allows; madd is an unfused multiply then add. */
/* */

#ifndef m3_exec_simd_h
#define m3_exec_simd_h

#if d_m3HasSIMD

typedef union M3V128 {
    u8  b[16];
    i8  sb[16];
    u16 h[8];
    i16 sh[8];
    u32 w[4];
    i32 sw[4];
    u64 d[2];
    i64 sd[2];
    f32 f[4];
    f64 g[2];
} M3V128;

#  define d_m3V128Get(V)       memcpy(&(V), slot_ptr(u8), 16)
#  define d_m3V128Put(V)       memcpy(slot_ptr(u8), &(V), 16)

/* NaN by bit pattern: the x87 compares get NaN operands wrong on old MSVC */
static inline int m3s_nanf (f32 x)
{
    u32 b;
    memcpy(&b, &x, 4);
    return (b & 0x7f800000u) == 0x7f800000u and (b & 0x007fffffu) != 0;
}

static inline int m3s_nand (f64 x)
{
    u64 b;
    memcpy(&b, &x, 8);
    return (b & M3_U64C(0x7ff0000000000000)) == M3_U64C(0x7ff0000000000000) and
           (b & M3_U64C(0x000fffffffffffff)) != 0;
}

static inline int m3s_signf (f32 x)
{
    u32 b;
    memcpy(&b, &x, 4);
    return (b >> 31) != 0;
}

static inline int m3s_signd (f64 x)
{
    u64 b;
    memcpy(&b, &x, 8);
    return (int)(b >> 63);
}

static inline f32 m3s_zerof (int neg)
{
    u32 b = neg ? 0x80000000u : 0;
    f32 x;
    memcpy(&x, &b, 4);
    return x;
}

static inline f64 m3s_zerod (int neg)
{
    u64 b = neg ? M3_U64C(0x8000000000000000) : 0;
    f64 x;
    memcpy(&x, &b, 8);
    return x;
}

static inline f32 m3s_quietf (f32 x)
{
    u32 b;
    memcpy(&b, &x, 4);
    b |= 0x00400000u;
    memcpy(&x, &b, 4);
    return x;
}

static inline f64 m3s_quietd (f64 x)
{
    u64 b;
    memcpy(&b, &x, 8);
    b |= M3_U64C(0x0008000000000000);
    memcpy(&x, &b, 8);
    return x;
}

/* min and max as Wasm defines them: a NaN wins, and -0 is below +0 */
static inline f32 m3s_minf (f32 a, f32 b)
{
    if (m3s_nanf(a)) return m3s_quietf(a);
    if (m3s_nanf(b)) return m3s_quietf(b);
    if (a == b) return m3s_signf(a) ? a : b;
    return a < b ? a : b;
}

static inline f32 m3s_maxf (f32 a, f32 b)
{
    if (m3s_nanf(a)) return m3s_quietf(a);
    if (m3s_nanf(b)) return m3s_quietf(b);
    if (a == b) return m3s_signf(a) ? b : a;
    return a > b ? a : b;
}

static inline f64 m3s_mind (f64 a, f64 b)
{
    if (m3s_nand(a)) return m3s_quietd(a);
    if (m3s_nand(b)) return m3s_quietd(b);
    if (a == b) return m3s_signd(a) ? a : b;
    return a < b ? a : b;
}

static inline f64 m3s_maxd (f64 a, f64 b)
{
    if (m3s_nand(a)) return m3s_quietd(a);
    if (m3s_nand(b)) return m3s_quietd(b);
    if (a == b) return m3s_signd(a) ? b : a;
    return a > b ? a : b;
}

/* compares that are false whenever a NaN is involved, as IEEE says */
#  define d_m3sFcmp(NANF, A, OP, B)   (!(NANF(A) or NANF(B)) and ((A) OP (B)))

static inline i32 m3s_satf_s32 (f64 x)
{
    if (m3s_nand(x)) return 0;
    if (x >= 2147483648.0) return 0x7fffffff;
    if (x <= -2147483649.0) return (i32)0x80000000;
    return (i32)x;
}

static inline u32 m3s_satf_u32 (f64 x)
{
    if (m3s_nand(x)) return 0;
    if (x >= 4294967296.0) return 0xffffffffu;
    if (x <= -1.0) return 0;
    return (u32)x;
}

static inline f32 m3s_u32_to_f32 (u32 x)
{
    f64 d = (f64)(x >> 1) * 2.0 + (f64)(x & 1u);   /* exact */
    return (f32)d;
}

static inline i8 m3s_sat8 (i32 x)  { return (i8)(x > 127 ? 127 : x < -128 ? -128 : x); }
static inline u8 m3s_satu8 (i32 x) { return (u8)(x > 255 ? 255 : x < 0 ? 0 : x); }
static inline i16 m3s_sat16 (i32 x) { return (i16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
static inline u16 m3s_satu16 (i32 x) { return (u16)(x > 65535 ? 65535 : x < 0 ? 0 : x); }

static inline i16 m3s_q15mulr (i16 a, i16 b)
{
    i32 r = ((i32)a * (i32)b + 0x4000) >> 15;
    return m3s_sat16(r);
}

/* every lane of r, all ones where COND holds */
#  define d_m3sCmp(LANES, FIELD, ALL, COND)     \
    for (i = 0; i < LANES; ++i) { r->FIELD[i] = (COND) ? ALL : 0; }

#  define d_m3sLanes(LANES, EXPR)               \
    for (i = 0; i < LANES; ++i) { EXPR; }


/* ---- binary: v128, v128 -> v128 ------------------------------------------------ */

static
void m3s_binary (u32 i_sub, M3V128* r, const M3V128* a, const M3V128* b)
{
    u32 i;
    M3V128 t;
    switch (i_sub) {
    case 0x0e: case 0x100:                              /* i8x16.swizzle, relaxed_swizzle */
        for (i = 0; i < 16; ++i) t.b[i] = b->b[i] < 16 ? a->b[b->b[i]] : 0;
        *r = t;
        return;

    /* i8x16 compares */
    case 0x23: d_m3sCmp(16, b, 0xff, a->b[i] == b->b[i]); return;
    case 0x24: d_m3sCmp(16, b, 0xff, a->b[i] != b->b[i]); return;
    case 0x25: d_m3sCmp(16, b, 0xff, a->sb[i] < b->sb[i]); return;
    case 0x26: d_m3sCmp(16, b, 0xff, a->b[i] < b->b[i]); return;
    case 0x27: d_m3sCmp(16, b, 0xff, a->sb[i] > b->sb[i]); return;
    case 0x28: d_m3sCmp(16, b, 0xff, a->b[i] > b->b[i]); return;
    case 0x29: d_m3sCmp(16, b, 0xff, a->sb[i] <= b->sb[i]); return;
    case 0x2a: d_m3sCmp(16, b, 0xff, a->b[i] <= b->b[i]); return;
    case 0x2b: d_m3sCmp(16, b, 0xff, a->sb[i] >= b->sb[i]); return;
    case 0x2c: d_m3sCmp(16, b, 0xff, a->b[i] >= b->b[i]); return;
    /* i16x8 compares */
    case 0x2d: d_m3sCmp(8, h, 0xffff, a->h[i] == b->h[i]); return;
    case 0x2e: d_m3sCmp(8, h, 0xffff, a->h[i] != b->h[i]); return;
    case 0x2f: d_m3sCmp(8, h, 0xffff, a->sh[i] < b->sh[i]); return;
    case 0x30: d_m3sCmp(8, h, 0xffff, a->h[i] < b->h[i]); return;
    case 0x31: d_m3sCmp(8, h, 0xffff, a->sh[i] > b->sh[i]); return;
    case 0x32: d_m3sCmp(8, h, 0xffff, a->h[i] > b->h[i]); return;
    case 0x33: d_m3sCmp(8, h, 0xffff, a->sh[i] <= b->sh[i]); return;
    case 0x34: d_m3sCmp(8, h, 0xffff, a->h[i] <= b->h[i]); return;
    case 0x35: d_m3sCmp(8, h, 0xffff, a->sh[i] >= b->sh[i]); return;
    case 0x36: d_m3sCmp(8, h, 0xffff, a->h[i] >= b->h[i]); return;
    /* i32x4 compares */
    case 0x37: d_m3sCmp(4, w, 0xffffffffu, a->w[i] == b->w[i]); return;
    case 0x38: d_m3sCmp(4, w, 0xffffffffu, a->w[i] != b->w[i]); return;
    case 0x39: d_m3sCmp(4, w, 0xffffffffu, a->sw[i] < b->sw[i]); return;
    case 0x3a: d_m3sCmp(4, w, 0xffffffffu, a->w[i] < b->w[i]); return;
    case 0x3b: d_m3sCmp(4, w, 0xffffffffu, a->sw[i] > b->sw[i]); return;
    case 0x3c: d_m3sCmp(4, w, 0xffffffffu, a->w[i] > b->w[i]); return;
    case 0x3d: d_m3sCmp(4, w, 0xffffffffu, a->sw[i] <= b->sw[i]); return;
    case 0x3e: d_m3sCmp(4, w, 0xffffffffu, a->w[i] <= b->w[i]); return;
    case 0x3f: d_m3sCmp(4, w, 0xffffffffu, a->sw[i] >= b->sw[i]); return;
    case 0x40: d_m3sCmp(4, w, 0xffffffffu, a->w[i] >= b->w[i]); return;
    /* f32x4 compares */
    case 0x41: d_m3sCmp(4, w, 0xffffffffu, d_m3sFcmp(m3s_nanf, a->f[i], ==, b->f[i])); return;
    case 0x42: d_m3sCmp(4, w, 0xffffffffu, not d_m3sFcmp(m3s_nanf, a->f[i], ==, b->f[i])); return;
    case 0x43: d_m3sCmp(4, w, 0xffffffffu, d_m3sFcmp(m3s_nanf, a->f[i], <, b->f[i])); return;
    case 0x44: d_m3sCmp(4, w, 0xffffffffu, d_m3sFcmp(m3s_nanf, a->f[i], >, b->f[i])); return;
    case 0x45: d_m3sCmp(4, w, 0xffffffffu, d_m3sFcmp(m3s_nanf, a->f[i], <=, b->f[i])); return;
    case 0x46: d_m3sCmp(4, w, 0xffffffffu, d_m3sFcmp(m3s_nanf, a->f[i], >=, b->f[i])); return;
    /* f64x2 compares */
    case 0x47: d_m3sCmp(2, d, ~M3_U64C(0), d_m3sFcmp(m3s_nand, a->g[i], ==, b->g[i])); return;
    case 0x48: d_m3sCmp(2, d, ~M3_U64C(0), not d_m3sFcmp(m3s_nand, a->g[i], ==, b->g[i])); return;
    case 0x49: d_m3sCmp(2, d, ~M3_U64C(0), d_m3sFcmp(m3s_nand, a->g[i], <, b->g[i])); return;
    case 0x4a: d_m3sCmp(2, d, ~M3_U64C(0), d_m3sFcmp(m3s_nand, a->g[i], >, b->g[i])); return;
    case 0x4b: d_m3sCmp(2, d, ~M3_U64C(0), d_m3sFcmp(m3s_nand, a->g[i], <=, b->g[i])); return;
    case 0x4c: d_m3sCmp(2, d, ~M3_U64C(0), d_m3sFcmp(m3s_nand, a->g[i], >=, b->g[i])); return;

    /* bitwise */
    case 0x4e: d_m3sLanes(2, r->d[i] = a->d[i] & b->d[i]); return;
    case 0x4f: d_m3sLanes(2, r->d[i] = a->d[i] & ~b->d[i]); return;
    case 0x50: d_m3sLanes(2, r->d[i] = a->d[i] | b->d[i]); return;
    case 0x51: d_m3sLanes(2, r->d[i] = a->d[i] ^ b->d[i]); return;

    /* narrowing */
    case 0x65:
        for (i = 0; i < 8; ++i) { t.sb[i] = m3s_sat8(a->sh[i]); t.sb[i + 8] = m3s_sat8(b->sh[i]); }
        *r = t;
        return;
    case 0x66:
        for (i = 0; i < 8; ++i) { t.b[i] = m3s_satu8(a->sh[i]); t.b[i + 8] = m3s_satu8(b->sh[i]); }
        *r = t;
        return;
    case 0x85:
        for (i = 0; i < 4; ++i) {
            i32 x = a->sw[i], y = b->sw[i];
            t.sh[i]     = (i16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
            t.sh[i + 4] = (i16)(y > 32767 ? 32767 : y < -32768 ? -32768 : y);
        }
        *r = t;
        return;
    case 0x86:
        for (i = 0; i < 4; ++i) {
            i32 x = a->sw[i], y = b->sw[i];
            t.h[i]     = (u16)(x > 65535 ? 65535 : x < 0 ? 0 : x);
            t.h[i + 4] = (u16)(y > 65535 ? 65535 : y < 0 ? 0 : y);
        }
        *r = t;
        return;

    /* i8x16 arithmetic */
    case 0x6e: d_m3sLanes(16, r->b[i] = (u8)(a->b[i] + b->b[i])); return;
    case 0x6f: d_m3sLanes(16, r->sb[i] = m3s_sat8((i32)a->sb[i] + b->sb[i])); return;
    case 0x70: d_m3sLanes(16, r->b[i] = m3s_satu8((i32)a->b[i] + b->b[i])); return;
    case 0x71: d_m3sLanes(16, r->b[i] = (u8)(a->b[i] - b->b[i])); return;
    case 0x72: d_m3sLanes(16, r->sb[i] = m3s_sat8((i32)a->sb[i] - b->sb[i])); return;
    case 0x73: d_m3sLanes(16, r->b[i] = m3s_satu8((i32)a->b[i] - b->b[i])); return;
    case 0x76: d_m3sLanes(16, r->sb[i] = a->sb[i] < b->sb[i] ? a->sb[i] : b->sb[i]); return;
    case 0x77: d_m3sLanes(16, r->b[i] = a->b[i] < b->b[i] ? a->b[i] : b->b[i]); return;
    case 0x78: d_m3sLanes(16, r->sb[i] = a->sb[i] > b->sb[i] ? a->sb[i] : b->sb[i]); return;
    case 0x79: d_m3sLanes(16, r->b[i] = a->b[i] > b->b[i] ? a->b[i] : b->b[i]); return;
    case 0x7b: d_m3sLanes(16, r->b[i] = (u8)(((u32)a->b[i] + b->b[i] + 1) >> 1)); return;

    /* i16x8 arithmetic */
    case 0x82: case 0x111: d_m3sLanes(8, r->sh[i] = m3s_q15mulr(a->sh[i], b->sh[i])); return;
    case 0x8e: d_m3sLanes(8, r->h[i] = (u16)(a->h[i] + b->h[i])); return;
    case 0x8f: d_m3sLanes(8, r->sh[i] = m3s_sat16((i32)a->sh[i] + b->sh[i])); return;
    case 0x90: d_m3sLanes(8, r->h[i] = m3s_satu16((i32)a->h[i] + b->h[i])); return;
    case 0x91: d_m3sLanes(8, r->h[i] = (u16)(a->h[i] - b->h[i])); return;
    case 0x92: d_m3sLanes(8, r->sh[i] = m3s_sat16((i32)a->sh[i] - b->sh[i])); return;
    case 0x93: d_m3sLanes(8, r->h[i] = m3s_satu16((i32)a->h[i] - b->h[i])); return;
    case 0x95: d_m3sLanes(8, r->h[i] = (u16)((u32)a->h[i] * b->h[i])); return;
    case 0x96: d_m3sLanes(8, r->sh[i] = a->sh[i] < b->sh[i] ? a->sh[i] : b->sh[i]); return;
    case 0x97: d_m3sLanes(8, r->h[i] = a->h[i] < b->h[i] ? a->h[i] : b->h[i]); return;
    case 0x98: d_m3sLanes(8, r->sh[i] = a->sh[i] > b->sh[i] ? a->sh[i] : b->sh[i]); return;
    case 0x99: d_m3sLanes(8, r->h[i] = a->h[i] > b->h[i] ? a->h[i] : b->h[i]); return;
    case 0x9b: d_m3sLanes(8, r->h[i] = (u16)(((u32)a->h[i] + b->h[i] + 1) >> 1)); return;
    case 0x9c: for (i = 0; i < 8; ++i) t.sh[i] = (i16)((i16)a->sb[i] * b->sb[i]); *r = t; return;
    case 0x9d: for (i = 0; i < 8; ++i) t.sh[i] = (i16)((i16)a->sb[i + 8] * b->sb[i + 8]); *r = t; return;
    case 0x9e: for (i = 0; i < 8; ++i) t.h[i] = (u16)((u16)a->b[i] * b->b[i]); *r = t; return;
    case 0x9f: for (i = 0; i < 8; ++i) t.h[i] = (u16)((u16)a->b[i + 8] * b->b[i + 8]); *r = t; return;
    case 0x112:                                         /* relaxed_dot_i8x16_i7x16_s */
        for (i = 0; i < 8; ++i) {
            t.sh[i] = (i16)((i32)a->sb[2 * i] * b->sb[2 * i] + (i32)a->sb[2 * i + 1] * b->sb[2 * i + 1]);
        }
        *r = t;
        return;

    /* i32x4 arithmetic */
    case 0xae: d_m3sLanes(4, r->w[i] = a->w[i] + b->w[i]); return;
    case 0xb1: d_m3sLanes(4, r->w[i] = a->w[i] - b->w[i]); return;
    case 0xb5: d_m3sLanes(4, r->w[i] = a->w[i] * b->w[i]); return;
    case 0xb6: d_m3sLanes(4, r->sw[i] = a->sw[i] < b->sw[i] ? a->sw[i] : b->sw[i]); return;
    case 0xb7: d_m3sLanes(4, r->w[i] = a->w[i] < b->w[i] ? a->w[i] : b->w[i]); return;
    case 0xb8: d_m3sLanes(4, r->sw[i] = a->sw[i] > b->sw[i] ? a->sw[i] : b->sw[i]); return;
    case 0xb9: d_m3sLanes(4, r->w[i] = a->w[i] > b->w[i] ? a->w[i] : b->w[i]); return;
    case 0xba:
        for (i = 0; i < 4; ++i) {
            t.w[i] = (u32)((i32)a->sh[2 * i] * b->sh[2 * i]) + (u32)((i32)a->sh[2 * i + 1] * b->sh[2 * i + 1]);
        }
        *r = t;
        return;
    case 0xbc: for (i = 0; i < 4; ++i) t.sw[i] = (i32)a->sh[i] * b->sh[i]; *r = t; return;
    case 0xbd: for (i = 0; i < 4; ++i) t.sw[i] = (i32)a->sh[i + 4] * b->sh[i + 4]; *r = t; return;
    case 0xbe: for (i = 0; i < 4; ++i) t.w[i] = (u32)a->h[i] * b->h[i]; *r = t; return;
    case 0xbf: for (i = 0; i < 4; ++i) t.w[i] = (u32)a->h[i + 4] * b->h[i + 4]; *r = t; return;

    /* i64x2 arithmetic and compares */
    case 0xce: d_m3sLanes(2, r->d[i] = a->d[i] + b->d[i]); return;
    case 0xd1: d_m3sLanes(2, r->d[i] = a->d[i] - b->d[i]); return;
    case 0xd5: d_m3sLanes(2, r->d[i] = a->d[i] * b->d[i]); return;
    case 0xd6: d_m3sCmp(2, d, ~M3_U64C(0), a->d[i] == b->d[i]); return;
    case 0xd7: d_m3sCmp(2, d, ~M3_U64C(0), a->d[i] != b->d[i]); return;
    case 0xd8: d_m3sCmp(2, d, ~M3_U64C(0), a->sd[i] < b->sd[i]); return;
    case 0xd9: d_m3sCmp(2, d, ~M3_U64C(0), a->sd[i] > b->sd[i]); return;
    case 0xda: d_m3sCmp(2, d, ~M3_U64C(0), a->sd[i] <= b->sd[i]); return;
    case 0xdb: d_m3sCmp(2, d, ~M3_U64C(0), a->sd[i] >= b->sd[i]); return;
    case 0xdc: for (i = 0; i < 2; ++i) t.sd[i] = (i64)a->sw[i] * b->sw[i]; *r = t; return;
    case 0xdd: for (i = 0; i < 2; ++i) t.sd[i] = (i64)a->sw[i + 2] * b->sw[i + 2]; *r = t; return;
    case 0xde: for (i = 0; i < 2; ++i) t.d[i] = (u64)a->w[i] * b->w[i]; *r = t; return;
    case 0xdf: for (i = 0; i < 2; ++i) t.d[i] = (u64)a->w[i + 2] * b->w[i + 2]; *r = t; return;

    /* f32x4 arithmetic */
    case 0xe4: d_m3sLanes(4, r->f[i] = a->f[i] + b->f[i]); return;
    case 0xe5: d_m3sLanes(4, r->f[i] = a->f[i] - b->f[i]); return;
    case 0xe6: d_m3sLanes(4, r->f[i] = a->f[i] * b->f[i]); return;
    case 0xe7: d_m3sLanes(4, r->f[i] = a->f[i] / b->f[i]); return;
    case 0xe8: case 0x10d: d_m3sLanes(4, r->f[i] = m3s_minf(a->f[i], b->f[i])); return;
    case 0xe9: case 0x10e: d_m3sLanes(4, r->f[i] = m3s_maxf(a->f[i], b->f[i])); return;
    case 0xea: d_m3sLanes(4, r->f[i] = d_m3sFcmp(m3s_nanf, b->f[i], <, a->f[i]) ? b->f[i] : a->f[i]); return;
    case 0xeb: d_m3sLanes(4, r->f[i] = d_m3sFcmp(m3s_nanf, a->f[i], <, b->f[i]) ? b->f[i] : a->f[i]); return;

    /* f64x2 arithmetic */
    case 0xf0: d_m3sLanes(2, r->g[i] = a->g[i] + b->g[i]); return;
    case 0xf1: d_m3sLanes(2, r->g[i] = a->g[i] - b->g[i]); return;
    case 0xf2: d_m3sLanes(2, r->g[i] = a->g[i] * b->g[i]); return;
    case 0xf3: d_m3sLanes(2, r->g[i] = a->g[i] / b->g[i]); return;
    case 0xf4: case 0x10f: d_m3sLanes(2, r->g[i] = m3s_mind(a->g[i], b->g[i])); return;
    case 0xf5: case 0x110: d_m3sLanes(2, r->g[i] = m3s_maxd(a->g[i], b->g[i])); return;
    case 0xf6: d_m3sLanes(2, r->g[i] = d_m3sFcmp(m3s_nand, b->g[i], <, a->g[i]) ? b->g[i] : a->g[i]); return;
    case 0xf7: d_m3sLanes(2, r->g[i] = d_m3sFcmp(m3s_nand, a->g[i], <, b->g[i]) ? b->g[i] : a->g[i]); return;
    }
}


/* ---- unary: v128 -> v128 ------------------------------------------------------- */

static
void m3s_unary (u32 i_sub, M3V128* r, const M3V128* a)
{
    u32 i;
    M3V128 t;
    switch (i_sub) {
    case 0x4d: d_m3sLanes(2, r->d[i] = ~a->d[i]); return;
    case 0x5e:                                          /* f32x4.demote_f64x2_zero */
        t.f[0] = (f32)a->g[0];
        t.f[1] = (f32)a->g[1];
        t.w[2] = t.w[3] = 0;
        *r = t;
        return;
    case 0x5f:                                          /* f64x2.promote_low_f32x4 */
        t.g[0] = (f64)a->f[0];
        t.g[1] = (f64)a->f[1];
        *r = t;
        return;
    case 0x60: d_m3sLanes(16, r->b[i] = (u8)(a->sb[i] < 0 ? -a->sb[i] : a->sb[i])); return;
    case 0x61: d_m3sLanes(16, r->b[i] = (u8)(0 - a->b[i])); return;
    case 0x62:
        for (i = 0; i < 16; ++i) {
            u32 v = a->b[i], n = 0;
            while (v) { n += v & 1; v >>= 1; }
            r->b[i] = (u8)n;
        }
        return;
    /* the rounding operations: a NaN comes back quiet, as the spec asks */
    case 0x67: case 0x68: case 0x69: case 0x6a:
        for (i = 0; i < 4; ++i) {
            f64 x = (f64)a->f[i];
            if (m3s_nanf(a->f[i])) { r->f[i] = m3s_quietf(a->f[i]); continue; }
            switch (i_sub) {
            case 0x67: x = ceil(x); break;
            case 0x68: x = floor(x); break;
            case 0x69: x = x < 0 ? ceil(x) : floor(x); break;
            default:   x = rint(x); break;
            }
            /* ceil(-0.5) is -0, which a C library may round to +0 */
            r->f[i] = (x == 0) ? m3s_zerof(m3s_signf(a->f[i])) : (f32)x;
        }
        return;
    case 0x74: case 0x75: case 0x7a: case 0x94:
        for (i = 0; i < 2; ++i) {
            f64 x = a->g[i];
            if (m3s_nand(x)) { r->g[i] = m3s_quietd(x); continue; }
            switch (i_sub) {
            case 0x74: x = ceil(x); break;
            case 0x75: x = floor(x); break;
            case 0x7a: x = x < 0 ? ceil(x) : floor(x); break;
            default:   x = rint(x); break;
            }
            r->g[i] = (x == 0) ? m3s_zerod(m3s_signd(a->g[i])) : x;
        }
        return;
    case 0x7c: for (i = 0; i < 8; ++i) t.sh[i] = (i16)(a->sb[2 * i] + a->sb[2 * i + 1]); *r = t; return;
    case 0x7d: for (i = 0; i < 8; ++i) t.h[i] = (u16)(a->b[2 * i] + a->b[2 * i + 1]); *r = t; return;
    case 0x7e: for (i = 0; i < 4; ++i) t.sw[i] = (i32)a->sh[2 * i] + a->sh[2 * i + 1]; *r = t; return;
    case 0x7f: for (i = 0; i < 4; ++i) t.w[i] = (u32)a->h[2 * i] + a->h[2 * i + 1]; *r = t; return;
    case 0x80: d_m3sLanes(8, r->h[i] = (u16)(a->sh[i] < 0 ? -a->sh[i] : a->sh[i])); return;
    case 0x81: d_m3sLanes(8, r->h[i] = (u16)(0 - a->h[i])); return;
    case 0x87: for (i = 0; i < 8; ++i) t.sh[i] = a->sb[i]; *r = t; return;
    case 0x88: for (i = 0; i < 8; ++i) t.sh[i] = a->sb[i + 8]; *r = t; return;
    case 0x89: for (i = 0; i < 8; ++i) t.h[i] = a->b[i]; *r = t; return;
    case 0x8a: for (i = 0; i < 8; ++i) t.h[i] = a->b[i + 8]; *r = t; return;
    case 0xa0: d_m3sLanes(4, r->w[i] = a->sw[i] < 0 ? 0 - a->w[i] : a->w[i]); return;
    case 0xa1: d_m3sLanes(4, r->w[i] = 0 - a->w[i]); return;
    case 0xa7: for (i = 0; i < 4; ++i) t.sw[i] = a->sh[i]; *r = t; return;
    case 0xa8: for (i = 0; i < 4; ++i) t.sw[i] = a->sh[i + 4]; *r = t; return;
    case 0xa9: for (i = 0; i < 4; ++i) t.w[i] = a->h[i]; *r = t; return;
    case 0xaa: for (i = 0; i < 4; ++i) t.w[i] = a->h[i + 4]; *r = t; return;
    case 0xc0: d_m3sLanes(2, r->d[i] = a->sd[i] < 0 ? 0 - a->d[i] : a->d[i]); return;
    case 0xc1: d_m3sLanes(2, r->d[i] = 0 - a->d[i]); return;
    case 0xc7: for (i = 0; i < 2; ++i) t.sd[i] = a->sw[i]; *r = t; return;
    case 0xc8: for (i = 0; i < 2; ++i) t.sd[i] = a->sw[i + 2]; *r = t; return;
    case 0xc9: for (i = 0; i < 2; ++i) t.d[i] = a->w[i]; *r = t; return;
    case 0xca: for (i = 0; i < 2; ++i) t.d[i] = a->w[i + 2]; *r = t; return;
    case 0xe0: d_m3sLanes(4, r->w[i] = a->w[i] & 0x7fffffffu); return;
    case 0xe1: d_m3sLanes(4, r->w[i] = a->w[i] ^ 0x80000000u); return;
    case 0xe3: d_m3sLanes(4, r->f[i] = (f32)sqrt((f64)a->f[i])); return;
    case 0xec: d_m3sLanes(2, r->d[i] = a->d[i] & M3_U64C(0x7fffffffffffffff)); return;
    case 0xed: d_m3sLanes(2, r->d[i] = a->d[i] ^ M3_U64C(0x8000000000000000)); return;
    case 0xef: d_m3sLanes(2, r->g[i] = sqrt(a->g[i])); return;
    case 0xf8: case 0x101: d_m3sLanes(4, r->sw[i] = m3s_satf_s32((f64)a->f[i])); return;
    case 0xf9: case 0x102: d_m3sLanes(4, r->w[i] = m3s_satf_u32((f64)a->f[i])); return;
    case 0xfa: d_m3sLanes(4, r->f[i] = (f32)(f64)a->sw[i]); return;
    case 0xfb: d_m3sLanes(4, r->f[i] = m3s_u32_to_f32(a->w[i])); return;
    case 0xfc: case 0x103:
        t.sw[0] = m3s_satf_s32(a->g[0]);
        t.sw[1] = m3s_satf_s32(a->g[1]);
        t.w[2] = t.w[3] = 0;
        *r = t;
        return;
    case 0xfd: case 0x104:
        t.w[0] = m3s_satf_u32(a->g[0]);
        t.w[1] = m3s_satf_u32(a->g[1]);
        t.w[2] = t.w[3] = 0;
        *r = t;
        return;
    case 0xfe: t.g[0] = (f64)a->sw[0]; t.g[1] = (f64)a->sw[1]; *r = t; return;
    case 0xff: t.g[0] = (f64)a->w[0]; t.g[1] = (f64)a->w[1]; *r = t; return;
    }
}


/* ---- ternary: v128, v128, v128 -> v128 ---------------------------------------- */

static
void m3s_ternary (u32 i_sub, M3V128* r, const M3V128* a, const M3V128* b, const M3V128* c)
{
    u32 i;
    M3V128 t;
    switch (i_sub) {
    case 0x52:                                          /* v128.bitselect */
    case 0x109: case 0x10a: case 0x10b: case 0x10c:     /* relaxed_laneselect */
        d_m3sLanes(2, t.d[i] = (a->d[i] & c->d[i]) | (b->d[i] & ~c->d[i]));
        *r = t;
        return;
    case 0x105: d_m3sLanes(4, t.f[i] = a->f[i] * b->f[i] + c->f[i]); *r = t; return;
    case 0x106: d_m3sLanes(4, t.f[i] = -(a->f[i] * b->f[i]) + c->f[i]); *r = t; return;
    case 0x107: d_m3sLanes(2, t.g[i] = a->g[i] * b->g[i] + c->g[i]); *r = t; return;
    case 0x108: d_m3sLanes(2, t.g[i] = -(a->g[i] * b->g[i]) + c->g[i]); *r = t; return;
    case 0x113:                                         /* relaxed_dot_i8x16_i7x16_add_s */
        for (i = 0; i < 4; ++i) {
            i32 s = (i32)a->sb[4 * i] * b->sb[4 * i] + (i32)a->sb[4 * i + 1] * b->sb[4 * i + 1] +
                    (i32)a->sb[4 * i + 2] * b->sb[4 * i + 2] + (i32)a->sb[4 * i + 3] * b->sb[4 * i + 3];
            t.w[i] = (u32)s + c->w[i];
        }
        *r = t;
        return;
    }
}


/* ---- v128 -> i32: any_true, all_true, bitmask ----------------------------------- */

static
u32 m3s_toi32 (u32 i_sub, const M3V128* a)
{
    u32 i, m = 0;
    switch (i_sub) {
    case 0x53: return (a->d[0] | a->d[1]) != 0;
    case 0x63: for (i = 0; i < 16; ++i) if (not a->b[i]) return 0; return 1;
    case 0x83: for (i = 0; i < 8; ++i) if (not a->h[i]) return 0; return 1;
    case 0xa3: for (i = 0; i < 4; ++i) if (not a->w[i]) return 0; return 1;
    case 0xc3: for (i = 0; i < 2; ++i) if (not a->d[i]) return 0; return 1;
    case 0x64: for (i = 0; i < 16; ++i) m |= (u32)(a->b[i] >> 7) << i; return m;
    case 0x84: for (i = 0; i < 8; ++i) m |= (u32)(a->h[i] >> 15) << i; return m;
    case 0xa4: for (i = 0; i < 4; ++i) m |= (a->w[i] >> 31) << i; return m;
    case 0xc4: for (i = 0; i < 2; ++i) m |= (u32)(a->d[i] >> 63) << i; return m;
    }
    return 0;
}


/* ---- operations ----------------------------------------------------------------- */

/* dst, src: a v128 copied whole */
d_m3Op(CopySlot_128)
{
    u8* dst = slot_ptr(u8);
    u8* src = slot_ptr(u8);
    memmove(dst, src, 16);
    nextOp();
}

d_m3Op(PreserveCopySlot_128)
{
    u8* dest = slot_ptr(u8);
    u8* src = slot_ptr(u8);
    u8* preserve = slot_ptr(u8);
    memmove(preserve, dest, 16);
    memmove(dest, src, 16);
    nextOp();
}

/* global, dst */
d_m3Op(GetGlobal_s128)
{
    u8* global = immediate(u8*);
    memcpy(slot_ptr(u8), global, 16);
    nextOp();
}

/* global, src */
d_m3Op(SetGlobal_s128)
{
    u8* global = immediate(u8*);
    memcpy(global, slot_ptr(u8), 16);
    nextOp();
}

/* cond (i32 slot), b, a, dst: a if cond else b */
d_m3Op(Select_128)
{
    M3V128 a, b;
    i32 cond = slot(i32);
    d_m3V128Get(b);
    d_m3V128Get(a);
    if (cond) {
        d_m3V128Put(a);
    } else {
        d_m3V128Put(b);
    }
    nextOp();
}

/* four words of value, dst */
d_m3Op(SimdConst)
{
    M3V128 r;
    r.w[0] = immediate(u32);
    r.w[1] = immediate(u32);
    r.w[2] = immediate(u32);
    r.w[3] = immediate(u32);
    d_m3V128Put(r);
    nextOp();
}

/* sub, a, b, dst */
d_m3Op(SimdBinary)
{
    M3V128 a, b, r;
    u32 sub = immediate(u32);
    d_m3V128Get(a);
    d_m3V128Get(b);
    m3s_binary(sub, &r, &a, &b);
    d_m3V128Put(r);
    nextOp();
}

/* sub, a, dst */
d_m3Op(SimdUnary)
{
    M3V128 a, r;
    u32 sub = immediate(u32);
    d_m3V128Get(a);
    m3s_unary(sub, &r, &a);
    d_m3V128Put(r);
    nextOp();
}

/* sub, a, b, c, dst */
d_m3Op(SimdTernary)
{
    M3V128 a, b, c, r;
    u32 sub = immediate(u32);
    d_m3V128Get(a);
    d_m3V128Get(b);
    d_m3V128Get(c);
    m3s_ternary(sub, &r, &a, &b, &c);
    d_m3V128Put(r);
    nextOp();
}

/* sub, a, dst (i32) */
d_m3Op(SimdToI32)
{
    M3V128 a;
    u32 sub = immediate(u32);
    d_m3V128Get(a);
    slot(u32) = m3s_toi32(sub, &a);
    nextOp();
}

/* sub, a, count (i32 slot), dst */
d_m3Op(SimdShift)
{
    M3V128 a, r;
    u32 i;
    u32 sub = immediate(u32);
    u32 n;
    d_m3V128Get(a);
    n = slot(u32);
    switch (sub) {
    case 0x6b: n &= 7;  d_m3sLanes(16, r.b[i] = (u8)(a.b[i] << n)); break;
    case 0x6c: n &= 7;  d_m3sLanes(16, r.sb[i] = (i8)(a.sb[i] >> n)); break;
    case 0x6d: n &= 7;  d_m3sLanes(16, r.b[i] = (u8)(a.b[i] >> n)); break;
    case 0x8b: n &= 15; d_m3sLanes(8, r.h[i] = (u16)(a.h[i] << n)); break;
    case 0x8c: n &= 15; d_m3sLanes(8, r.sh[i] = (i16)(a.sh[i] >> n)); break;
    case 0x8d: n &= 15; d_m3sLanes(8, r.h[i] = (u16)(a.h[i] >> n)); break;
    case 0xab: n &= 31; d_m3sLanes(4, r.w[i] = a.w[i] << n); break;
    case 0xac: n &= 31; d_m3sLanes(4, r.sw[i] = a.sw[i] >> n); break;
    case 0xad: n &= 31; d_m3sLanes(4, r.w[i] = a.w[i] >> n); break;
    case 0xcb: n &= 63; d_m3sLanes(2, r.d[i] = a.d[i] << n); break;
    case 0xcc: n &= 63; d_m3sLanes(2, r.sd[i] = a.sd[i] >> n); break;
    default:   n &= 63; d_m3sLanes(2, r.d[i] = a.d[i] >> n); break;
    }
    d_m3V128Put(r);
    nextOp();
}

/* sub, x (scalar slot), dst */
d_m3Op(SimdSplat)
{
    M3V128 r;
    u32 i;
    u32 sub = immediate(u32);
    u8* x = slot_ptr(u8);
    switch (sub) {
    case 0x0f: { u8 v; memcpy(&v, x, 1); d_m3sLanes(16, r.b[i] = v); break; }
    case 0x10: { u16 v; memcpy(&v, x, 2); d_m3sLanes(8, r.h[i] = v); break; }
    case 0x11: case 0x13: { u32 v; memcpy(&v, x, 4); d_m3sLanes(4, r.w[i] = v); break; }
    default:   { u64 v; memcpy(&v, x, 8); d_m3sLanes(2, r.d[i] = v); break; }
    }
    d_m3V128Put(r);
    nextOp();
}

/* sub, lane, a, dst (scalar) */
d_m3Op(SimdExtract)
{
    M3V128 a;
    u32 sub = immediate(u32);
    u32 lane = immediate(u32);
    d_m3V128Get(a);
    switch (sub) {
    case 0x15: slot(i32) = a.sb[lane]; break;
    case 0x16: slot(u32) = a.b[lane]; break;
    case 0x18: slot(i32) = a.sh[lane]; break;
    case 0x19: slot(u32) = a.h[lane]; break;
    case 0x1b: case 0x1f: slot(u32) = a.w[lane]; break;
    default: { u64 v = a.d[lane]; memcpy(slot_ptr(u8), &v, 8); break; }
    }
    nextOp();
}

/* sub, lane, a, x (scalar slot), dst */
d_m3Op(SimdReplace)
{
    M3V128 a;
    u32 sub = immediate(u32);
    u32 lane = immediate(u32);
    u8* x;
    d_m3V128Get(a);
    x = slot_ptr(u8);
    switch (sub) {
    case 0x17: memcpy(&a.b[lane], x, 1); break;
    case 0x1a: memcpy(&a.h[lane], x, 2); break;
    case 0x1c: case 0x20: memcpy(&a.w[lane], x, 4); break;
    default:   memcpy(&a.d[lane], x, 8); break;
    }
    d_m3V128Put(a);
    nextOp();
}

/* a, b, four words of lane indexes, dst */
d_m3Op(SimdShuffle)
{
    M3V128 a, b, r, l;
    u32 i;
    d_m3V128Get(a);
    d_m3V128Get(b);
    l.w[0] = immediate(u32);
    l.w[1] = immediate(u32);
    l.w[2] = immediate(u32);
    l.w[3] = immediate(u32);
    for (i = 0; i < 16; ++i) {
        u32 k = l.b[i];
        r.b[i] = k < 16 ? a.b[k] : b.b[k - 16];
    }
    d_m3V128Put(r);
    nextOp();
}


/* The address of a WIDTH-byte access, or NULL out of bounds. The memory is */
/* named by pointer: it is the one at that index whatever _mem holds, and its */
/* block may have moved since the code was compiled. */
static inline
u8* m3s_ea (IM3Memory i_memory, u64 i_addr, u64 i_offset, u32 i_width)
{
    M3MemoryHeader* h = i_memory->mallocated;
    u64 len = h ? (u64)h->length : 0;

    /* addr + offset + width <= len, without letting the sum wrap */
    if (i_width > len or i_addr > len - i_width or i_offset > len - i_width - i_addr) {
        return NULL;
    }
    return (u8*)(h + 1) + (size_t)(i_addr + i_offset);
}

/* the address operand of a memory instruction */
#  define d_m3sAddr(IS64, ADDR)                                            \
    if (IS64) { u64 a64; memcpy(&a64, slot_ptr(u8), 8); ADDR = a64; }      \
    else { ADDR = slot(u32); }

#  define d_m3sOffset(OFF)                                                 \
    { u32 lo_ = immediate(u32); u32 hi_ = immediate(u32);                  \
      OFF = ((u64)hi_ << 32) | lo_; }

/* sub, memory, offset (2 words), is64, addr, dst */
d_m3Op(SimdLoad)
{
    M3V128 r;
    u32 i;
    u8* p;
    u64 addr, off;
    u32 sub = immediate(u32);
    IM3Memory memory = immediate(IM3Memory);
    u32 is64;
    u32 width;
    d_m3sOffset(off);
    is64 = immediate(u32);
    d_m3sAddr(is64, addr);

    switch (sub) {
    case 0x00: width = 16; break;
    case 0x07: width = 1; break;
    case 0x08: width = 2; break;
    case 0x09: case 0x5c: width = 4; break;
    default: width = 8; break;
    }
    p = m3s_ea(memory, addr, off, width);
    if (M3_UNLIKELY(not p)) {
        newTrap(m3Err_trapOutOfBoundsMemoryAccess);
    }
    memset(&r, 0, sizeof(r));
    switch (sub) {
    case 0x00: memcpy(&r, p, 16); break;
    case 0x01: for (i = 0; i < 8; ++i) r.sh[i] = (i8)p[i]; break;
    case 0x02: for (i = 0; i < 8; ++i) r.h[i] = p[i]; break;
    case 0x03: for (i = 0; i < 4; ++i) { i16 v; memcpy(&v, p + 2 * i, 2); r.sw[i] = v; } break;
    case 0x04: for (i = 0; i < 4; ++i) { u16 v; memcpy(&v, p + 2 * i, 2); r.w[i] = v; } break;
    case 0x05: for (i = 0; i < 2; ++i) { i32 v; memcpy(&v, p + 4 * i, 4); r.sd[i] = v; } break;
    case 0x06: for (i = 0; i < 2; ++i) { u32 v; memcpy(&v, p + 4 * i, 4); r.d[i] = v; } break;
    case 0x07: for (i = 0; i < 16; ++i) r.b[i] = p[0]; break;
    case 0x08: for (i = 0; i < 8; ++i) memcpy(&r.h[i], p, 2); break;
    case 0x09: for (i = 0; i < 4; ++i) memcpy(&r.w[i], p, 4); break;
    case 0x0a: for (i = 0; i < 2; ++i) memcpy(&r.d[i], p, 8); break;
    case 0x5c: memcpy(&r.w[0], p, 4); break;
    case 0x5d: memcpy(&r.d[0], p, 8); break;
    }
    d_m3V128Put(r);
    nextOp();
}

/* memory, offset (2 words), is64, addr, value */
d_m3Op(SimdStore)
{
    u8* p;
    u64 addr, off;
    IM3Memory memory = immediate(IM3Memory);
    u32 is64;
    d_m3sOffset(off);
    is64 = immediate(u32);
    d_m3sAddr(is64, addr);
    p = m3s_ea(memory, addr, off, 16);
    if (M3_UNLIKELY(not p)) {
        newTrap(m3Err_trapOutOfBoundsMemoryAccess);
    }
    memcpy(p, slot_ptr(u8), 16);
    nextOp();
}

/* sub, lane, memory, offset (2 words), is64, addr, vector, dst */
d_m3Op(SimdLoadLane)
{
    M3V128 v;
    u8* p;
    u64 addr, off;
    u32 sub = immediate(u32);
    u32 lane = immediate(u32);
    IM3Memory memory = immediate(IM3Memory);
    u32 is64;
    u32 width = 1u << (sub - 0x54);
    d_m3sOffset(off);
    is64 = immediate(u32);
    d_m3sAddr(is64, addr);
    d_m3V128Get(v);
    p = m3s_ea(memory, addr, off, width);
    if (M3_UNLIKELY(not p)) {
        newTrap(m3Err_trapOutOfBoundsMemoryAccess);
    }
    memcpy(&v.b[lane * width], p, width);
    d_m3V128Put(v);
    nextOp();
}

/* sub, lane, memory, offset (2 words), is64, addr, vector */
d_m3Op(SimdStoreLane)
{
    M3V128 v;
    u8* p;
    u64 addr, off;
    u32 sub = immediate(u32);
    u32 lane = immediate(u32);
    IM3Memory memory = immediate(IM3Memory);
    u32 is64;
    u32 width = 1u << (sub - 0x58);
    d_m3sOffset(off);
    is64 = immediate(u32);
    d_m3sAddr(is64, addr);
    d_m3V128Get(v);
    p = m3s_ea(memory, addr, off, width);
    if (M3_UNLIKELY(not p)) {
        newTrap(m3Err_trapOutOfBoundsMemoryAccess);
    }
    memcpy(p, &v.b[lane * width], width);
    nextOp();
}

#endif /* d_m3HasSIMD */

#endif /* m3_exec_simd_h */
