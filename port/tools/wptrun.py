#!/usr/bin/env python3
"""Runs a subset of web-platform-tests in netsurf.exe.  Native
Windows Python (ctypes, for the screenshots).

    wptrun.py run EXE OUT.txt DIR [DIR ...] [--shots SHOTDIR] [--only RE]
    wptrun.py diff OLD.txt NEW.txt
    wptrun.py sum OUT.txt [DEPTH]

DIRs are relative to the wpt checkout (WPT_ROOT, see extdirs.py; css/CSS2/floats, css/css-flexbox ...) or
single test files.  The tree is served on http://127.0.0.1:8774/; one
netsurf process walks through the tests, driven by a small script put into
each page's head (window.__wpt), which posts back once the page has loaded
(and lost class "reftest-wait"); the next URL comes in the reply.

- reftests (link rel=match / mismatch): the drawable window (800x600) is
  shot after the test and after its reference (cached per reference) and
  compared; meta name=fuzzy is honoured, else any difference fails.
- testharness tests: testharnessreport.js is replaced by a hook that posts
  each subtest's status.  Result is passed/total subtests.
- crashtests (-crash): pass when the page loads.
- other pages (the CSS 2.1 visual tests without a reference): shot and
  checked for pure red (#f00) pixels, as most of them say "no red".

A page that doesn't report within 12 s is a timeout: netsurf is killed
and started again on the next one.  OUT.txt: one line per test, tab
separated: path, kind, PASS/FAIL/TIMEOUT/ERROR, detail.  With --shots,
failing reftests save TEST.png and REF.png there.
"""
import ctypes, ctypes.wintypes as W, html, http.server, json, os, re
import socketserver, struct, subprocess, sys, threading, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import extdirs
ROOT = extdirs.WPT
PORT = int(os.environ.get('WPT_PORT') or 8774)
BASE = 'http://127.0.0.1:%d' % PORT
VW, VH = 800, 600
TIMEOUT = 12.0

HEAD_JS = r'''<script>(function(){
var sent = false, kind = "%s";
try { if (window.top !== window) return; } catch (e) { return; }	/* frames don't report */
function post(r) {
	if (sent) return; sent = true;
	var x = new XMLHttpRequest();
	x.open("POST", "/__wpt/done", true);
	x.onload = function () { var u = x.responseText; if (u) location.href = u; };
	x.send(JSON.stringify({ path: location.pathname, r: r, err: errs.slice(0, 5) }));
}
window.__wptPost = post;
var errs = [];
window.addEventListener("error", function (e) {
	errs.push(String(e.message).slice(0, 150) + " @" + String(e.filename || "").replace(/^.*\//, "") + ":" + e.lineno);
});
function ready() {
	var n = 0;
	(function poll() {
		var de = document.documentElement;
		if (n++ < 60 && de && / reftest-wait /.test(" " + de.className + " ")) { setTimeout(poll, 100); return; }
		setTimeout(function () { post(null); }, 150);
	})();
}
if (kind === "th") setTimeout(function () { post({ timeout: 1 }); }, 10000);
else if (document.readyState === "complete") ready();
else window.addEventListener("load", ready);
})();</script>'''

REPORT_JS = r'''
try { setup({ output: false, explicit_timeout: false, timeout_multiplier: 1 }); } catch (e) {}
add_completion_callback(function (tests, status) {
	var out = [], i, t;
	for (i = 0; i < tests.length; i++) {
		t = tests[i];
		out.push([String(t.name).slice(0, 200), t.status, String(t.message || "").slice(-240)]);
	}
	if (window.__wptPost) window.__wptPost({ status: status.status, message: String(status.message || "").slice(0, 300), tests: out });
});
'''

# ---------------------------------------------------------------- manifest

SKIPDIRS = ('support', 'reference', 'references', 'resources', 'tools')


