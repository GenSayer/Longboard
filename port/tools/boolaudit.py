#!/usr/bin/env python3
"""Find conversions to bool that the C89 bool shim gets wrong.

port/include/c89/stdbool.h makes bool an unsigned char (ns_bool), because
MSVC 4.x/6 have no _Bool.  The two behave the same for 0 and 1.  They
differ only where some other value is converted to bool: _Bool turns any
non-zero value (0.5, 2, 256, a pointer) into 1, while unsigned char
truncates it (0.5 -> 0, 256 -> 0, and 2 stays 2, so "a == b" between two
such flags can fail).  libsvgtiny's arc flags were one such case: float
parameters passed straight to bool arguments.

gcc's -Wconversion reports exactly these sites when bool is the shim's
unsigned char: it knows that a comparison or a logical operator yields 0
or 1 and stays quiet about those, and warns where the value could be
anything else.  This lints every source of the chosen components that
way and lists each conversion to ns_bool.  Fix a real one at the source
with "!= 0" (or "!!" for pointers).  One reviewed as harmless (the value
is known to be 0 or 1) goes in components.json "bool_audit_ok", keyed by
"file: source line" with the reason, so later runs stay quiet.

    boolaudit.py                 every ready component
    boolaudit.py -c libsvgtiny   one component (repeatable)
"""

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import c89lint  # noqa: E402

WARN_RE = re.compile(r"^(?P<file>[^:\n]+(?::[\\/][^:\n]*)?):(?P<line>\d+):"
                     r"(?P<col>\d+): warning: (?P<msg>conversion from "
                     r"'[^']+' to 'ns_bool'.*)$")


def audit_one(name, cfg, src):
    cmd = [a for a in c89lint.gcc_command(name, cfg, src)
           if a not in ("-pedantic",) and not a.startswith("-W")]
    cmd.insert(1, "-Wconversion")
    proc = subprocess.run(cmd, cwd=c89lint.ROOT, capture_output=True,
                          text=True, errors="replace")
    hits = []
    for line in proc.stderr.splitlines():
        m = WARN_RE.match(line)
        if m:
            f = m.group("file")
            if not os.path.isabs(f):
                f = os.path.join(c89lint.ROOT, f)
            hits.append((os.path.normpath(f), int(m.group("line")),
                         m.group("msg")))
    return hits


def source_line(path, line):
    try:
        with open(path, encoding="latin-1") as f:
            for i, text in enumerate(f, 1):
                if i == line:
                    return " ".join(text.split())
    except OSError:
        pass
    return ""


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-c", "--component", action="append")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 4)
    args = ap.parse_args()
    cfg = c89lint.load_config()
    names = args.component or [n for n, c in cfg.items() if c.get("ready")]

    jobs = [(n, s) for n in names for s in c89lint.component_sources(cfg[n])]
    seen = set()
    found = []
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        futs = [pool.submit(audit_one, n, cfg, s) for n, s in jobs]
        for fut in concurrent.futures.as_completed(futs):
            for path, line, msg in fut.result():
                if (path, line) in seen:
                    continue
                seen.add((path, line))
                owner = c89lint.owner_of(path, cfg)
                if owner not in cfg:
                    continue    # system headers
                rel = os.path.relpath(path, c89lint.ROOT).replace(os.sep, "/")
                text = source_line(path, line)
                if "%s: %s" % (rel, text) in cfg[owner].get("bool_audit_ok",
                                                            {}):
                    continue
                found.append((rel, line, msg, text))
    for rel, line, msg, text in sorted(found):
        print("%s:%d: %s\n    %s" % (rel, line, msg, text))
    print("%d translation units, %d conversions to bool to review"
          % (len(jobs), len(found)))
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
