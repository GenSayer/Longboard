# Rules for AI agents (and anyone else) working on Longboard

Longboard is NetSurf ported to classic Windows: Windows 95 and NT 3.51 on
x86, NT on MIPS, Alpha and PowerPC, and 64-bit Windows down to Windows XP
64-Bit Edition. Every change must still build with **Visual C++ 4.1**
and run on **Windows 95 RTM and NT 3.51**. Code that builds and runs on a
modern PC proves nothing here. Read [README.md](README.md),
[docs/BUILDING.md](docs/BUILDING.md) and [port/README.md](port/README.md)
before changing anything.

If a rule below stops you doing what you were asked, stop and say so.
Don't work around it.

## The language: C89, as Visual C++ 4.1 and 6 understand it

All C in `core/`, `thirdparty/` and `port/` is C89. In particular:

- `/* */` comments only, never `//`.
- Declarations at the start of a block, before any statement. No
  declarations in `for (...)`.
- No designated initialisers (`.x = 1`, `[3] = 1`), no compound literals,
  no variable-length arrays, no flexible array members in new code, no
  mixed declarations and code, no trailing comma in an `enum`.
- No `inline` (use `NS_INLINE`), no `restrict`/`__restrict`, no
  `_Bool` (`bool` is the `port/include/c89/stdbool.h` shim, an unsigned
  char: convert to it with `!= 0` or `!!`, never from a float or a
  pointer), no variadic macros (`...` in `#define`), no `static_assert`
  (use `NS_STATIC_ASSERT`), no `__func__`.
- 64-bit integers: `ns_int64`/`ns_uint64`, constants written with
  `NS_I64C()`/`NS_U64C()` (`LL` and `ULL` suffixes don't exist in MSVC
  4/6). Unsigned 64-bit to `double`: `ns_u64_to_double()` (MSVC error
  C2520).
- No C99 library functions without checking `port/include/ns_c89.h`
  first: it maps `snprintf`, `lround`, `powf` and the like for the old
  C library. `M_PI` is not defined. A function the old headers lack still
  compiles (warning C4013) and then returns garbage for a `float` result:
  treat C4013 as an error.
- No C++ in the browser. No compiler-specific attributes, no `<intrin.h>`
  intrinsics outside the guarded spots that already exist.
- Every translation unit gets `port/include/ns_c89.h` force-included.
  Don't include `<stdint.h>`/`<inttypes.h>` expecting the system's: the
  port supplies its own under `port/include/`.

## Floating point on MSVC 4.x/6

- x87 comparisons with a NaN come out wrong. Where a NaN can arrive
  (parsers, JavaScript, SVG), test with `ns_isnan()` and compare with
  `ns_deq`/`ns_dlt`/... (`ns_c89.h`); QuickJS has its own `JS_D*` macros.
- A `-0.0` literal folds to `+0.0`: build it from its bit pattern.
- See "MSVC 4.x/6 floating-point bugs" and "MSVC 4.1 code-generation and
  library bugs" in `port/README.md` before touching numeric code.

## The Windows API: Windows 95 RTM and NT 3.51 are the floor

- Static imports may only use functions that exist on **both** Windows 95
  RTM and NT 3.51. Today `longboard.exe` imports only kernel32, user32,
  gdi32, comctl32 (as on NT 3.51), comdlg32, shell32 and **wsock32**;
  keep it that way (even advapi32 is looked up at run time). Anything newer
  (`AlphaBlend`, `GradientFill`, `SetWorldTransform`,
  `AddFontMemResourceEx`, `InitCommonControlsEx`, CryptoAPI,
  `GetSystemTimeAsFileTime` and so on) is looked up at run time with
  `LoadLibrary`/`GetProcAddress`, with a fallback that still works when it
  is missing. Drawing effects are done in software into DIB sections.
- Not available at all: `ws2_32.dll` (use wsock32), `msvcrt.dll` (the C
  library is linked statically), `msimg32`, `shlwapi`, `uxtheme`,
  `usp10`, `crypt32`, `bcrypt`, `iphlpapi`.
- Use the ANSI (`...A`) API. Windows 9x has almost no Unicode (`...W`)
  functions.
- Check a built exe or DLL with
  `python port/tools/peimports.py -p nt351-x86-supplied <file>`: it
  fails on any static import that NT 3.51 lacks (export lists in
  `port/tools/profiles/nt351-x86-supplied/`).
- The subsystem version stays 4.0.

## Every target must keep building

- The targets: i386 with **both** Visual C++ 6 and 4.1, MIPS, Alpha and
  PowerPC with Visual C++ 4.x, AMD64, IA64, AXP64, ARM64 and ARM. See the
  table in `docs/BUILDING.md`.
- Keep 64-bit code clean: no `long` or `DWORD` to hold a pointer or a
  `size_t`, no pointer truncation. Windows is LLP64 (`long` is 32-bit).
