#!/usr/bin/env python3
"""Rewrite C99 designated initializers as C89 positional ones.

    desig.py [--check] -c COMPONENT FILE...

For each initializer list that uses designators,

    static const content_handler h = { .create = f, .destroy = g };
    static const int16_t mins[N] = { [TZ_B] = 60, [TZ_A] = 0 };

it finds the target type (a struct or typedef in the file or in the
component's include directories, or an enum for array indices) and writes
every member or element in order, with the ones the designators skipped
as 0 (or { 0 } for an aggregate), each marked with a comment:

    static const content_handler h = {
            /* .create = */ f, /* .data_complete = */ 0, ... };

That is exactly what the designated form meant, so the object code is the
same; port/tools/objcmp.py checks it.

It refuses, and reports, what it can't do exactly: a designator naming a
union member other than the first, nested designators (.a.b =), an index
it can't evaluate, non-constant values in an automatic variable's
initializer (C89 needs those as assignments), and any type it can't find.
"""

import argparse
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import c89lint  # noqa: E402
import clex  # noqa: E402

IDENT = r"[A-Za-z_]\w*"


class Refuse(Exception):
    pass


def match_close(code, i, open_c="{", close_c="}"):
    depth = 0
    for j in range(i, len(code)):
        if code[j] == open_c:
            depth += 1
        elif code[j] == close_c:
            depth -= 1
            if depth == 0:
                return j
    return -1


def split_top(code, start, end):
    """Top-level comma-separated pieces of code[start:end] as (s, e)."""
    out = []
    depth = 0
    s = start
    for j in range(start, end):
        c = code[j]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == "," and depth == 0:
            out.append((s, j))
            s = j + 1
    out.append((s, end))
    return [(a, b) for a, b in out if code[a:b].strip()]


# ---- type information -------------------------------------------------

class Types:
    def __init__(self, files):
        self.structs = {}   # "struct tag" or typedef name -> member list
        self.unions = set()
        self.typedefs = {}  # typedef name -> "struct tag" (or same)
        self.enums = {}     # enumerator -> value
        self.aggregate_members = {}
        for f in files:
            try:
                with open(f, encoding="latin-1") as fh:
                    text = fh.read()
            except OSError:
                continue
            self.scan(clex.code_mask(text))

    def scan(self, code):
        for m in re.finditer(r"\b(typedef\s+)?(struct|union)\s*(%s)?\s*\{"
                             % IDENT, code):
            op = m.end() - 1
            cl = match_close(code, op)
            if cl < 0:
                continue
            kind, tag = m.group(2), m.group(3)
            members, aggs = self.members(code[op + 1:cl])
            names = []
            if tag:
                names.append("%s %s" % (kind, tag))
            if m.group(1):
                after = re.match(r"\s*(%s)\s*;" % IDENT, code[cl + 1:])
                if after:
                    names.append(after.group(1))
            for n in names:
                self.structs.setdefault(n, (members, aggs))
                if kind == "union":
                    self.unions.add(n)
        for m in re.finditer(r"\btypedef\s+(struct|union)\s+(%s)\s+(%s)\s*;"
                             % (IDENT, IDENT), code):
            self.typedefs[m.group(3)] = "%s %s" % (m.group(1), m.group(2))
        for m in re.finditer(r"\benum\s*(%s)?\s*\{" % IDENT, code):
            op = m.end() - 1
            cl = match_close(code, op)
            if cl < 0:
                continue
            val = 0
            ok = True
            for a, b in split_top(code, op + 1, cl):
                item = code[a:b].strip()
                if not item or item.startswith("#"):
                    continue
                em = re.match(r"(%s)\s*(?:=\s*(.+))?$" % IDENT, item, re.S)
                if not em:
                    ok = False
                    break
                if em.group(2) is not None:
                    v = self.evaluate(em.group(2))
                    if v is None:
                        ok = False
                        break
                    val = v
                if ok:
                    self.enums.setdefault(em.group(1), val)
                val += 1

    def evaluate(self, expr):
        expr = expr.strip()
        expr = re.sub(r"\b(%s)\b" % IDENT,
                      lambda m: str(self.enums[m.group(1)])
                      if m.group(1) in self.enums else m.group(1), expr)
        if not re.match(r"^[\d\s()+\-*/<|&x a-fA-FuUlL]+$", expr):
            return None
        expr = re.sub(r"(\d)[uUlL]+\b", r"\1", expr)
        try:
            return int(eval(expr, {"__builtins__": {}}))  # noqa: S307
        except Exception:
            return None

    @staticmethod
    def members(body):
        """Member names in order, and which are aggregates."""
        names = []
        aggs = set()
        # blank nested braces so their ';' don't split members
        depth = 0
        flat = []
        for c in body:
            if c == "{":
                depth += 1
                flat.append(" ")
                continue
            if c == "}":
                depth -= 1
                flat.append(" ")
                continue
            flat.append(c if depth == 0 else " ")
        flat = "".join(flat)
        for decl in flat.split(";"):
            decl = decl.strip()
            if not decl or decl.startswith("#"):
                continue
            # dav1d's ALIGN(type name[N], align) member wrapper
            am = re.match(r"ALIGN\s*\((.*),\s*\w+\s*\)$", decl, re.S)
            if am:
                decl = am.group(1).strip()
            agg_type = re.match(r"(?:const\s+)?(struct|union)\b", decl) and \
                "*" not in decl
            # function pointers: type (*name)(args)
            # only the first (outermost) one: a callback in the parameter
            # list, as in schedule(int t, void (*callback)(void *), ...),
            # is not a member
            fp = re.search(r"\(\s*\*\s*(%s)\s*\)\s*\(" % IDENT, decl)
            if fp:
                names.append(fp.group(1))
                continue
            decl = re.sub(r"\([^()]*\)", "", decl)  # attribute junk
            # split declarators: drop the base type
            parts = [p.strip() for p in decl.split(",")]
            first = re.match(r"(.*?)(\**\s*%s\s*(\[[^\]]*\])*\s*(:\s*\w+)?)$"
                             % IDENT, parts[0], re.S)
            if not first:
                continue
            decls = [first.group(2)] + parts[1:]
            for d in decls:
                dm = re.search(r"(%s)\s*(\[[^\]]*\])*\s*(:\s*\w+)?$" % IDENT,
                               d)
                if dm:
                    n = dm.group(1)
                    names.append(n)
                    if dm.group(2) or (agg_type and "*" not in d):
                        aggs.add(n)
        return names, aggs

    def lookup(self, typename):
        typename = re.sub(r"\b(const|volatile|static)\b", "", typename)
        typename = " ".join(typename.split())
        t = self.typedefs.get(typename, typename)
        if t in self.structs:
            return t, self.structs[t]
        if typename in self.structs:
            return typename, self.structs[typename]
        raise Refuse("type '%s' not found" % typename)


