#!/usr/bin/env python3
"""genanchors.py - write thirdparty/tls/core/ostls_b3_anchors.c from a PEM bundle.

usage: genanchors.py BUNDLE.pem [--check]

Reads every certificate in the bundle (curl's cacert.pem: Mozilla's
roots) and writes the same C that BearSSL's `brssl ta` would: per anchor
the subject DN (raw DER) and the public key (RSA modulus without leading
zeros and exponent, or the EC curve and point), plus macTLS's C89
run-time initialisation (no designated initialisers). Updates
OSTLS_B3_NUM_ANCHORS in ostls_b3_anchors.h. --check writes nothing and
reports whether the output would equal the current file's arrays.

A pure-Python DER reader: no OpenSSL, no BearSSL build needed.
"""
import base64
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT_C = os.path.join(ROOT, "thirdparty", "tls", "core", "ostls_b3_anchors.c")
OUT_H = os.path.join(ROOT, "thirdparty", "tls", "core", "ostls_b3_anchors.h")

CURVES = {
    "2a8648ce3d030107": "BR_EC_secp256r1",
    "2b81040022": "BR_EC_secp384r1",
    "2b81040023": "BR_EC_secp521r1",
}
OID_RSA = bytes.fromhex("2a864886f70d010101")
OID_EC = bytes.fromhex("2a8648ce3d0201")

# Roots never trusted, whatever the bundle says: a subject containing one
# of these is dropped. eMudhra/emSign: distrusted after the eMudhra
# compromise; curl's PEM can't carry Mozilla's distrust-after dates, so
# the 2026-10-20 bundle still holds emSign Root CA - G1.
DENY = [b"eMudhra", b"emSign"]


def tlv(b, i):
    """(tag, header length, content length) of the element at b[i]."""
    tag = b[i]
    n = b[i + 1]
    if n < 0x80:
        return tag, 2, n
    k = n & 0x7f
    return tag, 2 + k, int.from_bytes(b[i + 2:i + 2 + k], "big")


def children(b, i):
    """Offsets of the elements inside the constructed element at b[i]."""
    _, h, n = tlv(b, i)
    j = i + h
    end = j + n
    out = []
    while j < end:
        out.append(j)
        _, hh, nn = tlv(b, j)
        j += hh + nn
    return out


def whole(b, i):
    _, h, n = tlv(b, i)
    return b[i:i + h + n]


def content(b, i):
    _, h, n = tlv(b, i)
    return b[i + h:i + h + n]


def anchor(der):
    tbs = children(der, 0)[0]
    f = children(der, tbs)
    if der[f[0]] == 0xa0:          # [0] version
        f = f[1:]
    # serial, signature, issuer, validity, subject, spki
    subject = whole(der, f[4])
    spki = children(der, f[5])
    alg = children(der, spki[0])
    oid = content(der, alg[0])
    bits = content(der, spki[1])[1:]  # skip the unused-bits byte
    if oid == OID_RSA:
        k = children(bits, 0)
        n = content(bits, k[0]).lstrip(b"\x00")
        e = content(bits, k[1]).lstrip(b"\x00")
        return ("rsa", subject, n, e)
    if oid == OID_EC:
        curve = CURVES.get(content(der, alg[1]).hex())
        if curve is None:
            return None
        return ("ec", subject, curve, bits)
    return None


