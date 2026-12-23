/* Host-side register and codec tests. Only the hardware ports are stubbed. */
#include <assert.h>
#include <eris/types.h>
#include <stdio.h>
#include <string.h>

#define FXENG_TOP_H_
enum { IRQ_IRQ2 = 1, g_cd_mode = 1 };
static struct {
  int irq_pend;
} g_cpu;
static u32 reg, regs[96], cursor;
static u16 kram[0x40000];
static void out16(int p, u16 v)
{
  assert(p == 0x600);
  reg = v;
}
static void out32(int p, u32 v)
{
  assert(p == 0x604);
  regs[reg] = v;
}
static u16 in16(int p)
{
  assert(p == 0x604 && reg == 0x53);
  u16 v = regs[reg];
  regs[reg] = 0;
  return v;
}
static void eris_king_set_kram_write(u32 a, int inc)
{
  assert(inc == 1);
  cursor = a;
}
static void eris_king_kram_write(u16 v)
{
  assert(cursor >= 0x20000 && cursor < 0x40000);
  kram[cursor++] = v;
}
#define irq_disable() 0
#define irq_restore(s) ((void)(s))
#define mem_backup_enable(x) ((void)(x))
#include "io/cdrom.c"

void eris_low_adpcm_set_control(adpcm_rate r, u8 a, u8 b, u8 c, u8 d) {}
void eris_low_adpcm_set_volume(u8 c, u8 l, u8 r) {}
void eris_low_cdda_set_volume(u8 l, u8 r) {}
void eris_cd_set_attempts(int n) {}
void eris_cd_bus_settle(void) {}
int eris_scsi_command(u8 *c, u32 n) { return 0; }
scsi_phase eris_scsi_get_phase(void) { return SCSI_PHASE_BUS_FREE; }
scsi_status eris_scsi_status(void) { return 0; }
u32 eris_scsi_data_in(u8 *b, u32 n) { return 0; }

static u8 pattern(u32 i) { return (i * 13) ^ (i >> 8); }
int eris_cd_read_dma(u32 sector, u8 *buf, u32 size, u32 base, u32 words)
{
  assert(size <= 16384 && base == 0x8000 && words == 8192);
  for (u32 i = 0; i < size; i++)
    buf[i] = pattern(sector * 2048 + i);
  return 1;
}

static void transfer(u16 start, int skip)
{
  ext1_reset();
  ext1_io_w(8, start);
  ext1_io_w(9, start >> 8);
  ext1_io_w(13, 3);
  sectors = 33;
  lba = 0;
  read_chunk();
  for (int i = 0; i < skip; ++i)
    assert(ext1_io_r(8) == pattern(i));
  ext1_io_w(11, 1);
  assert(phase == STATUS && !port[11] && !cursor);
  assert(remaining == 33 * 2048u - skip && !(port[3] & 4));
  for (u32 i = 2048; i < 33 * 2048; ++i)
    assert(samples[(u16)(start + i - skip)] == pattern(i));
  ext1_io_w(13, 12);
  ext1_io_r(10);
  assert(ext1_io_r(10) == pattern(65536 + skip));
}

static void event(int flags)
{
  regs[0x53] = flags;
  cd_poll();
}

int main(void)
{
  transfer(0xfffc, 0);
  transfer(0xffff, 3);
  ext1_reset();
  ext1_io_w(2, 4);
  ext1_io_w(9, 128);
  ext1_io_w(13, 16);
  ext1_io_w(10, 0x37);
  assert(remaining == 32768 && !g_cpu.irq_pend);
  ext1_io_w(13, 0);
  ext1_io_r(10);
  assert(remaining == 32767 && !g_cpu.irq_pend);
  assert(ext1_io_r(10) == 0x37 && g_cpu.irq_pend);
  ext1_io_w(10, 0);
  ext1_io_w(10, 0);
  ext1_io_w(10, 0);
  assert(remaining == 32769 && !g_cpu.irq_pend);
  remaining = 0x1ffff;
  ext1_io_w(10, 0);
  assert(remaining == 0x1ffff);
  ext1_reset();
  ext1_io_w(2, 8);
  ext1_io_r(10);
  assert(port[12] == 1 && g_cpu.irq_pend);
  ext1_io_w(13, 16);
  assert(!port[12] && !g_cpu.irq_pend);

  struct converter c = {0};
  assert(decode(&c, 7) == 240 && c.input_step == 8);
  assert(decode(&c, 15) == -264 && c.input_step == 16);
  c.pcm = 2047;
  c.input_step = 0;
  assert(decode(&c, 0) == -2047 * 8);
  memset(samples, 0x08, sizeof samples);
  for (int d = 1; d <= 16; ++d) {
    ext1_reset();
    ext1_io_w(14, 16 - d);
    ext1_io_w(2, 8);
    remaining = 3073;
    read_addr = 65535;
    ext1_io_w(13, 0x60);
    assert(cursor - BASE == (1024u * d >> rate));
    if (d == 1)
      assert(kram[BASE] == 0x8080);
    event(2);
    assert(remaining == 2049 && read_addr == 1023);
    event(2);
    assert(remaining == 1025 && tail == 1);
    event(3);
    assert(port[12] == 1 && g_cpu.irq_pend && read_addr == 3073);
  }
  ext1_reset();
  remaining = 4096;
  ext1_io_w(13, 0x60);
  event(1); /* Previous end reached during upload. */
  assert(read_addr == BLOCK && remaining == 3072 && port[12] == 8);
  event(3);
  assert(remaining == 1024 && !tail);
  event(1);
  assert(port[12] == 1);
  ext1_reset();
  ext1_io_w(13, 0x20);
  event(2);
  assert(port[12] == 9);
  ext1_io_w(13, 0x80);
  assert(!regs[0x50] && !port[12] && !(port[3] & 12));
  puts("ADPCM tests passed");
}
