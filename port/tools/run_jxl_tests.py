#!/usr/bin/env python3
"""Checks the port's jxldec build against reference decodes.

    run_jxl_tests.py OUTDIR DIR [-srgb] [-rms R] [-tol T]

OUTDIR is a build output directory holding test_jxl_dec.exe (build it with:
build.cmd i386 jxl_test).  DIR holds NAME.jxl files, each with NAME.ref.ppm
made by another decoder (libjxl's djxl, or IrfanView's Jpeg_XL plugin, which
is libjxl).  Each file is decoded to PPM and compared with its reference:

  * lossless files (NAME containing "_ll") must match byte for byte;
  * lossy files must have RMS <= R (default 0.6) and no sample off by more
    than T (default 3) 8-bit steps, jxldec's own gate against libjxl
    (jxldec/README.md: different IDCTs and powf, so never exact).

Files without a reference are only decoded.  Alpha is not compared (PPM).
Exit 1 if anything failed.  Any exit status of test_jxl_dec other than 0 is
a failure; on Windows a crash shows as an exception code.
"""

import math
import os
import subprocess
import sys


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    # P6 (or P5, grey) <w> <h> <max> then one whitespace byte; # comments
    fields = []
    i = 0
    while len(fields) < 4:
        while data[i:i + 1].isspace():
            i += 1
        if data[i:i + 1] == b"#":
            while data[i:i + 1] not in (b"\n", b""):
                i += 1
            continue
        j = i
        while not data[j:j + 1].isspace():
            j += 1
        fields.append(data[i:j])
        i = j
    if fields[0] not in (b"P5", b"P6") or fields[3] != b"255":
        raise ValueError("%s: not an 8-bit P5/P6 file" % path)
    w, h = int(fields[1]), int(fields[2])
    if fields[0] == b"P5":
        grey = data[i + 1:i + 1 + w * h]
        return w, h, bytes(v for g in grey for v in (g, g, g))
    return w, h, data[i + 1:i + 1 + w * h * 3]


def compare(a, b):
    """(max abs diff, rms) of two equal-length byte strings."""
    peak = 0
    sq = 0
    for x, y in zip(a, b):
        d = x - y if x > y else y - x
        if d:
            sq += d * d
            if d > peak:
                peak = d
    return peak, math.sqrt(sq / max(1, len(a)))


def main():
    args = sys.argv[1:]
    srgb = "-srgb" in args
    rms_max, tol = 0.6, 3
    if "-rms" in args:
        rms_max = float(args[args.index("-rms") + 1])
    if "-tol" in args:
        tol = int(args[args.index("-tol") + 1])
    pos = [a for i, a in enumerate(args)
           if not a.startswith("-") and (i == 0 or args[i - 1] not in
                                         ("-rms", "-tol"))]
    if len(pos) != 2:
        sys.exit(__doc__)
    exe = os.path.join(pos[0], "test_jxl_dec.exe")
    src = pos[1]
    tmp = os.path.join(pos[0], "jxltest")
    os.makedirs(tmp, exist_ok=True)

    failed = 0
    names = sorted(n[:-4] for n in os.listdir(src) if n.endswith(".jxl"))
    for name in names:
        out = os.path.join(tmp, name + ".ppm")
        if os.path.exists(out):
            os.remove(out)
        cmd = [exe] + (["-srgb"] if srgb else []) + [
            os.path.join(src, name + ".jxl"), out]
        r = subprocess.run(cmd, capture_output=True, timeout=600)
        if r.returncode != 0:
            print("FAIL %-28s exit %d %s" % (name, r.returncode & 0xFFFFFFFF,
                                            r.stderr.decode(errors="replace")
                                            .strip()))
            failed += 1
            continue
        ref = os.path.join(src, name + ".ref.ppm")
        if not os.path.exists(ref):
            print("ok   %-28s decoded (no reference)" % name)
            continue
        w, h, got = read_ppm(out)
        rw, rh, want = read_ppm(ref)
        if (w, h) != (rw, rh):
            print("FAIL %-28s size %dx%d, reference %dx%d" % (
                name, w, h, rw, rh))
            failed += 1
            continue
        peak, rms = compare(got, want)
        lossless = "_ll" in name
        ok = peak == 0 if lossless else (rms <= rms_max and peak <= tol)
        print("%s %-28s %dx%d peak %d rms %.3f%s" % (
            "ok  " if ok else "FAIL", name, w, h, peak, rms,
            " (lossless: exact)" if lossless else ""))
        if not ok:
            failed += 1
    print("%d of %d failed" % (failed, len(names)))
    return 1 if failed else 0


sys.exit(main())
