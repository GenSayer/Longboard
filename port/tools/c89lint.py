#!/usr/bin/env python3
"""C89 lint gate for the NetSurf legacy-Windows port.

Runs the host gcc over every component in components.json as

    gcc -m32 -fsyntax-only -std=c89 -pedantic ... -include ns_c89.h

which approximates what MSVC 4.x/6 will reject, sorts the diagnostics into
categories, and compares the counts with a baseline.  The gate fails when
any (component, category) count rises above the baseline, so the counts can
only go down.  Phase 1 drives them to zero.

gcc cannot see everything MSVC 4.x rejects.  It does not flag unsigned
64-bit to double conversion (C2520) or MSVC compiler limits; only a real
MSVC build catches those.

    c89lint.py                      check against the baseline
    c89lint.py --update-baseline    record the current counts
    c89lint.py -c libcss -v         one component, list every diagnostic

A component's "lint_accept_messages" does the same for diagnostics whose
message matches a regular expression, for cases narrower than a category.

A component's "lint_accept" maps a category to the reason it is fine for
the target compilers (for example, MSVC 4.x/6 accept flexible array
members as an extension).  Accepted diagnostics are still counted and
listed, under "accepted", but they neither fail the gate nor stop the
component being ready.
"""

import argparse
import concurrent.futures
import fnmatch
import glob
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clex  # noqa: E402

PORT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(PORT)
CONFIG = os.path.join(PORT, "tools", "components.json")
BASELINE = os.path.join(PORT, "tools", "lint_baseline.json")

GCC_FLAGS = [
    "-m32", "-fsyntax-only", "-std=c89", "-pedantic",
    "-Wdeclaration-after-statement", "-Wvla", "-Wlong-long",
    "-Wno-unused", "-fmax-errors=0", "-fno-diagnostics-color",
    "-D_GNU_SOURCE", "-DNDEBUG",  # check the configuration that ships
]

# Order matters: first match wins.
CATEGORIES = [
    ("missing-header", r"No such file or directory"),
    ("mixed-decl", r"mixed declarations and code"),
    ("for-decl", r"'for' loop initial declarations"),
    ("designated-init", r"specifying subobject to initialize|designated init"),
    ("compound-literal", r"compound literals"),
    ("cpp-comment", r"C\+\+ style comments"),
    ("variadic-macro", r"variadic macro"),
    ("long-long", r"long long integer constant|integer constant is too large|"
                  r"ISO C90 does not support .long long."),
    ("decl-cascade", r"^redefinition of|^conflicting types for"),
    ("hex-float", r"hexadecimal floating constant"),
    ("union-cast", r"casts to union type"),
    ("alignas", r"_Alignas"),
    ("stray-semicolon", r"extra .* outside of a function"),
    ("enum-forward-ref", r"forward references to"),
    ("void-return-expr", r"with expression, in function returning void"),
    ("vla", r"variable length array"),
    ("func-name", r"__func__"),
    ("flexible-array", r"flexible array member"),
    ("anon-struct-union", r"unnamed structs/unions"),
    ("enum-trailing-comma", r"comma at end of enumerator list"),
    ("nonconst-init", r"not computable at load time"),
    ("long-string", r"greater than the length '?509'?"),
    ("atomic", r"_Atomic"),
    ("bool-type", r"boolean types|_Bool"),
    ("c99-array-param", r"type qualifiers in parameter array"),
    ("bitfield-type", r"bit-field .* GCC extension"),
    ("pp-extra-tokens", r"extra tokens at end of"),
    ("implicit-decl", r"implicit declaration of function"),
    ("empty-macro-arg", r"empty macro arguments"),
    ("fnptr-cast", r"object pointer to function pointer"),
    ("empty-tu", r"empty translation unit"),
]
CATEGORY_RE = [(name, re.compile(pat)) for name, pat in CATEGORIES]

DIAG_RE = re.compile(
    r"^(?P<file>[^:\n]+(?::[\\/][^:\n]*)?):(?P<line>\d+):(?P<col>\d+): "
    r"(?P<kind>warning|error|fatal error): (?P<msg>.*)$")


NOTE_RE = re.compile(
    r"^(?P<file>[^:\n]+(?::[\\/][^:\n]*)?):(?P<line>\d+):(?P<col>\d+): "
    r"note: in expansion of macro")


def categorise(kind, msg):
    for name, rx in CATEGORY_RE:
        if rx.search(msg):
            return name
    return "other-error" if "error" in kind else "other-warning"


def load_config():
    with open(CONFIG) as f:
        cfg = json.load(f)
    return {k: v for k, v in cfg.items() if not k.startswith("_")}


