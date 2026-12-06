#if 0
ccprobe.c - asks the compiler in PATH what it is and what it targets.

config.mak runs "cl /nologo /EP /P ccprobe.c" and !INCLUDEs the resulting
ccprobe.i, so every line that survives preprocessing must be valid NMAKE.
Only the #if lines and the assignments below may appear in this file.
#endif
NS_CC_VER=_MSC_VER
#if defined(_M_IX86)
NS_CC_CPU=i386
#elif defined(_M_AMD64) || defined(_M_X64)
NS_CC_CPU=AMD64
#elif defined(_M_IA64)
NS_CC_CPU=IA64
#elif defined(_M_ARM64)
NS_CC_CPU=ARM64
#elif defined(_M_ARM)
NS_CC_CPU=ARM
#elif defined(_M_AXP64) || (defined(_M_ALPHA) && defined(_WIN64))
NS_CC_CPU=AXP64
#elif defined(_M_ALPHA)
NS_CC_CPU=ALPHA
#elif defined(_M_MRX000) || defined(_M_MIPS)
NS_CC_CPU=MIPS
#elif defined(_M_PPC)
NS_CC_CPU=PPC
#else
NS_CC_CPU=unknown
#endif
#if defined(_MSC_FULL_VER) && (_MSC_FULL_VER >= 140000000) && (_MSC_FULL_VER < 140050727)
NS_CC_PRE2005=1
#endif
