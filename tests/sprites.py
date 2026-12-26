"""Check that no sprites drop out when the emulator cannot keep up.

A generated HuCard clears its table of sprites after each VBlank, works for most of a frame and
then writes the table again, so that a PC Engine shows all 64 at every VBlank. The work is slow here, and
the display gets to its VBlank at any point of it. One card has the VDC copy the table on its own,
the other asks for it each time, and a third steps through VRAM by 32 words when the frame ends.
Every picture has to show all sprites, and the pattern they are made of has to stay as it was.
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


def rom(ask, step):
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
    c += bytes.fromhex("a9 05 8d 02 14") + reg(5, 0xc8) + bytes.fromhex("64 20 58")
    loop = len(c)
    c += bytes.fromhex("a5 20 c5 20 f0 fc")
    c += reg(5, 0xc8)
    c += reg(0, 0x7f00) + bytes.fromhex("03 02 a2 00 13 00 23 00 ca d0 f9")
    # Decimal mode is left to the interpreter, which takes longer than a frame
    c += bytes.fromhex("f8 a0 02 a2 00") + bytes([0xea] * 8) + bytes.fromhex("ca d0 f5 88 d0 f2 d8")
    table = 0xe000 + 0x1000
    c += reg(0, 0x7f00) + bytes([3, 2, 0xe3, table & 255, table >> 8, 2, 0, 0, 2])
    if ask:
        c += reg(19, 0x7f00)
    if step:	# the pointers are elsewhere when the frame ends
        c += reg(5, 0x10c8) + reg(1, 0x1000) + reg(0, 0x3000)
    c += bytes([0x4c, loop & 255, 0xe0 + (loop >> 8)])
    b = bytearray(finish(c, bytes.fromhex("48 ad 00 00 e6 20 68 40")))
    for i in range(64):
        b[0x1000+i*8:0x1008+i*8] = struct.pack("<4H", 64 + 20 + i // 8 * 24, 32 + 20 + i % 8 * 28, 0x1000 >> 5, 0x80)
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
    cases = {"on its own": (False, False), "asked": (True, False), "other step": (False, True)}
    ok = True
    with ThreadPoolExecutor(3) as pool:
        for name, (bright, guest) in zip(cases, pool.map(play, cases.values())):
            want = 64 * 256
            bad = sum(n != want for n in bright)
            print(f"{name}: {guest} guest frames in {len(bright)} fields, {bad} pictures without all sprites", sorted(set(bright))[:5])
            assert guest < len(bright) * .95, "the guest was not late, so this tests nothing"
            ok &= not bad
    assert ok, "sprites dropped out"
    print("Sprite checks passed")


if __name__ == "__main__":
    main()
