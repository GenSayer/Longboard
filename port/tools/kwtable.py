#!/usr/bin/env python3
"""Stand-in for gperf: turns a .gperf keyword file into strict C89.

    kwtable.py INPUT.gperf OUTPUT.c
    kwtable.py --test INPUT.gperf GENERATED.c DRIVER.c

Instead of a perfect hash, the output is a table sorted by key and a
binary search over it, which needs nothing from the build host and stays
small for the few hundred keys NetSurf's libraries look up.  It produces
what callers of gperf --struct-type output rely on:

    static const struct S *LOOKUP(const char *str, size_t len);

returning the entry whose key is exactly those len bytes, or NULL.  As
with gperf, str need not be NUL-terminated.  The lookup is static, as the
upstream makefiles make it with sed.  The table is a file-scope static
array named "wordlist" (or %define word-array-name), as gperf's is under
%global-table.

The subset of gperf input this understands is the one the libraries use:
the %{ %} code block (copied through), "struct S;" or a struct
definition, the keyword lines "key, rest-of-initializer", and these
declarations:

    %struct-type  %ignore-case  %language=ANSI-C
    %define lookup-function-name NAME   %define hash-function-name NAME
    %define slot-name NAME   %define word-array-name NAME

%compare-strncmp, %compare-lengths, %readonly-tables, %global-table and
%switch only tune gperf's own output, so they are accepted and ignored:
matching here is always exact-length, and the table is always const.  Any
other declaration stops the generator rather than being guessed at.

--test writes a C driver that looks up every key (and its case variants)
and a set of near misses, for the generated file to be compiled and run
against.
"""

import argparse
import re
import sys

ACCEPTED_FLAGS = {
    "struct-type", "ignore-case", "compare-strncmp", "compare-lengths",
    "readonly-tables", "global-table",
}
ACCEPTED_VALUES = {"language", "switch"}
ACCEPTED_DEFINES = {
    "lookup-function-name", "hash-function-name", "slot-name",
    "word-array-name",
}


class GperfError(Exception):
    pass


def parse(path):
    with open(path, encoding="latin-1") as f:
        lines = f.read().splitlines()

    opts = {"flags": set(), "defines": {}, "code": [], "struct": None,
            "keys": [], "tail": []}
    section = 0
    in_code = False
    for n, raw in enumerate(lines, 1):
        line = raw.rstrip()
        if section == 0 and not in_code and line == "%{":
            in_code = True
            continue
        if in_code:
            if line == "%}":
                in_code = False
            else:
                opts["code"].append(raw)
            continue
        if line == "%%":
            section += 1
            continue

        if section == 0:
            if not line or line.startswith("/*") or line.startswith(" *") \
                    or line.startswith("*/") or line.startswith(" */"):
                continue
            if line.startswith("%define "):
                parts = line.split(None, 2)
                if len(parts) != 3 or parts[1] not in ACCEPTED_DEFINES:
                    raise GperfError("%s:%d: unsupported %s" % (path, n, line))
                opts["defines"][parts[1]] = parts[2].strip()
            elif line.startswith("%"):
                m = re.match(r"%([\w-]+)(?:=(\S+))?$", line)
                if not m:
                    raise GperfError("%s:%d: cannot parse %s" % (path, n, line))
                name, value = m.group(1), m.group(2)
                if value is None and name in ACCEPTED_FLAGS:
                    opts["flags"].add(name)
                elif value is not None and name in ACCEPTED_VALUES:
                    if name == "language" and value != "ANSI-C":
                        raise GperfError("%s:%d: only ANSI-C output" % (path, n))
                else:
                    raise GperfError("%s:%d: unsupported %s" % (path, n, line))
            elif line.startswith("struct "):
                m = re.match(r"struct\s+(\w+)\s*;?", line)
                if not m:
                    raise GperfError("%s:%d: cannot parse %s" % (path, n, line))
                opts["struct"] = m.group(1)
                if "{" in line:
                    raise GperfError("%s:%d: inline struct definitions are "
                                     "not supported" % (path, n))
            else:
                raise GperfError("%s:%d: unexpected %r" % (path, n, line))
        elif section == 1:
            if not line or line.lstrip().startswith("#"):
                continue
            key, rest = split_keyword(line, path, n)
            opts["keys"].append((key, rest, n))
        else:
            opts["tail"].append(raw)

    if "struct-type" not in opts["flags"] or not opts["struct"]:
        raise GperfError("%s: only %%struct-type input is supported" % path)
    if "lookup-function-name" not in opts["defines"]:
        opts["defines"]["lookup-function-name"] = "in_word_set"
    if not opts["keys"]:
        raise GperfError("%s: no keywords" % path)

    seen = {}
    for key, _, n in opts["keys"]:
        folded = fold(key, opts)
        if folded in seen:
            raise GperfError("%s:%d: duplicate key %r (line %d)"
                             % (path, n, key, seen[folded]))
        seen[folded] = n
    return opts


