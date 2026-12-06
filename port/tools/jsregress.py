#!/usr/bin/env python3
"""JS regression and speed checks for netsurf.exe.  Run with a native Python.

  jsregress.py fetch MIRROR
      Download html5test (MIT licensed, by Niels Leenheer) into MIRROR, which
      must be outside the tree.  Later runs need no network.

  jsregress.py run EXE MIRROR OUT.json [--rep N] [--repeat K] [--prof SAMPLES]
      Serve MIRROR, port/test on http://127.0.0.1, run EXE over
        /index.html     html5test, every test result and the score
        /test/js_dom_probe.html
        /test/js_bench.html   timed sections
      and write what they reported to OUT.json.  --repeat runs the whole set K
      times and keeps each timing's minimum.  --rep N re-runs html5test's
      updateColumn N times, for timing.  --prof SAMPLES runs html5test only,
      under nsprof.exe.

  jsregress.py serve MIRROR [--port N]
      Only serve MIRROR and port/test, on every network interface (port
      8780 unless given), for netsurf.exe on another machine: the RISC NT
      boxes have no modern Python. Open /index.html there for html5test;
      its score shows on the page. Ctrl+C stops it.

  jsregress.py compare BASE.json NEW.json
      Lists results that changed and timings side by side.  Exit status 1 if
      the score fell, a test result changed or the probe changed.

The mirror differs from the real site in that WhichBrowser and its page are
served locally over http and a small harness script is added; see HARNESS.
"""
import argparse
import http.server
import json
import os
import re
import socketserver
import subprocess
import sys
import threading
import time
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
TESTDIR = os.path.normpath(os.path.join(HERE, '..', 'test'))
FILES = ['index.html', 'scripts/base.js', 'scripts/8/engine.js',
         'scripts/8/data.js', 'css/main.css',
         'assets/csp.html']  # the page html5test's CSP 1.0 check frames
# WhichBrowser answers from the request's User-Agent header, not the ua=
# parameter; html5test marks desktop-only features (editing, drag and drop)
# unconfirmed unless it reports a desktop, so ask as NetSurf on Windows.
DETECT_UA = 'Mozilla/5.0 (Windows NT 4.0) NetSurf/3.12'
DETECT = ('https://api.whichbrowser.net/rel/detect.js?ua=Mozilla%2F5.0%20'
          '(Windows%20NT%204.0)%20NetSurf%2F3.12&e=0&f=16&r=7b2e3q&w=1024&h=768')

HARNESS = r'''<script>
(function () {
	var orig = ResultsTable.prototype.updateColumn;
	var m = /[?&]rep=([0-9]+)/.exec(location.search);
	var reps = m ? parseInt(m[1], 10) : 0;
	function now() { return new Date().getTime(); }
	function out(s) { console.error(s); }
	ResultsTable.prototype.updateColumn = function (c, d) {
		var t = now(), self = this, r, i, n = 0;
		orig.call(this, c, d);
		out('H5 first ' + (now() - t));
		out('H5 score ' + d.score + ' ' + d.maximum);
		r = String(d.results);
		out('H5 reslen ' + r.length);
		for (i = 0; i < r.length; i += 1500)
			out('H5 res ' + r.substring(i, i + 1500));
		function again() {
			var t2;
			if (n++ >= reps) {
				out('H5 DONE');
				/* the log is buffered: push the line out of it */
				for (i = 0; i < 6; i++)
					out('H5 pad ' + r.substring(0, 1500));
				return;
			}
			t2 = now();
			orig.call(self, c, d);
			out('H5 rep ' + (now() - t2));
			window.setTimeout(again, 0);
		}
		window.setTimeout(again, 500);
	};
})();
</script>
'''


def fetch(mirror):
    for f in FILES:
        path = os.path.join(mirror, f)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        req = urllib.request.Request('https://html5test.com/' + f,
                                     headers={'User-Agent': 'Mozilla/5.0'})
        with urllib.request.urlopen(req) as r, open(path, 'wb') as o:
            o.write(r.read())
    req = urllib.request.Request(DETECT, headers={'User-Agent': DETECT_UA})
    with urllib.request.urlopen(req) as r:
        with open(os.path.join(mirror, 'detect.js'), 'wb') as o:
            o.write(r.read())


def patched_index(mirror):
    with open(os.path.join(mirror, 'index.html'), encoding='utf-8') as f:
        s = f.read()
    s = s.replace("https://api.whichbrowser.net/rel/detect.js?", "/detect.js?")
    s = re.sub(r'<script data-cfasync[^>]*></script>', '', s)
    tag = "<script src='scripts/8/data.js' type='text/javascript'></script>"
    if tag not in s:
        raise SystemExit('index.html: no data.js tag')
    return s.replace(tag, tag + '\n' + HARNESS)


