"""Check that the CD BIOS copies the right data.

usage: cdcopy.py [--frames N] [--defs ...]

A test disc reads sectors to RAM and VRAM and moves data to and from ADPCM RAM with
calls to the BIOS, over translated code, across banks and with odd lengths. It also takes
sectors from the drive on its own with the loops of Sapphire, see run_loop in src/io/cdrom.c.
"""
import argparse
import csv
from pathlib import Path
import random
import shutil
import struct
import subprocess
import tempfile

import cdboot
from headless import EMU, NM, ROOT

W16 = lambda a: [a & 255, a >> 8]
STEP, SAVED, BACK = 0x3F00, 0x3E00, 0x3000
TICKS, TIMES, HANDLER = 0x3F02, 0x3F20, 0x3F80
CD_READ, AD_RESET, AD_READ, AD_WRITE = 0xE009, 0xE030, 0xE036, 0xE039
DATA_SECTOR = 20	# of the track
TRACK_LBA, OWN_SECTOR, OWN_BANK = 525, 12, 0x79
R = random.Random(1)
DATA = bytearray(R.randbytes(2048 * 40))
PATCHES = [(1, 0, 0), (0, 1, 0), (1, 1, 0), (1, 1, 1)]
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
    emit(0x47 + 0x80 - 0x20, 0xF5)	# SMB2: the BIOS passes them on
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
    # READ(6) of three sectors without the BIOS, to $C001
    ack = bytes((0xAD, 2, 0x18, 9, 0x80, 0x8D, 2, 0x18, 0x29, 0x7F, 0x8D, 2, 0x18))
    lba = TRACK_LBA + DATA_SECTOR + OWN_SECTOR
    emit(0xA9, OWN_BANK, 0x53, 0x40)
    put(0x201E, 1)
    put(0x201F, 0xC0)
    put(0x1800, 0x81)
    for x in 8, lba >> 16, lba >> 8 & 255, lba & 255, 3, 0:
        put(0x1801, x)
        emit(*ack)
    emit(0xAD, 0, 0x18, 0x29, 0xF8, 0xC9, 0xC8, 0xD0, 0xF7)	# until the data comes
    take = lambda nops, *end: (0xAD, 8, 0x18, 0x91, 0x1E, *[0xEA] * nops, 0xC8, *end, 0xD0, (-8 - nops - len(end)) & 255)
    emit(0xA0, 0, 0xA2, 7, *take(3), 0xE6, 0x1F, 0xCA, 0xD0, 0xF0)
    emit(*take(2, 0xC0, 0xF6), *take(3), 0xE6, 0x1F)
    emit(0xA2, 8, *take(0), 0xE6, 0x1F, 0xCA, 0xD0, 0xF3)
    emit(0xA2, 8, *take(5), 0xE6, 0x1F, 0xCA, 0xD0, 0xEE)
    emit(*ack, *ack)	# status and message
    step()
    # Change the immediate bytes of ST1 and ST2 in CD RAM on every pass,
    # as Yuna does for RCR. Use VWR here so we can check every result.
    emit(0x03, 0, 0x13, 0, 0x23, 0, 0x03, 2)
    for low, high, gap in PATCHES:
        emit(0xA2, 128)
        top = len(b)
        emit(0x13, 0x41, *([0xEA] * gap), 0x23, 0xFA)
        if low: emit(0xEE, *W16(0x4000 + top + 1))
        if high: emit(0xCE, *W16(0x4000 + top + 3 + gap))
        emit(0xCA, 0xD0, (top - len(b) - 3) & 255)
    emit(0x03, 1, 0x13, 0, 0x23, 0, 0x03, 2, 0xF3, 2, 0, 0, 0x38, 0, 4)
    # Yuna loads the full 64 KiB of VRAM, then calls the addresses inside
    # the System Card's JMPs. JSR to a JMP (indirect) uses the same targets.
    read(DATA_SECTOR, 32, 0, 0xFF)
    step()
    put(0x20E7, 0x80)
    put(0x22D4, 7)
    for entry in (0xE063, 0xE0E1):
        emit(0xA0, 0, 0x20, *W16(0x4000 + len(b) + 7), 0x80, 3, 0x6C, *W16(entry + 1))
        if entry == 0xE063:
            emit(0x8C, *W16(STEP + 1))  # EX_JOYSNS returns Y = 5
    # Fray can be holding a tile byte in A when VBlank takes a palette command.
    # Try both the BIOS alone and a game hook that changes A before returning.
    emit(0x78, 0x20, *W16(0xE084))  # SEI / EX_IRQON
    put(0x2208, 0x90)
    put(0x2209, 0x3F)
    put(0x3F90, 0x62)  # CLA / RTS
    put(0x3F91, 0x60)
    put(0x2220, 0)
    put(0x2221, 0x60)
    put(0x2222, 1)
    put(0x2225, 0)
    for i, hooks in enumerate((4, 0x14)):
        put(0x20F5, hooks)
        put(0x221F, 2)
        emit(0xA9, 0xD0 + i, 0x58, 0xAE, 0x1F, 0x22, 0xD0, 0xFB, 0x78)  # CLI / LDX COLOR_CMD / BNE / SEI
        emit(0x85, 0x41 + i)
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
    track[2080:2104] = b"PC Engine CD-ROM SYSTEM\0"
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


