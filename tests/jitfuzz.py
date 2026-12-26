"""Run random HuC6280 programs on two CPU cores in lockstep.

usage: jitfuzz.py [--seeds N] [--first N] [--guest N] [--defs ...]

Each seed makes a card whose routines run from ROM and from Super CD RAM. They
mix all translated instructions with interpreted ones, change MPRs and patch
their own operands. Odd seeds map work RAM to page 0 and I/O to page 4, as ports
of NES games do. Some also run from work RAM, which only CD builds
translate, and replace each other there. See lockstep.py for the comparison.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import sys
import tempfile

import lockstep

ALU = {  # im zp zpx ab abx aby ind ix iy
    "ora": (0x09, 0x05, 0x15, 0x0D, 0x1D, 0x19, 0x12, 0x01, 0x11),
    "and": (0x29, 0x25, 0x35, 0x2D, 0x3D, 0x39, 0x32, 0x21, 0x31),
    "eor": (0x49, 0x45, 0x55, 0x4D, 0x5D, 0x59, 0x52, 0x41, 0x51),
    "adc": (0x69, 0x65, 0x75, 0x6D, 0x7D, 0x79, 0x72, 0x61, 0x71),
    "lda": (0xA9, 0xA5, 0xB5, 0xAD, 0xBD, 0xB9, 0xB2, 0xA1, 0xB1),
    "cmp": (0xC9, 0xC5, 0xD5, 0xCD, 0xDD, 0xD9, 0xD2, 0xC1, 0xD1),
    "sbc": (0xE9, 0xE5, 0xF5, 0xED, 0xFD, 0xF9, 0xF2, 0xE1, 0xF1),
    "sta": (None, 0x85, 0x95, 0x8D, 0x9D, 0x99, 0x92, 0x81, 0x91),
}
IMPLIED = [0x0A, 0x2A, 0x4A, 0x6A, 0x1A, 0x3A, 0xE8, 0xC8, 0xCA, 0x88, 0x8A, 0x98, 0xAA, 0xA8,
           0x18, 0x38, 0xB8, 0x62, 0x82, 0xC2, 0x22, 0x42, 0x02, 0xEA, 0xBA, 0x78, 0x58]
RMW = [(0x06, 0x16, 0x0E, 0x1E), (0x26, 0x36, 0x2E, 0x3E), (0x46, 0x56, 0x4E, 0x5E),
       (0x66, 0x76, 0x6E, 0x7E), (0xC6, 0xD6, 0xCE, 0xDE), (0xE6, 0xF6, 0xEE, 0xFE)]
BRANCH = [0x10, 0x30, 0x50, 0x70, 0x90, 0xB0, 0xD0, 0xF0]
# Zero page: 00-7F data, 80-8F pointers, 90 up counters and scratch.
POINTERS_NES = [0x0300, 0x23F1, 0x0A80, 0x6100, 0x61FF, 0x7010, 0x7E33, 0x2481]
POINTERS = [0x2300, 0x23F1, 0x2A80, 0x6100, 0x61FF, 0x7010, 0x7E33, 0x2481]
W16 = lambda a: [a & 255, a >> 8]


class Gen:
    def __init__(self, r, base, ram, nes):
        self.nes = nes
        self.r, self.base, self.ram, self.code = r, base, ram, bytearray()
        self.loop = 0
        self.leaves = []

    def emit(self, *b):
        self.code += bytes(b)

    def pc(self):
        return self.base + len(self.code)

    def data(self):
        """Writable address with 256 bytes after it"""
        return self.r.choice((0x0300, 0x0900) * self.nes + (0x2300, 0x2900, 0x6000, 0x6EC0, 0x7D00)) + self.r.randrange(256)

    def source(self):
        """Readable: also ROM, and the page this code is in"""
        return self.r.choice((self.data(), (0xA000 if self.nes else 0x8000) + self.r.randrange(0x3D00 if self.nes else 0x5D00), self.base & 0xE000 | self.r.randrange(0x1E00)))

    def alu(self):
        r = self.r
        name = r.choice(list(ALU))
        m = r.randrange(9)
        op = ALU[name][m]
        if op is None:
            return self.alu()
        if m == 0:
            self.emit(op, r.choice((0, 1, 0x7F, 0x80, 0xFF, r.randrange(256))))
        elif m == 1:
            self.emit(op, r.randrange(0x80))
        elif m == 2:
            if name == "sta":
                self.emit(0xA2, r.randrange(0x40))
                self.emit(op, r.randrange(0x40))
            else:
                self.emit(op, r.randrange(256))
        elif m < 6:
            self.emit(op, *W16(self.data() if name == "sta" else self.source()))
        elif m == 7:
            x = 2 * r.randrange(8)
            self.emit(0xA2, x)
            self.emit(op, (0x80 + 2 * r.randrange(8) - x) & 255)
        else:
            self.emit(op, 0x80 + 2 * r.randrange(8))

    def rmw(self):
        r = self.r
        ops = r.choice(RMW)
        m = r.randrange(4)
        if m == 0:
            self.emit(ops[0], r.randrange(0x80))
        elif m == 1:
            self.emit(0xA2, r.randrange(0x40))
            self.emit(ops[1], r.randrange(0x40))
        else:
            self.emit(ops[m], *W16(self.data()))

    def misc(self):
        r = self.r
        zp = r.randrange(0x80)
        k = r.randrange(24)
        if k == 0: self.emit(r.randrange(8) * 16 + r.choice((0x07, 0x87)), zp)
        elif k == 1: self.emit(r.choice((0x04, 0x14, 0x64, 0x84, 0x86, 0x24, 0xA4, 0xA6, 0xC4, 0xE4)), zp)
        elif k == 2: self.emit(r.choice((0x0C, 0x1C, 0x9C, 0x8C, 0x8E, 0x9E)), *W16(self.data()))
        elif k == 3: self.emit(r.choice((0x2C, 0x3C, 0xAC, 0xBC, 0xAE, 0xBE, 0xCC, 0xEC)), *W16(self.source()))
        elif k == 4: self.emit(r.choice((0x89, 0xA0, 0xA2, 0xC0, 0xE0)), r.randrange(256))
        elif k == 5: self.emit(r.choice((0x83, 0xA3)), r.randrange(256), zp)
        elif k == 6: self.emit(r.choice((0x93, 0xB3)), r.randrange(256), *W16(self.source()))
        elif k == 7: self.emit(0x43, 1 << r.randrange(8))
        elif k == 8 and self.nes: self.emit(0xA9, 0xFF, 0x53, 1, 0x9C, 0x03, 0x14, 0xA9, 0xF8, 0x53, 1)
        elif k == 8: self.emit(0xA9, r.randrange(1, 4), 0x53, 0x10)
        elif k == 9:
            p = r.choice((0x48, 0xDA, 0x5A, 0x08))
            self.emit(p)
            for _ in range(r.randrange(3)):
                self.simple()
            self.emit(r.choice((0x68, 0xFA, 0x7A)))
        elif k == 10:
            # A known P, without D and T
            self.emit(0xA9, r.randrange(256) & 0xD7, 0x48, 0x28)
        elif k == 11: self.emit(0xF8, 0x69, r.randrange(256), 0xE5, zp, 0xD8)
        elif k == 12: self.emit(0xA2, r.randrange(0x60), 0xF4, r.choice((0x09, 0x29, 0x49, 0x69)), r.randrange(256))
        elif k == 13: self.emit(0x03, r.choice((2, 0)), 0x13, r.randrange(256), 0x23, r.randrange(0x20))
        elif k == 14: self.emit(r.choice((0x8D, 0x8E, 0x8C, 0x9C)), *W16(0x8000 * self.nes + r.choice((0x0002, 0x0003, 0x0404, 0x0405))))
        elif k == 15: self.emit(0x73, *W16(self.source()), *W16(r.choice((0x2300, 0x6100, 0x7000))), r.randrange(1, 40), 0)
        elif k == 16 and self.ram: self.patch()
        elif k == 17: self.emit(0xBA)
        elif k == 18:
            self.emit(r.choice((0x54, 0xD4)))
            self.simple()
            self.emit(0xD4)
        elif k == 19: self.emit(0xA2, r.randrange(0x40), r.choice((0x94, 0x74)), r.randrange(0x40))
        elif k == 20: self.emit(0xA0, r.randrange(0x40), 0x96, r.randrange(0x40))
        elif k == 21:
            # Short transfers within work RAM are translated, others are not.
            work = 0x0300 if self.nes else 0x2300
            self.emit(0x73, *W16(work + r.randrange(0x80)), *W16(r.choice((work, 0x2380, 0x6100)) + r.randrange(0x40)), r.randrange(1, 6), 0)
        elif k == 22:
            if r.random() < .3:
                # VRAM to VRAM a word at a time, sometimes with another register selected
                io = 0x8000 * self.nes
                for reg in (0, 1):
                    self.emit(0x03, reg, 0xE3, *W16((0x0300 if self.nes else 0x2300) + r.randrange(0x80)), *W16(io + 2), 2, 0)
                self.emit(0x03, r.choice((2, 2, 2, 7)), 0xA2, r.randrange(1, 9))
                self.emit(0x73, *W16(io + 2), *W16(io + 2), 2, 0, 0xCA, 0xD0, 0xF6)
                return
            # A pair for a VDC register: MAWR, MARR, VWR, BXR or SATB
            self.emit(0x03, r.choice((0, 1, 2, 7, 19)))
            self.emit(0xE3, *W16((0x0300 if self.nes else 0x2300) + r.randrange(0x80)), *W16(0x8000 * self.nes + 2), r.choice((2, 2, 4)), 0)
        else: self.emit(r.choice((0xB4, 0xB6, 0x34)), r.randrange(256))

    def pair(self):
        """16-bit arithmetic a byte at a time, which the translator fuses. Now
        and then the bytes are not next to each other or overlap."""
        r = self.r
        work = 0x0000 if self.nes else 0x2000

        def at(op, a):  # zero page or absolute, $0D is the absolute $05
            if a < 0x100 and r.random() < .7:
                self.emit(op & 0xF7 if op & 15 != 0x0C else 0x64, a)
            else:
                self.emit(op, *W16(work | a))

        def place():
            a = r.choice((r.randrange(0x7E), 0x300 + r.randrange(0x7E)))
            return a, a + (1 if r.random() < .95 else 2)

        a, b, d = place(), place(), place()
        if r.random() < .4: d = a
        elif r.random() < .1: d = a[1], a[1] + 1
        k = r.randrange(8)
        if k < 4:
            op, imm = r.choice(((0x6D, 0x69), (0xED, 0xE9)))
            carry = r.choice((0x18, 0x38, 0x18 if op == 0x6D else 0x38))
            order = r.randrange(5)
            if order < 2: self.emit(carry)
            use = r.random() < .6
            for n in range(2):
                at(0xAD, a[n])
                if order in (2, 3) and not n: self.emit(carry)
                if use: self.emit(imm, r.choice((0, 1, 2, 0x7F, 0x80, 0xFE, 0xFF, r.randrange(256))))
                else: at(op, b[n])
                at(0x8D, d[n])
        elif k == 4:
            for n in range(2):
                at(0xAD, a[n])
                at(0x8D, d[n])
        elif k == 5:
            for n in range(2):
                self.emit(0xA9, r.randrange(256))
                at(0x8D, d[n])
        elif k == 6:
            for n in r.choice(((0, 1), (1, 0))):
                if d[n] < 0x100: self.emit(0x64, d[n])
                else: self.emit(0x9C, *W16(work | d[n]))
        else:
            left = r.random() < .5
            for first in r.choice(((1,), (0,), (1, 1), (1, 1, 1), (1, 0, 0))):
                op = (0x0E if first else 0x2E) if left else (0x4E if first else 0x6E)
                at(op, a[not left])
                at(0x2E if left else 0x6E, a[left])
        self.emit(*r.choice(((), (), (0x90, 0), (0xF0, 0), (0x30, 0), (0x50, 0), (0x85, 0x7F), (0x08, 0x68))))

    def carries(self):
        """Pass a carry on through some bytes: CLA / ADC m / STA m, LDA m / ADC #0 / STA m or with SBC"""
        r = self.r
        a = r.randrange(0x78)
        if r.random() < .5:
            self.emit(0xA9, r.choice((0xFF, 0, r.randrange(256))), 0x85, a + 1)
        self.emit(r.choice((0x18, 0x38)), 0xA5, a, r.choice((0x69, 0xE9)), r.choice((1, 0xFF, r.randrange(256))), 0x85, a)
        kind = r.randrange(4)
        for n in range(1, r.randrange(2, 6)):
            m = a + n
            if kind == 0: self.emit(0x62, 0x65, m, 0x85, m)
            elif kind == 1: self.emit(0xA9, 0, 0x65, m, 0x85, m)
            else: self.emit(0xA5, m, 0x69 if kind == 2 else 0xE9, 0, 0x85, m if r.random() < .95 else a)
        self.emit(*r.choice(((), (0xA5, a), (0xA9, 5), (0xA9, 5, 0x18), (0x90, 0), (0xF0, 0), (0xC9, 3), (0x08, 0x68))))

    def table_diff(self):
        """Look up a 16-bit difference in tables with split bytes, as fast
        multiplications do. Now and then something is off."""
        r = self.r
        p = r.choice((0xE3, 0xE3, 0xE3, 0xE7, 0xE4))
        work = 0x0000 if self.nes else 0x2000
        # Over a pointer only its low byte: no telling what I/O it would reach.
        d = r.choice((r.randrange(0x7E), r.randrange(0x7E), p + 2 * r.randrange(5)))
        for n in range(4):
            # The last choice overlaps the zero page: the result may be read back.
            a = r.choice((self.source(), self.source(), self.data(), work | (d - r.randrange(4)) & 0xFF,
                          0x8404 if self.nes else 0x0404))
            self.emit(0xA9, a & 255, 0x85, p + 2*n, 0xA9, a >> 8, 0x85, p + 2*n + 1)
        for _ in range(r.randrange(1, 4)):
            self.emit(0xA0, r.choice((0, 1, 3, 0xFF, r.randrange(256))))
            self.emit(0x38 if r.random() < .95 else 0x18)
            self.emit(0xB1, p, 0xF1, p + 4)
            self.emit(*r.choice(((0x85, d), (0x85, d), (0xAA,), (0xAA,), (0x8D, *W16(work | d)))))
            self.emit(0xB1, p + 2, 0xF1, p + 6)
            self.emit(*r.choice(((0x85, 0x7F), (0x02, 0x18, 0x65, d), (0x18, 0x65, d, 0x85, d), (0x90, 0), (0x08, 0x68), (0x86, 0x7E))))

    def vdc_pair(self):
        """Low and high byte for a VDC register with something in between"""
        r = self.r
        io = 0x8000 * self.nes
        self.emit(0x03, r.choice((0, 1, 2, 2, 2, 7, 19)))
        self.emit(r.choice((0x8D, 0x8E, 0x8C, 0x9C)), *W16(io + 2))
        for _ in range(r.randrange(4)):
            self.simple()
        self.emit(r.choice((0x8D, 0x8E, 0x8C, 0x9C)), *W16(io + 3))

    def patch(self):
        """Overwrite an operand a little further on, or some way back."""
        r = self.r
        n = len(self.code)
        if r.random() < .6:
            self.emit(0x8D, 0, 0)
            for _ in range(r.randrange(4)):
                self.simple()
            self.code[n+1:n+3] = bytes(W16(self.pc() + 1))
            self.emit(r.choice((0x69, 0x49, 0xA9, 0xC9)), r.randrange(256))
        else:
            self.emit(0xA9, r.randrange(256), 0x80, 1)
            self.emit(0xEA)
            self.emit(0x8D, *W16(self.base + n + 1))

    def leaf(self):
        """Call a short subroutine in this bank, which the translator puts into
        the block of the caller. Some leave early, use the stack or patch code."""
        r = self.r
        good = [(a, c) for a, c in self.leaves if self.code[a:a+len(c)] == c]
        if not good or r.random() < .4:
            self.emit(0x80, 0)
            n = len(self.code)
            for _ in range(r.randrange(1, 5)):
                k = r.random()
                if k < .5: self.simple()
                elif k < .65: self.rmw()
                elif k < .75: self.pair()
                elif k < .95:
                    self.emit(r.choice(BRANCH), 0)
                    m = len(self.code)
                    self.simple()
                    if r.random() < .2: self.emit(0x60)
                    self.code[m-1] = len(self.code) - m
                else: self.misc()
            self.emit(0x60)
            if len(self.code) - n > 120:
                del self.code[n-2:]
                return
            self.code[n-1] = len(self.code) - n
            good = [(n, bytes(self.code[n:]))]
            self.leaves += good
        for _ in range(r.randrange(1, 4)):
            a = r.choice(good)[0]
            d = a - len(self.code) - 2
            if d >= -128 and r.random() < .5: self.emit(0x44, d & 255)
            else: self.emit(0x20, *W16(self.base + a))
            for _ in range(r.randrange(3)):
                self.simple()

    def patch_address(self):
        """Overwrite the address of an instruction a little further on, or where a jump goes."""
        r, n = self.r, len(self.code)
        k = r.choice(("low", "low", "high", "jump"))
        if k == "jump":
            self.emit(0xA5, r.randrange(0x80), 0x4A, 0xA9, 0, 0xA2, 0, 0xB0, 4, 0xA9, 0, 0xA2, 0)
            self.emit(0x8D, 0, 0, 0x8E, 0, 0)
            for _ in range(r.randrange(3)):
                self.simple()
            jump = self.pc()
            self.emit(0x4C, 0, 0)
            at = []
            for _ in range(2):
                at.append(self.pc())
                for _ in range(r.randrange(1, 4)):
                    self.simple()
            for ofs, to in ((4, at[0]), (10, at[1])):
                self.code[n+ofs], self.code[n+ofs+2] = W16(to)
            self.code[n+14:n+16] = bytes(W16(jump + 1))
            self.code[n+17:n+19] = bytes(W16(jump + 2))
            return
        if k == "low":
            self.emit(0x8D, 0, 0)
        else:	# $60 or $61, which is RAM
            self.emit(0xA5, r.randrange(0x80), 0x29, 1, 0x09, 0x60, 0x8D, 0, 0)
        at = len(self.code) - 2
        for _ in range(r.randrange(4)):
            self.simple()
        self.code[at:at+2] = bytes(W16(self.pc() + (1 if k == "low" else 2)))
        self.emit(r.choice((0x0D, 0x1D, 0x19, 0x2D, 0x3D, 0x39, 0x4D, 0x5D, 0x59, 0x6D, 0x7D, 0x79, 0xAD, 0xBD, 0xB9, 0xCD, 0xDD, 0xD9,
                            0xED, 0xFD, 0xF9, 0x8D, 0x9D, 0x99, 0xAE, 0xBE, 0xAC, 0xBC, 0xEC, 0xCC, 0x2C, 0x3C, 0x8E, 0x8C, 0x9C, 0x9E,
                            0xBD, 0xBD, 0x0E, 0xFE)),
                  *W16(self.data() if k == "low" else 0x6000 + r.randrange(256)))

    def simple(self):
        if self.r.random() < .5:
            self.alu()
        else:
            self.emit(self.r.choice(IMPLIED))

    def forward(self, depth):
        r = self.r
        if r.random() < .3:
            self.emit(r.randrange(8) * 16 + r.choice((0x0F, 0x8F)), r.randrange(0x80), 0)
        else:
            self.emit(r.choice(BRANCH + [0x80]), 0)
        n = len(self.code)
        self.body(r.randrange(1, 6), depth + 1)
        if len(self.code) - n > 120:
            del self.code[n:]
        self.code[n-1] = len(self.code) - n

    def counted(self, depth):
        """A loop with its counter in zero page, X or Y"""
        c = 0x90 + self.loop
        self.loop += 1
        self.emit(0xA9, self.r.randrange(2, 9), 0x85, c)
        n = len(self.code)
        self.body(self.r.randrange(1, 6), depth + 1)
        if len(self.code) - n > 110:
            del self.code[n:]
        self.emit(0xC6, c)
        self.emit(0xD0, (n - len(self.code) - 2) & 255)

    def back_out(self):
        """A loop that ends in BRA and is left by a branch backward"""
        c = 0x90 + self.loop
        self.loop += 1
        self.emit(0xA9, self.r.randrange(2, 9), 0x85, c, 0x80, 2, 0x80, 0)
        n = len(self.code)
        for _ in range(self.r.randrange(4)):
            self.simple()
        self.emit(0xC6, c)
        self.emit(0xF0, (n - len(self.code) - 4) & 255)
        for _ in range(self.r.randrange(4)):
            self.simple()
        self.emit(0x80, (n - len(self.code) - 2) & 255)
        self.code[n - 1] = len(self.code) - n

    def body(self, n, depth=0):
        for _ in range(n):
            k = self.r.random()
            if k < .35: self.alu()
            elif k < .5: self.emit(self.r.choice(IMPLIED))
            elif k < .6: self.rmw()
            elif k < .71 or (k < .74 and not self.ram): self.misc()
            elif k < .74: self.patch_address()
            elif k < .79: self.pair()
            elif k < .82: self.carries()
            elif k < .84: self.vdc_pair()
            elif k < .855: self.table_diff()
            elif k < .88: self.leaf()
            elif k < .94: self.forward(depth)
            elif k < .96: self.back_out()
            elif depth < 2: self.counted(depth)


