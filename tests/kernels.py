"""Check the native versions of loops that jit.c recognizes (kernel_at), and those of Fray and Yuna in loops.c.

usage: kernels.py [--seeds N] [--first N] [--guest N] [--defs ...]

Generated cards run the loops from ROM and CD RAM with random pointers, lengths and
data, while timer, raster and VBlank interrupts come in between. Pointers may be
odd, cross into the next bank, overlap or point at translated code. Both cores have
to agree in every frame, see lockstep.py.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import re
import sys
import tempfile

import lockstep
from headless import ROOT

W16 = lambda a: [a & 255, a >> 8]
ROUNDS = 28

MASK = bytes.fromhex("b104 3106 9108 c8 b104 3106 9108 c8 ca d0ef 60")
WORDS = bytes.fromhex("78 0300 a5d0 8d0200 a5d1 8d0300 0302 b104 8d0200 c8 b104 8d0300 c8 58 e6d0 d002 e6d1 c000 d0da 60")
assert len(WORDS) == 39 and len(MASK) == 18


def card(seed):
    r = random.Random(seed)
    banks = [bytearray(r.randbytes(0x2000)) for _ in range(8)]
    b = bytearray()

    def emit(*x):
        b.extend(x)

    def put(a, v):
        emit(0xA9, v & 255, 0x8D, *W16(a))

    def put16(a, v):
        put(a, v)
        put(a + 1, v >> 8)

    def reg(n, v):
        emit(0x03, n, 0x13, v & 255, 0x23, v >> 8)

    # The loops at the same offsets in ROM ($E000) and CD RAM ($6000)
    at = {}
    for i, code in enumerate((MASK, WORDS)):
        at[i] = 0x1C00 + i * 0x40 + r.randrange(16)
        for bank in 0, 2: banks[bank][at[i]:at[i] + len(code)] = code
    emit(0x78, 0xD4, 0xD8, 0xA9, 0xFF, 0x53, 0x01, 0xA9, 0xF8, 0x53, 0x02, 0xA2, 0xFF, 0x9A)
    emit(0x62, 0x82, 0x9D, 0, 0x20, 0x9D, 0, 0x22, 0xE8, 0xD0, 0xF7)
    for page, bank in ((2, 0x80), (3, 0x81), (4, 0x82), (6, 6)):
        emit(0xA9, bank, 0x53, 1 << page)
    for bank, to in ((2, 0x6000), (3, 0x4000), (4, 0x8000)):
        emit(0xA9, bank, 0x53, 0x20, 0x73, *W16(0xA000), *W16(to), 0, 0x20)
    emit(0xA9, 5, 0x53, 0x20)
    reg(6, r.randrange(0x40, 0x130))
    put(0x0C00, r.randrange(1, 40))
    put(0x0C01, 1)
    emit(0x9C, 0x02, 0x14, 0x58)
    loop = 0xE000 + len(b)
    source = lambda: r.choice((0x4000, 0x8000, 0xA000, 0xC000)) + r.choice((r.randrange(0x2000), r.randrange(0xE80, 0x1000) * 2,
                                                                             r.randrange(0x1000) * 2))
    for _ in range(ROUNDS):
        kind, base = r.randrange(2), r.choice((0x6000, 0xE000))
        reg(5, 0x8C | r.choice((0, 0, 0x800, 0x1800)))
        y = r.choice((0, 0, 0, r.randrange(256), r.randrange(128) * 2))
        if kind == 0:
            d = r.choice((0x4000, 0x8000)) + r.choice((r.randrange(0x1C00), r.randrange(0xE00) * 2, r.randrange(0xE00) * 2))
            if r.random() < .15: d = 0x3400 + r.randrange(0x100) * 2
            put16(0x2004, r.choice((source(), source(), (d & 0xE000) + ((d + r.randrange(-3, 4)) & 0x1FFF))))
            put16(0x2006, r.choice((source(), source(), (d & 0xE000) + ((d + r.randrange(-3, 4)) & 0x1FFF))))
            put16(0x2008, d)
            if r.random() < .3:
                # Code where it writes, run until it is translated
                a = (d & 0xE000 if d >= 0x4000 else 0x4000) + ((d + r.randrange(0x80)) & 0x1BFF)
                for i, x in enumerate((0xE6, 0x40, 0x60)): put(a + i, x)
                for _ in range(4): emit(0x20, *W16(a))
        else:
            y &= 0xFE	# or it never ends
            put16(0x2004, source())
            put16(0x20D0, r.choice((r.randrange(0x6000), r.randrange(0x60) * 256 + 0xF0)))
        emit(0xA2, r.choice((0, 1, 2, r.randrange(256), r.randrange(256))), 0xA0, y)
        emit(0x20, *W16(base + at[kind]))
        if kind == 1 and r.random() < .5: emit(0xA9, r.randrange(256), 0x18)
    emit(0x4C, *W16(loop))
    assert len(b) <= 0x1C00
    banks[0][:len(b)] = b
    irq = bytes([0x48, 0xDA, 0xAD, 0x00, 0x00, 0x8D, 0x03, 0x14, 0xE6, 0x41, 0xA5, 0xD0, 0x45, 0x42, 0x0A, 0x65, 0xF8,
                 0x85, 0x42, 0x8A, 0x65, 0x43, 0x85, 0x43, 0x98, 0x45, 0x44, 0x85, 0x44, 0xFA, 0x68, 0x40])
    banks[0][0x1E00:0x1E00 + len(irq)] = irq
    banks[0][0x1FF6:0x2000] = bytes(W16(0xFE00) * 4 + W16(0xE000))
    return b"".join(banks)


def loop_code(name):
    """The code that loops.c looks for"""
    text = (ROOT / "src/cpu/jit/loops.c").read_text()
    return bytearray(int(x, 16) for x in re.findall(r"0x\w\w", re.search(name + r"\[\] = \{(.*?)\};", text, re.S)[1]))


def loops_card(seed):
    """Yuna's picture loops, Fray's unpacker and its fade. Page 2 has the code in bank 80, page 3 the source from bank 81 on, page 4 the output in
    bank 85, page 6 the last 4 KiB of output in bank 83."""
    r = random.Random(seed)
    banks = [bytearray(r.randbytes(0x2000)) for _ in range(8)]
    code = banks[1]
    fade = loop_code("fade")
    code[0x11CA:0x11CA + len(fade)] = fade
    code[0x10C6] = 0x60	# where it goes at the end
    code[0x10D0:0x10D8] = bytes([0xA2, 1, 0xDA, 0xA6, 0x50, 0x4C, 0xCA, 0x51])
    starts = []
    for low, high in ((0, 0xF00), (0x1300, 0x1EF0)):
        ofs = r.randrange(low, high)
        lz, start = loop_code("lz"), 0x4000 + ofs
        for at, to in ((0x29, 0xE8), (0x4C, 0xE8), (0x6D, 0xE8), (0xE0, 0xE8), (0x45, 0xC9), (0xD9, 0), (0xE5, 0)):
            lz[at:at + 2] = W16(start + to)
        code[ofs:ofs + len(lz)] = lz
        starts.append(start)
    # Both Yuna loops fit in the gap between the first unpacker and the fade.
    picture = 0x5000 + r.randrange(0x60)
    expand, delta = (loop_code(name) + b"\x60" for name in ("expand", "delta"))
    code[picture - 0x4000:picture - 0x4000 + len(expand + delta)] = expand + delta
    source = bytes(banks[2] + banks[3])
    b = bytearray()

    def emit(*x):
        b.extend(x)

    def zp(a, *v):
        for i, x in enumerate(v): emit(0xA9, x, 0x85, a + i)

    def reg(n, v):
        emit(0x03, n, 0x13, v & 255, 0x23, v >> 8)

    emit(0x78, 0xD4, 0xD8, 0xA9, 0xFF, 0x53, 0x01, 0xA9, 0xF8, 0x53, 0x02, 0xA2, 0xFF, 0x9A)
    emit(0x62, 0x82, 0x9D, 0, 0x20, 0x9D, 0, 0x22, 0xE8, 0xD0, 0xF7)
    for bank, to in ((1, 0x80), (2, 0x81), (3, 0x82), (4, 0x85), (5, 0x83)):
        emit(0xA9, bank, 0x53, 0x20, 0xA9, to, 0x53, 0x10, 0x73, *W16(0xA000), *W16(0x8000), 0, 0x20)
    emit(0xA9, 0x80, 0x53, 4, 0xA9, 0x85, 0x53, 0x10, 0xA9, 0x83, 0x53, 0x40)
    reg(6, r.randrange(0x40, 0x130))
    emit(0xA9, r.randrange(40), 0x8D, 0x00, 0x0C, 0xA9, 1, 0x8D, 0x01, 0x0C, 0x9C, 0x02, 0x14, 0x58)
    loop = 0xE000 + len(b)
    # Cross pages and banks, expand a mask, then XOR the output in place.
    # Include the bytes themselves in lockstep's work RAM hash.
    for count in (0x81, 0x100, 0x203, 0x3ff):
        out = r.choice((0x80fe, 0x9fef))
        emit(0xA9, 0x81, 0x53, 8)
        for pc in (picture, picture + len(expand)):
            zp(0x21, r.randrange(8), r.randrange(256))
            zp(0xBC, *W16(r.choice((0x60fe, 0x7ff8))), *W16(out))
            zp(0x2B, *W16(count))
            emit(0x20, *W16(pc), 0x73, *W16(out), *W16(0x2400), *W16(count))
    for _ in range(26):
        emit(0xA9, 0x81, 0x53, 8)
        out = 0x8000 + r.choice((r.randrange(0x1C00), r.randrange(0x1C00), r.randrange(0x1F00, 0x2000)))
        if r.random() < .3:
            # Code where it writes, run until it is translated
            a = 0x8000 + (out + r.randrange(0x80) & 0x1BFF)
            for i, x in enumerate((0xE6, 0x40, 0x60)): emit(0xA9, x, 0x8D, *W16(a + i))
            for _ in range(4): emit(0x20, *W16(a))
        if r.random() < .4:
            zp(0xF8, *W16(out), *W16(0x6000 + r.choice((r.randrange(0x1C00), r.randrange(0x1E00, 0x1FFF)))))
            zp(0x50, r.choice((1, 2, r.randrange(256), r.randrange(256))))
            emit(0x20, 0xD0, 0x50)
            continue
        at = r.choice((r.randrange(0x1C00), r.randrange(0x1C00), r.randrange(0x1E00, 0x2000)))
        # The count has to end with the last of so many pieces.
        p, y, bits = at + 1, 8, source[at]
        for left in range(r.choice((3, 40, 150)), 0, -1):
            p += 1 if bits & 1 else 2
            bits >>= 1
            y -= 1
            if left > 1 and not y:
                bits, y = source[p], 8
                p += 1
        mode = r.choice((0, 0, 1, 0x81, 0x80))
        reg(5, 0x8C | r.choice((0, 0, 0x800, 0x1800)))
        reg(0, r.randrange(0x6000))
        emit(0x03, 2)
        zp(0x2A, *W16(0xD000 + r.choice((r.randrange(0x1000), 0xFF8))), *W16(out), *W16(0x6000 + at))
        zp(0x31, mode, *W16(p - at))
        emit(0xA2, r.randrange(256), 0x20, *W16(r.choice(starts) + 0xDB))
    emit(0x4C, *W16(loop))
    assert len(b) <= 0x1E00, len(b)
    banks[0][:len(b)] = b
    irq = bytes([0x48, 0xAD, 0x00, 0x00, 0x8D, 0x03, 0x14, 0xE6, 0x41, 0xA5, 0x2A, 0x45, 0x42, 0x0A, 0x65, 0xF8, 0x85, 0x42,
                 0x98, 0x45, 0x44, 0x85, 0x44, 0x68, 0x40])
    banks[0][0x1E00:0x1E00 + len(irq)] = irq
    banks[0][0x1FF6:0x2000] = bytes(W16(0xFE00) * 4 + W16(0xE000))
    return b"".join(banks)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--seeds", type=int, default=8)
    p.add_argument("--cores", default="asm,jit")
    p.add_argument("--guest", type=int, default=70)
    p.add_argument("--frames", type=int, default=2000)
    p.add_argument("--defs", default="", help="extra defines for the second core")
    p.add_argument("--loose", action="store_true", help="see lockstep.py")
    args = p.parse_args()
    ok = True
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(4) as pool:
        cards = []
        for seed in range(args.first, args.first + args.seeds):
            for name, make in (("seed", card), ("fray", loops_card)):
                cards.append(Path(tmp) / f"{name}{seed}.pce")
                cards[-1].write_bytes(make(seed))
        for good, text in pool.map(lambda c: lockstep.check(c, args, "CD_MEMORY=1", "BOOT_HUCARD=1"), cards):
            print(text, flush=True)
            ok &= good
    sys.exit(not ok)


if __name__ == "__main__":
    main()
