"""Check that a split screen stays put however slow the guest is.

A generated HuCard scrolls the background from line 40 on in a raster
interrupt while its main loop never idles. Every line of the background is
different. The picture must not change between frames, and the lines below
the split must be the ones a PC Engine would show. pcfxemu raises one raster
interrupt in 290 frames a line late, which may show in single frames.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import tempfile
import threading

import games

FRAMES, CHECKED = 1500, 200
SPLIT, BYR = 40, 5
FIRST_LINE = 2  # line of the picture in the first row of the video


def reg(n, value):
    return bytes([0x03, n, 0x13, value & 255, 0x23, value >> 8])


def rom(delay):
    c = bytearray.fromhex("78 d4 a2 ff 9a a9 ff 53 01 a9 f8 53 02")
    for n, v in ((5, 0), (9, 0x10), (10, 0x202), (11, 0x31f), (12, 0xf02), (13, 0xef), (14, 3), (15, 0)):
        c += reg(n, v)
    # BAT: row n shows character $100 + n
    c += reg(0, 0) + bytes.fromhex("03 02 a2 00 a0 40 8e 02 00 a9 01 8d 03 00 88 d0 f5 e8 e0 20 d0 ee")
    # Characters: a counter in every word
    c += reg(0, 0x1000) + bytes.fromhex("03 02 a0 00 a2 00 8e 02 00 8c 03 00 e8 d0 f7 c8 c0 02 d0 f0")
    # Colors
    c += bytes.fromhex("9c 00 04 9c 02 04 9c 03 04 a2 10 a9 00 8d 04 04 9c 05 04 18 69 25 ca d0 f4")
    c += bytes.fromhex("a9 05 8d 02 14") + reg(7, 0) + reg(8, 0) + reg(6, 0x40 + SPLIT) + reg(5, 0x8c)
    c += bytes.fromhex("58 e6 10 c6 11 80 fa")
    assert len(c) < 0x200
    irq = bytes.fromhex("48 ad 00 00 29 20 d0 0e") + reg(8, BYR) + reg(7, 0) + bytes.fromhex("68 40")
    # Spend some of the VBlank
    irq += bytes.fromhex("da a2") + bytes([delay]) + bytes.fromhex("ca d0 fd") + reg(8, 0) + bytes.fromhex("fa 68 40")
    image = bytearray(b"\xff" * 0x2000)
    image[:len(c)] = c
    image[0x200:0x200 + len(irq)] = irq
    image[0x1ff6:] = bytes.fromhex("00 e2 00 e2 00 e2 00 e2 00 e0")
    return image


def check(core, delay):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        card = path / "raster.rom"
        card.write_bytes(rom(delay) * 4)
        work = path / "work"
        work.mkdir()
        games.build(work, card, f"CPU_CORE={core}")
        os.mkfifo(work / "video")
        frames = []

        def read():
            with (work / "video").open("rb") as f:
                size = {x[:1]: int(x[1:]) for x in f.readline().decode().split() if x[0] in "WH"}
                w, h = size["W"], size["H"]
                while f.readline():
                    y = f.read(w * h * 3)
                    frames.append(b"".join(y[r*w:r*w + 256] for r in range(228)))
                    del frames[:-CHECKED]

        t = threading.Thread(target=read, daemon=True)
        t.start()
        games.run(work, FRAMES, "--y4m", "video")
        t.join()
    last = frames[-1]
    moved = sum(f != last for f in frames)
    lines = [last[r*256:r*256 + 256] for r in range(228)]
    top = lines[:SPLIT - FIRST_LINE]
    assert len(set(top)) > 30, "no picture"
    # The first line after BYR was written shows BYR + 1.
    start = BYR + 1
    n = SPLIT - start
    place = lines[SPLIT - FIRST_LINE:][:n] == lines[start - FIRST_LINE:][:n]
    return core, delay, moved, place


def main():
    with ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda a: check(*a), [(c, d) for c in ("asm", "jit") for d in (1, 200)]))
    for core, delay, moved, place in results:
        print(f"{core}, delay {delay}: {moved} of {CHECKED} frames moved, split "
              + ("in place" if place else "misplaced"))
    assert not any(r[2] > 2 or not r[3] for r in results)
    print("Raster split checks passed")


if __name__ == "__main__":
    main()
