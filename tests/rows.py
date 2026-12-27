"""Check the native version of the raster interrupt routine of Ginga Fukei Densetsu Sapphire (rows in bios.c).

usage: rows.py [--seeds N] [--first N]

The routine takes BYR from a table on every line of a zone. Generated discs hang it into the raster interrupt of the CD
BIOS, with random tables and zones over a background where every line is different, while the main program waits or
works. The picture and what the routine leaves behind have to be the same as in a build that leaves it to the guest
code (NO_KERNELS), and the main program has to get further.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tempfile

import cdboot
from headless import EMU, NM, ROOT
import raster

W = lambda a: [a & 255, a >> 8]
AT = 0x35AA
# It calls $368F to ask for the interrupt of the next zone, and $36B5 to set its scroll. Those are our own here.
ROUTINE = bytes.fromhex("""
    a659b58a10034c5e360aa8b9c4358dc235b9c5358dc3354c0000f435cc35e135fa35a9058d0000a5f3094085f38d0200a5f48d03008013a9
    058d0000a5f329bf85f38d0200a5f48d0300e659e84c8f36a5c5f0f6434048a91d1865425340a5c3d008b56a85c6b57a85c7e6c6d002e6c7
    a5c638f56ba5c7f57b900444cd8031a4c3b900d98d1222a9068d0000a5c68d0200a5c78d0300c6c5d01420b536ad12221865bf8d1222ad13
    2269008d1322e6c368534060
