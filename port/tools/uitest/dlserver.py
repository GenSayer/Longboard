"""Local server for download tests: /big.bin is 3 MB at about 400 KB/s, /nolen.bin
has no Content-Length, /Quick%20File.txt is small."""
import http.server
import socketserver
import time


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.0'

    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path.startswith('/big.bin') or self.path.startswith('/nolen.bin'):
            nolen = 'nolen' in self.path
            self.send_response(200)
            self.send_header('Content-Type', 'application/octet-stream')
            if not nolen:
                self.send_header('Content-Length', str(3000000))
            self.end_headers()
            block = bytes(range(256)) * 156  # 39936
            sent = 0
            try:
                while sent < 3000000:
                    n = min(len(block), 3000000 - sent)
                    self.wfile.write(block[:n])
                    sent += n
                    time.sleep(0.1)
            except OSError:
                pass
        elif self.path.startswith('/page'):
            body = b'<html><head><title>Test page</title></head><body>hello</body></html>'
            self.send_response(200)
            self.send_header('Content-Type', 'text/html')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        elif self.path.startswith('/Quick'):
            body = b'small file\n' * 100
            self.send_response(200)
            self.send_header('Content-Type', 'application/octet-stream')
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Content-Disposition', 'attachment; filename="report.txt"')
            self.end_headers()
            self.wfile.write(body)
        else:
            self.send_error(404)


class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def handle_error(self, request, client_address):
        pass


import threading
import os
threading.Timer(100, lambda: os._exit(0)).start()
S(('127.0.0.1', 8177), H).serve_forever()
