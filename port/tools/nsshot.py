#!/usr/bin/env python3
"""Screenshots of a whole page in netsurf.exe, for comparing its rendering
with another browser's.  Native Windows Python.

    nsshot.py EXE URL OUT [WIDTH [HEIGHT [PAGES [WAIT]]]]

Starts EXE on URL with a WIDTH x HEIGHT window (default 1000 x 900),
waits WAIT seconds (default 8) for the page and its scripts, then saves
OUT-0.png, presses Page Down and saves OUT-1.png, and so on for PAGES
screens (default 6), stopping early when the page no longer scrolls.
Shots are of the page area only (netsurf's drawable window).
"""
import ctypes, ctypes.wintypes as W, os, struct, subprocess, sys, time, zlib

u32 = ctypes.windll.user32
g32 = ctypes.windll.gdi32
exe, url, out = os.path.abspath(sys.argv[1]), sys.argv[2], sys.argv[3]
width = int(sys.argv[4]) if len(sys.argv) > 4 else 1000
height = int(sys.argv[5]) if len(sys.argv) > 5 else 900
pages = int(sys.argv[6]) if len(sys.argv) > 6 else 6
wait = float(sys.argv[7]) if len(sys.argv) > 7 else 8
p = subprocess.Popen([exe, url], cwd=os.path.dirname(exe))
ENUM = ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)


def cls(h):
    b = ctypes.create_unicode_buffer(64)
    u32.GetClassNameW(h, b, 64)
    return b.value


def find(name, parent=None):
    found = []

    def cb(h, _):
        if parent is None:
            q = W.DWORD()
            u32.GetWindowThreadProcessId(h, ctypes.byref(q))
            if q.value != p.pid:
                return True
        if cls(h) == name:
            found.append(h)
        return True
    if parent is None:
        u32.EnumWindows(ENUM(cb), 0)
    else:
        u32.EnumChildWindows(parent, ENUM(cb), 0)
    return found[0] if found else None


main = draw = None
for _ in range(100):
    time.sleep(0.2)
    main = find('nswsmainwindow')
    if main:
        draw = find('nswsdrawablewindow', main)
        if draw:
            break
if not draw:
    p.kill()
    raise SystemExit('no netsurf window')
u32.MoveWindow(main, 0, 0, width, height, True)
time.sleep(wait)


def shot(path):
    """PNG of the drawable window; returns the raw pixels"""
    r = W.RECT()
    u32.GetClientRect(draw, ctypes.byref(r))
    w, h = r.right, r.bottom
    sdc = u32.GetDC(0)
    dc = g32.CreateCompatibleDC(sdc)
    bm = g32.CreateCompatibleBitmap(sdc, w, h)
    g32.SelectObject(dc, bm)
    u32.PrintWindow(draw, dc, 0)

    class BIH(ctypes.Structure):
        _fields_ = [('a', W.DWORD), ('w', W.LONG), ('h', W.LONG),
                    ('p', W.WORD), ('b', W.WORD), ('c', W.DWORD),
                    ('s', W.DWORD), ('x', W.LONG), ('y', W.LONG),
                    ('u', W.DWORD), ('i', W.DWORD)]
    bi = BIH(40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * h * 4)
    g32.GetDIBits(dc, bm, 0, h, buf, ctypes.byref(bi), 0)
    g32.DeleteObject(bm)
    g32.DeleteDC(dc)
    u32.ReleaseDC(0, sdc)
    px = buf.raw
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
    return px


try:
    last = None
    for i in range(pages):
        px = shot('%s-%d.png' % (out, i))
        if px == last:
            os.remove('%s-%d.png' % (out, i))
            break
        print('%s-%d.png' % (out, i))
        last = px
        u32.PostMessageW(draw, 0x100, 0x22, 0)	# WM_KEYDOWN Page Down
        u32.PostMessageW(draw, 0x101, 0x22, 0)
        time.sleep(1.5)
finally:
    u32.PostMessageW(main, 0x10, 0, 0)	# WM_CLOSE
    try:
        p.wait(10)
    except subprocess.TimeoutExpired:
        p.kill()