def classify(path):
    """(kind, refs, fuzzy) for a test file, or None if it isn't a test"""
    base = os.path.basename(path)
    if re.search(r'(-ref|-notref|-manual|-print|\.tentative-ref)\.', base) or \
            re.search(r'-ref\d*\.', base) or base.startswith('ref-'):
        return None
    try:
        with open(path, 'rb') as f:
            text = f.read(65536).decode('utf-8', 'replace')
    except OSError:
        return None
    if 'class="print"' in text or "reftest-paged" in text:
        return None
    refs = []
    for m in re.finditer(r'<link\b[^>]*>', text, re.I):
        tag = m.group(0)
        rel = re.search(r'\brel\s*=\s*["\']?(match|mismatch)\b', tag, re.I)
        href = re.search(r'\bhref\s*=\s*["\']([^"\']+)', tag, re.I) or \
            re.search(r'\bhref\s*=\s*([^\s>]+)', tag, re.I)
        if rel and href:
            refs.append((rel.group(1).lower(), html.unescape(href.group(1))))
    fuzzy = None
    m = re.search(r'<meta\b[^>]*name\s*=\s*["\']?fuzzy["\']?[^>]*>', text, re.I)
    if m:
        c = re.search(r'content\s*=\s*["\']([^"\']*)', m.group(0), re.I)
        if c:
            fuzzy = c.group(1)
    if refs:
        return ('ref', refs, fuzzy)
    if 'testharness.js' in text:
        return ('th', [], None)
    if '-crash.' in base:
        return ('crash', [], None)
    return ('vis', [], None)


def js_meta(path):
    """the // META: lines of an .any.js / .window.js test, as (key, value)"""
    out = []
    try:
        with open(path, encoding='utf-8', errors='replace') as f:
            for line in f:
                m = re.match(r'\s*//\s*META:\s*(\w+)=(.*)', line)
                if m:
                    out.append((m.group(1), m.group(2).strip()))
                elif line.strip() and not line.lstrip().startswith('//'):
                    break
    except OSError:
        pass
    return out


def js_test_page(js_path):
    """The page a .any.js / .window.js test runs in (X.any.html /
    X.window.html), or None if it doesn't run in a window: as wptserve
    makes it. Variants are not expanded (the first or none runs)."""
    meta = js_meta(js_path)
    if js_path.endswith('.any.js'):
        glob = [v for k, v in meta if k == 'global']
        if glob:
            g = set(x.strip() for x in ','.join(glob).split(','))
            if not (g & {'window', 'default'}):
                return None
        return js_path[:-3] + '.html'
    return js_path[:-3] + '.html'


def js_wrapper(rel_html):
    """the generated page for X.any.html / X.window.html, or None"""
    rel_js = rel_html[:-5] + '.js'
    fs = os.path.join(ROOT, *rel_js.split('/'))
    if not os.path.isfile(fs):
        return None
    meta = js_meta(fs)
    title = next((v for k, v in meta if k == 'title'), rel_js)
    parts = ['<!DOCTYPE html>', '<meta charset="utf-8">',
             '<title>%s</title>' % html.escape(title),
             '<script>self.GLOBAL = {isWindow: function () { return true; }, '
             'isWorker: function () { return false; }, '
             'isShadowRealm: function () { return false; }};</script>',
             '<script src="/resources/testharness.js"></script>',
             '<script src="/resources/testharnessreport.js"></script>']
    for k, v in meta:
        if k == 'script':
            parts.append('<script src="%s"></script>' % html.escape(v))
    parts.append('<div id="log"></div>')
    parts.append('<script src="/%s"></script>' % rel_js)
    return ('\n'.join(parts) + '\n').encode()


def collect(args):
    tests = []
    for a in args:
        p = os.path.join(ROOT, a)
        if os.path.isfile(p):
            files = [p]
        else:
            files = []
            for d, dirs, fs in os.walk(p):
                dirs[:] = sorted(x for x in dirs if x not in SKIPDIRS)
                for f in sorted(fs):
                    if '.sub.' in f or '.https.' in f:
                        continue
                    if re.search(r'\.(html?|xht|xhtml|svg)$', f) and \
                            '.window.' not in f and '.worker.' not in f:
                        files.append(os.path.join(d, f))
                    elif re.search(r'\.(any|window)\.js$', f):
                        # testharness scripts: run in a generated page
                        pg = js_test_page(os.path.join(d, f))
                        if pg:
                            rel = os.path.relpath(pg, ROOT).replace('\\', '/')
                            tests.append((rel, 'th', [], None))
        for f in files:
            c = classify(f)
            if c:
                rel = os.path.relpath(f, ROOT).replace('\\', '/')
                tests.append((rel,) + c)
    return tests


