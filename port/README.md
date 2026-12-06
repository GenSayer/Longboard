# port/: legacy-Windows build support

Everything needed to build Longboard (NetSurf, its libraries, QuickJS,
wasm3, the TLS stack in `../thirdparty/tls/` and the decoders) with Visual
C++, from MSVC 4.x for Windows 95, NT 3.51 and RISC NT up to current
compilers for x64 and ARM64. The rules every change must follow are in
[../AGENTS.md](../AGENTS.md).

## Building

From the top of the tree, in a command prompt set up for the target CPU's
Visual C++:

```bat
build.cmd i386
```

```bat
build.cmd ALPHA debug
```

```bat
build.cmd AMD64 check
```

The CPUs are `i386 MIPS ALPHA PPC AXP64 IA64 AMD64 ARM ARM64`. Targets:

- `all` (default): the ready components and `longboard.exe`
- `everything`: also the components still being ported
- `netsurf`: `longboard.exe` alone
- `tests`, `check`, `clean`, or a component name
- test programs: `qjs_test`, `t262_test`, `wasm3_test`, `svg_test`,
  `img_test`, `jxl_test`, `avif_test`, `audio_test`, `video_test`,
  `tls_test`

Options:

- `debug`: unoptimised, with debug information.
- `static`: link the decoders into `longboard.exe` and build no DLLs
  (output in a separate `..._static` directory). Otherwise the rarer
  decoders are DLLs next to the exe (`lbavif.dll`, `lbjxl.dll`,
  `lbwebp.dll`, `lbaudio.dll`, `lbvideo.dll`, `lbmpeg2.dll`), loaded the
  first time they are needed; without one, its formats are off.
- `aac`: AAC through the operating system's decoder. Not for official
  binaries.
- `qjsopt` / `qjsnoopt`: leave the QuickJS functions guarded against the
  MSVC 4.x RISC optimizer bugs optimised, or force the guards on (see
  "MSVC 4.x RISC optimizer bugs" below).

Output goes to `port\out\Rel_<CPU>_cl<_MSC_VER>` or `Dbg_...`, one
directory per compiler (for example `Rel_i386_cl1010` for MSVC 4.1), so
switching compilers never links a stale library. Don't run two builds at
once from the same tree: every compiler probe writes
`port\build\msvc\ccprobe.i`.

On a Windows 9x build host, where `.cmd` files don't run, use
`nmake /f netsurf.mak CPU=i386` from `port\build\msvc`. If cmd won't find
`build.cmd` in the current directory, run it as `.\build.cmd`.

Each nmake run first asks `cl` what it is (`ccprobe.c`), stops if the
compiler targets a different CPU than requested, and adds the headers the
compiler lacks: `include\msvc` (stdint, before VS2010),
`include\msvc-inttypes` and `include\c89` (inttypes, stdbool, before
VS2013) and `include\posix` (every MSVC).