def run(path, defs, frames, program=program, options=()):
    path.mkdir()
    shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
    shutil.copy(ROOT / "Makefile", path)
    (path / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
    steps = make_disc(path, program)
    (path / "pad").write_text(cdboot.menu_pad())
    with (path / "log.txt").open("w") as log:
        subprocess.run(["make", "-sj4", "HUCARD=", f"TEST_DEFS={defs}", *options], cwd=path, check=True, stdout=log, stderr=log)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=path, check=True, stdout=log, stderr=log)
        subprocess.run([EMU, "--save-dir", ".", "boot.cue", "--auto-run", "--commands", "pad", "--swap-disc", "1400", "game.cue",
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


def state(path):
    data = (path / "state").read_bytes()

    def chunk(name):
        i = data.index(name) + len(name)
        return data[i+4:i+4+struct.unpack_from("<I", data, i)[0]]
    vram = chunk(b"\x04VRAM")
    assert len(vram) == 0x20000
    # vdcline.c keeps copies of the sprite table in the last 512 words, which a PC Engine does not have.
    return vram[:0x1FC00] + bytes(0x400), chunk(b"palette_table")[:1024]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--frames", type=int, default=3400)
    p.add_argument("--defs", default="")
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        ram, bank, seen, steps, sym = run(Path(tmp) / "run", args.defs, args.frames)
        vram, _ = state(Path(tmp) / "run")
    assert steps in seen, f"stopped in step {max(seen, default=0)} of {steps}"
    first, big = DATA[:RAM_LEN], DATA[8*2048:8*2048+BIG_LEN]
    adpcm = ram[sym["_samples"]:][:0x10000]
    assert bank(0x74)[:0x2000] + bank(0x75)[:BIG_LEN-0x2000] == big, "ADPCM RAM to banks"
    assert (adpcm + adpcm)[0xF000:0xF000+BIG_LEN] == big, "RAM to ADPCM RAM"
    assert ram[BACK:BACK+0x700] == first[0x233:0x933], "ADPCM RAM to RAM"
    pages = b"".join(bank(ram[0x1120 + i]) for i in range(8))
    assert pages[0x6000:0x6000+VRAM_LEN] == DATA[4*2048:4*2048+VRAM_LEN], "disc to VRAM"
    assert pages[0x8000:0x8000+BIG_LEN] == big, "disc to RAM"
    own = DATA[OWN_SECTOR*2048:][:3 * 2048]
    assert bank(OWN_BANK)[1:1+len(own)] == own, "disc to RAM without the BIOS"
    words = bytes(v for low, high, _ in PATCHES for i in range(128) for v in (0x41 + low*i, 0xFA - high*i))
    assert ram[0x3800:0x3C00] == words, "patched ST1 and ST2"
    assert vram[:65536] == DATA[:65536], "32 sectors to VRAM"
    assert ram[STEP + 1] == 5, "indirect EX_JOYSNS"
    assert ram[0x22D4] == 0x87, "indirect PSG_DRIVER sets tempo"
    assert ram[0x2041:0x2043] == b"\xd0\xd1", f"VBlank color command changed A: {ram[0x2041:0x2043].hex()}"
    print("CD BIOS copies passed")


if __name__ == "__main__":
    main()
