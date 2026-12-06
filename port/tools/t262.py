"""t262.py - run test262 on the port's QuickJS (port/test/t262_run.c).

  python t262.py run EXE OUTDIR [--suite DIR] [--only SUBPATH...]
      Lists the tests under DIR (default: the test262 checkout, see extdirs.py), skipping what
      quickjs/test262.conf skips (its [features] =skip and [exclude]) and
      what the runner cannot host ($262.agent, IsHTMLDDA), writes
      OUTDIR/list.txt and runs EXE over it. Each test runs sloppy and
      strict unless its flags say otherwise. A crash or a hang of the
      runner fails that test and the run goes on from the next one.
      Results: OUTDIR/results.txt (one line per run) and summary.txt.

  python t262.py summary OUTDIR
      Pass rate per directory and the failing features, again.

  python t262.py compare OLDDIR NEWDIR
      Tests whose result changed between two runs.

Run with a native Windows Python (subprocess, paths).
"""
import argparse
import collections
import os
import re
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extdirs
CONF = os.path.join(ROOT, 'thirdparty', 'quickjs', 'test262.conf')
STALL = 90	# seconds without a result before the runner is killed


def read_conf():
    skip_feat, excl, incl = set(), [], []
    sec = None
    for line in open(CONF, encoding='utf8'):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        if line.startswith('['):
            sec = line.strip('[]')
            continue
        if sec == 'features' and line.endswith('=skip'):
            skip_feat.add(line[:-5])
        elif sec == 'exclude':
            p = line.replace('test262/test/', '')
            (incl if p.startswith('!') else excl).append(p.lstrip('!'))
    return skip_feat, excl, incl


META = re.compile(r'/\*---(.*?)---\*/', re.S)


def meta_list(text, key):
    m = re.search(r'^\s*' + key + r':\s*\[(.*?)\]', text, re.M | re.S)
    if m:
        return [x.strip() for x in m.group(1).split(',') if x.strip()]
    m = re.search(r'^\s*' + key + r':\s*\n((?:\s*-\s*.*\n)+)', text, re.M)
    if m:
        return [x.strip()[1:].strip() for x in m.group(1).splitlines()
                if x.strip().startswith('-')]
    return []


def parse_test(path):
    src = open(path, encoding='utf8', errors='replace').read()
    m = META.search(src)
    meta = m.group(1) if m else ''
    neg = re.search(r'negative:\s*\n\s*phase:\s*(\w+)\s*\n\s*type:\s*(\w+)',
                    meta)
    if not neg:
        neg = re.search(r'negative:\s*\n\s*type:\s*(\w+)\s*\n\s*phase:\s*(\w+)',
                        meta)
        if neg:
            neg = (neg.group(2), neg.group(1))
    else:
        neg = (neg.group(1), neg.group(2))
    return {
        'flags': meta_list(meta, 'flags'),
        'includes': meta_list(meta, 'includes'),
        'features': meta_list(meta, 'features'),
        'negative': neg,
        'agent': '$262.agent' in src,
        'htmldda': 'IsHTMLDDA' in src,
    }


def list_tests(suite, only):
    skip_feat, excl, incl = read_conf()
    testdir = os.path.join(suite, 'test')
    runs, skipped = [], collections.Counter()
    for dp, dn, fn in os.walk(testdir):
        dn.sort()
        for f in sorted(fn):
            if not f.endswith('.js') or '_FIXTURE' in f:
                continue
            full = os.path.join(dp, f)
            rel = os.path.relpath(full, testdir).replace('\\', '/')
            if only and not any(rel.startswith(o) for o in only):
                continue
            if any(rel.startswith(e) for e in excl) and \
                    not any(rel.startswith(i) for i in incl):
                skipped['excluded'] += 1
                continue
            t = parse_test(full)
            bad = [x for x in t['features'] if x in skip_feat]
            if bad:
                skipped['feature ' + bad[0]] += 1
                continue
            if t['agent'] or t['htmldda']:
                skipped['agent/IsHTMLDDA'] += 1
                continue
            neg = t['negative'] or ('-', '-')
            inc = ','.join(t['includes']) or '-'
            fl = t['flags']
            base = ('r' if 'raw' in fl else '') + ('a' if 'async' in fl else '') + \
                ('b' if 'CanBlockIsTrue' in fl else '')
            p = full.replace('\\', '/')
            feats = ','.join(t['features'])
            if 'module' in fl:
                runs.append(('m' + base, p, inc, neg, feats))
                continue
            if 'onlyStrict' not in fl:
                runs.append((base or '-', p, inc, neg, feats))
            if 'noStrict' not in fl and 'raw' not in fl:
                runs.append(('s' + base, p, inc, neg, feats))
    return runs, skipped