- The MSVC 4.x RISC optimisers (PowerPC especially) have bugs that x86
  never shows; existing workarounds are marked in the source and in
  `port/README.md`. Don't "clean them up".
- `build.cmd` and the generated makefiles must run on the oldest NT
  command interpreters and under NMAKE: no `call :label`, `pushd`,
  `if /i`, `exit /b`, and no `|`, `<` or `>` even in `rem` lines.
- The `static` build option (decoders linked into the exe) must keep
  working, as must the decoder DLL split (`lbavif`, `lbjxl`, `lbwebp`,
  `lbaudio`, `lbvideo`, `lbmpeg2`, loaded lazily through `nsdll.h`).

## Checks to run

From the top of the tree, with Python 3:

```
python port/tools/c89lint.py        # C89 gate; counts may only go down
python port/tools/boolaudit.py      # conversions the bool shim gets wrong
python port/tools/gensrc.py --check # generated sources up to date
sh port/tools/run_host_tests.sh     # host tests
```

gcc's lint approximates MSVC; it is not the final word. A change is
checked when it has been built with Visual C++ 6 **and** 4.1 for i386,
and, for anything not x86-specific, by a RISC and a 64-bit compiler. Say
plainly which of those you did and did not do.

## Generated files

- Sources, include paths or defines changed: edit
  `port/tools/components.json`, then `python port/tools/genmak.py`. Don't
  hand-edit `port/build/msvc/gen/`.
- Resources (`core/netsurf/frontends/win32legacy/res/`, including
  `licence.html`) or `core/netsurf/resources/FatMessages`: run
  `python port/tools/genres.py`, and delete `netsurf.res` in the output's
  `obj\netsurf-app` before building.
- A `.js` part of the JavaScript binding: rebuild its `_js.h` with
  `port/tools/js2c.py`. That JavaScript runs on QuickJS, written in the
  browser's own style; check it works on the old CPUs too (no huge regex
  or allocation costs per page).
- NMAKE does not track headers: after changing one, delete the objects
  that include it.
- libcss: a new property's entry goes at the **end** of `dispatch.c`
  (indexed by opcode).

## Code from other projects: licence compatibility

Longboard is distributed under the **GNU GPL, version 2 only**. Code or
data from another project can only go in if its licence lets it be part of
a GPL v2 program. Check the licence **before** using anything, and say in
your answer what it is.

- **Compatible:** MIT, BSD (2- and 3-clause), ISC, zlib, libpng, IJG,
  Unicode, public domain, CC0, MIT-0, GPL v2, "GPL v2 or later", LGPL v2.1
  or "v2 or later", and MPL 2.0 **without** the "Incompatible With
  Secondary Licenses" notice.
- **Incompatible: do not copy code or data from projects under**
  - GPL v3 only, LGPL v3 only, or AGPL (any version);
  - Apache 2.0 (its patent and notice terms conflict with GPL v2);
  - MPL 2.0 files marked "Incompatible With Secondary Licenses", MPL 1.x,
    EPL, CDDL;
  - source-available, "non-commercial", "no derivatives" or custom
    licences, and CC BY-SA or CC BY-NC for code;
  - no licence at all, or a licence you cannot find or are unsure of.
    No licence means all rights reserved: ask the project first.
- A project that is dual-licensed may be used under the compatible choice
  only; say which one.
- Reading an incompatible project to understand behaviour or a spec is
  fine; copying, translating or closely paraphrasing its code is not.
  Write such code from the specification instead.
- Anything taken or closely adapted from a compatible project gets a
  comment at the spot naming the project, the file, the commit if known
  and the licence, **and** an entry in both `CREDITS.md` and the
  about:licence page (`core/netsurf/frontends/win32legacy/res/licence.html`).
- Keep every upstream copyright header and author line exactly as it is.
  Mark the port's changes in upstream files in place (the existing
  "NetSurf port" / "legacy-Windows port" comments).
- No AAC or H.264 decoder source in the tree, and none in official
  builds.
- Test files in `port/test/` must be made for the project or come with a
  clear, compatible licence: no screenshots of real sites, no logos, no
  fonts or media of unknown origin.
- The one exception to the incompatible list: test data that is never
  built into the program or shipped in a release may be under a licence
  such as Apache 2.0, if that licence allows redistribution and its full
  text sits beside the file (as `port/test/wasm_features.LICENSE.txt`
  does for `wasm_features.html`). Code that is compiled, linked or
  embedded in the program never qualifies.

## Don'ts

- Don't add dependencies, build systems (CMake, autotools), or tools the
  build host would need. The build host needs only the compiler.
- Don't raise the minimum OS, CPU or compiler, even "just a little".
- Don't commit compilers, SDKs, build output or release zips; `.gitignore`
  lists what stays out of the repository.
- Don't reformat or reindent code you are not changing, and don't
  "modernise" C89 code.
- Don't call a change tested if it was only linted or only built with a
  modern compiler.
