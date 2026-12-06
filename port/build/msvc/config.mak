# config.mak - settings shared by every makefile in port\build\msvc
#
# Hand-written for every NMAKE from Visual C++ 4.x onwards, so: no
# inference-rule tricks, inline response files for every tool call (the
# 127-character COMMAND.COM limit on a 9x build host never bites), always
# named (@<<dir\name.rsp): NMAKE 1.6x/6.x allow only 676 anonymous inline
# files per run, and the ready components need nearly 800.  And
# output directories made while the makefile is read.
#
# Command-line macros (all optional):
#
#   CPU=i386|MIPS|ALPHA|PPC|AXP64|IA64|AMD64|ARM|ARM64
#               target; default from PROCESSOR_ARCHITECTURE
#   DEBUG=1     unoptimised, /Zi, /debug
#   QJSOPT=1    leave quickjs.c's guarded functions optimised
#   QJSOPT=0    force those guards on, whatever the compiler
#               (default: on for MSVC older than 6 on non-x86)
#   STATIC=1    link the AVIF, JPEG XL and WebP decoders into longboard.exe
#               instead of building them as DLLs; output in ..._static
#   SUBSYS=x.y  stamp a subsystem version; default is the linker's own,
#               which is what keeps the Windows 95 / NT 4 look on 4.x
#               toolchains (as the VNC Windows sources' msvc4.inc does)
#
# Output goes to port\out\Rel_<CPU> or Dbg_<CPU>, so builds for different
# CPUs and compilers live side by side.

!IF "$(CPU)" == ""
!IF "$(PROCESSOR_ARCHITECTURE)" == "MIPS"
CPU=MIPS
!ELSEIF "$(PROCESSOR_ARCHITECTURE)" == "ALPHA"
CPU=ALPHA
!ELSEIF "$(PROCESSOR_ARCHITECTURE)" == "ALPHA64"
CPU=AXP64
!ELSEIF "$(PROCESSOR_ARCHITECTURE)" == "PPC"
CPU=PPC
!ELSEIF "$(PROCESSOR_ARCHITECTURE)" == "IA64"
CPU=IA64
!ELSEIF "$(PROCESSOR_ARCHITECTURE)" == "AMD64"
CPU=AMD64
!ELSEIF "$(PROCESSOR_ARCHITECTURE)" == "ARM"
CPU=ARM
!ELSEIF "$(PROCESSOR_ARCHITECTURE)" == "ARM64"
CPU=ARM64
!ELSE
CPU=i386
!ENDIF
!ENDIF

PORT=..\..
ROOT=..\..\..


# ---- what compiler is this? ---------------------------------------------
#
# /EP /P writes the preprocessed ccprobe.c to ccprobe.i in this directory,
# defining NS_CC_VER (_MSC_VER) and NS_CC_CPU (what it generates code for).
# Works on Visual C++ 4.1 through current (checked 2026-11-03).

!IF [cl /nologo /EP /P ccprobe.c]
!ERROR could not run cl - set up the Visual C++ environment for $(CPU) first
!ENDIF
!INCLUDE ccprobe.i
!IF [del ccprobe.i]
!ENDIF

!IF "$(NS_CC_CPU)" != "$(CPU)"
!ERROR the cl in PATH generates $(NS_CC_CPU) code but CPU=$(CPU); set up the Visual C++ environment for $(CPU)
!ENDIF

# One output tree per CPU *and* compiler version, so objects from different
# compilers are never mixed (nmake would otherwise see another compiler's
# objects as up to date).
!IF "$(DEBUG)" == "1"
OUTDIR=$(PORT)\out\Dbg_$(CPU)_cl$(NS_CC_VER)
!ELSE
OUTDIR=$(PORT)\out\Rel_$(CPU)_cl$(NS_CC_VER)
!ENDIF
# PINT=1: Windows NT 4.0 on ARM with the PINT 4.0 SDK, a current ARM
# compiler with the headers and C run-time of NT 4.0 (build.cmd PINT)
!IF "$(PINT)" == "1"
!IF "$(CPU)" != "ARM"
!ERROR PINT=1 needs CPU=ARM
!ENDIF
!IF "$(DEBUG)" == "1"
OUTDIR=$(PORT)\out\Dbg_PINT_cl$(NS_CC_VER)
!ELSE
OUTDIR=$(PORT)\out\Rel_PINT_cl$(NS_CC_VER)
!ENDIF
!ENDIF

