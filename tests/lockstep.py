"""Check that two CPU cores compute the same thing on every HuCard.

usage: lockstep.py [--cores asm,jit] [--guest N] [--defs ...] [card ...]

Builds both cores in deterministic mode (DET=1, see src/det.c), where VBlank,
raster interrupts and input follow guest time, and compares the hash of all
registers, work RAM and VDC state logged at the end of each guest frame. On a
mismatch, reruns that frame and prints the first event that differs. The
final screenshots must match too, which covers VRAM and colors.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import struct
import sys
import tempfile

import games


def log_of(path, rom, n, args, options, trace=0):
    core = args.cores.split(",")[n]
    path.mkdir()
    defs = f"-DDET_FRAMES={args.guest} -DDET_TRACE={trace} -DDET_LOOSE={int(args.loose)} "
    defs += args.defs if n else ""
    games.build(path, rom, "DET=1", f"CPU_CORE={core}", *options, defs=defs.strip())
    games.run(path, args.frames, "--dump", "ram", "ram", "--screenshot", "shot.png")
    ram = (path / "ram").read_bytes()
    sym = games.symbols(path)
    done = struct.unpack_from("<I", ram, 0x1000 + 40)[0]
    log = struct.unpack_from(f"<{args.guest}I", ram, sym["_det_log"])
    events = []
    if trace:
        events = [struct.unpack_from("<4I", ram, sym["_det_trace"] + 16*i) for i in range(2048)]
    return done, log, events, (path / "shot.png").read_bytes()


def show(e):
    return (f"pc={e[0]&0xffff:04x} p={e[0]>>16&255:02x} pend={e[0]>>24} a={e[1]&255:02x} x={e[1]>>8&255:02x} "
            f"y={e[1]>>16&255:02x} s={e[1]>>24:02x} cycle={e[2]} ram={e[3]:08x}")


def check(rom, args, *options):
    cores = args.cores.split(",")
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        with ThreadPoolExecutor(2) as pool:
            a, b = pool.map(lambda n: log_of(tmp / f"a{n}", rom, n, args, options), (0, 1))
        n = min(a[0], b[0])
        bad = next((i for i in range(n) if a[1][i] != b[1][i]), None)
        if bad is None:
            full = a[0] == b[0] == args.guest
            if full and a[3] != b[3]:
                return False, f"{rom.stem}: screenshots differ after {n} frames"
            return n > 0, f"{rom.stem}: {n} guest frames identical" + ("" if full else f" (reached {a[0]} and {b[0]})")
        text = [f"{rom.stem}: frame {bad} of {n} differs"]
        with ThreadPoolExecutor(2) as pool:
            a, b = pool.map(lambda n: log_of(tmp / f"b{n}", rom, n, args, options, bad), (0, 1))
        for i, (x, y) in enumerate(zip(a[2], b[2])):
            if x != y:
                text += [f"  event {i}"] + [f"    {k:8} {show(e)}" for k, e in
                         (("before", a[2][i-1]), (cores[0], x), (cores[1], y))]
                break
        return False, "\n".join(text)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("cards", nargs="*")
    p.add_argument("--cores", default="asm,jit")
    p.add_argument("--guest", type=int, default=600, help="guest frames to compare")
    p.add_argument("--frames", type=int, default=4000, help="PC-FX frames to run")
    p.add_argument("--defs", default="", help="extra defines for the second core")
    p.add_argument("--loose", action="store_true", help="let the translator drop flags that nobody reads, and do not compare them")
    args = p.parse_args()
    ok = True
    with ThreadPoolExecutor(5) as pool:
        for good, text in pool.map(lambda r: check(r, args), games.cards(args.cards)):
            print(text, flush=True)
            ok &= good
    sys.exit(not ok)


if __name__ == "__main__":
    main()
