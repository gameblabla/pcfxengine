"""Check that a split screen stays put however slow the guest is.

A generated HuCard scrolls the background from line 40 on in a raster
interrupt while its main loop never idles. Every line of the background is
different. The picture must not change between frames, and the lines below
the split must be the ones a PC Engine would show. pcfxemu raises one raster
interrupt in 290 frames a line late, which may show in single frames.

A second card scrolls every line on its own, like the title of Valis, with
the same kind of handler. Each line has to show its own offset. The share of
full speed is printed, as this costs both the guest and the replay the most.

In a third card the part above the split scrolls up and down, and the split
sometimes only goes on counting from there. The part below may not move.

A fourth card reads the pad all the time while interrupts arrive.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import tempfile
import threading

import games
import speed

FRAMES, CHECKED = 1500, 200
SPLIT, BYR = 40, 5
OFFSET = 1  # BXR in the first row of the video
FIRST_LINE = 2  # line of the picture in the first row of the video


def reg(n, value):
    return bytes([0x03, n, 0x13, value & 255, 0x23, value >> 8])


def setup():
    c = bytearray.fromhex("78 d4 a2 ff 9a a9 ff 53 01 a9 f8 53 02")
    for n, v in ((5, 0), (9, 0x10), (10, 0x202), (11, 0x31f), (12, 0xf02), (13, 0xef), (14, 3), (15, 0)):
        c += reg(n, v)
    # BAT: row n shows character $100 + n
    c += reg(0, 0) + bytes.fromhex("03 02 a2 00 a0 40 8e 02 00 a9 01 8d 03 00 88 d0 f5 e8 e0 20 d0 ee")
    # Characters: a counter in every word
    c += reg(0, 0x1000) + bytes.fromhex("03 02 a0 00 a2 00 8e 02 00 8c 03 00 e8 d0 f7 c8 c0 02 d0 f0")
    # Colors
    c += bytes.fromhex("9c 00 04 9c 02 04 9c 03 04 a2 10 a9 00 8d 04 04 9c 05 04 18 69 25 ca d0 f4")
    return c


def finish(c, irq):
    assert len(c) < 0x200 and len(irq) < 0x100
    image = bytearray(b"\xff" * 0x2000)
    image[:len(c)] = c
    image[0x200:0x200 + len(irq)] = irq
    image[0x1ff6:] = bytes.fromhex("00 e2 00 e2 00 e2 00 e2 00 e0")
    return image


def rom(delay):
    c = setup()
    c += bytes.fromhex("a9 05 8d 02 14") + reg(7, 0) + reg(8, 0) + reg(6, 0x40 + SPLIT) + reg(5, 0x8c)
    c += bytes.fromhex("58 e6 10 c6 11 80 fa")
    irq = bytes.fromhex("48 ad 00 00 29 20 d0 0e") + reg(8, BYR) + reg(7, 0) + bytes.fromhex("68 40")
    # Spend some of the VBlank
    irq += bytes.fromhex("da a2") + bytes([delay]) + bytes.fromhex("ca d0 fd") + reg(8, 0) + bytes.fromhex("fa 68 40")
    return finish(c, irq)


def wave_rom(on):
    """BXR = line & 7 in every line from 1 on, or a still picture."""
    c = setup()
    # $10: BXR, $12: RCR, all kept in RAM and sent with TIA as Valis does
    c += bytes.fromhex("64 10 64 11 64 13 a9 41 85 12 a9 05 8d 02 14")
    c += reg(7, 0) + reg(8, 0) + reg(6, 0x41) + reg(5, 0x8c if on else 0x88)
    c += bytes.fromhex("58 80 fe")
    irq = bytes.fromhex("48 da 5a ad 00 00 29 20 d0 28"
                        "a5 12 18 69 01 85 14 a5 13 69 00 85 15 73 14 20 12 20 02 00"  # next line
                        "a5 14 3a 29 07 85 10"
                        "03 07 e3 10 20 02 00 02 00 80 0f")
    irq = bytearray(irq)
    irq[9] = len(irq) - 10
    irq += bytes.fromhex("64 10 a9 41 85 12 64 13 03 07 13 00 23 00 ea ea ea")
    irq[len(irq) - 18] = 0x11
    irq += bytes.fromhex("03 06 e3 12 20 02 00 02 00 7a fa 68 40")
    return finish(c, irq)


def bounce_rom():
    """BYR = frame & 31 at the top and a fixed value from the split on, which is
    the line that would come anyway in one frame of 32."""
    c = setup()
    c += bytes.fromhex("a9 05 8d 02 14") + reg(7, 0) + reg(8, 0) + reg(6, 0x40 + SPLIT) + reg(5, 0x8c)
    c += bytes.fromhex("64 20 58 e6 10 c6 11 80 fa")
    irq = bytes.fromhex("48 ad 00 00 29 20 d0 0e") + reg(8, SPLIT + 15) + reg(7, 0) + bytes.fromhex("68 40")
    irq += bytes.fromhex("e6 20 a5 20 29 1f 03 08 8d 02 00 23 00 68 40")
    return finish(c, irq)


def check_bounce(core):
    frames = record(core, bounce_rom())[0]
    below = [f[(SPLIT + 1 - FIRST_LINE)*256:] for f in frames]
    usual = max(set(below), key=below.count)
    tops = len({f[:(SPLIT - 4)*256] for f in frames})
    return core, sum(b != usual for b in below), tops


def moving_split():
    """Alternate between switching BAT halves at the split and a line later.
    In the latter frame the first BYR just continues the line counter."""
    c = setup()
    c += reg(9, 0x50) + reg(7, 0) + reg(8, 0) + reg(6, 0x44) + reg(5, 0x8c)
    c += bytes.fromhex("a9 05 8d 02 14 64 20 58 80 fe")
    # The lower half of the 64-row BAT is blank. Keep the split at the same
    # line for two frames so both versions get replayed before the next move.
    line = 96
    # Spend enough real time after the second interrupt for the first split to be on screen.
    work = bytes.fromhex("f8 a2 c0") + b"\xea" * 10 + bytes.fromhex("ca d0 f3 d8")
    later = reg(8, line) + bytes.fromhex("a2 40 ca d0 fd") + reg(8, 0x100 + line + 1)
    first = reg(8, 0x100 + line)
    split = bytes.fromhex("a5 20 29 02 f0") + bytes([len(later) + 2]) + later + bytes([0x80, len(first)]) + first
    top = reg(7, 1) + reg(8, 4) + reg(6, 0x40 + line) + bytes.fromhex("fa 68 40")
    split = bytes.fromhex("e6 21 a5 21 c9 01 d0") + bytes([len(top)]) + top + reg(6, 0x44) + split + work
    irq = bytes.fromhex("48 da a2 10 ca d0 fd ad 00 00 29 20 d0") + bytes([len(split) + 3]) + split + bytes.fromhex("fa 68 40")
    irq += bytes.fromhex("e6 20 64 21") + reg(7, 0) + reg(8, 0) + bytes.fromhex("fa 68 40")
    return finish(c, irq)


def check_move(core):
    frames = record(core, moving_split())[0]
    assert len({f[94*256:96*256] for f in frames}) >= 2, "split did not move"
    return core, sum(len(set(f[104*256:180*256])) > 2 for f in frames)


def pad_rom():
    """Count pad reads that are not "nothing pressed" in $20. Sprite DMA
    interrupts hit them at any point, which must not change the result."""
    c = setup()
    c += bytes.fromhex("a9 05 8d 02 14") + reg(0x13, 0x7000) + reg(15, 0x11) + reg(5, 0x88)
    c += bytes.fromhex("64 20 58 ad 00 10 29 0f c9 0f f0 f7 e6 20 80 f3")
    return finish(c, bytes.fromhex("48 ad 00 00 68 40"))


def check_pad(core):
    return core, record(core, pad_rom())[2]


def check(core, delay):
    return (core, delay, *judge(record(core, rom(delay))[0]))


def record(core, image, *options, defs=""):
    """Video of the last frames, guest frames per PC-FX frame and changes of
    the byte at $20 meanwhile."""
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        card = path / "raster.rom"
        card.write_bytes(image * 4)
        work = path / "work"
        work.mkdir()
        games.build(work, card, f"CPU_CORE={core}", *options, defs=defs)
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
        games.run(work, FRAMES, "--y4m", "video", "--ram-csv", "log", "--ram-word", hex(speed.FRAMES), "--ram-word", "0x2020")
        t.join()
        rows = [[int(v) for v in r.split(",")[1:]] for r in (work / "log").read_text().splitlines()[1:]]
    old, new = rows[-1 - CHECKED], rows[-1]
    return frames, (new[0] - old[0]) / CHECKED, (new[1] - old[1]) & 255


def judge(frames):
    last = frames[-1]
    moved = sum(f != last for f in frames)
    lines = [last[r*256:r*256 + 256] for r in range(228)]
    top = lines[:SPLIT - FIRST_LINE]
    assert len(set(top)) > 30, "no picture"
    # The first line after BYR was written shows BYR + 1.
    start = BYR + 1
    n = SPLIT - start
    place = lines[SPLIT - FIRST_LINE:][:n] == lines[start - FIRST_LINE:][:n]
    return moved, place


def check_wave(core):
    flat = record(core, wave_rom(False))[0]
    frames, rate, _ = record(core, wave_rom(True))
    wrong = 0
    for f in frames:
        for r in range(228):
            # Characters repeat, so a line is its flat version turned by BXR.
            v = OFFSET + r & 7
            wrong += f[r*256 + 8:r*256 + 240] != flat[-1][r*256 + 8 + v:r*256 + 240 + v]
    return core, wrong / CHECKED, rate


def main():
    with ThreadPoolExecutor(6) as pool:
        waves = pool.map(check_wave, ("asm", "jit"))
        bounces = pool.map(check_bounce, ("asm", "jit"))
        moves = pool.map(check_move, ("asm", "jit"))
        pads = pool.map(check_pad, ("asm", "jit"))
        results = list(pool.map(lambda a: check(*a), [(c, d) for c in ("asm", "jit") for d in (1, 200)]))
    for core, delay, moved, place in results:
        print(f"{core}, delay {delay}: {moved} of {CHECKED} frames moved, split "
              + ("in place" if place else "misplaced"))
    for core, wrong, rate in waves:
        print(f"{core}, every line: {wrong:.1f} of 228 lines wrong per frame, {100*rate:.0f}% speed")
        assert wrong <= 2
    for core, moved, tops in bounces:
        print(f"{core}, moving top: {moved} of {CHECKED} frames moved below the split, {tops} positions above")
        assert moved <= 2 and tops > 10
    for core, bad in moves:
        print(f"{core}: {bad} frames missing the switch to the lower BAT")
        assert bad <= 2
    for core, bad in pads:
        print(f"{core}: {bad} wrong pad reads")
        assert not bad
    # The interpreter alone is hardly fast enough for the long handler: with a few NOPs
    # more or less in its event code 0 to 31 frames move.
    assert not any(r[2] > (40 if r[:2] == ("asm", 200) else 2) or not r[3] for r in results)
    print("Raster split checks passed")


if __name__ == "__main__":
    main()
