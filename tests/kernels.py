"""Check the native versions of loops that jit.c recognizes (kernel_at).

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
import sys
import tempfile

import lockstep

W16 = lambda a: [a & 255, a >> 8]
ROUNDS = 28

TEXT = bytes.fromhex("b1f8 c8 c9ff f00a 8d0200 a5ff 8d0300 80ef 60")
MASK = bytes.fromhex("b104 3106 9108 c8 b104 3106 9108 c8 ca d0ef 60")
WORDS = bytes.fromhex("78 0300 a5d0 8d0200 a5d1 8d0300 0302 b104 8d0200 c8 b104 8d0300 c8 58 e6d0 d002 e6d1 c000 d0da 60")
assert len(WORDS) == 39 and len(MASK) == 18 and len(TEXT) == 18


def card(seed):
    r = random.Random(seed)
    banks = [bytearray(r.randbytes(0x2000)) for _ in range(8)]
    for bank in 5, 6:	# strings must end
        for i in range(0, 0x2000, 128): banks[bank][i + r.randrange(128)] = 0xFF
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
    for i, code in enumerate((TEXT, MASK, WORDS)):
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
        kind, base = r.randrange(3), r.choice((0x6000, 0xE000))
        reg(5, 0x8C | r.choice((0, 0, 0x800, 0x1800)))
        y = r.choice((0, 0, 0, r.randrange(256), r.randrange(128) * 2))
        if kind == 0:
            reg(0, r.randrange(0x6000))
            emit(0x03, r.choice((2, 2, 2, 2, 7)))
            p = source()
            if p < 0xA000:
                if p & 0x1FFF > 0x1F00: p -= 0x100
                put(p + r.randrange(256), 0xFF)
            elif p & 0x1F00 == 0x1F00 and p >= 0xC000: p -= 0x100	# not on into the code
            put16(0x20F8, p)
            put(0x20FF, r.randrange(256))
        elif kind == 1:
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
        if kind == 2 and r.random() < .5: emit(0xA9, r.randrange(256), 0x18)
    emit(0x4C, *W16(loop))
    assert len(b) <= 0x1C00
    banks[0][:len(b)] = b
    irq = bytes([0x48, 0xDA, 0xAD, 0x00, 0x00, 0x8D, 0x03, 0x14, 0xE6, 0x41, 0xA5, 0xD0, 0x45, 0x42, 0x0A, 0x65, 0xF8,
                 0x85, 0x42, 0x8A, 0x65, 0x43, 0x85, 0x43, 0x98, 0x45, 0x44, 0x85, 0x44, 0xFA, 0x68, 0x40])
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
            cards.append(Path(tmp) / f"seed{seed}.pce")
            cards[-1].write_bytes(card(seed))
        for good, text in pool.map(lambda c: lockstep.check(c, args, "CD_MEMORY=1", "BIOS=card", "SYSCARD="), cards):
            print(text, flush=True)
            ok &= good
    sys.exit(not ok)


if __name__ == "__main__":
    main()
