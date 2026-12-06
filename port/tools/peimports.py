#!/usr/bin/env python3
"""PE import checker for the NetSurf legacy-Windows port.

Reads the import table of a built EXE or DLL and checks every imported
function against the export lists of a target OS profile.  Exit status is
non-zero when anything is missing, so it can gate a build.  This is the
check that would have caught Gateway#1 (a CryptoAPI import keeping the
binary off Windows 95 RTM and NT 3.51).

    peimports.py build/netsurf.exe                       default profile
    peimports.py -p nt351-x86 -p win95-rtm netsurf.exe   several profiles
    peimports.py --list netsurf.exe                      just dump imports

A profile is a directory under port/tools/profiles/ holding profile.json
and one <dll>.txt per system DLL, in the format of imports/*.txt:

    [1] AddAtomA (0x9836) <0>

profile.json may set "export_dir" (where the .txt lists live, relative to
the netsurf-win9x root), "absent_dlls" (DLLs that do not exist on that
system at all), "untrusted" (lists known not to match the real system,
reported as a warning on every run) and "max_subsystem" (highest
subsystem version the loader is expected to accept).

Only static imports are checked.  Functions reached through LoadLibrary /
GetProcAddress are invisible here, which is exactly why they are the
approved way to use anything newer than the baseline.
"""

import argparse
import json
import os
import re
import struct
import sys

PORT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(PORT)
PROFILES = os.path.join(PORT, "tools", "profiles")

MACHINES = {
    0x014C: "i386",
    0x0162: "MIPS R3000",
    0x0166: "MIPS R4000",
    0x0168: "MIPS R10000",
    0x0184: "Alpha AXP",
    0x01F0: "PowerPC (little-endian)",
    0x01C0: "ARM",
    0x01C4: "ARM Thumb-2 (ARMNT)",
    0x0200: "IA64",
    0x0284: "Alpha AXP64",
    0x8664: "x64",
    0xAA64: "ARM64",
}

EXPORT_RE = re.compile(r"^\[(\d+)\]\s+(\S+)\s+\(")


class PEError(Exception):
    pass


def u16(b, o):
    return struct.unpack_from("<H", b, o)[0]


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def cstr(b, o):
    end = b.index(b"\0", o)
    return b[o:end].decode("latin-1")


def parse_pe(path):
    with open(path, "rb") as f:
        b = f.read()
    if b[:2] != b"MZ":
        raise PEError("not an MZ executable")
    pe = u32(b, 0x3C)
    if b[pe:pe + 4] != b"PE\0\0":
        raise PEError("no PE signature")
    coff = pe + 4
    machine = u16(b, coff)
    nsect = u16(b, coff + 2)
    optsize = u16(b, coff + 16)
    opt = coff + 20
    magic = u16(b, opt)
    if magic == 0x10B:
        pe32plus = False
        ddir = opt + 96
    elif magic == 0x20B:
        pe32plus = True
        ddir = opt + 112
    else:
        raise PEError("unknown optional header magic 0x%x" % magic)

    info = {
        "machine": MACHINES.get(machine, "0x%04x" % machine),
        "pe32plus": pe32plus,
        "os_version": "%d.%d" % (u16(b, opt + 40), u16(b, opt + 42)),
        "subsystem_version": "%d.%d" % (u16(b, opt + 48), u16(b, opt + 50)),
        "subsystem": u16(b, opt + 68),
    }

    sects = []
    so = opt + optsize
    for i in range(nsect):
        s = so + 40 * i
        vsize, va, rawsize, rawptr = struct.unpack_from("<IIII", b, s + 8)
        sects.append((va, max(vsize, rawsize), rawptr))

    def rva(r):
        for va, size, raw in sects:
            if va <= r < va + size:
                return raw + (r - va)
        raise PEError("RVA 0x%x is in no section" % r)

    imports = {}

    def walk_thunks(dll, thunk_rva):
        t = rva(thunk_rva)
        step = 8 if pe32plus else 4
        flag = (1 << 63) if pe32plus else (1 << 31)
        while True:
            v = struct.unpack_from("<Q" if pe32plus else "<I", b, t)[0]
            if v == 0:
                break
            if v & flag:
                imports.setdefault(dll, []).append("#%d" % (v & 0xFFFF))
            else:
                imports.setdefault(dll, []).append(
                    cstr(b, rva(v & 0x7FFFFFFF) + 2))
            t += step

    # Directory 1: imports
    imp_rva, imp_size = struct.unpack_from("<II", b, ddir + 8)
    if imp_rva:
        d = rva(imp_rva)
        while True:
            orig, _, _, name, first = struct.unpack_from("<IIIII", b, d)
            if not (orig or name or first):
                break
            walk_thunks(cstr(b, rva(name)), orig or first)
            d += 20

    # Directory 13: delay-load imports (loaded on first call, but a
    # missing function still fails at that call, so check them too)
    if optsize >= (ddir - opt) + 14 * 8:
        dl_rva, _ = struct.unpack_from("<II", b, ddir + 13 * 8)
        if dl_rva:
            d = rva(dl_rva)
            while True:
                attrs, name, _, _, nt, _, _, _ = struct.unpack_from(
                    "<IIIIIIII", b, d)
                if not name:
                    break
                walk_thunks(cstr(b, rva(name)) + " (delay)", nt)
                d += 32

    info["imports"] = imports
    return info


