#!/usr/bin/env python3
"""Report on a port/tools/nsprof.c sample file.

  nsprof.py SYMS SAMPLES [--from MS] [--to MS] [--top N] [--under FUNC]

SYMS is `dumpbin /symbols EXE` output from a build linked with
/debug /debugtype:coff /pdb:none, which unlike a map file has static
functions.  Prints flat time (EIP) and inclusive time (function anywhere on
the stack).  --under keeps only samples with FUNC on the stack.
"""
import argparse
import bisect
import collections
import re


def load_syms(path):
    # 0AB 00001234 SECT1  notype ()    External     | _name
    pat = re.compile(r'^\w+ ([0-9A-Fa-f]{8}) SECT(\d+)\s+\w+ \(\)\s+\w+\s+\| (\S+)')
    syms = []
    for line in open(path, errors='replace'):
        m = pat.match(line)
        if m and m.group(2) == '1':
            name = m.group(3).lstrip('_')
            name = re.sub(r'@\d+$', '', name)
            syms.append((0x400000 + int(m.group(1), 16), name))
    syms.sort()
    return [s[0] for s in syms], [s[1] for s in syms]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('syms')
    ap.add_argument('samples')
    ap.add_argument('--from', dest='start', type=int, default=0)
    ap.add_argument('--to', type=int, default=1 << 40)
    ap.add_argument('--top', type=int, default=40)
    ap.add_argument('--under')
    a = ap.parse_args()
    addrs, names = load_syms(a.syms)

    def name(x):
        i = bisect.bisect_right(addrs, x) - 1
        return names[i] if i >= 0 else '?'

    flat = collections.Counter()
    incl = collections.Counter()
    total = 0
    for line in open(a.samples):
        f = line.split()
        if len(f) < 2 or not a.start <= int(f[0]) <= a.to:
            continue
        eip = int(f[1], 16)
        stack = set(name(int(w, 16)) for w in f[2:] if int(w, 16) < 0x2000000)
        top = name(eip) if 0x401000 <= eip < addrs[-1] + 0x10000 else '(system)'
        stack.add(top)
        if a.under and a.under not in stack:
            continue
        total += 1
        flat[top] += 1
        for n in stack:
            incl[n] += 1

    print('samples: %d' % total)
    if not total:
        return
    print('\n--- flat ---')
    for n, c in flat.most_common(a.top):
        print('%6d %5.1f%%  %s' % (c, 100.0 * c / total, n))
    print('\n--- inclusive ---')
    for n, c in incl.most_common(a.top):
        print('%6d %5.1f%%  %s' % (c, 100.0 * c / total, n))


if __name__ == '__main__':
    main()
