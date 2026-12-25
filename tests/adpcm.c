/* Host-side register and codec tests. Only the hardware ports are stubbed. */
#define GAMEFX_NO_INLINE
#include <assert.h>
#include <pcfx/types.h>
#include <stdio.h>
#include <string.h>

#define FXENG_TOP_H_
enum { IRQ_IRQ2 = 1, g_cd_mode = 1 };
static struct {
  int irq_pend;
  u32 frames;
  u8 speed, y, s;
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
static void king_set_kram_write(u32 a, int inc)
{
  assert(inc == 1);
  cursor = a;
}
static void king_kram_write(u16 v)
{
  assert(cursor >= 0x20000 && cursor < 0x40000);
  kram[cursor++] = v;
}
#define irq_disable() 0
#define irq_restore(s) ((void)(s))
#define mem_backup_enable(x) ((void)(x))
static u8 guest[0x10000];
static u8 *g_mpr_write[8], *g_mprmap[8], g_mprmap_val[8];
#define g_cpuram (guest + 0x2000)
static u8 mem_r8(u16 a) { return guest[a]; }
#include "io/cdrom.c"
#define write_port(a, v) ext1_io_w(a, v, 0, 0)

void adpcm_set_control(adpcm_rate r, u8 a, u8 b, u8 c, u8 d) {}
void adpcm_set_volume(u8 c, u8 l, u8 r) {}
void cdda_set_volume(u8 l, u8 r) {}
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
  write_port(8, start);
  write_port(9, start >> 8);
  write_port(13, 3);
  sectors = 33;
  lba = 0;
  read_chunk();
  for (int i = 0; i < skip; ++i)
    assert(ext1_io_r(8, 0, 0) == pattern(i));
  write_port(11, 1);
  assert(phase == STATUS && !port[11] && !cursor);
  assert(remaining == 33 * 2048u - skip && !(port[3] & 4));
  for (u32 i = 2048; i < 33 * 2048; ++i)
    assert(samples[(u16)(start + i - skip)] == pattern(i));
  write_port(13, 12);
  ext1_io_r(10, 0, 0);
  assert(ext1_io_r(10, 0, 0) == pattern(65536 + skip));
}

/* An access to the drive has to take the guest a frame (see DRIVE_CYCLES), data
 * that is there already and the polls for the end of the audio none. */
static void read_time(void)
{
  static const u8 read[6] = {8, 0, 0, 100, 2, 0};
  for (int again = 0; again < 2; ++again) {
    ext1_reset();
    cd_cycles = 0;
    write_port(0, 0);
    for (int i = 0; i < 6; ++i) {
      assert(!cd_cycles);
      write_port(1, read[i]);
      write_port(2, 128);
      write_port(2, 0);
    }
    assert(phase == DATA && length == 4096);
    assert(cd_cycles == (again ? 0 : 119665));
  }
  ext1_reset();
  cd_cycles = 0;
  audio_irq = 1;
  audio_poll = g_cpu.frames;
  cd_poll();
  assert(audio_poll != g_cpu.frames && !cd_cycles);
  audio_irq = 0;
}

static void event(int flags)
{
  regs[0x53] = flags;
  cd_poll();
  /* Let it convert the rest of the next block. */
  for (int i = 0; i < 70; ++i)
    cd_poll();
}

/* The codec one sample at a time, to check the tables against. */
static u32 reference(struct converter *c, const u8 *ram, u16 addr, u32 count,
                   int divisor, int rate)
{
  int period = 1 << rate, phase = period;
  int target = c->pcm * 8;
  u32 words = 0, word = 0, shift = 0;
  int reciprocal = 65536 / divisor;
  while (count--) {
    int byte = ram[addr++];
    for (int bit = 4; bit >= 0; bit -= 4) {
      int previous = c->pcm * 8;
      int current = decode(c, (byte >> bit) & 15);
      while (phase <= divisor) {
        target =
            phase == divisor
                ? current
                : previous +
                      (((current - previous) * (phase * reciprocal)) >> 16);
        word |= (u32)encode(c, target, rate) << shift;
        shift += 4;
        if (shift == 16) {
          king_kram_write(word);
          ++words;
          word = shift = 0;
        }
        phase += period;
      }
      phase -= divisor;
    }
  }
  if (shift) {
    for (; shift < 16; shift += 4)
      word |= (u32)encode(c, target, rate) << shift;
    king_kram_write(word);
    ++words;
  }
  return words;
}

static void compare(void)
{
  static u8 ram[65536];
  static u16 expected[0x4000];
  u32 seed = 1;
  for (int i = 0; i < 65536; ++i) {
    seed = seed * 1103515245 + 12345;
    /* Loud, quiet and arbitrary stretches */
    ram[i] = (seed >> 16) & (i & 0x1000 ? 0xff : i & 0x800 ? 0x99 : 0x77);
  }
  for (int d = 1; d <= 16; ++d) {
    int r = d >= 8 ? 3 : d >= 4 ? 2 : d >= 2 ? 1 : 0;
    struct converter a = {0}, b = {0};
    u16 addr = 0xf000 + d;
    for (int k = 0; k < 40; ++k) {
      u32 count = k % 5 == 4 ? 77 * d % 1024 + 1 : 1024;
      king_set_kram_write(0x20000, 1);
      u32 n = reference(&a, ram, addr, count, d, r);
      memcpy(expected, kram + 0x20000, n * 2);
      king_set_kram_write(0x20000, 1);
      assert(convert(&b, ram, addr, count, d, r) == n);
      assert(!memcmp(expected, kram + 0x20000, n * 2));
      assert(!memcmp(&a, &b, sizeof a));
      addr += count;
    }
  }
}

