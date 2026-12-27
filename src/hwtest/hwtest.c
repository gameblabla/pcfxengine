/* Tests of what pcfxengine asks of the PC-FX, to compare a console with pcfxemu. The menu starts them, see boot.S and "tests" in ui.c.
 *
 * Each line on the screen has the result here and, behind it, what the emulator says (ref.h, written by tests/hwtest.py). Results
 * in the other color differ. Every wait has an end; after an exception, or if a test stands still, stop.c shows where. */
#include "hwtest.h"
#include "revision.h"
#include <pcfx/sound.h>
#include "ref.h"

volatile u32 g_test, g_fields;
#define KEEP __attribute__((noinline))

/* ---- screen: BG0 of the KING, as in ui.c ---- */
static u16 ink = 1;
void ink_set(int color) { ink = color; }

void printch(u32 c, u32 kram, int tall)
{
  u8 *glyph = romfont_get(c, ROMFONT_ANK_8x8);
  for (int y = 0; y < 8; ++y) {
    u16 px = 0;
    for (int x = 0; x < 8; ++x)
      if (glyph[y] >> x & 1)
        px |= ink << (x << 1);
    king_set_kram_write(kram + (y << 5), 1);
    king_kram_write(px);
  }
}

void printstr(char *s, int x, int y, int tall)
{
  for (u32 at = x + (y << 5); *s; ++s)
    printch(*s, at++, 0);
}

void printhex(u32 v, int digits, int x, int y)
{
  while (digits--)
    printch("0123456789ABCDEF"[v >> digits * 4 & 15], x++ + (y << 5), 0);
}

void clear(void)
{
  king_set_kram_write(0, 1);
  for (int i = 0; i < 32 * 240; ++i)
    king_kram_write(0);
}

void ui_text(void)
{
  u16 program[16];
  king_init();
  king_set_bg_prio(KING_BGPRIO_3, KING_BGPRIO_HIDE, KING_BGPRIO_HIDE, KING_BGPRIO_HIDE, 0);
  king_set_bg_mode(KING_BGMODE_4_PAL, 0, 0, 0);
  king_set_kram_pages(0, 0, 0, 0);
  for (int i = 0; i < 16; ++i)
    program[i] = KING_CODE_NOP;
  program[0] = KING_CODE_BG0_CG_0;
  king_disable_microprogram();
  king_write_microprogram(program, 0, 16);
  king_enable_microprogram();
  king_set_bat_cg_addr(KING_BG0, 0, 0);
  king_set_bat_cg_addr(KING_BG0SUB, 0, 0);
  king_set_scroll(KING_BG0, 0, 0);
  king_set_bg_size(KING_BG0, KING_BGSIZE_256, KING_BGSIZE_256, KING_BGSIZE_256, KING_BGSIZE_256);
  clear();
  tetsu_set_palette(0, 0x18a7);
  tetsu_set_palette(KING_PAL_BASE + 0, 0x0088);
  tetsu_set_palette(KING_PAL_BASE + 1, 0xE088);
  tetsu_set_palette(KING_PAL_BASE + 2, 0xd0b3);
  tetsu_set_palette(KING_PAL_BASE + 3, 0xB03C);
  out16(VCE_BASE, 0);
  out16(VCE_BASE + 4, in16(VCE_BASE + 4) | 1 << 10);
  ink = 1;
}

/* The compiler calls it. */
void *memset(void *to, int v, size_t n)
{
  volatile u8 *p = to;
  while (n--)
    *p++ = v;
  return to;
}

/* ---- pad and time ---- */
static volatile u32 pad, pad_new;
void ui_vdc_irq_handler(void)
{
  static u8 asked;
  in16(0x500);
  ++g_fields;
  if (asked && (in16(0) & 9) != 1) {
    u32 now = in32(0x40);
    pad_new |= now & ~pad;
    pad = now;
  }
  out16(0, 7);
  asked = 1;
  stop_watch(pad);
}

u32 cd_state(void) { return 0; }

u32 pressed(void)
{
  int irq = irq_disable();
  u32 v = pad_new;
  pad_new = 0;
  irq_restore(irq);
  ++g_alive;
  return v;
}

void field(void)
{
  /* The tests of 7up-B turn the interrupt off. Then the display tells. */
  u32 f = g_fields, last = tetsu_get_raster(), wraps = 0;
  while (g_fields == f && wraps < 2) {
    u32 now = tetsu_get_raster();
    wraps += now < last;
    last = now;
  }
  ++g_alive;
}

static volatile u8 noisy;
static volatile u32 beats;
static u32 clock_last, clock_sum;
#define LINE_TICKS 91

static u32 clock_raw(void) { return noisy ? tetsu_get_raster() : timer_read_counter(); }
void clock_start(void)
{
  clock_last = clock_raw();
  clock_sum = 0;
}

u32 clock_now(void)
{
  u32 now = clock_raw();
  if (noisy) {
    int d = now - clock_last;
    clock_sum += (d < 0 ? d + 263 : d) * LINE_TICKS;
  } else
    clock_sum += (clock_last - now) & 0xFFFF;
  clock_last = now;
  return clock_sum;
}

static void beat(void)
{
  timer_ack_irq();
  ++beats;
}

static void clock_free(void)
{
  timer_stop();
  timer_init();
  timer_set_period(0xFFFF);
  timer_start(0);
}

static void ticking(int period)
{
  irq_level_disable(LVL_TIMER);
  timer_init();
  irq_set_handler(LVL_TIMER, beat);
  timer_set_period(period);
  beats = 0;
  irq_level_enable(LVL_TIMER);
  timer_start(1);
}

void noise(int on)
{
  if (on) {
    noisy = 1;
    ticking(204);
  } else if (noisy) {
    irq_level_disable(LVL_TIMER);
    noisy = 0;
    clock_free();
  }
}

/* ---- 7up ---- */
#define PORT(chip) (0x400 + (chip) * 0x100)
static void vdc(int chip, int reg, u32 v)
{
  out16(PORT(chip), reg);
  out16(PORT(chip) + 4, v);
}
static u32 flags_of(int chip) { return in16(PORT(chip)); }
static void put_at(int chip, u32 at) { vdc(chip, VDC_REG_MAWR, at); out16(PORT(chip), 2); }
static void get_at(int chip, u32 at) { vdc(chip, VDC_REG_MARR, at); out16(PORT(chip), 2); }
static u32 get(int chip) { return in16(PORT(chip) + 4); }
static void put(int chip, u32 v) { out16(PORT(chip) + 4, v); }
static u32 mix(u32 sum, u32 v) { return ((sum << 5 | sum >> 27) ^ v) * 0x9E3779B1u; }

/* 7up-B gives the VBlank interrupt, in the way of ui_7upb_setup. */
static void setup_b(void)
{
  irq_level_disable(LVL_7UPB);
  irq_set_raw_handler(LVL_7UPB, stop_vblank);
  for (int reg = VDC_REG_DVSSR; reg >= VDC_REG_CR; --reg)
    if (reg != VDC_REG_LENR)	/* asks for a copy */
      vdc(1, reg, 0);
  vdc(1, VDC_REG_HSR, 0x0202);
  vdc(1, VDC_REG_HDR, 0x041F);
  vdc(1, VDC_REG_VPR, 0x0F02);
  vdc(1, VDC_REG_VCR, 0x00EF);
  vdc(1, VDC_REG_CR, VDC_CR_IRQ_VC);
  flags_of(1);
  irq_level_enable(LVL_7UPB);
}

