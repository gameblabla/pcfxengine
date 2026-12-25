"""Check the loops of the System Card that cdrom.c runs in bulk.

usage: cdcopy.py [--frames N] [--defs ...]

A test disc reads sectors to RAM and VRAM and moves data to and from ADPCM RAM with
calls to the System Card, over translated code, across banks and with odd lengths.
Runs once with the bulk copies and once without them (-DNO_BULK=1). The data has to
be right, both runs have to leave the same state, and the copies that do not wait
for the drive have to take the guest the same time.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
from pathlib import Path
import random
import shutil
import struct
import subprocess
import tempfile

from headless import EMU, NM, ROOT

W16 = lambda a: [a & 255, a >> 8]
STEP, SAVED, BACK = 0x3F00, 0x3E00, 0x3000
TICKS, TIMES, HANDLER = 0x3F02, 0x3F20, 0x3F80
CD_READ, AD_RESET, AD_READ, AD_WRITE = 0xE009, 0xE030, 0xE036, 0xE039
DATA_SECTOR = 20	# of the track
R = random.Random(1)
DATA = bytearray(R.randbytes(2048 * 40))
RAM_LEN, VRAM_LEN, BIG_LEN = 5001, 6002, 9000


def program():
    b = bytearray()
    steps = 0

    def emit(*x):
        b.extend(x)

    def put(a, v):
        emit(0xA9, v & 255, 0x8D, *W16(a))

    def step():
        nonlocal steps
        steps += 1
        put(STEP, steps)
        emit(0x08, 0x78, 0xAD, *W16(TICKS), 0x8D, *W16(TIMES + steps * 2))
        emit(0xAD, *W16(TICKS + 1), 0x8D, *W16(TIMES + steps * 2 + 1), 0x28)

    def call(f, ax=0, bx=0, cx=0, dx=0):
        for a, v in ((0x20F8, ax), (0x20FA, bx), (0x20FC, cx), (0x20FE, dx)):
            put(a, v)
            put(a + 1, v >> 8)
        emit(0x20, *W16(f))
        for i in range(8):	# what it leaves in its variables
            emit(0xA5, 0xF8 + i, 0x8D, *W16(SAVED + steps * 8 + i))

    def read(sector, length, bx, kind):
        call(CD_READ, length, bx, (sector >> 8 & 255) << 8 | sector >> 16, kind << 8 | sector & 255)

    # Count timer interrupts, 8192 cycles each: PHA / STA $1403 / INC / BNE / INC / PLA / RTI
    irq = bytes([0x48, 0x8D, 0x03, 0x14, 0xEE, *W16(TICKS), 0xD0, 3, 0xEE, *W16(TICKS + 1), 0x68, 0x40])
    for i, x in enumerate(irq): put(HANDLER + i, x)
    emit(0x78)
    put(TICKS, 0)
    put(TICKS + 1, 0)
    put(0x2204, HANDLER)
    put(0x2205, HANDLER >> 8)
    emit(0x47 + 0x80 - 0x20, 0xF5)	# SMB2: the System Card passes them on
    put(0x0C00, 7)
    put(0x0C01, 1)
    emit(0xAD, 0x02, 0x14, 0x29, 0xFB, 0x8D, 0x02, 0x14, 0x58)
    # INC $40 / RTS where data goes later, until it is translated
    for a in 0x6500, 0x9100:
        for i, x in enumerate((0xE6, 0x40, 0x60)): put(a + i, x)
        for _ in range(4): emit(0x20, *W16(a))
    step()
    read(DATA_SECTOR, RAM_LEN, 0x6123, 0)
    step()
    read(DATA_SECTOR + 4, VRAM_LEN, 0x1000, 0xFE)
    step()
    emit(0x20, *W16(AD_RESET))
    step()
    call(AD_WRITE, RAM_LEN, 0x6123, 0x0100, 0)
    step()
    call(AD_READ, RAM_LEN - 1, 0x8000, 0x0100, 0)
    step()
    call(AD_READ, 0x700, BACK, 0x0333, 0)	# within the length
    step()
    read(DATA_SECTOR + 8, BIG_LEN, 0x8000, 0)	# the bank after it is mapped as well
    step()
    call(AD_WRITE, BIG_LEN, 0x8000, 0xF000, 0)	# wraps around in ADPCM RAM
    step()
    call(AD_READ, BIG_LEN, 0x0074, 0xF000, 0x0500)	# to banks from $74 on, in page 5
    step()
    # VRAM back to $6000
    emit(0x78, 0x03, 0x01, 0x13, 0x00, 0x23, 0x10, 0x03, 0x02, 0xA9, 0x00, 0x85, 0x10, 0xA9, 0x60, 0x85, 0x11)
    emit(0xA2, 0x18, 0xC2)
    emit(0xAD, 0x02, 0x00, 0x91, 0x10, 0xC8, 0xAD, 0x03, 0x00, 0x91, 0x10, 0xC8, 0xD0, 0xF2, 0xE6, 0x11, 0xCA, 0xD0, 0xED)
    step()
    emit(0x80, 0xFE)
    assert len(b) < 0x1800
    return b, steps


def make_disc(path, program):
    (path / "audio.bin").write_bytes(bytes(2352 * 300))
    track = bytearray(2048 * 300)
    code, steps = program()
    size = (len(code) + 2047) // 2048
    header = bytes([0, 0, 2, size]) + bytes.fromhex("00 40 00 40 00 01 02 03 04")
    track[2048:2048+len(header)] = header
    bios = (path / "syscard3.pce").read_bytes()
    track[:1237] = bios[0x3fae1:0x3ffb6]
    start = bios.index(b"PC Engine CD-ROM SYSTEM")
    track[2080:2080+74] = bios[start:start+74]
    track[4096:4096+len(code)] = code
    track[DATA_SECTOR*2048:DATA_SECTOR*2048+len(DATA)] = DATA
    (path / "game.bin").write_bytes(track)
    (path / "game.cue").write_text('''FILE "audio.bin" BINARY
  TRACK 01 AUDIO
    INDEX 01 00:00:00
FILE "game.bin" BINARY
  TRACK 02 MODE1/2048
    PREGAP 00:03:00
    INDEX 01 00:00:00
''')
    return steps


def run(path, defs, frames, program=program, options=(), title=True):
    path.mkdir()
    shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
    for file in ("Makefile", "syscard3.pce"):
        shutil.copy(ROOT / file, path)
    (path / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
    steps = make_disc(path, program)
    (path / "pad").write_text("1300 0x01\n1330 NONE\n1450 0x01\n1480 NONE\n" + "1700 START\n1850 NONE\n" * title)
    with (path / "log.txt").open("w") as log:
        subprocess.run(["make", "-sj4", "HUCARD=", f"TEST_DEFS={defs}", *options], cwd=path, check=True, stdout=log, stderr=log)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=path, check=True, stdout=log, stderr=log)
        subprocess.run([EMU, "boot.cue", "--auto-run", "--commands", "pad", "--swap-disc", "1400", "game.cue",
                        "--frames", str(frames), "--ram-csv", "csv", "--ram-word", "0x1028", "--ram-word", hex(STEP),
                        "--dump", "ram", "ram", "--state-out", "state"], cwd=path, check=True, stdout=log, stderr=log)
    out = subprocess.check_output([NM, "fxeng.elf"], cwd=path, text=True)
    sym = {p[2]: int(p[0], 16) for p in map(str.split, out.splitlines()) if len(p) == 3}
    ram = (path / "ram").read_bytes()
    bank = lambda n: ram[struct.unpack_from("<I", ram, sym["_g_hwmap"] + n * 4)[0]:][:0x2000]
    seen = {}	# step: first PC-FX and guest frame in it or a later one
    for row in list(csv.reader((path / "csv").open()))[1:]:
        if (int(row[2]) & 255) <= steps:
            for n in range(1, (int(row[2]) & 255) + 1): seen.setdefault(n, (int(row[0]), int(row[1])))
    return ram, bank, seen, steps, sym


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--frames", type=int, default=3400)
    p.add_argument("--defs", default="")
    p.add_argument("--bios", default="card", help="hle: native code, which has no loops to compare the time of")
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(2) as pool:
        runs = list(pool.map(lambda n: run(Path(tmp) / f"r{n}", (args.defs, "-DNO_BULK=1")[n], args.frames,
                                      options=[f"BIOS={args.bios}"], title=args.bios == "card"), (0, 1)))
    for name, (ram, bank, seen, steps, sym) in zip(("bulk", "loops"), runs):
        assert steps in seen, f"{name}: stopped in step {max(seen, default=0)} of {steps}"
        first, big = DATA[:RAM_LEN], DATA[8*2048:8*2048+BIG_LEN]
        adpcm = ram[sym["_samples"]:][:0x10000]
        assert bank(0x74)[:0x2000] + bank(0x75)[:BIG_LEN-0x2000] == big, f"{name}: ADPCM RAM to banks"
        assert (adpcm + adpcm)[0xF000:0xF000+BIG_LEN] == big, f"{name}: RAM to ADPCM RAM"
        assert ram[BACK:BACK+0x700] == first[0x233:0x933], f"{name}: ADPCM RAM to RAM"
        pages = b"".join(bank(ram[0x1120 + i]) for i in range(8))
        assert pages[0x6000:0x6000+VRAM_LEN] == DATA[4*2048:4*2048+VRAM_LEN], f"{name}: disc to VRAM"
        assert pages[0x8000:0x8000+BIG_LEN] == big, f"{name}: disc to RAM"
    a, b = runs
    assert a[0][SAVED:SAVED+0x80] == b[0][SAVED:SAVED+0x80], "the System Card's variables differ"
    for k in "_port", "_read_addr", "_write_addr", "_remaining", "_read_latch":
        assert a[0][a[4][k]:][:2] == b[0][b[4][k]:][:2], k
    for n in 4, 5, 6, 8, 9:	# those with ADPCM RAM
        t = [struct.unpack_from("<2H", r[0], TIMES + n * 2) for r in runs]
        took = [y - x for x, y in t]
        host = [r[2][n+1][0] - r[2][n][0] for r in runs]
        print(f"step {n}: {took[0]} and {took[1]} timer interrupts, PC-FX frames {host[0]} and {host[1]}")
        assert args.bios == "hle" or took[1] > 5 and abs(took[0] - took[1]) <= 1
    print("System Card copies passed")


if __name__ == "__main__":
    main()
