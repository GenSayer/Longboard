"""Turn the rendered RGBA dumps in out/ into banner.bmp, longboard.png and
Longboard.ico (32-bit 16/24/32/48 plus 4-bit 16/32, as NetSurf.ico had)."""
import os, struct, sys, zlib

D = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'out')
DEST = sys.argv[1]


def rgba(name, w, h):
    d = open(os.path.join(D, name), 'rb').read()
    assert len(d) == w * h * 4, (name, len(d))
    return d


def png(d, w, h):
    raw = b''.join(b'\0' + d[y * w * 4:(y + 1) * w * 4] for y in range(h))
    def chunk(t, b):
        return struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def bmp24(d, w, h):
    stride = (w * 3 + 3) & ~3
    rows = []
    for y in range(h - 1, -1, -1):
        r = bytearray()
        for x in range(w):
            p = (y * w + x) * 4
            a = d[p + 3] / 255.0
            # over white (the banner is opaque anyway)
            r += bytes(int(d[p + i] * a + 255 * (1 - a) + 0.5) for i in (2, 1, 0))
        r += b'\0' * (stride - w * 3)
        rows.append(bytes(r))
    img = b''.join(rows)
    hdr = struct.pack('<IiiHHIIiiII', 40, w, h, 1, 24, 0, len(img), 2835, 2835, 0, 0)
    return b'BM' + struct.pack('<IHHI', 14 + 40 + len(img), 0, 0, 54) + hdr + img


def and_mask(d, w, h):
    stride = ((w + 31) // 32) * 4
    out = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytearray(stride)
        for x in range(w):
            if d[(y * w + x) * 4 + 3] < 128:
                row[x // 8] |= 0x80 >> (x % 8)
        out += row
    return bytes(out)


def ico32(d, w, h):
    px = bytearray()
    for y in range(h - 1, -1, -1):
        for x in range(w):
            p = (y * w + x) * 4
            px += bytes((d[p + 2], d[p + 1], d[p], d[p + 3]))
    hdr = struct.pack('<IiiHHIIiiII', 40, w, h * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    return hdr + bytes(px) + and_mask(d, w, h), 0, 32


VGA = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128),
       (0, 128, 128), (192, 192, 192), (128, 128, 128), (255, 0, 0), (0, 255, 0),
       (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]


def nearest(r, g, b):
    best, bi = None, 0
    for i, (pr, pg, pb) in enumerate(VGA):
        e = (r - pr) ** 2 * 3 + (g - pg) ** 2 * 4 + (b - pb) ** 2 * 2
        if best is None or e < best:
            best, bi = e, i
    return bi


def ico4(d, w, h):
    stride = ((w * 4 + 31) // 32) * 4
    px = bytearray()
    for y in range(h - 1, -1, -1):
        row = bytearray(stride)
        for x in range(w):
            p = (y * w + x) * 4
            i = 0 if d[p + 3] < 128 else nearest(d[p], d[p + 1], d[p + 2])
            row[x // 2] |= i << (4 if x % 2 == 0 else 0)
        px += row
    pal = b''.join(struct.pack('<BBBB', b, g, r, 0) for r, g, b in VGA)
    hdr = struct.pack('<IiiHHIIiiII', 40, w, h * 2, 1, 4, 0, 0, 0, 0, 16, 0)
    return hdr + pal + bytes(px) + and_mask(d, w, h), 16, 4


entries = []
for s in (16, 24, 32, 48):
    entries.append((s, ico32(rgba('icon%d.rgba' % s, s, s), s, s)))
for s in (16, 32):
    entries.append((s, ico4(rgba('icon%d.rgba' % s, s, s), s, s)))
off = 6 + 16 * len(entries)
dirs, blobs = b'', b''
for s, (blob, colors, bpp) in entries:
    dirs += struct.pack('<BBBBHHII', s, s, colors, 0, 1, bpp, len(blob), off + len(blobs))
    blobs += blob
open(os.path.join(DEST, 'Longboard.ico'), 'wb').write(struct.pack('<HHH', 0, 1, len(entries)) + dirs + blobs)

b = rgba('banner.rgba', 308, 86)
open(os.path.join(DEST, 'banner.bmp'), 'wb').write(bmp24(b, 308, 86))
open(os.path.join(DEST, 'longboard.png'), 'wb').write(png(b, 308, 86))
for s in (16, 32, 256):
    open(os.path.join(DEST, 'longboard-%d.png' % s), 'wb').write(png(rgba('icon%d.rgba' % s, s, s), s, s))
print('ok')
