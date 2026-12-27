"""Compare the native CD BIOS (src/bios) with what the System Card did.

usage: bios.py [--frames N] [-v]

A test disc makes calls. After each one it saves the registers, the BIOS's part of the zero
page and its variables at $2200. These have to be the same as in a recording of the card, and
so do the registers of the VDC, VRAM, the colors and other memory at the end, but for what is
listed at IGNORE. tests/bios.json.gz is that recording. It was made before the emulator lost its
support for the card (a622abb), so calls can only be added to the test with that version.
"""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import struct
import tempfile

import cdcopy
from cdcopy import DATA_SECTOR, STEP, W16

LOG_BANK, RECORD, PER_BANK = 0x68, 256, 32
# Registers and flags at 0, the zero page from $F0 at 16, $2200 from 32 on
VARS = 32
names = []
flags = []	# which bits of P count, and which registers

# What games have no use for: counters and scratch of the card's own loops, and the
# frames of two times that pass
IGNORE = {0x2241, 0x2247, 0x2248, 0x2249, 0x227A, 0x227B, 0x2268, 0x2280, 0x2281, *range(0x2286, 0x2291),
          *range(0x22B3, 0x22C0), 0x226F, 0x2270, 0x2271, 0x225C, 0x225F}


def program():
    b = bytearray()
    names.clear()
    flags.clear()

    def emit(*x): b.extend(x)

    def put(a, v): emit(0xA9, v & 255, 0x8D, *W16(a))

    def put16(a, v):
        put(a, v)
        put(a + 1, v >> 8)

    # Saves the registers and variables to the next record: JSR here right after a call
    SAVER, PAGE, BANK = 0x4003, 0x3FF0, 0x3FF1
    emit(0x4C, 0, 0)
    emit(0x08, 0x78, 0x48, 0xAD, *W16(BANK), 0x53, 0x40, 0xAD, *W16(PAGE), 0x85, 0x13, 0x64, 0x12)
    emit(0x98, 0xA0, 2, 0x91, 0x12, 0x8A, 0x88, 0x91, 0x12, 0x68, 0x88, 0x91, 0x12)
    emit(0x68, 0xA0, 3, 0x91, 0x12, 0xBA, 0x8A, 0x18, 0x69, 2, 0xC8, 0x91, 0x12)
    emit(0xA0, 16, 0xA2, 0, 0xB5, 0xF0, 0x91, 0x12, 0xC8, 0xE8, 0xE0, 16, 0xD0, 0xF6)
    emit(0xA2, 0, 0xBD, 0, 0x22, 0x91, 0x12, 0xC8, 0xE8, 0xE0, 0xC0, 0xD0, 0xF5)
    emit(0xEE, *W16(PAGE), 0xAD, *W16(PAGE), 0xC9, 0xC0 + PER_BANK, 0xD0, 8, 0xA9, 0xC0, 0x8D, *W16(PAGE), 0xEE, *W16(BANK))
    emit(0x60)
    b[1:3] = W16(0x4000 + len(b))

    def save(name, p=0xC3, regs="AXYPS"):
        names.append(name)
        flags.append((p, regs))
        emit(0x20, *W16(SAVER))

    def call(name, n, a=0, x=0, y=0, ax=None, bx=None, cx=None, dx=None, p=0xC3, regs=None):
        for at, v in ((0x20F8, ax), (0x20FA, bx), (0x20FC, cx), (0x20FE, dx)):
            if v is not None: put16(at, v)
        emit(0xA2, x, 0xA0, y, 0xA9, a, 0x20, *W16(0xE000 + n * 3))
        # The CD calls leave numbers of their own in X and Y.
        save(name, p, regs or ("APS" if n < 30 else "AXYPS"))

    def lba(n, kind): return dict(cx=(n >> 8 & 255) << 8 | n >> 16, dx=kind << 8 | n & 255)

    def fill_vram():	# with zeros
        emit(0x03, 0, 0x13, 0, 0x23, 0, 0x03, 2, 0xA2, 0x80, 0xC2)
        emit(0x13, 0, 0x23, 0, 0x88, 0xD0, 0xF9, 0xCA, 0xD0, 0xF6)

    emit(0x78)
    put(PAGE, 0xC0)
    put(BANK, LOG_BANK)
    fill_vram()
    # All colors, which the card has set for its title
    put16(0x402, 0)
    emit(0xA2, 0)
    for _ in range(2): emit(0x8E, 4, 4, 0x9C, 5, 4, 0xCA, 0xD0, 0xF7)
    emit(0xA9, 70, 0xCA, 0xD0, 0xFD, 0x88, 0xD0, 0xFA, 0x3A, 0xD0, 0xF7)	# until nobody holds RUN
    for i in (*range(0x2216, 0x223C), *range(0x2280, 0x2284), *range(0x2286, 0x22C0)): put(i, 0)
    put(0x20F7, 0)
    put(0x2249, 0x12)
    put(0x224A, 0x34)
    put(0x224B, 0x56)
    save("start", 0)
    # ---- video ----
    call("getver", 30, p=0)
    for v in (0, 3, 7, 1): call(f"scrsiz {v}", 35, v, p=0)
    for v in (0x0A, 0x80, 0): call(f"dotmod {v}", 36, v, p=0)
    for m, x, y in ((0, 32, 28), (0, 40, 28), (1, 40, 28), (1, 45, 30), (4, 32, 30), (5, 42, 24), (0, 9, 20), (0, 34, 10), (2, 32, 31), (0, 32, 30)):
        call(f"scrmod {m} {x} {y}", 37, m, x, y, p=1)
    for v in range(4): call(f"imode {v}", 38, v, p=0)
    for n, name in ((39, "vmode"), (40, "hmode"), (42, "rcron"), (43, "rcroff"), (44, "irqon"), (45, "irqoff"), (46, "bgon"),
                    (47, "bgoff"), (48, "spron"), (49, "sproff"), (50, "dspon"), (51, "dspoff"), (50, "dspon again")):
        call(name, n, p=0)
    call("dmamod", 52, 0x10, p=0)
    call("dmamod 0", 52, 0, p=0)
    put16(0x2214, 0x7F00)
    call("satclr", 54, p=0)
    for i in range(8): put(0x2217 + i, 0x31 + i)
    call("sprput", 55, p=0)
    call("sprput 2", 55, p=0)
    call("sprdma", 53, p=0)
    call("setrcr", 56, 0x80, 1, p=0)
    call("setwrt", 58, 0x00, 0x30, p=0)
    emit(0x13, 0x5A, 0x23, 0xA5)
    call("setred", 57, 0x00, 0x30, p=0)
    emit(0xAD, 2, 0, 0x8D, *W16(0x2040), 0xAD, 3, 0)
    save("vram read", 0)
    call("setdma", 59, ax=0x10, bx=0x3000, cx=0x40, dx=0x3100, p=0)
    put(0x221F, 2)
    put16(0x2220, 0x4000)
    put16(0x2223, 0x4100)
    put(0x2222, 2)
    put(0x2225, 1)
    call("colorcmd", 76, p=0)
    # ---- numbers ----
    for v in (0, 9, 10, 57, 99, 100, 255): call(f"binbcd {v}", 60, v, p=1)
    for v in (0, 9, 0x10, 0x57, 0x99, 0x0A, 0xA0): call(f"bcdbin {v:02x}", 61, v, p=1)
    emit(0x38)
    for v in range(3):
        call(f"rnd {v}", 62, p=0)
    for v in range(7): call(f"setvec {v}", 31, v, 0xE2 if v < 6 else 0, 0xE8 if v < 6 else 0xE0, p=0)
    call("memopen", 74, p=1)
    call("joysns", 33, p=0)
    call("joysns again", 33, p=0)
    # ---- font: a space, a letter, kana, kanji, and what there is none of ----
    for v in (0x8140, 0x8260, 0x829F, 0x8340, 0x889F, 0x93FA, 0x947E, 0x817F, 0x813F, 0x81FD, 0x8540, 0xE040, 0xEA9E, 0x8000, 0x20):
        for small in 0, 1:
            call(f"getfnt {v:04x} {small}", 32, ax=v, bx=0x3000 + 0x40 * small, dx=small << 8, p=0x82)
    # ---- a routine without an entry in the table, called by Valis ----
    text = bytes.fromhex("04 02 03 20 21 22 23 ff 00 1f 13 41 ff 01 25 02 42 43 ff ff")
    for i, x in enumerate(text): put(0x3180 + i, x)
    put16(0x20F8, 0x3180)
    emit(0xA9, 1, 0x53, 0x40, 0x20, 0x50, 0xC9)
    save("print", 0x82)
    # ---- the CD ----
    call("contnts", 12, cx=0)

    for what, track in ((0, 0), (1, 0), (2, 1), (2, 2)):
        call(f"dinfo {what} {track}", 11, ax=track << 8 | what, bx=0x3100)
    emit(0xAD, 0, 0x31, 0xAE, 1, 0x31, 0xAC, 2, 0x31)
    save("dinfo data", 0)
    call("base track", 2, ax=2, bx=0x8000, cx=0)
    call("base first", 2, ax=0x0600, bx=0x4000, cx=1)
    call("base sector", 2, ax=0, bx=2, cx=2)
    call("base again", 2, ax=2, bx=0x8000, cx=0)
    D = DATA_SECTOR
    for name, kind, ax, bx in (("bytes", 0, 5001, 0x8123), ("one byte", 0, 1, 0x9800), ("sectors", 1, 2, 0x8000), ("2047 bytes", 0, 2047, 0x9801),
                               ("bank in page 5", 5, 5, 0x74), ("4 sectors to a bank", 3, 4, 0x76), ("no bytes", 0, 0, 0x8000),
                               ("no sectors", 1, 0, 0x8000), ("bad kind", 7, 1, 0x8000), ("vram bytes", 0xFE, 3000, 0x2000),
                               ("odd vram bytes", 0xFE, 2049, 0x2800), ("vram sectors", 0xFF, 3, 0x1000)):
        call("read " + name, 3, ax=ax, bx=bx, **lba(D + len(names) % 7, kind))
    call("seek", 4, **lba(D, 0))
    call("stat 0", 9, 0)
    call("stat 1", 9, 1)
    for v in (0, 8, 12, 0xF): call(f"fade {v}", 15, v, p=0x82)
    # ---- ADPCM ----
    call("ad_reset", 16, p=0)
    call("ad_stat", 23, p=0x82)
    call("trans", 17, ax=4, bx=0x1000, **lba(D, 0))
    call("trans on", 17, ax=1, bx=0x1000, **lba(D + 4, 1))
    call("ad_write", 19, ax=3001, bx=0x8000, cx=0x4000, dx=0, p=0x82)
    call("ad_write on", 19, ax=301, bx=0x8100, cx=0xFFFF, dx=0, p=0x82)
    call("ad_read", 18, ax=5000, bx=0x8000, cx=0x1000, dx=0, p=0x82)
    call("ad_read to a bank", 18, ax=0x2100, bx=0x78, cx=0x1000, dx=0x0500, p=0)
    call("ad_read to vram", 18, ax=0x900, bx=0x3800, cx=0x3000, dx=0xFF00, p=0x82)
    call("ad_read bad", 18, ax=0x900, bx=0x3800, cx=0x3000, dx=0x0900, p=0x82)
    call("ad_play", 20, ax=0x3000, bx=0x1000, dx=0x0E00, p=0x82)
    call("ad_stat playing", 23, p=0x82)
    call("ad_play again", 20, ax=0x3000, bx=0x1000, dx=0x0E00, p=0x82)
    call("ad_stop", 22, p=0)
    call("ad_stat stopped", 23, p=0)
    call("ad_play bad", 20, ax=0x3000, bx=0x1000, dx=0x1000, p=0)
    # ---- audio, track 1 ----
    call("play track", 6, ax=1, bx=0x8000, cx=2, dx=0x8300)
    call("play sector", 6, ax=0, bx=0x0040, cx=0, dx=0x0190)
    call("play time", 6, ax=0x0200, bx=0x4010, cx=0x0300, dx=0x4300)
    call("play to the end", 6, ax=0x0200, bx=0x4010, cx=0, dx=0xC100)
    call("subq", 10, bx=0x3200)
    emit(0xAD, 0, 0x32, 0xAE, 1, 0x32, 0xAC, 2, 0x32)
    save("subq data", 0)
    call("pause", 8)
    call("pause again", 8)
    call("play on", 6, ax=0, bx=0xC000, cx=2, dx=0x8300)
    call("search", 7, ax=1, bx=0x8000)
    # ---- arithmetic ----
    for i, (v, w) in enumerate(((0x1234, 0x0056), (0xFFFF, 0xFFFF), (0x8001, 0x0003), (0x00C8, 0x2710), (0x7FFF, 0x8000), (0x0090, 0x0000))):
        for n, name in ((63, "mul8u"), (64, "mul8s"), (65, "mul16u"), (66, "div16s"), (67, "div16u"), (68, "sqrt"), (79, "mul16s"), (80, "div8u")):
            if n == 80 and not w & 255: continue	# the card divides by zero for ever
            call(f"{name} {i}", n, ax=v, bx=w, cx=w, dx=0, p=0xC3)
    for v in (0, 1, 0x40, 0x56, 0x57, 0x99): call(f"sin {v}", 69, v, p=0xC3)
    for v in (0x21, 0, 0x5A, 0x5B): call(f"cos {v}", 70, v, p=0xC3)
    for x in (0, 7, 64): call(f"atni {x}", 71, 0, x, ax=0x1234, p=0xC3)
    # ---- backup RAM ----
    for i, c in enumerate(b"!BM FORMAT!"): put(0x3340 + i, c)
    for i, c in enumerate(b"FIRST FILE 1SECOND FILE2THIRD FILE 3"): put(0x3300 + i, c)
    for i in range(0x40): put(0x3400 + i, i * 7 + 3)
    for i in range(0x60): put(0x3500 + i, 0)
    bm = dict(p=0x82)
    call("bm_free", 25, **bm)
    call("bm_format wrong", 24, ax=0x3300, **bm)
    call("bm_format", 24, ax=0x3340, **bm)
    call("bm_free formatted", 25, **bm)
    call("bm_files none", 29, 0, ax=1, bx=0x3580, **bm)
    call("bm_write new", 27, ax=0x3300, bx=0x3400, cx=0x20, dx=0, **bm)
    call("bm_write second", 27, ax=0x330C, bx=0x3410, cx=0x10, dx=0, **bm)
    call("bm_write grow", 27, ax=0x3300, bx=0x3420, cx=0x20, dx=0x18, **bm)
    call("bm_write inside", 27, ax=0x3300, bx=0x3430, cx=4, dx=4, **bm)
    call("bm_write too big", 27, ax=0x3318, bx=0x3400, cx=0x7F00, dx=0, **bm)
    call("bm_free used", 25, **bm)
    call("bm_read", 26, ax=0x3300, bx=0x3500, cx=0x40, dx=2, **bm)
    call("bm_read past", 26, ax=0x3300, bx=0x3500, cx=4, dx=0x60, **bm)
    call("bm_read missing", 26, ax=0x3324, bx=0x3500, cx=4, dx=0, **bm)
    for k in range(1, 5): call(f"bm_files {k}", 29, ax=k, bx=0x3580 + k * 16, **bm)
    call("bm_delete", 28, ax=0x3300, **bm)
    call("bm_delete missing", 28, ax=0x3300, **bm)
    call("bm_files after delete", 29, ax=1, bx=0x3580, **bm)
    call("bm_read after delete", 26, ax=0x330C, bx=0x3540, cx=0x10, dx=0, **bm)
    call("bm_free at the end", 25, **bm)
    # ---- sound, see also psg.c ----
    put(0x20E7, 0x80)
    call("psg off", 72, dx=0x0100, p=0)
    call("psg on", 72, ax=1, dx=0x0000, p=0)
    # ---- interrupts ----
    hook = bytes.fromhex("e6 40 ba 86 41 a9 55 a2 66 a0 77 60")	# INC $40 / TSX / STX $41 / change A, X, Y / RTS
    raster = bytes.fromhex("e6 42 ba 86 43 a9 55 a2 66 a0 77 60")
    for i, x in enumerate(hook): put(0x3F40 + i, x)
    for i, x in enumerate(raster): put(0x3F60 + i, x)
    for i in range(4): put(0x2040 + i, 0)
    call("hook vsync", 31, 4, 0x40, 0x3F, ax=0, bx=0, cx=0, dx=0, p=0)
    call("hook raster", 31, 5, 0x60, 0x3F, p=0)
    call("raster line", 56, 0x80, 0, p=0)
    put16(0x220C, 0x11)
    put16(0x2210, 0x22)
    put16(0x220E, 0x33)
    put16(0x2212, 0x44)
    call("raster on", 42, p=0)
    call("display on", 50, p=0)
    call("vsync", 41, p=0, regs="XYS")
    put(0x20F5, 0x50)
    for _ in range(3): emit(0x20, *W16(0xE000 + 41 * 3))
    emit(0x78, 0xA5, 0x40, 0xA6, 0x41, 0xA4, 0x43)
    save("hooks", 0)
    emit(0xA5, 0x42)
    save("raster hook", 0)
    emit(0x58, 0xA9, 0x12, 0xA2, 0x34, 0xA0, 0x56, 0x18)
    emit(0x48, 0xA5, 0x40, 0xC5, 0x40, 0xF0, 0xFC, 0x68, 0x78)	# until the next VBlank
    save("registers after an interrupt", 1)
    put(0x20F5, 0)
    call("raster off", 43, p=0)
    call("display off", 51, p=0)
    call("irq off", 45, p=0)
    put(STEP, 1)
    emit(0x80, 0xFE)
    assert len(b) < 0x3C00, len(b)
    assert LOG_BANK + (len(names) - 1) // PER_BANK < 0x74
    return b, 1


