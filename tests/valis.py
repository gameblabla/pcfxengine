"""Measure the Valis (Japan) opening using the game's own RAM counter."""
import argparse
import csv
from pathlib import Path
import shutil
import subprocess
import tempfile

from headless import EMU, NM, ROOT


def measure(log):
    # The opening waits at CMP $22D2 / BEQ. The VBlank handler increments
    # this byte. Start at the first low value seen in that loop, then follow
    # every change: a sampled PC can also fall in the handler or the update
    # code, so the very first ticks may go unseen.
    ticks = []
    with log.open() as stream:
        rows = csv.reader(stream)
        next(rows)
        for frame, pc, word in rows:
            counter = (int(word) >> 16) & 255
            if not ticks and (not 1 <= counter <= 8 or int(pc) & 0xffff not in (0x4089, 0x408c)):
                continue
            if ticks and counter == ticks[-1][1]:
                continue
            if ticks and counter == (ticks[-1][1] + 2) % 256:
                # Two ticks in one PC-FX frame, catching up after a stall.
                ticks.append((int(frame), (counter - 1) % 256))
            if ticks and counter != (ticks[-1][1] + 1) % 256:
                raise ValueError(f"Unexpected Valis counter {counter} at frame {frame}")
            ticks.append((int(frame), counter))
            if len(ticks) >= 381:
                start, end = ticks[0][0], ticks[380][0]
                print(f"380 Valis ticks in {end-start} PC-FX frames ({start} to {end})")
                return
    raise ValueError(f"Incomplete opening, saw {len(ticks)} counter values")


def run(cue, core, frames, bios):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        for file in ("Makefile", "syscard3.pce"):
            shutil.copy(ROOT / file, path)
        (path / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
        subprocess.run(["make", "-sj4", "HUCARD=", f"CPU_CORE={core}", f"BIOS={bios}"], cwd=tmp, check=True)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=tmp, check=True)
        symbols = subprocess.check_output([NM, "fxeng.elf"], cwd=tmp, text=True)
        offsets = {name: int(addr, 16) for addr, _, name in map(str.split, symbols.splitlines())
                   if name in ("_g_cpu", "_g_cpuram")}
        (path / "pad").write_text("1300 0x01\n1330 NONE\n1450 0x01\n1480 NONE\n" + "3000 START\n3030 NONE\n" * (bios == "card"))
        subprocess.run([EMU, "boot.cue", "--auto-run", "--commands", "pad",
                        "--swap-disc", "1400", cue.resolve(strict=True), "--frames", str(frames),
                        "--ram-csv", "log", "--ram-word", hex(offsets["_g_cpu"] + 4),
                        "--ram-word", hex(offsets["_g_cpuram"] + 0x2d0)], cwd=tmp, check=True)
        measure(path / "log")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cue", type=Path)
    parser.add_argument("--core", default="jit")
    parser.add_argument("--frames", type=int, default=4900, help="PC-FX frames to run")
    parser.add_argument("--bios", default="card", help="hle = native code, which has no title to start from")
    args = parser.parse_args()
    run(args.cue, args.core, args.frames, args.bios)