# STATIC=1 (build.cmd ... static): the AVIF, JPEG XL and WebP decoders
# linked into longboard.exe instead of lbavif.dll, lbjxl.dll and lbwebp.dll
# (see app.inc and port\include\nsdll.h).  netsurf-core is compiled
# differently for it, so a static build has its own output tree.
!IF "$(STATIC)" == "1"
OUTDIR=$(OUTDIR)_static
NS_CODEC_CFLAGS=/DNS_STATIC_CODECS
!ELSE
NS_CODEC_CFLAGS=
!ENDIF

# AAC=1 (build.cmd ... aac): AAC through the operating system's decoder
# (Media Foundation or DirectShow), found at run time, in lbaudio.dll
# (port\src\nsaudio\nsaac.h).  Not for official
# binaries, so it has its own output tree.  No AAC decoder is in the tree.
NSAUDIO_AAC_CFLAGS=
!IF "$(AAC)" == "1"
OUTDIR=$(OUTDIR)_aac
NSAUDIO_AAC_CFLAGS=/DNSAUDIO_AAC_OS
!ENDIF

!IF [if not exist $(PORT)\out\nul mkdir $(PORT)\out]
!ENDIF
!IF [if not exist $(OUTDIR)\nul mkdir $(OUTDIR)]
!ENDIF
!IF [if not exist $(OUTDIR)\obj\nul mkdir $(OUTDIR)\obj]
!ENDIF
!IF [if not exist $(OUTDIR)\lib\nul mkdir $(OUTDIR)\lib]
!ENDIF

# NMAKE doesn't see flag changes, so a stamp records the QJSOPT setting that
# quickjs.obj was built with; a different setting drops the object.
!IF "$(QJSOPT)" == "1"
QJS_MODE=o2opt
QJS_CFLAGS=/DNS_QJS_OPT=1
!ELSEIF "$(QJSOPT)" == "0"
QJS_MODE=o2noopt
QJS_CFLAGS=/DNS_QJS_OPT=0
!ELSE
QJS_MODE=o2default
QJS_CFLAGS=
!ENDIF
!IF [if not exist $(OUTDIR)\obj\qjsmode.$(QJS_MODE) if exist $(OUTDIR)\obj\quickjs\quickjs.obj del $(OUTDIR)\obj\quickjs\quickjs.obj]
!ENDIF
!IF [if exist $(OUTDIR)\obj\qjsmode.o2opt del $(OUTDIR)\obj\qjsmode.o2opt]
!ENDIF
!IF [if exist $(OUTDIR)\obj\qjsmode.o2noopt del $(OUTDIR)\obj\qjsmode.o2noopt]
!ENDIF
!IF [if exist $(OUTDIR)\obj\qjsmode.o2default del $(OUTDIR)\obj\qjsmode.o2default]
!ENDIF
!IF [echo x> $(OUTDIR)\obj\qjsmode.$(QJS_MODE)]
!ENDIF


# ---- per-CPU -------------------------------------------------------------
#
# No CPU define is passed: the compiler sets _M_IX86 / _M_MRX000 / _M_ALPHA
# / _M_PPC / _M_IA64 / _M_AMD64 / _M_ARM / _M_ARM64, and windows.h derives
# _X86_ and friends from those.

