"""Count completed HuC6280 loops in a fixed number of PC-FX frames."""
import shutil
import subprocess
import tempfile
from pathlib import Path

from headless import EMU, ROOT


def measure(name, body, setup=""):
    rom = bytearray(8192)
    # SEI, CSH, map I/O and RAM, write a marker and clear the loop counter.
    code = bytes.fromhex("78 d4 a9 ff 53 01 a9 f8 53 02 a9 37 85 00 a9 c4 85 01 "
                         "a9 91 85 02 a9 eb 85 03 64 04 64 05 64 06 " + setup)
    loop = bytes.fromhex(body + " e6 04 d0 06 e6 05 d0 02 e6 06")
    rom[:len(code)+len(loop)+2] = code + loop + bytes([0x80, 254-len(loop)])
    rom[-2:] = bytes.fromhex("00 e0")
    ram = run(rom)
    pos = ram.index(bytes.fromhex("37 c4 91 eb")) + 4
    count = int.from_bytes(ram[pos:pos+3], "little")
    assert count
    print(f"{name}: {count:,} loops")


def run(rom, checks=None, frames=240):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        shutil.copy(ROOT / "Makefile", path)
        (path / "src/rom/shanghai.pce").write_bytes(rom * 32)
        if checks:
            main = path / "src/main.c"
            main.write_text(main.read_text().replace("emu_run();", checks))
        subprocess.run(["make", "-s", "-j4", "CD_MEMORY=0"], cwd=tmp, check=True)
        subprocess.run([EMU, "--pcfxboot", "fxeng.bin", "--frames", str(frames),
                        "--dump", "ram", "ram"], cwd=tmp, check=True)
        return (path / "ram").read_bytes()


if __name__ == "__main__":
    measure("register/branch", "a2 20 ca d0 fd")
    measure("indexed RAM", "a2 20 bd 20 20 49 55 9d 40 20 ca d0 f5")
    measure("timer/ALU", "a2 20 a5 10 18 69 03 85 10 ca d0 f6",
            "9c 00 0c a9 01 8d 01 0c")
    # CLI, then mix stack, indirect reads, arithmetic and a carry branch.
    measure("IRQ enabled", "48 b2 20 18 69 11 90 02 49 55 85 40 68",
            "a2 ff 9a a9 40 85 20 a9 20 85 21 58")