def server(mirror, host='127.0.0.1', port=0):
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            path = urllib.parse.urlparse(self.path).path
            data = None
            if path in ('/', '/index.html'):
                data = patched_index(mirror).encode('utf-8')
            else:
                if path.startswith('/test/'):
                    full = os.path.join(TESTDIR, path[6:])
                else:
                    full = os.path.join(mirror, path.lstrip('/'))
                if os.path.isfile(full):
                    with open(full, 'rb') as f:
                        data = f.read()
            if data is None:
                self.send_error(404)
                return
            ctype = {'.html': 'text/html; charset=utf-8',
                     '.js': 'text/javascript',
                     '.css': 'text/css',
                     '.svg': 'image/svg+xml',
                     '.png': 'image/png',
                     '.jpg': 'image/jpeg',
                     '.gif': 'image/gif',
                     '.webp': 'image/webp',
                     '.jxl': 'image/jxl',
                     '.json': 'application/json',
                     '.wasm': 'application/wasm'}.get(
                         os.path.splitext(path)[1].lower(),
                         'text/html; charset=utf-8')
            self.send_response(200)
            self.send_header('Content-Type', ctype)
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
        daemon_threads = True

        def handle_error(self, request, client_address):
            pass        # netsurf is killed with connections open

    s = S((host, port), H)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s, s.server_address[1]

def lan_addresses():
    """This machine's IPv4 addresses, for typing into another machine."""
    import socket
    out = []
    try:
        out = [a for a in socket.gethostbyname_ex(socket.gethostname())[2]
               if not a.startswith('127.')]
    except OSError:
        pass
    return out or ['<this PC\'s address>']



def run_page(exe, url, done, limit, prof=None):
    """Runs EXE on URL until DONE is logged; returns the log text."""
    log = os.path.join(os.path.dirname(exe), 'jsregress-%s.log' % done[:2])
    if os.path.exists(log):
        os.remove(log)
    cmd = [exe, '-V', log, url]
    if prof:
        cmd = [os.path.join(os.path.dirname(prof[0]) or '.', 'nsprof.exe'),
               prof[0], '1'] + cmd
    p = subprocess.Popen(cmd, cwd=os.path.dirname(exe))
    end = time.time() + limit
    text = ''
    try:
        while time.time() < end and p.poll() is None:
            time.sleep(0.25)
            try:
                with open(log, encoding='latin-1') as f:
                    text = f.read()
            except OSError:
                continue
            if done in text:
                break
        else:
            print('!! no "%s" from %s' % (done, url))
    finally:
        if prof:
            # end the target so that nsprof finishes and closes its file
            subprocess.run(['taskkill', '/f', '/im', os.path.basename(exe)],
                           capture_output=True)
            p.wait()
        else:
            p.kill()
            p.wait()
    with open(log, encoding='latin-1') as f:
        return f.read()


def parse(text, res):
    def fld(pat):
        return re.findall(pat, text)
    for ms in fld(r'H5 first (\d+)'):
        res['times']['h5.first'] = int(ms)
    reps = [int(x) for x in fld(r'H5 rep (\d+)')]
    if reps:
        res['times']['h5.rep'] = min(reps)
    s = fld(r'H5 score (\d+) (\d+)')
    if s:
        res['score'] = [int(s[0][0]), int(s[0][1])]
    r = ''.join(fld(r'H5 res (\S*)'))
    if r:
        res['results'] = dict(x.split('=', 1) for x in r.split(',') if '=' in x)
    p = fld(r'PROBE (\d+ .*)')
    if p:
        res['probe'] = [x.rstrip() for x in p]
    for name, ms in fld(r'BENCH (\S+) (\d+)'):
        if name != 'done':
            res['times'][name] = int(ms)
    if 'H5 first' in text:
        rb = [int(x) for x in fld(r'box tree rebuilt .* in (\d+) ms')]
        if rb:
            res['times']['h5.rebuild.max'] = max(rb)
            res['times']['h5.rebuild.min'] = min(rb)
    for v in fld(r'BENCHSUM (\d+)'):
        res['benchsum'] = int(v)
    res['timeouts'] = res.get('timeouts', 0) + len(fld('DEADLINE hit'))
    res['uncaught'] = res.get('uncaught', 0) + len(fld('LIFE js .*exception'))