def resolve(test, href):
    if href.startswith('/'):
        return href.lstrip('/')
    d = os.path.dirname(test)
    return os.path.normpath(os.path.join(d, href)).replace('\\', '/')

# ---------------------------------------------------------------- server

# .xht files are served as they are, as application/xhtml+xml (NetSurf
# parses that with expat).  WPT_XHTML_CONVERT=1 serves them as HTML
# instead, converted the way the CSSWG's HTML builds of the CSS 2.1 suite
# were, to tell XML parsing problems from CSS ones.
XHTML_RAW = os.environ.get('WPT_XHTML_CONVERT') != '1'
VOID = {b'area', b'base', b'br', b'col', b'embed', b'hr', b'img', b'input',
        b'link', b'meta', b'param', b'source', b'track', b'wbr'}


def xht2html(data):
    data = re.sub(rb'^\s*<\?xml[^>]*\?>\s*', b'', data)
    data = data.replace(b'<![CDATA[', b'').replace(b']]>', b'')

    def selfclose(m):
        tag = m.group(1)
        if tag.lower() in VOID:
            return m.group(0)
        return b'<' + tag + (m.group(2) or b'') + b'></' + tag + b'>'
    return re.sub(rb'<([a-zA-Z][\w:.-]*)(\s[^<>]*?)?\s*/>', selfclose, data)

state = {'cond': threading.Condition(), 'post': None, 'reply': None,
         'kind': {}}


class H(http.server.SimpleHTTPRequestHandler):
    protocol_version = 'HTTP/1.0'

    def __init__(self, *a, **k):
        super().__init__(*a, directory=ROOT, **k)

    def log_message(self, *a):
        pass

    def send(self, ctype, data, code=200):
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path = self.path.split('?')[0].split('#')[0]
        if path == '/resources/testharnessreport.js':
            return self.send('text/javascript', REPORT_JS.encode())
        rel = path.lstrip('/')
        fs = os.path.join(ROOT, *rel.split('/'))
        m = re.search(r'\.(html?|xht|xhtml)$', rel)
        gen = None
        if m and not os.path.isfile(fs) and \
                re.search(r'\.(any|window)\.html$', rel):
            gen = js_wrapper(rel)
        if m and (gen is not None or os.path.isfile(fs)):
            if gen is not None:
                data = gen
            else:
                with open(fs, 'rb') as f:
                    data = f.read()
            kind = state['kind'].get(rel, 'vis')
            js = (HEAD_JS % kind).encode()
            xml = m.group(1) in ('xht', 'xhtml')
            if xml and not XHTML_RAW:
                data = xht2html(data)
                xml = False
            if xml:
                js = js.replace(b'<script>', b'<script>/*<![CDATA[*/\n', 1). \
                    replace(b'</script>', b'\n/*]]>*/</script>', 1)
            low = data.lower()
            i = low.find(b'</head>')
            if i < 0:
                i = low.find(b'<body')
            if i < 0:
                j = low.find(b'<html')
                i = low.find(b'>', j) + 1 if j >= 0 else -1
            if i < 0:
                j = low.find(b'<!doctype')
                i = low.find(b'>', j) + 1 if j >= 0 else 0
            data = data[:i] + js + data[i:]
            ctype = 'application/xhtml+xml' if xml else 'text/html; charset=utf-8'
            if not re.search(rb'<meta[^>]+charset', low[:2048]) and \
                    ctype.startswith('text/html'):
                ctype = 'text/html'
            return self.send(ctype, data)
        # wptserve's ?pipe=header(Name,Value)|status(N), the parts tests use
        q = self.path.split('?', 1)[1] if '?' in self.path else ''
        pm = re.search(r'(?:^|&)pipe=([^&#]*)', q)
        if pm and os.path.isfile(fs):
            import urllib.parse
            pipe = urllib.parse.unquote(pm.group(1))
            heads, code = [], 200
            for fn, arg in re.findall(r'(\w+)\(([^)]*)\)', pipe):
                if fn == 'header':
                    k, _, v = arg.partition(',')
                    heads.append((k, v))
                elif fn == 'status':
                    code = int(arg)
            with open(fs, 'rb') as f:
                data = f.read()
            self.send_response(code)
            names = [k.lower() for k, v in heads]
            if 'content-type' not in names:
                self.send_header('Content-Type', self.guess_type(fs))
            for k, v in heads:
                self.send_header(k, v)
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        return super().do_GET()

    def end_headers(self):
        # headers files beside a resource (foo.html.headers) are ignored
        super().end_headers()

    def do_POST(self):
        n = int(self.headers.get('Content-Length') or 0)
        body = self.rfile.read(n)
        if self.path.startswith('/__wpt/done'):
            try:
                d = json.loads(body.decode('utf-8', 'replace'))
            except ValueError:
                d = {'path': '?', 'r': {'error': 'bad json'}}
            c = state['cond']
            with c:
                state['post'] = d
                state['reply'] = None
                c.notify_all()
                end = time.time() + 30
                while state['reply'] is None and time.time() < end:
                    c.wait(0.5)
                url = state['reply'] or ''
                state['reply'] = None
            return self.send('text/plain', url.encode())
        self.send('text/plain', b'')