def component_sources(comp):
    root = os.path.join(ROOT, comp["root"])
    files = []
    for pat in comp["sources"]:
        files.extend(glob.glob(os.path.join(root, pat), recursive=True))
    excludes = comp.get("exclude", [])
    out = []
    for f in sorted(set(files)):
        rel = os.path.relpath(f, root).replace(os.sep, "/")
        if not any(fnmatch.fnmatch(rel, ex) for ex in excludes):
            out.append(f)
    # generated_sources: globs relative to the netsurf-win9x root, for
    # files port/tools/gensrc.py writes into port/generated/
    gen = []
    for pat in comp.get("generated_sources", []):
        gen.extend(glob.glob(os.path.join(ROOT, pat), recursive=True))
    # port_sources: the port's own code built as part of the component
    # (for example port/src/ns_iconv.c, which needs libparserutils)
    for pat in comp.get("port_sources", []):
        gen.extend(glob.glob(os.path.join(ROOT, pat), recursive=True))
    return out + sorted(set(gen))


def include_dirs(name, cfg, seen=None):
    seen = seen if seen is not None else set()
    if name in seen:
        return []
    seen.add(name)
    comp = cfg[name]
    dirs = [os.path.join(ROOT, comp["root"], d) for d in comp["include"]]
    # extra_include is relative to the netsurf-win9x root (port/generated)
    dirs += [os.path.join(ROOT, d) for d in comp.get("extra_include", [])]
    for dep in comp.get("deps", []):
        dirs.extend(include_dirs(dep, cfg, seen))
    return dirs


def all_defines(name, cfg, seen=None):
    """The component's own defines plus the public_defines of it and of
    everything it depends on (for example UTF8PROC_STATIC, which every
    user of utf8proc.h needs as well as the library itself)."""
    top = seen is None
    seen = seen if seen is not None else set()
    if name in seen:
        return []
    seen.add(name)
    comp = cfg[name]
    out = list(comp.get("public_defines", []))
    if top:
        out += comp.get("defines", [])
    for dep in comp.get("deps", []):
        out.extend(all_defines(dep, cfg, seen))
    return list(dict.fromkeys(out))


def gcc_command(name, cfg, src):
    comp = cfg[name]
    cmd = ["gcc"] + GCC_FLAGS
    cmd += ["-include", os.path.join(PORT, "include", "ns_c89.h")]
    cmd += ["-I" + os.path.join(PORT, "include"),
            "-I" + os.path.join(PORT, "include", "c89")]
    for d in include_dirs(name, cfg):
        cmd.append("-I" + d)
    for d in all_defines(name, cfg):
        cmd.append("-D" + d)
    # lint_defines: macros every target compiler predefines but gcc on
    # Cygwin doesn't (_WIN32 for Win32 code)
    for d in comp.get("lint_defines", []):
        cmd.append("-D" + d)
    # lint_includes: headers the target build gets another way (MSVC's
    # malloc.h declares alloca; gcc -std=c89 on Cygwin does not)
    for h in comp.get("lint_includes", []):
        cmd += ["-include", h]
    cmd.append(src)
    return cmd


def owner_of(path, cfg):
    """Component whose root (or port/generated/<component>) holds path,
    longest root first."""
    path = os.path.normcase(os.path.abspath(path))
    best, best_len = "external", -1
    for name, comp in cfg.items():
        for r in (os.path.join(ROOT, comp["root"]),
                  os.path.join(PORT, "generated", name)):
            root = os.path.normcase(r) + os.sep
            if path.startswith(root) and len(root) > best_len:
                best, best_len = name, len(root)
    return best


def run_one(name, cfg, src):
    proc = subprocess.run(gcc_command(name, cfg, src), cwd=ROOT,
                          capture_output=True, text=True, errors="replace")
    diags = []
    for line in proc.stderr.splitlines():
        m = DIAG_RE.match(line)
        if m:
            f = m.group("file")
            if not os.path.isabs(f):
                f = os.path.join(ROOT, f)
            diags.append([os.path.normpath(f), int(m.group("line")),
                          int(m.group("col")), m.group("kind"),
                          m.group("msg"), os.path.normpath(f)])
            continue
        # A diagnostic inside a macro expansion is reported at the macro's
        # definition, followed by "in expansion of macro" notes; the last
        # note is the code that used it, which is where the fix goes.
        n = NOTE_RE.match(line)
        if n and diags:
            f = n.group("file")
            if not os.path.isabs(f):
                f = os.path.join(ROOT, f)
            diags[-1][0] = os.path.normpath(f)
            diags[-1][1] = int(n.group("line"))
            diags[-1][2] = int(n.group("col"))
    # A diagnostic that starts inside a system header's macro (Cygwin's
    # alloca, say) says nothing about the target build, which uses its own
    # C library's macros.
    root = os.path.normcase(ROOT) + os.sep
    return src, [tuple(d[:5]) for d in diags
                 if os.path.normcase(os.path.abspath(d[5])).startswith(root)]


