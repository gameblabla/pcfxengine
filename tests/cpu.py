"""Exercise ASM slice boundaries and mapped fetches on the V810."""
from bench import run

# Run in place of emu_run(), after normal machine initialization.
CHECKS = """
  volatile u8 *ram = g_hwmap[0xf8];
  volatile u8 *result = ram + 0x1000;
  result[0] = 0xba;
  result[1] = 0x65;
  result[2] = 0x02;
  result[3] = 0xdd;
#define CHECK(n, cond) result[3+n] = (cond) ? n : 0

  g_cpu.speed = 1;
  g_cpu.pc = 0x2000;
  g_cpu.x = 2;
  ram[0] = 0xca; ram[1] = 0xd0; ram[2] = 0xfd; /* DEX, BNE */
  CHECK(1, cpu_run(2) == 0 && g_cpu.pc == 0x2001 && g_cpu.x == 1);
  CHECK(2, cpu_run(4) == 0 && g_cpu.pc == 0x2000);
  CHECK(3, cpu_run(4) == 0 && g_cpu.pc == 0x2003 && g_cpu.x == 0);

  /* Change the branch in RAM. Timer expires during the taken BEQ. */
  g_cpu.pc = 0x2000;
  g_cpu.x = 1;
  ram[1] = 0xf0;
  g_cpu.timer_enabled = 1;
  g_cpu.timer_left = 5;
  CHECK(4, cpu_run(3) == -3 && g_cpu.pc == 0x2000 && g_cpu.timer_left == 1023
           && (g_cpu.irq_pend & 4));
  CHECK(5, cpu_run(3) == 0 && g_cpu.pc == 0x2000);
  g_cpu.timer_enabled = 0;
  CHECK(6, cpu_run(4) == 0 && g_cpu.pc == 0x2003 && g_cpu.x == 255 && (g_cpu.p & 128));

  /* CSL and CSH charge at the preceding speed. */
  ram[3] = 0x54; ram[4] = 0xd4;
  CHECK(7, cpu_run(15) == 0 && g_cpu.pc == 0x2005 && g_cpu.speed == 1);

  /* SET must survive a slice return and affect exactly one ADC. */
  ram[5] = 0xf4; ram[6] = 0x69; ram[7] = 3;
  ram[255] = 8;
  g_cpu.a = 42;
  CHECK(8, cpu_run(2) == 0 && (g_cpu.p & 32));
  CHECK(9, cpu_run(5) == 0 && ram[255] == 11 && g_cpu.a == 42 && !(g_cpu.p & 32));

  /* LDA absolute with its high address byte in ROM at $4000. */
  ram[0x1ffe] = 0xad; ram[0x1fff] = 0xff;
  g_cpu.pc = 0x3ffe;
  CHECK(10, cpu_run(5) == 0 && g_cpu.pc == 0x4001 && g_cpu.a == 11);

  /* LDA immediate at $ffff, with the operand in RAM at $0000. */
  mem_setmpr(0, 0xf8);
  g_cpu.pc = 0xffff;
  CHECK(11, cpu_run(2) == 0 && g_cpu.pc == 1 && g_cpu.a == 0xca);
  mem_setmpr(7, 0xf8);
  ram[0x1ff9] = 0x73;
  ram[0x1ffa] = 0xff; ram[0x1ffb] = 0x20;
  ram[0x1ffc] = 0x30; ram[0x1ffd] = 0x20;
  ram[0x1ffe] = 1; ram[0x1fff] = 0;
  /* TII ending at $ffff must wrap even though all operands fit. */
  g_cpu.pc = 0xfff9;
  CHECK(12, cpu_run(23) == 0 && g_cpu.pc == 0 && ram[0x30] == 11);

  /* With I clear, take the timer IRQ between DEX and BNE. */
  g_cpu.pc = 0x2000;
  mem_setmpr(7, 0);
  g_cpu.x = 2;
  g_cpu.s = 255;
  ram[1] = 0xd0;
  g_cpu.irq_mask = g_cpu.irq_pend = 0;
  g_cpu.p = 0;
  g_cpu.timer_enabled = 1;
  g_cpu.timer_left = 2;
  CHECK(13, cpu_run(12) == 0 && g_cpu.pc == 0xe101 && ram[0x1fe] == 1);
  for (;;) {}
"""


if __name__ == "__main__":
    rom = bytearray(8192)
    rom[0], rom[-1] = 0x20, 0xa9
    rom[-6:-4] = bytes.fromhex("00 e1")
    rom[0x100] = 0xea
    ram = run(rom, CHECKS)
    pos = ram.index(bytes.fromhex("ba 65 02 dd")) + 4
    results = ram[pos:pos+13]
    assert results == bytes(range(1, 14)), results.hex()
    print("ASM slice, timer, flags and bank boundary checks passed")
