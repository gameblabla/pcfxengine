"""Run the hardware tests of the boot disc (src/hwtest) in the emulator.

    tests/hwtest.py            compare with src/hwtest/ref.h
    tests/hwtest.py --write    make that file, after a change of the tests or the emulator, then build again

The results that the console shows are compared with that file, so it has to be up to date before a disc is burned.
Needs a build of the disc with them ("make cd HWTESTS=1"). Options for the emulator can be set in the environment."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

import cdboot
from headless import EMU, NM, ROOT

REF = ROOT / "src/hwtest/ref.h"
DATA, MUSIC = 8000, 6000


def game(path):
    """A warning, data, music"""
    (path / "a.bin").write_bytes(bytes(2352 * 300))
    (path / "b.bin").write_bytes(b"".join(struct.pack("<I", i * 0x9E3779B1 & 0xFFFFFFFF) * 512 for i in range(DATA)))
    (path / "c.bin").write_bytes(b"".join(struct.pack("<hh", i % 100 * 40, 0) for i in range(588 * 100)) * (MUSIC // 100))
    (path / "game.cue").write_text("""FILE "a.bin" BINARY
  TRACK 01 AUDIO
    INDEX 01 00:00:00
FILE "b.bin" BINARY
  TRACK 02 MODE1/2048
    PREGAP 00:03:00
    INDEX 01 00:00:00
FILE "c.bin" BINARY
  TRACK 03 AUDIO
    PREGAP 00:02:00
    INDEX 01 00:00:00
""")


def tests():
    out = []
    for name in ("hwtest", "drive"):
        out += re.findall(r'^  \{"(\w+)", "(.*?)", \w+, .*?, (\w+)\}', (ROOT / f"src/hwtest/{name}.c").read_text(), re.M)
    return [(a, b, {"LINES": 31, "BYTES": 30}.get(c) or int(c)) for a, b, c in out]


def run(path, frames=30000, button=1, env=None, extra=()):
    """The results, or None for those that did not come, and the RAM"""
    game(path)
    symbols = {n: int(a, 16) for a, _, n in (line.split() for line in subprocess.check_output(
        [NM, ROOT / "obj/hwtest.elf"], text=True).splitlines() if len(line.split()) == 3)}
    # The tests are the last entry of the menu.
    pad = cdboot.menu_pad("UP").replace("1450 0x01\n1480 NONE\n", "")
    (path / "pad").write_text(pad + f"1700 {button:#x}\n1710 NONE\n")
    subprocess.run([EMU, "--save-dir", ".", ROOT / "fxeng_cd.cue", "--auto-run", "--commands", "pad", "--swap-disc", "1600",
                    "game.cue", "--frames", str(frames), "--dump", "ram", "ram", "--screenshot", "last.png", *extra],
                   cwd=path, check=True, stdout=subprocess.DEVNULL, env=env)
    if os.environ.get("KEEP"):
        shutil.copy(path / "last.png", os.environ["KEEP"])
    ram = (path / "ram").read_bytes()
    n = len(tests())
    done = struct.unpack_from("<I", ram, symbols["_g_done"])[0]
    return struct.unpack_from(f"<{n}I", ram, symbols["_g_results"]), done == n, ram, symbols


def main():
    # The parts do not depend on each other, so run them at the same time: button, frames, first test
    parts = ((2, 5000, "A01"), (4, 9000, "D01"), (16, 13000, "D30"), (32, 13000, "D37"))
    names = [i for i, _, _ in tests()]
    # The program has room for as many results as that file has.
    old = dict(re.findall(r"^\s+0x\w+,\s+/\* ((\w+) .*) \*/", REF.read_text(), re.M))
    if [i for i in old.values()] != names:
        if "--write" in sys.argv:
            REF.write_text("static const u32 ref[] = {\n" + "".join(f"  0x00000000,	/* {i} {name} */\n" for i, name, _ in tests()) + "};\n")
        raise SystemExit("ref.h is not for these tests. " + ("It has room for them now: build" if "--write" in sys.argv else "Run with --write, build") + " and run --write again")
    got = [0] * len(names)
    with tempfile.TemporaryDirectory() as tmp, ThreadPoolExecutor(len(parts)) as pool:
        for button, _, _ in parts:
            (Path(tmp) / str(button)).mkdir()
        results = list(pool.map(lambda p: run(Path(tmp) / str(p[0]), p[1], p[0]), parts))
    ends = [names.index(p[2]) for p in parts[1:]] + [len(names)]
    for (_, frames, first), end, (values, done, ram, symbols) in zip(parts, ends, results):
        if not done:
            raise SystemExit(f"stopped at test {struct.unpack_from('<I', ram, symbols['_g_test'])[0]:x} after {frames} frames")
        got[names.index(first):end] = values[names.index(first):end]
    if "--write" in sys.argv:
        REF.write_text("/* Results of pcfxemu, written by tests/hwtest.py --write */\nstatic const u32 ref[] = {\n" + "".join(
            f"  0x{v:08X},	/* {i} {name} */\n" for v, (i, name, _) in zip(got, tests())) + "};\n")
    want = [int(v, 16) for v in re.findall(r"^\s+0x(\w+),", REF.read_text(), re.M)]
    bad = 0
    for (i, name, slack), v, w in zip(tests(), got, want):
        good = v == w or (slack and abs(v - w) <= (w >> slack) + 2)
        if slack == 31:
            good = abs((v >> 16) - (w >> 16)) <= 1 and abs((v & 0xFFFF) - (w & 0xFFFF)) <= 1
        if slack == 30:
            good = all(((v >> i) - (w >> i) + 1) % 256 <= 2 for i in range(0, 32, 8))
        bad += not good
        print(f"{i} {name:12} {v:08X} {'' if good else f'{w:08X} DIFFERENT'}")
    raise SystemExit(bad != 0)


if __name__ == "__main__":
    main()