/* 7up-A as for most games */
static void setup_a(void)
{
  irq_level_disable(LVL_7UPA);
  vdc(0, VDC_REG_CR, 0);
  for (int reg = VDC_REG_DVSSR; reg >= VDC_REG_CR; --reg)
    if (reg != VDC_REG_LENR)	/* asks for a copy */
      vdc(0, reg, 0);
  vdc(0, VDC_REG_MWR, 0x10);
  vdc(0, VDC_REG_HSR, 0x0202);
  vdc(0, VDC_REG_HDR, 0x041F);
  vdc(0, VDC_REG_VPR, 0x1102);
  vdc(0, VDC_REG_VDR, 0x00EF);
  vdc(0, VDC_REG_VCR, 0x0002);
  flags_of(0);
}

/* 7up-B with the same picture as A, without interrupts, for the tests that run on both */
static void take(int chip)
{
  setup_a();
  if (chip) {
    irq_level_disable(LVL_7UPB);
    vdc(1, VDC_REG_MWR, 0x10);
    vdc(1, VDC_REG_VPR, 0x1102);
    vdc(1, VDC_REG_VDR, 0x00EF);
    vdc(1, VDC_REG_VCR, 0x0002);
    vdc(1, VDC_REG_CR, 0);
    flags_of(1);
  }
}

static void wait_line(u32 line)
{
  for (u32 n = 200000; n && tetsu_get_raster() == line; --n)
    ;
  for (u32 n = 200000; n && tetsu_get_raster() != line; --n)
    ;
}

/* The line of the TETSU when this bit of the status comes, or 0xFFFF */
static u32 line_of(int chip, u32 bit)
{
  clock_start();
  while (clock_now() < TICKS(40000)) {
    u32 s = flags_of(chip);
    if (s & bit)
      return tetsu_get_raster();
  }
  return 0xFFFF;
}

static u32 v_pattern(int chip)
{
  take(chip);
  put_at(chip, 0);
  for (u32 i = 0; i < 0x8000; ++i)
    put(chip, i * 0x9E37 ^ i >> 3);
  get_at(chip, 0);
  u32 bad = 0;
  for (u32 i = 0; i < 0x8000; ++i)
    bad += get(chip) != ((i * 0x9E37 ^ i >> 3) & 0xFFFF);
  return bad;
}

static u32 v_steps(int chip)
{
  u32 sum = 0;
  take(chip);
  for (int w = 0; w < 4; ++w) {
    vdc(chip, VDC_REG_CR, w << 11);
    put_at(chip, 0x1000 + w);
    for (int i = 0; i < 20; ++i)
      put(chip, w << 8 | i);
    get_at(chip, 0x1000 + w);
    for (int i = 0; i < 20; ++i)
      sum = mix(sum, get(chip));
  }
  vdc(chip, VDC_REG_CR, 0);
  get_at(chip, 0x1000);
  for (int i = 0; i < 0xA00; ++i)
    sum = mix(sum, get(chip));
  return sum;
}

/* Reads and writes in turn, MARR in the middle, and the halves of the ports one at a time */
static u32 v_mixed(int chip)
{
  u32 sum = 0;
  take(chip);
  put_at(chip, 0x2000);
  for (int i = 0; i < 64; ++i)
    put(chip, 0x1100 + i);
  get_at(chip, 0x2000);
  vdc(chip, VDC_REG_MAWR, 0x2008);
  out16(PORT(chip), 2);
  for (int i = 0; i < 8; ++i) {
    sum = mix(sum, get(chip));
    put(chip, 0x2200 + i);
  }
  for (int i = 0; i < 16; ++i)
    sum = mix(sum, get(chip));
  vdc(chip, VDC_REG_MARR, 0x2010);
  vdc(chip, VDC_REG_CR, 1 << 11);
  out16(PORT(chip), 2);
  sum = mix(sum, get(chip));
  sum = mix(sum, get(chip));
  vdc(chip, VDC_REG_CR, 0);
  return sum;
}

static u32 byte_words[4];
static u32 v_bytes(int chip)
{
  u32 sum = 0;
  if (chip > 1)
    return byte_words[chip - 2];
  take(chip);
  put_at(chip, 0x2000);
  for (int i = 0; i < 8; ++i)
    put(chip, 0);
  put_at(chip, 0x2000);
  out8(PORT(chip) + 4, 0x12);
  out8(PORT(chip) + 5, 0x34);
  out8(PORT(chip) + 5, 0x56);
  out8(PORT(chip) + 4, 0x78);
  out8(PORT(chip) + 5, 0x9A);
  get_at(chip, 0x2000);
  u16 w[8];
  for (int i = 0; i < 8; ++i)
    sum = mix(sum, w[i] = get(chip));
  byte_words[0] = w[0] << 16 | w[1];
  byte_words[1] = w[2] << 16 | w[3];
  get_at(chip, 0x2000);
  for (int i = 0; i < 4; ++i) {
    u32 low = in8(PORT(chip) + 4), high = in8(PORT(chip) + 5);
    w[i] = low << 8 | high;
    sum = mix(sum, w[i]);
  }
  byte_words[2] = w[0] << 16 | w[1];
  byte_words[3] = w[2] << 16 | w[3];
  return sum;
}

static u32 v_beyond(int chip)
{
  take(chip);
  put_at(chip, 0);
  put(chip, 0x1234);
  put_at(chip, 0x8000);
  put(chip, 0x5678);
  get_at(chip, 0);
  u32 r = get(chip) << 16;
  get_at(chip, 0x8000);
  return r | get(chip);
}

/* Ticks for 2048 words. arg: chip, 2 reads, 4 on display with BG and sprites, 8 in the VBlank */
static KEEP u32 v_speed(int arg)
{
  int chip = arg & 1, port = PORT(chip) + 4;
  take(chip);
  vdc(chip, VDC_REG_CR, arg & 4 ? 0xC0 : 0);
  field();
  field();
  wait_line(arg & 8 ? 262 : 60);
  int irq = irq_disable();
  if (arg & 2) {
    get_at(chip, 0x4000);
    clock_start();
    for (int i = 0; i < 128; ++i) {
      in16(port); in16(port); in16(port); in16(port);
      in16(port); in16(port); in16(port); in16(port);
    }
  } else {
    put_at(chip, 0x4000);
    clock_start();
    for (int i = 0; i < 128; ++i) {
      out16(port, 0); out16(port, 0); out16(port, 0); out16(port, 0);
      out16(port, 0); out16(port, 0); out16(port, 0); out16(port, 0);
    }
  }
  u32 t = clock_now();
  irq_restore(irq);
  vdc(chip, VDC_REG_CR, 0);
  return t;
}

/* The TETSU line at which the raster interrupt comes */
static u32 v_raster(int arg)
{
  int chip = arg >> 12;
  take(chip);
  vdc(chip, VDC_REG_RCR, arg & 0x3FF);
  vdc(chip, VDC_REG_CR, 0xC4);
  field();
  field();
  wait_line(5);
  flags_of(chip);
  u32 a = line_of(chip, 4);
  u32 b = line_of(chip, 4);
  vdc(chip, VDC_REG_CR, 0);
  return a << 16 | b;
}

