"""Check that no sprites drop out when the emulator cannot keep up.

A generated HuCard clears its table of sprites after each VBlank, works for most of a frame and
then writes the table again, so that a PC Engine shows all 64 at every VBlank. The work is slow here, and
the display gets to its VBlank at any point of it. One card has the VDC copy the table on its own,
the other asks for it each time, and a third steps through VRAM by 32 words when the frame ends.
Every picture has to show all sprites, and the pattern they are made of has to stay as it was.

The next card is fast, but has more to do than fits in a frame, and then rewrites its table. Its frame ends long before that of
the display, and the table must stay as it was at that point.

The last card turns the sprites off for a status bar and leaves the table alone. Its VBlank handler sets the scroll and
turns them on some lines later, which is still in the VBlank on a PC Engine, but not here.
"""
from concurrent.futures import ThreadPoolExecutor
import csv
import os
from pathlib import Path
import struct
import tempfile
import threading

import games
from raster import finish, reg

FRAMES, FIRST = 1500, 1000
SLOW = 200


def rom(ask, step, bar=False, over=False, animate=False, switch=False):
    c = bytearray.fromhex("78 d4 a2 ff 9a a9 ff 53 01 a9 f8 53 02 9c 00 04")
    for n, v in ((5, 0), (9, 0x10), (7, 0), (8, 0), (10, 0x202), (11, 0x31f), (12, 0xf02), (13, 0xef), (14, 3),
                 (15, 0 if ask else 0x10), (19, 0x7f00)):
        c += reg(n, v)
    # BAT: tile $200, which is empty
    c += reg(0, 0) + bytes.fromhex("03 02 a2 04 a0 00 a9 00 8d 02 00 a9 02 8d 03 00 88 d0 f3 ca d0 f0")
    c += reg(0, 0x2000) + bytes.fromhex("03 02 a2 10 13 00 23 00 ca d0 f9")
    c += reg(0, 0x1000) + bytes.fromhex("03 02 a2 40 13 ff 23 ff ca d0 f9")	# the pattern
    # color 256 + 15 white, 0 black
    c += bytes.fromhex("9c 02 04 9c 03 04 9c 04 04 9c 05 04 a9 0f 8d 02 04 a9 01 8d 03 04 a9 ff 8d 04 04 a9 01 8d 05 04")
    table = 0xe000 + 0x1000
    irq = bytes.fromhex("48 ad 00 00 e6 20 68 40")
    if switch:
        # Alternate between patterns $1000 and $1200: refill the upcoming pattern in
        # the main loop and clear the retired one in VBlank, starting the TIA one cell
        # early so it also covers streams crossing into a live sprite cell.
        c += reg(0, 0x1200) + bytes.fromhex("03 02 a2 40 13 ff 23 ff ca d0 f9")
        irq = bytes.fromhex("48 ad 00 00 e6 20 a5 20 29 01 f0")
        irq_odd = reg(0, 0x11c0) + bytes.fromhex("03 02 e3 00 f5 02 00 00 01 68 40")
        irq_even = reg(0, 0x0fc0) + bytes.fromhex("03 02 e3 00 f5 02 00 00 01 68 40")
        irq += bytes([len(irq_odd)]) + irq_odd + irq_even
    if animate:
        # Palette 0 has white at 15, palette 1 at 7. Change the pattern
        # in the VBlank that latches the table with the matching palette.
        c += bytes.fromhex("a9 17 8d 02 04 a9 01 8d 03 04 a9 ff 8d 04 04 a9 01 8d 05 04")
        irq = bytes.fromhex("48 ad 00 00 e6 20") + reg(0, 0x1000) + bytes.fromhex("03 02")
        irq += bytes.fromhex("a5 20 29 01 f0 09 e3 00 f4 02 00 80 00 68 40 e3 80 f4 02 00 80 00 68 40")
    if bar:
        c += reg(0, 0x7f00) + bytes([3, 2, 0xe3, table & 255, table >> 8, 2, 0, 0, 2]) + reg(6, 0x40 + 215)
        irq = bytes.fromhex("48 ad 00 00 29 20 d0 08") + reg(5, 0x8c) + bytes.fromhex("68 40") + reg(7, 0) + reg(8, 0)
        # Decimal mode again: 6200 cycles are 14 lines there and more than 20 here
        irq += bytes.fromhex("da f8 a2") + bytes([SLOW]) + bytes([0xea] * 12) + bytes.fromhex("ca d0 f1 d8 fa") + reg(5, 0xcc)
        irq += bytes.fromhex("e6 20 68 40")
    c += bytes.fromhex("a9 05 8d 02 14") + reg(5, 0xcc if bar else 0xc8) + bytes.fromhex("64 20 58")
    if bar:
        c += bytes.fromhex("e6 30 80 fc")
    loop = len(c)
    c += bytes.fromhex("a5 20 c5 20 f0 fc")
    c += reg(5, 0xc8)
    if over:	# 23 * 256 * 22 cycles, a frame has 119665
        c += b"".join(bytes([op, 0xa0, n, 0xa2, 0]) + bytes([0xea] * 8) + bytes.fromhex("ca d0 f5 88 d0 f2") for op, n in ((0xd8, 22), (0xf8, 1)))
    c += reg(0, 0x7f00) + bytes.fromhex("03 02 a2 00 13 00 23 00 ca d0 f9")
    # Decimal mode is left to the interpreter, which takes longer than a frame
    c += bytes.fromhex("f8 a0 02 a2 00" if over else "f8 a0 04 a2 00") + bytes([0xea] * 8) + bytes.fromhex("ca d0 f5 88 d0 f2 d8")
    if switch:
        fill_even = reg(0, 0x1000) + bytes.fromhex("03 02 e3 00 f4 02 00 80 00")
        fill_odd = reg(0, 0x1200) + bytes.fromhex("03 02 e3 00 f4 02 00 80 00")
        c += bytes.fromhex("a5 20 29 01 d0") + bytes([len(fill_even) + 2]) + fill_even + bytes([0x80, len(fill_odd)]) + fill_odd
    c += reg(0, 0x7f00) + bytes([3, 2])
    if animate or switch:
        c += bytes.fromhex("a5 20 29 01 d0 09 e3 00 f0 02 00 00 02 80 07 e3 00 f2 02 00 00 02")
    else:
        c += bytes([0xe3, table & 255, table >> 8, 2, 0, 0, 2])
    if ask:
        c += reg(19, 0x7f00)
    if step:	# the pointers are elsewhere when the frame ends
        c += reg(5, 0x10c8) + reg(1, 0x1000) + reg(0, 0x3000)
    c += bytes([0x4c, loop & 255, 0xe0 + (loop >> 8)])
    b = bytearray(finish(c, irq))
    for i in range(64):
        b[0x1000+i*8:0x1008+i*8] = struct.pack("<4H", 64 + 20 + i // 8 * 24, 32 + 20 + i % 8 * 28, 0x1000 >> 5, 0x80)
    if animate:
        b[0x1200:0x1400] = b[0x1000:0x1200]
        b[0x1206:0x1400:8] = bytes([0x81] * 64)
        b[0x14e0:0x1500] = bytes(32)
    if switch:
        b[0x1200:0x1400] = b[0x1000:0x1200]
        b[0x1204:0x1400:8] = bytes([0x1200 >> 5]) * 64
        b[0x1205:0x1400:8] = bytes([0]) * 64
        b[0x1500:0x1600] = bytes(256)
    return bytes(b)


def play(args):
    """Bright pixels in each picture, and the guest's frames"""
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        card = path / "sprites.rom"
        card.write_bytes(rom(*args) * 4)
        work = path / "work"
        work.mkdir()
        games.build(work, card)
        os.mkfifo(work / "video")
        bright = []

        def read():
            with open(work / "video", "rb") as f:
                head = f.readline().split()
                w, h = (int(next(x for x in head if x[:1] == k)[1:]) for k in (b"W", b"H"))
                while f.readline():
                    y = f.read(w * h * 3)[:w * h]
                    if len(bright) < FIRST:
                        bright.append(0)
                    else:
                        bright.append(len(y.translate(None, bytes(range(128)))))
        t = threading.Thread(target=read)
        t.start()
        games.run(work, FRAMES, "--y4m", "video", "--ram-csv", "frames.csv", "--ram-word", "0x1028")
        t.join()
        rows = list(csv.reader(open(work / "frames.csv")))[1:]
        guest = [int(r[-1], 0) for r in rows]
        return bright[FIRST:], guest[-1] - guest[FIRST]


def main():
    cases = {"on its own": (False, False), "asked": (True, False), "other step": (False, True),
             "status bar": (False, False, True), "more than a frame": (False, False, False, True),
             "animated": (True, False, False, False, True),
             "switched": (True, False, False, False, False, True)}
    ok = True
    with ThreadPoolExecutor(7) as pool:
        for name, (bright, guest) in zip(cases, pool.map(play, cases.values())):
            want = 64 * 256
            bad = sum(n != want for n in bright)
            print(f"{name}: {guest} guest frames in {len(bright)} fields, {bad} pictures without all sprites", sorted(set(bright))[:5])
            assert name in ("status bar", "more than a frame") or guest < len(bright) * .95, "the guest was not late, so this tests nothing"
            ok &= not bad
    assert ok, "sprites dropped out"
    print("Sprite checks passed")


if __name__ == "__main__":
    main()
