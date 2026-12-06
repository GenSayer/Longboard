"""Tiny little-endian PowerPC disassembler for NT PE images, plus map lookup.
   import ppcdis; img = ppcdis.Image(exe, map); img.dis(addr, count)"""
import bisect
import re
import struct

X31 = {0: 'cmp', 32: 'cmpl', 8: 'subfc', 10: 'addc', 11: 'mulhwu', 19: 'mfcr', 20: 'lwarx',
       23: 'lwzx', 24: 'slw', 26: 'cntlzw', 28: 'and', 40: 'subf', 60: 'andc', 75: 'mulhw',
       87: 'lbzx', 104: 'neg', 124: 'nor', 136: 'subfe', 138: 'adde', 144: 'mtcrf',
       151: 'stwx', 200: 'subfze', 202: 'addze', 215: 'stbx', 232: 'subfme', 234: 'addme',
       235: 'mullw', 266: 'add', 279: 'lhzx', 316: 'xor', 339: 'mfspr', 343: 'lhax',
       407: 'sthx', 444: 'or', 459: 'divwu', 467: 'mtspr', 476: 'nand', 491: 'divw',
       535: 'lfsx', 536: 'srw', 599: 'lfdx', 663: 'stfsx', 727: 'stfdx', 792: 'sraw',
       824: 'srawi', 922: 'extsh', 954: 'extsb', 598: 'sync', 150: 'stwcx'}
DFORM = {32: 'lwz', 33: 'lwzu', 34: 'lbz', 35: 'lbzu', 36: 'stw', 37: 'stwu', 38: 'stb',
         39: 'stbu', 40: 'lhz', 41: 'lhzu', 42: 'lha', 43: 'lhau', 44: 'sth', 45: 'sthu',
         46: 'lmw', 47: 'stmw', 48: 'lfs', 49: 'lfsu', 50: 'lfd', 51: 'lfdu', 52: 'stfs',
         53: 'stfsu', 54: 'stfd', 55: 'stfdu'}
FLOAT = {48: 1, 49: 1, 50: 1, 51: 1, 52: 1, 53: 1, 54: 1, 55: 1}


def sx16(v):
    return v - 0x10000 if v & 0x8000 else v


def dis1(w, pc):
    op = w >> 26
    d = (w >> 21) & 31
    a = (w >> 16) & 31
    b = (w >> 11) & 31
    imm = w & 0xffff
    s = sx16(imm)
    rc = '.' if w & 1 else ''
    if op == 14:
        return 'li r%d,%d' % (d, s) if a == 0 else 'addi r%d,r%d,%d' % (d, a, s)
    if op == 15:
        return 'lis r%d,0x%x' % (d, imm) if a == 0 else 'addis r%d,r%d,0x%x' % (d, a, imm)
    if op == 7:
        return 'mulli r%d,r%d,%d' % (d, a, s)
    if op == 8:
        return 'subfic r%d,r%d,%d' % (d, a, s)
    if op == 10:
        return 'cmpli cr%d,r%d,0x%x' % (d >> 2, a, imm)
    if op == 11:
        return 'cmpi cr%d,r%d,%d' % (d >> 2, a, s)
    if op == 12:
        return 'addic r%d,r%d,%d' % (d, a, s)
    if op == 13:
        return 'addic. r%d,r%d,%d' % (d, a, s)
    if op == 16:
        bd = w & 0xfffc
        bd = bd - 0x10000 if bd & 0x8000 else bd
        t = pc + bd if not (w & 2) else bd
        return 'bc%s %d,%d,0x%x' % ('l' if w & 1 else '', d, a, t)
    if op == 18:
        li = w & 0x3fffffc
        li = li - 0x4000000 if li & 0x2000000 else li
        t = pc + li if not (w & 2) else li
        return 'b%s 0x%x' % ('l' if w & 1 else '', t)
    if op == 19:
        x = (w >> 1) & 1023
        if x == 16:
            return 'bclr%s %d,%d' % ('l' if w & 1 else '', d, a)
        if x == 528:
            return 'bcctr%s %d,%d' % ('l' if w & 1 else '', d, a)
        return 'cr-op%d %d,%d,%d' % (x, d, a, b)
    if op in (20, 21, 23):
        mb = (w >> 6) & 31
        me = (w >> 1) & 31
        n = {20: 'rlwimi', 21: 'rlwinm', 23: 'rlwnm'}[op]
        return '%s%s r%d,r%d,%s,%d,%d' % (n, rc, a, d, ('r%d' % b) if op == 23 else b, mb, me)
    if op in (24, 25, 26, 27, 28, 29):
        n = {24: 'ori', 25: 'oris', 26: 'xori', 27: 'xoris', 28: 'andi.', 29: 'andis.'}[op]
        if op == 24 and w == 0x60000000:
            return 'nop'
        return '%s r%d,r%d,0x%x' % (n, a, d, imm)
    if op in DFORM:
        reg = ('f%d' if op in FLOAT else 'r%d') % d
        return '%s %s,%d(r%d)' % (DFORM[op], reg, s, a)
    if op == 31:
        x = (w >> 1) & 1023
        n = X31.get(x)
        if n is None:
            x9 = (w >> 1) & 511
            n = X31.get(x9)
            if n is None:
                return '.long 0x%08x ; op31/%d' % (w, x)
        if n in ('cmp', 'cmpl'):
            return '%s cr%d,r%d,r%d' % (n, d >> 2, a, b)
        if n in ('mfspr', 'mtspr'):
            spr = (b << 5) | a
            return '%s %d,r%d' % (n, spr, d)
        if n in ('and', 'andc', 'or', 'xor', 'nor', 'nand', 'slw', 'srw', 'sraw'):
            if n == 'or' and d == b:
                return 'mr%s r%d,r%d' % (rc, a, d)
            return '%s%s r%d,r%d,r%d' % (n, rc, a, d, b)
        if n == 'srawi':
            return 'srawi%s r%d,r%d,%d' % (rc, a, d, b)
        if n in ('cntlzw', 'extsh', 'extsb'):
            return '%s%s r%d,r%d' % (n, rc, a, d)
        if n == 'mfcr':
            return 'mfcr r%d' % d
        return '%s%s r%d,r%d,r%d' % (n, rc, d, a, b)
    if op == 63 or op == 59:
        return 'fp%d/%d f%d,f%d,f%d' % (op, (w >> 1) & 1023, d, a, b)
    return '.long 0x%08x' % w


