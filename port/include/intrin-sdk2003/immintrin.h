/*
 * immintrin.h - for the AMD64 compiler of the Windows Server 2003 SP1
 * Platform SDK, which stops at SSE2 (<emmintrin.h>).  No AVX code reaches
 * this compiler (jxldec's SIMD kernels are scalar on every MSVC).
 */
#ifndef NS_IMMINTRIN_SDK2003_H
#define NS_IMMINTRIN_SDK2003_H
#include <emmintrin.h>
#endif
