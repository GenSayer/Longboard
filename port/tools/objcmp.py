#!/usr/bin/env python3
"""Prove that C89 edits to a component changed no generated code.

Compiles every source of a component twice with host gcc, once from the
component as committed in its git repository (HEAD) and once from the
working tree, with the same flags (-std=gnu99 -O2 -DNDEBUG, the lint's
include paths and defines, ns_c89.h forced in), and compares the objects
function by function (code) and section by section (initialised data).

    objcmp.py -c netsurf-core          report differences
    objcmp.py -c libsvgtiny -v         also list identical files

-fmacro-prefix-map makes __FILE__ the same in both trees.  Line numbers
reach the code through __LINE__ and assert, so an edit that adds or
removes lines shows up in the functions that use them; that is expected
and is reported as "differs".  Use it on edits meant to change nothing:
table rewrites, initializer conversions, macro rewrites such as NSLOG.
"""

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import c89lint  # noqa: E402

EXTRA = []  # extra compiler options, from --define
SHOW = set()  # "fn NAME" keys whose instruction diff to print (--show)


def git_root(path):
    """The directory holding .git, found by walking up (git's own answer
    is spelled C:/... by Windows git, which doesn't compare with
    Cygwin's /c/...)."""
    path = os.path.abspath(path)
    while True:
        if os.path.exists(os.path.join(path, ".git")):
            return path
        parent = os.path.dirname(path)
        if parent == path:
            return None
        path = parent


def compile_cmd(name, cfg, src, obj, tree_from, tree_to):
    cmd = c89lint.gcc_command(name, cfg, src)
    # gcc 14 makes these errors; upstream code that trips them (a pointer
    # converted to bool, say) still has to compile to be compared
    out = ["gcc", "-std=gnu99", "-O2", "-w", "-DNDEBUG", "-c", "-o", obj,
           "-Wno-error=int-conversion", "-Wno-error=incompatible-pointer-types",
           "-Wno-error=implicit-function-declaration",
           "-fmacro-prefix-map=%s=SRC" % tree_to]
    for a in cmd[1:-1]:
        if a in ("-m32", "-fsyntax-only", "-pedantic") or \
                a.startswith("-W") or a.startswith("-std="):
            continue
        if a.startswith("-I") and tree_from:
            # the component's own include dirs come from the copied tree
            a = a.replace(tree_from, tree_to)
        out.append(a)
    out.extend(EXTRA)
    out.append(src)
    return out


def dump(obj):
    """{name: normalised text} for functions and data sections."""
    res = {}
    text = subprocess.run(["objdump", "-d", "-r", "--no-show-raw-insn", obj],
                          capture_output=True, text=True).stdout
    cur = None
    for line in text.splitlines():
        m = re.match(r"^[0-9a-f]+ <(.+)>:$", line)
        if m:
            cur = "fn " + m.group(1)
            res[cur] = []
            continue
        if cur and line.startswith(" "):
            ins = line.split(":", 1)[-1].strip()
            # a jump or call shows its target's address as well as its
            # name; when an earlier function changes size every later
            # address moves, so compare by name only
            ins = re.sub(r"\b[0-9a-f]+ <", "<", ins)
            res[cur].append(ins)
    data = subprocess.run(["objdump", "-s", "-j", ".data", "-j", ".rdata",
                           "-j", ".rodata", obj],
                          capture_output=True, text=True).stdout
    cur = None
    for line in data.splitlines():
        m = re.match(r"^Contents of section (\S+):", line)
        if m:
            cur = "data " + m.group(1)
            res[cur] = []
            continue
        if cur and line.startswith(" "):
            res[cur].append(line[:43])
    return res


def one(name, cfg, src, tmp, head_root, repo):
    rel = os.path.relpath(src, repo)
    base = os.path.join(tmp, re.sub(r"[^\w]", "_", rel))
    head_src = os.path.join(head_root, rel)
    results = []
    objs = []
    for tag, s, frm, to in (("head", head_src, repo, head_root),
                            ("work", src, None, repo)):
        if not os.path.exists(s):
            return rel, "new file", None
        o = "%s.%s.o" % (base, tag)
        r = subprocess.run(compile_cmd(name, cfg, s, o, frm, to),
                           capture_output=True, text=True)
        if r.returncode:
            return rel, "%s did not compile" % tag, r.stderr[:400]
        objs.append(o)
    a, b = dump(objs[0]), dump(objs[1])
    diff = sorted(k for k in set(a) | set(b) if a.get(k) != b.get(k))
    if SHOW and diff:
        import difflib
        for k in diff:
            if k in SHOW:
                print("== %s %s" % (rel, k))
                print("\n".join(difflib.unified_diff(a.get(k, []),
                                                     b.get(k, []), "head",
                                                     "work", n=1,
                                                     lineterm="")))
    return rel, "identical" if not diff else "differs", diff


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-c", "--component", required=True)
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--show", action="append", default=[],
                    help="print the instruction diff of this function when it differs")
    ap.add_argument("-D", "--define", action="append", default=[],
                    help="extra -D for both builds, e.g. NETSURF_LOG_LEVEL=CRITICAL "
                    "to compile NSLOG (and the __LINE__ it carries) out when "
                    "an edit adds or removes lines")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 4)
    args = ap.parse_args()
    EXTRA.extend("-D" + d for d in args.define)
    SHOW.update("fn " + f for f in args.show)
    cfg = c89lint.load_config()
    comp = cfg[args.component]
    root = os.path.join(c89lint.ROOT, comp["root"])
    repo = git_root(root)
    if not repo:
        sys.exit("%s is not in a git repository" % root)
    repo = os.path.normpath(repo)
    work = os.path.join(c89lint.PORT, "out", "host")
    os.makedirs(work, exist_ok=True)
    # not /tmp: Cygwin's /tmp misbehaved on this host
    with tempfile.TemporaryDirectory(dir=work) as tmp:
        head = os.path.join(tmp, "head")
        os.makedirs(head)
        archive = subprocess.run(["git", "archive", "HEAD"], cwd=repo,
                                 capture_output=True)
        if archive.returncode:
            sys.exit("git archive failed: %s" % archive.stderr.decode()[:300])
        subprocess.run(["tar", "-x", "-C", head], input=archive.stdout,
                       check=False)
        srcs = c89lint.component_sources(comp)
        counts = {}
        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            futs = [pool.submit(one, args.component, cfg, s, tmp, head,
                                repo) for s in srcs
                    if os.path.normpath(s).startswith(repo)]
            for fut in concurrent.futures.as_completed(futs):
                rel, state, info = fut.result()
                counts[state] = counts.get(state, 0) + 1
                if state == "identical" and not args.verbose:
                    continue
                if state == "differs":
                    print("%s: differs in %s" % (rel, ", ".join(info[:12]) +
                          (" ..." if len(info) > 12 else "")))
                else:
                    print("%s: %s%s" % (rel, state,
                                        ("\n    " + info) if info else ""))
    print(", ".join("%d %s" % (v, k) for k, v in sorted(counts.items())))
    return 0 if set(counts) <= {"identical"} else 1


if __name__ == "__main__":
    sys.exit(main())