def split_keyword(line, path, n):
    s = line.lstrip()
    if s.startswith('"'):
        m = re.match(r'"((?:[^"\\]|\\.)*)"', s)
        if not m:
            raise GperfError("%s:%d: bad quoted key" % (path, n))
        key = bytes(m.group(1), "latin-1").decode("unicode_escape")
        rest = s[m.end():]
    else:
        m = re.match(r"([^,\s]+)", s)
        key = m.group(1)
        rest = s[m.end():]
    rest = rest.strip()
    if rest.startswith(","):
        rest = rest[1:].strip()
    elif rest:
        raise GperfError("%s:%d: expected ',' after key" % (path, n))
    return key, rest


def fold(key, opts):
    """Sort and compare key: ASCII-lowercased under %ignore-case, as in
    gperf."""
    b = key.encode("latin-1")
    if "ignore-case" in opts["flags"]:
        b = bytes(c + 32 if 65 <= c <= 90 else c for c in b)
    return b


def c_string(key):
    out = []
    for ch in key.encode("latin-1"):
        if ch in (0x22, 0x5C):
            out.append("\\" + chr(ch))
        elif 32 <= ch < 127:
            out.append(chr(ch))
        else:
            out.append("\\%03o" % ch)
    return '"' + "".join(out) + '"'


def generate(src, opts):
    struct = opts["struct"]
    lookup = opts["defines"]["lookup-function-name"]
    # gperf's default name; with %global-table callers use it directly
    # (libhubbub's element_type_to_name walks it).  Unlike gperf's, this
    # array has no empty hash slots, only the keywords.
    words = opts["defines"].get("word-array-name", "wordlist")
    icase = "ignore-case" in opts["flags"]
    keys = sorted(opts["keys"], key=lambda k: fold(k[0], opts))

    w = []
    w.append("/* Generated by port/tools/kwtable.py from %s." % src)
    w.append(" * Do not edit; edit the .gperf file and re-run "
             "port/tools/gensrc.py.")
    w.append(" *")
    w.append(" * A sorted table and a binary search, in place of gperf's "
             "perfect hash,")
    w.append(" * so the legacy-Windows build needs no gperf.  Keys match "
             "exactly by")
    w.append(" * length%s; str need not be NUL-terminated. */"
             % (", ignoring ASCII case" if icase else ""))
    w.append("")
    w.extend(opts["code"])
    w.append("")
    w.append("static const struct %s %s[] = {" % (struct, words))
    for i, (key, rest, _) in enumerate(keys):
        fields = c_string(key) + (", " + rest if rest else "")
        w.append("\t{ %s }%s" % (fields, "," if i < len(keys) - 1 else ""))
    w.append("};")
    w.append("")
    w.append("static int %s_compare(const char *str, size_t len, "
             "const char *key)" % lookup)
    w.append("{")
    w.append("\tsize_t i;")
    w.append("")
    w.append("\tfor (i = 0; i < len; i++) {")
    w.append("\t\tint a = (unsigned char)str[i];")
    w.append("\t\tint b = (unsigned char)key[i];")
    w.append("")
    w.append("\t\tif (b == 0)")
    w.append("\t\t\treturn 1;\t/* key is a prefix of str */")
    if icase:
        w.append("\t\tif (a >= 'A' && a <= 'Z')")
        w.append("\t\t\ta += 'a' - 'A';")
        w.append("\t\tif (b >= 'A' && b <= 'Z')")
        w.append("\t\t\tb += 'a' - 'A';")
    w.append("\t\tif (a != b)")
    w.append("\t\t\treturn a - b;")
    w.append("\t}")
    w.append("\treturn key[len] == 0 ? 0 : -1;\t/* str is a prefix of key */")
    w.append("}")
    w.append("")
    w.append("static const struct %s *" % struct)
    w.append("%s(const char *str, size_t len)" % lookup)
    w.append("{")
    w.append("\tsize_t lo = 0;")
    w.append("\tsize_t hi = sizeof(%s) / sizeof(%s[0]);" % (words, words))
    w.append("")
    w.append("\twhile (lo < hi) {")
    w.append("\t\tsize_t mid = lo + (hi - lo) / 2;")
    w.append("\t\tint c = %s_compare(str, len, %s[mid].%s);"
             % (lookup, words, opts["defines"].get("slot-name", "name")))
    w.append("")
    w.append("\t\tif (c == 0)")
    w.append("\t\t\treturn &%s[mid];" % words)
    w.append("\t\tif (c < 0)")
    w.append("\t\t\thi = mid;")
    w.append("\t\telse")
    w.append("\t\t\tlo = mid + 1;")
    w.append("\t}")
    w.append("\treturn NULL;")
    w.append("}")
    if opts["tail"]:
        w.append("")
        w.extend(opts["tail"])
    return "\n".join(w) + "\n"


