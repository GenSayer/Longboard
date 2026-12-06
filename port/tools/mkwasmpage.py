#!/usr/bin/env python3
"""Puts an assembled module into a test page: the page's template holds the
line `var WASM = null;`, which becomes the module's bytes.

    mkwasmpage.py MODULE.wasm PAGE.html

Used for port/test/wasm_legacy_eh.html and wasm_simd_test.html; assemble
their .wat files with WABT's wat2wasm under a WASI build of the wasm3 CLI.
"""
import re
import sys

wasm = open(sys.argv[1], 'rb').read()
page = sys.argv[2]
html = open(page, encoding='ascii').read()
rows = []
for i in range(0, len(wasm), 24):
    rows.append(','.join(str(b) for b in wasm[i:i + 24]))
data = 'var WASM = new Uint8Array([\n' + ',\n'.join(rows) + ']);'
html, n = re.subn(r'var WASM = (null|new Uint8Array\(\[[^\]]*\]\));', lambda m: data, html, count=1)
if n != 1:
    sys.exit('no "var WASM = null;" line in ' + page)
open(page, 'w', encoding='ascii', newline='\n').write(html)
print(page, len(wasm), 'bytes')
