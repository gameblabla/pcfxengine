"""Profile the emulator running Valis (Japan) with the V810 profiling build.

Usage: valisprof.py CUE [--frames N] [--skip N] [--out DIR]

Builds the CD launcher in DIR, runs N PC-FX frames with the profiler and
prints the hottest V810 routines (symbol + offset buckets). A screenshot
of the final frame is written to DIR/shot.png.
"""
import argparse
import bisect
import collections
import csv
import os
from pathlib import Path
import shutil
import subprocess

from headless import EMU, ROOT

PROF = Path(os.environ.get("PCFX_HEADLESS_PROF", str(EMU) + "-prof"))


def build(out):
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    shutil.copytree(ROOT / "src", out / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
    for file in ("Makefile", "syscard3.pce"):
        shutil.copy(ROOT / file, out)
    (out / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
    subprocess.run(["make", "-sj8", "HUCARD="], cwd=out, check=True)
    subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=out, check=True)


def symbols(out):
    syms = []
    for line in subprocess.check_output(["v810-nm", "-n", "fxeng.elf"], cwd=out, text=True).splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in "tTdDbB":
            syms.append((int(parts[0], 16), parts[2]))
    return syms


def report(out, top):
    syms = symbols(out)
    addrs = [a for a, _ in syms]
    per_sym = collections.Counter()
    per_bucket = []
    total = 0
    with open(out / "prof.csv") as f:
        for row in csv.DictReader(f):
            addr, cyc = int(row["addr"], 16), int(row["cycles"])
            total += cyc
            i = bisect.bisect_right(addrs, addr) - 1
            name = syms[i][1] if i >= 0 else "?"
            per_sym[name] += cyc
            per_bucket.append((cyc, addr, name, addr - (syms[i][0] if i >= 0 else 0)))
    print(f"total cycles {total:,}")
    for name, cyc in per_sym.most_common(top):
        print(f"{100*cyc/total:6.2f}% {name}")
    print("--- hottest 32-byte buckets")
    for cyc, addr, name, off in sorted(per_bucket, reverse=True)[:top]:
        print(f"{100*cyc/total:6.2f}% {addr:06x} {name}+{off:#x}")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("cue", type=Path)
    p.add_argument("--frames", type=int, default=7000)
    p.add_argument("--out", type=Path, default=ROOT / "build-prof")
    p.add_argument("--pad", default="1300 0x01\n1330 NONE\n1450 0x01\n1480 NONE\n3000 START\n3150 NONE\n")
    p.add_argument("--top", type=int, default=40)
    p.add_argument("--no-build", action="store_true")
    a = p.parse_args()
    out = a.out.resolve()
    if not a.no_build:
        build(out)
    (out / "pad").write_text(a.pad.replace("\\n", "\n"))
    env = dict(os.environ, V810_PROF_OUT=str(out / "prof.csv"))
    subprocess.run([PROF, "boot.cue", "--auto-run", "--commands", "pad",
                    "--swap-disc", "1400", a.cue.resolve(strict=True), "--frames", str(a.frames),
                    "--screenshot", "shot.png"], cwd=out, check=True, env=env,
                   stderr=subprocess.DEVNULL)
    report(out, a.top)


if __name__ == "__main__":
    main()
