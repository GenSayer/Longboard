#!/usr/bin/env python3
"""Decode AVIF files with test_avif_dec and compare with reference checksums.

    run_avif_tests.py EXE REFLIST [--write] DIR...

For every NAME.avif in each DIR, runs `EXE -yuv FILE OUT` (the decoded
planes, raw, every bit) and, for files with more than one frame, also
`-frame 4` (or the last frame), and takes the MD5 of each output.  Files
the decoder refuses are recorded as "FAIL".

With --write the results are written to REFLIST (from the reference
build: gcc-built upstream libavif 1.4.2 + dav1d 1.5.4); otherwise they are compared with it and every difference is listed.
"""

import argparse
import glob
import hashlib
import os
import re
import subprocess
import sys
import tempfile
import time


def run(exe, args, timeout=600):
    t0 = time.time()
    p = subprocess.run([exe] + args, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, timeout=timeout)
    return p.returncode, p.stdout.decode("latin-1"), time.time() - t0


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def decode(exe, path, tmp):
    results = {}
    total = 0.0
    out = os.path.join(tmp, "out.yuv")
    rc, text, dt = run(exe, ["-yuv", path, out])
    total += dt
    name = os.path.basename(path)
    results[name] = md5(out) if rc == 0 and os.path.exists(out) else "FAIL"
    m = re.search(r"frames (\d+)", text)
    frames = int(m.group(1)) if m else 1
    if frames > 1:
        n = min(4, frames - 1)
        if os.path.exists(out):
            os.remove(out)
        rc, text, dt = run(exe, ["-yuv", "-frame", str(n), path, out])
        total += dt
        results[name + "#%d" % n] = (md5(out) if rc == 0 and
                                     os.path.exists(out) else "FAIL")
    if os.path.exists(out):
        os.remove(out)
    return results, total


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("reflist")
    ap.add_argument("dirs", nargs="+")
    ap.add_argument("--write", action="store_true")
    a = ap.parse_args()

    got = {}
    times = {}
    with tempfile.TemporaryDirectory() as tmp:
        for d in a.dirs:
            for f in sorted(glob.glob(os.path.join(d, "*.avif"))):
                r, t = decode(a.exe, f, tmp)
                got.update(r)
                times[os.path.basename(f)] = t

    if a.write:
        with open(a.reflist, "w", newline="\n") as f:
            for k in sorted(got):
                f.write("%s %s\n" % (got[k], k))
        print("wrote %d entries to %s" % (len(got), a.reflist))
        return 0

    ref = {}
    with open(a.reflist) as f:
        for line in f:
            h, k = line.rstrip("\n").split(" ", 1)
            ref[k] = h
    bad = 0
    for k in sorted(set(ref) | set(got)):
        r, g = ref.get(k, "-"), got.get(k, "-")
        if r == "-" or g == "-":
            continue
        if r != g:
            bad += 1
            print("DIFF %s: ref %s got %s" % (k, r, g))
    same = sum(1 for k in got if k in ref and ref[k] == got[k])
    print("%d same, %d different, %.1f s decoding" %
          (same, bad, sum(times.values())))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
