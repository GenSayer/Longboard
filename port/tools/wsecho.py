#!/usr/bin/env python3
"""WebSocket test server for port/test/websocket_test.html (stdlib only).

    wsecho.py [--lan] [PORT] [TLSPORT CERT.pem KEY.pem]

--lan listens on every network interface instead of 127.0.0.1 only, for a
browser on another machine (the RISC NT boxes and VMs have no modern
Python; this runs on a PC they can reach). A QEMU guest with user-mode
networking reaches the host's 127.0.0.1 as 10.0.2.2 without it.

Serves port/test over HTTP (and HTTPS on TLSPORT), with single byte
ranges (Range: bytes=A-B, A- or -N; for audio_preload.html and
video_preload.html), plus the image folders in OUTSIDE that some pages
load from outside port/test (/thirdparty/libavif/tests/data/ ...), and answers
WebSocket handshakes on any path:

    /reject      403, no upgrade
    /badaccept   101 with a wrong Sec-WebSocket-Accept
    anything else  an echo server. It picks the first offered subprotocol
                 it knows ("chat", "superchat"), echoes text and binary
                 messages, and answers some text commands:
                   close-me   closes with 4000 "bye"
                   frag       sends "hello" in three fragments, a ping
                              between them
                   big        sends 100000 bytes of binary
                   headers?   sends the handshake's Origin, Cookie and
                              User-Agent as JSON
                   ping-me    pings, then says "pong ok" once answered
                 It also says "unmasked!" if a client frame was unmasked.
"""
import base64, hashlib, json, os, socket, socketserver, ssl, struct, sys, threading

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'test')
GUID = b'258EAFA5-E914-47DA-95CA-C5AB0DC85B11'
KNOWN = ['chat', 'superchat']
# Content-Type by extension for the port/test files served over HTTP
TYPES = {
    '.html': 'text/html; charset=utf-8', '.htm': 'text/html; charset=utf-8',
    '.js': 'application/javascript', '.mjs': 'application/javascript',
    '.css': 'text/css', '.json': 'application/json',
    '.txt': 'text/plain; charset=utf-8', '.svg': 'image/svg+xml',
    '.png': 'image/png', '.jpg': 'image/jpeg', '.jpeg': 'image/jpeg',
    '.gif': 'image/gif', '.bmp': 'image/bmp', '.ico': 'image/x-icon',
    '.webp': 'image/webp', '.jxl': 'image/jxl', '.avif': 'image/avif',
    '.wasm': 'application/wasm', '.woff': 'font/woff', '.woff2': 'font/woff2',
    '.ttf': 'font/ttf', '.otf': 'font/otf',
    '.ppm': 'image/x-portable-pixmap',
    '.mp3': 'audio/mpeg', '.ogg': 'audio/ogg', '.opus': 'audio/ogg',
    '.flac': 'audio/flac', '.wav': 'audio/wav', '.m4a': 'audio/mp4',
    '.aac': 'audio/aac', '.oga': 'audio/ogg',
    '.webm': 'video/webm', '.mkv': 'video/x-matroska', '.mp4': 'video/mp4',
    '.ogv': 'video/ogg', '.mpg': 'video/mpeg', '.mpeg': 'video/mpeg',
    '.m2v': 'video/mpeg',
}

# Folders outside port/test that test pages load images from (avif_test.html
# and codec_dll_test.html use ../../thirdparty/...; the browser asks for
# /thirdparty/...), served read-only from the repository root.
REPO = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
OUTSIDE = ('thirdparty/libavif/tests/data/',
           'thirdparty/libpng/contrib/testpngs/')


def log(*a):
    print(*a, flush=True)


