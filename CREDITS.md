# Longboard: credits and third-party notices

This file lists code and data Longboard took from other projects, with the
licence each comes under.  The same list, with the licence texts, is built
into the program: the Licence button in the About box (about:licence).

Longboard as a whole is distributed under the GNU General Public License,
version 2 (COPYING).  Everything below is under a licence that allows that:
permissive licences (MIT, BSD, ISC, zlib, IJG, libpng, Unicode, public
domain, CC0), "GPL version 2 or later" (libmad, libmpeg2), LGPL 2 or later
(talloc), and MPL 2.0 data without the "Incompatible With Secondary
Licenses" notice (so GPL v2 is allowed as a secondary licence, MPL 2.0
section 3.3).  The source of every part is in this repository.

## Libraries and data in Longboard

Built into longboard.exe unless another file is named.  Each folder keeps
the project's own licence file (named in the last column).

| Component | Folder | Version | Licence | Licence file |
|---|---|---|---|---|
| NetSurf | core/netsurf | 3.12, heavily changed | GPL v2 | COPYING |
| LibCSS, libdom, Hubbub, LibParserUtils, LibWapcaplet, libnsbmp, libnsgif, libnsutils, libsvgtiny (NetSurf project) | core/lib* | NetSurf git, changed | MIT | each COPYING |
| libnspsl (NetSurf project, via Besra) | core/libnspsl | Besra's copy | MIT | COPYING |
| Public Suffix List (data in libnspsl's psl.inc) | core/libnspsl/src | July 2026 | MPL 2.0 | header of psl.inc |
| talloc (in NetSurf's utils/) | core/netsurf/utils | NetSurf's copy | LGPL v2 or later (which allows GPL v2, LGPL section 3) | header of talloc.c |
| utf8proc | core/libutf8proc | 2.4.0 | MIT, Unicode data licence | LICENSE.md |
| QuickJS (quickjs-ng) with macQJS's C89 patches | thirdparty/quickjs | 0.18.0 | MIT | LICENSE |
| wasm3 | thirdparty/wasm3 | 0.9.2, changed | MIT | LICENSE |
| BearSSL (macTLS's tree) | thirdparty/tls/bearssl | upstream 7bea48e | MIT | bearssl/LICENSE.txt |
| macTLS (TLS 1.3) | thirdparty/tls/core | 66b48e9 | MIT | LICENSE.macTLS |
| Certainly (in macTLS's TLS 1.3 code) | thirdparty/tls/core | | MIT | LICENSE.Certainly |
| Gateway (Win32 entropy sources) | thirdparty/tls/win32 | | MIT | LICENSE.Gateway |
| Mozilla root certificates (trust anchors) | thirdparty/tls/core/ostls_b3_anchors.c | curl cacert.pem 2026-10-20 | MPL 2.0 | header of the file |
| Expat | thirdparty/libexpat | 2.10.0 | MIT | COPYING |
| Brotli (decoder) | thirdparty/brotli | 717514a | MIT | LICENSE |
| zlib | thirdparty/zlib | 1.4 | zlib | LICENSE |
| libpng | thirdparty/libpng | 1.6.59 | libpng (PNG Reference Library License v2) | LICENSE |
| libjpeg (IJG) | thirdparty/libjpeg | 10 | IJG | README (LEGAL ISSUES) |
| libharu (PDF output) | thirdparty/libharu | 2.4.6 | zlib | LICENSE |
| libwebp (lbwebp.dll) | thirdparty/libwebp | 1.6.0, via MacSurf | BSD 3-Clause, patent grant | COPYING, PATENTS |
| jxldec (lbjxl.dll) | thirdparty/jxldec | roytam1's C89 backport | MIT | LICENSE.md |
| libavif, libyuv (lbavif.dll) | thirdparty/libavif | 1.4.2 | BSD 2-Clause; libyuv BSD 3-Clause | LICENSE |
| dav1d (lbavif.dll, lbvideo.dll) | thirdparty/dav1d | 1.5.4 | BSD 2-Clause | COPYING |
| dr_wav, dr_flac (lbaudio.dll, lbvideo.dll) | thirdparty/media/dr_libs | | public domain or MIT-0 | LICENSE |
| libmad (lbaudio.dll, lbvideo.dll) | thirdparty/media/libmad | 0.15.1b | GPL v2 or later | COPYING |
| libogg, libvorbis, Opus (lbaudio.dll, lbvideo.dll) | thirdparty/media | 1.3.6, 1.3.7, 1.6.1 | BSD 3-Clause | each COPYING |
| libtheora (lbvideo.dll) | thirdparty/media/libtheora | 1.2.0 | BSD 3-Clause | COPYING |
| libvpx (lbvideo.dll) | thirdparty/media/libvpx | 1.17.0 | BSD 3-Clause, patent grant | LICENSE, PATENTS |
| pl_mpeg (lbvideo.dll) | thirdparty/media/pl_mpeg | | MIT | header of pl_mpeg.h |
| nestegg (lbvideo.dll) | thirdparty/media/nestegg | | ISC | LICENSE |
| minimp4 (lbvideo.dll) | thirdparty/media/minimp4 | | CC0 1.0 | LICENSE |
| libmpeg2 (lbmpeg2.dll) | thirdparty/media/libmpeg2 | 0.5.1 | GPL v2 or later | COPYING |
| Unicode data (IDNA, CLDR, utf8proc tables) | core/netsurf, core/libutf8proc | | Unicode License v3 | below |
| Encoding indexes (web-platform-tests) | core/netsurf | | BSD 3-Clause | below |

libjpeg: this software is based in part on the work of the Independent JPEG
Group.

The NetSurf tree also still holds code Longboard does not build (other
frontends, the Duktape JavaScript engine, NetSurf's RISC OS distribution
files); it keeps the licences NetSurf gives it, and the about:licence page
keeps NetSurf's entries for the libraries those parts use.

Test files only (port/test/, not in the program): League Gothic
(port/test/webfont/, SIL Open Font License 1.1, webfont/OFL.txt) and the
wasm-feature-detect probe modules (Apache 2.0, below and
port/test/wasm_features.LICENSE.txt).  The audio, video and image test
files were made for this port (port/test/media/README.md) or come from
libpng's and libjpeg's own test images.

## Code from other NetSurf-based browsers and Classic Mac ports

Each source file that uses code from these says so where it is used
("From MacSurf (fixesNNN)", "After Wisp", and so on).  The GPLv2 projects
share NetSurf's licence; the MIT ones keep their notices (below and in the
named files).

### MacSurf 2.3 (https://github.com/mplsllc/macsurf), GPL v2 as NetSurf

By Patrick (the MacSurf Project).  Taken and adapted:

- The QuickJS binding.  Renamed for Longboard on 2026-12-05; each file's
  header names its MacSurf original:
  - `longboard_qjs.c` / `.h` (MacSurf's `macsurf_qjs.c` / `.h`)
  - `longboard_qjs_audit.c` / `.h` (`macsurf_qjs_audit.c` / `.h`)
  - `longboard_dom_dispatch.c` (`macsurf_dom_dispatch.c`)
  - `longboard_diag.h` (`macsurf_diag.h`)
  - `longboard_js_fetch.c` / `.h` (`macos9_js_fetch.c` / `.h`)
  - Function names in them keep their `macsurf_` prefix.
- `content/handlers/html/reconvert.c` (re-render after script DOM changes).
- libcss `custom_properties.c` / `.h` (Copyright 2026 The MacSurf Project)
  and the grid grammar in `properties/grid.c`.
- Fixes marked "From MacSurf" or "After MacSurf" in libcss, libdom,
  `box_construct.c`, `box_special.c`, `html.c`, `layout*.c`, `redraw.c`,
  `llcache.c`, `wsock.c`, `useragent.c` and the html5_*.js parts.

MacSurf's own contributors file also credits Sempai Squad's ClassicNetSurf
for convergent work on the DOM-wrapper lifecycle.

### macQJS (https://github.com/mplsllc/macQJS), MIT

The C89 patch set for QuickJS (via MacSurf's `libquickjs`), applied to
quickjs-ng 0.18.0 in `thirdparty/quickjs/`.  Copyright (c) 2017-2026 Fabrice Bellard,
(c) 2017-2024 Charlie Gordon, (c) 2023-2026 Ben Noordhuis; C89 work by the
MacSurf Project.  Licence: `thirdparty/quickjs/LICENSE`.

### macTLS (https://github.com/mplsllc/macTLS), MIT

Copyright (c) 2026 Patrick Britton.  `thirdparty/tls/core` (TLS 1.3), `thirdparty/tls/bearssl`
(macTLS's BearSSL tree) and the session logic in `thirdparty/tls/win32/nstls.c`.
Licence: `thirdparty/tls/LICENSE.macTLS`; details in `thirdparty/tls/README.md`.

### Gateway (https://github.com/brunocastello/Gateway), MIT

Copyright (c) 2026 Bruno Castello.  The Win32 entropy sources in
`thirdparty/tls/win32/ostls_entropy_win32.c` (after Gateway's
`entropy_win32.c`), the transport model, and the TLS fix ledger
(PATCHES.md) used to check macTLS (`thirdparty/tls/README.md`).

Gateway's PATCHES.md sections 29 to 31 were contributed by **roytam1**
(https://github.com/roytam1/Gateway, branch gw034).  Longboard's TLS
session code (`thirdparty/tls/win32/nstls.c`) follows two of them: the
TLS 1.2 ClientHello record sent as 03 01 (section 30) and a peer that
closes mid-handshake failing the handshake at once (section 31).
nstls.c has its own code for both; roytam1 is credited for finding and
fixing them.  roytam1 also made the C89 backport of jxldec
(below).

Licence (`thirdparty/tls/LICENSE.Gateway`):

```
MIT License

Copyright (c) 2026 Bruno Castello

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### Certainly (https://github.com/minorbug/certainly), MIT

macTLS's TLS 1.3 handshake, key schedule and record layer
(`thirdparty/tls/core/ostls_tls13_*.c` / `.h`) were adapted from
Certainly by Matt Baker (minorbug); Gateway carries a copy of Certainly
too.  Licence (`thirdparty/tls/LICENSE.Certainly`):

```
MIT License

Copyright (c) 2026 Matt Baker

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### Mozilla root certificates and the Public Suffix List, MPL 2.0

The trust anchors in `thirdparty/tls/core/ostls_b3_anchors.c` are
generated by `port/tools/genanchors.py` from curl's cacert.pem, a mechanical
extraction of Mozilla NSS's certdata.txt; NetSurf's
`core/netsurf/resources/ca-bundle` is Mozilla's root store as PEM too.  `core/libnspsl/src/psl.inc` is generated from the
Public Suffix List (https://publicsuffix.org/list/public_suffix_list.dat).
Both are subject to the Mozilla Public License, v. 2.0
(https://mozilla.org/MPL/2.0/).  Neither carries the "Incompatible With
Secondary Licenses" notice, so MPL 2.0 section 3.3 allows them in a larger
work under the GNU GPL v2; their source form is in this repository, under
the MPL.

### Wisp (https://github.com/mcirsta/wisp), GPL v2 as NetSurf

libcss: `@supports`, `@layer`, logical properties (`properties/logical.c`),
`oklch`/`lab`/`lch` colours (`properties/utils.c`), container units,
`object-position`.  Layout: margin collapsing (`layout.c`), pseudo-elements
(`box_construct.c`), `srcset` (`box_special.c`), flex gaps and auto margins
(`layout_flex.c`), stacking order (`redraw.c`), inline SVG (`box_svg.c`).

### Besra (https://github.com/mplsllc/besra), GPL v2 as NetSurf

`core/libnspsl/` is Besra's updated copy of NetSurf's libnspsl (MIT, Copyright
2016 Vincent Sanders; public suffix data from July 2026), converted to C89.

### NeoSurf (https://github.com/CobaltBSD/neosurf), GPL v2 as NetSurf

`frontends/win32legacy/vimkeys.c`: vim-style keys after NeoSurf's visurf
frontend (visurf: https://sr.ht/~sircmpwn/visurf/).

## Unicode data (IDNA tables in html5_idna.js, Intl locale data in intl_loc.js)

`core/netsurf/content/handlers/javascript/quickjs/html5_idna.js` holds tables
generated by `port/tools/genidna.py` from the Unicode Character Database
and the UTS #46 IDNA mapping table (Unicode 18.0), as the official ICU
source ships them (github.com/unicode-org/icu,
`icu4c/source/data/unidata/norm2/uts46.txt` and `ppucd.txt`, cloned
2026-11-29).  `core/netsurf/content/handlers/javascript/quickjs/intl_loc.js`
holds locale data (number symbols and patterns, calendar names and
patterns, relative-time fields, list patterns, plural rules) for 20
locales, generated by `port/tools/genintl.py` from the CLDR data in the
same ICU source (`icu4c/source/data/locales/*.txt` and
`misc/plurals.txt`).  The parser and formatting code are written for this
port.  The
notice below is copied from ICU's LICENSE file:

    UNICODE LICENSE V3

    COPYRIGHT AND PERMISSION NOTICE

    Copyright © 1991-2026 Unicode, Inc.

    NOTICE TO USER: Carefully read the following legal agreement. BY
    DOWNLOADING, INSTALLING, COPYING OR OTHERWISE USING DATA FILES, AND/OR
    SOFTWARE, YOU UNEQUIVOCALLY ACCEPT, AND AGREE TO BE BOUND BY, ALL OF THE
    TERMS AND CONDITIONS OF THIS AGREEMENT. IF YOU DO NOT AGREE, DO NOT
    DOWNLOAD, INSTALL, COPY, DISTRIBUTE OR USE THE DATA FILES OR SOFTWARE.

    Permission is hereby granted, free of charge, to any person obtaining a
    copy of data files and any associated documentation (the "Data Files") or
    software and any associated documentation (the "Software") to deal in the
    Data Files or Software without restriction, including without limitation
    the rights to use, copy, modify, merge, publish, distribute, and/or sell
    copies of the Data Files or Software, and to permit persons to whom the
    Data Files or Software are furnished to do so, provided that either (a)
    this copyright and permission notice appear with all copies of the Data
    Files or Software, or (b) this copyright and permission notice appear in
    associated Documentation.

    THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
    KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF
    THIRD PARTY RIGHTS.

    IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS NOTICE
    BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT OR CONSEQUENTIAL DAMAGES,
    OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
    WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
    ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THE DATA
    FILES OR SOFTWARE.

    Except as contained in this notice, the name of a copyright holder shall
    not be used in advertising or otherwise to promote the sale, use or other
    dealings in these Data Files or Software without prior written
    authorization of the copyright holder.

    SPDX-License-Identifier: Unicode-3.0

## Encoding labels, single-byte and CJK indexes (html5_enc.js, qjs_cjk_tables.h)

core/netsurf/content/handlers/javascript/quickjs/html5_enc.js is generated by
port/tools/genenc.py from web-platform-tests
(https://github.com/web-platform-tests/wpt, files
encoding/resources/encodings.js and encoding/resources/single-byte-decoder.js,
which copy the WHATWG Encoding Standard's encodings.json and the single-byte
part of indexes.json).  core/netsurf/content/handlers/javascript/quickjs/
qjs_cjk_tables.h is generated by port/tools/gencjk.py: its jis0208,
jis0212, euc-kr and big5 indexes from web-platform-tests
(encoding/legacy-mb-*/*/*_index.js, copies of the same indexes.json), its
gb18030 index and ranges from ICU's gb18030-2022.ucm (official ICU source;
Unicode License v3, notice in the Unicode data section above).
web-platform-tests is distributed under this licence:

```
The 3-Clause BSD License

Copyright © web-platform-tests contributors

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## Brotli decoder (thirdparty/brotli/c)

Content-Encoding: br in content/fetchers/wsock.c and DecompressionStream("brotli")
(qjs_zlib_impl.h) use the decoder from Google's Brotli
(https://github.com/google/brotli, commit 717514a67b3f8abf53365d4471a102a60fff8ef5),
built from thirdparty/brotli/c/common and thirdparty/brotli/c/dec. Changes for the legacy-Windows
port: C++-style comments turned into C comments (C89), <intrin.h> skipped
for the PINT build only (common/platform.h; its SDK has none), and the decoder is
compiled with /Og- (port/build/msvc/config.mak).  Brotli's large test data (tests/testdata, js/test_data.*, the Java
integration zips) is left out of this repository, as is Expat's testdata/
folder; neither is used by the build. Brotli is distributed under
this licence:

```
Copyright (c) 2009, 2010, 2013-2016 by the Brotli Authors.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

## wasm-feature-detect probe modules (test page only)

`port/test/wasm_features.html` uses the small probe modules (byte arrays)
of wasm-feature-detect by Surma (github.com/GoogleChromeLabs/wasm-feature-detect,
the built `wasm-feature-detect.js` as served by
wasm-feature-detect.surma.technology, 2026-11-30), Copyright 2019 Google
Inc., Apache License 2.0; the licence text is in
port/test/wasm_features.LICENSE.txt, and upstream has no NOTICE file.
They are test data in a test page, used unmodified, and not part of the
program or the release zips (Apache 2.0 code cannot be linked into a GPL v2
program; this is only kept beside it).  The page's own code is written for
this port.  The wasm3 SIMD, legacy exception handling and
JSPI code (m3_exec_simd.h and the port's additions to wasm3) is written
for this port; wasm3 itself is MIT.

## AVIF decoding: libavif, dav1d, libyuv (lbavif.dll)

image/avif (core/netsurf/content/handlers/image/avif.c) is decoded by
lbavif.dll, built from:

- libavif 1.4.2 (https://github.com/AOMediaCodec/libavif), the decoder
  half (src/write.c, the encoder, is left out), with the scaling subset
  of the libyuv copy it bundles (third_party/libyuv: scale.c,
  scale_common.c, scale_any.c, row_common.c, planar_functions.c);
- dav1d 1.5.4 (https://code.videolan.org/videolan/dav1d), the AV1
  decoder, C only (no assembly), 8 and 16 bits per component.

The glue (port/src/nsavif/nsavif.c), the handler and the test tools are
written for this port. Changes for the legacy-Windows port: C89 (comments,
declarations moved to block starts or given their own blocks, designated
initializers and compound literals written out), dav1d run single-threaded
(src/thread.h no-op locks, port/config/dav1d/stdatomic.h plain atomics),
fallbacks for compiler features MSVC 4.x/6 and the PINT SDK lack (alignment,
intrinsics, llabs, variadic macros, 64-bit constants and conversions), and
a source change in dav1d's src/lf_mask.c that avoids a Visual C++ 6
optimizer bug. Each change is marked "NetSurf port" at the spot.

libavif is distributed under this licence:

```
Copyright 2019 Joe Drago. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation
and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

libavif's `src/obu.c` is Copyright (c) 2018-2019, VideoLAN and dav1d
authors, under the dav1d licence quoted below (libavif's LICENSE says so).

The libyuv code it bundles:

```
Files: third_party/libyuv/*

Copyright 2011 The LibYuv Project Authors. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.

  * Neither the name of Google nor the names of its contributors may
    be used to endorse or promote products derived from this software
    without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

dav1d is distributed under this licence:

```
Copyright © 2018-2025, VideoLAN and dav1d authors
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## JPEG XL decoding: jxldec (lbjxl.dll)

image/jxl (core/netsurf/content/handlers/image/jpegxl.c) is decoded by
lbjxl.dll (or, in a `static` build, inside netsurf.exe), built from
jxldec by Krzysztof Kowalczyk (https://github.com/kjk/jxldec, commit
f5120f6 of 2026-11-17), a plain-C JPEG XL decoder used through its
single-header form, thirdparty/jxldec/dist/jxldec.h, made by its
cmd/build-stb.py.  The thirdparty/jxldec/ tree is roytam1's C89 backport (branch
`c89` of https://github.com/roytam1/jxldec): roytam1 wrote build-stb.py
and its C89 and VC4/VC6 shims (no `inline`, `ull`, C99 float functions,
intrinsics or SIMD), under the same MIT licence.

Changes for the legacy-Windows port (not committed in the jxldec clone):
the dequantisation-weight fix from MadameMinty's branch
fix/dequant-weights-x64 ("Minty", commits ac48a1d and cfc825a on jxldec,
under jxldec's MIT licence); the
`_UINTPTR_T_DEFINED` guard and the MSVC version guard in
`jxl_floor_log2_u64()` (`_BitScanReverse64`) from roytam1's picview
(https://github.com/roytam1/stbiview, commit b256a27 of 2026-11-21, in its
copy of jxldec.h; picview has no licence file of its own, the file is
jxldec's MIT code, and roytam1 is credited for these fixes here); `JXLDEC_HAVE_STDINT`, `JXLDEC_NO_INTRIN_H`
and macros that defer to ns_c89.h, added through build-stb.py; and speed
work in src/filter.c, src/render.c and src/vardct.c.  The glue
(port/src/jxldec_impl.c, port/src/nsjxl/nsjxl.c) and the handler changes
are written for this port.

jxldec is distributed under this licence:

```
MIT License

Copyright (c) 2026 Krzysztof Kowalczyk

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

jxldec is a C port of jxl-oxide (https://github.com/tirr-c/jxl-oxide), a
JPEG XL decoder in Rust by Wonwoo Choi and the jxl-oxide contributors,
licensed under MIT OR Apache-2.0; the port takes it under the MIT licence,
which is compatible with NetSurf's GPL-2.0.  jxl-oxide's LICENSE-MIT
carries no copyright line of its own.

jxldec also contains tables and constants taken from libjxl
(https://github.com/libjxl/libjxl), distributed under this licence:

```
Copyright (c) the JPEG XL Project Authors.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## WebP decoding: libwebp (lbwebp.dll)

image/webp (core/netsurf/content/handlers/image/webp.c) is decoded by
lbwebp.dll (or, in a `static` build, inside netsurf.exe), built from
libwebp v1.6.0 by Google (https://chromium.googlesource.com/webm/libwebp,
upstream commit 4fa21912338357f89e4fd51cf2368325b59e9bd9) as imported by
MacSurf 2.3: the decode-only, scalar, thread-free subset, with the files
flattened to c/macwebp_*.c and h/macwebp_*.h and `//` comments converted
(thirdparty/libwebp/README.macos9, SOURCE-MANIFEST).  The changes for the
legacy-Windows port (64-bit constants and types for MSVC 4.x/6, NT on
PowerPC being little-endian, three C89 fixes) are listed in
thirdparty/libwebp/README.win32.  The glue (port/src/nswebp/nswebp.c) and the
handler changes are written for this port.  libwebp's AUTHORS file is
kept in thirdparty/libwebp/.

libwebp is distributed under this licence (thirdparty/libwebp/COPYING):

```
Copyright (c) 2010, Google Inc. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.

  * Neither the name of Google nor the names of its contributors may
    be used to endorse or promote products derived from this software
    without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

with this patent grant (thirdparty/libwebp/PATENTS):

```
Additional IP Rights Grant (Patents)
------------------------------------

"These implementations" means the copyrightable works that implement the WebM
codecs distributed by Google as part of the WebM Project.

Google hereby grants to you a perpetual, worldwide, non-exclusive, no-charge,
royalty-free, irrevocable (except as stated in this section) patent license to
make, have made, use, offer to sell, sell, import, transfer, and otherwise
run, modify and propagate the contents of these implementations of WebM, where
such license applies only to those patent claims, both currently owned by
Google and acquired in the future, licensable by Google that are necessarily
infringed by these implementations of WebM. This grant does not include claims
that would be infringed only as a consequence of further modification of these
implementations. If you or your agent or exclusive licensee institute or order
or agree to the institution of patent litigation or any other patent
enforcement activity against any entity (including a cross-claim or
counterclaim in a lawsuit) alleging that any of these implementations of WebM
or any code incorporated within any of these implementations of WebM
constitute direct or contributory patent infringement, or inducement of
patent infringement, then any patent rights granted to you under this License
for these implementations of WebM shall terminate as of the date such
litigation is filed.
```


## Audio decoding: dr_libs, libmad, libogg, libvorbis, Opus (lbaudio.dll)

lbaudio.dll decodes audio through port/include/nsaudio.h. In a `static`
build the same code is linked into netsurf.exe instead. The glue is
port/src/nsaudio/nsaudio.c and drlibs_impl.c, written for this port; this
includes the Ogg Opus reader, since opusfile is not used. The libraries are
in thirdparty/media/, and every change made for the port is marked
"NetSurf port" in the source. Only decoders are built (no encoders) and no
SIMD code.

### dr_wav and dr_flac (thirdparty/media/dr_libs)

WAV and FLAC decoding, by David Reid (https://github.com/mackron/dr_libs).
They are dual-licensed public domain (Unlicense) or MIT No Attribution
(thirdparty/media/dr_libs/LICENSE):

```
This software is available as a choice of the following licenses. Choose
whichever you prefer.

===============================================================================
ALTERNATIVE 1 - Public Domain (www.unlicense.org)
===============================================================================
This is free and unencumbered software released into the public domain.

Anyone is free to copy, modify, publish, use, compile, sell, or distribute this
software, either in source code form or as a compiled binary, for any purpose,
commercial or non-commercial, and by any means.

In jurisdictions that recognize copyright laws, the author or authors of this
software dedicate any and all copyright interest in the software to the public
domain. We make this dedication for the benefit of the public at large and to
the detriment of our heirs and successors. We intend this dedication to be an
overt act of relinquishment in perpetuity of all present and future rights to
this software under copyright law.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

For more information, please refer to <http://unlicense.org/>

===============================================================================
ALTERNATIVE 2 - MIT No Attribution
===============================================================================
Copyright 2020 David Reid

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### libmad 0.15.1b (thirdparty/media/libmad)

MPEG audio layer I, II and III decoding, by Robert Leslie, Copyright (C)
2000-2004 Underbit Technologies, Inc. The contributors are listed in
thirdparty/media/libmad/CREDITS. It is built in portable 64-bit fixed point
(FPM_64BIT). libmad is licensed under the GNU General Public License,
version 2 or (at your option) any later version. The full text is in
thirdparty/media/libmad/COPYING. NetSurf itself is GPL-2.0, so lbaudio.dll as
a whole is distributed under the GPL, with its source in this tree. The
MPEG-1/2 audio layer patents have expired.

### libogg 1.3.6 (thirdparty/media/libogg)

Ogg container framing, by the Xiph.Org Foundation (thirdparty/media/libogg/COPYING):

```
Copyright (c) 2002, Xiph.org Foundation

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

- Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.

- Neither the name of the Xiph.org Foundation nor the names of its
contributors may be used to endorse or promote products derived from
this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION
OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### libvorbis 1.3.7 (thirdparty/media/libvorbis)

Vorbis decoding (libvorbis and vorbisfile; vorbisenc is not built), by the
Xiph.Org Foundation (thirdparty/media/libvorbis/COPYING):

```
Copyright (c) 2002-2020 Xiph.org Foundation

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

- Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.

- Neither the name of the Xiph.org Foundation nor the names of its
contributors may be used to endorse or promote products derived from
this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION
OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

libvorbis's lib/lpc.c (linked) also carries this notice, which must be kept:

```
Copyright 1992, 1993, 1994 by Jutta Degener and Carsten Bormann,
Technische Universita"t Berlin

Any use of this software is permitted provided that this notice is not
removed and that neither the authors nor the Technische Universita"t
Berlin are deemed to have made any representations as to the
suitability of this software for any purpose nor are held responsible
for any defects of this software. THERE IS ABSOLUTELY NO WARRANTY FOR
THIS SOFTWARE.

As a matter of courtesy, the authors request to be informed about uses
this software has found, about bugs in this software, and about any
improvements that may be of general interest.

Berlin, 28.11.1994
Jutta Degener
Carsten Bormann

********************************************************************
```

### Opus 1.6.1 (thirdparty/media/opus)

Opus decoding (the CELT and SILK decoders in fixed point; the encoder and
the dnn/ machine-learning code are not built). The authors are listed in
thirdparty/media/opus/AUTHORS. Licence and patent notice
(thirdparty/media/opus/COPYING):

```
Copyright 2001-2023 Xiph.Org, Skype Limited, Octasic,
                    Jean-Marc Valin, Timothy B. Terriberry,
                    CSIRO, Gregory Maxwell, Mark Borgerding,
                    Erik de Castro Lopo, Mozilla, Amazon

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

- Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.

- Neither the name of Internet Society, IETF or IETF Trust, nor the
names of specific contributors, may be used to endorse or promote
products derived from this software without specific prior written
permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER
OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Opus is subject to the royalty-free patent licenses which are
specified at:

Xiph.Org Foundation:
https://datatracker.ietf.org/ipr/1524/

Microsoft Corporation:
https://datatracker.ietf.org/ipr/1914/

Broadcom Corporation:
https://datatracker.ietf.org/ipr/1526/
```

### AAC

The other AAC backend, `build.cmd aac`, contains no AAC decoder: it uses
the operating system's (Media Foundation, or an installed DirectShow
decoder filter, on Windows; on other systems a
system libfaad or GStreamer, found at run time).


## Video decoding: pl_mpeg, libtheora, libvpx, nestegg, minimp4, dav1d (lbvideo.dll), libmpeg2 (lbmpeg2.dll)

lbvideo.dll decodes `<video>` files through port/include/nsvideo.h; a
`static` build links the same code into netsurf.exe. The glue is
port/src/nsvideo (nsvideo.c, nsv_mpeg.c, nsv_ogg.c, nsv_webm.c, nsv_av1.c,
nsv_mp4.c, nsv_aud.c, nsv_mpeg2.c), written for this port. The libraries
are in thirdparty/media/. Only decoders are built, no SIMD or assembly, and
every change made for the port is marked "NetSurf port" in the source. The sound of these files is
decoded by the libogg, libvorbis, Opus, libmad and dr_flac copies
credited above, linked into this DLL as well (nsv_aud.c drives them for
WebM, Matroska and MP4 sound tracks). AV1 uses the dav1d copy credited under AVIF
decoding.

### pl_mpeg (thirdparty/media/pl_mpeg)

MPEG-1 video, MP2 audio and the MPEG program stream demuxer, by Dominic
Szablewski (https://github.com/phoboslab/pl_mpeg), MIT licence
(SPDX-License-Identifier: MIT in pl_mpeg.h):

```
Copyright (c) Dominic Szablewski

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

Port changes: declarations moved for C89, and PLM_NO_FRAME_CONVERT leaves
out the RGB conversion functions (VC6 hangs compiling them at /O1).

### libtheora 1.2.0 (thirdparty/media/libtheora)

The Theora decoder, by the Xiph.Org Foundation (only the decoder files of
lib/; no encoder, no legacy API wrapper, no assembly):

```
Copyright (C) 2002-2009 Xiph.org Foundation

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

- Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.

- Neither the name of the Xiph.org Foundation nor the names of its
contributors may be used to endorse or promote products derived from
this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION
OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### libvpx 1.17.0 (thirdparty/media/libvpx)

The VP8 and VP9 decoders, by the WebM project authors (listed in
thirdparty/media/libvpx/AUTHORS). Configured with its own configure script
for generic C (port/config/libvpx: no SIMD, no threads, high bit depth on, except
in the MIPS and PowerPC builds, whose MSVC 4.x fails on its 64-bit
transforms). Google
grants a patent licence for VP8 and VP9 in thirdparty/media/libvpx/PATENTS.

```
Copyright (c) 2010, The WebM Project authors. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.

  * Neither the name of Google, nor the WebM Project, nor the names
    of its contributors may be used to endorse or promote products
    derived from this software without specific prior written
    permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

Port changes, marked "NetSurf port": DECLARE_ALIGNED, intrinsics, byte
swaps and __forceinline left to plain C for MSVC 4.x/6 (byte swaps also
for the PINT SDK, which lacks _byteswap_ulong); endian_inl.h no longer
takes _M_PPC as big-endian (only the Xbox 360 is; NT on PowerPC is
little-endian); static_assert
written for C89; 64-bit constants written with UINT64_C; a few
declarations moved for C89. Its `//` comments were converted to `/* */`
with port/tools/clex.py.

### nestegg (thirdparty/media/nestegg)

The WebM/Matroska demuxer, by the Mozilla Foundation and contributors:

```
Copyright © 2010 Mozilla Foundation

Permission to use, copy, modify, and distribute this software for any
purpose with or without fee is hereby granted, provided that the above
copyright notice and this permission notice appear in all copies.

THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
```

Port changes: 64-bit constants written with INT64_C/UINT64_C, and two
unsigned 64-bit to double conversions made through int64_t, for MSVC 4.x/6;
new nestegg_track_codec_name() (the Matroska codec ID, to tell PCM kinds
apart).

### minimp4 (thirdparty/media/minimp4)

The MP4 demuxer, by aspt and lieff (https://github.com/lieff/minimp4),
dedicated to the public domain under CC0 1.0 Universal (full text in
thirdparty/media/minimp4/LICENSE). Port changes: declarations moved and 64-bit
constants written with INT64_C/UINT64_C, for C89; the 'Opus' sample entry
and its dOps box read (Opus in MP4), and the 'vp09' sample entry (VP9 in
MP4).

### libmpeg2 0.5.1 (thirdparty/media/libmpeg2), in lbmpeg2.dll

MPEG-2 video decoding. libmpeg2 was started
by Aaron Holtzman and largely written by Michel Lespinasse; Sam Hocevar
and Christophe Massiot maintained it, and the other contributors are
listed in thirdparty/media/libmpeg2/AUTHORS. It is licensed under the GNU
General Public License, version 2 or (at your option) any later version;
the full text is in thirdparty/media/libmpeg2/COPYING. NetSurf itself is GPL
version 2, so the two may be linked together, as the `static` build does.

It is built into its own lbmpeg2.dll, through port/include/nsmpeg2.h and
the wrapper port/src/nsmpeg2/nsmpeg2.c, written for this port; lbvideo.dll
loads it when an MPEG-2 file is opened (port/src/nsvideo/nsv_mpeg2.c, also
written for this port: the program stream reader and seeking). Without the
DLL, MPEG-2 files are refused and MPEG-1 still plays through pl_mpeg.
Only the plain C decoder is built (alloc, cpu_accel, cpu_state, decode,
header, idct, motion_comp and slice; mpeg2_accel(0), no MMX, AltiVec,
VIS, ARM or Alpha code), with port/config/libmpeg2/config.h in place of
the configure script's. Port changes: two `//` comments (slice.c,
mpeg2_internal.h) written as `/* */`, and a padding field before DCTblock
in mpeg2_internal.h (ATTR_ALIGN is empty for MSVC; idct.c reads the block
as 32-bit words, which faulted on MIPS). The MPEG-2 video patents have
expired.
