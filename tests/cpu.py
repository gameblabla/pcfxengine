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

  /* CMP abs / BEQ polling mapped RAM. Stop on either instruction. */
  ram[0] = 0xcd; ram[1] = 0x80; ram[2] = 0x20;
  ram[3] = 0xf0; ram[4] = 0xfb;
  ram[0x80] = g_cpu.a = 0x83;
  g_cpu.pc = 0x2000;
  g_cpu.p = 32;
  g_cpu.irq_pend = 0;
  g_cpu.timer_left = 100;
  g_cpu.frame_left = 50;
  CHECK(14, cpu_run(23) == 0 && g_cpu.pc == 0x2003 && g_cpu.p == 3
            && g_cpu.timer_left == 77 && g_cpu.frame_left == 27);
  CHECK(15, cpu_run(12) == -1 && g_cpu.pc == 0x2000 && g_cpu.timer_left == 64);
  ram[0x80]++;
  CHECK(16, cpu_run(8) == 0 && g_cpu.pc == 0x2005 && g_cpu.p == 128);

  /* Change to CMP zp / BNE, then expire the timer on the second CMP. */
  ram[0] = 0xc5; ram[2] = 0xd0; ram[3] = 0xfc;
  g_cpu.pc = 0x2000;
  g_cpu.s = 255;
  g_cpu.timer_left = 12;
  CHECK(17, cpu_run(22) == 0 && g_cpu.pc == 0xe101 && ram[0x1fe] == 2);
  g_cpu.pc = 0x2000;
  g_cpu.p = g_cpu.irq_pend = 0;
  g_cpu.s = 255;
  g_cpu.timer_left = 8;
  CHECK(18, cpu_run(18) == 0 && g_cpu.pc == 0xe101 && ram[0x1fe] == 0);

  /* Run from MPR2 while zero page points into read-only ROM. */
  mem_setmpr(2, 0xf8);
  mem_setmpr(1, 0);
  ram[0] = 0x85; ram[1] = 0x80; ram[2] = 0xa5; ram[3] = 0x80;
  g_cpu.pc = 0x4000;
  g_cpu.a = 0xff;
  CHECK(19, cpu_run(8) == 0 && g_cpu.a == 0x46 && ram[0x80] == 0x84);
  mem_setmpr(1, 0xf8);
  g_cpu.pc = 0x4000;
  CHECK(20, cpu_run(8) == 0 && ram[0x80] == 0x46 && g_cpu.pc == 0x4004);

  /* The timer port must include time elapsed since the last event.
   * NOPs cross a 1024-cycle step well inside one span. */
  mem_setmpr(0, 0xff);
  mem_setmpr(7, 0);
  ram[0] = ram[1] = ram[2] = ram[3] = 0xea;
  ram[4] = 0xad; ram[5] = 0x00; ram[6] = 0x0c; /* LDA $0C00 */
  g_cpu.pc = 0x2000;
  g_cpu.p = 4;
  g_cpu.irq_pend = 0;
  g_cpu.timer_enabled = 1;
  g_cpu.timer_period = 4096;
  g_cpu.timer_left = 2056;
  CHECK(21, cpu_run(13) == 0 && (g_cpu.a & 127) == 1 && g_cpu.timer_left == 2043);

  /* Enabling mid-span starts a whole period; disabling freezes it, rounded to
   * the nearest unit. */
  ram[2] = 0x8d; ram[3] = 0x01; ram[4] = 0x0c; /* STA $0C01 */
  ram[5] = 0xea;
  g_cpu.pc = 0x2000;
  g_cpu.a = 1;
  g_cpu.timer_enabled = 0;
  CHECK(22, cpu_run(11) == 0 && g_cpu.timer_enabled == 1 && g_cpu.timer_left == 4094);
  g_cpu.pc = 0x2000;
  g_cpu.a = 0;
  CHECK(23, cpu_run(11) == 0 && !g_cpu.timer_enabled && g_cpu.timer_left == 4085 - 512);

  /* Unmasking a pending IRQ takes it after one more instruction. */
  ram[3] = 0x02; ram[4] = 0x14; /* STA $1402 */
  g_cpu.pc = 0x2000;
  g_cpu.p = 0;
  g_cpu.s = 255;
  g_cpu.irq_mask = 7;
  g_cpu.irq_pend = 4;
  CHECK(24, cpu_run(21) == 0 && g_cpu.pc == 0xe101 && ram[0x1fe] == 6);

  /* So does CLI. */
  ram[0] = 0x58;
  g_cpu.pc = 0x2000;
  g_cpu.p = 4;
  g_cpu.s = 255;
  CHECK(25, cpu_run(14) == 0 && g_cpu.pc == 0xe101 && ram[0x1fe] == 2);

  /* A VBlank latched mid-frame is delivered at the frame deadline and
   * the next frame keeps its phase. */
  ram[0] = 0xea;
  ram[2] = ram[3] = ram[4] = 0xea;
  g_cpu.pc = 0x2000;
  g_cpu.p = 4;
  g_cpu.irq_pend = 0;
  g_cpu.frame_ready = g_cpu.frame_restart = 0;
  g_cpu.vblank_latched = 1;
  g_cpu.frame_left = 5;
  g_cpu.raster_left = 1 << 30;
  vdc_regbuf[5] = 8;
  CHECK(26, cpu_run(4) == 0 && !g_cpu.irq_pend && g_cpu.frame_left == 1);
  CHECK(27, cpu_run(4) == 0 && g_cpu.irq_pend == 2 && !g_cpu.vblank_latched
            && g_cpu.frame_left == 119665 - 3);

  /* Without one, the frame waits for the next VBlank. A guest that is not in a wait loop would be
   * held here for good, as this test has no display. */
  *(volatile u16*)LOW_IDLED = 1;
  g_cpu.pc = 0x2000;
  g_cpu.irq_pend = 0;
  g_cpu.frame_left = 2;
  CHECK(28, cpu_run(4) == 0 && !g_cpu.irq_pend && g_cpu.frame_ready
            && g_cpu.frame_left == 0);

  /* A disabled VBlank restarts the frame without an interrupt. */
  g_cpu.pc = 0x2000;
  g_cpu.irq_pend = 0;
  g_cpu.frame_ready = 0;
  g_cpu.vblank_latched = 1;
  g_cpu.frame_left = 2;
  vdc_regbuf[5] = 0;
  CHECK(29, cpu_run(4) == 0 && !g_cpu.irq_pend && g_cpu.frame_left > 119000);

  /* Raster interrupts follow guest time and happen once. */
  g_cpu.pc = 0x2000;
  g_cpu.raster_left = 3;
  CHECK(30, cpu_run(2) == 0 && !g_cpu.irq_pend && g_cpu.raster_left == 1);
  CHECK(31, cpu_run(4) == 0 && g_cpu.irq_pend == 2 && g_cpu.raster_left > 1 << 29);
  for (;;) {}
"""


if __name__ == "__main__":
    rom = bytearray(8192)
    rom[0], rom[-1] = 0x20, 0xa9
    rom[-6:-4] = bytes.fromhex("00 e1")
    rom[0x80] = 0x46
    rom[0x100] = 0xea
    ram = run(rom, CHECKS)
    pos = ram.index(bytes.fromhex("ba 65 02 dd")) + 4
    results = ram[pos:pos+31]
    assert results == bytes(range(1, 32)), results.hex()
    print("ASM slice, timer, flags and bank boundary checks passed")