class TS(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True

# ---------------------------------------------------------------- window

u32 = ctypes.windll.user32
g32 = ctypes.windll.gdi32
ENUM = ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)


def cls(h):
    b = ctypes.create_unicode_buffer(64)
    u32.GetClassNameW(h, b, 64)
    return b.value


def find(pid, name, parent=None):
    found = []

    def cb(h, _):
        if parent is None:
            q = W.DWORD()
            u32.GetWindowThreadProcessId(h, ctypes.byref(q))
            if q.value != pid:
                return True
        if cls(h) == name:
            found.append(h)
        return True
    if parent is None:
        u32.EnumWindows(ENUM(cb), 0)
    else:
        u32.EnumChildWindows(parent, ENUM(cb), 0)
    return found[0] if found else None


class BIH(ctypes.Structure):
    _fields_ = [('a', W.DWORD), ('w', W.LONG), ('h', W.LONG),
                ('p', W.WORD), ('b', W.WORD), ('c', W.DWORD),
                ('s', W.DWORD), ('x', W.LONG), ('y', W.LONG),
                ('u', W.DWORD), ('i', W.DWORD)]


class NS:
    def __init__(self, exe):
        self.exe = exe
        self.p = None
        self.draw = None

    def start(self, url):
        self.stop()
        log = os.environ.get('WPT_LOG')	# netsurf -V log, for debugging
        # greyscale text: ClearType fringes spill past glyph edges (Ahem
        # squares), which no reference has; older builds ignore the option
        self.p = subprocess.Popen([self.exe, '--text_smoothing=1'] +
                                  (['-V', log] if log else []) +
                                  [url], cwd=os.path.dirname(self.exe))
        main = draw = None
        for _ in range(100):
            time.sleep(0.1)
            main = find(self.p.pid, 'nswsmainwindow')
            if main:
                draw = find(self.p.pid, 'nswsdrawablewindow', main)
                if draw:
                    break
        if not draw:
            return False
        self.main, self.draw = main, draw
        # size the drawable to VW x VH
        for _ in range(3):
            r = W.RECT()
            u32.GetClientRect(draw, ctypes.byref(r))
            m = W.RECT()
            u32.GetWindowRect(main, ctypes.byref(m))
            dw, dh = VW - r.right, VH - r.bottom
            if not dw and not dh:
                break
            u32.MoveWindow(main, 0, 0, m.right - m.left + dw,
                           m.bottom - m.top + dh, True)
            time.sleep(0.2)
        return True

    def alive(self):
        return self.p is not None and self.p.poll() is None

    def stop(self):
        if self.p is not None:
            try:
                self.p.kill()
                self.p.wait(5)
            except Exception:
                pass
        self.p = None

    def shot(self):
        if not self.alive():
            return None
        draw = self.draw
        r = W.RECT()
        u32.GetClientRect(draw, ctypes.byref(r))
        w, h = min(r.right, VW), min(r.bottom, VH)
        if w <= 0 or h <= 0:
            return None
        sdc = u32.GetDC(0)
        dc = g32.CreateCompatibleDC(sdc)
        bm = g32.CreateCompatibleBitmap(sdc, w, h)
        old = g32.SelectObject(dc, bm)
        u32.PrintWindow(draw, dc, 0)
        bi = BIH(40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
        buf = ctypes.create_string_buffer(w * h * 4)
        g32.GetDIBits(dc, bm, 0, h, buf, ctypes.byref(bi), 0)
        g32.SelectObject(dc, old)
        g32.DeleteObject(bm)
        g32.DeleteDC(dc)
        u32.ReleaseDC(0, sdc)
        return (w, h, buf.raw)


def png(path, shot):
    w, h, px = shot
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        row = px[y * w * 4:(y + 1) * w * 4]
        rgb = bytearray(w * 3)
        rgb[0::3] = row[2::4]
        rgb[1::3] = row[1::4]
        rgb[2::3] = row[0::4]
        raw += rgb

    def chunk(t, d):
        return (struct.pack('>I', len(d)) + t + d +
                struct.pack('>I', zlib.crc32(t + d) & 0xffffffff))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' +
                chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(bytes(raw), 6)) +
                chunk(b'IEND', b''))


