"""Random operations of a guest on the Arcade Card, compared with a model.

usage: arcade.py [seed ...]

A generated disc has a program that uses all ports, single accesses in several addressing
modes and block transfers. Addresses are close to the borders between main RAM, KRAM
and the VRAM of 7up-B, where io/arcade.c changes from one to the other. What it reads goes to
CD RAM, which is compared after the run.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tempfile

import cdboot
from headless import EMU, NM, ROOT

RESULTS = 0x8000	# guest address, banks 6C and 6D in pages 4 and 5
ROOM = 0x3E00
# The multiplication of Sapphire with a table on the card, see mul_at in jit.c. The upper byte of its address is at 14.
MUL = bytes.fromhex("a500 0a 8d321a a501 2a 8d331a 62 6900 8d341a ad301a 8502 ad301a 8503 60")
MUL_AT = 0x4010
# Start of the pages in KRAM and 7up-B, see cdmem.h, and the ends of the card
MAIN = 0x200000 - 0x80000 - (0x4000 + 0x24000) * 2 - 0x20000
BORDERS = [0, 0x2000, 0x40000, MAIN, MAIN + 0x80000, MAIN + 0x88000, 0x1E0000, 0x1F0000, 0x200000]


class Card:
    def __init__(self):
        self.ram = {}
        self.ports = [dict(base=0, offset=0, step=0, control=0) for _ in range(4)]
        self.latch = 0

    def address(self, p):
        a = p["base"]
        if p["control"] & 2:
            a += p["offset"] + (0xFF0000 if p["control"] & 8 else 0)
        return a & 0x1FFFFF

    def advance(self, p):
        if p["control"] & 1:
            if p["control"] & 16:
                p["base"] = (p["base"] + p["step"]) & 0xFFFFFF
            else:
                p["offset"] = (p["offset"] + p["step"]) & 0xFFFF

    def read(self, n):
        p = self.ports[n]
        v = self.ram[self.address(p)]
        self.advance(p)
        return v

    def write(self, n, v):
        p = self.ports[n]
        self.ram[self.address(p)] = v
        self.advance(p)

    def add(self, p, when):
        if p["control"] & 0x60 == when:
            p["base"] = (p["base"] + p["offset"] + (0xFF0000 if p["control"] & 8 else 0)) & 0xFFFFFF

    def reg(self, n, r, v):
        p = self.ports[n]
        if 2 <= r <= 4:
            s = (r - 2) * 8
            p["base"] = p["base"] & ~(255 << s) | v << s
        elif r in (5, 6):
            s = (r - 5) * 8
            p["offset"] = p["offset"] & ~(255 << s) | v << s
            self.add(p, 0x20 if r == 5 else 0x40)
        elif r in (7, 8):
            s = (r - 7) * 8
            p["step"] = p["step"] & ~(255 << s) | v << s
        elif r == 9:
            p["control"] = v & 0x7F
        elif r == 10:
            self.add(p, 0x60)

    def get(self, n, r):
        p = self.ports[n]
        return [p["base"], p["base"] >> 8, p["base"] >> 16, p["offset"], p["offset"] >> 8, p["step"],
                p["step"] >> 8, p["control"]][r - 2] & 255


def program(seed):
    """Code for $4000 on with the data that it copies, and the expected results"""
    rng = random.Random(seed)
    card, code, out = Card(), bytearray(), bytearray()
    data = bytes(rng.randrange(256) for _ in range(512))
    source = 0x5E00

    def emit(*b):
        code.extend(b)

    def sta(a):
        emit(0x8D, a & 255, a >> 8)

    def reg(n, r, v):
        emit(0xA9, v)
        sta(0x1A00 | rng.choice((0, 0x40)) | n << 4 | r)
        card.reg(n, r, v)

    def setup(n, a, step, control):
        """Point port n to a, the way that control asks for"""
        reg(n, 9, 0)
        offset = rng.randrange(0xF000) if control & 2 else 0	# never wraps, other ways to read would differ
        if control & 8:
            offset |= 0x8000	# as games use it: negative
        base = a - offset + (0x10000 if control & 8 else 0) & 0xFFFFFF if control & 2 else a
        for r, v in zip(range(2, 9), (base, base >> 8, base >> 16, offset, offset >> 8, step, step >> 8)):
            reg(n, r, v & 255)
        reg(n, 9, control)

    def keep(v):
        """STA to the next result"""
        sta(RESULTS + len(out))
        out.append(v)

    def block(op, a, b, n):
        emit(op, a & 255, a >> 8, b & 255, b >> 8, n & 255, n >> 8)

    def window(size):
        """Offset in page 6 for a block, often over $0800-$17FF or on into page 7"""
        return rng.choice((rng.randrange(0x2000), 0x2000 - rng.randrange(1, size + 1), 0x7F0, 0x17F0))

    emit(0x78, 0xD4, 0x4C, MUL_AT + len(MUL) & 255, MUL_AT + len(MUL) >> 8)
    code.extend(bytes(MUL_AT - 0x4000 - len(code)) + MUL)
    # Banks 6C and 6D in pages 4 and 5, port banks 40 to 43 in page 6 as needed
    emit(0xA9, 0x6C, 0x53, 0x10, 0xA9, 0x6D, 0x53, 0x20)
    emit(0xAD, 0xFF, 0x1A)
    keep(0x51)
    while len(code) < 0x1B00 and len(out) < ROOM - 600:
        n, kind = rng.randrange(4), rng.randrange(11)
        a = max(0, min(0x1FFE00, rng.choice(BORDERS) + rng.randrange(-300, 200)))
        control = rng.choice((0x11, 0x13, 0x03, 0x01 | 2, 0x1B, 0x0B))
        if kind < 5:	# write a block in one way, read it in another
            size = rng.choice((1, 2, 3, 32, 33, 127, 256, 257, 300))
            step = rng.choice((1, 1, 1, 2, 3)) if size < 100 else 1
            setup(n, a, step, control)
            at = rng.randrange(512 - size + 1)
            for i in range(size):
                card.write(n, data[at + i])
            how = rng.randrange(4)
            emit(0xA9, 0x40 | n, 0x53, 0x40)	# page 6
            if how == 0:
                block(0xD3, source + at, 0x1A00 | n << 4, size)	# TIN
            elif how == 1:
                block(0xE3, source + at, 0x1A00 | n << 4, size)	# TIA
            elif how == 2:
                block(0x73, source + at, 0xC000 + rng.randrange(0x1000), size)	# TII to the bank
            else:
                block(0xD3, source + at, 0xD234, size)
            m = rng.randrange(4)
            setup(m, a, step, rng.choice((0x11, 0x13, 0x03)))
            how = rng.randrange(3)
            emit(0xA9, 0x40 | m, 0x53, 0x40)
            if how == 0:
                block(0xF3, 0x1A00 | m << 4, RESULTS + len(out), size)	# TAI
            elif how == 1:
                block(0x73, 0xC123, RESULTS + len(out), size)	# TII
            else:
                emit(0xA2, size & 255, 0xA0, 1 if size & 255 else 0)	# LDX, a loop with LDA $C000 / STA abs,X
                size = min(size, 40)
                code[-3:] = bytes((0, 0xA0, 0))
                loop = len(code)
                to = RESULTS + len(out)
                emit(*rng.choice(((0xAD, 0, 0xC0), (0xBD, 0, 0xC0), (0xAD, 0 | m << 4, 0x1A))))
                emit(0x9D, to & 255, to >> 8, 0xE8, 0xE0, size, 0xD0, loop - len(code) - 8 & 255)
            for i in range(size):
                out.append(card.read(m))
        elif kind == 5:	# registers
            setup(n, a, rng.randrange(0x10000), rng.choice((0x20, 0x40, 0x60, 0x28, 0x48, 0x68, 0x11)))
            if rng.random() < .8:
                reg(n, rng.choice((5, 6, 10)), rng.randrange(256))
            for r in range(2, 10):
                emit(0xAD, n << 4 | r, 0x1A)
                keep(card.get(n, r))
            reg(n, 9, 0)
        elif kind == 9:	# words to VRAM in a loop, which gets translated, and back
            words, turns = rng.choice(((1, 9), (2, 7), (4, 5), (5, 5), (8, 4)))
            step = rng.choice((1, 1, 1, 2))
            size = 2 * words * turns * step
            setup(n, a, 1, 0x11)
            at = rng.randrange(512 - size + 1)
            for i in range(size):
                card.write(n, data[at + i])
            block(0xD3, source + at, 0x1A00 | n << 4, size)
            setup(n, a, step, rng.choice((0x11, 0x13, 0x03, 0x02)))
            emit(0x03, 0, 0x13, 0, 0x23, 0x60, 0x03, 2, 0xA0, turns)
            loop = len(code)
            for _ in range(words):
                for to in 2, 3:
                    emit(0xAD, n << 4, 0x1A, 0x8D, to, 0)
            emit(0x88, 0xF0, 3, 0x4C, loop & 255, 0x40 + (loop >> 8))	# only a jump gets the loop translated
            got = [card.read(n) for _ in range(2 * words * turns)]
            emit(0x03, 1, 0x13, 0, 0x23, 0x60, 0x03, 2)
            keep(got[-1])	# A still has the last byte
            for i, v in enumerate(got):
                emit(0xAD, 2 + (i & 1), 0)
                keep(v)
        elif kind == 8:	# through two pages with a port each
            m = (n + rng.randrange(4)) % 4
            size = rng.choice((2, 33, 256, 300))
            for port in {n, m}:
                setup(port, a if port == n else max(0, a - 0x4000), 1, rng.choice((0x11, 0x13)))
            emit(0xA9, 0x40 | n, 0x53, 0x40, 0xA9, 0x40 | m, 0x53, 0x80)	# pages 6 and 7
            at, w = rng.randrange(512 - size + 1), window(size)
            block(0x73, source + at, 0xC000 + w, size)	# TII
            for i in range(size):
                card.write(n if w + i < 0x2000 else m, data[at + i])
            for port in {n, m}:
                setup(port, a if port == n else max(0, a - 0x4000), 1, rng.choice((0x11, 0x13)))
            emit(0xA9, 0x40 | n, 0x53, 0x40, 0xA9, 0x40 | m, 0x53, 0x80)
            block(0x73, 0xC000 + w, RESULTS + len(out), size)
            for i in range(size):
                out.append(card.read(n if w + i < 0x2000 else m))
        elif kind == 10:	# products from a table, most of them where the native version does it
            high = rng.choice((0x1E, 0x1E, 0x1E, 0x00, 0x18, 0x1C))
            emit(0xA9, high)
            sta(MUL_AT + 14)
            args = [(rng.randrange(256), rng.randrange(256)) for _ in range(3)]
            for x, y in args:
                setup(n, (high << 16) + 2 * (y << 8 | x), 1, 0x11)
                for v in rng.randrange(256), rng.randrange(256):
                    emit(0xA9, v)
                    sta(0x1A00 | n << 4)
                    card.write(n, v)
            setup(3, 0, rng.choice((1, 1, 1, 2)), rng.choice((0x11, 0x11, 0x11, 0x01, 0x13)))
            for _ in range(3):
                for x, y in args:
                    if rng.random() < .2:	# half a word waits
                        m, v = rng.randrange(3), rng.randrange(256)
                        setup(m, 0x1D0000 + 2 * rng.randrange(0x4000), 1, 0x11)
                        emit(0xA9, v)
                        sta(0x1A00 | m << 4)
                        card.write(m, v)
                    emit(0xA9, x, 0x85, 0, 0xA9, y, 0x85, 1, 0x20, MUL_AT & 255, MUL_AT >> 8)
                    a = (high << 16) + 2 * (y << 8 | x)
                    for r in 2, 3, 4:
                        card.reg(3, r, a >> 8 * (r - 2) & 255)
                    if any(card.address(card.ports[3]) + i * card.ports[3]["step"] & 0x1FFFFF not in card.ram for i in range(2)):
                        # not written by this program: the values are unknown, but the port still moves on
                        card.advance(card.ports[3])
                        card.advance(card.ports[3])
                    else:
                        low, v = card.read(3), card.read(3)
                        emit(0x08)	# PHP
                        keep(v)	# A
                        emit(0xA5, 2)
                        keep(low)
                        emit(0x68, 0x29, 0xC3)	# N, V, Z and C
                        keep(v & 0x80 | (not v) << 1)
                    for r in 2, 3, 4:
                        emit(0xAD, 0x30 | r, 0x1A)
                        keep(card.get(3, r))
        elif kind == 6:	# shifter
            card.latch = rng.randrange(1 << 32)
            for i in range(4):
                emit(0xA9, card.latch >> 8 * i & 255)
                sta(0x1AE0 + i)
            v = rng.randrange(1, 16)
            emit(0xA9, v)
            if rng.random() < .5:
                sta(0x1AE4)
                card.latch = card.latch >> 16 - v if v & 8 else card.latch << v & 0xFFFFFFFF
            else:
                sta(0x1AE5)
                left = 16 + v if v & 8 else v
                card.latch = (card.latch << left | card.latch >> 32 - left) & 0xFFFFFFFF
            for i in range(4):
                emit(0xAD, 0xE0 + i, 0x1A)
                keep(card.latch >> 8 * i & 255)
        else:	# single bytes through the bank and the registers
            setup(n, a, 1, 0x11)
            emit(0xA9, 0x40 | n, 0x53, 0x40)
            for _ in range(5):
                v = rng.randrange(256)
                emit(0xA9, v)
                sta(rng.choice((0xC000, 0xDFFF, 0x1A00 | n << 4, 0x1A01 | n << 4)))
                card.write(n, v)
            setup(n, a, 1, 0x11)
            for _ in range(5):
                emit(0xAD, rng.choice((0, 77)), 0xC0)
                keep(card.read(n))
    emit(0xA9, 0xA5)
    keep(0xA5)
    emit(0x80, 0xFE)
    assert len(code) <= source - 0x4000
    code.extend(bytes(source - 0x4000 - len(code)))
    return bytes(code) + data, bytes(out)


def make_disc(path, code):
    cdboot.make_disc(path)
    track = bytearray((path / "game.bin").read_bytes())
    track[2048:2048+13] = bytes.fromhex("00 00 02 04 00 40 00 40 00 01 02 03 04")
    track[4096:4096+len(code)] = code
    (path / "game.bin").write_bytes(track)


def check(seed, boot):
    code, expected = program(seed)
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        make_disc(path, code)
        (path / "pad").write_text(cdboot.menu_pad())
        subprocess.run([EMU, "--save-dir", ".", boot / "boot.cue", "--auto-run", "--commands", "pad", "--swap-disc", "1400", "game.cue",
                        "--frames", "2300", "--dump", "ram", "ram"], cwd=path, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        ram = (path / "ram").read_bytes()
    names = {p[2]: int(p[0], 16) for p in map(str.split, subprocess.check_output(
        [NM, "fxeng.elf"], cwd=boot, text=True).splitlines()) if len(p) == 3}
    at = next(v for k, v in names.items() if k.lstrip("_") == "cd_ram") + 4 * 0x2000
    got = ram[at:at + len(expected)]
    bad = [i for i in range(len(expected)) if got[i] != expected[i]]
    return seed, len(expected), bad, [(got[i], expected[i]) for i in bad[:4]]


def main():
    seeds = [int(s) for s in sys.argv[1:]] or range(8)
    with tempfile.TemporaryDirectory() as tmp:
        boot = Path(tmp)
        shutil.copytree(ROOT / "src", boot / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        shutil.copy(ROOT / "Makefile", boot)
        (boot / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
        subprocess.run(["make", "-sj8", "HUCARD=", "CD_MEMORY=2"], cwd=boot, check=True)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=boot, check=True, stdout=subprocess.DEVNULL)
        failed = 0
        with ThreadPoolExecutor(6) as pool:
            for seed, n, bad, first in pool.map(lambda s: check(s, boot), seeds):
                print(f"seed {seed}: {n} results, {len(bad)} wrong", f"at {bad[:4]}, (got, expected) {first}" if bad else "")
                failed |= bool(bad)
    return failed


if __name__ == "__main__":
    sys.exit(main())
