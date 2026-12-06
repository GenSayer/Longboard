#!/usr/bin/env python3
"""Scores html5test.co in netsurf.exe.  Run with a native Python.

    h5co.py EXE COPYDIR [SECONDS] [OUT.txt]
    h5co.py EXE live [SECONDS] [OUT.txt]
    h5co.py serve COPYDIR|live [PORT]

"serve" only serves (port 8781 unless given), on every network interface,
for netsurf.exe on another machine (the RISC NT boxes have no modern
Python): open the printed address there; the score shows on the page.

Serves the local copy (sitecopy.py's html5test.co folder), or with "live" passes
every request through to https://html5test.co, on http://127.0.0.1:8781/.
A hook added to the page logs each score Calculate works out, with the raw
results string; EXE runs with -V and the last score is printed.  OUT.txt, if
given, gets the results string, one key=value per line, for diffing two runs.
"""
import http.server, os, re, socketserver, subprocess, sys, threading, time
import urllib.request

exe, root = sys.argv[1], sys.argv[2]
SERVE = exe == 'serve'
if SERVE:
    secs, outf = 0, None
    PORT = int(sys.argv[3]) if len(sys.argv) > 3 else 8781
else:
    secs = int(sys.argv[3]) if len(sys.argv) > 3 else 90
    outf = sys.argv[4] if len(sys.argv) > 4 else None
    PORT = 8781
LIVE = 'https://html5test.co'
DATA_TAG = b"<script src='/scripts/9/data.js' type='text/javascript'></script>"
HOOK = b'''<script>
(function () {
	var orig = Calculate.prototype.initialize;
	function out(s) { console.error(s); }
	Calculate.prototype.initialize = function (t, d) {
		var r, i;
		orig.call(this, t, d);
		out('H5CO score ' + this.score + ' ' + this.maximum);
		out('H5CO points ' + this.points);
		r = String(t.results);
		for (i = 0; i < r.length; i += 1500)
			out('H5CO res ' + r.substring(i, i + 1500));
		out('H5CO end');
		/* the log is buffered: push the lines out of it */
		for (i = 0; i < 8; i++) out('H5CO pad ' + r.substring(0, 1500));
	};
})();
</script>
'''
cache = {}


def fetch(path):
    if path not in cache:
        req = urllib.request.Request(LIVE + path,
                                     headers={'User-Agent': 'Mozilla/5.0'})
        with urllib.request.urlopen(req, timeout=30) as r:
            cache[path] = (r.status, r.headers.get('Content-Type',
                           'application/octet-stream'), r.read())
    return cache[path]


class H(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k):
        super().__init__(*a, directory=None if root == 'live' else root, **k)

    def log_message(self, *a):
        pass

    def send(self, code, ctype, data):
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        p = self.path.split('?')[0]
        index = p in ('/', '/index.html')
        if root == 'live':
            try:
                code, ctype, data = fetch('/' if index else self.path)
            except Exception as e:
                code, ctype, data = getattr(e, 'code', 502), 'text/plain', b''
        elif index:
            code, ctype = 200, 'text/html'
            data = open(os.path.join(root, 'index.html'), 'rb').read()
        else:
            return super().do_GET()
        if index:
            data = data.replace(DATA_TAG, DATA_TAG + HOOK, 1)
        self.send(code, ctype, data)


socketserver.TCPServer.allow_reuse_address = True
srv = socketserver.ThreadingTCPServer(('0.0.0.0' if SERVE else '127.0.0.1', PORT), H)
threading.Thread(target=srv.serve_forever, daemon=True).start()
if SERVE:
    import socket
    try:
        addrs = [a for a in socket.gethostbyname_ex(socket.gethostname())[2]
                 if not a.startswith('127.')]
    except OSError:
        addrs = []
    for a in addrs or ["<this PC's address>"]:
        print('html5test.co: http://%s:%d/' % (a, PORT))
    print('Ctrl+C stops it.', flush=True)
    try:
        threading.Event().wait()
    except KeyboardInterrupt:
        srv.shutdown()
    sys.exit(0)
log = os.path.join(os.path.dirname(exe), 'h5co.log')
if os.path.exists(log):
    os.remove(log)
p = subprocess.Popen([exe, '-V', log, 'http://127.0.0.1:8781/'],
                     cwd=os.path.dirname(exe))
time.sleep(secs)
p.kill()
srv.shutdown()
txt = open(log, encoding='latin-1').read() if os.path.exists(log) else ''
sc = re.findall(r'H5CO score (\d+) (\d+)', txt)
print('scores seen:', sc[-5:] if sc else 'none')
pts = re.findall(r'H5CO points (.*)', txt)
if pts:
    print(pts[-1].strip())
blocks = txt.split('H5CO score ')
res = ''.join(re.findall(r'H5CO res (.*)', blocks[-1])) if len(blocks) > 1 else ''
if outf and res:
    with open(outf, 'w') as f:
        f.write('\n'.join(sorted(x for x in res.strip().split(',') if x)) + '\n')
