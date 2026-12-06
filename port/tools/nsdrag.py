#!/usr/bin/env python3
"""Drives a mouse drag in netsurf.exe, for drag and drop tests.  Native
Windows Python.

    nsdrag.py EXE URL X0,Y0 X1,Y1 [PREFIX]

Starts EXE -V on URL, waits for the page, then posts a left-button press at
X0,Y0 (drawable client coordinates), moves in steps to X1,Y1 with the button
held, releases there, and prints the log lines that start with PREFIX
(default "B2 ") once netsurf is closed.
"""
import ctypes, ctypes.wintypes as W, os, subprocess, sys, time

u32 = ctypes.windll.user32
exe, url = sys.argv[1], sys.argv[2]
x0, y0 = map(int, sys.argv[3].split(','))
x1, y1 = map(int, sys.argv[4].split(','))
prefix = sys.argv[5] if len(sys.argv) > 5 else 'B2 '
log = os.path.join(os.path.dirname(exe), 'nsdrag.log')
if os.path.exists(log):
    os.remove(log)
p = subprocess.Popen([exe, '-V', log, url], cwd=os.path.dirname(exe))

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


draw = None
for _ in range(100):
    time.sleep(0.2)
    main = find(p.pid, 'nswsmainwindow')
    if main:
        draw = find(p.pid, 'nswsdrawablewindow', main)
        if draw:
            break
time.sleep(1)
# keep the real cursor out of the window: its own WM_MOUSEMOVEs would mix
# with the posted ones (the cursor itself is left alone)
pt = W.POINT()
u32.GetCursorPos(ctypes.byref(pt))
sw = u32.GetSystemMetrics(0)
wx = 0 if pt.x > sw // 2 else sw // 2
u32.MoveWindow(main, wx, 0, min(800, sw // 2), 600, True)
time.sleep(3)


def post(msg, wp, x, y):
    u32.PostMessageW(draw, msg, wp, (y << 16) | (x & 0xffff))


post(0x200, 0, x0, y0)
time.sleep(0.2)
post(0x201, 1, x0, y0)
time.sleep(0.2)
steps = 12
for i in range(1, steps + 1):
    post(0x200, 1, x0 + (x1 - x0) * i // steps, y0 + (y1 - y0) * i // steps)
    time.sleep(0.12)
time.sleep(0.3)
post(0x202, 0, x1, y1)
time.sleep(2)
p.kill()
p.wait()
for line in open(log, encoding='latin-1'):
    if prefix in line:
        print(line.split(prefix, 1)[1].rstrip()[:200])
