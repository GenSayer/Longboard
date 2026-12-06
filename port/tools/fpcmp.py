#!/usr/bin/env python3
"""List the floating-point comparisons in gcc tree dumps, for the MSVC
4.x/6 NaN audit.

MSVC 4.x and 6 get x87 comparisons with a NaN operand wrong (NaN < x and
NaN == x come out true, NaN != NaN false), so every comparison a NaN can
reach needs a NaN-safe helper (ns_dlt and friends in ns_c89.h, or the
library's own wrapper such as quickjs's JS_D* or libsvgtiny's SVGT_*).
This lists the candidates; whether a NaN can reach each one is for a
person to decide.

Use the SSA dump, which declares the type of every temporary, so a
comparison of a struct member (point_a->r <= point_b->r) is found too:

    gcc -O0 <the component's flags> -fdump-tree-ssa-lineno -c FILE.c
    fpcmp.py *.ssa          -> file:line  function  "a OP b"

It also catches plain literals (0.0), gcc's copies of variables
(val.2018_12) and SSA names (x_5).  Expect some noise: an int that shares
its name with a double elsewhere in the same function is reported too.
"""
import re
import sys

FUNC = re.compile(r"^(?P<ret>[\w ,*()]+?)\b(?P<name>\w+) \(.*\)\s*$")
DECL = re.compile(r"^\s+(?:long )?(double|float) \*?([\w.]+);")
STMT = re.compile(r"^\s+\[(?P<loc>[^\]]+?):(?P<line>\d+):\d+\] (?P<body>.*)$")
OPND = r"([\w.$<>]+|-?\d[\w.+-]*)"
CMPOPS = r"(<|<=|>|>=|==|!=|unlt|unle|ungt|unge|uneq|ltgt|ord|unord)"
CMP = re.compile(OPND + " " + CMPOPS + " " + OPND)
FLOATLIT = re.compile(r"^-?(\d+\.\d*(e[+-]?\d+)?|\d+e[+-]?\d+|Inf|Nan)$")
ASSIGN = re.compile(r"^(?P<lhs>[\w.]+) = (?P<rhs>.*?);?$")
LOC = re.compile(r"\[[^\]]*\] ")
CALL = re.compile(r"^(\w+) \(")

def base(n):
    n = re.sub(r"\.\d+(_\d+)?$", "", n)      # val.2018_12 -> val
    if not n.startswith("_"):
        n = re.sub(r"_\d+$", "", n)            # x_5 -> x
    return n

lines_by_path = {}
fpfuncs = set()
for path in sys.argv[1:]:
    ls = open(path, errors="replace").read().splitlines()
    lines_by_path[path] = ls
    for line in ls:
        if not line.startswith(" ") and "(" in line and not line.startswith("{"):
            m = FUNC.match(line.rstrip())
            if m and re.search(r"\b(double|float)\s*$", m.group("ret")):
                fpfuncs.add(m.group("name"))

def is_fp(tok, fp):
    return FLOATLIT.match(tok) is not None or base(tok) in fp or tok in fp

seen = set()
for path, ls in lines_by_path.items():
    func = None
    fp = set()
    for line in ls:
        if not line.startswith(" ") and "(" in line and not line.startswith("{"):
            m = FUNC.match(line.rstrip())
            if m:
                func = m.group("name")
                fp = set()
                params = line[line.index("(") + 1:line.rindex(")")]
                for p in params.split(","):
                    pm = re.match(r"\s*(?:const\s+)?(?:long\s+)?(double|float)\s+(\w+)\s*$", p)
                    if pm:
                        fp.add(pm.group(2))
            continue
        d = DECL.match(line)
        if d:
            fp.add(base(d.group(2)))
            continue
        s = STMT.match(line)
        if not s:
            continue
        body = LOC.sub("", s.group("body"))
        for a, op, b in CMP.findall(body):
            if is_fp(a, fp) or is_fp(b, fp):
                key = (s.group("loc").split("/")[-1], int(s.group("line")), a, op, b)
                if key[:2] in seen:
                    continue
                seen.add(key[:2])
                print("%s:%d\t%s\t%s %s %s" % (key[0], key[1], func, a, op, b))
        am = ASSIGN.match(body)
        if am and not CMP.search(am.group("rhs")):
            lhs, rhs = am.group("lhs"), am.group("rhs")
            cm = re.match(r"^\((\w[\w ]*)\) ", rhs)
            if cm:
                if cm.group(1) in ("double", "float", "long double"):
                    fp.add(base(lhs))
                continue
            c = CALL.match(rhs)
            if c:
                if c.group(1) in fpfuncs:
                    fp.add(base(lhs))
                continue
            toks = re.findall(OPND, rhs)
            if any(is_fp(t, fp) for t in toks):
                fp.add(base(lhs))
