"""Writes to RCR from translated code count from the cycle in which the guest does them.

A block charges its cycles at the start, so a write to a VDC register has to know how many are for the instructions
after it (jit_late_at in jit.c). A generated HuCard asks for a raster interrupt on the next line, after a delay that
gets longer from frame to frame, in a block with some 50 cycles behind the write. The main program has hundreds of
other blocks that write to the VDC. The longest delay for which that interrupt still comes in the same frame has to be the same
in the interpreter and in translated code, but for a few cycles. Sapphire hung in stage 2 when it was not.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import sys
import tempfile

import games
import raster

DELAYS, BLOCKS = 32, 400
FRAMES = {"asm": 6000, "jit": 1800}
COUNTS = 0x2040


def rom():
    c = raster.setup() + bytes.fromhex("a9 05 8d 02 14 64 10 64 12 64 13 a2 7f 74 40 ca 10 fb")
    c += raster.reg(6, 0x80) + raster.reg(5, 0x8c) + bytes.fromhex("03 02 58 4c 00 e4")
    irq = bytearray.fromhex("48 da ad 00 00 29 20 d0 00 a5 12 d0 00 e6 12 a9 81 85 16 a2 39 ca d0 fd a6 13 7c 00 e3")
    sled = 0xE200 + len(irq)
    irq += b"\xea" * DELAYS + bytes.fromhex("03 06 4c 80 e3")
    irq[12] = len(irq) - 13
    irq += bytes.fromhex("a6 13 f6 40 4c c0 e3")	# the second one
    irq[8] = len(irq) - 9
    irq += bytes.fromhex("e6 10 a5 10 29 1f 0a 85 13 64 12 a9 80 85 16 03 06 4c 80 e3")	# VBlank
    image = raster.finish(c, irq)
    for d in range(DELAYS):
        image[0x300 + 2*d:0x302 + 2*d] = (sled + DELAYS - d).to_bytes(2, "little")
    write = bytes.fromhex("a5 16 8d 02 00 9c 03 00") + b"\xea" * 26 + bytes.fromhex("4c c0 e3")
    image[0x380:0x380 + len(write)] = write
    image[0x3c0:0x3c5] = bytes.fromhex("03 02 fa 68 40")
    # Of different lengths, so that their calls are everywhere in a table
    for n in range(BLOCKS):
        to = 0xE400 + (n + 1) % BLOCKS * 15
        some = (b"\xe6\x20" * (n % 3)).ljust(4, b"\xe8") if n & 8 else b"\xe8\x8a\xa8\x88"[:n % 5].ljust(4, b"\xea")
        image[0x400 + n*15:0x40f + n*15] = some + bytes.fromhex("8d 02 00 8d 03 00 ea ea 4c") + to.to_bytes(2, "little")
    return image


def check(core):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        (path / "late.rom").write_bytes(rom() * 4)
        work = path / "work"
        work.mkdir()
        games.build(work, path / "late.rom", f"CPU_CORE={core}")
        games.run(work, FRAMES[core], "--dump", "ram", "ram")
        ram = (work / "ram").read_bytes()
    return [ram[COUNTS + 2*d] for d in range(DELAYS)]


def main():
    with ThreadPoolExecutor() as pool:
        counts = dict(zip(("asm", "jit"), pool.map(check, ("asm", "jit"))))
    for core, n in counts.items(): print(core, *n)
    # Translated code writes both bytes at once, when it is the turn of the high one: 6 cycles, three delays.
    reach = {core: sum(x > max(n) / 2 for x in n) for core, n in counts.items()}
    ok = all(min(n[:4]) > 3 and max(n[-4:]) == 0 for n in counts.values()) and abs(reach["asm"] - reach["jit"]) <= 3
    print("passed" if ok else "FAILED", reach)
    return not ok


if __name__ == "__main__":
    sys.exit(main())
