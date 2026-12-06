#!/usr/bin/env python3
"""Local copies of the browser test sites, for regression testing.

    sitecopy.py fetch DIR        copy css3test.com, browserscore.dev and
                                 html5test.co into DIR/<host>/
    sitecopy.py serve DIR [PORT] serve DIR/<host>/ as http://127.0.0.1:PORT/
                                 (PORT, PORT+1, PORT+2 in the order above;
                                 default 8771)
    sitecopy.py fetch DIR URL... copy other pages instead (the JPEG XL test
    sitecopy.py serve DIR PORT URL...  pages, say); each is served on the
                                 next port, at its own path

serve --lan (anywhere after "serve") listens on every network interface
instead of 127.0.0.1 only, for a browser on another machine (the RISC NT
boxes and VMs have no modern Python), and prints this PC's addresses to
open.  A QEMU guest with user-mode networking reaches the host's 127.0.0.1
as 10.0.2.2 without it.  Windows Firewall may ask to allow python.exe.

Each copy keeps the site's own paths, so it must be served from its root
(the sites use "/..." URLs).  A copy holds the page, its stylesheets,
scripts and ES modules (imports followed), images and fonts on the site,
and files a module loads relative to import.meta.url.  Other hosts are left
out (ads, analytics), except html5test.co's browser detection script,
which is saved and pointed at locally, and its results API, which isn't
used until a result is saved.

css3test.com and browserscore.dev are by Lea Verou and contributors (MIT),
html5test.co is a fork of Niels Leenheer's html5test (MIT).  Run fetch
again to refresh a copy; files are overwritten.
"""
import os
import re
import sys
import urllib.parse
import urllib.request
import http.server
import threading

SITES = ['https://css3test.com/', 'https://browserscore.dev/',
         'https://html5test.co/']

UA = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) sitecopy'

RE_HTML = re.compile(r'''(?:src|href)\s*=\s*["']([^"'#]+)["']''', re.I)
RE_SRCSET = re.compile(r'''srcset\s*=\s*["']([^"']+)["']''', re.I)
RE_CSS = re.compile(r'''url\(\s*["']?([^"')]+)["']?\s*\)|@import\s+["']([^"']+)["']''')
RE_JS = re.compile(
    r'''(?:^|[;\n}])\s*(?:import|export)\b[^'";]*?\bfrom\s*['"]([^'"]+)['"]'''
    r'''|(?:^|[;\n}])\s*import\s*['"]([^'"]+)['"]'''
    r'''|\bimport\s*\(\s*['"]([^'"]+)['"]\s*\)'''
    r'''|new\s+URL\(\s*['"]([^'"]+)['"]\s*,\s*import\.meta\.url'''
    r'''|['"](/[A-Za-z0-9_./-]+\.(?:js|css|png|gif|svg|woff2?|json|html|jxl|avif|webp|jpe?g))['"]''',
    re.M)


def get(url):
    req = urllib.request.Request(url, headers={'User-Agent': UA})
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read(), r.headers.get('Content-Type', '')


def local_path(root, url):
    p = urllib.parse.urlsplit(url).path
    if p.endswith('/') or p == '':
        p += 'index.html'
    p = urllib.parse.unquote(p).lstrip('/')
    return os.path.join(root, *p.split('/'))


def fetch_site(start, outdir):
    host = urllib.parse.urlsplit(start).netloc
    root = os.path.join(outdir, host)
    seen = set()
    todo = [start]
    extra = []
    count = size = 0
    while todo:
        url = urllib.parse.urldefrag(todo.pop())[0]
        if url in seen:
            continue
        seen.add(url)
        u = urllib.parse.urlsplit(url)
        if u.netloc != host:
            if u.netloc == 'api.whichbrowser.net':
                extra.append(url)
            continue
        try:
            data, ctype = get(url)
        except Exception as e:
            print('  skip %s (%s)' % (url, e))
            continue
        path = local_path(root, url)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        count += 1
        size += len(data)
        text = None
        if any(t in ctype for t in ('html', 'css', 'javascript')) or \
                path.endswith(('.html', '.css', '.js', '.mjs')):
            text = data.decode('utf-8', 'replace')
            if 'html' in ctype or path.endswith('.html'):
                # what the page loads, not the pages it links to
                refs = [r for r in RE_HTML.findall(text)
                        if not re.search(r'(/|\.html?|^[^.]*)$',
                                         urllib.parse.urlsplit(r).path)]
                # <img>/<source> srcset: "url [descriptor], ..."
                for ss in RE_SRCSET.findall(text):
                    refs += [c.split()[0] for c in ss.split(',')
                             if c.strip()]
            elif 'css' in ctype or path.endswith('.css'):
                refs = [a or b for a, b in RE_CSS.findall(text)]
            else:
                refs = [next(x for x in m if x) for m in RE_JS.findall(text)]
            for r in refs:
                if r.startswith(('data:', 'javascript:', 'mailto:', '#')):
                    continue
                todo.append(urllib.parse.urljoin(url, r))
        with open(path, 'wb') as f:
            f.write(data)
    print('%s: %d files, %d bytes' % (host, count, size))
    return root, extra


