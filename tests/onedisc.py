"""The disc with two programs (src/disc.S): a game that looks for the Arcade Card gets the one that has it,
also if it does so late, with sound and interrupts running. Others stay with the first, and the menu can overrule that."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import shutil
import subprocess
import tempfile

import cdboot
from headless import EMU, NM, ROOT

ID = "ad ff 1a 8d 08 30"	# the ID of the card -> $3008
DONE = "a9 a5 8d 09 30 80 fe"
# A PSG channel at full volume, ADPCM playback in a loop, the timer and its interrupt
NOISE = """
    9c 00 08 a9 ff 8d 01 08 a9 40 8d 02 08 9c 03 08 a9 9f 8d 04 08
    a9 80 8d 0d 18 9c 0d 18 9c 08 18 a9 80 8d 09 18 a9 10 8d 0d 18 9c 0d 18 a9 0e 8d 0e 18 a9 60 8d 0d 18
    a9 03 8d 00 0c a9 01 8d 01 0c 9c 02 14 58
"""
WAIT = "a0 40 a2 00 ca d0 fd 88 d0 f8"
# name: code, menu entries to go down, ID that the game gets, does the first program run at the end?
CASES = {
    "looks for the card": (ID + DONE, 0, 0x51, False),
    "looks for it late": (NOISE + WAIT * 6 + ID + DONE, 0, 0x51, False),
    "does not look": ("a9 77 8d 08 30" + DONE, 0, 0x77, True),
    "looks, menu says without": (ID + DONE, 1, 0xFF, True),
    "does not look, menu says with": ("a9 77 8d 08 30" + DONE, 2, 0x77, False),
}


def disc(path, code):
    cdboot.make_disc(path)
    track = bytearray((path / "game.bin").read_bytes())
    code = bytes.fromhex("78 73 00 80 00 30 08 00" + code)
    track[4096:6144] = code + bytes(2048 - len(code))
    (path / "game.bin").write_bytes(track)


def run(boot, name, kept):
    code, downs, want, first = CASES[name]
    path = boot / name.replace(" ", "_").replace(",", "")
    path.mkdir()
    disc(path, code)
    pad = [f"{1100 + i * 60 + j} {b}" for i in range(downs) for j, b in ((0, "DOWN"), (20, "NONE"))]
    (path / "pad").write_text("\n".join(["900 NONE", *pad, "1300 0x01", "1330 NONE", "1450 0x01", "1480 NONE"]) + "\n")
    subprocess.run([EMU, "../boot.cue", "--auto-run", "--commands", "pad", "--swap-disc", "1400", "game.cue",
                    "--frames", "2600", "--dump", "ram", "ram"], cwd=path, check=True, stdout=subprocess.DEVNULL)
    ram = (path / "ram").read_bytes()
    got = ram[0x3008], ram[0x3009], ram[0x1D0000:0x1D0000 + len(kept)] == kept
    return name, got == (want, 0xA5, first), got


def main():
    with tempfile.TemporaryDirectory() as tmp:
        boot = Path(tmp)
        shutil.copytree(ROOT / "src", boot / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        shutil.copy(ROOT / "Makefile", boot)
        (boot / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
        subprocess.run(["make", "-sj8", "HUCARD="], cwd=boot, check=True, stderr=subprocess.DEVNULL)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=boot, check=True, stdout=subprocess.DEVNULL)
        symbols = {n: int(a, 16) for a, _, n in (line.split() for line in subprocess.check_output(
            [NM, "obj/disc.elf"], cwd=boot, text=True).splitlines())}
        image = (boot / "fxeng.bin").read_bytes()
        kept = image[symbols["_kept"] - 0x8000:symbols["_kept_end"] - 0x8000]
        with ThreadPoolExecutor(5) as pool:
            results = list(pool.map(lambda name: run(boot, name, kept), CASES))
    for name, good, got in results:
        print(f"{name}: {'passed' if good else f'FAILED {got}'}")
    raise SystemExit(not all(good for _, good, _ in results))


if __name__ == "__main__":
    main()