A library of more than 40 objects is built in parts (`<name>.lib`,
`<name>_2.lib` ...), listed for linking in `$(<NAME>_LIBS)`: MSVC 4.1's
LIB 3.10 fails at random on bigger libraries ("Internal error during
BuildSymbolTable").

NMAKE does not track headers: after changing one, delete the objects that
include it. After changing `html5_dom.js` (or another `.js` part of the
binding), run `js2c.py` and delete `*qjs_port.obj` in the object trees.

## Layout

| Path | What |
|---|---|
| `include/ns_c89.h` | Portability layer, force-included (`/FI`) into every translation unit: `NS_INLINE`, 64-bit types and constants, MSVC-safe u64 to double, `va_copy`, NaN and infinity, NaN-safe comparisons (`ns_isnan`, `ns_deq`, `ns_dlt` ...), C99 `snprintf`/`strtoll`, the C99 math and float functions old MSVC lacks. Each part switches off on compilers that have the real thing. |
| `include/msvc/stdint.h`, `include/msvc-inttypes/inttypes.h` | For MSVC before 2010 and 2013 |
| `include/c89/stdbool.h` | `bool` as `unsigned char`. Not a real `_Bool`: converting anything but 0 or 1 truncates (`tools/boolaudit.py` finds those conversions). |
| `include/posix/` | `unistd.h`, `strings.h`, `dirent.h`, `sys/time.h`, `iconv.h` for every MSVC |
| `src/ns_c89.c`, `src/ns_posix.c` | Their implementations, strict C89, on calls Windows 95 and NT 3.51 have |
| `src/nsdll.c` | Finds and loads the decoder DLLs from the exe's own directory |
| `src/nsavif/`, `src/nsjxl/`, `src/nswebp/` | `lbavif.dll` (dav1d + libavif), `lbjxl.dll` (jxldec), `lbwebp.dll` (libwebp), behind `include/nsavif.h`, `nsjxl.h`, `nswebp.h` |
| `src/nsaudio/` | `lbaudio.dll`: WAV and FLAC (dr_libs), MP1/2/3 (libmad), Ogg Vorbis and Opus behind `include/nsaudio.h`. AAC (`nsaac.c`, `aac_*.c`) only in the `aac` build, through the OS decoder |
| `src/nsvideo/` | `lbvideo.dll` (MPEG-1, Theora, VP8, VP9, AV1 and their sound) and `lbmpeg2.dll` (MPEG-2) behind `include/nsvideo.h` and `nsmpeg2.h` |
| `stage/include/` | Forwarding headers at the paths an installed library would have (`dom/bindings/...`, `webp/...`) |
| `config/` | Hand-written or stock configuration headers for the libraries whose build would generate them (dav1d, expat, libharu, libjpeg, libmad, libmpeg2, libogg, libpng, libvpx, libwebp), and a fixed `testament.h` for NetSurf |
| `build/msvc/` | `netsurf.mak` (top), `config.mak` (CPU and compiler detection, flags), `port.inc` (ns_c89 and the test programs), `app.inc` (`longboard.exe` and the DLLs), and `gen/`, one `.inc` per component, **generated** |
| `generated/` | Generated library sources and the frontend's staged resources, **generated**, committed so build hosts need no perl, gperf or Python |
| `test/` | Test programs and pages (below) |
| `tools/` | Build, lint and test tools (below) |

### Tools

| Tool | What |
|---|---|
| `components.json` | The one description of every component: sources, include dirs, defines, deps, `ready`, and the lint's accepted categories, each with its reason |
| `genmak.py` | Writes `build/msvc/gen/*.inc` from components.json |
| `gensrc.py` | Runs the libraries' generators into `generated/` (`--check` compares) |
| `genres.py` | Stages the frontend's resources into `generated/win32legacy`: bitmaps as DIBs that NT 3.51 and Windows 95 load, `FatMessages` split into gzipped `<lang>/Messages` |
| `kwtable.py` | Stand-in for gperf: a `.gperf` file as strict C89 |
| `js2c.py` | A `.js` part of the JavaScript binding as a C header |
| `genanchors.py` | Writes `thirdparty/tls/core/ostls_b3_anchors.c` (the built-in root certificates) from a PEM bundle such as curl's cacert.pem |
| `c89lint.py` | C89 lint gate (gcc) with a ratchet baseline, `lint_baseline.json` |
| `boolaudit.py` | Conversions to the shim's `bool` that could see a value other than 0 or 1 |
| `clex.py`, `desig.py`, `wrapdecl.py`, `nslog_wrap.py`, `m3log_wrap.py` | C89 fixers: `//` comments, enum commas, loop and mixed declarations, designated initialisers, variadic logging macros |
| `objcmp.py` | Proves an edit changed no code by comparing gcc objects from git HEAD and the working tree |
| `fpcmp.py` | Lists every floating-point comparison, for the NaN audit (below) |
| `peimports.py` | Checks a PE's static imports against an OS's export lists (`profiles/`) |
| `ppcdis.py`, `ppc_scan_clobber.py`, `ppc_scan_retval.py` | PowerPC PE disassembler and scanners for the MSVC 4.x RISC optimizer bugs (below) |
| `extdirs.py` | Where tools find other projects' checkouts, which are not in this repository: web-platform-tests (`WPT_ROOT`), ICU (`ICU_ROOT`), test262 (`TEST262_ROOT`), `sitecopy.py`'s copies (`SITECOPIES`). Unset, the folder of that name under `LONGBOARD_EXT` (default `refs` at the top of the tree, which git ignores) |
| `run_host_tests.sh` | Host tests (gcc): ns_c89 and the kwtable tables |
| `run_img_tests.sh OUTDIR` | libnsgif's and libnsbmp's test images, valid and fuzzed, through the MSVC-built decoders |
| `run_svg_tests.sh BUILD...` | libsvgtiny's 903 test images through `svg2mvg` on several builds, compared with each other and with libsvgtiny's reference files (`mvgcmp.py` allows MSVC's number spellings) |
| `run_qjs_tests.sh`, `run_qjs_builtin.sh` | QuickJS's own tests through `qjs_run`, per build |
| `run_jxl_tests.py OUTDIR DIR` | Each `NAME.jxl` against `NAME.ref.ppm` (`test/jxl/matrix`) |
| `run_avif_tests.py EXE REFLIST DIR...` | MD5s of the decoded planes against `test/avif/ref_md5.txt`, from a gcc build of the untouched libraries |
| `run_audio_tests.py EXE` | The audio corpus against `test/media/audio_ref.txt`; `--vm DIR` checks a run from an NT VM |
| `run_video_tests.py EXE` | The video clips against ffmpeg's decode (PSNR), plus seeking |
| `wsecho.py` | Serves `port/test` over HTTP and HTTPS with byte ranges and a WebSocket echo, for the test pages and the VMs (`--lan`) |
| `sitecopy.py`, `css3t.py`, `h5co.py` | Local copies of css3test.com, browserscore.dev and html5test.co, and runners for them |
| `jsregress.py`, `nsprof.c`, `nsprof.py` | JS regression checks and a sampling profiler (below) |

## Workflow for porting a component

1. `python port/tools/c89lint.py -c <component> -v` lists every C89
   problem (gcc approximates MSVC 4.x/6 here).
2. Fix them, with `clex.py` for the mechanical ones. When a library's
   generated file is committed, fix the generator and regenerate.
3. Prove the edits changed nothing: run the library's own tests on the
   original and the edited source, or compare the objects (`objcmp.py`).
4. A current Visual C++ (`build.cmd i386 <component>`) finds Windows
   portability problems gcc can't: POSIX headers, GNU extensions.
5. When the lint is clean, set `"ready": true` in components.json, run
   `genmak.py`, and record the lower counts with
   `c89lint.py --update-baseline`.
6. Build with MSVC 4.1 and 6 and check the result with `peimports.py`.

After adding or removing source files, or changing components.json,
re-run `genmak.py`. After changing a generator's input, re-run
`gensrc.py`.

## Gates

```bash
sh port/tools/run_host_tests.sh
```

```bash
python port/tools/c89lint.py
```

```bash
python port/tools/gensrc.py --check
```

```bash
python port/tools/boolaudit.py
```

```bash
python port/tools/peimports.py -p nt351-x86-supplied path/to/longboard.exe
```

## Test results (2026-12-06, i386, MSVC 6 and 4.1)

| Test | Result |
|---|---|
| `check` (ns_c89) | 57/57 |
| JPEG XL, `test/jxl/matrix` | 30/30 |
| AVIF | 92/92 match the reference |
| audio corpus, video clips | 0 failed |
| QuickJS `tests/*.js` | 83 of 88: the rest are 4 negative tests `qjs_run` counts as failures and `test_builtin.js`, which needs a `qjs` global (`run_qjs_builtin.sh`: 26 of 30 sections) |
| libsvgtiny, 903 images | no crashes or hangs; 29 differ from gcc by float precision |
| libnsgif, libnsbmp (MSVC 6) | 0 errors |

The `orig` mode of `run_qjs_tests.sh` and `run_svg_tests.sh` builds the
untouched libraries from each library's own git repository, which this
tree does not carry; without them, compare `port` with the MSVC builds.

## Test site copies

`sitecopy.py` keeps local copies of css3test.com, browserscore.dev and
html5test.co, for checking a build against fixed versions of the sites.
Fetch them into a folder outside the repository, then serve them and open
http://127.0.0.1:8771/ (css3test), 8772 (browserscore) or 8773
(html5test.co):

```bash
python port/tools/sitecopy.py fetch DIR
```

```bash
python port/tools/sitecopy.py serve DIR
```

## JS regression checks

For any change to QuickJS, libdom or the JS binding, compare a build from
before the change with one after, made with the same compiler. The tools
need a native Windows Python.

`jsregress.py` runs the exe over a local copy of html5test, the DOM probe
and `port/test/js_bench.html`, fails if the score, any test result, the
probe or the bench checksum changes, and prints timings side by side.
`MIRROR` is a folder outside the tree. Give each exe a
`Longboard\Choices` beside it containing `enable_javascript:1`.

```
py port/tools/jsregress.py fetch MIRROR
py port/tools/jsregress.py run OLD/longboard.exe MIRROR old.json --rep 5 --repeat 3
py port/tools/jsregress.py run NEW/longboard.exe MIRROR new.json --rep 5 --repeat 3
py port/tools/jsregress.py compare old.json new.json
```

For the regexp engine, build both versions with `qjs_test`: the first
command's output must be byte-identical, the other two must match.

```bash
qjs_run.exe port/test/re_diff.js > out.txt
sh port/tools/run_qjs_tests.sh path/to/qjs_run.exe
sh port/tools/run_qjs_builtin.sh path/to/qjs_run.exe
```

On an old machine, open `js_bench.html` with a log and read the `BENCH`
lines; compare only runs with the same `BENCHSCALE`:

```
longboard -V log.txt file:///C:/js_bench.html
```

For the text width cache in `win32legacy/font.c`, add
`/DNS_FONT_CACHE_CHECK` to a build's `OPT_CFLAGS` and open
`port/test/font_cache.html`: every difference from an uncached measurement
is logged as a `FONTCHECK` line.

**Profiling.** `nsprof.c` samples a running program's stack. It needs
frame pointers and COFF symbols, so make a separate build:

```
nmake /f netsurf.mak CPU=i386 OUTDIR=..\..\out\Prof "OPT_CFLAGS=/O1 /Oy- /DNDEBUG" "OPT_LFLAGS=/debug /debugtype:coff /pdb:none" netsurf
dumpbin /symbols longboard.exe > longboard.syms
py port/tools/jsregress.py run longboard.exe MIRROR p.json --rep 15 --prof samples.txt
py port/tools/nsprof.py longboard.syms samples.txt --under JS_CallInternal
```

`nsprof.exe` must be in the folder given for `samples.txt`. More than
about 15 repeats overruns `console.error`'s logging budget, and the run
waits out `--limit`.

## MSVC 4.x/6 floating-point bugs

Two compiler bugs that gcc and modern MSVC don't have, and that no lint
finds:

- **NaN comparisons.** x87 compares with a NaN operand come out wrong
  (`NaN == x`, `NaN < x` and `NaN <= x` are true, `NaN != NaN` is false),
  depending on the optimisation level; `/Op` doesn't help. Test with
  `ns_isnan()` and compare through `ns_deq`/`ns_dne`/`ns_dlt`/`ns_dle`/
  `ns_dgt`/`ns_dge` wherever a NaN can arrive. QuickJS has its own `JS_D*`
  macros in `cutils.h`.
- **`-0.0` literals** fold to `+0.0`. Build a negative zero from its bit
  pattern (QuickJS: `JS_NEG_ZERO`).

To find the comparisons that need guarding, compile with
`-fdump-tree-ssa-lineno` and run `tools/fpcmp.py` on the `.ssa` dumps
(they type every temporary, so struct-member comparisons are listed too),
then check each site for a NaN path. Parsers of untrusted input
(libsvgtiny, expat, QuickJS) are where NaN and infinity really arrive.

## MSVC 4.1 code-generation and library bugs

MSVC 6 builds of the same sources work:

- **zlib's `inflate()` is miscompiled by the global optimiser (`/Og`)**
  and faults on a gzip stream. `thirdparty/zlib/inflate.c` turns `g` off
  around that function for `_MSC_VER < 1200`. Other libraries may have
  similar `/Og` miscompiles that no test has reached yet.
- **LIBCMT's `strdup(NULL)` faults.** `ns_c89.h` maps `strdup`/`_strdup`
  to `ns_strdup()` (NULL in, NULL out) for `_MSC_VER < 1100`.

To find a crash, look up the address in `port\out\...\longboard.map`. The
i386 exe also runs on a modern Windows host, under `cdb` from the Windows
SDK, for a stack.

## MSVC 4.x RISC optimizer bugs

Found in the optimized PowerPC build; x86 is unaffected.

- **A `JSValue` argument's registers reused while still live.** In
  QuickJS's `JS_ToBoolFree`, the optimizer computed the result into the
  register holding the pointer half of the `JSValue` it was about to free,
  so any truth test of an object crashed. `ppc_scan_clobber.py` checked
  every call to a function taking a `JSValue` and found only this one.
- **A returned `JSValue` moved in the wrong order.** In
  `JS_InstantiateFunctionListItem` and `js_dynamic_import` the compiler
  moved the result from `r3:r4` to `r4:r8` starting with `mr r4,r3`,
  losing the tag: every native setter vanished, so `__proto__`
  assignments did nothing and elements had no DOM methods.
  `ppc_scan_retval.py` finds this shape in an exe and map; it found exactly
  these two calls.

The three functions are built with optimisation off (`#pragma optimize`,
`NS_QJS_NOOPT` in `quickjs.c`) on every MSVC older than 6 for a non-x86
CPU. `qjsopt` leaves them optimised, to test whether a CPU needs the
guards; `qjsnoopt` forces them on with any compiler. To test, build with
`qjsopt` and check that the browser starts and that
`port/test/js_dom_probe.html` gives `e1 = 1`, `e7 = function function` and
`probe done 71`.

## What gcc can't check

- **C2520**, unsigned 64-bit to `double`: use `ns_u64_to_double()`.
- **MSVC compiler limits:** string literal length (the `long-string` lint
  category is a hint) and function size.
- **Win64 truncation:** `long` and pointer casts, `size_t` to 32-bit. Only
  the 64-bit compilers' warnings show these.
- **Functions and macros the old headers lack.** gcc's headers have them,
  so the lint stays quiet. Treat C4013 ("undefined; assuming extern
  returning int") as an error: it compiles and then returns garbage for a
  `float` function. `M_PI` is not defined by MSVC 4.1/6, and
  `_byteswap_*` needs VS2005.
- **Keywords and attributes added in VS2005:** `__restrict` (MSVC 6
  reports C1600 instead of rejecting it) and
  `__declspec(deprecated("..."))`.
- **The bool shim** (see `boolaudit.py`).
