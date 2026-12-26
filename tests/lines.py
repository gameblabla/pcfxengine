"""Check the native version of the raster interrupt handler of Valis (jit_lines).

usage: lines.py [--seeds N] [--first N] [--defs ...]

The handler takes BXR from a table on every line. Generated cards run it from ROM
and CD RAM with its variables and tables at random places, while the main program
waits in one of several loops or works.

First both cores have to agree in every frame, see lockstep.py. That covers one
interrupt at a time. In normal builds the lines of a frame are done together if the
guest is waiting. So the second part compares the picture with a build that
leaves all to the translated code (NO_KERNELS), and the third checks that this is faster.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import sys
import tempfile

import lockstep
import raster
import speed

W = lambda a: [a & 255, a >> 8]
WAITS = 5	# kinds of main program that wait, the others work


def handler(at, v, mask, vblank):
    """The code at address `at` with the VBlank part in the middle, as on the disc."""
    far = at + 20 + len(vblank)
    b = [0x48, 0xDA, 0x5A, 0x9C, *W(v["wait"]), 0xAD, 0, 0, 0x85, v["status"], 0xA5, v["status"], 0x29, mask,
         0xD0, 3, 0x4C, *W(far), *vblank]
    sub, calc = far + 0x12, far + 0x29
    b += [0xA5, v["status"], 0x29, 4, 0xF0, 3, 0x20, *W(sub), 0xA5, v["select"], 0x8D, 0, 0, 0x7A, 0xFA, 0x68, 0x40]
    b += [0x20, *W(calc), 3, 7, 0xE3, *W(v["bxr"]), 2, 0, 2, 0, 0x60, 3, 6, 0xE3, *W(v["rcr"]), 2, 0, 2, 0, 0x60]
    b += [0xAC, *W(v["index"]), 0xB1, v["table"], 0x18, 0x6D, *W(v["base"]), 0x85, v["bxr"] & 255,
          0xC8, 0xB1, v["table"], 0x6D, *W(v["base"] + 1), 0x85, (v["bxr"] & 255) + 1]
    b += [0xAD, *W(v["line"]), 0x38, 0xED, *W(v["end"]), 0xAD, *W(v["line"] + 1), 0xED, *W(v["end"] + 1), 0x90, 0x0E]
    b += [0x73, *W(v["start"]), *W(v["line"]), 2, 0, 0x73, *W(v["base"]), *W(v["bxr"]), 2, 0]
    b += [0x73, *W(v["line"]), *W(v["rcr"]), 2, 0, 0x44, 0xBD, 0xEE, *W(v["line"]), 0xD0, 3, 0xEE, *W(v["line"] + 1)]
    b += [0x98, 0x1A, 0xCD, *W(v["count"]), 0x90, 1, 0x62, 0x8D, *W(v["index"]), 0x60]
    return b


def card(seed, still=False, wait=None):
    """still: nothing changes from frame to frame, so that pictures can be compared."""
    r = random.Random(seed)
    zp = r.sample(range(0x20, 0x70, 2), 5)
    v = dict(zip(("status", "select", "table"), zp)) | {"bxr": 0x2000 | zp[3], "rcr": 0x2000 | zp[4]}
    places = r.sample(range(0x2300, 0x3E00, 4), 7)
    v |= dict(zip(("wait", "index", "base", "line", "end", "start", "count"), (p + r.randrange(2) for p in places)))
    ram = r.random() < .5
    page = 0x6000 if ram else 0xE000
    at, table = 0x1400 + r.randrange(0x100), 0x1800 + r.randrange(0x300)
    size = 2 * r.randrange(1, 100)
    first = r.randrange(0x40, 0x60)
    last = r.randrange(first + 1, first + 180)
    if still: first, last = 0x42, 0x40 + r.randrange(200, 232)
    kind = r.randrange(WAITS + 2) if wait is None else wait

    code = raster.setup()
    code[:0] = b"\x78\xd4\xd8\xa9\xff\x53\x01\xa9\xf8\x53\x02\xa9\x00\x53\x40"
    if ram:	# bank 0 to $6000
        code += bytes([0xA9, 0x82, 0x53, 8, 0x73, *W(0xE000), *W(0x6000), 0, 0x20])

    def put(a, x):
        code.extend((0xA9, x & 255, 0x8D, *W(a)))

    def put16(a, x):
        put(a, x)
        put(a + 1, x >> 8)

    base = r.randrange(0x400)
    for name, x in (("base", base), ("line", first), ("end", last), ("start", first), ("table", (0x6000 if ram else 0xE000) + table)):
        put16(v[name] if v[name] > 255 else 0x2000 | v[name], x)
    put(v["count"], size)
    put(v["index"], 0)
    put(0x2000 | v["select"], 0)
    for a in 0x2010, 0x2011, 0x2012: put(a, 0)
    # The interrupt vectors stay in ROM, one jumps to the handler.
    code += raster.reg(7, base) + raster.reg(8, 0) + raster.reg(6, first) + raster.reg(5, 0x8C)
    timer = not still and r.random() < .5
    if timer:
        put(0x0C00, r.randrange(1, 60))
        put(0x0C01, 1)
    code += bytes((0xA9, 1 if timer else 5, 0x8D, 2, 0x14, 0x58))
    loop = 0xE000 + len(code)
    J = lambda *x: code.extend(x)
    sub = 0xFF00
    if kind == 0: J(0xA5, 0x10, 0xC5, 0x10, 0xF0, 0xFC, 0x80, 0xF8)			# LDA / CMP / BEQ
    elif kind == 1: J(0xA9, 0, 0x20, *W(sub), 0xB0, 3, 0x4C, *W(loop), 0x80, 0xF6)	# calls that save registers
    elif kind == 2: J(0xA6, 0x10, 0x8A, 0xC5, 0x10, 0xD0, 0xFB, 0x80, 0xFA)
    elif kind == 3: J(0x20, *W(sub), 0x80, 0xFB)
    elif kind == 4:	# as before the title of Valis: the carry on the way in is not the one of the loop, and is never read
        # LDX $10 / LDA #0 / PHA / PLP / TXA / CMP $10 / BEQ to the TXA / CLC / LDA #0 / BRA
        J(0xA6, 0x10, 0xA9, 0, 0x48, 0x28, 0x8A, 0xC5, 0x10, 0xF0, 0xFB, 0x18, 0xA9, 0, 0x80, 0xF0)
    elif kind == 5: J(0xE6, 0x11, 0xD0, 0xFC, 0xE6, 0x12, 0x20, *W(sub), 0x80, 0xF5)
    else: J(0xA2, 9, 0xCA, 0xD0, 0xFD, 0xE6, 0x11, 0x20, *W(sub), 0x4C, *W(loop))
    assert len(code) < 0x400

    vblank = [0xE6, 0x10, 0x9C, *W(v["index"]), 0x73, *W(v["start"]), *W(v["line"]), 2, 0, 0xEE, *W(v["line"])]
    if not still:	# scroll, and move the first line
        vblank += [0xEE, *W(v["base"]), 0xA5, 0x10, 0x29, 0x1F, 0x09, 0x40, 0x8D, *W(v["start"])]
    vblank += [3, 7, 0xE3, *W(v["base"]), 2, 0, 2, 0, 3, 6, 0xE3, *W(v["start"]), 2, 0, 2, 0]
    vblank += [0xA5, v["select"], 0x8D, 0, 0, 0x7A, 0xFA, 0x68, 0x40]
    # With $08, as in half of the programs, a VBlank ends up in the second part.
    h = handler(page + at, v, 0x20 if still or r.random() < .75 else 0x08, vblank)
    image = bytearray(r.randbytes(0x2000))
    image[:len(code)] = code
    image[at:at + len(h)] = h
    # PHY / LDA $14 / STA $14 / PLY / CLC / RTS
    image[0x1F00:0x1F09] = bytes((0x5A, 0xA5, 0x14, 0x85, 0x14, 0x7A, 0x18, 0x60, 0))
    image[0x1F20:0x1F27] = bytes((0x48, 0x8D, 3, 0x14, 0x68, 0x40, 0))
    image[0x1FF6:] = bytes(W(0xFF20) + W(page + at) + W(0xFF20) + W(0xFF20) + W(0xE000))
    return bytes(image * 8)


def picture(seed):
    """Video of a card with and without the native handler."""
    image = card(seed, still=True, wait=seed % WAITS)
    with ThreadPoolExecutor(2) as pool:
        a, b = pool.map(lambda defs: raster.record("jit", image, "CD_MEMORY=1", "BOOT_HUCARD=1", defs=defs), ("", "-DNO_KERNELS=1"))
    usual = [max(set(x[0]), key=x[0].count) for x in (a, b)]
    odd = [sum(f != u for f in x[0]) for x, u in zip((a, b), usual)]
    lines = [usual[0][i*256:i*256 + 256] for i in range(228)]
    wrong = sum(usual[0][i*256:i*256 + 256] != usual[1][i*256:i*256 + 256] for i in range(228))
    return seed, wrong, odd, len(set(lines)), a[1], b[1]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--first", type=int, default=0)
    p.add_argument("--seeds", type=int, default=12)
    p.add_argument("--pictures", type=int, default=WAITS)
    p.add_argument("--cores", default="asm,jit")
    p.add_argument("--guest", type=int, default=200)
    p.add_argument("--frames", type=int, default=2500)
    p.add_argument("--defs", default="", help="extra defines for the second core")
    args = p.parse_args()
    args.loose = True	# the native handler is left out otherwise
    ok = True
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(5) as pool:
        cards = []
        for seed in range(args.first, args.first + args.seeds):
            cards.append(Path(tmp) / f"seed{seed}.pce")
            cards[-1].write_bytes(card(seed))
        results = pool.map(lambda c: lockstep.check(c, args, "CD_MEMORY=1", "BOOT_HUCARD=1"), cards)
        pictures = pool.map(picture, range(args.first, args.first + args.pictures))
        for good, text in results:
            print(text, flush=True)
            ok &= good
        for seed, wrong, odd, kinds, fast, slow in pictures:
            print(f"picture {seed}: {wrong} of 228 lines differ, {kinds} kinds of lines, unsteady frames {odd[0]} "
                  f"(translated code: {odd[1]}), speed {100*fast:.0f}% (translated code: {100*slow:.0f}%)", flush=True)
            ok &= not wrong and kinds > 5 and odd[0] <= odd[1] + 4 and fast > .97 and slow < .9
    sys.exit(not ok)


if __name__ == "__main__":
    main()
