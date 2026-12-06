"""Tiny MIPS (little-endian, NT PE) user-mode emulator for checking what the
MSVC 4.x MIPS optimizer made of one leaf-ish function, on this x86 host.

    from mipsemu import Emu
    e = Emu('netsurf.exe', {0x649f80: 'memcpy', 0x64a4a4: 'memset'})
    p = e.alloc(64); e.write(p, b'...')
    e.call(0x543e98, [ctx])          # args in a0..a3, more on the stack

Integer instructions only (enough for hashing / codec code); calls to the
addresses given as hooks run in Python. Raises on anything it does not know.
Written for the batch 11h MIPS WebSocket check (SHA-1 in the release exe).
"""
import struct
import sys
import os



M32 = 0xffffffff


def s16(x):
    return x - 0x10000 if x & 0x8000 else x


def s32(x):
    return x - 0x100000000 if x & 0x80000000 else x


class Emu:
    STACK_TOP = 0x7f000000
    HEAP = 0x60000000
    RET = 0x7ffffff0

    def __init__(self, exe, hooks=None):
        data = open(exe, 'rb').read()
        self.mem = {}
        pe = struct.unpack_from('<I', data, 0x3c)[0]
        optsz = struct.unpack_from('<H', data, pe + 20)[0]
        nsec = struct.unpack_from('<H', data, pe + 6)[0]
        base = struct.unpack_from('<I', data, pe + 24 + 28)[0]
        o = pe + 24 + optsz
        for _ in range(nsec):
            vsz, va, rsz, rptr = struct.unpack_from('<IIII', data, o + 8)
            raw = data[rptr:rptr + min(rsz, max(vsz, rsz))]
            self._map(base + va, raw + b'\0' * (max(vsz, rsz) - len(raw)))
            o += 40
        self._map(self.STACK_TOP - 0x100000, b'\0' * 0x100000)
        self.heap = self.HEAP
        self.hooks = hooks or {}
        self.r = [0] * 32
        self.steps = 0

    def _map(self, a, b):
        self.mem[a] = bytearray(b)

    def _find(self, a, n=1):
        for base, buf in self.mem.items():
            if base <= a and a + n <= base + len(buf):
                return buf, a - base
        raise MemoryError('unmapped %08x' % a)

    def read(self, a, n):
        buf, o = self._find(a, n)
        return bytes(buf[o:o + n])

    def write(self, a, b):
        buf, o = self._find(a, len(b))
        buf[o:o + len(b)] = b

    def rd32(self, a):
        return struct.unpack('<I', self.read(a, 4))[0]

    def alloc(self, n):
        a = self.heap
        self._map(a, b'\0' * ((n + 15) & ~15))
        self.heap += (n + 0x1000) & ~0xfff
        return a

    def call(self, fn, args, limit=10000000):
        r = self.r = [0] * 32
        r[29] = self.STACK_TOP - 0x1000
        for i, v in enumerate(args):
            if i < 4:
                r[4 + i] = v & M32
            self.write(r[29] + 4 * i, struct.pack('<I', v & M32))
        r[31] = self.RET
        pc = fn
        npc = pc + 4
        while pc != self.RET:
            self.steps += 1
            if self.steps > limit:
                raise RuntimeError('step limit')
            if pc in self.hooks:
                self._hook(self.hooks[pc])
                pc, npc = r[31], r[31] + 4
                continue
            w = self.rd32(pc)
            pc, npc = self._exec(w, pc, npc)
            r[0] = 0
        return r[2]

    def _hook(self, name):
        r = self.r
        if name == 'memcpy' or name == 'memmove':
            self.write(r[4], self.read(r[5], r[6]))
            r[2] = r[4]
        elif name == 'memset':
            self.write(r[4], bytes([r[5] & 255]) * r[6])
            r[2] = r[4]
        else:
            raise RuntimeError('no hook ' + name)

    def _exec(self, w, pc, npc):
        """execute w at pc; returns the next (pc, npc)"""
        r = self.r
        op = w >> 26
        rs, rt, rd = (w >> 21) & 31, (w >> 16) & 31, (w >> 11) & 31
        sa, fn, imm = (w >> 6) & 31, w & 63, w & 0xffff
        nxt = (npc, npc + 4)
        if op == 0:
            a, b = r[rs], r[rt]
            if fn == 0:
                r[rd] = (b << sa) & M32
            elif fn == 2:
                r[rd] = b >> sa
            elif fn == 3:
                r[rd] = (s32(b) >> sa) & M32
            elif fn == 4:
                r[rd] = (b << (a & 31)) & M32
            elif fn == 6:
                r[rd] = b >> (a & 31)
            elif fn == 7:
                r[rd] = (s32(b) >> (a & 31)) & M32
            elif fn == 8:
                return self._delay(npc, a)
            elif fn == 9:
                r[rd] = pc + 8
                return self._delay(npc, a)
            elif fn in (16, 18):
                r[rd] = self.hi if fn == 16 else self.lo
            elif fn in (17, 19):
                if fn == 17:
                    self.hi = a
                else:
                    self.lo = a
            elif fn in (24, 25):
                p = (s32(a) * s32(b)) if fn == 24 else a * b
                self.lo, self.hi = p & M32, (p >> 32) & M32
            elif fn in (26, 27):
                if b == 0:
                    raise ZeroDivisionError(hex(pc))
                if fn == 26:
                    q = int(s32(a) / s32(b))
                    m = s32(a) - q * s32(b)
                else:
                    q, m = divmod(a, b)
                self.lo, self.hi = q & M32, m & M32
            elif fn in (32, 33):
                r[rd] = (a + b) & M32
            elif fn in (34, 35):
                r[rd] = (a - b) & M32
            elif fn == 36:
                r[rd] = a & b
            elif fn == 37:
                r[rd] = a | b
            elif fn == 38:
                r[rd] = a ^ b
            elif fn == 39:
                r[rd] = ~(a | b) & M32
            elif fn == 42:
                r[rd] = int(s32(a) < s32(b))
            elif fn == 43:
                r[rd] = int(a < b)
            else:
                raise RuntimeError('spec %d at %08x' % (fn, pc))
            return nxt
        if op in (2, 3):
            t = (npc & 0xf0000000) | ((w & 0x3ffffff) << 2)
            if op == 3:
                r[31] = pc + 8
            return self._delay(npc, t)
        if op in (4, 5, 6, 7, 20, 21, 22, 23):
            a, b = r[rs], r[rt]
            k = op & 3
            take = [a == b, a != b, s32(a) <= 0, s32(a) > 0][k]
            t = npc + (s16(imm) << 2)
            if take:
                return self._delay(npc, t)
            if op >= 20:      # likely: delay slot skipped when not taken
                return (npc + 4, npc + 8)
            return self._delay(npc, npc + 4)
        if op == 1:
            a = s32(r[rs])
            take = a < 0 if rt in (0, 2, 16, 18) else a >= 0
            if rt in (16, 17, 18, 19):
                r[31] = pc + 8
            t = npc + (s16(imm) << 2)
            if take:
                return self._delay(npc, t)
            if rt in (2, 3, 18, 19):
                return (npc + 4, npc + 8)
            return self._delay(npc, npc + 4)
        if op in (8, 9):
            r[rt] = (r[rs] + s16(imm)) & M32
        elif op == 10:
            r[rt] = int(s32(r[rs]) < s16(imm))
        elif op == 11:
            r[rt] = int(r[rs] < (s16(imm) & M32))
        elif op == 12:
            r[rt] = r[rs] & imm
        elif op == 13:
            r[rt] = r[rs] | imm
        elif op == 14:
            r[rt] = r[rs] ^ imm
        elif op == 15:
            r[rt] = (imm << 16) & M32
        elif op in (32, 33, 35, 36, 37, 40, 41, 43):
            ad = (r[rs] + s16(imm)) & M32
            if op == 32:
                v = self.read(ad, 1)[0]
                r[rt] = (v - 256 if v & 128 else v) & M32
            elif op == 36:
                r[rt] = self.read(ad, 1)[0]
            elif op == 33:
                v = struct.unpack('<H', self.read(ad, 2))[0]
                r[rt] = (v - 65536 if v & 0x8000 else v) & M32
            elif op == 37:
                r[rt] = struct.unpack('<H', self.read(ad, 2))[0]
            elif op == 35:
                r[rt] = self.rd32(ad)
            elif op == 40:
                self.write(ad, bytes([r[rt] & 255]))
            elif op == 41:
                self.write(ad, struct.pack('<H', r[rt] & 0xffff))
            else:
                self.write(ad, struct.pack('<I', r[rt]))
        else:
            raise RuntimeError('op %d at %08x' % (op, pc))
        return nxt

    def _delay(self, slot, target):
        """run the delay slot at slot, then continue at target"""
        w = self.rd32(slot)
        self._exec(w, slot, slot + 4)
        self.r[0] = 0
        return (target, target + 4)
