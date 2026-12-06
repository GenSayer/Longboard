#!/usr/bin/env python3
"""Open a new block at a mixed declaration, for C89.

    wrapdecl.py FILE:LINE:COL...

For each position (as gcc's "ISO C90 forbids mixed declarations and code"
gives it), inserts "{ " before the declaration and " }" before the brace
that closes the enclosing block.  The declared names' scope is then
exactly what it was (from the declaration to the end of the block), so
this works for any declaration clex.py hoist-decls refuses: arrays,
several declarators, pointer-to-array types, static locals.  Nothing is
moved and no newline is added, so every line keeps its number.

Refuses a position inside a macro body (a line ending in a backslash
nearby) or with a preprocessor line between the declaration and the
block's end (an #if branch could hold the closing brace).  Several
positions in one block nest: they are applied from the last one back.
"""

import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clex  # noqa: E402


def match_close(code, op):
    depth = 0
    for i in range(op, len(code)):
        if code[i] == "{":
            depth += 1
        elif code[i] == "}":
            depth -= 1
            if depth == 0:
                return i
    return -1


def pp_balanced(code):
    """True when the preprocessor conditionals in code can't change which
    brace closes the block: every #if/#elif/#else branch that starts and
    ends in code has as many { as }, and code is not itself inside a branch
    that ends before the block does."""
    stack = []
    depth = 0
    for ln in code.split("\n"):
        s = ln.strip()
        if s.startswith("#"):
            d = s[1:].strip()
            if d.startswith(("else", "elif")):
                if not stack or stack[-1] != depth:
                    return False
                continue
            if d.startswith("if"):
                stack.append(depth)
            elif d.startswith("endif"):
                if not stack or stack.pop() != depth:
                    return False
            continue
        depth += ln.count("{") - ln.count("}")
    return not stack


def branch_end(code, p, cl):
    """When p is inside an #if branch that ends (#else/#elif/#endif) before
    cl with the braces since p balanced, the offset of the end of the last
    code line before that directive (where " }" can go); else None."""
    stack = []
    depth = 0
    pos = p
    last_code_end = None
    for ln in code[p:cl].split("\n"):
        s = ln.strip()
        if s.startswith("#"):
            d = s[1:].strip()
            if d.startswith("if"):
                stack.append(depth)
            elif d.startswith(("else", "elif", "endif")):
                if not stack:
                    if depth != 0 or last_code_end is None:
                        return None
                    return last_code_end
                if stack[-1] != depth:
                    return None
                if d.startswith("endif"):
                    stack.pop()
        else:
            depth += ln.count("{") - ln.count("}")
            if depth < 0:
                return None
            if s:
                last_code_end = pos + len(ln.rstrip())
        pos += len(ln) + 1
    return None


def offset(text, line, col):
    pos = 0
    for _ in range(line - 1):
        pos = text.index("\n", pos) + 1
    return pos + col - 1


def wrap(path, positions):
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    code = clex.code_mask(text)
    edits = []
    problems = []
    for line, col in positions:
        p = offset(text, line, col)
        ls = text.rfind("\n", 0, p) + 1
        le = text.find("\n", p)
        if text[ls:le].rstrip().endswith("\\") or \
                text[max(0, ls - 2):ls].strip() == "\\":
            problems.append("%s:%d: inside a macro body" % (path, line))
            continue
        # a function-like macro call: the declaration is in its body
        if re.match(r"[A-Za-z_]\w*\s*\(", code[p:p + 200]):
            problems.append("%s:%d: a macro call (the declaration is in "
                            "the macro's body)" % (path, line))
            continue
        op = clex.enclosing_brace(code, p)
        if op < 0:
            problems.append("%s:%d: no enclosing block" % (path, line))
            continue
        cl = match_close(code, op)
        if cl < 0:
            problems.append("%s:%d: unbalanced braces" % (path, line))
            continue
        if not pp_balanced(code[p:cl]):
            # the declaration sits in an #if branch that ends before the
            # block does: close the new block at the end of the branch
            be = branch_end(code, p, cl)
            if be is None:
                problems.append("%s:%d: braces unbalanced inside an #if, or "
                                "an #else, before the block's end"
                                % (path, line))
                continue
            edits.append((p, "{ "))
            edits.append((be, " }"))
            continue
        edits.append((p, "{ "))
        edits.append((cl, "} "))
    # apply from the end; at one offset, inserts keep their given order
    for pos, s in sorted(edits, key=lambda e: e[0], reverse=True):
        text = text[:pos] + s + text[pos:]
    if edits:
        with open(path, "w", encoding="latin-1", newline="") as f:
            f.write(text)
    return len(edits) // 2, problems


STMT_KEYWORDS = ("if", "for", "while", "do", "switch", "else", "return",
                 "case", "default", "goto")


def statement_end(code, s):
    """Offset just past the statement starting at s (after spaces): a
    braced block, or a simple statement up to its ';'.  None for compound
    statements without braces (if/for/while/... bodies), which this
    doesn't follow."""
    while s < len(code) and code[s] in " \t\r\n\\":
        s += 1
    if code[s] == "{":
        cl = match_close(code, s)
        return None if cl < 0 else cl + 1
    m = re.match(r"[A-Za-z_]\w*", code[s:])
    if m and m.group(0) in STMT_KEYWORDS:
        return None
    depth = 0
    for i in range(s, len(code)):
        c = code[i]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if depth < 0:
                return None
        elif c == ";" and depth == 0:
            return i + 1
    return None


def wrap_for(path, line, col):
    """for (T a = x, b = y; c; i) S  ->  { T a = x, b = y; for (; c; i) S }"""
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    code = clex.code_mask(text)
    p = offset(text, line, col)
    if not code.startswith("for", p):
        return "not at a 'for'"
    op = code.index("(", p)
    depth = 0
    cp = -1
    for i in range(op, len(code)):
        if code[i] == "(":
            depth += 1
        elif code[i] == ")":
            depth -= 1
            if depth == 0:
                cp = i
                break
    if cp < 0:
        return "unbalanced parentheses"
    semi = code.find(";", op)
    if semi < 0 or semi > cp:
        return "no ';' in the header"
    end = statement_end(code, cp + 1)
    if end is None:
        return "loop body is not a block or a simple statement"
    if "\n" in text[op:semi]:
        return "declaration spans lines"
    init = text[op + 1:semi]
    text = (text[:p] + "{ " + init.strip() + "; for (" + text[semi:end] +
            " }" + text[end:])
    with open(path, "w", encoding="latin-1", newline="") as f:
        f.write(text)
    return None


def main():
    args = sys.argv[1:]
    if args and args[0] == "--for":
        total = 0
        pos = []
        for a in args[1:]:
            path, line, col = a.rsplit(":", 2)
            pos.append((path, int(line), int(col)))
        # last first, so earlier columns on a line stay valid
        for path, line, col in sorted(pos, reverse=True):
            err = wrap_for(path, line, col)
            if err:
                print("REFUSED %s:%d: %s" % (path, line, err))
            else:
                total += 1
        print("total: %d" % total)
        return
    byfile = {}
    for a in args:
        path, line, col = a.rsplit(":", 2)
        byfile.setdefault(path, []).append((int(line), int(col)))
    total = 0
    for path, pos in byfile.items():
        n, problems = wrap(path, pos)
        for p in problems:
            print("REFUSED " + p)
        if n:
            print("%s: %d declarations wrapped" % (path, n))
        total += n
    print("total: %d" % total)


if __name__ == "__main__":
    main()
