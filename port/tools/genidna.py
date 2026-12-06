#!/usr/bin/env python3
"""Generates the tables of html5_idna.js (UTS #46 for the URL parser).

    genidna.py [ICU_UNIDATA_DIR] [OUT.js]

Reads, from the official ICU source (github.com/unicode-org/icu, the
checkout extdirs.py names; Unicode 18 as of 2026-11-29), icu4c/source/data/unidata/:
  norm2/uts46.txt  IdnaMappingTable.txt in gennorm2 syntax: mapped lines
                   ">XXXX", disallowed ">FFFD", ignored ">"; valid and
                   deviation lines are commented out (both valid for
                   nontransitional processing), STD3 rules are left out
                   (the URL standard uses UseSTD3ASCIIRules=false)
  ppucd.txt        Bidi_Class, Joining_Type, Canonical_Combining_Class

and rewrites the block between "/* @@IDNA-TABLES@@ */" and
"/* @@END@@ */" in OUT.js (default
core/netsurf/content/handlers/javascript/quickjs/html5_idna.js).

Table formats (all numbers base 36, ASCII only for js2c.py):
  MAP  "start,len,kind[,payload];..." start as the delta from the previous
       range's end; kind d = disallowed, i = ignored, m = each code point
       maps to the payload sequence ("." joined code points), o = each
       maps to itself + payload (signed delta), a = alternating: the
       first of each pair maps to itself + 1, the second is valid
  BIDI "start,len,class;..." Bidi_Class of the non-L code points
  JT   "start,len,type;..." Joining_Type D, L, R, T (U is the default)
  VIR  "start,len;..." code points with ccc = 9 (virama)
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, HERE)
import extdirs
DEF_ICU = os.path.join(extdirs.ICU, 'icu4c', 'source', 'data', 'unidata')
DEF_OUT = os.path.join(ROOT, 'core', 'netsurf', 'content', 'handlers', 'javascript',
                       'quickjs', 'html5_idna.js')
N = 0x110000


def b36(n):
    if n < 0:
        return '-' + b36(-n)
    d = '0123456789abcdefghijklmnopqrstuvwxyz'
    s = ''
    while True:
        s = d[n % 36] + s
        n //= 36
        if n == 0:
            return s


def rng(s):
    if '..' in s:
        a, b = s.split('..')
        return int(a, 16), int(b, 16)
    return int(s, 16), int(s, 16)


def read_uts46(path):
    """per code point: None (valid), 'd', 'i' or a tuple of code points"""
    m = [None] * N
    for line in open(path, encoding='utf-8'):
        line = line.split('#', 1)[0].strip()
        if not line or '>' not in line:
            continue
        cps, to = line.split('>', 1)
        a, b = rng(cps.strip())
        to = to.strip()
        if to == '':
            v = 'i'
        elif to == 'FFFD':
            v = 'd'
        else:
            v = tuple(int(x, 16) for x in to.split())
        for c in range(a, b + 1):
            m[c] = v
    return m


def read_ppucd(path):
    bc = ['L'] * N
    jt = ['U'] * N
    ccc = [0] * N
    defaults = {}
    blockp = {}
    block_ranges = []

    def props(fields):
        p = {}
        for f in fields:
            if '=' in f:
                k, v = f.split('=', 1)
                p[k] = v
        return p

    def apply(a, b, p):
        if 'bc' in p:
            for c in range(a, b + 1):
                bc[c] = p['bc']
        if 'jt' in p:
            for c in range(a, b + 1):
                jt[c] = p['jt']
        if 'ccc' in p:
            v = int(p['ccc'])
            for c in range(a, b + 1):
                ccc[c] = v

    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if not line or line.startswith('#'):
            continue
        f = line.split(';')
        t = f[0]
        if t == 'defaults':
            defaults = props(f[2:])
            a, b = rng(f[1])
            apply(a, b, defaults)
        elif t == 'block':
            a, b = rng(f[1])
            p = dict(defaults)
            p.update(props(f[2:]))
            blockp = p
            apply(a, b, p)
        elif t in ('cp', 'unassigned'):
            a, b = rng(f[1])
            p = dict(blockp) if blockp else dict(defaults)
            p.update(props(f[2:]))
            apply(a, b, p)
    return bc, jt, ccc


def runs(vals, skip):
    """[(start, len, value)] of the runs whose value isn't skip"""
    out = []
    c = 0
    while c < N:
        v = vals[c]
        if v == skip:
            c += 1
            continue
        e = c
        while e + 1 < N and vals[e + 1] == v:
            e += 1
        out.append((c, e - c + 1, v))
        c = e + 1
    return out