static const u16 pictures[][3] = {	/* VPR, VDR, VCR */
  {0x1102, 0xEF, 2}, {0x0F02, 0, 0xEF}, {0x0F02, 0xEF, 4}, {0x0D02, 0xDF, 3}, {0x1702, 0xDF, 0x0C}, {0x1702, 0xC7, 0x20}, {0x0F02, 0xFF, 1}};
static u32 v_blank(int arg)
{
  int chip = arg & 1;
  const u16 *p = pictures[arg >> 1];
  take(chip);
  vdc(chip, VDC_REG_VPR, p[0]);
  vdc(chip, VDC_REG_VDR, p[1]);
  vdc(chip, VDC_REG_VCR, p[2]);
  vdc(chip, VDC_REG_CR, 0xC8);
  clock_start();
  while (clock_now() < TICKS(40000))
    ;
  flags_of(chip);
  u32 a = line_of(chip, 0x20);
  u32 b = line_of(chip, 0x20);
  vdc(chip, VDC_REG_CR, 0);
  return a << 16 | b;
}

/* Which bits come in a field with all the interrupts of CR off, or on? */
static u32 v_flags(int arg)
{
  take(0);
  vdc(0, VDC_REG_RCR, 0x80);
  vdc(0, VDC_REG_DCR, 0x10);
  vdc(0, VDC_REG_CR, arg);
  flags_of(0);
  u32 all = 0;
  clock_start();
  while (clock_now() < TICKS(40000))
    all |= flags_of(0);
  vdc(0, VDC_REG_CR, 0);
  return all;
}

/* RCR written shortly before, on, and after its line */
static u32 v_late_rcr(int before)
{
  u32 r = 0;
  take(0);
  vdc(0, VDC_REG_CR, 0xC4);
  for (int i = 0; i < 4; ++i) {
    vdc(0, VDC_REG_RCR, 0);
    field();
    u32 line = 100 + i;
    wait_line(line - before);
    flags_of(0);
    vdc(0, VDC_REG_RCR, line - 21 + 0x40);
    u32 at = line_of(0, 4);
    r = r << 8 | ((at - line) & 0xFF);
  }
  vdc(0, VDC_REG_CR, 0);
  return r;
}

/* VRAM to VRAM: ticks and what arrived */
static u32 dma_time;
static u32 v_dma(int arg)
{
  int chip = arg & 1, dir = arg >> 1 & 3;
  if (arg & 0x100)
    return dma_time;
  take(chip);
  put_at(chip, 0x1000);
  for (int i = 0; i < 0x1000; ++i)
    put(chip, i * 7);
  vdc(chip, VDC_REG_DCR, 2 | dir << 2);
  vdc(chip, VDC_REG_CR, arg & 8 ? 0xC0 : 0);
  vdc(chip, VDC_REG_SOUR, dir & 1 ? 0x17FF : 0x1000);
  vdc(chip, VDC_REG_DESR, dir & 2 ? 0x1BFF : 0x1400);
  field();
  field();
  wait_line(arg & 8 ? 60 : 5);
  flags_of(chip);
  clock_start();
  /* The picture cancels what does not fit into the VBlank. */
  vdc(chip, VDC_REG_LENR, arg & 8 ? 0x3FF : 0x7FF);
  u32 seen = 0;
  while (clock_now() < TICKS(60000) && !(seen & 0x10))
    seen |= flags_of(chip);
  dma_time = clock_now();
  vdc(chip, VDC_REG_CR, 0);
  vdc(chip, VDC_REG_DCR, 0);
  u32 sum = seen & 0x10;
  get_at(chip, 0x1000);
  for (int i = 0; i < 0x1000; ++i)
    sum = mix(sum, get(chip));
  return sum;
}

/* From the VBlank to the end of the copy of the sprite table. once: asked for by a write to DVSSR */
static u32 v_satb(int arg)
{
  int chip = arg & 1;
  take(chip);
  vdc(chip, VDC_REG_DCR, arg & 2 ? 1 : 0x11);
  vdc(chip, VDC_REG_DVSSR, 0x7F00);
  vdc(chip, VDC_REG_CR, 0xC8);
  line_of(chip, 0x20);
  line_of(chip, 0x20);
  if (arg & 2) {
    vdc(chip, VDC_REG_DVSSR, 0x7F00);
    line_of(chip, 0x20);
  }
  clock_start();
  u32 seen = 0, t;
  while ((t = clock_now()) < TICKS(20000) && !((seen |= flags_of(chip)) & 8))
    ;
  vdc(chip, VDC_REG_DCR, 0);
  vdc(chip, VDC_REG_CR, 0);
  return (seen & 8) << 16 | t;
}

static void sprite(int chip, int n, int x, int y, u32 attr)
{
  put_at(chip, 0x7F00 + n * 4);
  put(chip, y + 64);
  put(chip, x + 32);
  put(chip, 0x4000 >> 5);
  put(chip, attr);
}

static void sprites(int chip)
{
  put_at(chip, 0x7F00);
  for (int i = 0; i < 256; ++i)
    put(chip, 0);
  put_at(chip, 0x4000);
  for (int i = 0; i < 64; ++i)
    put(chip, 0xFFFF);
}

/* Lines where the flags for a collision with sprite 0 and for too many of them come. n sprites on line y */
static u32 v_sprites(int arg)
{
  int chip = arg & 1, n = arg >> 1 & 63, apart = arg >> 8 & 63;
  take(chip);
  sprites(chip);
  for (int i = 0; i < n; ++i)
    sprite(chip, i, i * apart, 50, 0x80);
  vdc(chip, VDC_REG_DCR, 0x10);
  vdc(chip, VDC_REG_DVSSR, 0x7F00);
  vdc(chip, VDC_REG_CR, 0x40 | 3);
  field();
  field();
  field();
  u32 r = 0, first[2] = {0xFFFF, 0xFFFF};
  wait_line(5);
  flags_of(chip);
  clock_start();
  while (clock_now() < TICKS(14000)) {
    u32 s = flags_of(chip);
    if (s & 1 && first[0] == 0xFFFF)
      first[0] = tetsu_get_raster();
    if (s & 2 && first[1] == 0xFFFF)
      first[1] = tetsu_get_raster();
  }
  r = first[0] << 16 | first[1];
  vdc(chip, VDC_REG_CR, 0);
  vdc(chip, VDC_REG_DCR, 0);
  return r;
}

/* Several fields long */
static u32 v_field(int chip)
{
  take(chip);
  vdc(chip, VDC_REG_CR, 0xC8);
  line_of(chip, 0x20);
  line_of(chip, 0x20);
  clock_start();
  for (int i = 0; i < 8; ++i) {
    while (!(flags_of(chip) & 0x20) && clock_now() < 0x100000)
      ;
  }
  u32 t = clock_now();
  vdc(chip, VDC_REG_CR, 0);
  return t;
}

/* ---- TETSU ---- */
static u32 e_palette(int first)
{
  u16 was[512];
  u32 bad = 0;
  field();
  out16(0x300, 1);
  out16(0x304, 0);
  out16(0x300, 2);
  /* Reading and writing go on by one. */
  out16(0x300, 3);
  for (int i = 0; i < 512; ++i)
    was[i] = in16(0x304);
  out16(0x300, 1);
  out16(0x304, 0);
  out16(0x300, 2);
  for (int i = 0; i < 512; ++i)
    out16(0x304, i * 0x1357);
  out16(0x300, 1);
  out16(0x304, 0);
  out16(0x300, 3);
  for (int i = 0; i < 512; ++i)
    bad += in16(0x304) != ((i * 0x1357) & 0xFFFF);
  out16(0x300, 1);
  out16(0x304, 0);
  out16(0x300, 2);
  for (int i = 0; i < 512; ++i)
    out16(0x304, was[i]);
  ui_text();
  return bad;
}

