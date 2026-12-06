#!/usr/bin/env python3
"""Drives netsurf.exe with posted mouse and keyboard input, for UI tests.
Native Windows Python.

    nsui.py EXE URL [PREFIX] STEP...

Starts EXE -V on URL, moves its window clear of the real cursor (whose own
mouse moves would mix in), waits for the page, runs the steps, closes
netsurf and prints the log lines containing PREFIX (default "T ").  Steps,
in drawable client coordinates:

    c:X,Y            click button 1
    d:X0,Y0,X1,Y1    drag with button 1
    t:TEXT           type TEXT (WM_CHAR per character; \\n is Enter,
                     \\b Backspace)
    k:NAME           a key: left right up down home end delete
    K:NAME           the same with Shift held
    ch:N             WM_CHAR N (1 Ctrl+A, 3 Ctrl+C, 22 Ctrl+V, 24 Ctrl+X)
    clip:TEXT        put TEXT on the clipboard
    w:MS             wait MS milliseconds
    s:FILE.png       screenshot, and the caret's rectangle

The clipboard's text is put back at the end.
"""
import ctypes, ctypes.wintypes as W, os, subprocess, sys, time

u32 = ctypes.windll.user32
k32 = ctypes.windll.kernel32
u32.GetClipboardData.restype = W.HANDLE
k32.GlobalLock.restype = ctypes.c_void_p
k32.GlobalLock.argtypes = [W.HANDLE]
k32.GlobalUnlock.argtypes = [W.HANDLE]
k32.GlobalAlloc.restype = W.HANDLE
u32.SetClipboardData.argtypes = [W.UINT, W.HANDLE]


def clip_get():
    t = None
    if u32.OpenClipboard(None):
        h = u32.GetClipboardData(13)
        if h:
            p = k32.GlobalLock(h)
            if p:
                t = ctypes.wstring_at(p)
                k32.GlobalUnlock(h)
        u32.CloseClipboard()
    return t


def clip_set(t):
    if t is None or not u32.OpenClipboard(None):
        return
    u32.EmptyClipboard()
    b = (t + '\0').encode('utf-16-le')
    h = k32.GlobalAlloc(0x2002, len(b))
    p = k32.GlobalLock(h)
    ctypes.memmove(p, b, len(b))
    k32.GlobalUnlock(h)
    u32.SetClipboardData(13, h)
    u32.CloseClipboard()


saved_clip = clip_get()
exe, url = sys.argv[1], sys.argv[2]
args = sys.argv[3:]
prefix = 'T '
if args and ':' not in args[0]:
    prefix = args.pop(0)
log = os.path.join(os.path.dirname(exe), 'nsui.log')
if os.path.exists(log):
    os.remove(log)
