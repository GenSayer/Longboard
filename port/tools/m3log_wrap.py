#!/usr/bin/env python3
"""Rewrite wasm3's variadic logging and error macro calls into the C89 form.

    m3log(compile, "fmt %d", x);         ->  m3log(compile, ("fmt %d", x));
    ErrorModule(r, mod, "fmt %s", s)     ->  ErrorModule(r, mod, ("fmt %s", s))

Upstream's m3log, m3log_<category>, d_m3Log, ErrorRuntime, ErrorModule and
ErrorCompile are variadic macros, which MSVC 4.x/6 and C89 can't express.
With the format and its arguments in one parenthesised group each macro
takes a fixed number of arguments; m3_core.h's definitions pass the group
on as an argument list (printf ARGS, m3ErrorMsg ARGS).

    m3log_wrap.py [--check] FILE...

Works like nslog_wrap.py (and shares its helpers): clex.py's lexer keeps
strings and comments out of the way, wrapped calls are left alone, the
macros' own #defines and calls that forward __VA_ARGS__ are skipped, and
anything unusual is reported and left unchanged.  --check changes no files
and exits 1 if any would change.
"""

import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import clex  # noqa: E402
from nslog_wrap import matching, top_commas, in_define  # noqa: E402

# macro name pattern -> number of leading arguments kept outside the group
MACROS = [
    (r"m3log(?:_[a-z]+)?", 1),
    (r"m3logln_[a-z]+", 1),
    (r"d_m3Log", 1),
    (r"Error(?:Runtime|Module|Compile)", 2),
]
CALL = re.compile(r"\b(" + "|".join(m for m, _ in MACROS) + r")\s*\(")


def keep_count(name):
    for pat, n in MACROS:
        if re.fullmatch(pat, name):
            return n
    return None


def wrap(text, path):
    code = clex.code_mask(text)
    edits = []
    problems = []
    for m in CALL.finditer(code):
        name = m.group(1)
        keep = keep_count(name)
        line = code.count("\n", 0, m.start()) + 1
        where = "%s:%d" % (path, line)
        ls = code.rfind("\n", 0, m.start()) + 1
        if re.match(r"[ \t]*#[ \t]*(define|undef)[ \t]+" + name + r"\b",
                    code[ls:]):
            continue    # the macro's own definition
        op = m.end() - 1
        cl = matching(code, op)
        if cl < 0:
            problems.append(where + ": no closing parenthesis")
            continue
        if in_define(code, m.start()) and \
                re.search(r"__VA_ARGS__|\.\.\.", code[op:cl]):
            problems.append(where + ": forwards variadic macro arguments")
            continue
        if re.search(r"^[ \t]*#(?!#)", code[op:cl], re.M) and \
                not in_define(code, m.start()):
            problems.append(where + ": preprocessor directive inside the call")
            continue
        commas = top_commas(code, op + 1, cl)
        if len(commas) < keep:
            problems.append(where + ": too few arguments")
            continue
        a = commas[keep - 1] + 1
        while a < cl and text[a] in " \t\r\n":
            a += 1
        if text[a:a + 2] in ("/*", "//"):
            problems.append(where + ": comment before the message")
            continue
        e = cl
        while e > a and text[e - 1] in " \t\r\n":
            e -= 1
        if len(commas) == keep and text[a] == "(" and \
                matching(code, a) == e - 1:
            continue    # already wrapped
        edits.append((a, e))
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