# ---- rewriting ---------------------------------------------------------

def is_designated(code, op, cl):
    for a, b in split_top(code, op + 1, cl):
        if re.match(r"\s*(\.%s|\[[^\]]+\])\s*=" % IDENT, code[a:b]):
            return True
    return False


def rewrite_list(text, code, op, cl, typename, types, element=False):
    """Positional text for the initializer list text[op:cl+1] of
    typename (a struct, or 'array:' + element type)."""
    pieces = split_top(code, op + 1, cl)
    if typename.startswith("array:"):
        etype = typename[6:]
        slots = {}
        nxt = 0
        for a, b in pieces:
            # no trailing \s*: in the masked copy a string literal is
            # spaces, and it would be swallowed with the whitespace
            pm = re.match(r"\s*\[([^\]]+)\]\s*=", code[a:b])
            if pm:
                idx = types.evaluate(code[a + pm.start(1):a + pm.end(1)])
                if idx is None:
                    raise Refuse("index '%s'" % pm.group(1))
                vs = a + pm.end()
                name = pm.group(1).strip()
            else:
                idx = nxt
                vs = a
                name = None
            if idx in slots:
                raise Refuse("index %d given twice" % idx)
            slots[idx] = (vs, b, name)
            nxt = idx + 1
        out = []
        for i in range(max(slots) + 1 if slots else 0):
            if i in slots:
                vs, b, name = slots[i]
                val = sub_value(text, code, vs, b, etype, types)
                out.append(("/* [%s] */ " % name if name else "") + val)
            else:
                out.append("/* [%d] */ %s" % (i, zero_for(etype, types)))
        return out
    real, (members, aggs) = types.lookup(typename)
    is_union = real in types.unions
    given = {}
    pos = 0
    for a, b in pieces:
        fm = re.match(r"\s*\.(%s)\s*=" % IDENT, code[a:b])
        if fm:
            name = fm.group(1)
            if name not in members:
                raise Refuse("member '%s' not in %s" % (name, real))
            pos = members.index(name)
            vs = a + fm.end()
            if re.match(r"\s*[.\[]", code[vs:b]):
                raise Refuse("nested designator")
        else:
            if re.match(r"\s*\.%s\s*\." % IDENT, code[a:b]):
                raise Refuse("nested designator")
            vs = a
        if pos >= len(members):
            raise Refuse("too many values for %s" % real)
        if pos in given:
            raise Refuse("member '%s' given twice" % members[pos])
        given[pos] = (vs, b)
        pos += 1
    if is_union and set(given) - {0}:
        raise Refuse("union %s initialised through a member other than "
                     "its first" % real)
    out = []
    last = max(given) if given else -1
    for i in range(last + 1):
        name = members[i]
        if i in given:
            vs, b = given[i]
            val = sub_value(text, code, vs, b, member_type(real, name, types),
                            types)
        else:
            val = "{ 0 }" if name in aggs else "0"
        out.append("/* .%s = */ %s" % (name, val))
    return out