class H(socketserver.StreamRequestHandler):
    def head(self):
        line = self.rfile.readline().decode('latin-1').strip()
        hdr = {}
        while True:
            l = self.rfile.readline().decode('latin-1')
            if l in ('\r\n', '\n', ''):
                break
            k, _, v = l.partition(':')
            hdr[k.strip().lower()] = v.strip()
        return line, hdr

    def handle(self):
        try:
            line, hdr = self.head()
        except Exception:
            return
        if not line:
            return
        method, path, _ = (line.split(' ') + ['', ''])[:3]
        if hdr.get('upgrade', '').lower() == 'websocket':
            self.ws(path, hdr)
        else:
            self.http(path, hdr)

    def http(self, path, hdr=None):
        p = path.split('?')[0].lstrip('/') or 'websocket_test.html'
        base = ROOT
        for o in OUTSIDE:
            if p.startswith(o):
                base = os.path.join(REPO, o)
                p = p[len(o):]
        f = os.path.normpath(os.path.join(base, p))
        if not f.startswith(os.path.normpath(base)) or not os.path.isfile(f):
            self.wfile.write(b'HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n')
            return
        body = open(f, 'rb').read()
        ct = TYPES.get(os.path.splitext(f)[1].lower(), 'application/octet-stream')
        # extra headers for a page from PAGE.headers (one per line)
        extra = ''
        if os.path.isfile(f + '.headers'):
            for line in open(f + '.headers', encoding='utf-8'):
                if line.strip() and not line.startswith('#'):
                    extra += line.strip() + '\r\n'
        # one byte range (bytes=A-B, A- or -N), for the media metadata
        # preload; anything else gets the whole file
        status, rng = '200 OK', (hdr or {}).get('range', '')
        if rng.startswith('bytes=') and ',' not in rng and len(body):
            a, _, b = rng[6:].strip().partition('-')
            try:
                if a == '':
                    a, b = max(0, len(body) - int(b)), len(body) - 1
                else:
                    a, b = int(a), min(int(b) if b else len(body) - 1, len(body) - 1)
                if a <= b:
                    extra += 'Content-Range: bytes %d-%d/%d\r\n' % (a, b, len(body))
                    body, status = body[a:b + 1], '206 Partial Content'
                    log('range', p, a, b)
            except ValueError:
                pass
        self.wfile.write(('HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %d\r\n'
                          'Accept-Ranges: bytes\r\n'
                          'Set-Cookie: wstest=yes; Path=/\r\n%sConnection: close\r\n\r\n'
                          % (status, ct, len(body), extra)).encode() + body)

    # -- WebSocket --
    def send_frame(self, op, data, fin=True):
        n = len(data)
        h = bytes([(0x80 if fin else 0) | op])
        if n < 126:
            h += bytes([n])
        elif n < 65536:
            h += bytes([126]) + struct.pack('>H', n)
        else:
            h += bytes([127]) + struct.pack('>Q', n)
        self.wfile.write(h + data)
        self.wfile.flush()

    def read_frame(self):
        b = self.rfile.read(2)
        if len(b) < 2:
            return None
        fin, op = b[0] & 0x80, b[0] & 0x0f
        masked, n = b[1] & 0x80, b[1] & 0x7f
        if n == 126:
            n = struct.unpack('>H', self.rfile.read(2))[0]
        elif n == 127:
            n = struct.unpack('>Q', self.rfile.read(8))[0]
        mask = self.rfile.read(4) if masked else b'\0\0\0\0'
        d = bytearray(self.rfile.read(n))
        for i in range(n):
            d[i] ^= mask[i & 3]
        return fin, op, bytes(d), bool(masked)

    def ws(self, path, hdr):
        log('WS handshake', path, 'origin=%r proto=%r cookie=%r' %
            (hdr.get('origin'), hdr.get('sec-websocket-protocol'), hdr.get('cookie')))
        if path.startswith('/reject'):
            self.wfile.write(b'HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n')
            return
        key = hdr.get('sec-websocket-key', '').encode()
        acc = base64.b64encode(hashlib.sha1(key + GUID).digest()).decode()
        if path.startswith('/badaccept'):
            acc = 'AAAA' + acc[4:]
        offered = [p.strip() for p in hdr.get('sec-websocket-protocol', '').split(',') if p.strip()]
        proto = next((p for p in offered if p in KNOWN), None)
        r = ('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
             'Sec-WebSocket-Accept: %s\r\n' % acc)
        if proto:
            r += 'Sec-WebSocket-Protocol: %s\r\n' % proto
        self.wfile.write((r + '\r\n').encode())
        self.wfile.flush()
        msg, mop, pinged = b'', 0, False
        while True:
            fr = self.read_frame()
            if fr is None:
                log('WS tcp closed')
                return
            fin, op, data, masked = fr
            if not masked:
                self.send_frame(1, b'unmasked!')
            if op == 8:
                code = struct.unpack('>H', data[:2])[0] if len(data) >= 2 else None
                log('WS client close', code, data[2:])
                self.send_frame(8, data[:2])
                return
            if op == 9:
                self.send_frame(10, data)
                continue
            if op == 10:
                if pinged:
                    self.send_frame(1, b'pong ok')
                    pinged = False
                continue
            if op in (1, 2):
                msg, mop = data, op
            else:
                msg += data
            if not fin:
                continue
            if mop == 1 and msg == b'close-me':
                self.send_frame(8, struct.pack('>H', 4000) + b'bye')
                fr = self.read_frame()
                log('WS answer to our close', fr and fr[1], fr and fr[2])
                return
            if mop == 1 and msg == b'frag':
                self.send_frame(1, b'hel', fin=False)
                self.send_frame(9, b'p')
                self.send_frame(0, b'l', fin=False)
                self.send_frame(0, b'o', fin=True)
                continue
            if mop == 1 and msg == b'big':
                self.send_frame(2, bytes(i & 255 for i in range(100000)))
                continue
            if mop == 1 and msg == b'headers?':
                self.send_frame(1, json.dumps({'origin': hdr.get('origin'), 'cookie': hdr.get('cookie'),
                                               'ua': hdr.get('user-agent')}).encode())
                continue
            if mop == 1 and msg == b'ping-me':
                pinged = True
                self.send_frame(9, b'are you there')
                continue
            self.send_frame(mop, msg)


class S(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True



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


def main():
    args = sys.argv[1:]
    host = '127.0.0.1'
    if '--lan' in args:
        args.remove('--lan')
        host = '0.0.0.0'
    port = int(args[0]) if len(args) > 0 else 8766
    srv = S((host, port), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    log('ws on', port)
    if host == '0.0.0.0':
        for a in lan_addresses():
            log('  open http://%s:%d/websocket_test.html (or any port/test page)' % (a, port))
    if len(args) > 3:
        tport, cert, key = int(args[1]), args[2], args[3]
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(cert, key)
        tsrv = S((host, tport), H)
        tsrv.socket = ctx.wrap_socket(tsrv.socket, server_side=True)
        threading.Thread(target=tsrv.serve_forever, daemon=True).start()
        log('wss on', tport)
    threading.Event().wait()


if __name__ == '__main__':
    main()
