"""Build and run HuCards for the speed and lockstep tests.

ROMs are looked up in tests/roms (not in Git). Unknown files work too.
"""
from pathlib import Path
import shutil
import subprocess

from headless import EMU, ROOT

ROMS = ROOT / "tests/roms"
# Region expected by each card. The rest run on a Japanese console.
REGION = {"kc": "us"}


def cards(names):
    paths = [Path(n) if "/" in n else ROMS / f"{n}.pce" for n in names]
    return paths or sorted(ROMS.glob("*.pce"))


def build(path, rom, *options, defs=""):
    """Build a bootable CD image of rom in the empty directory path."""
    shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
    shutil.copy(ROOT / "Makefile", path)
    (path / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
    region = REGION.get(rom.stem, "jp")
    with (path / "make.log").open("w") as log:
        subprocess.run(["make", "-sj4", "CD_MEMORY=0", f"HUCARD={rom.resolve()}", f"REGION={region}",
                        f"TEST_DEFS={defs}", *options], cwd=path, check=True, stdout=log, stderr=log)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=path, check=True, stdout=log, stderr=log)


def symbols(path):
    out = subprocess.check_output(["v810-nm", "fxeng.elf"], cwd=path, text=True)
    return {p[2]: int(p[0], 16) for p in map(str.split, out.splitlines()) if len(p) == 3}


def run(path, frames, *options, emu=EMU, env=None):
    with (path / "run.log").open("w") as log:
        subprocess.run([emu, "boot.cue", "--auto-run", "--frames", str(frames), *options],
                       cwd=path, check=True, stdout=log, stderr=log, env=env)
