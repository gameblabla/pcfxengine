"""Build a tiny HuC6280 probe in isolation and check PC-FX RAM and audio."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import wave

ROOT = Path(__file__).resolve().parents[1]
EMU = Path(os.environ.get("PCFX_HEADLESS", ROOT.parent / "DoomPCFX/pcfxemu/pcfx-headless")).resolve()
# The tools of the build, see TOOLCHAIN in the Makefile
LLVM = Path(os.environ.get("V810_LLVM", Path.home() / "Documents/DEV/v810-llvm/pcfx-v810-llvm/install")) / "bin"
NM = "v810-nm" if os.environ.get("TOOLCHAIN") == "gcc" else LLVM / "llvm-nm"


def probe(cd):
    code = bytearray()

    def emit(hex_bytes):
        code.extend(bytes.fromhex(hex_bytes))

    emit("78 d4 a2 ff 9a a9 ff 53 01 a9 f8 53 02")
    emit("f8 18 a9 55 69 45 85 00 08 68 85 01 d8")  # decimal carry
    emit("a9 00 8d 00 e0 ad 00 e0 85 02")  # ROM protection
    emit("03 05 13 00 23 08")  # CR, increment by 32
    emit("03 00 13 00 23 00 03 e2")  # masked VWR selector
    emit("e3 01 e3 02 00 04 00")  # TIA from an odd address
    emit("03 01 13 00 23 00 03 02")
    for n, port in enumerate((2, 2, 3, 2, 3)):
        emit(f"ad {port:02x} 00 85 {n+3:02x}")
    if cd:
        for bank in (0x68, 0x7f, 0x80, 0x87):
            emit(f"a9 {bank:02x} 53 04 8d ff 5f")
        for i, bank in enumerate((0x68, 0x7f, 0x80, 0x87)):
            emit(f"a9 {bank:02x} 53 04 ad ff 5f 85 {i+8:02x}")
    # Program channel zero with a square wave.
    emit("9c 00 08 a9 ff 8d 01 08 8d 05 08 a9 80 8d 02 08 9c 03 08")
    emit("a9 40 8d 04 08 9c 04 08")
    for sample in (0, 31):
        emit(f"a9 {sample:02x} a2 10 8d 06 08 ca d0 fa")
    emit("a9 9f 8d 04 08")
    emit("a9 03 8d 02 14 9c 00 0c a9 01 8d 01 0c 58 80 fe")
    rom = bytearray(8192)
    rom[:len(code)] = code
    rom[0x200:0x209] = bytes.fromhex("9c 01 0c 9c 03 14 e6 0c 40")
    rom[0x301:0x305] = bytes.fromhex("12 34 56 78")
    rom[-6:] = bytes.fromhex("00 e2 00 e0 00 e0")
    return rom


def check(mode):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        shutil.copy(ROOT / "Makefile", path)
        (path / "src/rom/shanghai.pce").write_bytes(probe(mode) * 32)
        if mode == 2:
            main = path / "src/main.c"
            main.write_text('#include "top.h"\n#include "cdmem.h"\n' + main.read_text().replace(
                "emu_run();", """
  /* Main RAM below the space of the HuCard, both pages of KRAM, 7up-B, see cdmem.h */
  static const u32 offsets[] = {0, 0xcffff, 0x110000, 0x110001, 0x18ffff, 0x190000, 0x1fffff};
  for(int i = 0; i < 7; ++i) arcade_ram_write(offsets[i], 0x51+i);
  for(int i = 0; i < 7; ++i) g_hwmap[0xf8][16+i] = arcade_ram_read(offsets[i]);
  emu_run();"""))
        subprocess.run(["make", "-s", "-j4", "HUCARD=src/rom/shanghai.pce", "BOOT_HUCARD=1", f"CD_MEMORY={mode}"],
                       cwd=tmp, check=True)
        (path / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "probe"], cwd=tmp, check=True)
        subprocess.run([EMU, "--auto-run", "probe.cue", "--frames", "1200",
                        "--wav", "out.wav", "--dump", "ram", "ram"], cwd=tmp, check=True)
        ram = (path / "ram").read_bytes()
        expected = bytes.fromhex("00 1f 78 12 12 34 56 78") + (
            bytes.fromhex("68 7f 80 87") if mode else bytes(4)) + b"\x01"
        if mode == 2:
            expected += bytes(3) + b"QRSTUVW"
        assert expected in ram, (mode, expected.hex(), [ram[i:i+24].hex() for i in
            range(len(ram)) if ram.startswith(b"\x78\x12\x12", i)][:3])
        with wave.open(str(path / "out.wav")) as audio:
            audio.setpos(audio.getnframes() - 8192)
            assert len(set(audio.readframes(4096))) > 16
        print(f"Memory mode {mode} passed")


if __name__ == "__main__":
    for mode in range(3):
        check(mode)