def run(exe, outdir, suite, only):
    os.makedirs(outdir, exist_ok=True)
    runs, skipped = list_tests(suite, only)
    lst = os.path.join(outdir, 'list.txt')
    with open(lst, 'w', encoding='utf8', newline='\n') as f:
        for r in runs:
            f.write('\t'.join([r[0], r[1], r[2], r[3][0], r[3][1]]) + '\n')
    with open(os.path.join(outdir, 'features.txt'), 'w', encoding='utf8') as f:
        for r in runs:
            f.write(r[1] + '\t' + r[4] + '\n')
    res = os.path.join(outdir, 'results.txt')
    harness = os.path.join(suite, 'harness').replace('\\', '/')
    print('%d runs, %d tests skipped' % (len(runs), sum(skipped.values())))
    first, t0 = 0, time.time()
    if os.path.exists(res):
        os.remove(res)
    while first < len(runs):
        p = subprocess.Popen([exe, harness, lst, res, str(first)],
                             stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL)
        last_n, last_t, hung = -1, time.time(), False
        while p.poll() is None:
            time.sleep(2)
            n = count_lines(res)
            if n != last_n:
                last_n, last_t = n, time.time()
                if n and n % 5000 < 50:
                    sys.stdout.write('\r%d/%d %ds' % (n, len(runs),
                                                      time.time() - t0))
                    sys.stdout.flush()
            elif time.time() - last_t > STALL:
                hung = True
                p.kill()
                p.wait()
                break
        n = count_lines(res)
        if n >= len(runs):
            break
        # the runner died (or hung) on test n: record it and go on
        r = runs[n]
        why = 'hang' if hung else 'crash %#x' % (p.returncode & 0xffffffff)
        with open(res, 'a', encoding='utf8', newline='\n') as f:
            f.write('FAIL\t%s\t%s\t%s (runner)\n' % (r[0], r[1], why))
        first = n + 1
    print('\ndone in %ds' % (time.time() - t0))
    with open(os.path.join(outdir, 'skipped.txt'), 'w') as f:
        for k, v in skipped.most_common():
            f.write('%6d %s\n' % (v, k))
    summary(outdir)


def count_lines(path):
    try:
        with open(path, 'rb') as f:
            return f.read().count(b'\n')
    except OSError:
        return 0


def load(outdir):
    out = {}
    for line in open(os.path.join(outdir, 'results.txt'), encoding='utf8',
                     errors='replace'):
        p = line.rstrip('\n').split('\t')
        if len(p) >= 3:
            rel = p[2].split('/test262/test/', 1)[-1]
            out[(p[1], rel)] = (p[0], p[3] if len(p) > 3 else '')
    return out


def summary(outdir):
    res = load(outdir)
    feats = {}
    fp = os.path.join(outdir, 'features.txt')
    if os.path.exists(fp):
        for line in open(fp, encoding='utf8'):
            a, _, b = line.rstrip('\n').partition('\t')
            feats[a.split('/test262/test/', 1)[-1]] = [x for x in b.split(',') if x]
    by_dir = collections.defaultdict(lambda: [0, 0])
    by_feat = collections.Counter()
    for (fl, rel), (st, msg) in res.items():
        d = '/'.join(rel.split('/')[:2])
        by_dir[d][0 if st == 'PASS' else 1] += 1
        if st != 'PASS':
            for x in feats.get(rel, []):
                by_feat[x] += 1
    tot_p = sum(v[0] for v in by_dir.values())
    tot_f = sum(v[1] for v in by_dir.values())
    lines = ['test262: %d passed, %d failed of %d runs (%.2f%%)' % (
        tot_p, tot_f, tot_p + tot_f, 100.0 * tot_p / max(1, tot_p + tot_f)), '']
    lines.append('failures per directory:')
    for d, (p, f) in sorted(by_dir.items(), key=lambda x: -x[1][1]):
        if f:
            lines.append('  %5d / %5d  %s' % (f, p + f, d))
    lines.append('')
    lines.append('features of failing tests:')
    for k, v in by_feat.most_common(40):
        lines.append('  %5d  %s' % (v, k))
    text = '\n'.join(lines) + '\n'
    open(os.path.join(outdir, 'summary.txt'), 'w').write(text)
    print(text)


def compare(old, new):
    a, b = load(old), load(new)
    gained = sorted(k for k in b if b[k][0] == 'PASS' and a.get(k, ('',))[0] == 'FAIL')
    lost = sorted(k for k in b if b[k][0] == 'FAIL' and a.get(k, ('',))[0] == 'PASS')
    print('newly passing: %d, newly failing: %d' % (len(gained), len(lost)))
    for k in lost[:200]:
        print('  LOST %s %s: %s' % (k[0], k[1], b[k][1][:150]))
    return 1 if lost else 0


def main():
    ap = argparse.ArgumentParser()
    sp = ap.add_subparsers(dest='cmd', required=True)
    r = sp.add_parser('run')
    r.add_argument('exe')
    r.add_argument('outdir')
    r.add_argument('--suite', default=extdirs.TEST262)
    r.add_argument('--only', nargs='*', default=[])
    s = sp.add_parser('summary')
    s.add_argument('outdir')
    c = sp.add_parser('compare')
    c.add_argument('old')
    c.add_argument('new')
    a = ap.parse_args()
    if a.cmd == 'run':
        run(os.path.abspath(a.exe), a.outdir, a.suite, a.only)
    elif a.cmd == 'summary':
        summary(a.outdir)
    else:
        sys.exit(compare(a.old, a.new))


if __name__ == '__main__':
    main()
