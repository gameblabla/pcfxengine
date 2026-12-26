/* Host-side register and codec tests. Only the hardware ports are stubbed. */
#define GAMEFX_NO_INLINE
#include <assert.h>
#include <pcfx/types.h>
#include <stdio.h>
#include <string.h>

#define FXENG_TOP_H_
#include "../src/cdmem.h"
#undef g_cd_mode
#define g_cd_mode 1
/* The setting of the menu, at a fixed address on the console */
#define FXENG_LOW_H_
#define DET 0
#define LOW_CD_1X 0
static u8 low[1];
#define LOW8(a) low[a]
enum { IRQ_IRQ2 = 1 };
static struct {
  int irq_pend, frame_left;
  u32 frames;
  u8 speed, y, s;
} g_cpu;
static u32 reg, regs[96], cursor;
static u16 kram[0x40000];
static u32 uploaded;	/* words */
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
  ++uploaded;
}
#define irq_disable() 0
#define irq_restore(s) ((void)(s))
#define mem_backup_enable(x) ((void)(x))
static u8 guest[0x10000];
static u8 *g_mpr_write[8], *g_mprmap[8], g_mprmap_val[8];
#define g_cpuram (guest + 0x2000)
static u8 mem_r8(u16 a) { return guest[a]; }
static void save_poll(void) {}
/* copy.S */
static void copy_up(u8 *to, const u8 *from, u32 n)
{
  while (n--)
    *to++ = *from++;
}
#define FXENG_SAVE_H
#include "io/cdrom.c"
#define write_port(a, v) ext1_io_w(a, v)

void adpcm_set_control(adpcm_rate r, u8 a, u8 b, u8 c, u8 d) {}
void adpcm_set_volume(u8 c, u8 l, u8 r) {}
void cdda_set_volume(u8 l, u8 r) {}
void disc_free_bus(void) {}
int eris_scsi_command(u8 *c, u32 n) { return 0; }
scsi_phase eris_scsi_get_phase(void) { return SCSI_PHASE_BUS_FREE; }
scsi_status eris_scsi_status(void) { return 0; }
u32 eris_scsi_data_in(u8 *b, u32 n) { return 0; }