def case_variants(key):
    return {key, key.upper(), key.lower(), key[:1].upper() + key[1:]}


def generate_test(src, generated, opts):
    """A driver that #includes the generated file and checks it."""
    lookup = opts["defines"]["lookup-function-name"]
    slot = opts["defines"].get("slot-name", "name")
    icase = "ignore-case" in opts["flags"]
    keys = [k for k, _, _ in opts["keys"]]
    folded = {fold(k, opts) for k in keys}

    hits = []
    misses = set()
    for k in keys:
        for v in sorted(case_variants(k)):
            if v == k or icase:
                hits.append((v, k))
            elif fold(v, opts) not in folded:
                misses.add(v)
        for m in (k[:-1], k + "x", k + " ", "x" + k, k + "\0"):
            if fold(m, opts) not in folded:
                misses.add(m)
    misses.update(["", "\x7f", "\xff" * 3])
    misses = sorted(m for m in misses if fold(m, opts) not in folded)

    w = ["/* Test driver generated by kwtable.py --test from %s */" % src,
         "#include <stdio.h>",
         '#include "%s"' % generated.replace("\\", "/"),
         "",
         "struct hit { const char *str; size_t len; const char *want; };",
         "static const struct hit hits[] = {"]
    for v, k in hits:
        w.append("\t{ %s, %d, %s }," % (c_string(v), len(v.encode("latin-1")),
                                         c_string(k)))
    w.append("\t{ NULL, 0, NULL }")
    w.append("};")
    w.append("struct miss { const char *str; size_t len; };")
    w.append("static const struct miss misses[] = {")
    for m in misses:
        w.append("\t{ %s, %d }," % (c_string(m), len(m.encode("latin-1"))))
    w.append("\t{ NULL, 0 }")
    w.append("};")
    w.append("""
int main(void)
{
	int fail = 0, n = 0;
	size_t i;
	/* a key followed by more text, as callers pass a slice of a buffer */
	static const char slice[] = "%(first)sXYZ";

	for (i = 0; hits[i].str != NULL; i++, n++) {
		const struct %(struct)s *e = %(lookup)s(hits[i].str, hits[i].len);
		if (e == NULL || strcmp(e->%(slot)s, hits[i].want) != 0) {
			printf("FAIL hit: [%%s]\\n", hits[i].str);
			fail++;
		}
	}
	for (i = 0; misses[i].str != NULL; i++, n++) {
		if (%(lookup)s(misses[i].str, misses[i].len) != NULL) {
			printf("FAIL miss: [%%s] (len %%u)\\n", misses[i].str,
					(unsigned)misses[i].len);
			fail++;
		}
	}
	n++;
	if (%(lookup)s(slice, sizeof(slice) - 4) == NULL) {
		printf("FAIL: unterminated slice\\n");
		fail++;
	}
	printf("%%d checks, %%d failures\\n", n, fail);
	return fail != 0;
}""" % {"first": c_string(keys[0])[1:-1], "struct": opts["struct"],
        "lookup": lookup, "slot": slot})
    return "\n".join(w) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--test", action="store_true")
    ap.add_argument("input")
    ap.add_argument("output")
    ap.add_argument("driver", nargs="?")
    args = ap.parse_args()

    try:
        opts = parse(args.input)
    except GperfError as e:
        sys.exit("kwtable: %s" % e)

    name = args.input.replace("\\", "/").split("/")
    src = "/".join(name[-3:]) if len(name) >= 3 else args.input
    if args.test:
        if not args.driver:
            sys.exit("kwtable: --test needs a driver output path")
        with open(args.driver, "w", newline="\n") as f:
            f.write(generate_test(src, args.output, opts))
        return 0
    with open(args.output, "w", newline="\n") as f:
        f.write(generate(src, opts))
    return 0


if __name__ == "__main__":
    sys.exit(main())