static u32 e_lines(int arg)
{
  u32 most = 0, least = 999, seen = 0, last = 999, order = 0;
  clock_start();
  while (clock_now() < TICKS(70000)) {
    u32 v = tetsu_get_raster();
    if (v == last)
      continue;
    if (v > most) most = v;
    if (v < least) least = v;
    if (last != 999 && v != last + 1)
      order = last << 16 | v;
    last = v;
    ++seen;
  }
  return arg ? order : most << 16 | least;
}

static u32 e_line_time(int n)
{
  wait_line(20);
  clock_start();
  while (tetsu_get_raster() != 20 + n && clock_now() < 0x10000)
    ;
  return clock_now();
}

static u32 e_status(int arg)
{
  u32 on = 0, off = 0, fields = 0;
  wait_line(100);
  fields = tetsu_get_field();
  field();
  wait_line(100);
  fields = fields << 1 | tetsu_get_field();
  u32 was = in16(0x300) >> 15;
  clock_start();
  while (clock_now() < TICKS(40000)) {
    u32 s = in16(0x300);
    if (s >> 15 != was) {
      was = s >> 15;
      if (was) on = s >> 5 & 0x1FF;
      else off = s >> 5 & 0x1FF;
    }
  }
  return arg ? (fields == 1 || fields == 2) : on << 16 | off;
}

/* ---- timer and interrupts ---- */
static u32 t_rate(int period)
{
  u32 f;
  noisy = 1;
  ticking(period);
  field();
  f = g_fields;
  beats = 0;
  while (g_fields - f < 30)
    ;
  u32 n = beats;
  irq_level_disable(LVL_TIMER);
  noisy = 0;
  clock_free();
  return n;
}

static u32 t_counter(int arg)
{
  timer_stop();
  timer_init();
  timer_set_period(100);
  timer_start(0);
  u32 most = 0, zero = 0;
  for (int i = 0; i < 4000; ++i) {
    u32 v = timer_read_counter();
    if (v > most) most = v;
    zero |= !v;
  }
  u32 sum = most << 1 | zero;
  u32 c = timer_read_control();
  timer_stop();
  u32 a = timer_read_counter();
  for (volatile int i = 0; i < 100; ++i)
    ;
  a = a == timer_read_counter();
  clock_free();
  return arg ? c << 4 | a : sum;
}

/* Requests while they are masked, and after the acknowledge */
static u32 i_pending(int arg)
{
  u32 r;
  irq_level_disable(LVL_TIMER);
  noisy = 1;
  timer_init();
  irq_set_handler(LVL_TIMER, beat);
  timer_set_period(50);
  beats = 0;
  timer_start(1);
  field();
  r = in16(0xE00) & 0xFF;
  timer_ack_irq();
  timer_stop();
  timer_ack_irq();
  r = r << 8 | (in16(0xE00) & 0xFF);
  irq_level_enable(LVL_TIMER);
  field();
  r = r << 8 | beats;
  irq_level_disable(LVL_TIMER);
  noisy = 0;
  clock_free();
  return r;
}

/* The raster interrupt of 7up-A: how late in its line the handler runs */
static volatile u32 a_count, a_line, a_time;
static void a_handler(void)
{
  u32 s = flags_of(0);
  if (s & 4) {
    ++a_count;
    a_line = tetsu_get_raster();
    a_time = timer_read_counter();
  }
}

static u32 i_raster(int arg)
{
  take(0);
  a_count = 0;
  vdc(0, VDC_REG_RCR, 0x40 + 100);
  irq_set_handler(LVL_7UPA, a_handler);
  vdc(0, VDC_REG_CR, 0xC4);
  field();
  field();
  irq_level_enable(LVL_7UPA);
  field();
  a_count = 0;
  for (int i = 0; i < 10; ++i)
    field();
  u32 n = a_count;
  irq_level_disable(LVL_7UPA);
  vdc(0, VDC_REG_CR, 0);
  return n << 16 | a_line;
}

/* ---- CPU ---- */
static u16 code[1024] __attribute__((aligned(1024)));
/* Code that changes, with the parts of the cache cleared that hold it, as the translator does */
static u32 bad_at, bad_version;	/* how many for each place in a line, and with each change, 8 bits each */
static KEEP u32 c_changed(int entries)
{
  u32 bad = 0;
  if (entries < 0)
    return entries == -1 ? bad_at : bad_version;
  bad_at = bad_version = 0;
  int irq = irq_disable();
  /* Old code from the cache may have no return at its end. Whatever runs on finds one here. */
  for (int i = 0; i < 1024; ++i)
    code[i] = 0x181F;
  __asm__ volatile ("ldsr %0, chcw" : : "r"(0x8003));
  for (int at = 0; at < 1000; at += 7) {
    u16 *p = code + at;
    for (int v = 0; v < 3; ++v) {
      for (int i = 0; i < 8; ++i)
        p[i] = 0x4540 + v;	/* add v, r10 */
      p[8] = 0x181F;	/* jmp [lp] */
      u32 from = (u32)p >> 3 & 127;
      __asm__ volatile ("ldsr %0, chcw" : : "r"(from << 20 | entries << 8 | 3));
      register u32 r10 __asm__("r10") = 0;
      __asm__ volatile ("jal .+4\n\tadd 4, lp\n\tjmp [%1]" : "+r"(r10) : "r"(p) : "r31", "r30", "memory");
      if (r10 != v * 8) {
        ++bad;
        bad_at += 1 << (at & 3) * 8;
        bad_version += 1 << v * 8;
      }
    }
    for (int i = 0; i < 8; ++i)
      p[i] = 0x181F;
  }
  __asm__ volatile ("ldsr %0, chcw" : : "r"(128 << 8 | 3));
  irq_restore(irq);
  return bad;
}

/* Which of 8 lines have new code after 1, 2, 3 and 4 entries from there on are cleared, a bit each: 0F070301 if it does as told */
static KEEP u32 c_entries(int entry)
{
  u32 result = 0;
  int irq = irq_disable();
  for (int count = 1; count <= 4; ++count)
    for (int v = 1; v <= 2; ++v) {
      u32 new = 0;
      for (int i = 0; i < 8; ++i) {
        u16 *p = code + entry * 4 + i * 4;
        p[0] = 0x4140 + v;	/* mov v, r10 */
        p[1] = 0x181F;	/* jmp [lp] */
        p[2] = p[3] = 0;
      }
      if (v == 1) __asm__ volatile ("ldsr %0, chcw" : : "r"(0x8003));
      else __asm__ volatile ("ldsr %0, chcw" : : "r"(entry << 20 | count << 8 | 3));
      /* From the last to the first, as a miss also reads the words behind it */
      for (int i = 7; i >= 0; --i) {
        register u32 r10 __asm__("r10") = 0;
        __asm__ volatile ("jal .+4\n\tadd 4, lp\n\tjmp [%1]" : "+r"(r10) : "r"(code + entry * 4 + i * 4) : "r31", "r30", "memory");
        new |= (r10 == v) << i;
      }
      if (v == 2) result |= new << (count - 1) * 8;
    }
  __asm__ volatile ("ldsr %0, chcw" : : "r"(0x8003));
  irq_restore(irq);
  return result;
}

