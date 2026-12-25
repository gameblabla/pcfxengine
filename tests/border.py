"""Check the colors behind and around a small picture.

A generated HuCard shrinks the picture and gives color 0 and color 256 (the
border) different values. Where the picture is empty it has to show color 0, and
everything around it color 256. A second build with a solid picture tells which
pixels belong to it. Then the card makes both colors equal, and last it returns
to a full screen, where color 0 is shown everywhere as before.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import tempfile

import games
from raster import finish, reg

INSIDE, BORDER, SOLID = 0o070, 0o007, 0o777


def color(entry, value):
    return bytes([0xa9, entry & 255, 0x8d, 2, 4, 0xa9, entry >> 8, 0x8d, 3, 4,
                  0xa9, value & 255, 0x8d, 4, 4, 0xa9, value >> 8, 0x8d, 5, 4])


def rom(solid, inside, border, small):
    c = bytearray.fromhex("78 d4 a2 ff 9a a9 ff 53 01 a9 f8 53 02 9c 00 04")
    shape = ((10, 0x0a02), (11, 0x040f), (12, 0x4602), (13, 0x7f)) if small else ((10, 0x202), (11, 0x31f), (12, 0xf02), (13, 0xef))
    for n, v in ((5, 0), (9, 0x10), (7, 0), (8, 0), (14, 3), (15, 0)) + shape:
        c += reg(n, v)
    c += reg(0, 0) + bytes.fromhex("03 02 a2 00 a0 40 8e 02 00 a9 01 8d 03 00 88 d0 f5 e8 e0 20 d0 ee")
    fill = 0xff if solid else 0
    c += reg(0, 0x1000) + bytes.fromhex("03 02 a0 00 a2 00 a9") + bytes([fill]) + bytes.fromhex("8d 02 00 8d 03 00 e8 d0 f7 c8 c0 02 d0 f2")
    c += bytes.fromhex("a9 05 8d 02 14") + reg(5, 0x88) + bytes.fromhex("64 20 58")
    # Send the colors in every VBlank
    loop = len(c)
    c += bytes.fromhex("a5 20 c5 20 f0 fc")
    c += color(0, inside) + color(256, border) + color(15, SOLID)
    c += bytes([0x4c, loop & 255, 0xe0 + (loop >> 8)])
    return finish(c, bytes.fromhex("48 ad 00 00 e6 20 68 40"))


def shot(args):
    from PIL import Image
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        card = path / "border.rom"
        card.write_bytes(rom(*args) * 4)
        work = path / "work"
        work.mkdir()
        games.build(work, card)
        games.run(work, 1500, "--screenshot", "s.png")
        return Image.open(work / "s.png").convert("RGB").copy()


def colors(image):
    return {c for _, c in image.getcolors(1 << 16)}


def main():
    cases = [(False, INSIDE, BORDER, True), (True, INSIDE, BORDER, True), (False, INSIDE, INSIDE, True),
             (False, BORDER, BORDER, True), (False, INSIDE, BORDER, False)]
    with ThreadPoolExecutor(5) as pool:
        empty, solid, same, other, full = pool.map(shot, cases)
    w, h = empty.size
    inside, border = same.getpixel((w//2, h//2)), other.getpixel((w//2, h//2))
    assert inside != border and colors(same) == {inside}
    white = solid.getpixel((w//2, h//2))
    box = [(x, y) for y in range(h) for x in range(w) if solid.getpixel((x, y)) == white]
    xs, ys = [p[0] for p in box], [p[1] for p in box]
    fill = [(x, y) for y in range(h) for x in range(w) if empty.getpixel((x, y)) == inside]
    fx, fy = [p[0] for p in fill] or [0], [p[1] for p in fill] or [0]
    print("image", (w, h), "picture", (min(xs), max(xs), min(ys), max(ys)), "color 0", (min(fx), max(fx), min(fy), max(fy)))
    assert colors(solid) == {white, border}, "wrong colors around a solid picture"
    assert colors(empty) == {inside, border}, "wrong colors around an empty picture"
    assert set(fill) == set(box), "color 0 is not where the picture is"
    assert colors(full) == {inside}, "a full screen changed"
    print("Border checks passed")


if __name__ == "__main__":
    main()
