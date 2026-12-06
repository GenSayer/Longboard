#!/usr/bin/env python3
"""Scores css3test.com in netsurf.exe, for every filter at once.  Native Python.

    css3t.py EXE [COPYDIR] [SECONDS] [OUT.txt]
    css3t.py page EXE FILTER [COPYDIR] [SECONDS]
    css3t.py diff OLD.txt NEW.txt

The first form serves the local copy (SITECOPIES/css3test.com, see extdirs.py) on
http://127.0.0.1:8772/ with csstest.js replaced by a hook module that runs
every test once, with css3test's own Supports and Test.groups logic but no
result DOM, and logs each feature's result.  The filter scores (All except
CSS 2.2, CSS 2.2, the snapshots, CSS, SVG, WHATWG ...) are then worked out
here with the page's own filter rules and score formula (the mean of each
feature's passed/total).  OUT.txt gets one line per feature,
"spec|group|feature|passed/total|failed tests", for "diff".

"page" loads the real page with ?filter=FILTER and prints the score the page
itself shows, to check the hook's numbers against.
"""
import http.server, json, os, re, socketserver, subprocess, sys, threading, time

got = []
seen = set()
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import extdirs
DEFCOPY = os.path.join(extdirs.SITECOPIES, 'css3test.com')
PORT = 8772

HOOK_JS = r'''
import Specs from './tests.js';
var buf = [], seq = 0;
function flush() {
	var body, n, x;
	if (!buf.length) return;
	seq++;
	queue.push({ seq: seq, body: '#' + seq + '\n' + buf.join('\n'), tries: 0 });
	buf = [];
	if (queue.length === 1) pump();
}
/* netsurf's synchronous XHR does not block and can drop requests, so
 * send one at a time, asynchronously, until the server acknowledges */
var queue = [];
function pump() {
	var q = queue[0], x, done = false;
	if (!q) return;
	function again() {
		if (done) return;
		done = true;
		if (x && x.responseText === 'ok ' + q.seq) queue.shift();
		else q.tries++;
		setTimeout(pump, 0);
	}
	x = new XMLHttpRequest();
	x.open('POST', '/__c3t?' + q.seq + '.' + q.tries, true);
	x.onload = again;
	x.onerror = again;
	setTimeout(again, 3000);
	try { x.send(q.body); } catch (e) { again(); }
}
function out(s) { buf.push(s); if (buf.length >= 50) flush(); }
var groups = {
	values: function (test, name, tests) {
		var properties = tests[name].properties || tests.properties, failed = [];
		for (var j = 0, property; (property = properties[j++]); ) {
			if (!Supports.property(property).success) { properties.splice(--j, 1); continue; }
			if (!Supports.value(property, test).success) failed.push(property);
		}
		return { success: properties.length > 0 ? 1 - failed.length / properties.length : 0 };
	},
	properties: function (value, property) { return Supports.value(property, value); },
	descriptors: function (value, descriptor, tests) {
		var required = undefined;
		if (tests[descriptor].required) {
			if (tests[descriptor].required[value]) required = tests[descriptor].required[value];
			else if (tests[descriptor].required['*']) required = tests[descriptor].required['*'];
		}
		return Supports.descriptorvalue(descriptor, value, required);
	},
	selectors: function (test) { return Supports.selector(test); },
	declaration: function (test) { return Supports.declaration(test); },
	'@rules': function (test) { return Supports.atrule(test); },
	interfaces: function (value, name, tests) {
		return Supports.attributeOrMethod(name, value, tests[name].required, tests[name].interface);
	},
	'Media queries': function (test) { return Supports.mq(test); },
};
var t0 = +new Date(), names = Object.keys(Specs), k = 0;
function one(spec) {
	var S = Specs[spec], g, f, i;
	out('C3T m ' + spec + '	' + JSON.stringify({ status: S.status || null,
		devtype: (S.links && S.links.devtype) || null }));
	for (g in groups) {
		var these = S[g];
		for (f in these) {
			if (f === 'properties') continue;
			var tests = these[f].tests || these[f], passed = 0, bad = [];
			tests = tests instanceof Array ? tests : [tests];
			for (i = 0; i < tests.length; i++) {
				var r, s;
				try { r = groups[g](tests[i], f, these); } catch (e) { r = { success: 0 }; }
				s = typeof r === 'object' ? +r.success : 0;
				if (!(s >= 0)) s = 0;
				passed += s;
				if (s < 1) bad.push(String(tests[i]).replace(/\s+/g, ' ') +
					(s > 0 ? ' (' + Math.round(s * 100) + '%)' : ''));
			}
			out('C3T r ' + spec + '	' + g + '	' + f + '	' + passed + '	' + tests.length +
				'	' + bad.join(' ‖ '));
		}
	}
}
function step() {
	if (k >= names.length) {
		out('C3T end ' + (+new Date() - t0) + 'ms');
		flush();
		return;
	}
	out('C3T s ' + names[k]);
	flush();
	try { one(names[k]); } catch (e) { out('C3T x ' + names[k] + ' ' + e); }
	flush();
	k++;
	setTimeout(step, 0);
}
step();
'''

