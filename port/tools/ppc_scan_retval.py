"""Find the MSVC 4.1 PPC bug that lost every native setter: after a call that
returns a 64-bit value in r3:r4, the compiler moves it to a register pair with
`mr r4,r3` first, so the high half (the JSValue tag) is gone.

 usage: ppc_scan_retval.py DIR_WITH_EXE_AND_MAP SOURCE_ROOT

Reports `mr r4,r3` or `mr r3,r4` within 8 instructions of a call to a function
that the QuickJS sources declare as returning a 64-bit value, when r4 hasn't
been read first.  Calls to other functions return int, where this is harmless.
"""
import os
import re
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ppcdis

MR_R4_R3 = 0x60640000
MR_R3_R4 = 0x60830000
E, SRC = sys.argv[1], sys.argv[2]
img = ppcdis.Image(os.path.join(E, 'longboard.exe'), os.path.join(E, 'longboard.map'))

pat = re.compile(r'^(?:(?:static|inline|JS_EXTERN|force_inline|no_inline)\s+)*'
                 r'(?:JSValue|JSValueConst|uint64_t|int64_t)\s+(\w+)\s*\(', re.M)
ret64 = set()
for top in ('thirdparty/quickjs', 'core/netsurf/content/handlers/javascript/quickjs'):
    for dp, _, fs in os.walk(os.path.join(SRC, top)):
        for f in fs:
            if f.endswith(('.c', '.h')):
                ret64 |= set(pat.findall(open(os.path.join(dp, f), errors='replace').read()))


def reads_r4(y):
    o, d, a, b = y >> 26, (y >> 21) & 31, (y >> 16) & 31, (y >> 11) & 31
    if o in (24, 36, 38, 44) and d == 4:    # ori rA,r4 / stw / stb / sth
        return True
    if a == 4 and o != 24:
        return True
    return o == 31 and 4 in (b, d)


start, size = img.text()
found = 0
for a in range(start, start + size, 4):
    w = img.word(a)
    if w is None or w >> 26 != 18 or w & 3 != 1:
        continue
    li = w & 0x3fffffc
    if li & 0x2000000:
        li -= 0x4000000
    callee = img.owner(a + li)
    if callee[0] != a + li or callee[1].lstrip('.') not in ret64:
        continue
    seen = []
    for i in range(1, 9):
        x = img.word(a + 4 * i)
        if x is None or x >> 26 in (16, 18, 19):
            break
        if x == MR_R3_R4 or (x == MR_R4_R3 and not any(reads_r4(y) for y in seen)):
            print('%08x %s after %s' % (a + 4 * i, img.owner(a)[1], callee[1]))
            found += 1
            break
        if x == MR_R4_R3:
            break
        seen.append(x)
print('%d found' % found)
