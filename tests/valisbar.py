"""Fight in stage 1 of Valis and look for fields in which the status bar jumps, is cut or gets overwritten.

usage: valisbar.py "/path/to/Mugen Senshi Valis - The Legend of a Fantasm Soldier (Japan).cue" [disc.cue] [fights] [fields]

The guest is late in fights, and only then can the display get to the split before it. A broken bar is there for one to
three fields between two pictures of the right one. Also prints how many fields the guest lost.
"""
from concurrent.futures import ThreadPoolExecutor
import csv
import os
from pathlib import Path
import random
import subprocess
import sys
import tempfile

import numpy as np

from cdboot import menu_pad
from headless import EMU, ROOT

START = 3600	# stage 1 has started, and the last START paused it or not
BAR = 204	# below the scenery at every height of the picture


def pads(fields, seed, paused):
    rnd = random.Random(seed)
    out = ["4 START", "14 NONE"] if paused else []
    for f in range(40, fields, 20):
        move, act = rnd.choice(["RIGHT", "RIGHT", "RIGHT", "LEFT", ""]), rnd.choice(["A", "B", "A+B"])
        out += [f"{f} {move or 'NONE'}", f"{f+6} {'+'.join(filter(None, (move, act)))}", f"{f+14} {move or 'NONE'}"]
    return "\n".join(out) + "\n"


def emu(path, *args):
    subprocess.run([EMU, *map(str, args)], cwd=path, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def fight(path, game, fields, seed, paused):
    path = path / str(seed)
    path.mkdir()
    (path / "pad").write_text(pads(fields, seed, paused))
    os.mkfifo(path / "video")
    p = subprocess.Popen([EMU, game, "--save-dir", ".", "--state-in", "../state", "--commands", "pad", "--frames", str(fields),
                          "--y4m", "video", "--ram-csv", "frames", "--ram-word", "0x1028"],
                         cwd=path, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    bars = []
    with (path / "video").open("rb") as f:
        head = f.readline().split()
        w, h = int(head[1][1:]), int(head[2][1:])
        while f.readline():
            y = np.frombuffer(f.read(3 * w * h)[:w * h], np.uint8).reshape(h, w)
            bars.append(y[BAR:240, :256].astype(np.int16))
    assert p.wait() == 0 and len(bars) >= fields - 1
    bars = np.array(bars)
    n, bad = len(bars), set()
    for k in (1, 2, 3):
        differs = np.abs(bars[1:n-k] - bars[:n-k-1]).mean(2) > 6
        same = np.abs(bars[1+k:] - bars[:n-k-1]).mean(2) < 1.5
        bad |= {int(i) + 1 for i in np.nonzero((differs & same).any(1))[0]}
    count = [int(r[-1], 0) for r in list(csv.reader((path / "frames").open()))[1:]]
    return sorted(bad), sum(a == b for a, b in zip(count, count[1:]))


def main():
    game = Path(sys.argv[1]).resolve()
    disc = Path(sys.argv[2] if len(sys.argv) > 2 else ROOT / "fxeng_cd.cue").resolve()
    fights = int(sys.argv[3]) if len(sys.argv) > 3 else 12
    fields = int(sys.argv[4]) if len(sys.argv) > 4 else 1500
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        pad = menu_pad().split("\n")[:-1]
        for f in range(1700, START, 200):
            pad += [f"{f} SELECT", f"{f+10} NONE", f"{f+100} START", f"{f+110} NONE"]
        (path / "pad").write_text("\n".join(pad) + "\n")
        emu(path, disc, "--save-dir", ".", "--auto-run", "--commands", "pad", "--swap-disc", 1400, game,
            "--frames", START, "--state-out", "state")
        for n in (30, 45):
            emu(path, game, "--save-dir", ".", "--state-in", "state", "--frames", n, "--screenshot", f"{n}.png")
        paused = (path / "30.png").read_bytes() == (path / "45.png").read_bytes()
        with ThreadPoolExecutor(min(6, os.cpu_count())) as pool:
            res = list(pool.map(lambda s: fight(path, game, fields, s, paused), range(1, fights + 1)))
    for seed, (bad, lost) in enumerate(res, 1):
        if bad:
            print(f"fight {seed}: broken status bar in fields {bad}")
    broken = sum(len(b) for b, _ in res)
    print(f"{broken} broken bars and {sum(l for _, l in res)} lost fields in {fights} fights of {fields} fields")
    assert not broken


if __name__ == "__main__":
    main()