PAGE_HOOK = b'''<script>
addEventListener('load', function () { setTimeout(function () {
	var x = new XMLHttpRequest();
	x.open('POST', '/__c3t', false);
	x.send('C3T page ' + document.getElementById('score').textContent + ' ' +
		document.getElementById('passedTests').textContent + '/' +
		document.getElementById('totalTests').textContent + ' ' +
		document.getElementById('timeTaken').textContent);
}, 500); });
</script>
'''


def serve(root, hook):
    class H(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *a, **k):
            super().__init__(*a, directory=root, **k)

        def log_message(self, *a):
            pass

        def send(self, ctype, data):
            self.send_response(200)
            self.send_header('Content-Type', ctype)
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            p = self.path.split('?')[0]
            if p in ('/', '/index.html'):
                data = open(os.path.join(root, 'index.html'), 'rb').read()
                if hook:
                    data = data.replace(b'src="csstest.js"', b'src="__css3t.js"')
                else:
                    data = data.replace(b'</body>', PAGE_HOOK + b'</body>')
                return self.send('text/html', data)
            if p == '/__css3t.js':
                return self.send('text/javascript', HOOK_JS.encode('utf-8'))
            return super().do_GET()

        def do_POST(self):
            n = int(self.headers.get('Content-Length', '0'))
            body = self.rfile.read(n).decode('utf-8', 'replace')
            head, _, rest = body.partition('\n')
            if os.environ.get('CSS3T_DBG'):
                print('POST', self.path, n, repr(body[:40]), flush=True)
            if head.startswith('#'):
                if head not in seen:
                    seen.add(head)
                    got.append(rest)
                return self.send('text/plain', ('ok ' + head[1:]).encode())
            got.append(body)
            self.send('text/plain', b'ok')
    socketserver.TCPServer.allow_reuse_address = True
    srv = socketserver.ThreadingTCPServer(('127.0.0.1', PORT), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


def run(exe, url, secs, done):
    log = os.path.join(os.path.dirname(os.path.abspath(exe)), 'css3t.log')
    if os.path.exists(log):
        os.remove(log)
    exe = os.path.abspath(exe)
    heap = os.environ.get('CSS3T_HEAP', '256')
    args = [exe, '-V', log] if os.environ.get('CSS3T_LOG') else [exe]
    p = subprocess.Popen(args + ['--js_heap_limit=' + heap, url], cwd=os.path.dirname(os.path.abspath(exe)))
    t = time.time()
    txt = ''
    while time.time() - t < secs:
        time.sleep(1)
        txt = '\n'.join(got)
        if done in txt:
            break
        if os.path.exists(log):
            lt = open(log, encoding='utf-8', errors='replace').read()
            if done in lt:
                txt = lt
                break
    p.kill()
    return txt, time.time() - t


FILTERS = [('', 'All except CSS 2.2'), ('all', 'All'), ('stable', 'Stable'),
           ('experimental', 'Experimental'), ('csswg', 'CSS'),
           ('houdini', 'CSS Houdini'), ('svgwg', 'SVG'), ('whatwg', 'WHATWG'),
           ('others', 'Others'), ('css2.2', 'CSS 2.2')] + \
          [('css%d' % y, 'CSS %d' % y) for y in
           (2007, 2010, 2015, 2017, 2018, 2020, 2021, 2022, 2023, 2024)]


def keep(flt, meta):
    st, dt = meta['status'], meta['devtype']
    if flt == 'stable' and st and st.get('stability') != 'stable':
        return False
    if flt == 'experimental' and st and st.get('stability') == 'stable':
        return False
    if re.match(r'^css\d', flt):
        if not st or st.get('first-snapshot') is None:
            return False
        snap = float(flt[3:])
        if st['first-snapshot'] > snap or ('last-snapshot' in st and st['last-snapshot'] < snap):
            return False
        return True
    if flt == '' and st and st.get('first-snapshot') == 2.2:
        return False
    if flt == 'csswg' and dt and 'fxtf' not in dt:
        return False
    if flt == 'houdini' and (not dt or 'houdini' not in dt):
        return False
    if flt == 'svgwg' and dt != 'svgwg':
        return False
    if flt == 'whatwg' and dt != 'whatwg':
        return False
    if flt == 'others' and (not dt or re.search('fxtf|houdini|svgwg|whatwg', dt)):
        return False
    return True


def score(meta, rows, flt):
    passed = total = pt = tt = 0
    for spec, g, f, p, t, bad in rows:
        if t and keep(flt, meta[spec]):
            total += 1
            passed += p / t
            pt += p
            tt += t
    pc = int(100 * passed / total + 0.5) if total else 0
    return pc, 100 * passed / total if total else 0, int(pt), tt, total


def parse(txt):
    meta, rows = {}, []
    for ln in txt.splitlines():
        if ln.startswith('C3T m ') or ' C3T m ' in ln:
            s = ln[ln.index('C3T m ') + 6:]
            spec, js = s.split('\t', 1)
            meta[spec] = json.loads(js)
        elif 'C3T r ' in ln:
            s = ln[ln.index('C3T r ') + 6:].split('\t')
            if len(s) >= 5:
                rows.append((s[0], s[1], s[2], float(s[3]), int(s[4]),
                             s[5] if len(s) > 5 else ''))
    return meta, rows


def main():
    a = sys.argv[1:]
    if a and a[0] == 'diff':
        def load(fn):
            d = {}
            for l in open(fn, encoding='utf-8'):
                s = l.rstrip('\n').split('	', 4)
                if len(s) >= 4:
                    d[' | '.join(s[:3])] = s[3]
            return d
        old, new = load(a[1]), load(a[2])
        for k in sorted(set(old) | set(new)):
            if old.get(k) != new.get(k):
                print('%s: %s -> %s' % (k, old.get(k), new.get(k)))
        return
    if a and a[0] == 'page':
        exe, flt = a[1], a[2]
        root = a[3] if len(a) > 3 else DEFCOPY
        secs = int(a[4]) if len(a) > 4 else 180
        srv = serve(root, False)
        txt, el = run(exe, 'http://127.0.0.1:%d/?filter=%s' % (PORT, flt), secs, 'C3T page')
        srv.shutdown()
        m = re.findall(r'C3T page (.*)', txt)
        print(m[-1] if m else 'no score seen (%.0fs)' % el)
        return
    exe = a[0]
    root = a[1] if len(a) > 1 else DEFCOPY
    secs = int(a[2]) if len(a) > 2 else 240
    outf = a[3] if len(a) > 3 else None
    srv = serve(root, True)
    txt, el = run(exe, 'http://127.0.0.1:%d/' % PORT, secs, 'C3T end')
    srv.shutdown()
    meta, rows = parse(txt)
    m = re.findall(r'C3T end (\S+)', txt)
    print('specs %d, features %d, run %s, wall %.0fs' % (len(meta), len(rows),
          m[-1] if m else 'NOT FINISHED', el))
    for flt, name in FILTERS:
        pc, exact, pt, tt, nf = score(meta, rows, flt)
        print('%-20s %3d%%  (%.2f)  %5d/%-5d tests  %4d features' % (name, pc, exact, pt, tt, nf))
    for ln in txt.splitlines():
        if 'C3T x ' in ln:
            print('script error:', ln[ln.index('C3T x ') + 6:])
    if not m:
        st = re.findall(r'C3T s (\S+)', txt)
        print('stopped in spec:', st[-1] if st else '?')
    if outf:
        with open(outf + '.meta.json', 'w', encoding='utf-8') as fo:
            json.dump(meta, fo, indent=0)
        with open(outf, 'w', encoding='utf-8') as fo:
            for spec, g, f, p, t, bad in rows:
                fo.write('%s	%s	%s	%g/%d	%s\n' % (spec, g, f, p, t, bad))


main()
