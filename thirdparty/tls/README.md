# tls/: TLS 1.2 + 1.3 for the legacy-Windows port

BearSSL for the primitives and the TLS 1.2 engine, plus macTLS's
hand-written TLS 1.3 (handshake, key schedule, record layer), lifted out of
the Mac-specific parts of macTLS. The Windows transport and entropy layer
is modelled on Gateway's `transport_win32.c` / `entropy_win32.c` (in
Gateway's `third_party/certainly/src/`) and is in `win32/`.

| Path | From | State |
|---|---|---|
| `bearssl/` | macTLS's `bearssl/` (macTLS `66b48e9`), BearSSL upstream `7bea48e` | ported to C89/MSVC 4.x; see below |
| `core/ostls_tls13_{handshake,keysched,record}.[ch]` | macTLS's `os9/` at `66b48e9` | two fixes in the handshake (below) |
| `core/ostls_ticket_cache.[ch]` | same | unchanged copy |
| `core/ostls_b3_anchors.[ch]` | **generated** by `port/tools/genanchors.py` from curl's cacert.pem | 117 roots: cacert-2026-10-20 without eMudhra/emSign (the generator's deny-list) |
| `core/ostls_entropy.h` | same | **interface only**; the Mac implementation stays in macTLS |
| `win32/nstls.[ch]` | the session half of macTLS's `os9/ostls_async.c` | TLS client session over a caller-owned non-blocking Winsock socket (below) |
| `win32/ostls_entropy_win32.c` | macTLS's pool design, Gateway's Win32 sources | `ostls_entropy.h` on Windows 95 / NT 3.51 on |

`diff` against macTLS's `os9/` shows only the port's own changes, so
portable code can still be refreshed from upstream macTLS that way. The
only ones so far, both in `ostls_tls13_handshake.c` and both from
Gateway's `PATCHES.md`:

- **§3, "hang on an over-long record":** a record longer than the
  receive buffer is rejected before waiting for all of it. Before, it
  stalled the handshake until its timeout.
- **§25:** the minimum ServerHello length is 42, not 44. A TLS 1.2
  server with no extensions to echo (floodgap.com) sends 42 bytes, and
  the "no extensions, fall back to 1.2" branch was unreachable for it.

Later changes to `ostls_tls13_handshake.c`:

- **AES-256-GCM-SHA384 offered** after ChaCha20-Poly1305 and
  AES-128-GCM. The transcript hashes with SHA-256 and SHA-384 together
  and `tls13_transcript_select()` picks one when the ServerHello or
  HelloRetryRequest names the suite. Before, only SHA-256 was hashed, so
  the suite couldn't be offered.

`ostls_b3_anchors.c` is generated: `python3 port/tools/genanchors.py
BUNDLE.pem` (with `--check` it only compares). Run on cacert-2026-05-14,
it reproduces macTLS's 121-anchor table byte for byte.

## win32/

`nstls` is macTLS's session logic without Open Transport:
- **The socket:** the caller owns the socket (the HTTP fetcher's, so DNS,
  connect and keep-alive are shared with http), and `nstls_pump()` only
  reads and writes it.
