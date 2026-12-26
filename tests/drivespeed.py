"""The speed of the CD drive in the menu: 40 sectors in each of the ways that games read them, with
the data checked. At 1X they have to take the guest as long as on a PC Engine, at 2X no longer than that (it sees
the time that the drive of the PC-FX takes)."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import csv
import re
import shutil
import subprocess
import sys
import tempfile

import cdboot
from headless import EMU, ROOT

SECTORS, FIRST = 40, 20
WAYS = "CD_READ", "AD_TRANS", "port", "DMA"
STAGE, SUM = 0x3000, 0x3010	# the way in use, and a sum of the last sector for each


def entry(name):
    text = (ROOT / "src/bios/bios.c").read_text()
    calls = re.search(r"enum \{\s*CD_BOOT.*?\}", text, re.S).group()
    names = re.findall(r"\b([A-Z][A-Z0-9_]+)\b", re.sub(r"/\*.*?\*/", "", calls))
    return 0xE000 + 3 * names.index(name)


def pattern(sector):
    return bytes((sector * 7 + i * 5 + (i >> 8)) & 255 for i in range(2048))


def program():
    b = bytearray()
    emit = lambda text: b.extend(bytes.fromhex(text))
    word = lambda a: f"{a & 255:02x} {a >> 8:02x}"
    stage = lambda n: emit(f"a9 {n:02x} 8d {word(STAGE)}")
    regs = lambda *v: [emit(f"a9 {x:02x} 85 {0xF8 + i:02x}") for i, x in enumerate(v)]
    # Longer than a frame, as there is one sample per field
    delay = lambda: emit("a0 a0 a2 00 ca d0 fd 88 d0 f8")

    def add_up(way, read):	# the sum of 2048 bytes that read takes to A
        emit("64 10 a0 08 a2 00")
        top = len(b)
        emit(read + " 18 65 10 85 10 e8")
        b.extend((0xD0, (top - len(b) - 2) & 255))
        emit("88")
        b.extend((0xD0, (top - len(b) - 2) & 255))
        emit(f"a5 10 8d {word(SUM + way)}")

    def adpcm_sum(way):
        at = (SECTORS - 1) * 2048 & 0xFFFF
        emit(f"a9 {at & 255:02x} 8d 08 18 a9 {at >> 8:02x} 8d 09 18 a9 0c 8d 0d 18 9c 0d 18 ad 0a 18")
        add_up(way, "ad 0a 18")

    def command():	# READ(6)
        emit("9c 00 18")
        for byte in (8, 0, 0, FIRST, SECTORS, 0):
            emit(f"a9 {byte:02x} 8d 01 18 a9 80 8d 02 18 9c 02 18")

    def wait_status():	# and take it and the message
        emit("ad 00 18 29 f8 c9 d8 d0 f7")
        emit("a9 80 8d 02 18 9c 02 18" * 2)

    emit("78 73 00 80 00 30 08 00 58")
    delay()
    # The sector number of the drive in the commands above is relative to the disc
    regs(1, 0, 0, 0x60, 0, 0, FIRST + SECTORS - 1, 1)
    stage(1)
    regs(SECTORS, 0, 0x68 + 8, 0, 0, 0, FIRST, 4)	# to banks in page 4
    emit(f"20 {word(entry('CD_READ'))}")
    stage(0x81)
    emit(f"a9 {0x70 + (SECTORS - 1) // 4:02x} 53 10")
    top = len(b)
    emit("64 10 a9 98 85 13 64 12 a0 00 a2 08")
    loop = len(b)
    emit("b1 12 18 65 10 85 10 c8")
    b.extend((0xD0, (loop - len(b) - 2) & 255))
    emit("e6 13 ca")
    b.extend((0xD0, (loop - len(b) - 2) & 255))
    emit(f"a5 10 8d {word(SUM + 1)}")
    delay()
    stage(2)
    regs(SECTORS & 31 or 32, 0, 0, 0, 0, 0, FIRST, 0)
    b[-4 * 8 + 1] = SECTORS
    emit(f"20 {word(entry('AD_TRANS'))}")
    stage(0x82)
    delay()
    adpcm_sum(2)
    delay()
    stage(3)
    command()
    emit(f"a9 {SECTORS:02x} 85 14")
    sector = len(b)
    emit("ad 00 18 29 f8 c9 c8 d0 f7")	# a sector is there
    emit("64 10 a0 08 a2 00")
    loop = len(b)
    emit("ad 08 18 18 65 10 85 10 ca")
    b.extend((0xD0, (loop - len(b) - 2) & 255))
    emit("88")
    b.extend((0xD0, (loop - len(b) - 2) & 255))
    emit("c6 14")
    b.extend((0xD0, (sector - len(b) - 2) & 255))
    emit(f"a5 10 8d {word(SUM + 3)}")
    wait_status()
    stage(0x83)
    delay()
    stage(4)
    emit("a9 80 8d 0d 18 9c 0d 18 9c 08 18 9c 09 18 a9 03 8d 0d 18 9c 0d 18")
    command()
    emit("a9 02 8d 0b 18")
    wait_status()
    stage(0x84)
    delay()
    adpcm_sum(4)
    stage(0x85)
    emit("80 fe")
    return bytes(b)


def make_disc(path):
    cdboot.make_disc(path)
    track = bytearray((path / "game.bin").read_bytes())
    code = program()
    assert len(code) <= 9 * 2048
    track[4096:4096 + 9 * 2048] = code.ljust(9 * 2048, b"\0")
    for i in range(FIRST, FIRST + SECTORS):
        track[i * 2048:(i + 1) * 2048] = pattern(i)
    # READ(6) of the raw commands counts from the start of the disc: 300 of audio, 225 of pregap
    base = 300 + 225
    raw = bytes.fromhex(f"a9 {FIRST:02x} 8d 01 18")
    new = bytes.fromhex(f"a9 {(base + FIRST) & 255:02x} 8d 01 18")
    at = 0
    head = bytes.fromhex("a9 08 8d 01 18 a9 80 8d 02 18 9c 02 18")
    while (at := track.find(head, at)) >= 0:
        third = at + 2 * len(head)
        assert track[third:third + 5] == bytes.fromhex("a9 00 8d 01 18")
        track[third + 1] = (base + FIRST) >> 8
        fourth = third + len(head)
        assert track[fourth:fourth + 5] == raw
        track[fourth:fourth + 5] = new
        at += 1
    (path / "game.bin").write_bytes(track)


def run(boot, slow, arcade):
    path = boot / f"{'1x' if slow else '2x'}_{'arcade' if arcade else 'super'}"
    path.mkdir()
    make_disc(path)
    # The speed comes after the three kinds of games. "With Arcade Card" is right above it.
    keys = ["DOWN"] * (3 if slow else 2 if arcade else 0) + (["RIGHT"] if slow else [])
    if slow:
        keys += ["UP"] * (1 if arcade else 3)
    (path / "pad").write_text(cdboot.menu_pad(*keys))
    words = [x for a in (0x1028, STAGE) for x in ("--ram-word", hex(a))]
    subprocess.run([EMU, "--save-dir", ".", "../boot.cue", "--auto-run", "--commands", "pad", "--swap-disc", "1400", "game.cue",
                    "--frames", "4000", "--ram-csv", "log.csv", *words, "--dump", "ram", "ram",
                    "--screenshot", "end.png"], cwd=path, check=True, stdout=subprocess.DEVNULL)
    ram = (path / "ram").read_bytes()
    rows = [[int(x, 0) for x in r[-2:]] for r in list(csv.reader(open(path / "log.csv")))[1:]]
    start, end = {}, {}
    for frames, stage in rows[1500:]:
        stage &= 255
        (end if stage & 128 else start).setdefault(stage & 127, frames)
    # -1: it hangs. There is one sample per field, so a way that is over within one was never seen to start.
    taken = [end[w] - start.get(w, end[w]) if w in end else -1 for w in range(1, 5)]
    want = sum(pattern(FIRST + SECTORS - 1)) & 255
    data = [ram[SUM + w] == want for w in range(1, 5)]
    return path.name, slow, taken, data


def main():
    # Three sectors of time to get there, then one each: that many frames of the guest
    expected = (3 + SECTORS - 1) * 95454 / 119665
    keep = Path(sys.argv[1]) if len(sys.argv) > 1 else None
    with tempfile.TemporaryDirectory() as tmp:
        boot = keep or Path(tmp)
        shutil.copytree(ROOT / "src", boot / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        shutil.copy(ROOT / "Makefile", boot)
        (boot / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
        subprocess.run(["make", "-sj8", "HUCARD="], cwd=boot, check=True, stderr=subprocess.DEVNULL)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=boot, check=True, stdout=subprocess.DEVNULL)
        with ThreadPoolExecutor(4) as pool:
            results = list(pool.map(lambda c: run(boot, *c), [(s, a) for s in (0, 1) for a in (0, 1)]))
    bad = 0
    print(f"{SECTORS} sectors at the speed of a PC Engine: {expected:.0f} frames")
    for name, slow, taken, data in results:
        for way, n, ok in zip(WAYS, taken, data):
            good = ok and (abs(n - expected) <= 4 if slow else 0 <= n <= expected)
            bad += not good
            print(f"{name:10} {way:9} {n:3} frames, data {'good' if ok else 'BAD'}{'' if good else '  FAILED'}")
    raise SystemExit(bool(bad))


if __name__ == "__main__":
    main()