p = subprocess.Popen([exe, '-V', log, url], cwd=os.path.dirname(exe))
ENUM = ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
VK = {'left': 0x25, 'up': 0x26, 'right': 0x27, 'down': 0x28,
      'home': 0x24, 'end': 0x23, 'delete': 0x2E, 'escape': 0x1B, 'f11': 0x7A}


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
time.sleep(1)
pt = W.POINT()
u32.GetCursorPos(ctypes.byref(pt))
sw = u32.GetSystemMetrics(0)
u32.MoveWindow(main, 0 if pt.x > sw // 2 else sw // 2, 0,
               min(800, sw // 2), 600, True)
time.sleep(3)


def shot(path):
    """PNG of the main window (PrintWindow), no PIL needed; prints the
    system caret's rectangle, which PrintWindow leaves out"""
    import struct, zlib

    class GTI(ctypes.Structure):
        _fields_ = [('cb', W.DWORD), ('fl', W.DWORD), ('act', W.HWND),
                    ('foc', W.HWND), ('cap', W.HWND), ('menu', W.HWND),
                    ('move', W.HWND), ('caret', W.HWND), ('rc', W.RECT)]
    gti = GTI()
    gti.cb = ctypes.sizeof(GTI)
    tid = u32.GetWindowThreadProcessId(main, None)
    if u32.GetGUIThreadInfo(tid, ctypes.byref(gti)) and gti.caret:
        print('caret', gti.rc.left, gti.rc.top, gti.rc.right, gti.rc.bottom)
    else:
        print('caret none')
    g32 = ctypes.windll.gdi32
    r = W.RECT()
    u32.GetWindowRect(main, ctypes.byref(r))
    w, h = r.right - r.left, r.bottom - r.top
    sdc = u32.GetDC(0)
    dc = g32.CreateCompatibleDC(sdc)
    bm = g32.CreateCompatibleBitmap(sdc, w, h)
    g32.SelectObject(dc, bm)
    u32.PrintWindow(main, dc, 0)

    class BIH(ctypes.Structure):
        _fields_ = [('a', W.DWORD), ('w', W.LONG), ('h', W.LONG),
                    ('p', W.WORD), ('b', W.WORD), ('c', W.DWORD),
                    ('s', W.DWORD), ('x', W.LONG), ('y', W.LONG),
                    ('u', W.DWORD), ('i', W.DWORD)]
    bi = BIH(40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * h * 4)
    g32.GetDIBits(dc, bm, 0, h, buf, ctypes.byref(bi), 0)
    g32.DeleteObject(bm); g32.DeleteDC(dc); u32.ReleaseDC(0, sdc)
    raw = bytearray()
    px = buf.raw
    for y in range(h):
        raw.append(0)
        row = px[y * w * 4:(y + 1) * w * 4]
        for x in range(w):
            raw += bytes((row[x * 4 + 2], row[x * 4 + 1], row[x * 4]))

    def chunk(t, d):
        return (struct.pack('>I', len(d)) + t + d +
                struct.pack('>I', zlib.crc32(t + d) & 0xffffffff))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' +
                chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(bytes(raw), 6)) +
                chunk(b'IEND', b''))


def post(msg, wp, x=0, y=0):
    u32.PostMessageW(draw, msg, wp, (y << 16) | (x & 0xffff))


def shift(on):
    """Shift as netsurf's GetKeyState sees it: a real Shift press, sent
    only while netsurf's window is the foreground one (so no keys reach
    another program), then time for netsurf to take it in"""
    if on:
        u32.SetForegroundWindow(main)
        time.sleep(0.2)
        if u32.GetForegroundWindow() != main:
            raise SystemExit('netsurf is not in the foreground; no Shift sent')
    u32.keybd_event(0x10, 0x2A, 0 if on else 2, 0)
    time.sleep(0.2)


try:
    for step in args:
        kind, val = step.split(':', 1)
        if kind == 'c':
            x, y = map(int, val.split(','))
            post(0x200, 0, x, y); time.sleep(0.1)
            post(0x201, 1, x, y); time.sleep(0.08)
            post(0x202, 0, x, y); time.sleep(0.5)
        elif kind == 'd':
            x0, y0, x1, y1 = map(int, val.split(','))
            post(0x200, 0, x0, y0); time.sleep(0.2)
            post(0x201, 1, x0, y0); time.sleep(0.2)
            for i in range(1, 13):
                post(0x200, 1, x0 + (x1 - x0) * i // 12, y0 + (y1 - y0) * i // 12)
                time.sleep(0.12)
            time.sleep(0.3)
            post(0x202, 0, x1, y1); time.sleep(0.5)
        elif kind == 't':
            val = val.replace('\\n', '\n').replace('\\b', '\b')
            for ch in val:
                post(0x102, 13 if ch == '\n' else ord(ch))
                time.sleep(0.15)
        elif kind in ('k', 'K'):
            if kind == 'K':
                shift(True); time.sleep(0.05)
            post(0x100, VK[val], 0, 0); time.sleep(0.15)
            post(0x101, VK[val], 0, 0); time.sleep(0.25)
            if kind == 'K':
                shift(False); time.sleep(0.05)
        elif kind == 'ch':
            post(0x102, int(val)); time.sleep(0.4)
        elif kind == 'clip':
            clip_set(val); time.sleep(0.6)
        elif kind == 'w':
            time.sleep(int(val) / 1000.0)
        elif kind == 's':
            shot(val)
    time.sleep(2)
finally:
    p.kill()
    p.wait()
after = clip_get()
clip_set(saved_clip)
sys.stdout.reconfigure(errors='backslashreplace')
print('clipboard after', repr(after))
for line in open(log, encoding='latin-1'):
    if prefix in line:
        print(line.split(prefix, 1)[1].rstrip()[:200])
