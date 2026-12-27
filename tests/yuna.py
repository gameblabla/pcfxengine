"""Compare Yuna-style raster interrupts with the same code run without native handlers.

A generated Super CD program scrolls at selected lines. Check the picture, the
line counter, both rewritten operands (including a carry), and callback count.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import tempfile

import cdboot
import raster
import rows


def program(kind):
    irq, sub = 0x4800 + kind * 13, 0x4501 + kind * 20
    first = 0x44
    lo, hi = sub + 0x75, sub + 0x77
    word = rows.W
    code = raster.setup()

    def put(a, x):
        code.extend((0xA9, x & 255, 0x8D, *word(a)))

    put(0x2202, irq)
    put(0x2203, irq >> 8)
    put(0x2241, 0)
    put(0x20F5, 0x42)
    put(0x20F7, 5)
    put(0x2043, 8)
    put(0x2044, 0xA5)
    for i, line in enumerate((16, 25, 82, 112, 118, 150, 177, 201)):
        put(0x2046 + i, line)
    put(0x1402, 5)
    code += raster.reg(5, 0x8C) + b"\x58"
    if kind in (0, 3):  # wait on the frame counter, in another bank
        code += bytes.fromhex("4c 00 60")
    elif kind == 1:  # BBS3 to itself
        code += bytes.fromhex("bf 43 fd")
    else:  # interrupt actual work, so that only one line at a time may run
        code += bytes.fromhex("e6 11 d0 fc e6 12 80 f8")

    image = bytearray(0x2200)
    image[:len(code)] = code
    image[0x2000:0x200A] = bytes.fromhex("ad 41 22 cd 41 22 f0 fb 80 f6")
    code = bytearray.fromhex("48 da 5a ad 00 00 85 f6 5f f6 43")
    # VBlank saves the results of the last frame, then restarts the interrupts.
    for i, a in enumerate((0x2045, lo, hi, 0x2050)):
        code += bytes((0xAD, *word(a), 0x8D, *word(0x3400 + i)))
    code += bytes.fromhex("ee 41 22 64 45 64 50")
    put(lo, first)
    put(hi, 0)
    code += raster.reg(6, first) + raster.reg(7, 0) + raster.reg(8, 0)
    if kind == 3:
        # Change INC $45 to INC $52 after the handler has been translated.
        code += bytes.fromhex("20 00 50")
        patch = bytes((0xAD, 0x41, 0x22, 0xC9, 20, 0xD0, 5, 0xA9, 0x52, 0x8D, *word(sub + 0x5B), 0x60))
        image[0x1000:0x1000+len(patch)] = patch
    assert len(code) <= 0x4E
    code += b"\xEA" * (0x4E - len(code))
    code += bytes((0x2F, 0xF6, 6, 0x6F, 0xF5, 3, 0x20, *word(sub)))
    code += bytes.fromhex("a5 f7 8d 00 00 7a fa 68 40")
    image[irq-0x4000:irq-0x4000+len(code)] = code

    code = bytearray.fromhex("a5 45 82")
    for i in range(8):
        code += bytes((0x0F + 16*i, 0x44, 4 if i < 7 else 22, 0xC5, 0x46 + i))
        if i < 7:
            code += bytes((0xF0, 56 - 8*i, 0xE8))
    # Count the selected lines and use the slot number as BXR.
    code += bytes.fromhex("d0 12 e6 50 03 07 8e 02 00 9c 03 00")
    code += b"\xEA" * (0x54 - len(code))
    code += bytes.fromhex("a5 45 c9 f0 b0 04 e6 45 80 0c 64 45 a9 40 8d")
    code += bytes((*word(lo), 0x9C, *word(hi), 0x80, 8, 0xEE, *word(lo), 0xD0, 3, 0xEE, *word(hi)))
    code += raster.reg(6, first) + b"\x60"
    assert len(code) == 0x79
    image[sub-0x4000:sub-0x4000+len(code)] = code
    return image


def check(kind, builds):
    with tempfile.TemporaryDirectory() as tmp:
        disc = Path(tmp)
        cdboot.make_disc(disc)
        track = bytearray((disc / "game.bin").read_bytes())
        code = program(kind)
        track[4096:4096+len(code)] = code
        (disc / "game.bin").write_bytes(track)
        a, b = [rows.run(boot, disc, range(10, 71, 10)) for boot in builds]
    frames = [run[-1][3] - run[0][3] for run in (a, b)]
    notes = {s[1][:4] for s in a + b}
    name = ("frame wait", "bit wait", "busy", "modified handler")[kind]
    print(f"{name} in 60 fields, native {frames[0]} frames, guest {frames[1]}, notes {notes}", flush=True)
    # From RCR $44 through $130, then the next request is for $131.
    assert notes == {bytes.fromhex("00 31 01 00" if kind == 3 else "ed 31 01 04")}
    assert len({s[0] for s in a}) == 1 and a[0][0] in {s[0] for s in b}
    if kind < 2:
        assert frames[0] >= 2 * frames[1] and frames[0] >= 48


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(3) as pool:
        builds = [Path(tmp) / name for name in ("native", "guest")]
        for path in builds:
            path.mkdir()
        list(pool.map(rows.build, builds, ("", "-DNO_KERNELS=1"), (1, 1)))
        list(pool.map(lambda k: check(k, builds), range(4)))