def lint(names, cfg, jobs):
    jobsl = [(n, s) for n in names for s in component_sources(cfg[n])]
    seen = set()
    counts = {}
    accepted = {}
    detail = {}
    missing = {}
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        futs = [pool.submit(run_one, n, cfg, s) for n, s in jobsl]
        for fut in concurrent.futures.as_completed(futs):
            src, diags = fut.result()
            for f, line, col, kind, msg in diags:
                key = (os.path.normcase(f), line, col, msg)
                if key in seen:
                    continue
                seen.add(key)
                comp = owner_of(f, cfg)
                if comp not in names:
                    continue
                cat = categorise(kind, msg)
                if cat == "cpp-comment":
                    continue    # gcc reports one per file; see below
                pat = next((k for k in cfg[comp].get("lint_accept_messages",
                                                     {})
                            if re.search(k, msg)), None)
                if pat is not None:
                    # accepted by message pattern; counted under the pattern
                    cat = "msg:" + pat
                if cat in cfg[comp].get("lint_accept", {}) or pat is not None:
                    accepted.setdefault(comp, {}).setdefault(cat, 0)
                    accepted[comp][cat] += 1
                    detail.setdefault(comp, []).append(
                        (os.path.relpath(f, ROOT), line, col,
                         "accepted " + cat, msg))
                    continue
                counts.setdefault(comp, {}).setdefault(cat, 0)
                counts[comp][cat] += 1
                detail.setdefault(comp, []).append(
                    (os.path.relpath(f, ROOT), line, col, cat, msg))
                if cat == "missing-header":
                    hdr = re.search(r"([\w./-]+): No such file", msg)
                    missing.setdefault(comp, set()).add(
                        hdr.group(1) if hdr else msg)

    # Every // comment, counted by clex.py over the component's sources
    # and headers.
    for n in names:
        for f in component_files(cfg[n]):
            for line in clex.count_line_comments(f):
                counts.setdefault(n, {}).setdefault("cpp-comment", 0)
                counts[n]["cpp-comment"] += 1
                detail.setdefault(n, []).append(
                    (os.path.relpath(f, ROOT), line, 0, "cpp-comment",
                     "C++ style comment"))
    return len(jobsl), counts, accepted, detail, missing


def component_files(comp):
    """Sources plus headers: every .h beside a source file, and everything
    under a directory literally named include."""
    root = os.path.join(ROOT, comp["root"])
    sources = component_sources(comp)
    files = set(sources)
    for d in {os.path.dirname(s) for s in sources}:
        files.update(glob.glob(os.path.join(d, "*.h")))
    for inc in comp["include"]:
        if os.path.basename(os.path.normpath(inc)) == "include":
            files.update(glob.glob(os.path.join(root, inc, "**", "*.h"),
                                   recursive=True))
    return sorted(files)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-c", "--component", action="append",
                    help="limit to these components (repeatable)")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("-v", "--verbose", action="store_true",
                    help="list every diagnostic")
    ap.add_argument("--update-baseline", action="store_true")
    ap.add_argument("--json", help="also write the full result here")
    args = ap.parse_args()

    cfg = load_config()
    names = args.component or list(cfg)
    for n in names:
        if n not in cfg:
            sys.exit("unknown component: " + n)

    nfiles, counts, accepted, detail, missing = lint(names, cfg, args.jobs)

    try:
        with open(BASELINE) as f:
            baseline = json.load(f)
    except FileNotFoundError:
        baseline = {}

    regressions = []
    print("%d translation units\n" % nfiles)
    for n in names:
        c = counts.get(n, {})
        b = baseline.get(n, {})
        total = sum(c.values())
        print("%-16s %6d" % (n, total))
        for cat in sorted(set(c) | set(b)):
            now, was = c.get(cat, 0), b.get(cat)
            mark = ""
            if was is not None and now > was:
                mark = "  REGRESSION (baseline %d)" % was
                regressions.append((n, cat, was, now))
            elif was is not None and now < was:
                mark = "  improved (baseline %d)" % was
            elif was is None and now and baseline:
                mark = "  NEW"
                regressions.append((n, cat, 0, now))
            if now or mark:
                print("    %-22s %6d%s" % (cat, now, mark))
        reasons = dict(cfg[n].get("lint_accept", {}))
        reasons.update(("msg:" + k, v) for k, v in
                       cfg[n].get("lint_accept_messages", {}).items())
        for cat in sorted(accepted.get(n, {})):
            print("    %-22s %6d  accepted: %s"
                  % (cat, accepted[n][cat], reasons[cat]))
        if cfg[n].get("ready") and c:
            print("    NOT CLEAN but marked ready")
            regressions.append((n, "ready", 0, sum(c.values())))
        if n in missing:
            print("    missing headers: " + ", ".join(sorted(missing[n])))
        if args.verbose:
            for f, line, col, cat, msg in sorted(detail.get(n, [])):
                print("      %s:%d:%d [%s] %s" % (f, line, col, cat, msg))

    if args.json:
        with open(args.json, "w") as f:
            json.dump({"counts": counts, "accepted": accepted,
                       "missing": {k: sorted(v) for k, v in missing.items()},
                       "detail": detail}, f, indent=1)

    if args.update_baseline:
        for n in names:
            baseline[n] = counts.get(n, {})
        with open(BASELINE, "w") as f:
            json.dump(baseline, f, indent=2, sort_keys=True)
            f.write("\n")
        print("\nbaseline updated: " + os.path.relpath(BASELINE, ROOT))
        return 0

    if regressions:
        print("\nFAIL: %d count(s) above baseline" % len(regressions))
        return 1
    print("\nOK: nothing above baseline")
    return 0


if __name__ == "__main__":
    sys.exit(main())