/* Which entries of the cache three writes to CHCW clear. ZFighter 3D works on a console, but in pcfxemu only if its FFFF8001 clears
 * all, where the manual says that nothing is cleared from an entry past 127 on. It turns the cache off before that and on after it,
 * so any of the three could be what does it. 64 entries at a time hold a routine each. The code that runs them is copied to
 * where the other 64 are, as it must not replace what it looks at.
 * r6 routines, r7 the first version of one, r8 the three values, r9 where the 64 results go, a byte each */
extern const u32 chcw_probe[], chcw_probe_end[];
__asm__ (
"	.section .text\n"
"	.balign	4\n"
"	.global	_chcw_probe, _chcw_probe_end\n"
"_chcw_probe:\n"
"	mov	lp, r19\n"
"	ori	0x8003, r0, r12\n"
"	ldsr	r12, chcw\n"
"	jal	3f\n"
"	movea	504, r6, r14\n"
"1:	jal	2f\n"			/* the old ones into the cache, the first at the end */
"	add	-8, r14\n"
"	cmp	r6, r14\n"
"	bnl	1b\n"
"	add	1, r7\n"
"	jal	3f\n"
"	ld.w	0[r8], r15\n"
"	ld.w	4[r8], r16\n"
"	ld.w	8[r8], r17\n"
"	ldsr	r15, chcw\n"
"	ldsr	r16, chcw\n"
"	ldsr	r17, chcw\n"
"	mov	r6, r14\n"		/* the first now, as a miss of the last may read on into its entry */
"	jal	2f\n"
"	st.b	r10, 0[r9]\n"
"	movea	504, r6, r14\n"		/* then down from the last, as a miss also reads the words behind it */
"	movea	63, r9, r15\n"
"4:	jal	2f\n"
"	st.b	r10, 0[r15]\n"
"	add	-1, r15\n"
"	add	-8, r14\n"
"	cmp	r6, r14\n"
"	bne	4b\n"
"	jmp	[r19]\n"
"2:	jmp	[r14]\n"		/* it returns to the caller of this */
"3:	movea	504, r6, r14\n"		/* write the routines */
"5:	st.w	r7, 0[r14]\n"
"	add	-8, r14\n"
"	cmp	r6, r14\n"
"	bnl	5b\n"
"	jmp	[lp]\n"
"	.balign	4\n"
"_chcw_probe_end:\n"
"	.previous\n");

/* The first entry with new code, the last, and how many: 007F0080 all, FFFF0000 none */
static KEEP u32 c_chcw(int which)
{
  static const u32 values[][3] = {
    {2, 2, 2}, {2, 0x00008003, 2}, {0, 0xFFFF8001, 2}, {0, 2, 2}, {2, 0xFFFF8001, 2}, {2, 0xFFFF8003, 2},
    {2, 0x08008003, 2}, {2, 0xFFF00103, 2}, {2, 0x08200403, 2}, {2, 0x000FFF03, 2},
  };
  u32 first = 0xFF, last = 0xFF, count = 0;
  int irq = irq_disable();
  for (int half = 0; half < 2; ++half) {
    static u8 got[64];
    u32 *routines = (u32*)code + half * 128, *probe = (u32*)code + 256 + !half * 128 + 32;
    for (int i = 0; i < 512; ++i)
      ((u32*)code)[i] = 0x181F181F;	/* jmp [lp] */
    for (int i = 0; i < chcw_probe_end - chcw_probe; ++i)
      probe[i] = chcw_probe[i];
    __asm__ volatile ("ldsr %0, chcw" : : "r"(0x8003) : "memory");
    /* mov 1, r10; jmp [lp]. The second version has a 2. */
    ((void (*)(u32*, u32, const u32*, u8*))probe)(routines, 0x181F4141, values[which], got);
    for (int i = 0; i < 64; ++i)
      if (((volatile u8*)got)[i] == 2) {
        last = half * 64 + i;
        if (!count++) first = last;
      }
  }
  __asm__ volatile ("ldsr %0, chcw" : : "r"(0x8003));
  irq_restore(irq);
  return first << 24 | last << 16 | count;
}

/* NMIs in 2 million loads, most of them from addresses that are not multiples of the size. arg: 1 halfwords, 2 with stores to
 * another page of the DRAM between them, 4 with the timer, 8 aligned */
static u32 far_words[2048];
static KEEP u32 n_loads(int arg)
{
  u32 from = LOW32(LOW_NMI), a = (u32)&far_words[16] + (arg & 8 ? 0 : 1), b = (u32)&far_words[1040];
  noise(arg & 4);
  for (int i = 0; i < 250; ++i) {
    ++g_alive;
    for (int n = 0; n < 1000; ++n)
      if (arg & 1)
        __asm__ volatile ("ld.h 0[%0], r10\n\tld.h 4[%0], r11\n\tld.h 8[%0], r10\n\tld.h 12[%0], r11\n\t"
                          "ld.h 16[%0], r10\n\tld.h 20[%0], r11\n\tld.h 24[%0], r10\n\tld.h 28[%0], r11" : : "r"(a) : "r10", "r11");
      else if (arg & 2)
        __asm__ volatile ("ld.w 0[%0], r10\n\tst.b r10, 0[%1]\n\tld.w 4[%0], r11\n\tst.b r11, 1[%1]\n\tld.w 8[%0], r10\n\t"
                          "ld.b 2[%1], r11\n\tld.w 12[%0], r11\n\tst.b r11, 3[%1]\n\tld.w 16[%0], r10\n\tld.w 20[%0], r11\n\t"
                          "ld.w 24[%0], r10\n\tld.w 28[%0], r11" : : "r"(a), "r"(b) : "r10", "r11", "memory");
      else
        __asm__ volatile ("ld.w 0[%0], r10\n\tld.w 4[%0], r11\n\tld.w 8[%0], r10\n\tld.w 12[%0], r11\n\t"
                          "ld.w 16[%0], r10\n\tld.w 20[%0], r11\n\tld.w 24[%0], r10\n\tld.w 28[%0], r11" : : "r"(a) : "r10", "r11");
  }
  noise(0);
  return LOW32(LOW_NMI) - from;
}

/* NMIs in 250000 rounds with loads as the translated code makes them, far apart. N01 to N04 had one in 10 to 13 loads, but games ran
 * for minutes until the first. arg: 0 the lookup of a page alone, 1 to 3 bytes off; 4 the three loads of STORE_PROTECTED, see
 * rt.S; 5 the lookup right after a store; 6 two in a row */
static KEEP u32 n_single(int arg)
{
  u32 from = LOW32(LOW_NMI), base = (u32)&far_words[16], a = base + (arg < 4 ? arg : 1), b = (u32)&far_words[1040];
  for (int i = 0; i < 250; ++i) {
    ++g_alive;
    for (int n = 0; n < 1000; ++n) {
      if (arg == 4)
        __asm__ volatile ("ld.w 0[%0], r11\n\tsar 3, r10\n\tadd r11, r10\n\tcmp 0, r11\n\tld.w 16[%0], r11\n\tbe .+2\n\t"
                          "ld.w 32[%0], r11\n\tshr r12, r11" : : "r"(a) : "r10", "r11", "r12", "cc");
      else if (arg == 5)
        __asm__ volatile ("st.b r0, 0[%1]\n\tld.w 0[%0], r11" : : "r"(a), "r"(b) : "r11", "memory");
      else if (arg == 6)
        __asm__ volatile ("ld.w 0[%0], r11\n\tld.w 4[%0], r11" : : "r"(a) : "r11");
      else
        __asm__ volatile ("ld.w 0[%0], r11" : : "r"(a) : "r11");
      __asm__ volatile ("mov r0, r10\n\tadd 1, r10\n\tadd 1, r10\n\tadd 1, r10\n\tadd 1, r10\n\tadd 1, r10\n\tadd 1, r10\n\tadd 1, r10" : : : "r10", "cc");
    }
  }
  return LOW32(LOW_NMI) - from;
}

