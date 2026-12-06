#!/usr/bin/env python3
"""Lexer-aware fixes for C sources that gcc cannot count or fix itself.

    clex.py count FILE...              print every // comment as file:line
    clex.py fix-comments FILE...       rewrite // comments as /* */ in place
    clex.py fix-enum-commas FILE...    drop the comma after an enum's last
                                       enumerator, in place
    clex.py hoist-for-decls FILE...    move "for (T x = ...)" declarations
                                       to the top of the enclosing block
    clex.py hoist-decls [--drop-const] FILE:LINE:COL...
                                       move declarations that follow
                                       statements (positions as gcc's
                                       -Wdeclaration-after-statement gives
                                       them) to the top of their block

hoist-decls turns "T x = init;" into "T x;" at the top of the block and
"x = init;" where it was, so evaluation order is unchanged.  It refuses:
  - several declarators, arrays, and const/static/extern declarations
    (with --drop-const, a const local is hoisted without its top-level
    const),
  - a name the block already mentions before the declaration (it may
    refer to an outer variable the move would shadow).

hoist-for-decls declares the loop variable at the start of the innermost
enclosing { } block and leaves "for (x = ...)" behind.  That widens the
variable's scope from the loop to the block, so it refuses (and reports)
rather than guess when:
  - the loop declares more than one variable ("int i = 0, j = 0"),
  - the loop sits in a macro body (a line splice on the way),
  - two loops in one block declare the same name with different types.
Two loops in one block with the same name and type share one declaration.
A clash with a variable the block already declares shows up as a
redefinition when the file is compiled; c89lint.py counts those.

gcc -pedantic reports a C++ comment only once per file, so c89lint.py uses
count_line_comments() from here for the real number.

fix-enum-commas looks for "enum [tag] {" and removes a comma that has only
whitespace, comments and preprocessor-free text between it and the closing
brace.  It does not look inside macros that build enums, and it leaves an
enum alone if a # directive sits between the last comma and the brace,
because which enumerator comes last then depends on the configuration.

The scanner understands string and character literals (with escapes),
block comments and line splices, so "http://" in a string or // inside a
/* */ comment is left alone.  A // comment whose text contains */ gets it
broken up as "* /"; a // comment continued onto the next line with a
trailing backslash is converted with the continuation dropped and a
warning, since that is almost always an accident.
"""

import re
import sys


def line_comments(text):
    """Yield (start, end) offsets of each // comment, end excluding the
    newline."""
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"' or c == "'":
            q = c
            i += 1
            while i < n and text[i] != q and text[i] != "\n":
                if text[i] == "\\":
                    i += 1
                i += 1
            i += 1
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
        elif text.startswith("//", i):
            j = i + 2
            while j < n:
                if text[j] == "\n":
                    # a line splice continues the comment
                    k = j - 1
                    if k >= 0 and text[k] == "\r":
                        k -= 1
                    if k >= 0 and text[k] == "\\":
                        j += 1
                        continue
                    break
                j += 1
            end = j
            if end > i and text[end - 1] == "\r":
                end -= 1
            yield i, end
            i = j
        else:
            i += 1


def count_line_comments(path):
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    out = []
    for start, _ in line_comments(text):
        out.append(text.count("\n", 0, start) + 1)
    return out


def fix_comments(path):
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    pieces = []
    last = 0
    changed = 0
    for start, end in line_comments(text):
        body = text[start + 2:end]
        if "\\\n" in body or "\\\r\n" in body:
            sys.stderr.write("%s:%d: // comment continued with a backslash; "
                             "continuation dropped\n"
                             % (path, text.count("\n", 0, start) + 1))
            body = body.replace("\\\r\n", " ").replace("\\\n", " ")
        body = body.replace("*/", "* /").rstrip()
        pieces.append(text[last:start])
        pieces.append("/*%s */" % body if body else "/* */")
        last = end
        changed += 1
    if changed:
        pieces.append(text[last:])
        with open(path, "w", encoding="latin-1", newline="") as f:
            f.write("".join(pieces))
    return changed


def code_mask(text):
    """A copy of text with comments and string/char literals blanked to
    spaces (newlines kept), so offsets match and plain searches over the
    result only see code."""
    out = list(text)
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"' or c == "'":
            q = c
            j = i + 1
            while j < n and text[j] != q and text[j] != "\n":
                if text[j] == "\\":
                    j += 1
                j += 1
            for k in range(i, min(j + 1, n)):
                if out[k] != "\n":
                    out[k] = " "
            i = j + 1
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            for k in range(i, j):
                if out[k] != "\n":
                    out[k] = " "
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            for k in range(i, j):
                out[k] = " "
            i = j
        else:
            i += 1
    return "".join(out)


