"""Write only the low byte of MARR and compare what the data port gives with a model.

The word that the VDC has read already comes first, and then those of the new address. The code repeats until it
is translated. Reads and copies from VRAM to VRAM (TII $0002, $0002, 2), with steps of 1 and 32, on both cores.
"""
import os

import bench

BASE, TO, OUT = 0x2000, 0x3000, 0x2210


def program():
    code, expected = bytearray(), []
    emit = lambda text: code.extend(bytes.fromhex(text))
    reg = lambda r, v: emit(f"03 {r:02x} 13 {v & 255:02x} 23 {v >> 8:02x}")

    def read(n):
        for _ in range(n):
            at = OUT + 2 * len(expected)
            emit(f"ad 02 00 8d {at & 255:02x} {at >> 8:02x} ad 03 00 8d {at + 1 & 255:02x} {at + 1 >> 8:02x}")
            expected.append(None)

    emit("78 d4 a2 ff 9a a9 ff 53 01 a9 f8 53 02")
    reg(5, 0)
    reg(0, BASE)
    emit("03 02 82 a0 50 8e 02 00 8c 03 00 e8 d0 f7")  # 256 words from $5000 on
    emit("a9 4d 8d 00 22 a9 52 8d 01 22 a9 91 8d 02 22 a9 3c 8d 03 22")
    loop = 0xE000 + len(code)
    for k in range(6):
        step = 32 if k & 1 else 1
        old, new = 0x10 + k, 0x41 + 9 * k
        words = [0x5000 + old] + [0x5000 + new + step * i for i in range(2)]
        reg(5, 0x800 if k & 1 else 0)
        for copy in range(2):
            reg(0, TO)
            reg(1, BASE + old)
            if k & 2:
                emit(f"03 01 13 {new:02x} 03 02")
            else:
                emit(f"03 01 13 05 a9 {new:02x} 8d 02 00 03 02")  # the last of two counts
            if copy:
                emit("73 02 00 02 00 02 00" * 3)
                reg(1, TO)
                emit("03 02")
            first = len(expected)
            read(3)
            expected[first:] = words
    emit(f"4c {loop & 255:02x} {loop >> 8:02x}")
    rom = bytearray(8192)
    assert len(code) < 8000
    rom[:len(code)] = code
    rom[-2:] = bytes.fromhex("00 e0")
    return rom, expected


def main():
    rom, expected = program()
    for core in "asm", "jit":
        os.environ["MAKEFLAGS"] = f"CPU_CORE={core}"
        ram = bench.run(rom, frames=300)
        at = ram.index(bytes.fromhex("4d 52 91 3c")) + OUT - 0x2200
        got = [int.from_bytes(ram[at + 2*i:at + 2*i + 2], "little") for i in range(len(expected))]
        bad = [(i, hex(g), hex(e)) for i, (g, e) in enumerate(zip(got, expected)) if g != e]
        assert not bad, (core, bad)
        print(f"{core}: {len(got)} words match")


if __name__ == "__main__":
    main()