ARCH_CFLAGS=
!IF "$(CPU)" == "i386"
!IF $(NS_CC_VER) < 1300
MACHINE=I386
!ELSE
MACHINE=X86
!ENDIF
!ELSEIF "$(CPU)" == "MIPS"
MACHINE=MIPS
!ELSEIF "$(CPU)" == "ALPHA"
MACHINE=ALPHA
# /QAieee: IEEE results (infinity, NaN, denormals) instead of float traps.
# Without it a JavaScript division by zero (JS_CallInternal's divt) killed
# release builds on bbc.co.uk; QuickJS and dtoa depend on IEEE behaviour.
ARCH_CFLAGS=/QAieee
!ELSEIF "$(CPU)" == "PPC"
MACHINE=PPC
!ELSEIF "$(CPU)" == "AXP64"
# 64-bit Alpha: MACHINE=ALPHA64, as the 64-bit VNC Windows sources' nt.inc
# links it.  /QAieee as for ALPHA above.  The
# Win2000 RC2 Platform SDK compiler (13.00) has no __declspec(deprecated),
# which libpng's headers use from 13.00 on: those markers are left empty.
MACHINE=ALPHA64
ARCH_CFLAGS=/QAieee /DPNG_DEPRECATED= /DPNG_PRIVATE=
!ELSEIF "$(CPU)" == "IA64"
MACHINE=IA64
!ELSEIF "$(CPU)" == "AMD64"
!IF $(NS_CC_VER) < 1400 || "$(NS_CC_PRE2005)" == "1"
MACHINE=AMD64
!ELSE
MACHINE=X64
!ENDIF
!ELSEIF "$(CPU)" == "ARM"
MACHINE=ARM
# Visual C++ 2012+ refuses desktop Win32 code for 32-bit ARM without this.
ARCH_CFLAGS=/D_ARM_WINAPI_PARTITION_DESKTOP_SDK_AVAILABLE=1
!ELSEIF "$(CPU)" == "ARM64"
MACHINE=ARM64
!ELSE
!ERROR CPU must be i386, MIPS, ALPHA, PPC, AXP64, IA64, AMD64, ARM or ARM64 (got "$(CPU)")
!ENDIF


# ---- per-compiler --------------------------------------------------------
#
# Shims only where the compiler lacks the header: stdint.h before 2010,
# inttypes.h and stdbool.h before 2013.  The shims #error if they find
# themselves on a newer compiler's path.  The POSIX ones (unistd.h,
# strings.h) are for every MSVC.

SHIM_INC=/I$(PORT)\include\posix
!IF "$(PINT)" == "1"
# NT 4.0's C library is older than any of the shims assume
SHIM_INC=$(SHIM_INC) /I$(PORT)\include\msvc /I$(PORT)\include\msvc-inttypes /I$(PORT)\include\c89
ARCH_CFLAGS=/DNS_CRT_VER=1000
!ELSEIF $(NS_CC_VER) < 1600
SHIM_INC=$(SHIM_INC) /I$(PORT)\include\msvc
!ENDIF
!IF $(NS_CC_VER) < 1800 && "$(PINT)" != "1"
SHIM_INC=$(SHIM_INC) /I$(PORT)\include\msvc-inttypes /I$(PORT)\include\c89
!ENDIF
# The AMD64 compiler of the Server 2003 SP1 Platform SDK is a pre-release of
# Visual C++ 2005 (_MSC_VER 1400): ns_c89.h makes it say 1310, which is what
# it supports, and this folder stands in for the 2005 headers it lacks
# (intrin.h, an SSE2-only immintrin.h, sal.h) in case a library still asks.
!IF "$(NS_CC_PRE2005)" == "1"
SHIM_INC=$(SHIM_INC) /I$(PORT)\include\intrin-sdk2003
!ENDIF

CC_CFLAGS=
!IF $(NS_CC_VER) >= 1400
CC_CFLAGS=/D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_WARNINGS
!ENDIF


# ---- flags ----------------------------------------------------------------

!IF "$(DEBUG)" == "1"
OPT_CFLAGS=/Od /Zi /D_DEBUG
OPT_LFLAGS=/debug
CRT=/MTd
!ELSE
OPT_CFLAGS=/O1 /DNDEBUG
OPT_LFLAGS=
CRT=/MT
!ENDIF

# Everything is built for size except QuickJS, which runs about twice as fast
# at /O2 (port/test/js_bench.html).  x86 only: the other CPUs' compilers have
# known optimizer bugs in this code and /O2 is untested there.
JS_SPEED_CFLAGS=
!IF "$(DEBUG)" != "1" && "$(CPU)" == "i386"
JS_SPEED_CFLAGS=/O2
!ENDIF