def enc_runs(rs, withval=True):
    out = []
    prev = 0
    for s, n, v in rs:
        f = [b36(s - prev), b36(n)]
        if withval:
            f.append(v)
        out.append(','.join(f))
        prev = s + n
    return ';'.join(out)


def enc_map(m):
    out = []
    prev = 0
    c = 0
    while c < N:
        v = m[c]
        if v is None:
            c += 1
            continue
        if v in ('d', 'i'):
            e = c
            while e + 1 < N and m[e + 1] == v:
                e += 1
            out.append((c, e - c + 1, v, None))
            c = e + 1
            continue
        # one code point: try a run with the same delta
        if len(v) == 1:
            d = v[0] - c
            e = c
            while e + 1 < N and isinstance(m[e + 1], tuple) and \
                    len(m[e + 1]) == 1 and m[e + 1][0] - (e + 1) == d:
                e += 1
            if e > c:
                out.append((c, e - c + 1, 'o', b36(d)))
                c = e + 1
                continue
            # alternating pairs: c -> c+1, c+1 valid, c+2 -> c+3 ...
            if d == 1:
                k = 0
                while c + 2 * k + 1 < N and \
                        m[c + 2 * k] == (c + 2 * k + 1,) and \
                        m[c + 2 * k + 1] is None:
                    k += 1
                if k >= 2:
                    out.append((c, 2 * k, 'a', None))
                    c += 2 * k
                    continue
        e = c
        while e + 1 < N and m[e + 1] == v:
            e += 1
        out.append((c, e - c + 1, 'm', '.'.join(b36(x) for x in v)))
        c = e + 1
    s = []
    for st, n, k, pay in out:
        f = [b36(st - prev), b36(n), k]
        if pay is not None:
            f.append(pay)
        s.append(','.join(f))
        prev = st + n
    return ';'.join(s)


def chunk(name, s, width=72):
    lines = ['var %s = ' % name]
    parts = [s[i:i + width] for i in range(0, len(s), width)]
    body = ' +\n'.join("\t'%s'" % p for p in parts)
    return lines[0] + '\n' + body + ';\n'


def main():
    icu = sys.argv[1] if len(sys.argv) > 1 else DEF_ICU
    out = sys.argv[2] if len(sys.argv) > 2 else DEF_OUT
    m = read_uts46(os.path.join(icu, 'norm2', 'uts46.txt'))
    bc, jt, ccc = read_ppucd(os.path.join(icu, 'ppucd.txt'))
    # ASCII is handled in code; bidi classes kept: everything not L
    for c in range(0x80):
        bc[c] = 'L'
    bidi = runs(bc, 'L')
    jts = runs([x if x in ('D', 'L', 'R', 'T') else 'U' for x in jt], 'U')
    vir = runs([1 if x == 9 else 0 for x in ccc], 0)
    ver = '?'
    for line in open(os.path.join(icu, 'ppucd.txt'), encoding='utf-8'):
        if line.startswith('ucd;'):
            ver = line.strip().split(';')[1]
            break
    text = ('/* generated by port/tools/genidna.py from ICU\'s uts46.txt and\n'
            ' * ppucd.txt (Unicode %s): do not edit by hand */\n' % ver +
            chunk('MAP', enc_map(m)) +
            chunk('BIDI', enc_runs(bidi)) +
            chunk('JT', enc_runs(jts)) +
            chunk('VIR', enc_runs(vir, False)))
    src = open(out, encoding='ascii').read()
    a = src.index('/* @@IDNA-TABLES@@ */')
    b = src.index('/* @@END@@ */')
    src = src[:a] + '/* @@IDNA-TABLES@@ */\n' + text + src[b:]
    with open(out, 'w', encoding='ascii', newline='\n') as f:
        f.write(src)
    print('MAP %d BIDI %d JT %d VIR %d bytes' % (
        len(enc_map(m)), len(enc_runs(bidi)), len(enc_runs(jts)),
        len(enc_runs(vir, False))))


if __name__ == '__main__':
    main()