static u8 pattern(u32 i) { return (i * 13) ^ (i >> 8); }
/* A drive that takes some polls for each read */
static u32 reading, at_once = 1, polls;
void disc_start(u32 sector, u32 n)
{
  assert(n && n <= DISC_SECTORS);
  reading = sector;
  polls = at_once ? 0 : 5;
}
int disc_poll(void) { return polls ? --polls, 0 : 1; }
int disc_wait(void) { return 1; }
int disc_busy(void) { return polls != 0; }
void disc_command(const u8 *c) { polls = 0; }
void disc_query(const u8 *c, u8 *to, u32 n)
{
  memset(to, 0, n);
  polls = at_once ? 0 : 5;
}
void disc_copy(u8 *to, u32 first, u32 n)
{
  assert(!polls && first + n <= DISC_SECTORS);
  for (u32 i = 0; i < n * 2048; i++)
    to[i] = pattern((reading + first) * 2048 + i);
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

/* A read costs the guest no time of its own, but it sees a busy drive until the data is there, and none for
 * what was read before. The polls for the end of the audio take no time either. */
static void read_time(void)
{
  static const u8 read[6] = {8, 0, 0, 100, 2, 0};
  at_once = 0;
  ext1_reset();
  for (int again = 0; again < 2; ++again) {
    cd_cycles = 0;
    write_port(0, 0);
    for (int i = 0; i < 6; ++i) {
      assert(!cd_cycles);
      write_port(1, read[i]);
      write_port(2, 128);
      write_port(2, 0);
    }
    for (int i = 0; i < 5; ++i, cd_poll())
      assert(again || (phase == WAIT && ext1_io_r(0, 0, 0) == DATA && !(port[3] & READY)));
    assert(phase == DATA && length == 4096 && port[3] & READY);
    assert(!cd_cycles);
    sectors = 0;
    finish(0);
    if (!again)
      ext1_io_w(4, 2);
  }
  at_once = 1;
  ext1_reset();
  cd_cycles = 0;
  audio_irq = 1;
  audio_poll = g_cpu.frames;
  cd_poll();
  assert(asked && audio_poll == g_cpu.frames);
  cd_poll();
  assert(!asked && audio_poll != g_cpu.frames && !cd_cycles);
  /* Nor does the start of audio, or the guest would miss the raster interrupts of a frame. */
  static const u8 play[2][10] = {{0xd8, 0, 0x45, 0x53, 0x25, 0, 0, 0, 0, 0x40}, {0xd9, 0, 0x45, 0x54, 0x24, 0, 0, 0, 0, 0x40}};
  for (int n = 0; n < 2; ++n) {
    ext1_reset();
    cd_cycles = 0;
    write_port(0, 0);
    for (int i = 0; i < 10; ++i) {
      write_port(1, play[n][i]);
      write_port(2, 128);
      write_port(2, 0);
    }
    assert(ordered && phase == WAIT && !cd_cycles);
    cd_poll();
    assert(!ordered && phase == STATUS && !cd_cycles);
  }
  audio_irq = 0;
  ext1_reset();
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

/* Play n bytes from an address to the end, and check all of what KING got against the codec. Returns the
 * words that had to be converted for it. */
static u32 play(u16 from, u32 n, int d)
{
  static u16 expected[0x20000];
  write_port(13, 0x80);
  write_port(13, 0);
  write_port(14, 16 - d);
  read_addr = from;
  remaining = n;
  u32 before = uploaded;
  write_port(13, 0x60);
  u32 first = regs[0x58] << 8;
  for (int i = 0; i < 200 && !(port[12] & 1); ++i)
    event(tail || (!filling_head && head == remaining) ? tail ? 2 : 3 : 0);
  assert(port[12] & 1);
  before = uploaded - before;
  struct converter c = {0};
  king_set_kram_write(0x20000, 1);
  static u16 kept[0x40000];
  memcpy(kept, kram, sizeof kram);
  u32 words = reference(&c, samples, from, n, d, rate);
  memcpy(expected, kram + 0x20000, words * 2);
  memcpy(kram, kept, sizeof kram);
  assert(first >= BASE && first + words <= LIMIT);
  /* If the sound was longer the last time, up to three of its samples follow in the last word. */
  assert(!memcmp(expected, kram + first, (n * 2 * d >> rate) / 4 * 2));
  return before;
}

static void cached(void)
{
  u32 seed = 7;
  ext1_reset();
  for (u32 i = 0; i < 65536; ++i)
    samples[i] = pattern(i) ^ i >> 5;
  note_written(0, 65536);
  assert(play(0x1000, 5000, 2) == 2500);
  assert(play(0x1000, 5000, 2) == 0);
  assert(play(0x1000, 3000, 2) == 0);
  assert(play(0x1000, 5000, 4) == 2500);
  write_port(8, 0xff);
  write_port(9, 0x1f);
  write_port(13, 2);	/* sets the address to write to */
  write_port(13, 0);
  write_port(10, 0x5a);
  assert(play(0x1000, 5000, 2) == 2500);
  /* A few sounds as in a game, then more than there is room for */
  for (u32 many = 7; many <= 15; many += 8) {
    u32 again = 0, all = 0;
    for (int i = 0; i < 2000; ++i) {
      seed = seed * 1103515245 + 12345;
      u32 sound_no = seed >> 16 & many, n = 700 + sound_no * 397 - (seed >> 24 & 3) * 100;
      if (!(seed >> 27)) {
        u16 at = seed >> 8;
        samples[at] ^= 0x55;
        note_written(at, 1);
      }
      all += n / 2;
      again += play(sound_no * 4099 + 60000, n, seed >> 20 & 1 ? 2 : 4);
    }
    printf("%u sounds: %u of %u words converted\n", many + 1, again, all);
    assert(many > 7 || again < all / 4);
  }
}

int main(void)
{
  read_time();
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
    assert(cursor - sound->at == (slice_done * d / 2 >> rate) && slice_done <= 512);
    assert((regs[0x50] & 1) && regs[0x59] == cursor - 1 && slice_done * d >= 512);
    while (filling_head) {
      cd_poll();
      assert(regs[0x59] == cursor - 1);
    }
    assert(cursor - sound->at == (512u * d >> rate));
    event(0);
    assert(cursor - sound->at == (1024u * d >> rate));
    if (d == 1)
      assert(kram[sound->at] == 0x8080);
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
  cached();
  puts("ADPCM tests passed");
}
