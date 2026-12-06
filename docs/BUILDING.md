# Building Longboard

Longboard is built with Microsoft Visual C++ and NMAKE. The generated
makefiles (`port/build/msvc/gen/`) and generated sources (`port/generated/`)
are in the repository, so a build host needs only the compiler: no Python,
Perl or Unix tools.

## Compilers

The compilers are not in the repository (they are not redistributable).
Any of these works; put it in `comp/` or anywhere else and set up its
environment (PATH, INCLUDE, LIB) in a command prompt:

| Target | Compiler |
|--------|----------|
| x86 (Windows 95 and NT) | Visual C++ 6.0, or Visual C++ 4.x |
| MIPS, Alpha, PowerPC NT | Visual C++ 4.x for that CPU (or its cross compiler) |
| AMD64 (Windows XP x64, Server 2003 x64 and later) | Platform SDK for Windows Server 2003 SP1 (`SetEnv /X64`), or a later Visual C++ |
| IA64 | Platform SDK (February 2003) |
| AXP64 (64-bit Alpha) | Platform SDK for Windows 2000 RC2, with `CL=-Ap64` |
| ARM64 | Visual C++ 2022 |
| ARM | Visual C++ 2022 with Windows SDK 10.0.22621 or older (later SDKs have no 32-bit ARM libraries) |

## Building

From the top of the tree, in a prompt with the compiler set up:

    build.cmd                   libraries and longboard.exe for this CPU
    build.cmd i386              x86
    build.cmd ALPHA debug       Alpha, unoptimised with debug information
    build.cmd static            AVIF, JPEG XL, WebP and MPEG-2 decoders
                                linked into longboard.exe instead of DLLs
    build.cmd i386 check        build and run the tests

`build.cmd` lists all its options at the top. Output goes to
`port\out\Rel_CPU_clNNNN` (or `Dbg_...`), NNNN being the compiler version:
`longboard.exe`, its `.map`, and the decoder DLLs (`lbavif.dll`,
`lbjxl.dll`, `lbwebp.dll`, `lbaudio.dll`, `lbvideo.dll`, `lbmpeg2.dll`).
Copy the exe and the DLLs together.

On a Windows 9x build host, where `.cmd` files do not run, use NMAKE
directly from `port\build\msvc`:

    nmake /f netsurf.mak CPU=i386

## After changing the sources

These need Python 3 on a development machine (not on the build host):

- adding or removing source files, or changing include paths or defines:
  edit `port/tools/components.json`, then run `python port/tools/genmak.py`;
- changing `core/netsurf/frontends/win32legacy/res/` or
  `core/netsurf/resources/FatMessages`: run `python port/tools/genres.py`;
- changing a `.js` part of the JavaScript binding: run
  `python port/tools/js2c.py X.js X_js.h ns_X_js` for it.

NMAKE does not track header dependencies: after changing a header, delete
the objects that include it (in `port\out\...\obj`) before building.

`python port/tools/c89lint.py` checks that the code stays C89 for the old
compilers.

## AAC and H.264

Official builds have no AAC or H.264 decoder. `build.cmd aac` makes a
build that uses the operating system's AAC decoder when there is one
(Media Foundation or DirectShow); it is for local use only. No AAC or
H.264 decoder source is in the tree.