def carray(name, data):
    lines = ["static const unsigned char %s[] = {" % name]
    for i in range(0, len(data), 12):
        part = ", ".join("0x%02X" % x for x in data[i:i + 12])
        lines.append("\t" + part + ("," if i + 12 < len(data) else ""))
    lines.append("};")
    return "\n".join(lines)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    path = sys.argv[1]
    check = "--check" in sys.argv[2:]
    pem = open(path, "r", encoding="ascii", errors="replace").read()
    ders = [base64.b64decode("".join(m.split()))
            for m in re.findall(r"-----BEGIN CERTIFICATE-----(.*?)"
                                r"-----END CERTIFICATE-----", pem, re.S)]
    anchors = []
    skipped = 0
    denied = 0
    for d in ders:
        a = anchor(d)
        if a is None:
            skipped += 1
        elif any(x in a[1] for x in DENY):
            denied += 1
        else:
            anchors.append(a)
    nrsa = sum(1 for a in anchors if a[0] == "rsa")
    curves = sorted({a[2] for a in anchors if a[0] == "ec"})

    arrays = []
    init = []
    for i, a in enumerate(anchors):
        arrays.append(carray("TA%d_DN" % i, a[1]))
        if a[0] == "rsa":
            arrays.append(carray("TA%d_RSA_N" % i, a[2]))
            arrays.append(carray("TA%d_RSA_E" % i, a[3]))
            init.append("    init_rsa_anchor(%d, TA%d_DN, sizeof TA%d_DN,\n"
                        "                       TA%d_RSA_N, sizeof TA%d_RSA_N,\n"
                        "                       TA%d_RSA_E, sizeof TA%d_RSA_E);"
                        % (i, i, i, i, i, i, i))
        else:
            arrays.append(carray("TA%d_EC_Q" % i, a[3]))
            init.append("    init_ec_anchor(%d, TA%d_DN, sizeof TA%d_DN,\n"
                        "                      %s,\n"
                        "                      TA%d_EC_Q, sizeof TA%d_EC_Q);"
                        % (i, i, i, a[2], i, i))

    body = "\n\n".join(arrays)
    if check:
        cur = open(OUT_C, encoding="ascii").read()
        start = cur.index("static const unsigned char TA0_DN[]")
        end = cur.index("static br_x509_trust_anchor g_anchors")
        same = cur[start:end].strip() == body.strip()
        print("%d anchors (%d RSA, %d EC), %d skipped; arrays %s the "
              "current file" % (len(anchors), nrsa, len(anchors) - nrsa,
                                skipped, "match" if same else "DIFFER from"))
        return 0 if same else 1

    head = """/*
 * ostls_b3_anchors.c -- Stage B3 embedded X.509 trust anchors.
 * See ostls_b3_anchors.h for rotation policy and authorship notes.
 *
 * GENERATED by port/tools/genanchors.py from %s
 * (curl's cacert.pem: the Mozilla CCADB root store, MPL 2.0), in the
 * form BearSSL's `brssl ta` emits. %d anchors: %d RSA + %d EC.
 * Roots on the generator's deny-list (eMudhra/emSign) are left out.
 * Do not edit; regenerate from a newer bundle instead.
 *
 * The anchor data is subject to the Mozilla Public License, v. 2.0
 * (https://mozilla.org/MPL/2.0/), as certdata.txt in Mozilla's NSS, which
 * carries no \"Incompatible With Secondary Licenses\" notice.
 *
 * Curves represented: %s.
 *
 * The br_x509_trust_anchor array is assembled at runtime in
 * OSTLS_B3_GetAnchors() because brssl's emitted C uses C99
 * designated-union initialisers (.rsa = { ... } / .ec = { ... })
 * which C89 compilers will not accept.
 */

#include "ostls_b3_anchors.h"
#include "bearssl.h"

""" % (os.path.basename(path), len(anchors), nrsa, len(anchors) - nrsa,
       ", ".join(curves))

    cur = open(OUT_C, encoding="ascii").read()
    tail_start = cur.index("static br_x509_trust_anchor g_anchors")
    tail = cur[tail_start:]
    a = tail.index("    init_")
    b = tail.index("    g_anchors_initialized = 1;")
    tail = tail[:a] + "\n".join(init) + "\n\n" + tail[b:]

    with open(OUT_C, "w", encoding="ascii", newline="\n") as f:
        f.write(head + body + "\n\n\n" + tail)
    h = open(OUT_H, encoding="ascii").read()
    h = re.sub(r"#define OSTLS_B3_NUM_ANCHORS\s+\d+",
               "#define OSTLS_B3_NUM_ANCHORS  %d" % len(anchors), h)
    with open(OUT_H, "w", encoding="ascii", newline="\n") as f:
        f.write(h)
    print("wrote %d anchors (%d RSA, %d EC), %d skipped, %d denied"
          % (len(anchors), nrsa, len(anchors) - nrsa, skipped, denied))
    return 0


if __name__ == "__main__":
    sys.exit(main())