/* The read loop of the System Card at $EA99, entered with Y = 0. An event is due
 * every span cycles, which no copy may pass. */
static u32 read_loop(u32 to, u32 count, u32 locked, s32 span)
{
  static const u8 code[] = {
    0xad, 0x08, 0x18, 0x91, 0xfa, 0xa5, 0xf8, 0xd0, 0x02, 0xc6, 0xf9,
    0x3a, 0x85, 0xf8, 0x05, 0xf9, 0xf0, 0x0a, 0xc8, 0xd0, 0xeb, 0xe6,
    0xfb, 0xca, 0xd0, 0xe6, 0x80, 0xc4};
  u32 y = 0, reads = 0;
  s32 left = span;
  memset(guest, 0, sizeof(guest));
  memcpy(guest + 0xea99, code, sizeof(code));
  for (int i = 0; i < 7; ++i)
    g_mpr_write[i] = locked >> i & 1 ? NULL : guest + i * 0x2000;
  g_mpr_write[7] = NULL;
  guest[0x20f8] = count;
  guest[0x20f9] = count >> 8;
  guest[0x20fa] = to;
  guest[0x20fb] = to >> 8;
  do {
    g_cpu.y = y;
    cd_cycles = 0;
    u8 v = ext1_io_r(8, 0xea9c, left);
    y = g_cpu.y;
    assert(!cd_cycles || (s32)cd_cycles < left);
    left -= cd_cycles + 38;
    if (left <= 0)
      left += span;
    u32 a = (guest[0x20fa] | guest[0x20fb] << 8) + y;
    guest[a] = v;
    g_mpr_write[a >> 13] = guest + (a & 0xe000); /* as jit_store does */
    if (!guest[0x20f8]--)
      --guest[0x20f9];
    y = (y + 1) & 255;
    if (!y && (guest[0x20f8] | guest[0x20f9]))
      ++guest[0x20fb];
    ++reads;
  } while (guest[0x20f8] | guest[0x20f9]);
  return reads;
}

static void page_copy(void)
{
  u32 seed = 1;
  for (int t = 0; t < 2000; ++t) {
    seed = seed * 1103515245 + 12345;
    u32 to = 0x4000 + (seed >> 8) % 0x6000, count = 1 + (seed >> 5) % 0x4000;
    ext1_reset();
    sectors = 12;
    lba = disc_count = 0;
    read_chunk();
    s32 span = t & 1 ? 119665 : 1000 + (seed >> 10) % 20000;
    g_cpu.speed = 1;
    u32 reads = read_loop(to, count, seed >> 24 & ~2, span); /* not the zero page */
    for (u32 i = 0; i < count; ++i)
      assert(guest[to + i] == pattern(i));
    assert(!guest[to - 1] && !guest[to + count]);
    assert(guest[0x20fa] == (u8)to);
    assert(guest[0x20fb] == (u8)((to >> 8) + ((count - 1) >> 8)));
    /* One at each end of a page, bank and span, and up to 256 at first */
    assert(reads <= 72 * 3 + count * 38 / span * 2 + 8 && ext1_io_r(8, 0, 0) == pattern(count));
  }
}

int main(void)
{
  read_time();
  page_copy();
  transfer(0xfffc, 0);
  transfer(0xffff, 3);
  ext1_reset();
  write_port(2, 4);
  write_port(9, 128);
  write_port(13, 16);
  write_port(10, 0x37);
  assert(remaining == 32768 && !g_cpu.irq_pend);
  write_port(13, 0);
  ext1_io_r(10, 0, 0);
  assert(remaining == 32767 && !g_cpu.irq_pend);
  assert(ext1_io_r(10, 0, 0) == 0x37 && g_cpu.irq_pend);
  write_port(10, 0);
  write_port(10, 0);
  write_port(10, 0);
  assert(remaining == 32769 && !g_cpu.irq_pend);
  remaining = 0x1ffff;
  write_port(10, 0);
  assert(remaining == 0x1ffff);
  ext1_reset();
  write_port(2, 8);
  ext1_io_r(10, 0, 0);
  assert(port[12] == 1 && g_cpu.irq_pend);
  write_port(13, 16);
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
    write_port(14, 16 - d);
    write_port(2, 8);
    remaining = 3073;
    read_addr = 65535;
    write_port(13, 0x60);
    /* It starts to play after a slice of two frames at most, and the end
     * address never passes what has been converted. */
    assert(cursor - BASE == (slice_done * d / 2 >> rate) && slice_done <= 512);
    assert((regs[0x50] & 1) && regs[0x59] == cursor - 1 && slice_done * d >= 512);
    while (filling_head) {
      cd_poll();
      assert(regs[0x59] == cursor - 1);
    }
    assert(cursor - BASE == (512u * d >> rate));
    event(0);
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
  write_port(13, 0x60);
    event(0);
  event(1); /* Previous end reached during upload. */
  assert(read_addr == BLOCK && remaining == 3072 && port[12] == 8);
  event(3);
  assert(remaining == 1024 && !tail);
  event(1);
  assert(port[12] == 1);
  ext1_reset();
  write_port(13, 0x20);
  event(0);
  event(2);
  assert(port[12] == 9);
  write_port(13, 0x80);
  assert(!regs[0x50] && !port[12] && !(port[3] & 12));
  compare();
  puts("ADPCM tests passed");
}
