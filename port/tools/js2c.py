#!/usr/bin/env python3
"""Turns a JS file into a C header holding it as string constants.

    js2c.py IN.js OUT.h NAME

Comment-only lines and leading tabs are dropped.  One literal per line, as
MSVC 4 limits the length of a single literal.  The text is split into
NAME_0, NAME_1, ... of at most CHUNK bytes each, listed in NAME_parts (NULL
ended), because MSVC 6 runs out of compiler heap (C1076) on one string of
about 35 KB; the user joins the parts.
"""
import sys

CHUNK = 16000


def main():
    src, out, name = sys.argv[1:4]
    lines = []
    in_comment = False
    for line in open(src, encoding="ascii"):
        text = line.strip()
        if in_comment:
            in_comment = "*/" not in text
            continue
        if text.startswith("/*"):
            in_comment = "*/" not in text
            continue
        if text:
            lines.append(text)

    chunks = [[]]
    size = 0
    for text in lines:
        if size + len(text) + 1 > CHUNK and chunks[-1]:
            chunks.append([])
            size = 0
        chunks[-1].append(text)
        size += len(text) + 1

    with open(out, "w", encoding="ascii", newline="\n") as f:
        f.write("/* Generated from %s by port/tools/js2c.py.  Don't edit. */\n"
                % src.replace("\\", "/").split("/")[-1])
        for i, chunk in enumerate(chunks):
            f.write("static const char %s_%d[] =\n" % (name, i))
            for text in chunk:
                text = text.replace("\\", "\\\\").replace('"', '\\"')
                f.write('"%s\\n"\n' % text)
            f.write(";\n")
        f.write("static const char *const %s_parts[] = {\n" % name)
        for i in range(len(chunks)):
            f.write("\t%s_%d,\n" % (name, i))
        f.write("\tNULL\n};\n")


main()
