"""Compare each instruction of the interpreter with another version of the source.

usage: opcodes.py OLDTREE [TREE]

Runs every opcode but block transfers, TAM, ST0 to ST2 and the BIOS trap from
random states with random operands, all addresses in RAM, at both speeds, and
with work RAM and with other RAM in page 1. Hashes the registers, flags, cycles
and memory. Decimal mode and T only exist in the interpreter, so lockstep.py
cannot tell if they are right. OLDTREE is an earlier checkout, for example of
"git archive COMMIT".
"""
import os
import sys
from pathlib import Path

os.environ["MAKEFLAGS"] = "CPU_CORE=asm"
import bench

ROUNDS = 400
CHECKS = """
  extern u8 *g_hw_write[256];
  static volatile u32 hash[2][256];
  static u8 other[0x2000] __attribute__((aligned(4)));
  u32 seed = 1;
  hash[0][0] = 0x5AC31E77;
#define RND() (seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5, seed >> 8)
#define ADD(v) h = (h ^ (v)) * 16777619u
  g_cpu.irq_pend = 0; g_cpu.irq_mask = 7; g_cpu.timer_enabled = 0;
  for(int i = 0; i < 8; ++i) mem_setmpr(i, 0xF8);
  for(int page1 = 0; page1 < 2; ++page1) {
    if(page1) {	/* the same bank number, but memory somewhere else */
      g_hwmap[0xF9] = other; g_hw_write[0xF9] = other;
      mem_setmpr(1, 0xF9);
    }
    for(int op = 0; op < 256; ++op) {
      u32 h = 2166136261u;
      switch(op) {
      case 0x73: case 0xC3: case 0xD3: case 0xE3: case 0xF3:
      case 0x53: case 0x03: case 0x13: case 0x23: case 0xFC: case 0x00: continue;
      }
      u32 *r = (u32*)g_hwmap[0xF8], *o = (u32*)other;
      for(int i = 0; i < 0x800; ++i) { r[i] = RND() << 8 ^ RND(); o[i] = RND() << 8 ^ RND(); }
      for(int n = 0; n < ROUNDS; ++n) {
        g_cpu.speed = n & 1;
        g_cpu.pc = 0x4000 + (RND() & 0x1FFF);
        if(!(n & 7)) g_cpu.pc |= 0x1FFC;
        if(!(n & 31)) g_cpu.pc |= 0xE000;
        for(int i = 0; i < 8; ++i) ((u8*)r)[(g_cpu.pc + i) & 0x1FFF] = RND();
        ((u8*)r)[g_cpu.pc & 0x1FFF] = op;
        g_cpu.a = RND(); g_cpu.x = RND(); g_cpu.y = RND(); g_cpu.s = RND();
        g_cpu.p = RND() | 4;
        if(n & 2) ((u8*)r)[(g_cpu.pc + 1) & 0x1FFF] = n & 4 ? g_cpu.a : g_cpu.a + 1;
        g_cpu.cyc_left = 0;
        g_cpu.raster_left = g_cpu.frame_left = 1 << 28;
        ADD(cpu_run(1));
        ADD(g_cpu.pc); ADD(g_cpu.a << 24 | g_cpu.x << 16 | g_cpu.y << 8 | g_cpu.p); ADD(g_cpu.s);
      }
      for(int i = 0; i < 0x800; ++i) { ADD(r[i]); ADD(o[i]); }
      hash[page1][op] = h;
    }
  }
  hash[1][0] = 0x13579BDF;
  for(;;) {}
"""


def hashes(tree):
    bench.ROOT = Path(tree).resolve()
    rom = bytearray(8192)
    rom[-2:] = bytes.fromhex("00 e0")
    ram = bench.run(rom, CHECKS.replace("ROUNDS", str(ROUNDS)), frames=FRAMES)
    at = ram.index((0x5AC31E77).to_bytes(4, "little"))
    v = [int.from_bytes(ram[at+i:at+i+4], "little") for i in range(0, 2048, 4)]
    assert v[256] == 0x13579BDF, f"did not finish, {sum(map(bool, v))} done, last {[i for i in range(512) if v[i]][-1]:X}"
    return v


FRAMES = 1500
if __name__ == "__main__":
    old, new = (hashes(t) for t in (sys.argv[1:] + [bench.ROOT])[:2])
    bad = [f"{i & 255:02X}{' (page 1)' if i > 255 else ''}" for i in range(512) if old[i] != new[i]]
    done = sum(x != 0 for x in new) - 2
    assert not bad, "different: " + ", ".join(bad)
    print(f"{done} cases identical")
