"""Print guest frames completed per PC-FX frame for each HuCard.

usage: speed.py [--core jit] [--defs ...] [--from N] [--to N] [--frames N] [card ...]

Input is scripted by guest frame (PAD_SCRIPT=1), so every build plays the
same scenes and the window --from/--to covers the same game content. 100%
is full speed. A core that never gets there is rated on what it completed.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
from pathlib import Path
import tempfile

import games

FRAMES = 0x1000 + 40  # g_cpu.frames, see src/low.h


def measure(rom, args):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        games.build(path, rom, "PAD_SCRIPT=1", f"CPU_CORE={args.core}", defs=args.defs)
        games.run(path, args.frames, "--ram-csv", "log", "--ram-word", hex(FRAMES),
                  *(["--screenshot", str(args.shots.resolve() / f"{rom.stem}.png")] if args.shots else []))
        with (path / "log").open() as f:
            rows = [int(r[1]) for r in list(csv.reader(f))[1:]]
    # The word is garbage until the emulator has started: take the last run
    # of a counter that only ever moves forward from zero.
    start = max(i for i, v in enumerate(rows) if v == 0) + 1
    rows = rows[start:]
    first = next((i for i, v in enumerate(rows) if v >= args.first), None)
    if first is None:
        return rom.stem, 0, 0, 0
    if len(rows) > 120 and rows[-1] == rows[-120]:
        raise RuntimeError(f"{rom.stem}: the guest froze after {rows[-1]} frames")
    last = next((i for i, v in enumerate(rows) if v >= args.last), len(rows) - 1)
    return rom.stem, rows[last] - rows[first], last - first, start


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("cards", nargs="*")
    p.add_argument("--core", default="jit")
    p.add_argument("--defs", default="", help="extra defines")
    p.add_argument("--from", dest="first", type=int, default=200)
    p.add_argument("--to", dest="last", type=int, default=1700)
    p.add_argument("--frames", type=int, default=4000)
    p.add_argument("--shots", type=Path, help="directory for final screenshots")
    args = p.parse_args()
    if args.shots:
        args.shots.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(5) as pool:
        for name, guest, host, _ in pool.map(lambda r: measure(r, args), games.cards(args.cards)):
            print(f"{name:12} {100*guest/max(host, 1):6.1f}%  {guest} guest frames in {host}")


if __name__ == "__main__":
    main()
