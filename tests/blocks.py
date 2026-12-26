"""Block transfers through several banks, compared with a model.

usage: blocks.py [--seeds N]

Each card does random TII, TDD, TAI and TIA between banks of CD RAM in pages 2 to 5, of any length and
overlap, and to VRAM from any alignment. All CD RAM has to end up as computed here. What was sent to VRAM is read back to it,
and so are colors. Now and then it calls a loop in one of the banks a few times, so that the bank gets write protected.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import tempfile

import games

W16 = lambda a: [a & 255, a >> 8]
BANKS = 8	# from 80 on


def card(seed):
    r = random.Random(seed)
    data = r.randbytes(0x6000)	# in ROM banks 1 to 3
    ram = [bytearray(0x2000) for _ in range(BANKS)]
    vram, maps = bytearray(0x10000), [0] * 8
    b = bytearray.fromhex("78 d4 a9 ff 53 01 a9 f8 53 02 a2 ff 9a 03 05 13 00 23 00")

    def bank(page, n):
        maps[page] = n
        return bytes([0xA9, 0x80 + n, 0x53, 1 << page])

    def tr(op, src, dst, n):
        return bytes([op, *W16(src), *W16(dst), *W16(n)])

    def get(a):
        return ram[maps[a >> 13]][a & 0x1FFF]

    def put(a, v):
        ram[maps[a >> 13]][a & 0x1FFF] = v

    for n in range(BANKS):
        b += bytes([0xA9, 1 + n % 3, 0x53, 4]) + bank(3, n) + tr(0x73, 0x4000, 0x6000, 0x2000)
        ram[n][:] = data[n % 3 * 0x2000:][:0x2000]
    for page in range(2, 6):
        b += bank(page, page)
    count = 0
    while len(b) < 0x1D80 and count < 220:
        count += 1
        if r.random() < .4:
            b += bank(r.randrange(2, 6), r.randrange(BANKS))
        n = r.choice((1, 2, 3, 8, r.randrange(14, 80), r.randrange(14, 80), 255, 256, 0x1000, 0x2000, 0x2001, 0x4000, 0x7800, r.randrange(1, 0x100), r.randrange(1, 0x7000)))
        # Often start close to a border
        at = lambda size: min(0xC000 - size, max(0x4000, r.choice((0x4000, 0x6000, 0x8000, 0xA000)) + r.choice((0, 0, -1, -2, 1, -r.randrange(300)))))
        src, dst, kind = at(n), at(n), r.randrange(6)
        if r.random() < .5:	# LDX #5 / DEX / BNE / INC $40 / RTS, several times
            code = bytes.fromhex("a205cad0fde64060")
            page = r.randrange(2, 6)
            a = r.choice((dst, dst + n // 2, page * 0x2000 + r.randrange(0x1F00)))
            a = max(0x4000, min(a, 0xBFF8))
            if a % 0x2000 <= 0x1FF8:
                for i, v in enumerate(code):
                    b += bytes([0xA9, v, 0x8D, *W16(a + i)])
                    put(a + i, v)
                b += bytes([0x20, *W16(a)]) * 4
        if kind == 4:
            if r.random() < .3:
                dst = max(0x4000, min(0xC000 - n, src - r.randrange(1, 40)))
            b += tr(0xC3, src + n - 1, dst + n - 1, n)
            for i in range(n - 1, -1, -1):
                put(dst + i, get(src + i))
        elif kind == 5:	# some colors, and read them
            n = 2 * r.randrange(1, 300)
            src, dst, first = at(n), at(n), r.randrange(512)
            for port, k in ((0xE3, 0), (0xF3, 1)):
                b += bytes([0xA9, first & 255, 0x8D, 2, 4, 0xA9, first >> 8, 0x8D, 3, 4]) + (tr(port, src, 0x404, n) if not k else tr(port, 0x404, dst, n))
            sent = [get(src + i) for i in range(n)]
            for i in range(n):
                put(dst + i, sent[i] | (0xFE if i & 1 else 0))
        elif kind == 0:
            if r.random() < .3:	# fill
                dst = max(0x4000, min(0xC000 - n, src + r.choice((1, 1, 2, 3, 4))))
            if r.random() < .4:	# copy_up loads up to 32 bytes ahead
                dst = max(0x4000, min(0xC000 - n, src + r.choice((r.randrange(1, 6), r.randrange(6, 40), -r.randrange(1, 40)))))
            b += tr(0x73, src, dst, n)
            for i in range(n):
                put(dst + i, get(src + i))
        elif kind == 1:
            src = at(2)
            if r.random() < .3:
                src = min(0xBFFE, dst + r.randrange(n))
            b += tr(0xF3, src, dst, n)
            for i in range(n):
                put(dst + i, get(src + (i & 1)))
        else:
            to = r.randrange(0x7F00 - n // 2)
            b += bytes([3, 0, 0x13, to & 255, 0x23, to >> 8, 3, 2]) + tr(0xE3, src, 2, n)
            for i in range(n & ~1):
                vram[to * 2 + i] = get(src + i)
            n &= ~1
            if n:
                size = min(n, r.choice((2, 64, 600)))
                back, to = at(size), to + (n - size) // 2
                b += bytes([3, 1, 0x13, to & 255, 0x23, to >> 8, 3, 2]) + tr(0xF3, 2, back, size)
                for i in range(size):
                    put(back + i, vram[to * 2 + i])
    b += bytes([0xA9, 0x55, 0x8D, 0, 0x30, 0x80, 0xFE])
    rom = bytearray(0x2000)
    rom[:len(b)] = b
    rom[0x1FF6:] = bytes(W16(0xE000) * 5)
    return bytes(rom) + data, ram


def check(seed):
    rom, ram = card(seed)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "blocks.pce").write_bytes(rom)
        path = tmp / "work"
        path.mkdir()
        games.build(path, tmp / "blocks.pce", "CD_MEMORY=1", "BOOT_HUCARD=1")
        games.run(path, 2500, "--dump", "ram", "ram")
        out = (path / "ram").read_bytes()
        at = games.symbols(path)["_cd_ram"] + (0x80 - 0x68) * 0x2000
    assert out[0x3000] == 0x55, f"seed {seed}: the card did not get to its end"
    got, want = out[at:at + BANKS * 0x2000], b"".join(ram)
    bad = [n for n in range(len(want)) if got[n] != want[n]]
    assert not bad, f"seed {seed}: {len(bad)} bytes differ, first {0x80 + bad[0] // 0x2000:02X}:{bad[0] % 0x2000:04X}"
    return f"seed {seed}: 64 KiB match"


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--seeds", type=int, default=8)
    args = p.parse_args()
    with ThreadPoolExecutor(8) as pool:
        for text in pool.map(check, range(args.seeds)):
            print(text)
