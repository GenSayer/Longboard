#!/usr/bin/env python3
"""Rewrite NetSurf's NSLOG calls into the C89 form.

    NSLOG(cat, LEVEL, "fmt %d", x);   ->   NSLOG(cat, LEVEL, ("fmt %d", x));

Upstream's NSLOG is a GNU variadic macro (args...), which MSVC 4.x/6 and
C89 can't express.  With the message and its arguments in one
parenthesised group, utils/log.h's NSLOG takes exactly three arguments and
calls the logging function with the group as its argument list.

    nslog_wrap.py [--check] FILE...

Uses clex.py's lexer, so strings and comments are never mistaken for code.
Already-wrapped calls are left alone, so running it twice changes nothing.
Reports, and leaves unchanged, any call it can't handle safely: fewer than
three arguments, a # directive inside the call, or a call in a macro body
that forwards that macro's own variadic arguments.  NSLOG's own #define is
skipped.  --check changes no files and exits 1 if any would change.
"""

import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clex  # noqa: E402

CALL = re.compile(r"\bNSLOG\s*\(")


def matching(code, i):
    """Offset of the ')' matching the '(' at code[i], or -1."""
    depth = 0
    for j in range(i, len(code)):
        if code[j] == "(":
            depth += 1
        elif code[j] == ")":
            depth -= 1
            if depth == 0:
                return j
    return -1


def top_commas(code, start, end):
    out = []
    depth = 0
    for j in range(start, end):
        c = code[j]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == "," and depth == 0:
            out.append(j)
    return out


def in_define(code, pos):
    """Is pos inside a #define (on its line or a continued line)?"""
    ls = code.rfind("\n", 0, pos) + 1
    while True:
        if code[ls:].lstrip(" \t").startswith("#"):
            return True
        # previous line ends with a backslash: same logical line
        prev_end = ls - 1
        if prev_end <= 0:
            return False
        pls = code.rfind("\n", 0, prev_end) + 1
        if code[pls:prev_end].rstrip("\r").endswith("\\"):
            ls = pls
            continue
        return False


def wrap(text, path):
    code = clex.code_mask(text)
    edits = []
    problems = []
    for m in CALL.finditer(code):
        line = code.count("\n", 0, m.start()) + 1
        where = "%s:%d" % (path, line)
        ls = code.rfind("\n", 0, m.start()) + 1
        if re.match(r"[ \t]*#[ \t]*(define|undef)[ \t]+NSLOG\b", code[ls:]):
            continue    # NSLOG's own definition
        op = m.end() - 1
        cl = matching(code, op)
        if cl < 0:
            problems.append(where + ": no closing parenthesis")
            continue
        # a call in another macro's body is an ordinary call, unless that
        # macro forwards its own variadic arguments into it
        if in_define(code, m.start()) and \
                re.search(r"__VA_ARGS__|\.\.\.|##\s*\w+\s*$",
                          code[op:cl]):
            problems.append(where + ": forwards variadic macro arguments")
            continue
        if re.search(r"^[ \t]*#(?!#)", code[op:cl], re.M) and \
                not in_define(code, m.start()):
            problems.append(where + ": preprocessor directive inside the call")
            continue
        commas = top_commas(code, op + 1, cl)
        if len(commas) < 2:
            problems.append(where + ": fewer than three arguments")
            continue
        a3 = commas[1] + 1
        # skip leading whitespace of the message argument.  Test the real
        # text: code_mask blanks string literals to spaces, so the masked
        # copy can't tell a format string from whitespace.
        while a3 < cl and text[a3] in " \t\r\n" and \
                not (text[a3] == "\n" and False):
            a3 += 1
        # a comment between the comma and the message: leave as is
        if text[a3:a3 + 2] in ("/*", "//"):
            problems.append(where + ": comment before the message")
            continue
        if len(commas) == 2 and text[a3] == "(" and \
                matching(code, a3) == len(text[:cl].rstrip()) - 1:
            continue    # already wrapped
        # keep trailing whitespace before ')' outside the new group
        e = cl
        while e > a3 and text[e - 1] in " \t\r\n":
            e -= 1
        if code[e - 1] == " " and text[e - 1] not in " \t\r\n":
            # the argument list ends inside a string or comment as seen
            # from the masked copy; refuse rather than guess
            if text[e - 1] not in "\"')":
                problems.append(where + ": unusual end of arguments")
                continue
        edits.append((a3, e))
    for a, e in sorted(edits, reverse=True):
        text = text[:a] + "(" + text[a:e] + ")" + text[e:]
    return text, len(edits), problems


def main():
    args = sys.argv[1:]
    check = "--check" in args
    args = [a for a in args if a != "--check"]
    total = 0
    changed = 0
    for path in args:
        with open(path, encoding="latin-1", newline="") as f:
            text = f.read()
        new, n, problems = wrap(text, path)
        for p in problems:
            print("SKIPPED " + p)
        if n:
            total += n
            changed += 1
            if not check:
                with open(path, "w", encoding="latin-1", newline="") as f:
                    f.write(new)
    print("%d calls %s in %d files" % (total, "to wrap" if check else
                                         "wrapped", changed))
    return 1 if check and total else 0


if __name__ == "__main__":
    sys.exit(main())