static volatile u32 word[4];
#define TIMES(n, asm_text) do { clock_start(); for (int i = 0; i < n; ++i) __asm__ volatile (asm_text : : "r"(word), "r"(3) : "r10", "r11", "r30", "cc", "memory"); t = clock_now(); } while (0)
static KEEP u32 c_speed(int what)
{
  u32 t = 0;
  field();
  int irq = irq_disable();
  switch (what) {
  case 0: TIMES(4000, "nop\n\tnop\n\tnop\n\tnop"); break;
  case 1: TIMES(4000, "ld.w 0[%0], r10\n\tadd r10, r11"); break;
  case 2: TIMES(4000, "st.w r10, 0[%0]\n\tst.w r10, 4[%0]\n\tst.w r10, 8[%0]"); break;
  case 3: TIMES(2000, "mov %1, r10\n\tdiv %1, r10"); break;
  case 4: TIMES(4000, "mov %1, r10\n\tmul %1, r10"); break;
  case 5: TIMES(4000, "in.h 0x400[r0], r10"); break;
  case 6: TIMES(4000, "in.h 0x300[r0], r10"); break;
  case 7: TIMES(4000, "in.h 0x602[r0], r10"); break;
  case 8: TIMES(4000, "out.h r0, 0x500[r0]"); break;
  case 9: __asm__ volatile ("ldsr r0, chcw"); TIMES(2000, "nop\n\tnop\n\tnop\n\tnop"); __asm__ volatile ("ldsr %0, chcw" : : "r"(128 << 8 | 3)); break;
  }
  irq_restore(irq);
  return t;
}

/* ---- KING ---- */
static void king(u32 reg, u32 v)
{
  int irq = irq_disable();
  out16(0x600, reg);
  out32(0x604, v);
  irq_restore(irq);
}

static u32 k_pattern(int noise_too)
{
  u32 bad = 0;
  noise(noise_too);
  for (u32 page = 0; page < 2; ++page) {
    u32 at = page << 31 | 0x8000;
    king_set_kram_write(at, 1);
    for (u32 i = 0; i < 0x8000; ++i)
      king_kram_write(i * 0x2F35 + page);
    king_set_kram_read(at, 1);
    for (u32 i = 0; i < 0x8000; ++i)
      bad += king_kram_read() != ((i * 0x2F35 + page) & 0xFFFF);
  }
  noise(0);
  return bad;
}

static KEEP u32 k_speed(int reading)
{
  wait_line(20);
  int irq = irq_disable();
  if (reading) king_set_kram_read(0x8000, 1);
  else king_set_kram_write(0x8000, 1);
  clock_start();
  for (int i = 0; i < 2048; ++i)
    if (reading) king_kram_read();
    else king_kram_write(0);
  u32 t = clock_now();
  irq_restore(irq);
  return t;
}

/* ADPCM: 1024 words. Ticks until the flags for the half and the end */
static u32 pcm_half, pcm_end;
static u32 k_adpcm(int arg)
{
  if (arg == 1) return pcm_half;
  if (arg == 2) return pcm_end;
  king_set_kram_write(0x20000, 1);
  for (int i = 0; i < 1024; ++i)
    king_kram_write(0x8080);
  adpcm_set_control(1, 1, 0, 1, 1);
  adpcm_set_volume(0, 0, 0);
  king(0x51, 0);
  king(0x58, 0x20000 >> 8);
  king(0x59, 0x20000 + 1023);
  king(0x5a, (0x20000 + 512) >> 6);
  out16(0x600, 0x53);
  in16(0x604);
  adpcm_set_control(1, 1, 0, 0, 1);
  king(0x50, 1 | 1 << 2);
  pcm_half = pcm_end = 0;
  u32 seen = 0;
  clock_start();
  while (clock_now() < TICKS(500000) && !pcm_end) {
    int irq = irq_disable();
    out16(0x600, 0x53);
    u32 s = in16(0x604);
    irq_restore(irq);
    seen |= s;
    if (s & 2 && !pcm_half) pcm_half = clock_now();
    if (s & 1) pcm_end = clock_now();
  }
  king(0x50, 0);
  king(0x51, 0);
  return seen;
}

