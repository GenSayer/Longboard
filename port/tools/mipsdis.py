"""Minimal MIPS (little-endian, NT PE) disassembler: mipsdis.py exe start end"""
import struct, sys

R = ['zero', 'at', 'v0', 'v1', 'a0', 'a1', 'a2', 'a3', 't0', 't1', 't2', 't3',
     't4', 't5', 't6', 't7', 's0', 's1', 's2', 's3', 's4', 's5', 's6', 's7',
     't8', 't9', 'k0', 'k1', 'gp', 'sp', 's8', 'ra']


def pe_sections(data):
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    optsz = struct.unpack_from('<H', data, pe + 20)[0]
    base = struct.unpack_from('<I', data, pe + 24 + 28)[0]
    secs = []
    o = pe + 24 + optsz
    for i in range(nsec):
        va, rsz, rptr = struct.unpack_from('<III', data, o + 12)
        vsz = struct.unpack_from('<I', data, o + 8)[0]
        secs.append((base + va, max(vsz, rsz), rptr))
        o += 40
    return secs


def off(secs, a):
    for va, sz, p in secs:
        if va <= a < va + sz:
            return p + a - va
    raise ValueError(hex(a))


def s16(x):
    return x - 0x10000 if x & 0x8000 else x


SPEC = {0: 'sll', 2: 'srl', 3: 'sra', 4: 'sllv', 6: 'srlv', 7: 'srav', 8: 'jr',
        9: 'jalr', 12: 'syscall', 13: 'break', 16: 'mfhi', 17: 'mthi', 18: 'mflo',
        19: 'mtlo', 24: 'mult', 25: 'multu', 26: 'div', 27: 'divu', 32: 'add',
        33: 'addu', 34: 'sub', 35: 'subu', 36: 'and', 37: 'or', 38: 'xor',
        39: 'nor', 42: 'slt', 43: 'sltu', 52: 'teq'}
IOPS = {8: 'addi', 9: 'addiu', 10: 'slti', 11: 'sltiu', 12: 'andi', 13: 'ori',
        14: 'xori', 15: 'lui'}
MEM = {32: 'lb', 33: 'lh', 34: 'lwl', 35: 'lw', 36: 'lbu', 37: 'lhu', 38: 'lwr',
       40: 'sb', 41: 'sh', 42: 'swl', 43: 'sw', 46: 'swr', 49: 'lwc1',
       53: 'ldc1', 57: 'swc1', 61: 'sdc1'}
BR = {4: 'beq', 5: 'bne', 6: 'blez', 7: 'bgtz', 20: 'beql', 21: 'bnel',
      22: 'blezl', 23: 'bgtzl'}


def dis(w, a):
    op = w >> 26
    rs, rt, rd = (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31
    sa, fn, imm = (w >> 6) & 31, w & 63, w & 0xffff
    if w == 0:
        return 'nop'
    if op == 0:
        n = SPEC.get(fn, 'spec%d' % fn)
        if fn in (0, 2, 3):
            return '%s %s,%s,%d' % (n, R[rd], R[rt], sa)
        if fn in (8,):
            return '%s %s' % (n, R[rs])
        if fn in (16, 18):
            return '%s %s' % (n, R[rd])
        if fn in (24, 25, 26, 27):
            return '%s %s,%s' % (n, R[rs], R[rt])
        return '%s %s,%s,%s' % (n, R[rd], R[rs], R[rt])
    if op == 1:
        n = {0: 'bltz', 1: 'bgez', 2: 'bltzl', 3: 'bgezl', 16: 'bltzal',
             17: 'bgezal'}.get(rt, 'regimm%d' % rt)
        return '%s %s,%08x' % (n, R[rs], a + 4 + s16(imm) * 4)
    if op in (2, 3):
        return '%s %08x' % ('j' if op == 2 else 'jal',
                            ((a + 4) & 0xf0000000) | ((w & 0x3ffffff) << 2))
    if op in BR:
        return '%s %s,%s,%08x' % (BR[op], R[rs], R[rt], a + 4 + s16(imm) * 4)
    if op in IOPS:
        if op == 15:
            return 'lui %s,0x%x' % (R[rt], imm)
        v = s16(imm) if op in (8, 9, 10, 11) else imm
        return '%s %s,%s,%d' % (IOPS[op], R[rt], R[rs], v)
    if op in MEM:
        t = ('f%d' % rt) if op >= 49 else R[rt]
        return '%s %s,%d(%s)' % (MEM[op], t, s16(imm), R[rs])
    if op == 17:
        return 'cop1 %08x' % w
    return '.word %08x' % w


def main():
    data = open(sys.argv[1], 'rb').read()
    secs = pe_sections(data)
    a, e = int(sys.argv[2], 16), int(sys.argv[3], 16)
    while a < e:
        w = struct.unpack_from('<I', data, off(secs, a))[0]
        print('%08x  %08x  %s' % (a, w, dis(w, a)))
        a += 4


main()