def load_profile(name):
    pdir = os.path.join(PROFILES, name)
    with open(os.path.join(pdir, "profile.json")) as f:
        prof = json.load(f)
    edir = os.path.join(ROOT, prof.get("export_dir", ""))
    if not prof.get("export_dir"):
        edir = pdir
    exports = {}
    by_ordinal = {}
    for fn in os.listdir(edir):
        if not fn.lower().endswith(".txt"):
            continue
        dll = fn[:-4].lower() + ".dll"
        names = set()
        ordinals = {}
        with open(os.path.join(edir, fn), errors="replace") as f:
            for i, line in enumerate(f, 1):
                m = EXPORT_RE.match(line.strip())
                if m:
                    # "(null)" marks an export with an ordinal only
                    ordinals[int(m.group(1))] = m.group(2)
                    if m.group(2) != "(null)":
                        names.add(m.group(2))
        exports[dll] = names
        by_ordinal[dll] = ordinals
    prof["exports"] = exports
    prof["ordinals"] = by_ordinal
    prof["name"] = name
    return prof


def version_tuple(s):
    return tuple(int(x) for x in s.split("."))


def check(info, prof, allow_unlisted=False):
    problems = []
    warnings = []
    absent = {d.lower() for d in prof.get("absent_dlls", [])}

    for dll in prof.get("untrusted", []):
        warnings.append("export list for %s is not from this system: %s"
                        % (dll, prof.get("untrusted_reason", {}).get(
                            dll, "see profile.json")))

    maxsub = prof.get("max_subsystem")
    if maxsub and version_tuple(info["subsystem_version"]) > \
            version_tuple(maxsub):
        problems.append("subsystem version %s is above %s"
                        % (info["subsystem_version"], maxsub))

    for dll, funcs in sorted(info["imports"].items()):
        key = dll.replace(" (delay)", "").lower()
        if key in absent:
            problems.append("%s: DLL does not exist on this system" % dll)
            continue
        names = prof["exports"].get(key)
        if names is None:
            msg = "%s: no export list in profile, %d imports unchecked" \
                % (dll, len(funcs))
            if allow_unlisted:
                warnings.append(msg)
            else:
                problems.append(msg)
            continue
        for fn in funcs:
            if fn.startswith("#"):
                ords = prof["ordinals"].get(key, {})
                if not ords:
                    warnings.append("%s: import by ordinal %s, not "
                                    "checked" % (dll, fn))
                elif int(fn[1:]) not in ords:
                    problems.append("%s: ordinal %s not exported"
                                    % (dll, fn))
            elif fn not in names:
                problems.append("%s: %s" % (dll, fn))
    return problems, warnings


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("files", nargs="+")
    ap.add_argument("-p", "--profile", action="append",
                    help="profile name under port/tools/profiles")
    ap.add_argument("--list", action="store_true",
                    help="print the import table and stop")
    ap.add_argument("--allow-unlisted", action="store_true",
                    help="warn instead of failing on DLLs the profile "
                    "has no export list for")
    args = ap.parse_args()

    profiles = args.profile or ["nt351-x86-supplied"]
    status = 0
    for path in args.files:
        try:
            info = parse_pe(path)
        except (OSError, PEError, ValueError, struct.error) as e:
            print("%s: %s" % (path, e))
            status = 2
            continue
        print("%s: %s%s, subsystem %d version %s, OS version %s"
              % (path, info["machine"], " PE32+" if info["pe32plus"] else "",
                 info["subsystem"], info["subsystem_version"],
                 info["os_version"]))
        if args.list:
            for dll, funcs in sorted(info["imports"].items()):
                print("  %s" % dll)
                for fn in funcs:
                    print("    %s" % fn)
            continue
        for pname in profiles:
            prof = load_profile(pname)
            problems, warnings = check(info, prof, args.allow_unlisted)
            print("  [%s] %d missing, %d warnings"
                  % (pname, len(problems), len(warnings)))
            for w in warnings:
                print("    warning: " + w)
            for p in problems:
                print("    MISSING: " + p)
            if problems:
                status = max(status, 1)
    return status


if __name__ == "__main__":
    sys.exit(main())