const struct test chip_tests[] = {
  {"A01", "VRAM", v_pattern, 0, 0},
  {"A02", "steps", v_steps, 0, 0},
  {"A03", "in turn", v_mixed, 0, 0},
  {"A04", "bytes", v_bytes, 0, 0},
  {"A05", "$8000", v_beyond, 0, 0},
  {"A43", "written", v_bytes, 2, 0},
  {"A44", "written", v_bytes, 3, 0},
  {"A45", "read", v_bytes, 4, 0},
  {"A46", "read", v_bytes, 5, 0},
  {"A06", "wr off", v_speed, 0, 5},
  {"A07", "wr display", v_speed, 4, 5},
  {"A08", "wr VBlank", v_speed, 12, 5},
  {"A09", "rd off", v_speed, 2, 5},
  {"A10", "rd display", v_speed, 6, 5},
  {"A11", "rd VBlank", v_speed, 14, 5},
  {"A12", "RCR 40", v_raster, 0x40, LINES},
  {"A13", "RCR 41", v_raster, 0x41, LINES},
  {"A14", "RCR A0", v_raster, 0xA0, LINES},
  {"A15", "RCR 12F", v_raster, 0x12F, LINES},
  {"A16", "RCR 140", v_raster, 0x140, LINES},
  {"A17", "RCR 3F", v_raster, 0x3F, LINES},
  {"A18", "VBlank 0", v_blank, 0, LINES},
  {"A19", "VBlank 1", v_blank, 2, LINES},
  {"A20", "VBlank 2", v_blank, 4, LINES},
  {"A21", "VBlank 3", v_blank, 6, LINES},
  {"A22", "VBlank 4", v_blank, 8, LINES},
  {"A23", "VBlank 5", v_blank, 10, LINES},
  {"A24", "VBlank 6", v_blank, 12, LINES},
  {"A25", "flags off", v_flags, 0xC0, 0},
  {"A26", "flags on", v_flags, 0xCF, 0},
  {"A27", "RCR 2 bef.", v_late_rcr, 2, BYTES},
  {"A28", "RCR 1 bef.", v_late_rcr, 1, BYTES},
  {"A29", "RCR same", v_late_rcr, 0, BYTES},
  {"A30", "DMA + +", v_dma, 0, 0},
  {"A31", "its ticks", v_dma, 0x100, 5},
  {"A32", "DMA - +", v_dma, 2, 0},
  {"A33", "DMA + -", v_dma, 4, 0},
  {"A34", "DMA - -", v_dma, 6, 0},
  {"A35", "DMA displ.", v_dma, 8, 0},
  {"A36", "its ticks", v_dma, 0x100, 5},
  {"A37", "SATB auto", v_satb, 0, 5},
  {"A38", "SATB once", v_satb, 2, 5},
  {"A39", "collision", v_sprites, 2 << 1 | 8 << 8, LINES},
  {"A40", "16 sprites", v_sprites, 16 << 1 | 15 << 8, LINES},
  {"A41", "17 sprites", v_sprites, 17 << 1 | 14 << 8, LINES},
  {"A42", "8 fields", v_field, 0, 10},
  {"B01", "VRAM", v_pattern, 1, 0},
  {"B02", "steps", v_steps, 1, 0},
  {"B03", "in turn", v_mixed, 1, 0},
  {"B04", "bytes", v_bytes, 1, 0},
  {"B05", "$8000", v_beyond, 1, 0},
  {"B12", "RCR 40", v_raster, 0x1040, LINES},
  {"B14", "RCR A0", v_raster, 0x10A0, LINES},
  {"B18", "VBlank 0", v_blank, 1, LINES},
  {"B19", "VBlank 1", v_blank, 3, LINES},
  {"B30", "DMA + +", v_dma, 1, 0},
  {"B31", "its ticks", v_dma, 0x100, 5},
  {"B37", "SATB auto", v_satb, 1, 5},
  {"B39", "collision", v_sprites, 1 | 2 << 1 | 8 << 8, LINES},
  {"B41", "17 sprites", v_sprites, 1 | 17 << 1 | 14 << 8, LINES},
  {"E01", "palette", e_palette, 0, 0},
  {"E02", "lines", e_lines, 0, 0},
  {"E03", "last,first", e_lines, 1, 0},
  {"E04", "100 lines", e_line_time, 100, 7},
  {"E05", "display", e_status, 0, 0},
  {"E06", "fields", e_status, 1, 0},
  {"T01", "period 204", t_rate, 204, 7},
  {"T02", "period 50", t_rate, 50, 7},
  {"T03", "counter", t_counter, 0, 0},
  {"T04", "control", t_counter, 1, 0},
  {"I01", "masked", i_pending, 0, 0},
  {"I02", "raster", i_raster, 0, 0},
  {"C01", "changed, 3", c_changed, 3, 0},
  {"C14", "place", c_changed, -1, 0},
  {"C15", "version", c_changed, -2, 0},
  {"C02", "changed,128", c_changed, 128, 0},
  {"C16", "place", c_changed, -1, 0},
  {"C17", "version", c_changed, -2, 0},
  {"C18", "clear 16", c_entries, 16, 0},
  {"C19", "clear 125", c_entries, 125, 0},
  {"C20", "no clear", c_chcw, 0, 0},
  {"C21", "all", c_chcw, 1, 0},
  {"C22", "ZFighter", c_chcw, 2, 0},
  {"C23", "off, on", c_chcw, 3, 0},
  {"C24", "FFFF8001", c_chcw, 4, 0},
  {"C25", "FFFF8003", c_chcw, 5, 0},
  {"C26", "from 128", c_chcw, 6, 0},
  {"C27", "4095, 1", c_chcw, 7, 0},
  {"C28", "130, 4", c_chcw, 8, 0},
  {"C29", "0, 4095", c_chcw, 9, 0},
  {"C03", "nop", c_speed, 0, 6},
  {"C04", "load", c_speed, 1, 6},
  {"C05", "store", c_speed, 2, 6},
  {"C06", "div", c_speed, 3, 6},
  {"C07", "mul", c_speed, 4, 6},
  {"C08", "in 400", c_speed, 5, 6},
  {"C09", "in 300", c_speed, 6, 6},
  {"C10", "in 602", c_speed, 7, 6},
  {"C11", "out 500", c_speed, 8, 6},
  {"C12", "no cache", c_speed, 9, 6},
  {"N01", "NMI ld.w", n_loads, 0, 0},
  {"N02", "NMI ld.h", n_loads, 1, 0},
  {"N03", "2 pages", n_loads, 2, 0},
  {"N04", "with timer", n_loads, 6, 0},
  {"N05", "aligned", n_loads, 14, 0},
  {"N06", "one, by 1", n_single, 1, 0},
  {"N07", "one, by 2", n_single, 2, 0},
  {"N08", "one, by 3", n_single, 3, 0},
  {"N09", "as rt_stx", n_single, 4, 0},
  {"N10", "after st.b", n_single, 5, 0},
  {"N11", "two", n_single, 6, 0},
  {"N12", "one, by 0", n_single, 0, 0},
  {"K01", "KRAM", k_pattern, 0, 0},
  {"K02", "with timer", k_pattern, 1, 0},
  {"K03", "write", k_speed, 0, 5},
  {"K04", "read", k_speed, 1, 5},
  {"K05", "ADPCM", k_adpcm, 0, 0},
  {"K06", "to half", k_adpcm, 1, 6},
  {"K07", "to end", k_adpcm, 2, 6},
};
const int chip_count = sizeof(chip_tests) / sizeof(chip_tests[0]);

/* ---- pictures ---- */
static volatile u8 split;
static const s8 wave[32] = {0, 2, 3, 4, 6, 7, 7, 8, 8, 8, 7, 7, 6, 4, 3, 2, 0, -2, -3, -4, -6, -7, -7, -8, -8, -8, -7, -7, -6, -4, -3, -2};
static void wave_handler(void)
{
  if (flags_of(0) & 4) {
    u32 line = ++split;
    vdc(0, VDC_REG_BXR, wave[line & 31]);
    vdc(0, VDC_REG_RCR, 0x40 + 40 + line * 2 < 0x40 + 200 ? 0x40 + 40 + line * 2 : 0x40 + 40);
    if (40 + line * 2 >= 200)
      split = 0;
  }
}

static void pictures_page(char *name, int waves, int behind)
{
  setup_a();
  sprites(0);
  /* Tiles: 0 empty, 1 a frame, 2 stripes */
  put_at(0, 0x1000);
  for (int i = 0; i < 16; ++i) put(0, 0);
  for (int i = 0; i < 8; ++i) put(0, i == 0 || i == 7 ? 0xFF : 0x81);
  for (int i = 0; i < 8; ++i) put(0, 0);
  for (int i = 0; i < 8; ++i) put(0, 0xAA00 | (i & 1 ? 0x55 : 0xAA));
  for (int i = 0; i < 8; ++i) put(0, 0);
  put_at(0, 0);
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 64; ++x)
      put(0, (y < 3 ? 0x100 : (x + y) & 3 ? 0x101 : 0x102) | (y >> 2) << 12);
  for (int i = 1; i < 128; ++i)
    tetsu_set_palette(i, 0x4000 + (i >> 4) * 0x1800 + (i & 15) * 0x37);
  tetsu_set_palette(256 + 16 + 15, 0xC4C4);
  tetsu_set_palette(256 + 32 + 15, 0xA0F4);
  /* 20 on a line, of which 16 show; sizes; the edges; behind the background */
  for (int i = 0; i < 20; ++i) sprite(0, i, 4 + i * 12, 50, 1 | 0x80);
  sprite(0, 20, -8, 90, 1 | 0x80);
  sprite(0, 21, 248, 90, 1 | 0x80);
  sprite(0, 22, 100, 90, 2 | (behind ? 0 : 0x80));
  sprite(0, 23, 108, 96, 1 | 0x80);
  sprite(0, 24, 40, 230, 1 | 0x80);
  sprite(0, 25, 80, 23, 1 | 0x80);
  vdc(0, VDC_REG_DCR, 0x10);
  vdc(0, VDC_REG_DVSSR, 0x7F00);
  split = 0;
  vdc(0, VDC_REG_RCR, 0x40 + 40);
  irq_set_handler(LVL_7UPA, wave_handler);
  vdc(0, VDC_REG_CR, 0xC0 | (waves ? 4 : 0));
  if (waves) irq_level_enable(LVL_7UPA);
  clear();
  ink = 1;
  printstr(name, 0, 8, 0);
  pressed();
  for (int i = 0; i < 300 && !(pressed() & BUTTON_I); ++i)
    field();
  irq_level_disable(LVL_7UPA);
  setup_a();
}