def member_type(struct, name, types):
    """The type of a member, when it is needed for a nested designated
    initializer; found again by scanning the struct text lazily."""
    return types.member_types.get((struct, name))


def zero_for(etype, types):
    if etype is None:
        return "0"
    if etype.startswith("array:"):
        return "{ 0 }"
    try:
        types.lookup(etype)
        return "{ 0 }"
    except Refuse:
        return "0"


def sub_value(text, code, vs, b, vtype, types):
    """A member's value: plain text, or a nested braced list rewritten
    when it is itself designated."""
    stripped_s = vs
    while stripped_s < b and text[stripped_s] in " \t\r\n":
        stripped_s += 1
    if stripped_s < b and code[stripped_s] == "{":
        ncl = match_close(code, stripped_s)
        if ncl >= 0 and ncl < b and is_designated(code, stripped_s, ncl):
            if vtype is None:
                raise Refuse("nested designated list of unknown type")
            items = rewrite_list(text, code, stripped_s, ncl, vtype, types)
            return "{ " + ", ".join(items) + " }"
    return " ".join(text[vs:b].split()) if "\n" not in text[vs:b].strip() \
        else text[vs:b].strip()


DECL_RE = re.compile(
    r"((?:\b(?:static|const|extern|volatile)\s+)*)"
    r"((?:struct|union)\s+%s|%s)\s+\**\s*(?:const\s+)?(%s)\s*"
    r"((?:\[[^\]]*\]\s*)+)?\s*=\s*$"
    % (IDENT, IDENT, IDENT))


def collect_member_types(types, files):
    """(struct, member) -> type for members that are structs or arrays of
    them, so nested designated lists can be resolved."""
    types.member_types = {}
    for f in files:
        try:
            with open(f, encoding="latin-1") as fh:
                code = clex.code_mask(fh.read())
        except OSError:
            continue
        for m in re.finditer(r"\b(?:typedef\s+)?(struct|union)\s*(%s)?\s*\{"
                             % IDENT, code):
            op = m.end() - 1
            cl = match_close(code, op)
            if cl < 0 or not m.group(2):
                continue
            owners = ["%s %s" % (m.group(1), m.group(2))]
            after = re.match(r"\s*(%s)\s*;" % IDENT, code[cl + 1:])
            if after:
                owners.append(after.group(1))
            body = code[op + 1:cl]
            # dav1d's ALIGN(type name[N], align); members
            body = re.sub(r"\bALIGN\s*\(([^;]*?),\s*\w+\s*\)\s*;", r"\1;",
                          body)
            for dm in re.finditer(r"(?:^|(?<=;))\s*(?:const\s+)?((?:struct|union)"
                                  r"\s+%s|%s)\s+(%s)\s*((?:\[[^\]]*\]\s*)+)?;"
                                  % (IDENT, IDENT, IDENT), body):
                t = dm.group(1)
                if dm.group(3):
                    t = "array:" * dm.group(3).count("[") + t
                for owner in owners:
                    types.member_types[(owner, dm.group(2))] = t