def routines(r, base, ram, start, limit, nes):
    """Subroutines from start to limit in the bank mapped at base"""
    out, entries = bytearray(), []
    while True:
        g = Gen(r, base + start + len(out), ram, nes)
        g.body(r.randrange(4, 30))
        g.emit(0x60)
        if start + len(out) + len(g.code) > limit:
            return out, entries
        entries.append(g.base)
        out += g.code


def chains(seed):
    """Loops for $3D00 that stay in work RAM and change the subroutine they call. Its blocks compare their code
    only once in a row unless a store may have hit it. Five bytes change each time, as the translator
    reads up to four when they are needed."""
    r = random.Random(~seed)
    out, entries = bytearray(), []
    kinds = list(range(5))
    r.shuffle(kinds)
    for kind in kinds:
        # LDX #n / JSR sub / TXA / AND #7, or NOP / CPX #m / BNE over / store / over: DEX / BNE to the JSR / RTS / sub
        at, n, zp = 0x3D00 + len(out), r.randrange(24, 64), r.randrange(0x70)
        m, size = n // 2, (15, 15, 35, 50, 43)[kind]
        sub, count = at + 14 + size, 0x2300 + r.randrange(0x80)
        store = [0xA9, sub & 255, 0x85, 0x9E, 0xA9, sub >> 8, 0x85, 0x9F] if kind == 4 else []
        for k in range(1, 10, 2):
            v = W16(sub + k)
            store += [[0xEE, *v], [0xFE, *W16(sub + k - m)], [0xAD, *v, 0x1A, 0x8D, *v],
                      [0xEE, *W16(count), 0x73, *W16(count), *v, 1, 0], [0xA0, k, 0xB1, 0x9E, 0x1A, 0x91, 0x9E]][kind]
        assert len(store) == size
        code = bytes([0xA2, n, 0x20, *W16(sub), *((0xEA, 0xE0, m) if kind == 1 else (0x8A, 0x29, 7)), 0xD0, size, *store, 0xCA, 0xD0, 0x100 - 11 - size, 0x60])
        assert sub == at + len(code)
        for op in (0xA9, 0x49, 0x69, 0x49, 0x69):
            code += bytes([op, r.randrange(256)])
        code += bytes([0x45, zp, 0x85, zp, 0x60])
        if len(out) + len(code) <= 0x100:
            entries.append(at)
            out += code
    return out, entries


