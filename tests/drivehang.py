"""A drive that stops for good in the middle of its answer when asked where the audio is, at the end of a track. On a console
Dracula X stayed black after the title that way. The guest must run on and its next audio has to play, whichever phase
the bus hangs in, and whether the guest orders it before we have given up on that answer or after."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

import cdboot
from headless import EMU, ROOT

ACK = "a9 80 8d 02 18 9c 02 18"


def program(fields):
    b = bytearray()
    emit = lambda text: b.extend(bytes.fromhex(text))

    def command(*cdb):
        emit("9c 00 18")
        for byte in cdb:
            emit(f"a9 {byte:02x} 8d 01 18" + ACK)

    def status(result):	# Count up while the drive is busy, then take the status and the message
        emit(f"9c {result:02x} 30 9c {result + 1:02x} 30")
        top = len(b)
        emit(f"ee {result:02x} 30 d0 03 ee {result + 1:02x} 30 ad 00 18 29 f8 c9 d8")
        b.extend((0xD0, (top - len(b) - 2) & 255))
        emit(f"ad 01 18 8d {result + 2:02x} 30" + ACK * 2)

    emit("78 73 00 80 00 30 40 00")
    command(0xD8, 1, 0, 2, 0, 0, 0, 0, 0, 0x40)	# play from 00:02:00
    status(0x00)
    command(0xD9, 2, 0, 3, 0, 0, 0, 0, 0, 0x40)	# to 00:03:00, with an interrupt
    status(0x04)
    emit("a9 01 8d 30 30")
    # Fields by the VBlank flag of the VDC
    emit("03 05 13 08 23 00 ad 00 00")
    emit(f"a0 {fields:02x}")
    top = len(b)
    emit("ad 00 00 29 20 f0 f9 88")
    b.extend((0xD0, (top - len(b) - 2) & 255))
    emit("a9 02 8d 30 30")
    command(0xD8, 0, 0, 4, 0, 0, 0, 0, 0, 0x40)
    status(0x08)
    command(0xD9, 1, 0, 5, 0, 0, 0, 0, 0, 0x40)
    status(0x0C)
    emit("a9 03 8d 30 30 80 fe")
    return b


def disc(path, fields):
    path.mkdir()
    cdboot.make_disc(path)
    track = bytearray((path / "game.bin").read_bytes())
    code = program(fields)
    track[4096:6144] = code + bytes(2048 - len(code))
    (path / "game.bin").write_bytes(track)


def play(tmp, phase, media, fields):
    name = f"{phase or 'no hang'}, {media}, next audio after {fields} fields"
    path = tmp / name.replace(" ", "_").replace(",", "")
    path.mkdir()
    # From a CD-R the menu may come later than menu_pad expects.
    (path / "pad").write_text(cdboot.menu_pad() + "1560 0x01\n1580 NONE\n")
    env = dict(os.environ, PCFXEMU_CD_MEDIA=media, PCFXEMU_CD_TRACE="1", PCFX_CD_SUBQ_HANG=phase)
    out = subprocess.run([EMU, "--save-dir", ".", str(tmp / "boot.cue"), "--auto-run", "--commands", "pad", "--swap-disc", "1400",
                          str(tmp / f"{fields}/game.cue"), "--frames", "3100", "--dump", "ram", "ram"], cwd=path, env=env,
                         check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True).stderr
    ram = (path / "ram").read_bytes()[0x3000:0x3040]
    _, hang, after = out.partition("injected hang")
    if bool(hang) != bool(phase):
        return name, f"the drive hung: {bool(hang)}"
    if ram[0x30] != 3:
        return name, f"the guest got to {ram[0x30]}"
    if ram[0x0A] or ram[0x0E]:
        return name, f"status {ram[0x0A]}, {ram[0x0E]}"
    if phase and not ("drive reset" in after and "cdb: d8" in after and "cdb: d9" in after):
        return name, "no reset or no audio"
    return name, None


def main():
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        shutil.copy(ROOT / "Makefile", path)
        (path / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
        (path / "src/rom/shanghai.pce").write_bytes(bytes(8192))
        subprocess.run(["make", "-sj8"], cwd=tmp, check=True, stderr=subprocess.DEVNULL)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=tmp, check=True, stdout=subprocess.DEVNULL)
        waits = 110, 250
        for fields in waits:
            disc(path / str(fields), fields)
        jobs = [(path, phase, media, fields) for phase in ("", "command", "data", "status") for media in ("pressed", "cdr")
                for fields in waits]
        with ThreadPoolExecutor(8) as pool:
            results = list(pool.map(lambda job: play(*job), jobs))
    for name, error in results:
        print(f"{name}: {error or 'passed'}")
    raise SystemExit(any(error for _, error in results))


if __name__ == "__main__":
    main()