def state(path):
    data = (path / "state").read_bytes()

    def chunk(name):
        i = data.index(name) + len(name)
        return data[i+4:i+4+struct.unpack_from("<I", data, i)[0]]
    vram = chunk(b"\x04VRAM")
    assert len(vram) == 0x20000
    # vdcline.c keeps copies of the sprite table in the last 512 words, which a PC Engine does not have.
    return vram[:0x1FC00] + bytes(0x400), chunk(b"palette_table")[:1024]


def vdc_registers(ram):
    """The VDC counts in SOUR, DESR and LENR while it copies. The recording has them as setdma wrote them."""
    regs = list(struct.unpack_from("<20H", ram, 0x1144))
    if regs[18] == 0xFFFF:	# done: $41 words
        assert regs[16:18] == [0x3041, 0x3141], "setdma copied something else"
        regs[16:19] = [0x3000, 0x3100, 0x40]
    return struct.pack("<20H", *regs)


def results(ram, bank, sym, vram, colors):
    """What is compared: the record of each call and hashes of the memory"""
    log = b"".join(bank(LOG_BANK + i) for i in range(len(names) // PER_BANK + 1))
    memory = {"VDC registers": vdc_registers(ram), "VRAM": vram, "colors": colors, "ADPCM RAM": ram[sym["_samples"]:][:65536],
              "backup RAM": ram[sym["_g_backup"]:][:0x2000], "RAM at $3300": ram[sym["_g_cpuram"] + 0x1300:][:0x300],
              **{f"bank {i:02x}": bank(i) for i in range(0x74, 0x88)}}
    return {"calls": [[name, log[n*RECORD:n*RECORD + VARS + 0xC0].hex()] for n, name in enumerate(names)],
            "memory": {k: hashlib.sha1(v).hexdigest() for k, v in memory.items()}}


def compare(card, ours, verbose):
    bad = 0
    known = set()
    assert [c[0] for c in card["calls"]] == names, "the recording is of other calls"
    for n, (name, a) in enumerate(card["calls"]):
        x, y = bytes.fromhex(a), bytes.fromhex(ours["calls"][n][1])
        what = [f"{r} {x[i]:02x} {y[i]:02x}" for i, r in enumerate("AXYPS")
                if (x[i] ^ y[i]) & (flags[n][0] if r == "P" else 255) and r in flags[n][1]]
        more = [f"${0xE0 + i:02X} {x[i]:02x} {y[i]:02x}" for i in range(16, 32)
                 if x[i] != y[i] and not (i == 28 and name.startswith(("getfnt", "print")))]
        more += [f"${0x2200 - VARS + i:04X} {x[i]:02x} {y[i]:02x}" for i in range(VARS, VARS + 0xC0)
                 if x[i] != y[i] and 0x2200 - VARS + i not in IGNORE]
        # A variable that stays different counts once.
        what += [m for m in more if m not in known]
        known = set(more)
        if what:
            bad += 1
            print(f"{n} {name} (card, native): " + ", ".join(what))
        elif verbose: print(f"{n} {name}: ok")
    for name, a in card["memory"].items():
        if a != ours["memory"][name]:
            bad += 1
            print(f"{name} differs")
    print(f"{len(names)} calls, {bad} differences")
    return bad


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--frames", type=int, default=3000)
    p.add_argument("-v", action="store_true", help="name the calls")
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "run"
        ram, bank, seen, steps, sym = cdcopy.run(path, "-DBACKUP_SIZE=8192 -DJIT_CHUNKS=180", args.frames, program,
                                             ["KEPT=0x1cf000"])	# the larger memory needs room
        assert steps in seen, "did not get to the end"
        ours = results(ram, bank, sym, *state(path))
    card = json.loads(gzip.decompress(Path(__file__).with_name("bios.json.gz").read_bytes()))
    raise SystemExit(compare(card, ours, args.v) != 0)


if __name__ == "__main__":
    main()
