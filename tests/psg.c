/* The sound driver of src/bios/psg.c with random songs on the host.
 *
 * psg-test [songs]             compares with the results of the System Card, below
 * psg-test songs syscard3.pce  runs the driver of the card next to it, and prints its results
 *
 * After each call and each step of the driver, everything written to the PSG and the timer, A
 * and all variables have to be the same.
 */
#include <pcfx/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What the card did in songs 0, 8, 16...: a sum over all that is compared */
static const u32 expected[] = {
#include "psg.inc"
};

#define FXENG_TOP_H_
#define CPUCORE_C 1	/* g_cpu is a variable */
#define PSG_TEST
#define dbgbrk0(...)
#include "../src/cpu/cpu.h"

static struct Machine {
  u8 ram[0x2000], io[8192];
  int writes;
} card, ours, *m;
static u8 songs[2][0x2000], rom[0x40000], maps[8], *g_hwmap[256], *g_mprmap[8];
#define g_cpuram (m->ram)

static void io(u32 reg, u8 v)
{
  if (reg == 0x1402 || reg == 0x1403) return;
  m->io[m->writes++] = reg >> 8;
  m->io[m->writes++] = reg;
  m->io[m->writes++] = v;
}
static u8 *host(u16 a)
{
  int bank = maps[a >> 13];
  return bank == 0xF8 ? m->ram + (a & 0x1FFF) : bank == 0x68 || bank == 0x69 ? songs[bank - 0x68] + (a & 0x1FFF)
    : bank < 32 ? rom + bank * 0x2000 + (a & 0x1FFF) : 0;
}
u8 mem_r8(u16 a) { u8 *p = host(a); return p ? *p : 0xFF; }
u8 mem_fetch8(u16 a) { return mem_r8(a); }
void mem_w8_hw(u32 a, u8 v) { io(a & 0x1FFF, v); }
void mem_w8(u16 a, u8 v)
{
  u8 *p = host(a);
  if (maps[a >> 13] == 0xFF) io(a & 0x1FFF, v);
  else if (p && maps[a >> 13] >= 32) *p = v;
}
void mem_setmpr(int page, int bank) { maps[page] = bank; }
u8 mem_getmpr(int page) { return maps[page]; }
void cpu_irq(int v) { (void)v; }
void cpu_makecall(u16 to)
{
  u16 back = g_cpu.pc - 1;
  cpu_push(back >> 8);
  cpu_push(back);
  g_cpu.pc = to;
}
static void bios_w8(u32 a, u32 v) { io(a & 0x1FFF, v); }

#define s8 signed char
#include "../src/cpu/c/core.c"
#undef s8
#define s8 signed char
#include "../src/bios/psg.c"

static u32 seed;
static u32 rnd(u32 n) { seed = seed * 1103515245 + 12345; return (seed >> 8) % n; }

/* ---- songs ---- */

static u8 *out;
static u16 base;
static void put(u8 v) { songs[out >= songs[1]][(out - songs[0]) & 0x1FFF] = v; ++out; }
static u16 here(void) { return 0x8000 + (out - songs[0]); }
static void put16(u16 v) { put(v); put(v >> 8); }

static u16 subroutine[4];

static void notes(int count, int depth, int is_sub)
{
  while (count--) {
    switch (rnd(44)) {
    case 0: put(0xD0); put(rnd(4) ? 1 + rnd(6) : 0); break;
    case 1: put(0xD1 + rnd(6)); break;
    case 2: put(0xD8); put(0x10 + rnd(192)); put(1 + rnd(20)); put(0xD9); break;
    case 3: put(0xDA); break;
    case 4: if (!is_sub) { put(0xDB); put(rnd(256)); } break;
    case 5: put(0xDC); put(rnd(256)); break;
    case 6: put(0xDD); put(rnd(256)); break;
    case 7: put(0xDE); put(rnd(9)); break;
    case 8: put(0xDF); put(rnd(16) - 8); break;
    case 9: case 10:
      if (depth < 2) {
        put(0xE3);
        put(rnd(4));
        notes(1 + rnd(5), depth + 1, is_sub);
        put(0x10 + rnd(192)); put(1 + rnd(9));
        put(0xE4);
      }
      break;
    case 11: put(0xE5); put(rnd(80)); break;
    case 12: case 13: case 14: put(0xE6); put(rnd(24)); break;
    case 15: put(0xE7); put(rnd(8)); put(0xE8); put(rnd(6)); break;
    case 16: put(0xE9); put(rnd(256)); break;
    case 17: put(0xEA); put(rnd(8)); put(0xEB); put(rnd(6)); break;
    case 18: put(0xEC); put(rnd(8) ? rnd(9) - 4 : rnd(256)); break;
    case 19: put(0xED); put(rnd(2) ? 0 : rnd(256)); put(0xEE); put(rnd(9)); break;
    case 20: if (depth < 3) { put(0xF0); put16(subroutine[rnd(4)]); } break;
    case 21: put(0xF2); put(rnd(4)); break;
    case 22: put(0xF3); put(rnd(2) ? 1 : 0xFF); put(0xF2); put(0); break;
    case 23: put(0xF4); put(rnd(3)); break;
    case 24: put(0xF5); put(rnd(256)); break;
    case 25: put(0xF6); put(rnd(256)); break;
    case 26: put(0xF7); put(rnd(256)); break;
    case 27: put(0xF8); put(rnd(4)); break;
    case 28: put(0xF9 + rnd(5)); break;
    case 29: if (!rnd(6)) { put(0xFE); put(rnd(256)); } break;
    case 30: put(rnd(16)); put(1 + rnd(9)); break;
    default: put(rnd(208)); put(rnd(12) ? 1 + rnd(12) : rnd(0xD0)); break;	/* the latter is a note if D0 is on */
    }
  }
}