def card(seed, work=False):
    r = random.Random(seed)
    nes = seed & 1
    banks = [bytearray(r.randbytes(0x2000)) for _ in range(16)]
    calls = []
    # Page 2 is RAM bank 80 with code copied from bank 4, page 3 is RAM bank
    # 81 with data, page 4 switches between banks 1 to 3, page 5 is bank 5.
    # Page 6 is bank 6. With nes, page 4 is I/O and page 0 work RAM.
    for page, bank, ram, end in ((2, 4, True, 0x1800), (5, 5, False, 0x1000), (6, 6, False, 0x1000)):
        code, entries = routines(r, page << 13, ram, 0, end, nes)
        banks[bank][:len(code)] = code
        calls += entries
    # Run from the end of page 5 into the first routine of page 6.
    g = Gen(r, 0xBFE0, False, nes)
    while len(g.code) < 24:
        g.simple()
    banks[5][0x1FE0:] = bytes(g.code) + bytes([0xEA]) * (32 - len(g.code))
    calls += [0xBFE0] * 4
    if work:
        code, entries = routines(r, 0x2000, True, 0x1000, 0x1D00, nes)
        banks[7][:len(code)] = code
        calls += entries * 2
        # Three that take turns at $3E00
        for i in range(3):
            g = Gen(r, 0x3E00, True, nes)
            while not 30 < len(g.code) < 200:
                g.code.clear()
                g.leaves.clear()
                g.loop = 0
                g.body(r.randrange(4, 12))
            g.emit(0x60)
            at = 0x1100 + 0x100 * i
            banks[5][at:at+len(g.code)] = g.code
            stub = 0x1400 + 16 * i
            banks[5][stub:stub+10] = bytes([0x73, *W16(0xA000 + at), 0x00, 0x3E, len(g.code), 0, 0x4C, 0x00, 0x3E])
            calls += [0xA000 + stub] * 4
        code, entries = chains(seed)
        banks[7][0xD00:0xD00+len(code)] = code
        calls += entries * 3
    r.shuffle(calls)
    b = bytearray()
    b += bytes([0x78, 0xD4, 0xD8, 0xA9, 0xFF, 0x53, 0x10 if nes else 0x01,
                0xA9, 0xF8, 0x53, 0x03 if nes else 0x02, 0xA2, 0xFF, 0x9A])
    for page, bank in ((2, 0x80), (3, 0x81), (4, 0xFF if nes else 1), (5, 5), (6, 4)):
        b += bytes([0xA9, bank, 0x53, 1 << page])
    b += bytes([0x73, 0x00, 0xC0, 0x00, 0x40, 0x00, 0x20])	# bank 4 to RAM 80
    b += bytes([0x73, 0x00, 0xA0, 0x00, 0x60, 0x00, 0x20])	# data to RAM 81
    if work:
        b += bytes([0xA9, 7, 0x53, 0x40, 0x73, 0x00, 0xC0, 0x00, 0x30, 0x00, 0x0E])
    b += bytes([0xA9, 6, 0x53, 0x40])
    page = 0xC0 if nes else 0x80
    b += bytes([0x73, 0x00, page, 0x00, 0x20, 0x00, 0x01])	# zero page
    b += bytes([0x73, 0x00, page + 1, 0x00, 0x22, 0x00, 0x0E])
    io = 0x80 * nes
    b += bytes([0xA9, 0x40, 0x8D, 0x00, io + 0x0C, 0xA9, 1, 0x8D, 0x01, io + 0x0C, 0x9C, 0x02, io + 0x14])
    b += bytes([0x03, 5, 0x13, 0x08, 0x23, 0, 0x58])
    loop = 0xE000 + len(b)
    for i, c in enumerate(calls):
        if i % 4 == 0:
            b += bytes([0x20, 0x00, 0xFF])	# restore pointers and the mapping
        b += bytes([0x20, *W16(c)])
        if len(b) > 0x1C00:
            break
    b += bytes([0x4C, *W16(loop)])
    banks[0][:len(b)] = b
    # Interrupts: acknowledge, count
    irq = bytes([0x48, 0xAD, 0x00, io, 0x8D, 0x03, io + 0x14, 0xEE, 0xFE, 0x2F, 0x68, 0x40])
    banks[0][0x1E00:0x1E00+len(irq)] = irq
    # Keep the registers' values in play
    fix = bytes([0x08, 0x48, 0xDA, 0xA2, 0x0F, 0xBD, 0x80, 0xFF, 0x95, 0x80, 0xCA, 0x10, 0xF8,
                 *((0xA9, 0xF8, 0x53, 0x01) if nes else (0xA9, 1, 0x53, 0x10)), 0xFA, 0x68, 0x28, 0x60])
    banks[0][0x1F00:0x1F00+len(fix)] = fix
    banks[0][0x1F80:0x1F90] = b"".join(bytes(W16(p)) for p in (POINTERS_NES if nes else POINTERS))
    # Vectors: IRQ2, IRQ1, timer, NMI, reset
    banks[0][0x1FF6:0x2000] = bytes(W16(0xFE00) * 4 + W16(0xE000))
    return b"".join(banks)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--seeds", type=int, default=5)
    p.add_argument("--cores", default="asm,jit")
    p.add_argument("--guest", type=int, default=100)
    p.add_argument("--frames", type=int, default=2000)
    p.add_argument("--defs", default="", help="extra defines for the second core")
    p.add_argument("--loose", action="store_true", help="see lockstep.py")
    p.add_argument("--memory", type=int, default=1, help="CD_MEMORY, 2 = the Arcade build with its few tables")
    args = p.parse_args()
    ok = True
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(5) as pool:
        roms = []
        for seed in range(args.first, args.first + args.seeds):
            roms.append(Path(tmp) / f"seed{seed}.pce")
            roms[-1].write_bytes(card(seed, args.memory > 0))
        for good, text in pool.map(lambda r: lockstep.check(r, args, f"CD_MEMORY={args.memory}", "BOOT_HUCARD=1"), roms):
            print(text, flush=True)
            ok &= good
    sys.exit(not ok)


if __name__ == "__main__":
    main()