# jxldec (JPEG XL) likewise, plus /Ob2 with Visual C++ 6: its small static
# helpers (bit casts, sample conversion) are only inlined with it, about 15%
# of a lossy decode.  Visual C++ 4.1 miscompiles jxldec at /Ob2 (the entropy
# decoder fails on almost every file), so it gets /O2 alone.  x86 only for
# the same reason as QuickJS.
JXL_SPEED_CFLAGS=
!IF "$(DEBUG)" != "1" && "$(CPU)" == "i386"
!IF $(NS_CC_VER) >= 1200
JXL_SPEED_CFLAGS=/O2 /Ob2
!ELSE
JXL_SPEED_CFLAGS=/O2
!ENDIF
!ENDIF

# dav1d and libavif (lbavif.dll) take the same flags as jxldec: about 10%
# faster than /O1 over port/test/avif with both Visual C++ 6 (/O2 /Ob2)
# and 4.1 (/O2), every output identical to the gcc reference
# (port/tools/run_avif_tests.py, 2026-12-01).  Visual C++ 6's /Og bug in
# dav1d's lf_mask.c is worked around in the source, so /O1 and /O2 both
# need that fix.
AVIF_SPEED_CFLAGS=$(JXL_SPEED_CFLAGS)

# brotli (Google's decoder, brotli/c): Visual C++ 6's global optimizer (/Og)
# miscompiles it -- an access violation in ReadHuffmanCode on the first
# br response (found 2026-11-29 with port/test/brotli_test.c, which
# decodes brotli's own test files: /Od and /O1 /Og- pass, /O1 and /O2 crash).
# Visual C++ 4.1 passes either way; /Og- everywhere, as the RISC compilers
# are untested here.
BROTLI_OPT_CFLAGS=/Og-
# The PINT 4.0 SDK has no <intrin.h>: brotli skips it (and the encoder-only
# bit-scan intrinsics) for PINT alone.
!IF "$(PINT)" == "1"
BROTLI_OPT_CFLAGS=$(BROTLI_OPT_CFLAGS) /DNS_BROTLI_NO_INTRIN
!ENDIF

# wasm3 (WebAssembly): an f32 result has to be rounded to single precision
# when it is stored, and before Visual C++ 2005 the x87 code keeps it at full
# precision unless /Op is given (the spec suite's float_exprs and
# conversions tests show it).  /Op was replaced by /fp:precise in 2005.
WASM_FP_CFLAGS=
!IF $(NS_CC_VER) < 1400
WASM_FP_CFLAGS=/Op
!ENDIF

!IF "$(SUBSYS)" == ""
SUBSYS_SUFFIX=
!ELSE
SUBSYS_SUFFIX=,$(SUBSYS)
!ENDIF

CC=cl
LINKEXE=link
LIBEXE=lib
RC=rc

# /MT(d): static CRT, so nothing imports msvcrt.dll (absent before 95 OSR2)
# or crtdll.dll.  /FI force-includes ns_c89.h (works on MSVC 4.1 and later).
CFLAGS=/nologo /W3 $(CRT) $(OPT_CFLAGS) $(ARCH_CFLAGS) $(CC_CFLAGS) $(QJS_CFLAGS) \
	/DWIN32 /D_WINDOWS /DWINVER=0x0400 \
	/I$(PORT)\include $(SHIM_INC) /FIns_c89.h

LFLAGS=/nologo /incremental:no /machine:$(MACHINE) $(OPT_LFLAGS)
!IF "$(NS_CC_PRE2005)" == "1"
# that SDK's compiler and LIBCMT use /GS security cookies, kept in this library
LFLAGS=$(LFLAGS) bufferoverflowu.lib
!ENDIF
LFLAGS_CONSOLE=$(LFLAGS) /subsystem:console$(SUBSYS_SUFFIX)
LFLAGS_WINDOWS=$(LFLAGS) /subsystem:windows$(SUBSYS_SUFFIX)

SYSLIBS=kernel32.lib user32.lib gdi32.lib comdlg32.lib advapi32.lib \
	shell32.lib wsock32.lib