def merge_min(a, b):
    for k, v in b['times'].items():
        a['times'][k] = min(a['times'].get(k, v), v)


def run(a):
    srv, port = server(a.mirror)
    base = 'http://127.0.0.1:%d' % port
    exe = os.path.abspath(a.exe)
    out = {'exe': exe, 'times': {}}
    h5 = base + '/index.html' + ('?rep=%d' % a.rep if a.rep else '')
    if a.prof:
        prof = (os.path.abspath(a.prof),)
        parse(run_page(exe, h5, 'H5 DONE', a.limit, prof), out)
    else:
        for i in range(a.repeat):
            r = {'times': {}}
            parse(run_page(exe, h5, 'H5 DONE', a.limit), r)
            parse(run_page(exe, base + '/test/js_dom_probe.html',
                           'PROBE 71 done', a.limit), r)
            parse(run_page(exe, base + '/test/js_bench.html', 'BENCH done 0',
                           a.limit), r)
            if i:
                merge_min(out, r)
                r['times'] = out['times']
            out.update(r)
    srv.shutdown()
    with open(a.out, 'w') as f:
        json.dump(out, f, indent=1, sort_keys=True)
    print('score %s, %d results, %d probe lines, %d timeouts' % (
        out.get('score'), len(out.get('results', {})),
        len(out.get('probe', [])), out.get('timeouts', 0)))


def compare(a):
    with open(a.base) as f:
        x = json.load(f)
    with open(a.new) as f:
        y = json.load(f)
    bad = 0
    print('score: %s -> %s' % (x.get('score'), y.get('score')))
    if (y.get('score') or [0])[0] < (x.get('score') or [0])[0]:
        bad += 1
    rx, ry = x.get('results', {}), y.get('results', {})
    for k in sorted(set(rx) | set(ry)):
        if rx.get(k) != ry.get(k):
            print('  result %s: %s -> %s' % (k, rx.get(k), ry.get(k)))
            bad += 1
    if len(ry) < len(rx) or not ry:
        print('  results: %d -> %d' % (len(rx), len(ry)))
        bad += 1
    if x.get('benchsum') != y.get('benchsum'):
        print('  bench checksum: %s -> %s' % (x.get('benchsum'),
                                              y.get('benchsum')))
        bad += 1
    px, py = x.get('probe', []), y.get('probe', [])
    if px != py:
        bad += 1
        print('  probe differs (%d vs %d lines)' % (len(px), len(py)))
        for l, m in zip(px, py):
            if l != m:
                print('   - %s\n   + %s' % (l, m))
    if y.get('timeouts', 0) > x.get('timeouts', 0):
        print('  timeouts: %d -> %d' % (x['timeouts'], y['timeouts']))
        bad += 1
    print('\n%-22s %8s %8s %7s' % ('timing (ms)', 'base', 'new', 'ratio'))
    tx, ty = x['times'], y['times']
    for k in sorted(set(tx) | set(ty)):
        p, q = tx.get(k), ty.get(k)
        ratio = '%.2f' % (float(q) / p) if p and q is not None else '-'
        print('%-22s %8s %8s %7s' % (k, p, q, ratio))
    print('\n%s' % ('REGRESSIONS: %d' % bad if bad else 'no regressions'))
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__,
            formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('fetch')
    p.add_argument('mirror')
    p = sub.add_parser('run')
    p.add_argument('exe')
    p.add_argument('mirror')
    p.add_argument('out')
    p.add_argument('--rep', type=int, default=0)
    p.add_argument('--repeat', type=int, default=1)
    p.add_argument('--limit', type=int, default=120)
    p.add_argument('--prof')
    p = sub.add_parser('serve')
    p.add_argument('mirror')
    p.add_argument('--port', type=int, default=8780)
    p = sub.add_parser('compare')
    p.add_argument('base')
    p.add_argument('new')
    a = ap.parse_args()
    if a.cmd == 'fetch':
        fetch(a.mirror)
    elif a.cmd == 'serve':
        s, port = server(a.mirror, '0.0.0.0', a.port)
        for addr in lan_addresses():
            print('html5test:  http://%s:%d/index.html' % (addr, port))
            print('test pages: http://%s:%d/test/js_dom_probe.html and the like' % (addr, port))
        print('Ctrl+C stops it.', flush=True)
        try:
            threading.Event().wait()
        except KeyboardInterrupt:
            s.shutdown()
    elif a.cmd == 'run':
        run(a)
    else:
        sys.exit(compare(a))


if __name__ == '__main__':
    main()