static u16 table[6];	/* songs, waves, envelopes, FM, PE, drums */
static void compose(void)
{
  u16 where[24];
  out = songs[0];
  for (int i = 0; i < 40 * 32; ++i) put(rnd(32));	/* waves at $8000 */
  table[1] = 0x8000;
  for (int i = 0; i < 8; ++i) {	/* envelopes */
    where[i] = here();
    if (rnd(2)) { put(0xFB); put16(-rnd(0x3000)); }
    if (rnd(4)) { put(0xFC); put16(rnd(0x7D00)); }
    for (int k = rnd(5); k--;) { put(rnd(12)); put16(rnd(0x1000) - 0x800); }
    if (!rnd(4)) { put(0xFC); put16(rnd(0x7D00)); }
    put(0xFF);
  }
  table[2] = here();
  for (int i = 0; i < 8; ++i) put16(where[i]);
  for (int k = 3; k < 5; ++k) {
    for (int i = 0; i < 8; ++i) {
      where[i] = here();
      for (int n = rnd(9); n--;) { u8 v = rnd(3) ? rnd(17) - 8 : rnd(256); put(v == 0x80 ? 0 : v); }
      put(0x80);
    }
    table[k] = here();
    for (int i = 0; i < 8; ++i) put16(where[i]);
  }
  for (int i = 0; i < 12; ++i) {
    where[i] = here();
    for (int n = 1 + rnd(9); n--;) switch (rnd(8)) {
    case 0: put(0xC0); put(rnd(24)); break;
    case 1: put(0xD0); put(rnd(256)); break;
    case 2: put(0xE0); put(rnd(80)); break;
    case 3: put(rnd(0xB0)); break;
    default: put(0xB0 + rnd(16)); put(rnd(256));
    }
    put(0xF0);
  }
  table[5] = here();
  for (int i = 0; i < 12; ++i) put16(where[i]);
  for (int i = 0; i < 4; ++i) {
    subroutine[i] = here();
    notes(2 + rnd(4), 3, 1);
    put(0x40); put(2);
    put(0xF1);
  }
  for (int s = 0; s < 8; ++s) {
    int sub_track = s & 1, mask = 1 + rnd(63);
    u16 at[6];
    for (int c = 0; c < 6; ++c) if (mask >> c & 1) {
      at[c] = here();
      if (rnd(2)) { notes(3, 2, sub_track); put(0xE2); }
      put(0x40); put(1 + rnd(4));
      notes(5 + rnd(25), 0, sub_track);
      put(rnd(3) ? 0xFF : 0xE1);
      if (rnd(3) == 0) { out -= 1; put(0xEF); put16(at[c]); }
    }
    where[s] = here();
    put(mask | sub_track << 7 | (rnd(4) ? 0 : 0x40));
    for (int c = 0; c < 6; ++c) if (mask >> c & 1) put16(at[c]);
  }
  table[0] = here();
  for (int i = 0; i < 8; ++i) put16(where[i]);
  if (out > songs[1] + 0x1F00) { fprintf(stderr, "songs too long\n"); exit(2); }
}

/* ---- both drivers ---- */

static int have_card;
static void guest(u16 pc)	/* a subroutine of the card */
{
  static const u8 usual[8] = {0xFF, 0xF8, 0x80, 0x81, 0x82, 0x83, 0x84, 0};
  memcpy(maps, usual, 8);
  g_cpu.s = 0xF0;
  g_cpu.p = 4;
  m->ram[0x1F1] = 0xFF;
  m->ram[0x1F2] = 0x3F;
  g_cpu.pc = pc;
  int n = 0;
  while (g_cpu.pc != 0x4000) {
    cpu_run_one(mem_fetch8(g_cpu.pc++));
    if (++n > 2000000) { printf("the card hangs at %04x\n", g_cpu.pc); exit(2); }
  }
}

static u32 sum;
static void hash(const u8 *p, int n) { while (n--) sum = (sum ^ *p++) * 16777619; }