""")
START, FRAMES = 2300, (10, 11, 20, 40)
STEADY = *range(10, 40), 40	# the native version: one late line in 20 frames is an error


def program(seed):
    r = random.Random(seed)
    first = 0x40 + r.randrange(2, 100)
    rows = r.randrange(3, min(200, 0x40 + 222 - first))
    end = first + rows + r.choice((0, 0, 20, 20, 20, -r.randrange(1, rows)))
    index = r.choice((0, 0, 0, r.randrange(1, 40)))
    kind = r.randrange(3)
    y = r.randrange(256)
    table = [r.randrange(256) if kind == 0 else (y + i * 2 if kind == 1 else 0xED) & 255 for i in range(256)]
    if kind == 1 and rows > 20: table[rows // 2:] = [(table[rows // 2] + i // 7) & 255 for i in range(256 - rows // 2)]

    code = bytearray(raster.setup())
    put = lambda a, v: code.extend((0xA9, v & 255, 0x8D, *W(a)))
    # Banks 80 to 83 are in pages 2 to 5
    code += bytes([0xA9, 0x85, 0x53, 0x40, 0x73, *W(0x5000), *W(0xD900), 0, 1])
    code += bytes([0x73, *W(0x5100), *W(AT), *W(len(ROUTINE)), 0x73, *W(0x5200), *W(0x368F), 0, 1, 0x73, *W(0x5300), *W(0x3500), 0x80, 0])
    put(0x2042, 0x68)
    put(0x2208, 0x00)	# VBlank
    put(0x2209, 0x35)
    put(0x220A, AT)
    put(0x220B, AT >> 8)
    for a in range(0x220C, 0x2212): put(a, 0)
    put(0x20BF, r.randrange(256))
    put(0x20F3, 0x8C)
    put(0x20F4, 0)
    put(0x20F5, 0x50)
    for a in 0x2010, 0x2011, 0x2012, 0x2013: put(a, 0)
    put(0x1402, 5)
    code += raster.reg(5, 0x8C) + b"\x58"
    loop = 0x4000 + len(code)
    if seed & 1: code += bytes((0xE6, 0x11, 0xD0, 0xFC, 0xE6, 0x12, 0xD0, 0xF8, 0xE6, 0x13, 0x80, 0xF4))	# counts
    else: code += bytes((0xA5, 0x10, 0xC5, 0x10, 0xF0, 0xFC, 0x80, 0xF8))	# waits
    assert len(code) < 0x1000

    # $368F: note where it stands, no more interrupts
    end_zone = bytes((0x03, 6, 0x13, 0, 0x23, 0, 0xAD, 0x12, 0x22, 0x8D, 0x00, 0x34, 0xA5, 0xC3, 0x4C, 0xC0, 0x36))
    rest = bytes((0x8D, 0x01, 0x34, 0xA5, 0xC5, 0x8D, 0x02, 0x34, 0xA5, 0xC6, 0x8D, 0x03, 0x34, 0xA5, 0xC7, 0x8D, 0x04, 0x34,
                  0xAD, 0x13, 0x22, 0x8D, 0x05, 0x34, 0xEE, 0x06, 0x34, 0x60))
    stubs = bytearray(0x100)
    stubs[:len(end_zone)] = end_zone
    stubs[0x26] = 0x60	# $36B5
    stubs[0x31:0x31 + len(rest)] = rest
    # The VBlank sets all of it up again
    v = bytearray((0xE6, 0x10))
    for a, x in ((0x59, 0), (0xC3, index), (0xC5, rows), (0xC6, first), (0xC7, first >> 8), (0x6A, first), (0x7A, first >> 8),
                 (0x6B, end), (0x7B, end >> 8), (0x8A, 3)):
        v += bytes((0xA9, x & 255, 0x85, a))
    for a, x in ((0x220E, r.randrange(256)), (0x220F, 0), (0x2212, r.randrange(256)), (0x2213, r.randrange(2))):
        v += bytes((0xA9, x, 0x8D, *W(a)))
    v += raster.reg(6, first) + b"\x60"
    assert len(v) <= 0x80
    image = bytearray(0x1400)
    image[:len(code)] = code
    image[0x1000:0x1100] = bytes(table)
    image[0x1100:0x1100 + len(ROUTINE)] = ROUTINE
    image[0x1200:0x1300] = stubs
    image[0x1300:0x1300 + len(v)] = v
    return bytes(image)


def build(path, defs, memory=2):
    shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
    shutil.copy(ROOT / "Makefile", path)
    (path / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
    subprocess.run(["make", "-sj8", "HUCARD=", f"CD_MEMORY={memory}", "TEST_DEFS=" + defs], cwd=path, check=True, stderr=subprocess.DEVNULL)
    subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=path, check=True, stdout=subprocess.DEVNULL)


def run(boot, disc, samples=FRAMES):
    """Picture, notes of the routine, what the main program counted and guest frames, at each of FRAMES"""
    out = []
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        (path / "pad").write_text(cdboot.menu_pad())
        emu = lambda *a: subprocess.run([EMU, "--save-dir", ".", *map(str, a)], cwd=path, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        emu(boot / "boot.cue", "--auto-run", "--commands", "pad", "--swap-disc", 1400, disc / "game.cue", "--frames", START, "--state-out", "state")
        for frames in samples:
            emu(disc / "game.cue", "--state-in", "state", "--frames", frames, "--dump", "ram", "ram", "--screenshot", "shot.png")
            ram = (path / "ram").read_bytes()
            out.append(((path / "shot.png").read_bytes(), ram[0x3400:0x3406], *(int.from_bytes(ram[x:y], "little") for x, y in ((0x2011, 0x2014), (0x1028, 0x102C)))))
    return out


def check(seed, builds):
    with tempfile.TemporaryDirectory() as tmp:
        disc = Path(tmp)
        cdboot.make_disc(disc)
        track = bytearray((disc / "game.bin").read_bytes())
        code = program(seed)
        track[2048:2048+13] = bytes.fromhex("00 00 02 04 00 40 00 40 00 01 02 03 04")
        track[4096:4096+len(code)] = code
        (disc / "game.bin").write_bytes(track)
        a, b = run(builds[0], disc, STEADY), run(builds[1], disc)
    # The guest code is so slow that a line of its picture may be late in some frames.
    return seed, len({x[0] for x in a}) == 1 and a[0][0] in {x[0] for x in b}, a[-1][1], b[-1][1], a[-1][2] - a[0][2] & 0xFFFFFF, b[-1][2] - b[0][2] & 0xFFFFFF, a[-1][3] - a[0][3], b[-1][3] - b[0][3]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--seeds", type=int, default=16)
    args = p.parse_args()
    ok, faster = True, 0
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(6) as pool:
        builds = [Path(tmp) / "native", Path(tmp) / "guest"]
        for x in builds: x.mkdir()
        list(pool.map(build, builds, ("", "-DNO_KERNELS=1")))
        for seed, same, a, b, work, slow, frames, few in pool.map(lambda s: check(s, builds), range(args.first, args.first + args.seeds)):
            good = same and a == b
            faster += work > slow * 1.1
            print(f"seed {seed}: picture {'same' if same else 'DIFFERS'}, left behind {a.hex()}{'' if a == b else ' INSTEAD OF ' + b.hex()}, "
                  f"counted {work} (guest code: {slow}), frames {frames} ({few})", flush=True)
            ok &= good
    ok &= faster * 4 >= args.seeds
    sys.exit(not ok)


if __name__ == "__main__":
    main()