class Image:
    def __init__(self, exe, mapf):
        self.d = open(exe, 'rb').read()
        pe = struct.unpack_from('<I', self.d, 0x3c)[0]
        self.base = struct.unpack_from('<I', self.d, pe + 52)[0]
        n = struct.unpack_from('<H', self.d, pe + 6)[0]
        o = struct.unpack_from('<H', self.d, pe + 20)[0]
        self.sec = []
        for i in range(n):
            nm, vs, va, rs, rp = struct.unpack_from('<8sIIII', self.d, pe + 24 + o + 40 * i)
            self.sec.append((nm.rstrip(b'\0').decode(), self.base + va, vs, rp, rs))
        self.sym = []
        for line in open(mapf, errors='replace'):
            m = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{8})\s+(f\s+)?(\S+)?', line)
            if m:
                self.sym.append((int(m.group(2), 16), m.group(1), m.group(4) or ''))
        self.sym.sort()
        self.keys = [s[0] for s in self.sym]
        self.names = {}
        for a, n_, o_ in self.sym:
            self.names.setdefault(n_, a)

    def off(self, a):
        for nm, va, vs, rp, rs in self.sec:
            if va <= a < va + vs and a - va < rs:
                return rp + a - va
        return None

    def word(self, a):
        o = self.off(a)
        return None if o is None else struct.unpack_from('<I', self.d, o)[0]

    def owner(self, a):
        i = bisect.bisect_right(self.keys, a) - 1
        return self.sym[i] if i >= 0 else (0, '?', '')

    def ann(self, text):
        m = re.search(r'0x([0-9a-f]{5,8})$', text)
        if m:
            s = self.owner(int(m.group(1), 16))
            t = int(m.group(1), 16)
            return ' ; %s+0x%x' % (s[1], t - s[0])
        return ''

    def dis(self, a, n):
        out = []
        for i in range(n):
            w = self.word(a + 4 * i)
            if w is None:
                break
            t = dis1(w, a + 4 * i)
            out.append('%08x  %08x  %s%s' % (a + 4 * i, w, t, self.ann(t)))
        return '\n'.join(out)

    def text(self):
        for nm, va, vs, rp, rs in self.sec:
            if nm == '.text':
                return va, min(vs, rs)
