"""Saves and the way back to the menu, on discs that write to the backup RAM themselves:
- a save gets to the place chosen at the start and is there again after the power was off
- it stays off other places, and a full memory or a missing card does no harm
- a MODE switch leads to the menu from both programs of the disc, with audio, sound and a read under way, and
  games start from there, with the backup RAM as they left it"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

import cdboot
from headless import EMU, NM, ROOT
from onedisc import NOISE, WAIT

FILE = b"PCEBRAM SAV"
# Take a byte of the backup RAM to $3008, then store another one there, and lock it. $3009: it got there.
def game(value, more=""):
    return bytes.fromhex("78 73 00 80 00 30 08 00 a9 f7 53 08 a9 80 8d 07 18 ad 80 60 8d 08 30"
                         f"a9 {value:02x} 8d 80 60 ad 03 18 a9 a5 8d 09 30" + more + "80 fe")


CARD = "ad ff 1a 8d 0a 30"	# Look for the Arcade Card
# READ(6) for 200 sectors, of which nobody takes any
READ = "9c 00 18" + "".join(f"a9 {b:02x} 8d 01 18 a9 80 8d 02 18 9c 02 18" for b in (8, 0, 2, 0x20, 200, 0))


def disc(path, name, code):
    folder = path / name
    folder.mkdir()
    cdboot.make_disc(folder)
    track = bytearray((folder / "game.bin").read_bytes())
    track[4096:6144] = code + bytes(2048 - len(code))
    (folder / "game.bin").write_bytes(track)


def play(path, boot, disc, pad, frames=2100, *options):
    (path / "pad").write_text(pad)
    # The emulator loads the memory of the first disc and saves it under the name of the last.
    memory = path / "sram/game.cue.srm"
    if memory.exists():
        memory.replace(path / "sram/boot.cue.srm")
    subprocess.run([EMU, "--save-dir", ".", *options, str(boot / "boot.cue"), "--auto-run", "--commands", "pad",
                    *(["--swap-disc", "1400", f"{disc}/game.cue"] if frames > 1400 else []), "--frames", str(frames), "--dump", "ram", "ram", "--screenshot", "end.png"],
                   cwd=path, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return (path / "ram").read_bytes()


def answer(downs, pad=None):
    """Go down in the first question. It starts at the place that has saves, else at the internal memory."""
    lines = ["900 NONE"]
    for i in range(downs):
        lines += [f"{1090 + i * 14} DOWN", f"{1096 + i * 14} NONE"]
    return "\n".join(lines) + "\n" + (pad or cdboot.menu_pad()).split("\n", 1)[1]


def seen(ram):
    return ram[0x3008], ram[0x3009]


def saved(path):
    """How many files of ours are in the internal memory and on the card, 32 KiB each here"""
    data = (path / "sram/game.cue.srm").read_bytes()
    return data[:0x8000].count(FILE), data[0x8000:].count(FILE)


def place(path, boot, downs, *want):
    kept = downs < 2
    yield f"place {downs}: first start", seen(play(path, boot, "a", answer(downs))) == (0, 0xA5) or seen((path / "ram").read_bytes())
    n = saved(path)
    yield f"place {downs}: files", n == want or n
    got = seen(play(path, boot, "b", answer(0 if kept else 2)))
    yield f"place {downs}: after power off", got == (0x5A if kept else 0, 0xA5) or got


def no_card(path, boot):
    got = seen(play(path, boot, "a", answer(1), 2100, "--no-fxbmp"))
    yield "no card: the game runs", got == (0, 0xA5) or got
    yield "no card: files", saved(path) == (0, 0) or saved(path)


def full(path, boot):
    """Fill the internal memory with files of the size of a cluster, then try to save there"""
    play(path, boot, "a", answer(2))
    memory = path / "sram/game.cue.srm"
    data = bytearray(memory.read_bytes())
    bytes_per, per_cluster, reserved, fats, root, sectors, _, per_fat = struct.unpack_from("<HBHBHHBH", data, 11)
    start = (reserved + fats * per_fat) * bytes_per + root * 32
    clusters = 2 + (sectors * bytes_per - start) // (per_cluster * bytes_per)
    for fat in range(fats):
        at = (reserved + fat * per_fat) * bytes_per
        for c in range(2 + 3, clusters):	# all but three, as the end of a file
            i = at + c * 3 // 2
            v = struct.unpack_from("<H", data, i)[0]
            struct.pack_into("<H", data, i, v & 15 | 0xFFF0 if c & 1 else v & 0xF000 | 0xFFF)
    memory.write_bytes(data)
    got = seen(play(path, boot, "a", answer(0)))
    # The question starts at the card then.
    yield "full: the card instead", (got, saved(path)) == ((0, 0xA5), (0, 1)) or (got, saved(path))
    memory.write_bytes(data)
    got = seen(play(path, boot, "a", answer(2)))
    now = memory.read_bytes()
    yield "full: chosen anyway", (got, saved(path), now[:0x8000] == data[:0x8000]) == ((0, 0xA5), (0, 0), True) or (got, saved(path))
    # A picture of the warning, for whoever runs this with a directory
    play(path, boot, "a", answer(0).replace("1130 0x01", "1130 UP"), 1160)


def back(path, boot, name, switch, up=0):
    """Play, move a MODE switch, start another disc's game from the menu. The disc stays in the drive here, so the
    game sees what it wrote itself."""
    keys = f"1900 {switch}\n2200 {switch | 1}\n2210 {switch}\n2320 {switch | 1}\n2330 {switch}\n"
    ram = play(path, boot, name, cdboot.menu_pad() + keys, 2100)
    shutil.copy(path / "end.png", path / "menu.png")
    yield f"back from {name}: stopped", seen(ram) != (0x5A, 0xA5) or seen(ram)
    ram = play(path, boot, name, cdboot.menu_pad() + keys, 2900)
    want = {"a": 0x5A}.get(name, 0x33)
    yield f"back from {name}: runs again", seen(ram) == (want, 0xA5) or seen(ram)


def main():
    keep = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None	# to look at the pictures
    with tempfile.TemporaryDirectory() as tmp:
        boot = keep or Path(tmp)
        shutil.copytree(ROOT / "src", boot / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        shutil.copy(ROOT / "Makefile", boot)
        (boot / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
        subprocess.run(["make", "-sj8", "HUCARD="], cwd=boot, check=True, stderr=subprocess.DEVNULL)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=boot, check=True, stdout=subprocess.DEVNULL)

        def case(item):
            name, test, *args = item
            path = boot / name
            path.mkdir()
            disc(path, "a", game(0x5A))
            disc(path, "b", game(0x77))
            disc(path, "noisy", game(0x33, NOISE + READ))
            disc(path, "card", game(0x33, CARD + NOISE + READ))
            return list(test(path, boot, *args))

        cases = [("internal", place, 0, 1, 0), ("card", place, 1, 0, 1), ("nowhere", place, 2, 0, 0), ("no_card", no_card), ("full", full), ("back_a", back, "a", 0x1000), ("back_noisy", back, "noisy", 0x4000),
                 ("back_card", back, "card", 0x1000)]
        with ThreadPoolExecutor(8) as pool:
            results = [r for rs in pool.map(case, cases) for r in rs]
    for name, good in results:
        print(f"{name}: {'passed' if good is True else f'FAILED {good}'}")
    raise SystemExit(not all(good is True for _, good in results))


if __name__ == "__main__":
    main()
