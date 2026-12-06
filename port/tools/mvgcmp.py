#!/usr/bin/env python3
"""Compare two MVG files written by libsvgtiny's svg2mvg, allowing for the
differences that come from the C runtime and floating-point unit, not from
the library.

    mvgcmp.py A.mvg B.mvg      exit 0 if equivalent, 1 (and a reason) if not

Allowed: MSVC's printf spellings (three-digit exponents, 1.#INF, 1.#IND),
numbers within 1e-3 absolute or relative (x87 code keeps more precision
in intermediates than SSE code; libsvgtiny works in float, so values near
zero after a rotation, such as 7.6e-06 against 6.0e-06, and arc control
points differ in the fourth digit), and
colours within 1 per channel (gradient steps rounding the other way).
"""

import math
import re
import sys

TOKEN = re.compile(r"#[0-9a-fA-F]{6}|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?"
                   r"|[-+]?(?:inf|nan)|\S")


def norm(text):
    text = text.replace("\r", "")
    text = re.sub(r"-?1\.#IND\d*|1\.#QNAN\d*", "nan", text)
    text = re.sub(r"1\.#INF\d*", "inf", text)
    text = re.sub(r"-nan", "nan", text)
    return text


def number(tok):
    try:
        return float(tok)
    except ValueError:
        return None


def same(a, b):
    if a == b:
        return True
    if a.startswith("#") and b.startswith("#") and len(a) == len(b) == 7:
        return all(abs(int(a[i:i + 2], 16) - int(b[i:i + 2], 16)) <= 1
                   for i in (1, 3, 5))
    x, y = number(a), number(b)
    if x is None or y is None:
        return False
    if math.isnan(x) or math.isnan(y):
        return math.isnan(x) and math.isnan(y)
    if math.isinf(x) or math.isinf(y):
        return x == y
    # a thousandth of a pixel, or a thousandth of the value: invisible
    return abs(x - y) <= 1e-3 * max(abs(x), abs(y), 1.0)


def compare(ta, tb):
    la, lb = norm(ta).split("\n"), norm(tb).split("\n")
    if len(la) != len(lb):
        return "line count %d vs %d" % (len(la), len(lb))
    for n, (a, b) in enumerate(zip(la, lb), 1):
        xa, xb = TOKEN.findall(a), TOKEN.findall(b)
        if len(xa) != len(xb):
            return "line %d: token count %d vs %d" % (n, len(xa), len(xb))
        for p, q in zip(xa, xb):
            if not same(p, q):
                return "line %d: %s vs %s" % (n, p, q)
    return None


def main():
    with open(sys.argv[1], errors="replace") as f:
        a = f.read()
    with open(sys.argv[2], errors="replace") as f:
        b = f.read()
    why = compare(a, b)
    if why:
        print(why)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