static int same(int song, int step, const char *what, int call, u8 a, u8 b)
{
  hash(ours.io, ours.writes);
  hash(&b, 1);
  hash(ours.ram + 0x2D0, 0x346);
  hash(ours.ram + 0xE6, 2);
  if (!have_card) return 1;
  int bad = card.writes != ours.writes || memcmp(card.io, ours.io, card.writes) || a != b || memcmp(card.ram + 0xE6, ours.ram + 0xE6, 2)
    || memcmp(card.ram + 0x2D0, ours.ram + 0x2D0, 0x346);
  if (!bad) return 1;
  printf("song %d step %d, %s %d: A %02x %02x, mode %02x%02x %02x%02x, %d and %d bytes of writes\n", song, step, what, call, a, b,
         card.ram[0xE6], card.ram[0xE7], ours.ram[0xE6], ours.ram[0xE7], card.writes, ours.writes);
  for (int i = 0, k = 0; i < card.writes && k < 5; i += 3)
    if (memcmp(card.io + i, ours.io + i, 3)) { printf("  write %d: %02x%02x=%02x, %02x%02x=%02x\n", i / 3, card.io[i], card.io[i+1], card.io[i+2], ours.io[i], ours.io[i+1], ours.io[i+2]); ++k; }
  for (int i = 0x2D0, k = 0; i < 0x616 && k < 12; ++i)
    if (card.ram[i] != ours.ram[i]) { printf("  $%04x: %02x %02x\n", 0x2000 + i, card.ram[i], ours.ram[i]); ++k; }
  return 0;
}

static int call(int song, int step, int n, u8 al, u8 ah)
{
  u8 a = 0, b;
  card.writes = ours.writes = 0;
  if (have_card) {
    m = &card;
    m->ram[0xF8] = al;
    m->ram[0xF9] = ah;
    m->ram[0xFF] = n;
    guest(0xE0D8);
    a = g_cpu.a;
  }
  m = &ours;
  b = psg_call(n, al, ah);
  return same(song, step, "call", n, a, b);
}

static int step_both(int song, int step)
{
  card.writes = ours.writes = 0;
  if (have_card) {
    m = &card;
    guest(0xE0E1);
  }
  m = &ours;
  static const u8 usual[8] = {0xFF, 0xF8, 0x80, 0x81, 0x82, 0x83, 0x84, 0};
  for (int i = 0; i < 8; ++i) { maps[i] = usual[i]; g_mprmap[i] = 0; }
  psg_step();
  return same(song, step, "driver", 0, 0, 0);
}

static int play_songs(int n)
{
  seed = n * 7919 + 1;
  sum = 2166136261u;
  memset(&card, 0, sizeof(card));
  memset(&ours, 0, sizeof(ours));
  compose();
  g_hwmap[0x68] = songs[0];
  g_hwmap[0x69] = songs[1];
#define CALL(...) if (!call(n, i, __VA_ARGS__)) return 0
  int i = -1;
  CALL(0, rnd(2), 0);
  CALL(2, rnd(7), 0);
  CALL(3, 0x68, 0x69);
  static const u8 order[6] = {4, 5, 6, 7, 8, 9};
  for (int k = 0; k < 6; ++k) CALL(order[k], table[k], table[k] >> 8);
  for (i = 0; i < 400; ++i) {
    if (i % 80 == 0) CALL(11, rnd(4) * 2, rnd(80));
    if (rnd(25) == 0) CALL(11, rnd(8), rnd(80));
    if (rnd(30) == 0) switch (rnd(12)) {
    case 0: CALL(10, rnd(256), 0); break;
    case 1: case 2: CALL(14, rnd(5) ? rnd(64) : 0x80, 0); break;
    case 3: case 4: CALL(15, rnd(3) ? rnd(64) : 0x80, 0); break;
    case 5: if (!rnd(4)) CALL(16, 0, 0); break;
    case 6: CALL(17, rnd(64), 0); break;
    case 7: case 8: CALL(18, rnd(3), 0); break;
    case 9: CALL(19, rnd(256), 0); break;
    case 10: CALL(20, rnd(16), 0); break;
    case 11: CALL(rnd(8) ? 21 + rnd(5) : rnd(2), rnd(2), 0); break;
    }
    if (rnd(9) == 0) { CALL(12, 0, 0); CALL(13, 0, 0); }
    if (!step_both(n, i)) return 0;
  }
  return 1;
}

int main(int argc, char **argv)
{
  int count = argc > 1 ? atoi(argv[1]) : 8 * (int)(sizeof(expected) / sizeof(expected[0])), bad = 0;
  if (argc > 2) {
    FILE *f = fopen(argv[2], "rb");
    if (!f || fread(rom, 1, sizeof(rom), f) != sizeof(rom)) { perror(argv[2]); return 2; }
    have_card = 1;
  }
  for (int n = 0; n < count; ++n) {
    if (!play_songs(n)) { if (++bad >= 3) return 1; }
    else if (n % 8 == 0) {
      if (have_card) fprintf(stderr, "0x%08X,%c", sum, n % 64 == 56 ? '\n' : ' ');
      else if (n / 8 < (int)(sizeof(expected) / sizeof(expected[0])) && expected[n / 8] != sum) {
        printf("songs %d differ from the card\n", n);
        ++bad;
      }
    }
  }
  if (!bad) printf("%d sets of songs passed\n", count);
  return bad != 0;
}
