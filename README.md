# Longboard

**A web browser for retro computers.**

Longboard is a web browser for classic Windows, based on
[NetSurf](https://www.netsurf-browser.org/). It runs on Windows 95 and
later, and on Windows NT on x86, MIPS, Alpha and PowerPC, as well as on
64-bit Windows. It brings modern CSS, JavaScript (QuickJS), WebAssembly
(wasm3), HTTPS, and modern image, audio and video formats to these
machines, natively, with no proxy.

- Downloads: https://github.com/GenSayer/Longboard/releases
- Problems and questions: https://github.com/GenSayer/Longboard/issues

> **Longboard is alpha software.** A lot of sites still do not work, or
> work only partly: modern sites lean on features Longboard does not have
> yet, or has only in part, and some refuse old browsers outright. Expect
> rough edges, missing features and crashes. Reports of broken sites are
> welcome on the issues page.

## Made with AI

Most of Longboard's own work (the port to old compilers and systems, the
Windows front end, the JavaScript, CSS, media and TLS work, the build
system and the tools) was written with the help of AI (Anthropic's
Claude), directed, reviewed and tested by hand, mostly in virtual and
emulated machines. If that is not for you, this browser is not either.
The projects it is built on were written by their own authors (see
[CREDITS.md](CREDITS.md)); some of them, such as Gateway, were made with
AI help too.

Longboard is a hobby project for old systems and comes with no warranty
(see [COPYING](COPYING)). Old operating systems no longer get security
fixes; don't trust them, or any browser running on them, with anything
you'd regret losing.

## System requirements

Each release zip is for one kind of processor:

| Download | Runs on |
|----------|---------|
| `i386`   | Windows 95 or later, Windows NT 3.51 or later, on a 486 or better (slow on a 486; a Pentium-class machine is far more comfortable) |
| `MIPS`   | Windows NT 3.51+ for MIPS |
| `ALPHA`  | Windows NT 3.51+ for Alpha |
| `PPC`    | Windows NT 3.51+ for PowerPC |
| `AMD64`  | Windows XP Professional x64 Edition or Windows Server 2003 x64, or later |
| `IA64`   | Windows XP 64-Bit Edition (Itanium) or later |
| `AXP64`  | 64-bit Windows 2000 for Alpha (pre-release builds) |
| `ARM`  | Windows RT* on ARM or later |
| `ARM64`  | Windows 10 on ARM or later |

- **Decoder DLLs:** the `lb*.dll` files beside the exe add AVIF, JPEG XL,
  WebP, audio, video and MPEG-2. They are loaded only when needed; without
  them the browser still runs and those formats are off.
- **Memory:** there is no fixed minimum. The memory cache takes an eighth of
  RAM (between 4 and 64 MB), and pages with a lot of JavaScript need much
  more memory than plain ones.
- **Network:** TCP/IP (Winsock) is needed. HTTPS is built in, so no proxy or
  system TLS support is needed.

*Currently untested

## First run

Unzip anywhere and start `longboard.exe`; there is no setup program.
Settings, bookmarks and cookies go in a `Longboard` folder beside it, so
the browser leaves the rest of the system alone and can be moved or
deleted as a whole.

Settings are under **Tools, Options...**. On a slow machine, try these
first:

- **General:** turn off **Enable JavaScript** (and WebAssembly) for sites
  that work without it; many simple sites load far faster. The JavaScript
  memory and time limits are there too.
- **General:** turning on **Hide Images**, or off **Load Web Fonts**,
  saves memory and time on very old machines.
- **Media:** turn off **Play audio and video** if pages with media are
  too slow.

If something goes wrong, deleting the `Longboard` folder resets
everything.

## Known issues

- Sites behind Cloudflare's browser check, and some of Google's, may not
  load: they need features or checks Longboard does not pass yet.
- No H.264 or AAC: most MP4 videos and AAC audio will not play. MPEG-1,
  MPEG-2, Theora, VP8, VP9 and AV1 video, and MP3, Vorbis, Opus, FLAC and
  WAV audio do.
- No WebGL, and CSS animations are approximated (an animated element is
  shown in its visible state).
- TLS 1.3 works, but SSL Labs' client test reports it as unsupported:
  when a server answers in TLS 1.2, Longboard retries with a TLS 1.2-only
  hello. The planned TLS library change should fix this.
- On slow machines (a 486 or early Pentium), script-heavy sites can take a
  long time to settle.

## Planned

Some of what is planned after this first release (plans can change):

- **More platforms:** Longboard beyond classic Windows, including
  Unix-like systems.
- **PDF:** viewing PDF documents in the browser.
- **TLS:** a new TLS library, for better compatibility with today's sites.
- **CSS:** real `@keyframes` animations, `:has()` in stylesheets, cascade
  layers, and more flexbox, grid and sticky fixes.
- **Speed on slow machines:** caching compiled scripts, showing the page
  before slow scripts finish, and decoding images in the background.
- **Interface:** one combined address and search bar.

## Layout

| Folder        | What is in it |
|---------------|---------------|
| `core/`       | NetSurf and its own libraries (libcss, libdom, libhubbub, ...), with Longboard's changes marked in place |
| `thirdparty/` | outside projects: QuickJS, wasm3, BearSSL and macTLS, zlib, libpng, libjpeg, libwebp, jxldec, libavif, dav1d, Expat, Brotli, libharu, and the audio and video decoders in `thirdparty/media/` |
| `port/`       | Longboard's own code: build system, compatibility layer, decoder DLLs, tools and test pages |
| `docs/`       | building instructions |

## Building

See [docs/BUILDING.md](docs/BUILDING.md).

## Contributing

Bug reports and broken sites go to the
[issues page](https://github.com/GenSayer/Longboard/issues). Code must
stay C89 for Visual C++ 4.1 and must run on Windows 95 and NT 3.51: read
[AGENTS.md](AGENTS.md), which sets out the rules for people and AI agents
alike, and [port/README.md](port/README.md) before sending changes.

## Licence

Longboard is free software under the GNU General Public License,
version 2, like NetSurf: see [COPYING](COPYING). This repository is the
complete source code of the released programs.

The libraries and data it uses keep their own licences, all of which allow
this: MIT, BSD, ISC, zlib, IJG, libpng, Unicode, public domain and CC0,
"GPL version 2 or later" (libmad, libmpeg2), LGPL version 2 or later
(talloc), and MPL 2.0 data (Mozilla's root certificates and the Public
Suffix List). [CREDITS.md](CREDITS.md) lists every one, with its licence
file and the notices its licence asks for, and names the code taken from
other projects (MacSurf, macQJS, macTLS, Certainly, Gateway, Wisp, Besra,
NeoSurf). The same list is in the program: About, then Licence.

This software is based in part on the work of the Independent JPEG Group.

## Thanks

Longboard stands on the work of many people, among them:

- the NetSurf developers, for NetSurf and its libraries;
- Patrick and the MacSurf project, for MacSurf, macQJS and macTLS;
- Bruno Castello, for Gateway, and roytam1, for Gateway fixes and the C89
  backport of jxldec;
- Matt Baker, for Certainly;
- Marius Cirsta and the Wisp contributors, and the NeoSurf and Besra
  projects;
- the authors of every library listed in CREDITS.md.

Longboard (c) 2026 GenSayer. NetSurf (c) 2003-2023 The NetSurf Developers.