def layout(items, indent, newlines):
    """The positional list over exactly as many lines as the original, so
    every later line keeps its number: __LINE__ reaches the code through
    NSLOG and assert, and objcmp.py can then show the code unchanged."""
    if newlines == 0:
        return "{ " + ", ".join(items) + " }"
    rows = newlines - 1
    if rows == 0:
        return "{ " + ", ".join(items) + ",\n" + indent + "}"
    groups = [[] for _ in range(rows)]
    per = -(-len(items) // rows) if items else 0
    for i, it in enumerate(items):
        groups[min(i // per, rows - 1) if per else 0].append(it)
    lines = ["%s\t%s," % (indent, ", ".join(g)) if g else "" for g in groups]
    return "{\n" + "\n".join(lines) + "\n" + indent + "}"


def assignments(text, code, op, cl, target, tname, types, owner=None):
    """[(piece start, piece end, 'target.x = value;' text)] for the list
    text[op:cl+1] assigned to target, recursing into nested designated
    lists."""
    out = []
    pieces = split_top(code, op + 1, cl)
    members = None
    pos = 0
    for a, b in pieces:
        fm = re.match(r"\s*\.(%s)\s*=" % IDENT, code[a:b])
        im = re.match(r"\s*\[([^\]]+)\]\s*=", code[a:b])
        if fm:
            lhs = "%s.%s" % (target, fm.group(1))
            vs = a + fm.end()
            sub = types.member_types.get((types.lookup(tname)[0],
                                          fm.group(1))) \
                if not tname.startswith("array:") else None
            if members is None and not tname.startswith("array:"):
                members = types.lookup(tname)[1][0]
            if members is not None and fm.group(1) in members:
                pos = members.index(fm.group(1)) + 1
        elif im:
            lhs = "%s[%s]" % (target, im.group(1).strip())
            vs = a + im.end()
            sub = tname[6:] if tname.startswith("array:") else None
            idx = types.evaluate(im.group(1))
            pos = (idx + 1) if idx is not None else pos
        else:
            if tname.startswith("array:"):
                lhs = "%s[%d]" % (target, pos)
                sub = tname[6:]
            else:
                if members is None:
                    members = types.lookup(tname)[1][0]
                if pos >= len(members):
                    raise Refuse("too many values for %s" % tname)
                lhs = "%s.%s" % (target, members[pos])
                sub = types.member_types.get((types.lookup(tname)[0],
                                              members[pos]))
            vs = a
            pos += 1
        s = vs
        while s < b and text[s] in " \t\r\n":
            s += 1
        if s < b and text[s] == "{":
            ncl = match_close(code, s)
            if ncl < 0 or ncl >= b:
                raise Refuse("unbalanced braces")
            if not is_designated(code, s, ncl):
                if sub is None:
                    raise Refuse("braced value of unknown type for %s" % lhs)
            if sub is None:
                raise Refuse("nested list of unknown type for %s" % lhs)
            for na, nb, ntext in assignments(text, code, s, ncl, lhs, sub,
                                             types, owner or (a, b)):
                out.append((na, nb, ntext))
            continue
        value = text[vs:b].strip()
        oa, ob = owner or (a, b)
        out.append((oa, ob, "%s = %s;" % (lhs, value)))
    return out


def auto_edit(text, code, m, op, cl, quals, typename, name, arr, types):
    """Replacement (start, end, text) turning an automatic variable's
    initializer list into '= { 0 };' plus assignments in place, each on
    the line its value was on."""
    semi = cl + 1
    while semi < len(code) and code[semi] in " \t\r\n":
        semi += 1
    if semi >= len(code) or code[semi] != ";":
        raise Refuse("several declarators")
    if arr is not None and not arr.strip("[] \t"):
        raise Refuse("array of unstated size")
    tname = ("array:" * arr.count("[") + typename) if arr else typename
    items = assignments(text, code, op, cl, name, tname, types)
    out = ["{ 0 };"]
    last_end = op + 1
    done = set()
    for a, b, ntext in items:
        if (a, b) not in done:
            done.add((a, b))
            piece = text[a:b]
            lead = piece[:len(piece) - len(piece.lstrip())]
            out.append(lead)
        else:
            out.append(" ")
        out.append(ntext)
        last_end = b
    # what followed the last value: keep only its line breaks
    out.append(re.sub(r"[^\n]", "", text[last_end:semi]))
    return op, semi + 1, "".join(out)


def process(path, types, check, auto=False, flagged=()):
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    code = clex.code_mask(text)
    starts = [0]
    for i, c in enumerate(text):
        if c == "\n":
            starts.append(i + 1)
    flag_offs = [starts[l - 1] + c - 1 for l, c in flagged
                 if 0 < l <= len(starts)]
    edits = []
    visited = []
    problems = []
    for m in re.finditer(r"=\s*\{", code):
        op = m.end() - 1
        cl = match_close(code, op)
        if cl < 0:
            continue
        designated = is_designated(code, op, cl)
        is_flagged = any(op <= o <= cl for o in flag_offs)
        if not designated and not (auto and is_flagged):
            continue
        # skip lists nested inside one already visited (done, or refused, there)
        if any(a < op < b for a, b in visited):
            continue
        visited.append((op, cl))
        line = text.count("\n", 0, op) + 1
        ls = code.rfind(";", 0, m.start())
        ls = max(ls, code.rfind("{", 0, m.start()), code.rfind("}", 0,
                                                                m.start()))
        head = code[ls + 1:m.start() + 1]
        head = re.sub(r"\s+", " ", head.replace("=", "= ").strip()) + " "
        dhead = re.sub(r"\s+", " ", code[ls + 1:m.start() + 1])
        # dav1d: "const T ALIGN(name[N][M], 8) ="
        dhead = re.sub(r"\bALIGN\s*\((.*),\s*\w+\s*\)\s*=\s*$", r"\1 =",
                       dhead)
        dm = DECL_RE.search(dhead)
        if not dm:
            problems.append("%s:%d: can't tell the declared type" %
                            (path, line))
            continue
        quals, typename, name, arr = dm.groups()
        tname = ("array:" * arr.count("[") + typename) if arr else typename
        brace_depth = code.count("{", 0, op) - code.count("}", 0, op)
        if brace_depth > 0 and "static" not in quals:
            if not auto:
                problems.append("%s:%d: '%s' is automatic; C89 needs "
                                "constant values, use --auto"
                                % (path, line, name))
                continue
            try:
                a, b, body = auto_edit(text, code, m, op, cl, quals,
                                       typename, name, arr, types)
            except Refuse as e:
                problems.append("%s:%d: %s: %s" % (path, line, name, e))
                continue
            # a const object can't be assigned: drop its const (same code)
            if re.search(r"\bconst\b", quals or ""):
                qs = ls + 1 + re.search(r"\bconst\b",
                                        code[ls + 1:m.start()]).start()
                edits.append((qs, qs + len("const "), ""))
            edits.append((a, b, body))
            continue
        if not designated:
            continue
        try:
            items = rewrite_list(text, code, op, cl, tname, types)
        except Refuse as e:
            problems.append("%s:%d: %s: %s" % (path, line, name, e))
            continue
        indent = re.match(r"[ \t]*", text[text.rfind("\n", 0, op) + 1:]) \
            .group(0)
        edits.append((op, cl + 1, layout(items, indent,
                                         text[op:cl + 1].count("\n"))))
    for a, b, body in sorted(edits, reverse=True):
        text = text[:a] + body + text[b:]
    if edits and not check:
        with open(path, "w", encoding="latin-1", newline="") as f:
            f.write(text)
    return len(edits), problems


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-c", "--component", required=True)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--auto", action="store_true",
                    help="also convert automatic variables' designated "
                    "lists, and their positional lists that c89lint "
                    "flagged as non-constant (--lint-json), into "
                    "'= { 0 };' plus assignments")
    ap.add_argument("--lint-json", help="c89lint.py --json output, for "
                    "the nonconst-init positions")
    ap.add_argument("files", nargs="+")
    args = ap.parse_args()
    cfg = c89lint.load_config()
    headers = []
    for d in c89lint.include_dirs(args.component, cfg):
        headers += glob.glob(os.path.join(d, "**", "*.h"), recursive=True)
    nonconst = []
    if args.lint_json:
        import json
        with open(args.lint_json) as f:
            det = json.load(f)["detail"].get(args.component, [])
        nonconst = [(os.path.join(c89lint.ROOT, f), l, c, cat, msg)
                    for f, l, c, cat, msg in det if cat == "nonconst-init"]
    total = 0
    # headers once; each file's own types on top of a copy
    base = Types(headers)
    collect_member_types(base, headers)
    for path in args.files:
        types = Types([])
        types.structs = dict(base.structs)
        types.unions = set(base.unions)
        types.typedefs = dict(base.typedefs)
        types.enums = dict(base.enums)
        file_types = Types([path])
        types.structs.update(file_types.structs)
        types.unions |= file_types.unions
        types.typedefs.update(file_types.typedefs)
        types.enums.update(file_types.enums)
        collect_member_types(file_types, [path])
        types.member_types = dict(base.member_types)
        types.member_types.update(file_types.member_types)
        flagged = []
        for f, line, col, cat, msg in nonconst:
            if os.path.normcase(os.path.abspath(f)) == \
                    os.path.normcase(os.path.abspath(path)):
                flagged.append((line, col))
        n, problems = process(path, types, args.check, args.auto, flagged)
        total += n
        for p in problems:
            print("REFUSED " + p)
        if n:
            print("%s: %d initializers %s" % (path, n,
                                              "to convert" if args.check
                                              else "converted"))
    print("total: %d" % total)


if __name__ == "__main__":
    sys.exit(main())
