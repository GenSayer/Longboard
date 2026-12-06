/*
 * dav1d configuration for the NetSurf legacy-Windows port, written by hand
 * from dav1d's meson.build (dav1d is BSD 2-clause, see dav1d-1.5.4/COPYING).
 *
 * C only (no assembly), 8 and 16 bpc (10/12-bit), single-threaded, no
 * logging to stderr (a GUI program has none).
 */
#ifndef NS_DAV1D_CONFIG_H
#define NS_DAV1D_CONFIG_H

#define ARCH_AARCH64 0
#define ARCH_ARM 0
#define ARCH_LOONGARCH 0
#define ARCH_LOONGARCH32 0
#define ARCH_LOONGARCH64 0
#define ARCH_PPC64LE 0
#define ARCH_RISCV 0
#define ARCH_RV32 0
#define ARCH_RV64 0
#define ARCH_X86 0
#define ARCH_X86_32 0
#define ARCH_X86_64 0

#define CONFIG_8BPC 1
#define CONFIG_16BPC 1
#define CONFIG_LOG 0

#define ENDIANNESS_BIG 0
#define HAVE_ASM 0
#define TRIM_DSP_FUNCTIONS 0

#define HAVE_ALIGNED_ALLOC 0
#define HAVE_C11_GENERIC 0
#define HAVE_CLOCK_GETTIME 0
#define HAVE_DLSYM 0
#define HAVE_ELF_AUX_INFO 0
#define HAVE_GETAUXVAL 0
#define HAVE_IO_H 1
#define HAVE_MEMALIGN 0
#define HAVE_POSIX_MEMALIGN 0
#define HAVE_PTHREAD_GETAFFINITY_NP 0
#define HAVE_PTHREAD_NP_H 0
#define HAVE_PTHREAD_SETAFFINITY_NP 0
#define HAVE_PTHREAD_SETNAME_NP 0
#define HAVE_PTHREAD_SET_NAME_NP 0
#define HAVE_SIGACTION 0
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 0

/* 64-bit constants (ns_c89.h, force-included in the port's builds,
 * defines these for MSVC as x##i64) */
#ifndef NS_U64C
#define NS_U64C(x) x##ULL
#define NS_I64C(x) x##LL
#endif

/* old MSVC has no _aligned_malloc: mem.h's own aligned allocator */
#define NS_DAV1D_OWN_ALIGNED_ALLOC 1

/* no threads: no-op locks in src/thread.h, plain atomics in stdatomic.h */
#define NS_DAV1D_NO_THREADS 1

/* old CRTs lack some errno values; these are the values later MSVC CRTs use */
#include <errno.h>
#ifndef ENOSYS
#define ENOSYS 40
#endif
#ifndef ENOPROTOOPT
#define ENOPROTOOPT 109
#endif

#endif
