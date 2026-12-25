"""Disassemble translated blocks from a RAM dump.

usage: jitdump.py DIR [BANK:PC ...]    (hex)

DIR holds fxeng.elf and ram (pcfx-headless --dump ram). Without addresses,
prints the number of blocks and bytes per bank.
"""
from pathlib import Path
import struct
import subprocess
import sys

import games


def main():
    path = Path(sys.argv[1])
    ram = (path / "ram").read_bytes()
    sym = games.symbols(path)
    names = {v: k for k, v in sym.items()}
    cache, tables = sym["_jit_cache"], sym["_jit_tables"]
    size = sym["_jit_cache_end"] - cache
    unit = 16 if size > 0x40000 else 8	# JIT_SHIFT
    blocks = {}
    for key in range(0x800):
        n = ram[0x4000 + key]
        if n:
            for ofs, e in enumerate(struct.unpack_from("<8192h", ram, tables + (n-1) * 0x4000)):
                if e > 0:
                    blocks[key >> 3, (key & 7) << 13 | ofs] = cache + e * unit
    starts = sorted(blocks.values()) + [cache + size]
    if len(sys.argv) == 2:
        banks = {}
        for (bank, pc), host in blocks.items():
            banks.setdefault((bank, pc >> 13), []).append(pc)
        for (bank, page), pcs in sorted(banks.items()):
            print(f"bank {bank:02x} page {page}: {len(pcs)} blocks")
        print(len(blocks), "blocks,", max(starts[:-1]) - cache, "bytes")
    for arg in sys.argv[2:]:
        bank, pc = (int(x, 16) for x in arg.split(":"))
        host = blocks[bank, pc]
        end = min(starts[starts.index(host) + 1], host + 400)
        (path / "blk").write_bytes(ram[host:end] + bytes(4))
        text = subprocess.run(["v810-objdump", "-D", "-b", "binary", "-m", "v810",
                                        f"--adjust-vma={host}", "blk"], cwd=path, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout
        print(f"-- {bank:02x}:{pc:04x} at {host:06x}, {end-host} bytes")
        for line in text.splitlines()[7:]:
            last = line.split()[-1]
            try:
                line += f"  <{names[int(last, 16)]}>"
            except (ValueError, KeyError):
                pass
            print(line)


if __name__ == "__main__":
    main()