ENUM_RE = re.compile(r"\benum\b(\s+[A-Za-z_]\w*)?\s*\{")


def enum_trailing_commas(text):
    """Offsets of each comma that directly precedes an enum's closing
    brace (ignoring whitespace and comments)."""
    code = code_mask(text)
    found = []
    for m in ENUM_RE.finditer(code):
        close = code.find("}", m.end())
        if close < 0:
            continue
        j = close - 1
        while j > m.end() and code[j].isspace():
            j -= 1
        if code[j] != ",":
            continue
        between = code[j + 1:close]
        if "#" in between:
            continue
        # A # directive anywhere in the enum makes "last" configuration
        # dependent; only fix when the last enumerator line is plain.
        line_start = code.rfind("\n", 0, j) + 1
        if code[line_start:j].lstrip().startswith("#"):
            continue
        found.append(j)
    return found


def fix_enum_commas(path):
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    offsets = enum_trailing_commas(text)
    if not offsets:
        return 0
    chars = list(text)
    for j in offsets:
        # Keep column alignment of any trailing comment.
        chars[j] = " " if j + 1 < len(chars) and chars[j + 1] in " \t" \
            else ""
    text = "".join(chars)
    with open(path, "w", encoding="latin-1", newline="") as f:
        f.write(text)
    return len(offsets)


FOR_DECL_RE = re.compile(
    r"\bfor\s*\(\s*"
    r"(?P<decl>(?P<type>[A-Za-z_][\w \t\*]*?[\s\*])(?P<name>[A-Za-z_]\w*))"
    r"\s*=")
NOT_TYPES = {"return", "sizeof", "case", "goto", "else"}


def hoist_for_decls(path):
    """Returns (edits made, list of refusals)."""
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    code = code_mask(text)
    nl = "\r\n" if "\r\n" in text else "\n"

    def line_of(off):
        return text.count("\n", 0, off) + 1

    def refuse(off, why):
        refusals.append("%s:%d: %s" % (path, line_of(off), why))

    refusals = []
    edits = []          # (offset, delete_len, insert_text)
    per_block = {}      # block '{' offset -> {name: decl}
    for m in FOR_DECL_RE.finditer(code):
        decl = re.sub(r"\s+", " ", text[m.start("decl"):m.end("decl")]).strip()
        type_ = m.group("type").strip()
        name = m.group("name")
        first = type_.split()[0].strip("*")
        if first in NOT_TYPES or not type_:
            continue
        # one declarator only: no comma at depth 0 before the first ';'
        semi = code.find(";", m.end())
        depth = 0
        multi = False
        for c in code[m.end():semi]:
            if c in "([{":
                depth += 1
            elif c in ")]}":
                depth -= 1
            elif c == "," and depth == 0:
                multi = True
        if multi:
            refuse(m.start(), "several declarators in one for")
            continue
        # innermost enclosing block
        depth = 0
        j = m.start() - 1
        while j >= 0:
            if code[j] == "}":
                depth += 1
            elif code[j] == "{":
                if depth == 0:
                    break
                depth -= 1
            j -= 1
        if j < 0:
            refuse(m.start(), "no enclosing block")
            continue
        span = text[j:m.start()]
        if "\\\n" in span or "\\\r\n" in span or \
                text[m.start():semi].count("\\\n"):
            refuse(m.start(), "inside a macro body")
            continue
        names = per_block.setdefault(j, {})
        if name in names and names[name] != decl:
            refuse(m.start(), "%s declared as both '%s' and '%s' in one "
                   "block" % (name, names[name], decl))
            continue
        # for (T x = ...) -> for (x = ...)
        edits.append((m.start("decl"), m.end("type") - m.start("decl"), ""))
        if name not in names:
            names[name] = decl
            # indent of the first line after the brace
            k = text.find("\n", j) + 1
            after = text[k:]
            indent = after[:len(after) - len(after.lstrip(" \t"))]
            edits.append((k, 0, indent + decl + ";" + nl))

    if not edits:
        return 0, refusals
    for off, dlen, ins in sorted(edits, key=lambda e: e[0], reverse=True):
        text = text[:off] + ins + text[off + dlen:]
    with open(path, "w", encoding="latin-1", newline="") as f:
        f.write(text)
    return sum(1 for e in edits if e[2] == ""), refusals


def enclosing_brace(code, pos):
    """Offset of the '{' opening the innermost block around pos, or -1."""
    depth = 0
    j = pos - 1
    while j >= 0:
        if code[j] == "}":
            depth += 1
        elif code[j] == "{":
            if depth == 0:
                return j
            depth -= 1
        j -= 1
    return -1