- **TLS 1.3:** macTLS's handshake and record layer, with NewSessionTicket
  resumption (macTLS's ticket cache).
- **TLS 1.2:** BearSSL's engine, with session-ID resumption.
- **Fallback:** when a server answers the 1.3 ClientHello with 1.2, or
  with an alert, or by closing, before choosing a version, the session
  reports `NSTLS_RETRY_TLS12`. The caller reconnects and starts a 1.2
  session, and the server is remembered as 1.2-only.
- **TLS 1.2 versions:** 1.2 only, pinned after BearSSL has built its
  ClientHello, so the record still goes out as `03 01` (§30).
- **Buffering:**
  - no plaintext rings: reads come straight from the decrypted record,
    which isn't replaced until it has been read (§20);
  - an outgoing 1.3 record is staged whole and sent before the next is
    built (§18).
- **Closes (§31):** a close during the handshake fails it at once, and a
  close in the middle of a record is a truncation error.
- **Certificate warnings:** BearSSL's X.509 validator is wrapped. The
  wrapper keeps the server's chain (`nstls_chain_count/cert`) and the
  verdict (`nstls_cert_verdict`). With `trust_any` (the user accepted
  the site's certificate) it lets a failed check through with the leaf's
  key, which `x509_minimal` withholds after most errors.
- **Extra roots:** `nstls_add_anchors_file()` adds a PEM file's
  certificates to the built-in roots, for NetSurf's `ca_bundle`
  option.

`ostls_entropy_win32.c`:
- **Pool:** macEntropy's SHA-256 pool, with domain-separated seeds.
- **System generator:** `RtlGenRandom`/`CryptGenRandom`, looked up at run
  time and never imported, so the EXE loads on 95 RTM and NT 3.51 (§21).
- **Other sources:** machine and timing sources, plus every TLS read's
  arrival time.
- **Seed file:** `NetSurf\tlsseed.bin` beside the EXE.

### Gateway's PATCHES.md against this tree

| § | Subject | Here |
|---|---|---|
| 1 | ChaCha20-Poly1305 tag never checked | fixed in macTLS (checked earlier) |
| 3 | buffer overflows; hang on an over-long record | overflows fixed in macTLS (record length bounded before every decrypt); the hang fixed here |
| 4 | handshake messages spanning records | fixed in macTLS (reassembly) |
| 12 | only X25519 offered | macTLS offers X25519 and P-256, P-384 via HelloRetryRequest |
| 13 | AES-256-GCM-SHA384 offered, then refused | offered and accepted: the transcript runs SHA-256 and SHA-384 side by side (below) |
| 14 | too few roots | 117 Mozilla roots, plus `ca_bundle` |
| 16 | close_notify mid-handshake | not reachable: nstls never sends one mid-handshake |
| 18 | partial record sends | handled in nstls (whole-record staging) |
| 19 | HKDF-Expand-Label overrun | fixed in macTLS (checked earlier) |
| 20 | data dropped when the reader is behind | can't happen in nstls (no ring) |
| 21 | CryptoAPI import | `BR_USE_WIN32_RAND=0`, run-time lookup |
| 23 | 1.2 fallback reusing a failed engine | not reachable: each fallback is a new session |
| 25 | 42-byte ServerHello rejected | fixed here |
| 26 | open 1.2 session put back into handshaking | not reachable: nstls never leaves "open" except to closed/failed |
| 30 | 1.2 ClientHello record 03 03 (by roytam1) | 03 01 (version pinned after the reset) |
| 31 | peer closing mid-handshake waits for the timeout (by roytam1) | handled in nstls |
| 2, 5–11, 15, 17, 22, 24, 27–29, 32–37 | Open Transport, STARTTLS, Gateway's server/MITM side, logging | not applicable to a client on Winsock |

## BearSSL changes

`diff -r` of macTLS's `bearssl/` (at `66b48e9`) against `thirdparty/tls/bearssl`
shows all of them; 12 files.

- **`src/inner.h`:**
  - New macro `BR_U64C(x)` for 64-bit unsigned constants: `NS_U64C(x)`
    under the port, `x##ui64` on Visual C++ before 2005, and `x` unchanged
    everywhere else. Upstream writes these constants without a suffix,
    which C89 can't express.
  - `BR_64` now recognises Win64 on Alpha (AXP64). LLP64 defeats the
    `ULONG_MAX` test, so before this it would have fallen back to the
    slower 32-bit code.
- **All 489 unsuffixed 64-bit hex constants** in `src/` are `BR_U64C(...)`,
  in ordinary code and in `#define` bodies (none in `#if`). Files:
  - sha2big
  - aes_ct64, aes_ct64_enc, aes_ct64_dec
  - ghash_ctmul64, ghash_ctmul
  - shake
  - ec_p256_m62, ec_p256_m64
  - i62_modpow2
  - poly1305_ctmulq

  The 32-bit lint only sees 125 of them; the rest are in code compiled only
  where 64-bit or 128-bit multiplication exists (the AMD64, IA64, AXP64 and
  ARM64 builds).
- **Build defines** (`port/tools/components.json`):
  `BR_USE_WIN32_RAND=0`, so no static CryptoAPI import (Gateway §21). The
  TLS layer seeds BearSSL's DRBG itself.

**Verified:**
- With gcc and `ns_c89.h` forced in, all 294 objects (64-bit) and 293
  (32-bit) compile to the same machine code and data as the unmodified
  copy. The 32-bit run skips `x509_minimal.c`, which Cygwin can't build
  32-bit and which isn't edited.
- macTLS's offline known-answer tests pass when linked against the ported
  BearSSL with `core/`: key schedule (RFC 8446/8448), record layer
  (AES-GCM and ChaCha20-Poly1305, including tamper rejection), and ticket
  cache.
- MSVC 2017/18 build it with no errors for i386, AMD64 and ARM64; the
  warnings are upstream narrowing conversions (C4267/C4244).

Not yet verified: the `ui64` spelling itself, which needs a real MSVC 4.x/6
build.

Left out on purpose: `ostls_async`, `ostls_fetch`, `ostls_b1_tcp`,
`ostls_entropy.c`, `ostls_time.c`, `ostls_log.c` and the probes (all Open
Transport or Toolbox); `ostls_http` (it depends on `ostls_async.h`; the
browser's HTTP layer is NetSurf's own Winsock fetcher,
`netsurf/content/fetchers/wsock.c`, which uses `win32/nstls`). Gateway's
`PATCHES.md` has been checked against this tree: see the table above.

Licences, all MIT:
- macTLS: `LICENSE.macTLS` (Patrick Britton).
- BearSSL: `bearssl/LICENSE.txt` (Thomas Pornin).
- Certainly: `LICENSE.Certainly` (Matt Baker). macTLS's TLS 1.3 handshake,
  key schedule and record layer in `core/` were adapted from Certainly
  (https://github.com/minorbug/certainly).
- Gateway: `LICENSE.Gateway` (Bruno Castello). The entropy sources in
  `win32/ostls_entropy_win32.c` follow Gateway's `entropy_win32.c`.
  Gateway's PATCHES.md §29-§31 were contributed by roytam1
  (https://github.com/roytam1/Gateway); §30 and §31 are what nstls.c
  follows for the 03 01 ClientHello record and the mid-handshake close.
- Mozilla root store data in `core/ostls_b3_anchors.c`: MPL 2.0, from
  curl's cacert.pem (Mozilla's certdata.txt; no "Incompatible With
  Secondary Licenses" notice, so it may be combined with GPLv2 code).
