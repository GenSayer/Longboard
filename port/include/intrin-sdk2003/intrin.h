/*
 * intrin.h - for the AMD64 compiler of the Windows Server 2003 SP1 Platform
 * SDK (_MSC_VER 1400, a pre-release of Visual C++ 2005), which has the
 * intrinsics but no <intrin.h>.  config.mak puts this folder on the include
 * path for that compiler only (ccprobe.c sets NS_CC_PRE2005).
 *
 * The declarations are the ones the SDK's own WinNT.h makes for AMD64, so
 * the two agree when both are included.  Add to them as libraries need.
 */
#ifndef NS_INTRIN_SDK2003_H
#define NS_INTRIN_SDK2003_H

#include <emmintrin.h>

#ifdef __cplusplus
extern "C" {
#endif

long _InterlockedCompareExchange(long volatile *Destination, long ExChange,
		long Comperand);
long _InterlockedIncrement(long volatile *Addend);
long _InterlockedDecrement(long volatile *Addend);
long _InterlockedExchange(long volatile *Target, long Value);
long _InterlockedExchangeAdd(long volatile *Addend, long Value);
unsigned char _BitScanForward(unsigned long *Index, unsigned long Mask);
unsigned char _BitScanReverse(unsigned long *Index, unsigned long Mask);
unsigned char _BitScanForward64(unsigned long *Index, unsigned __int64 Mask);
unsigned char _BitScanReverse64(unsigned long *Index, unsigned __int64 Mask);

#pragma intrinsic(_InterlockedCompareExchange)
#pragma intrinsic(_InterlockedIncrement)
#pragma intrinsic(_InterlockedDecrement)
#pragma intrinsic(_InterlockedExchange)
#pragma intrinsic(_InterlockedExchangeAdd)
#pragma intrinsic(_BitScanForward)
#pragma intrinsic(_BitScanReverse)
#pragma intrinsic(_BitScanForward64)
#pragma intrinsic(_BitScanReverse64)

#ifdef __cplusplus
}
#endif

#endif
