"""Check VCE byte writes, transfers (TIA to $0404) and physical palette timing.

usage: palette.py [--seeds N]

Each card sends random parts of a palette in work RAM, at any alignment and
length and past the last color, changing a few bytes in between. The table of
guest colors must end up as computed here. Check the converted values in
TETSU too, with pcfxemu logging writes that would cause visible dots.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import random
import struct
import tempfile

import cdcopy
import games
from raster import reg

W16 = lambda a: [a & 255, a >> 8]


def card(seed):
    r = random.Random(seed)
    data = bytearray(r.randbytes(0x600))
    colors = [None] * 512
    b = bytearray([0x78, 0xD4, 0xA9, 0xFF, 0x53, 1, 0xA9, 0xF8, 0x53, 2, 0xA9, 1, 0x53, 4, 0xA2, 0xFF, 0x9A])
    # Full size so the border doesn't borrow entries 0 and $110.
    b += reg(10, 0x0202) + reg(11, 0x031f) + reg(12, 0x0f02) + reg(13, 0xef) + reg(14, 3)
    b += bytes.fromhex("9c 00 04")  # enable 7up planes, unlike the PC-FX BIOS palette clear
    b += bytes([0x73, *W16(0x4000), *W16(0x2200), *W16(0x600)])
    first = True
    while len(b) < 0x1E00:
        for _ in range(r.randrange(4)):
            n, v = r.randrange(0x600), r.randrange(256)
            data[n] = v
            b += bytes([0xA9, v, 0x8D, *W16(0x2200 + n)])
        # All colors once, then mostly the same place again
        start = 0 if first else r.choice((0, 0, 2, r.randrange(512)))
        src = 0 if first else r.choice((0, 2 * start, r.randrange(0x200))) % 0x200
        size = 1024 if first else r.choice((1024, 512, 32, 30, 2 * r.randrange(1, 512)))
        first = False
        b += bytes([0xA9, start & 255, 0x8D, 2, 4, 0xA9, start >> 8, 0x8D, 3, 4])
        b += bytes([0xE3, *W16(0x2200 + src), *W16(0x0404), *W16(size)])
        for k in range(size // 2):
            colors[(start + k) % 512] = struct.unpack_from("<H", data, src + 2 * k)[0] & 0x1FF
    # Change just the high byte at 511, wrap to 0, write just its low
    # byte and read it back immediately. No further writes to the VCE.
    colors[511] ^= 0x100
    colors[0] ^= 0xff
    b += bytes.fromhex("a9 ff 8d 02 04 8d 03 04")
    b += bytes([0xa9, colors[511] >> 8, 0x8d, 5, 4, 0xa9, colors[0] & 255, 0x8d, 4, 4])
    b += bytes.fromhex("ad 04 04 85 10 ad 05 04 85 11 80 fe")
    rom = bytearray(0x4000)
    rom[:len(b)] = b
    rom[0x1FF6:0x2000] = bytes(W16(0xE000) * 5)
    # data as it was in the beginning
    rom[0x2000:0x2600] = random.Random(seed).randbytes(0x600)
    return bytes(rom) * 4, colors


def check(seed):
    rom, colors = card(seed)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "palette.pce").write_bytes(rom)
        path = tmp / "work"
        path.mkdir()
        games.build(path, tmp / "palette.pce")
        games.run(path, 1500, "--dump", "ram", "ram", "--state-out", "state",
                  env=dict(os.environ, PCFX_PALETTE_DOTS="1", PCFX_PALETTE_DOTS_LOG="1"))
        dots = [line for line in (path / "run.log").read_text().splitlines()
                if "[PALDOT]" in line and " pm 0000 " not in line]
        assert not dots, f"seed {seed}: {len(dots)} visible writes, first {dots[0]}"
        ram = (path / "ram").read_bytes()
        symbols = games.symbols(path)
        got = struct.unpack_from("<512H", ram, symbols["_vce_palcache"])
        assert struct.unpack_from("<H", ram, 0x2010)[0] == colors[0] | 0xfe00
        yuv = struct.unpack_from("<512H", ram, symbols["_rgb2yuv_tbl"])
        _, palette = cdcopy.state(path)
        assert palette == struct.pack("<512H", *(yuv[c] for c in colors)), f"seed {seed}: stale TETSU colors"
    bad = [n for n in range(512) if got[n] != colors[n]]
    assert not bad, f"seed {seed}: {len(bad)} colors differ, first {bad[0]}: {got[bad[0]]:03x} for {colors[bad[0]]:03x}"
    return f"seed {seed}: 512 guest and TETSU colors match, no palette dots"


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--seeds", type=int, default=6)
    args = p.parse_args()
    with ThreadPoolExecutor(6) as pool:
        for text in pool.map(check, range(args.seeds)):
            print(text)
