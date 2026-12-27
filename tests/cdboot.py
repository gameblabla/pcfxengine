"""Boot an original CD-ROM2 IPL through the native CD BIOS and a live CD swap."""
from headless import EMU, ROOT
from pathlib import Path
import array
import shutil
import subprocess
import tempfile
import wave


def menu_pad(*keys):
    """Pad script: what to answer when the console asks where to save, then the keys in the menu, then start. The
    disc has to be swapped at frame 1400."""
    lines = ["900 NONE", "1130 0x01", "1140 NONE"]
    for i, key in enumerate(keys):
        lines += [f"{1160 + i * 20} {key}", f"{1170 + i * 20} NONE"]
    return "\n".join([*lines, "1330 0x01", "1345 NONE", "1450 0x01", "1480 NONE"]) + "\n"


def make_disc(path):
    (path / "audio.bin").write_bytes(bytes(2352 * 300))
    track = bytearray(2048 * 300)
    # IPL at sector 1, code at sector 2 relative to the data track.
    # Load nine sectors (two DMA chunks) at $4000.
    header = bytes.fromhex("00 00 02 09 00 40 00 40 00 01 02 03 04")
    track[2048:2048+len(header)] = header
    name = b"PC Engine CD-ROM SYSTEM\0"
    track[2080:2080+len(name)] = name
    # Copy a marker from the last sector to work RAM. Test both ends of
    # the RAM of a Super System Card and read its hardware signature.
    code = bytes.fromhex("""
        78 73 00 80 00 30 08 00
        a9 68 53 08 8d 00 60 a9 7f 53 08 8d 00 60
        ad 00 60 8d 08 30 a9 68 53 08 ad 00 60 8d 09 30
        ad c1 18 8d 0a 30 ad c7 18 8d 0b 30
    """)
    # Lock and unlock BRAM while F7 remains mapped. Test the ADPCM latch.
    code += bytes.fromhex("""
        a9 f7 53 08 a9 80 8d 07 18 a9 52 8d 00 61
        ad 03 18 ad 00 61 8d 0c 30 a9 80 8d 07 18
        ad 00 61 8d 0d 30
        a9 80 8d 0d 18 a9 03 8d 0d 18 a9 37 8d 0a 18
        a9 0c 8d 0d 18 ad 0a 18 ad 0a 18 8d 0e 30
    """)
    # Reset ADPCM, select the drive, send READ(6) for four sectors,
    # then transfer via $180B. Check the first byte and playback end.
    code += bytes.fromhex("a9 80 8d 0d 18 9c 00 18")
    ack = bytes.fromhex("a9 80 8d 02 18 9c 02 18")
    for byte in (8, 0, 2, 0x17, 4, 0):
        code += bytes([0xa9, byte, 0x8d, 1, 0x18]) + ack
    code += bytes.fromhex("a9 01 8d 0b 18") + ack * 2
    code += bytes.fromhex("""
        ad 0a 18 ad 0a 18 8d 0f 30
        a9 0d 8d 0e 18 a9 60 8d 0d 18
        ad 0c 18 29 08 d0 f9 ad 0c 18 8d 10 30
        9c 08 18 9c 09 18 a9 0c 8d 0d 18
        ad 0a 18 ad 0a 18 8d 11 30 80 fe
    """)
    track[4096:4096+len(code)] = code
    # A triangle wave with 64 samples per cycle at divisor 3. Verify
    # pitch and duration across refills, then read the unmodified marker.
    track[20480:20480+8192] = (bytes([0x33]*16 + [0xbb]*16)) * 256
    track[20480:20488] = b"CD2-BOOT"
    (path / "game.bin").write_bytes(track)
    (path / "game.cue").write_text('''FILE "audio.bin" BINARY
  TRACK 01 AUDIO
    INDEX 01 00:00:00
FILE "game.bin" BINARY
  TRACK 02 MODE1/2048
    PREGAP 00:03:00
    INDEX 01 00:00:00
''')


def check():
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        shutil.copytree(ROOT / "src", path / "src", ignore=shutil.ignore_patterns("*.o", "*.pce"))
        shutil.copy(ROOT / "Makefile", path)
        (path / "cdlink.txt").write_text((ROOT / "cdlink.txt").read_text().replace("./out.bin", "./fxeng.bin"))
        make_disc(path)
        subprocess.run(["make", "-sj4"], cwd=tmp, check=True)
        subprocess.run(["pcfx-cdlink", "cdlink.txt", "boot"], cwd=tmp, check=True)
        (path / "pad").write_text(menu_pad())
        subprocess.run([EMU, "--save-dir", ".", "boot.cue", "--auto-run", "--commands", "pad",
                        "--swap-disc", "1400", "game.cue", "--frames", "2700",
                        "--wav", "out.wav", "--dump", "ram", "ram"], cwd=tmp, check=True)
        ram = (path / "ram").read_bytes()
        # A guest that starts anywhere else may still get here by luck.
        subprocess.run([EMU, "--save-dir", ".", "boot.cue", "--auto-run", "--commands", "pad", "--swap-disc", "1400", "game.cue",
                        "--frames", "1485", "--dump", "ram", "start"], cwd=tmp, check=True)
        # The BIOS starts at $E0F3 with SEI and CSH, and may have got that far by now.
        assert (path / "start").read_bytes()[0x1004:0x1006] in (b"\xf3\xe0", b"\xf4\xe0", b"\xf5\xe0"), "wrong reset address"
        assert b"CD2-BOOT\x7f\x68\xaa\x03\xffR7C\x01C" in ram
        with wave.open(str(path / "out.wav")) as audio:
            pcm = array.array("h", audio.readframes(audio.getnframes()))[::audio.getnchannels()]
            hz = audio.getframerate()
            # Ignore boot audio. KING runs at about 31.47 kHz before
            # division, so expect ~164 Hz for just over 1.5 seconds.
            # From its start on, which has a short gap while the first slices are converted
            start = next(i for i in range(len(pcm)//2, len(pcm)) if abs(pcm[i]) > 250)
            windows = []
            for i in range(start, len(pcm)-hz//10, hz//10):
                part = pcm[i:i+hz//10]
                # The output filter can decay by more than 500 after the tone
                # stops, entirely below zero. Keep gaps inside the tone so
                # a lost refill still fails the pitch check.
                crossings = sum(a < 0 <= b for a, b in zip(part, part[1:]))
                windows.append(crossings if max(part) - min(part) > 500 else 0)
            while windows and not windows[-1]:
                windows.pop()
            assert 15 <= len(windows) <= 17, windows
            assert all(15 <= n <= 18 for n in windows[1:-1]), windows
        print("CD boot and Super System Card RAM passed")


if __name__ == "__main__":
    check()