static void show_pictures(void)
{
  g_test = 0xF1;
  pictures_page("P1 still", 0, 0);
  g_test = 0xF2;
  pictures_page("P2 waves, 1 sprite behind", 1, 1);
}

/* ---- running them ---- */
#define ROWS 22
volatile u32 g_results[sizeof(ref) / sizeof(ref[0])];
volatile u32 g_done;	/* for tests/hwtest.py: how many of them there are, once they all ran */
static u32 differ;

static void show(const struct test *t, int row, u32 v, u32 expected)
{
  u32 off = v > expected ? v - expected : expected - v;
  int good = v == expected || (t->slack && off <= (expected >> t->slack) + 2);
  if (t->slack == LINES)	/* The flag comes near the end of a line of the TETSU. */
    good = (u32)((v >> 16) - (expected >> 16) + 1) <= 2 && (u32)((v & 0xFFFF) - (expected & 0xFFFF) + 1) <= 2;
  if (t->slack == BYTES) {
    good = 1;
    for (int i = 0; i < 32; i += 8)
      good &= (u8)((v >> i) - (expected >> i) + 1) <= 2;
  }
  if (!good) ++differ;
  ink = good ? 1 : 3;
  printstr((char*)t->id, 0, 26 + row * 9, 0);
  printstr(t->name, 4, 26 + row * 9, 0);
  printhex(v, 8, 15, 26 + row * 9);
  ink = 1;
  printhex(expected, 8, 24, 26 + row * 9);
}

/* On a console the VBlank interrupt was gone after the chip tests. Find out after which one, and how. */
static volatile struct { u32 test, psw, ports; } dead;
static void look_for_interrupts(void)
{
  u32 f = g_fields;
  field();
  if (g_fields != f)
    return;
  if (!dead.test) {
    __asm__ volatile ("stsr psw, %0" : "=r"(dead.psw));
    dead.test = g_test;
    dead.ports = (in16(0xE40) & 0xFF) << 8 | (in16(0xE00) & 0xFF);
  }
  irq_set_level(8);
  irq_enable();
}

static void run(const struct test *t, int first, int count, int base, char *title)
{
  for (int i = first; i < count; ++i) {
    int row = (i - first) % ROWS;
    if (!row) {
      if (i != first)
        for (int n = 0; n < 240 && !(pressed() & BUTTON_I); ++n)
          field();
      clear();
      ink = 1;
      printstr(title, 0, 8, 0);
      printstr("here     pcfxemu", 15, 16, 0);
    }
    g_test = base << 8 | (t[i].id[1] - '0') << 4 | (t[i].id[2] - '0');
    printstr((char*)t[i].id, 0, 26 + row * 9, 0);
    u32 v = t[i].run(t[i].arg);
    int at = i + (t == drive_tests ? chip_count : 0);
    setup_a();
    setup_b();
    look_for_interrupts();
    g_results[at] = v;
    show(&t[i], row, v, ref[at]);
    ++g_alive;
  }
  for (int n = 0; n < 600 && !(pressed() & BUTTON_I); ++n)
    field();
}

static void start_screen(void)
{
  clear();
  ink = 1;
  printstr("PC-FX HARDWARE TESTS", 6, 16, 0);
  printstr(REVISION, 4, 32, 0);
  printstr("I    Everything", 4, 64, 0);
  printstr("II   Chips and pictures", 4, 80, 0);
  printstr("III  Drive: bus and reads", 4, 92, 0);
  printstr("V    Drive: music", 4, 104, 0);
  printstr("VI   Drive: all mixed", 4, 116, 0);
  printstr("IV   The same without an end", 4, 128, 0);
  ink = 2;
  printstr("For the drive, put in a game", 2, 144, 0);
  printstr("disc with music now.", 2, 152, 0);
  printstr("If it stops: hold III, VI and", 2, 176, 0);
  printstr("SELECT for two seconds.", 2, 184, 0);
  printstr("Please film it all.", 2, 200, 0);
  ink = 1;
}

int main(void)
{
  irq_disable();
  irq_set_mask(0xFF);
  irq_set_level(8);
  *(volatile u16*)LOW_KEEP = 1;
  tetsu_init();
  tetsu_set_priorities(4, 5, 6, 3, 2, 1, 0);
  tetsu_set_king_palette(KING_PAL_BASE, KING_PAL_BASE, KING_PAL_BASE, KING_PAL_BASE);
  out16(VCE_BASE, 4);
  out16(VCE_BASE + 4, 0x8000);
  contrlr_pad_init(0);
  for (int i = 0; i < STOP_COMMANDS; ++i)
    for (int k = 0; k < 8; ++k)
      ((volatile u8*)&stop_commands[i])[k] = 0;
  stop_init();
  ui_text();
  vdc_init_5MHz(1);
  vdc_init_5MHz(0);
  setup_a();
  clock_free();
  setup_b();
  out16(VCE_BASE, 0);
  out16(VCE_BASE + 4, in16(VCE_BASE + 4) | 1 << 8 | 1 << 9);
  irq_enable();
  for (;;) {
    u32 b;
    g_test = 0;
    start_screen();
    pressed();
    while (!((b = pressed()) & 63))
      field();
    differ = 0;
    if (b & 3) {
      run(chip_tests, 0, chip_count, 0xC, "Chips");
      show_pictures();
    }
    if (b & (BUTTON_I | BUTTON_III | BUTTON_V | BUTTON_VI)) {
      clear();
      printstr("Looking at the disc...", 0, 8, 0);
      drive_start();
      if (b & (BUTTON_I | BUTTON_III)) run(drive_tests, 0, drive_music, 0xD, "Drive: bus and reads");
      if (b & (BUTTON_I | BUTTON_V)) run(drive_tests, drive_music, drive_mixed, 0xD, "Drive: music");
      if (b & (BUTTON_I | BUTTON_VI)) run(drive_tests, drive_mixed, drive_count, 0xD, "Drive: all mixed");
      drive_log();
    }
    if (b & BUTTON_IV)
      drive_endless();
    else {
      ink = 1;
      printstr("Done. Different:", 0, 208, 0);
      printhex(differ, 4, 17, 208);
      /* All NMIs so far; the test after which there were no interrupts, PSW, mask and requests */
      printstr("NMI       IRQ", 0, 220, 0);
      printhex(LOW32(LOW_NMI), 5, 4, 220);
      printhex(dead.test, 4, 14, 220);
      printhex(dead.psw, 8, 19, 220);
      printhex(dead.ports, 4, 28, 220);
      g_done = chip_count + drive_count;
    }
    pressed();
    while (!(pressed() & BUTTON_I))
      field();
  }
}
