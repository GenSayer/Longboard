#!/usr/bin/env python3
"""Loads a page in netsurf.exe and prints its text once it has run.  Native
Python.

    pagetext.py EXE DIR PAGE [SECONDS] [WAIT_MS] [NETSURF OPTIONS...]

Serves DIR on http://127.0.0.1:8774/, opens /PAGE with a hook added before
</body> that, WAIT_MS (default 1500) after load, sends back
document.body.innerText (or textContent), and prints it.  For the test
pages in port/test, which write their results into the page.  Anything
after WAIT_MS goes to netsurf.exe before the URL (--option=value).
Single byte ranges are served (206), as the media preloads ask for them;
with PAGETEXT_RANGES=1 in the environment the files fetched are listed.
"""
import http.server, os, socketserver, subprocess, sys, threading, time

exe, root, page = os.path.abspath(sys.argv[1]), sys.argv[2], sys.argv[3]
secs = int(sys.argv[4]) if len(sys.argv) > 4 else 60
wait = int(sys.argv[5]) if len(sys.argv) > 5 else 1500
PORT = int(os.environ.get('PAGETEXT_PORT') or 8774)
got = []
ranges = []    # Range requests served (and whole media files), for --ranges
HOOK = ('''<script>
addEventListener('load', function () { setTimeout(function () {
	var b = document.body, t = b ? (b.innerText || b.textContent) : '';
	var x = new XMLHttpRequest();
	x.open('POST', '/__text', true);
	x.send(String(t));
}, %d); });
</script>''' % wait).encode()


class H(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *a, **k):
        super().__init__(*a, directory=root, **k)

    def log_message(self, *a):
        pass

    def do_GET(self):
        p = self.path.split('?')[0].lstrip('/')
        if p == page.split('#')[0].split('?')[0]:   # PAGE may have ?query
            data = open(os.path.join(root, p), 'rb').read()
            i = data.lower().rfind(b'</body>')
            data = data[:i] + HOOK + data[i:] if i >= 0 else data + HOOK
            self.send_response(200)
            self.send_header('Content-Type', 'text/html')
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        rng = self.headers.get('Range', '')
        fp = os.path.join(root, p)
        if rng.startswith('bytes=') and os.path.isfile(fp):
            # one byte range (A-B, A- or -N), for the media preloads
            data = open(fp, 'rb').read()
            a, _, b = rng[6:].partition('-')
            n = len(data)
            if a == '':
                a, b = max(0, n - int(b or '0')), n - 1
            else:
                a, b = int(a), min(int(b) if b else n - 1, n - 1)
            ranges.append((p, a, b))
            part = data[a:b + 1]
            self.send_response(206)
            self.send_header('Content-Range', 'bytes %d-%d/%d' % (a, b, n))
            self.send_header('Content-Length', str(len(part)))
            self.end_headers()
            self.wfile.write(part)
            return
        if os.path.isfile(fp):
            ranges.append((p, 'whole'))
        return super().do_GET()

    def do_POST(self):
        n = int(self.headers.get('Content-Length', '0'))
        got.append(self.rfile.read(n).decode('utf-8', 'replace'))
        self.send_response(200)
        self.send_header('Content-Length', '2')
        self.end_headers()
        self.wfile.write(b'ok')


socketserver.TCPServer.allow_reuse_address = True
srv = socketserver.ThreadingTCPServer(('127.0.0.1', PORT), H)
threading.Thread(target=srv.serve_forever, daemon=True).start()
p = subprocess.Popen([exe] + sys.argv[6:] +
                     ['http://127.0.0.1:%d/%s' % (PORT, page)],
                     cwd=os.path.dirname(exe))
t = time.time()
while not got and time.time() - t < secs:
    time.sleep(0.5)
p.kill()
srv.shutdown()
sys.stdout.reconfigure(encoding='utf-8')
print(got[0] if got else 'no text after %ds' % secs)
if os.environ.get('PAGETEXT_RANGES'):
    for r in ranges:
        print('served', *r)
