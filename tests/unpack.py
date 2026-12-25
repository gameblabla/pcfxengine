"""Check the native version of the decompressor in Valis (rt_lz in rt.S).

usage: unpack.py [--seeds N] [--first N] [--guest N] [--defs ...]

Generated cards run a copy of the routine from CD RAM on random data, with
random lengths and positions, while timer, raster and VBlank interrupts come in
between. Some rounds overwrite translated code in the window, or write to RAM
in place of VRAM. Both cores have to agree in every frame, see lockstep.py.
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
ROUNDS = 24


def routine(start):
    """The code that jit.c looks for, moved to start"""
    text = (ROOT / "src/cpu/jit/jit.c").read_text()
    text = re.search(r"lz_code\[\] = \{(.*?)\}", text, re.S)[1]
    c = bytearray(int(x, 16) for x in re.findall(r"0x\w\w", text))
    c[0x8D], c[0x8A] = W16(start + 0x87)
    c[0xD7], c[0xD8] = c[0xEF], c[0xF0] = W16(start + 0xB8)
    return c


def card(seed):
    r = random.Random(seed)
    banks = [bytearray(r.randbytes(0x2000)) for _ in range(8)]
    start = 0x6000 + r.randrange(0x2000 - 0xF5)
    banks[2][start & 0x1FFF:(start & 0x1FFF) + 0xF5] = routine(start)
    for bank in 5, 6:	# more or less that repeats
        few = r.choice((0, 0, 1, 3))
        for i in range(0x2000):
            if few and r.randrange(4) < few: banks[bank][i] = r.choice((0, 0xFF, 0x10))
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

    emit(0x78, 0xD4, 0xD8, 0xA9, 0xFF, 0x53, 0x01, 0xA9, 0xF8, 0x53, 0x02, 0xA2, 0xFF, 0x9A)
    emit(0x62, 0x82, 0x9D, 0, 0x20, 0x9D, 0, 0x22, 0x9D, 0, 0x24, 0x9D, 0, 0x2A, 0xE8, 0xD0, 0xF1)
    for page, bank in ((2, 0x80), (3, 0x81), (4, 0x82), (5, 5), (6, 6)):
        emit(0xA9, bank, 0x53, 1 << page)
    emit(0xA9, 2, 0x53, 0x20, 0x73, *W16(0xA000), *W16(0x6000), 0, 0x20)
    emit(0xA9, 3, 0x53, 0x20, 0x73, *W16(0xA000), *W16(0x4000), 0, 0x20, 0xA9, 5, 0x53, 0x20)
    reg(6, r.randrange(0x40, 0x130))
    put(0x0C00, r.randrange(1, 40))
    put(0x0C01, 1)
    emit(0x9C, 0x02, 0x14)
    loop = 0xE000 + len(b)
    for _ in range(ROUNDS):
        reg(5, r.choice((0x8C, 0x8C, 0x88)) | r.choice((0, 0, 0x800, 0x1800)))
        if r.random() < .4:
            # Code in the window: INC $40 / RTS, until it is translated
            a = 0x4000 + r.randrange(0xFFD)
            for i, x in enumerate((0xE6, 0x40, 0x60)): put(a + i, x)
            for _ in range(4): emit(0x20, *W16(a))
        put16(0x20D0, 0xA000 + r.randrange(0x2000))
        put16(0x20D4, r.choice((1, 2, 3, r.randrange(1, 40), r.randrange(1, 0x700), r.randrange(1, 0x700), 0x100, 0x200)))
        put16(0x209A, r.choice((0x4FEE, 0x4000 + r.randrange(0x1000))))
        put16(0x20D2, 0x8000 + r.randrange(0x1000))
        put16(0x2444, r.randrange(0x6000))
        put(0x2AD6, r.choice((7, 7, r.randrange(8))))
        put(0x2AD7, r.randrange(256))
        put(0x2AD8, r.choice((0, 0, 0xFF)))
        put16(0x20D6, start + (0xB9 if r.random() < .85 else 0x92))
        # What it restores at the end
        emit(r.choice((0x58, 0x58, 0x58, 0x58, 0x78)))
        emit(0x20, *W16(0xFD00))
        emit(0x58)
    emit(0x4C, *W16(loop))
    assert len(b) <= 0x1C00
    banks[0][:len(b)] = b
    call = bytes([0xA9, 5, 0x48, 0xA9, 6, 0x48, 0x4C, *W16(start)])
    banks[0][0x1D00:0x1D00 + len(call)] = call
    irq = bytes([0x48, 0xDA, 0xAD, 0x00, 0x00, 0x8D, 0x03, 0x14, 0xE6, 0x41, 0xA5, 0xD4, 0x45, 0x42, 0x0A, 0x65, 0x9A,
                 0x85, 0x42, 0xAD, 0x72, 0x22, 0x65, 0x43, 0x85, 0x43, 0xAD, 0xD8, 0x2A, 0x45, 0x44, 0x85, 0x44,
                 0xFA, 0x68, 0x40])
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
    args = p.parse_args()
    args.loose = True	# the strict mode does without rt_lz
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
