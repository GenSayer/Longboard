#!/usr/bin/env python3
"""genres.py - stage the win32legacy frontend's resources for rc.exe.

Writes port/generated/win32legacy/ (res/resource.rc and everything it
names, plus resourceid.h, which the script includes as "../resourceid.h"),
so that the build host only needs rc.exe:

  * Files in frontends/win32legacy/res that are git symlinks checked out as
    text (core.symlinks=false: the file holds the link target) are replaced
    by the files they point at.
  * Bitmaps become BITMAPINFOHEADER (40-byte header) DIBs of at most 24
    bits per pixel. LoadBitmap on NT 3.51 and Windows 95 rejects the
    later BITMAPV4HEADER/V5HEADER, and 32-bit DIBs drop to 24 bits (GDI
    never uses their alpha byte for these).
  * <lang>/Messages are split from resources/FatMessages for the 'win'
    platform and gzipped, as NetSurf's own tools/split-messages.c does
    with -p win -f messages -z (core's messages loader inflates them).

Re-run after changing the resources or FatMessages; genmak.py does not.
"""

import gzip
import os
import re
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
NETSURF = os.path.join(ROOT, "core", "netsurf")
FRONTEND = os.path.join(NETSURF, "frontends", "win32legacy")
SRC_RES = os.path.join(FRONTEND, "res")
OUT = os.path.join(ROOT, "port", "generated", "win32legacy")
OUT_RES = os.path.join(OUT, "res")

MESSAGES_PLATFORM = "win"
MESSAGES_FALLBACK = "en"

# rc lines naming a file: <name> <TYPE> "<file>"
FILE_RE = re.compile(r'^\s*\S+\s+\w+\s+"([^"]+)"\s*$')


def resolve(path):
    """Follow git symlinks stored as text files."""
    for _ in range(8):
        if os.path.getsize(path) > 512:
            return path
        with open(path, "rb") as f:
            data = f.read()
        try:
            target = data.decode("ascii").strip()
        except UnicodeDecodeError:
            return path
        if "\n" in target or not target.startswith(".."):
            return path
        nxt = os.path.normpath(os.path.join(os.path.dirname(path), target))
        if not os.path.exists(nxt):
            sys.exit("%s: symlink target %s is missing" % (path, nxt))
        path = nxt
    return path


def legacy_bmp(data, name):
    """A DIB with a BITMAPINFOHEADER and at most 24 bits per pixel."""
    if data[:2] != b"BM":
        sys.exit("%s: not a BMP file" % name)
    off_bits = struct.unpack("<I", data[10:14])[0]
    hsize = struct.unpack("<I", data[14:18])[0]
    if hsize < 40:
        sys.exit("%s: OS/2 bitmap headers are not handled" % name)
    width, height, planes, bpp, comp = struct.unpack("<iiHHI", data[18:34])
    if comp != 0:
        sys.exit("%s: only uncompressed BI_RGB bitmaps are handled" % name)
    if hsize == 40 and bpp <= 24:
        return data
    ncolours = struct.unpack("<I", data[46:50])[0]
    if bpp <= 8 and ncolours == 0:
        ncolours = 1 << bpp
    palette = data[14 + hsize:14 + hsize + 4 * ncolours] if bpp <= 8 else b""
    pixels = data[off_bits:]

    if bpp == 32:
        rows = abs(height)
        src_stride = width * 4
        dst_stride = (width * 3 + 3) & ~3
        out = bytearray()
        for r in range(rows):
            row = pixels[r * src_stride:(r + 1) * src_stride]
            line = bytearray()
            for x in range(width):
                line += row[x * 4:x * 4 + 3]  # B, G, R; alpha dropped
            line += b"\0" * (dst_stride - len(line))
            out += line
        pixels = bytes(out)
        bpp = 24
        ncolours = 0
        palette = b""

    header = struct.pack("<IiiHHIIiiII", 40, width, height, 1, bpp, 0,
                         len(pixels), 2835, 2835, ncolours, 0)
    off = 14 + 40 + len(palette)
    filehdr = b"BM" + struct.pack("<IHHI", off + len(pixels), 0, 0, off)
    return filehdr + header + palette + pixels


def split_messages(fat, lang):
    """tools/split-messages.c's selection, in its output order.

    Like that tool, a line is only merged with the entry just before it
    (FatMessages groups each key's languages); a key that comes back later
    is a second entry, and both are written.
    """
    entries = []  # [token, lang, value]
    with open(fat, "rb") as f:
        for raw in f:
            line = raw.decode("utf-8")
            if line.endswith("\n"):
                line = line[:-1]
            key = line.lstrip(" \t\n")
            if key == "" or key.startswith("#"):
                continue
            if ":" not in key:
                continue  # malformed
            key, value = key.split(":", 1)
            parts = key.split(".", 2)
            if len(parts) < 3 or parts[1] == "" or parts[2] == "":
                continue  # malformed key
            elang, plat, tok = parts
            if plat != "all" and plat != MESSAGES_PLATFORM:
                continue
            if entries and entries[-1][0] == tok:
                cur = entries[-1]
                cur_lang = cur[1]
                if cur_lang != lang:
                    if elang == lang:
                        cur[1:] = [elang, value]
                    elif (elang != MESSAGES_FALLBACK and
                          cur_lang != MESSAGES_FALLBACK):
                        cur[1:] = [elang, value]
                elif cur_lang == elang:
                    cur[1:] = [elang, value]
            else:
                entries.append([tok, elang, value])
    text = ("# This messages file is automatically generated from %s\n"
            "# at build-time.  Please go and edit that instead of this.\n\n"
            % "resources/FatMessages")
    text += "".join("%s:%s\n" % (e[0], e[2]) for e in entries)
    return text.encode("utf-8")


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    old = None
    if os.path.exists(path):
        with open(path, "rb") as f:
            old = f.read()
    if old != data:
        with open(path, "wb") as f:
            f.write(data)


def main():
    rc = os.path.join(SRC_RES, "resource.rc")
    with open(rc, "rb") as f:
        rc_data = f.read()
    write(os.path.join(OUT_RES, "resource.rc"), rc_data)
    with open(os.path.join(FRONTEND, "resourceid.h"), "rb") as f:
        write(os.path.join(OUT, "resourceid.h"), f.read())

    fat = os.path.join(NETSURF, "resources", "FatMessages")
    n_files = n_bmp = n_msg = 0
    for line in rc_data.decode("latin-1").splitlines():
        m = FILE_RE.match(line)
        if not m:
            continue
        rel = m.group(1)
        dst = os.path.join(OUT_RES, rel.replace("/", os.sep))
        if rel.endswith("/Messages"):
            lang = rel.split("/")[0]
            buf = gzip.compress(split_messages(fat, lang), 9, mtime=0)
            write(dst, buf)
            n_msg += 1
            continue
        src = resolve(os.path.join(SRC_RES, rel.replace("/", os.sep)))
        with open(src, "rb") as f:
            data = f.read()
        if rel.lower().endswith(".bmp"):
            new = legacy_bmp(data, rel)
            if new is not data:
                n_bmp += 1
            data = new
        write(dst, data)
        n_files += 1

    print("genres: %d files (%d bitmaps converted), %d message files -> %s"
          % (n_files, n_bmp, n_msg, os.path.relpath(OUT, ROOT)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