def compare(a, b):
    """(pixels differing, max channel difference)"""
    if a[0] != b[0] or a[1] != b[1]:
        return (a[0] * a[1], 255)
    pa, pb = a[2], b[2]
    if pa == pb:
        return (0, 0)
    n = 0
    mx = 0
    w = a[0]
    # compare rows first, pixels only in rows that differ
    for y in range(a[1]):
        ra = pa[y * w * 4:(y + 1) * w * 4]
        rb = pb[y * w * 4:(y + 1) * w * 4]
        if ra == rb:
            continue
        for x in range(0, w * 4, 4):
            if ra[x:x + 3] != rb[x:x + 3]:
                n += 1
                d = max(abs(ra[x] - rb[x]), abs(ra[x + 1] - rb[x + 1]),
                        abs(ra[x + 2] - rb[x + 2]))
                if d > mx:
                    mx = d
    return (n, mx)


def fuzzy_ok(fz, n, mx):
    if not fz:
        return n == 0
    lim = {}
    for part in fz.split(';'):
        if '=' in part:
            k, v = part.split('=', 1)
        else:
            k, v = ('maxDifference' if 'maxDifference' not in lim
                    else 'totalPixels'), part
        lo, _, hi = v.strip().partition('-')
        lim[k.strip()] = (int(lo or 0), int(hi or lo or 0))
    md = lim.get('maxDifference', (0, 0))
    tp = lim.get('totalPixels', (0, 0))
    if n == 0:
        return True
    return md[0] <= mx <= md[1] and tp[0] <= n <= tp[1]


def has_red(shot):
    w, h, px = shot
    pat = b'\x00\x00\xff'
    i = px.find(pat)
    while i >= 0:
        if i % 4 == 0:
            return True
        i = px.find(pat, i + 1)
    return False

# ---------------------------------------------------------------- driver