def fix_html5test(root):
    """Save WhichBrowser's detect script and load it locally."""
    base = os.path.join(root, 'scripts', 'base.js')
    try:
        data, _ = get('https://api.whichbrowser.net/rel/detect.js?ua=' +
                      urllib.parse.quote(UA))
    except Exception as e:
        print('  whichbrowser: %s' % e)
        return
    with open(os.path.join(root, 'assets', 'whichbrowser.js'), 'wb') as f:
        f.write(data)
    with open(base, encoding='utf-8') as f:
        t = f.read()
    t = t.replace("'https://api.whichbrowser.net/rel/detect.js?' + p.join('&')",
                  "'/assets/whichbrowser.js?' + p.join('&')")
    with open(base, 'w', encoding='utf-8', newline='') as f:
        f.write(t)
    # fetched by the XHR2 tests only, so the crawl doesn't find it
    try:
        data, _ = get('https://html5test.co/assets/detect.html')
        with open(os.path.join(root, 'assets', 'detect.html'), 'wb') as f:
            f.write(data)
    except Exception as e:
        print('  detect.html: %s' % e)


def fetch(outdir):
    for s in SITES:
        root, extra = fetch_site(s, outdir)
        if 'html5test' in s:
            os.makedirs(os.path.join(root, 'assets'), exist_ok=True)
            fix_html5test(root)


def lan_addresses():
    """This machine's IPv4 addresses, for typing into another machine."""
    import socket
    out = []
    try:
        out = [a for a in socket.gethostbyname_ex(socket.gethostname())[2]
               if not a.startswith('127.')]
    except OSError:
        pass
    return out or ["<this PC's address>"]


def serve(outdir, port, lan=False):
    class H(http.server.SimpleHTTPRequestHandler):
        extensions_map = dict(http.server.SimpleHTTPRequestHandler.extensions_map,
                              **{'.js': 'application/javascript',
                                 '.mjs': 'application/javascript',
                                 '.json': 'application/json',
                                 '.jxl': 'image/jxl',
                                 '.avif': 'image/avif',
                                 '.webp': 'image/webp'})

        def log_message(self, *a):
            pass

    servers = []
    addrs = lan_addresses() if lan else ['127.0.0.1']
    for i, s in enumerate(SITES):
        u = urllib.parse.urlsplit(s)
        d = os.path.join(outdir, u.netloc)
        handler = (lambda d: lambda *a, **k: H(*a, directory=d, **k))(d)
        srv = http.server.ThreadingHTTPServer(
            ('0.0.0.0' if lan else '127.0.0.1', port + i), handler)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        servers.append(srv)
        for a in addrs:
            print('%s on http://%s:%d%s' % (u.netloc, a, port + i,
                                            u.path or '/'))
    try:
        threading.Event().wait()
    except KeyboardInterrupt:
        pass


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ('fetch', 'serve'):
        print(__doc__)
        return 2
    if sys.argv[1] == 'fetch':
        if len(sys.argv) > 3:
            SITES[:] = sys.argv[3:]
        fetch(sys.argv[2])
    else:
        args = sys.argv[2:]
        lan = '--lan' in args
        if lan:
            args.remove('--lan')
        if len(args) > 2:
            SITES[:] = args[2:]
        serve(args[0], int(args[1]) if len(args) > 1 else 8771, lan)
    return 0


if __name__ == '__main__':
    sys.exit(main())