DECL_RE = re.compile(
    r"(?P<type>(?:(?:unsigned|signed|struct|union|enum|const|volatile)\s+)*"
    r"[A-Za-z_]\w*(?:\s*\*+\s*|\s+)(?:\*+\s*)?(?:const\s+)?)"
    r"(?P<name>[A-Za-z_]\w*)\s*(?P<rest>=|;|\[)")


def hoist_decls(path, positions, drop_const=False):
    """positions: list of (line, col), 1-based.  Returns (n, refusals).

    drop_const: hoist a const local too, by dropping its top-level const
    ("const T x = v;" -> "T x;" ... "x = v;").  Pointer-to-const parts are
    kept.  The code generated is the same; only the compiler's check that
    x is never reassigned is lost."""
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    code = code_mask(text)
    nl = "\r\n" if "\r\n" in text else "\n"
    starts = [0]
    for i, c in enumerate(text):
        if c == "\n":
            starts.append(i + 1)

    refusals = []
    edits = []
    inserted = {}
    for line, col in positions:
        off = starts[line - 1] + col - 1
        where = "%s:%d" % (path, line)
        # gcc's column points into the declaration; parse from the start of
        # the statement, just after the previous ; { or }
        j = off
        while j > 0 and code[j - 1] not in ";{}":
            j -= 1
        while True:
            while j < len(code) and code[j].isspace():
                j += 1
            if j < len(code) and code[j] == "#":
                # a preprocessor line between statement and declaration
                j = code.find("\n", j)
                j = len(code) if j < 0 else j
                continue
            break
        off = j
        semi_end = code.find(";", off)
        whole = code[off:semi_end + 1] if semi_end >= 0 else ""
        # "T *a, *b;" with no initializers moves as a unit
        # a leading const qualifies what the pointers point to, so
        # "const char *a, *b;" can move; "*const" or a const non-pointer
        # cannot (and needs an initializer anyway)
        mm = re.match(r"(const\s+)?((?:struct|union|enum)\s+)?[A-Za-z_]\w*\s*"
                      r"((?:\**\s*[A-Za-z_]\w*\s*,\s*)+\**\s*[A-Za-z_]\w*)\s*;$",
                      whole)
        if mm and "=" not in whole and "[" not in whole and \
                not re.search(r"\b(static|extern)\b", whole) and \
                not re.search(r"\*\s*const\b", whole) and \
                (not mm.group(1) or "*" in mm.group(3)):
            names = re.findall(r"([A-Za-z_]\w*)\s*(?:,|$)", mm.group(3))
            brace = enclosing_brace(code, off)
            clash = [n for n in names
                     if re.search(r"\b%s\b" % re.escape(n), code[brace:off])]
            if brace >= 0 and not clash:
                k = text.find("\n", brace) + 1
                after = text[k:]
                indent = after[:len(after) - len(after.lstrip(" \t"))]
                edits.append((off, semi_end + 1 - off, ""))
                edits.append((k, 0, indent + re.sub(r"\s+", " ",
                              text[off:semi_end + 1]) + nl))
                continue
        m = DECL_RE.match(code, off)
        if not m:
            refusals.append(where + ": not a simple declaration")
            continue
        type_ = re.sub(r"\s+", " ", text[m.start("type"):m.end("type")]).strip()
        name = m.group("name")
        if m.group("rest") == "[":
            refusals.append(where + ": array declaration")
            continue
        # const before the last '*' is a pointer to const, which can be
        # assigned; a const after it (or with no '*') cannot
        after_star = type_.rsplit("*", 1)[1] if "*" in type_ else type_
        if drop_const and re.search(r"\bconst\b", after_star) and \
                not re.search(r"\b(static|extern|register)\b", type_):
            head = type_.rsplit("*", 1)[0] + "*" if "*" in type_ else ""
            tail = re.sub(r"\s+", " ",
                          re.sub(r"\bconst\b", "", after_star)).strip()
            type_ = (head + (" " + tail if tail else "")).strip()
            after_star = tail
        if re.search(r"\b(static|extern|register)\b", type_) or \
                re.search(r"\bconst\b", after_star) or \
                type_.split()[0] in ("return", "goto", "case", "else"):
            refusals.append(where + ": %s declaration" % type_)
            continue
        semi = off
        depth = 0
        multi = False
        while semi < len(code):
            c = code[semi]
            if c in "([{":
                depth += 1
            elif c in ")]}":
                depth -= 1
            elif c == "," and depth == 0:
                multi = True
            elif c == ";" and depth == 0:
                break
            semi += 1
        if multi:
            refusals.append(where + ": several declarators")
            continue
        if m.group("rest") == "=" and \
                code[m.end():].lstrip().startswith("{"):
            # "T x = { 0 };": a constant zero initializer has no side
            # effects and nothing reads x before it, so the whole
            # declaration can move to the top of the block unchanged
            # (desig.py --auto leaves these behind)
            if re.match(r"\s*\{\s*0\s*\}\s*$", code[m.end():semi]):
                brace = enclosing_brace(code, off)
                if brace < 0 or re.search(r"\b%s\b" % re.escape(name),
                                          code[brace:off]):
                    refusals.append(where + ": '%s' already appears earlier "
                                    "in the block" % name)
                    continue
                if name in inserted.get(brace, ()):
                    refusals.append(where + ": '%s' declared twice in one "
                                    "block" % name)
                    continue
                inserted.setdefault(brace, set()).add(name)
                decl = re.sub(r"\s+", " ", text[off:semi + 1])
                edits.append((off, semi + 1 - off, ""))
                k = text.find("\n", brace) + 1
                after = text[k:]
                indent = after[:len(after) - len(after.lstrip(" \t"))]
                edits.append((k, 0, indent + decl + nl))
                continue
            refusals.append(where + ": brace initializer (can't become an "
                            "assignment)")
            continue
        brace = enclosing_brace(code, off)
        if brace < 0:
            refusals.append(where + ": no enclosing block")
            continue
        if re.search(r"\b%s\b" % re.escape(name), code[brace:off]):
            refusals.append(where + ": '%s' already appears earlier in the "
                            "block" % name)
            continue
        if name in inserted.get(brace, ()):
            refusals.append(where + ": '%s' declared twice in one block"
                            % name)
            continue
        inserted.setdefault(brace, set()).add(name)
        decl = "%s%s;" % (type_ if type_.endswith("*") else type_ + " ",
                          name)
        if m.group("rest") == "=":
            # "T x = init;" -> "x = init;"
            edits.append((m.start("type"), m.start("name") - m.start("type"),
                          ""))
        else:
            # "T x;" -> nothing (keep the line's other text)
            edits.append((m.start("type"), semi + 1 - m.start("type"), ""))
        k = text.find("\n", brace) + 1
        after = text[k:]
        indent = after[:len(after) - len(after.lstrip(" \t"))]
        edits.append((k, 0, indent + decl + nl))

    if not edits:
        return 0, refusals
    for off, dlen, ins in sorted(edits, key=lambda e: e[0], reverse=True):
        text = text[:off] + ins + text[off + dlen:]
    with open(path, "w", encoding="latin-1", newline="") as f:
        f.write(text)
    return len(edits) // 2, refusals