def run(exe, out, dirs, shots=None, only=None):
    tests = collect(dirs)
    if only:
        tests = [t for t in tests if re.search(only, t[0])]
    print('%d tests' % len(tests), flush=True)
    for t in tests:
        state['kind'][t[0]] = t[1]
    # a page list: each reftest's page then its references
    pages = []
    for t in tests:
        pages.append((t[0], t))
        if t[1] == 'ref':
            for rel, href in t[2][:1]:
                r = resolve(t[0], href)
                pages.append((r, None))
    srv = TS(('127.0.0.1', PORT), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    fonts = [os.path.join(ROOT, 'fonts', 'Ahem.ttf')]
    for f in fonts:
        ctypes.windll.gdi32.AddFontResourceW(f)
    ns = NS(os.path.abspath(exe))
    refshots = {}
    results = []
    cur = {}
    t0 = time.time()
    c = state['cond']
    fo = open(out, 'w', encoding='utf-8')
    if shots:
        os.makedirs(shots, exist_ok=True)

    def write(path, kind, res, detail):
        results.append((path, kind, res, detail))
        fo.write('%s\t%s\t%s\t%s\n' % (path, kind, res, detail))
        fo.flush()

    i = 0
    need_start = True
    try:
        while i < len(pages):
            url, t = pages[i]
            if t is None and url in refshots:
                i += 1
                continue
            if need_start:
                with c:
                    state['post'] = None
                if not ns.start(BASE + '/' + url):
                    ns.stop()
                    if t:
                        write(t[0], t[1], 'ERROR', 'no window')
                    i += 1
                    continue
                need_start = False
            with c:
                end = time.time() + TIMEOUT
                while state['post'] is None and time.time() < end and ns.alive():
                    c.wait(0.2)
                d = state['post']
                state['post'] = None
            crashed = not ns.alive()
            r = d.get('r') if d else None
            sh = None
            if t is None or (t and t[1] in ('ref', 'vis')) or os.environ.get('WPT_ALLSHOTS'):
                if not crashed:
                    time.sleep(0.1)
                    sh = ns.shot()
            if t is None:
                refshots[url] = sh
            else:
                cur[t[0]] = (t, sh, d is None, crashed, r, d)
            # find the next page
            j = i + 1
            while j < len(pages) and pages[j][1] is None and pages[j][0] in refshots:
                j += 1
            nxt = pages[j][0] if j < len(pages) else None
            if d is None or crashed:
                ns.stop()
                need_start = True
            else:
                with c:
                    state['reply'] = (BASE + '/' + nxt) if nxt else 'about:blank'
                    c.notify_all()
            # finish tests whose pages are all done
            for k in list(cur):
                tt, tsh, to, cr, rr, dd = cur[k]
                kind = tt[1]
                if kind == 'ref':
                    rurl = resolve(tt[0], tt[2][0][1])
                    if rurl not in refshots and not (cr or to and tsh is None):
                        continue
                    rsh = refshots.get(rurl)
                    if cr:
                        write(k, kind, 'ERROR', 'crash')
                    elif tsh is None or rsh is None:
                        write(k, kind, 'TIMEOUT' if to else 'ERROR', 'no shot')
                    else:
                        n, mx = compare(tsh, rsh)
                        mism = tt[2][0][0] == 'mismatch'
                        ok = (n != 0) if mism else fuzzy_ok(tt[3], n, mx)
                        write(k, kind, 'PASS' if ok else 'FAIL',
                              '%s %d px max %d%s' % ('mismatch' if mism else 'match',
                                                     n, mx, ' timeout' if to else ''))
                        if not ok and shots:
                            b = os.path.join(shots, k.replace('/', '__'))
                            png(b + '.png', tsh)
                            png(b + '.ref.png', rsh)
                elif kind == 'th':
                    if tsh is not None and shots and os.environ.get('WPT_ALLSHOTS'):
                        png(os.path.join(shots, k.replace('/', '__') + '.png'), tsh)
                    if cr:
                        write(k, kind, 'ERROR', 'crash')
                    elif to or rr is None:
                        write(k, kind, 'TIMEOUT', 'no report')
                    elif rr.get('timeout'):
                        write(k, kind, 'TIMEOUT', 'harness did not finish' + errtxt(dd))
                    else:
                        ts = rr.get('tests') or []
                        p = sum(1 for x in ts if x[1] == 0)
                        fails = [x[0] for x in ts if x[1] != 0][:6]
                        msg1 = [x[2] for x in ts if x[1] != 0][:1]
                        if os.environ.get('WPT_VERBOSE'):
                            for x in ts:
                                if x[1] != 0:
                                    print('  %s: %s' % (x[0], ' '.join(x[2].split())[-150:]))
                        if msg1 and fails:
                            fails[0] += ' {' + ' '.join(msg1[0].split())[-200:] + '}'
                        st = rr.get('status')
                        res = 'PASS' if ts and p == len(ts) and st == 0 else 'FAIL'
                        det = '%d/%d' % (p, len(ts))
                        if st:
                            det += ' harness %s %s' % (st, rr.get('message', '')[:120])
                        if fails:
                            det += ' | ' + ' | '.join(f.replace('\t', ' ')[:300] for f in fails)
                        if res != 'PASS':
                            det += errtxt(dd)
                        write(k, kind, res, det)
                elif kind == 'crash':
                    write(k, kind, 'ERROR' if cr else ('TIMEOUT' if to else 'PASS'),
                          'crash' if cr else '')
                else:
                    if cr:
                        write(k, kind, 'ERROR', 'crash')
                    elif tsh is None:
                        write(k, kind, 'TIMEOUT', 'no shot')
                    else:
                        red = has_red(tsh)
                        write(k, kind, 'FAIL' if red else 'PASS',
                              'red' if red else 'no red')
                        if shots and (red or os.environ.get('WPT_ALLSHOTS')):
                            png(os.path.join(shots, k.replace('/', '__') + '.png'), tsh)
                del cur[k]
            i = j
            if len(results) % 50 == 0 and results:
                el = time.time() - t0
                print('%d/%d tests, %.0f s' % (len(results), len(tests), el), flush=True)
    finally:
        ns.stop()
        fo.close()
        for f in fonts:
            ctypes.windll.gdi32.RemoveFontResourceW(f)
        srv.shutdown()
    summary(results)


def errtxt(d):
    """the page's script errors, for a failing testharness result"""
    e = (d or {}).get('err') or []
    return (' || js: ' + ' | '.join(str(x).replace('\t', ' ') for x in e)) if e else ''


def summary(results, depth=None):
    by = {}
    for path, kind, res, det in results:
        key = '/'.join(path.split('/')[:depth or 3])
        k = (key, kind)
        a = by.setdefault(k, [0, 0])
        a[1] += 1
        if res == 'PASS':
            a[0] += 1
    tot = [0, 0]
    for k in sorted(by):
        a = by[k]
        tot[0] += a[0]
        tot[1] += a[1]
        print('%-55s %-5s %5d/%-5d %5.1f%%' % (k[0], k[1], a[0], a[1], 100.0 * a[0] / a[1]))
    if tot[1]:
        print('%-55s %-5s %5d/%-5d %5.1f%%' % ('total', '', tot[0], tot[1], 100.0 * tot[0] / tot[1]))


def load(fn):
    rows = []
    with open(fn, encoding='utf-8') as f:
        for line in f:
            p = line.rstrip('\n').split('\t')
            if len(p) >= 3:
                rows.append((p[0], p[1], p[2], p[3] if len(p) > 3 else ''))
    return rows


def main():
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    if a[0] == 'diff':
        old = {r[0]: r for r in load(a[1])}
        new = {r[0]: r for r in load(a[2])}
        for k in sorted(set(old) | set(new)):
            o = old.get(k, (k, '', '-', ''))[2]
            n = new.get(k, (k, '', '-', ''))[2]
            if o != n:
                print('%-8s -> %-8s %s' % (o, n, k))
        return
    if a[0] == 'sum':
        summary(load(a[1]), int(a[2]) if len(a) > 2 else None)
        return
    if a[0] == 'run':
        shots = only = None
        rest = []
        k = 1
        while k < len(a):
            if a[k] == '--shots':
                shots = a[k + 1]
                k += 2
            elif a[k] == '--only':
                only = a[k + 1]
                k += 2
            else:
                rest.append(a[k])
                k += 1
        run(rest[0], rest[1], rest[2:], shots, only)
        return
    raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