def strip_added_trailing_space(path, before):
    """Undo whitespace the comma removal left at line ends."""
    with open(path, encoding="latin-1", newline="") as f:
        text = f.read()
    lines = text.split("\n")
    old = before.split("\n")
    if len(lines) != len(old):
        return
    for i, (a, b) in enumerate(zip(lines, old)):
        if a != b:
            cr = a.endswith("\r")
            core = a[:-1] if cr else a
            lines[i] = core.rstrip(" \t") + ("\r" if cr else "")
    with open(path, "w", encoding="latin-1", newline="") as f:
        f.write("\n".join(lines))


def main():
    cmds = ("count", "fix-comments", "fix-enum-commas", "hoist-for-decls",
            "hoist-decls")
    if len(sys.argv) < 3 or sys.argv[1] not in cmds:
        sys.exit(__doc__)
    total = 0
    if sys.argv[1] == "hoist-decls":
        by_file = {}
        args = sys.argv[2:]
        drop_const = "--drop-const" in args
        args = [a for a in args if a != "--drop-const"]
        for arg in args:
            p, line, col = arg.rsplit(":", 2)
            by_file.setdefault(p, []).append((int(line), int(col)))
        for p, pos in by_file.items():
            n, refusals = hoist_decls(p, pos, drop_const)
            for r in refusals:
                print("REFUSED " + r)
            print("%s: %d declarations hoisted" % (p, n))
            total += n
        print("total: %d" % total)
        return 0
    for path in sys.argv[2:]:
        if sys.argv[1] == "count":
            for line in count_line_comments(path):
                print("%s:%d" % (path, line))
                total += 1
        elif sys.argv[1] == "hoist-for-decls":
            n, refusals = hoist_for_decls(path)
            for r in refusals:
                print("REFUSED " + r)
            if n:
                print("%s: %d loop declarations hoisted" % (path, n))
            total += n
        elif sys.argv[1] == "fix-comments":
            n = fix_comments(path)
            if n:
                print("%s: %d comments converted" % (path, n))
            total += n
        else:
            with open(path, encoding="latin-1", newline="") as f:
                before = f.read()
            n = fix_enum_commas(path)
            if n:
                strip_added_trailing_space(path, before)
                print("%s: %d enum commas removed" % (path, n))
            total += n
    print("total: %d" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main())
