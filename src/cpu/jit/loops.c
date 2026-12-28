/* Loops of Fray and Yuna in C, which run many times per frame while it loads and fades. jit.c calls jit_loop before the
 * blocks that start with them. Like the loops in rt.S, they do whole steps that end before the next event, take
 * as many cycles as the guest code, and leave everything behind as it does, down to the bytes below the stack pointer. */
#include "top.h"
#include "low.h"
#include "cdmem.h"
#include "jit.h"
#if FRAY_LOOPS

#define Z(n) (*(u8*)(LOW_CPURAM + (n)))
#define Z16(n) (Z(n) | Z((n) + 1) << 8)
#define PUSHED(s) (*(u8*)(LOW_CPURAM + 0x100 + (u8)(s)))
#define LEFT (*(s32*)LOW_BIOS_LEFT)
#define VDC_REG (*(volatile u8*)(LOW_VDC + 1))
#define RAM_FIRST 0x68
extern u8 code_map[32][0x400];
void vdc_w_lo(u16 adr, u8 val), vdc_w_hi(u16 adr, u8 val);

/* The unpacker. It writes to RAM or VRAM ($31 bit 0, bit 7 is the half of the word) and to the last 4 KiB at $D000. */
static const u8 lz[] = {
  0x46, 0x30, 0x90, 0x43, 0xB2, 0x2E, 0x0F, 0x31, 0x15, 0xFF, 0x31, 0x05, 0x8D, 0x02, 0x00, 0x80,
  0x03, 0x8D, 0x03, 0x00, 0x48, 0xA5, 0x31, 0x49, 0x80, 0x85, 0x31, 0x68, 0x80, 0x08, 0x92, 0x2C,
  0xE6, 0x2C, 0xD0, 0x02, 0xE6, 0x2D, 0x92, 0x2A, 0x20, 0xAC, 0x51, 0xE6, 0x2A, 0xD0, 0x02, 0xE6,
  0x2B, 0x38, 0xA5, 0x2A, 0xE9, 0x00, 0xA5, 0x2B, 0xE9, 0xE0, 0xD0, 0x08, 0xA9, 0x00, 0x85, 0x2A,
  0xA9, 0xD0, 0x85, 0x2B, 0x4C, 0x8D, 0x51, 0xB2, 0x2E, 0x85, 0x0E, 0x20, 0xAC, 0x51, 0xB2, 0x2E,
  0x29, 0x0F, 0x85, 0x0F, 0x18, 0xA5, 0x0E, 0x69, 0x00, 0x85, 0x0E, 0xA5, 0x0F, 0x69, 0xD0, 0x85,
  0x0F, 0x5A, 0xB2, 0x2E, 0x4A, 0x4A, 0x4A, 0x4A, 0x18, 0x69, 0x03, 0xA8, 0x20, 0xAC, 0x51, 0xB2,
  0x0E, 0x0F, 0x31, 0x15, 0xFF, 0x31, 0x05, 0x8D, 0x02, 0x00, 0x80, 0x03, 0x8D, 0x03, 0x00, 0x48,
  0xA5, 0x31, 0x49, 0x80, 0x85, 0x31, 0x68, 0x80, 0x08, 0x92, 0x2C, 0xE6, 0x2C, 0xD0, 0x02, 0xE6,
  0x2D, 0x92, 0x2A, 0xE6, 0x0E, 0xD0, 0x02, 0xE6, 0x0F, 0x38, 0xA5, 0x0E, 0xE9, 0x00, 0xA5, 0x0F,
  0xE9, 0xE0, 0xD0, 0x08, 0xA9, 0x00, 0x85, 0x0E, 0xA9, 0xD0, 0x85, 0x0F, 0xE6, 0x2A, 0xD0, 0x02,
  0xE6, 0x2B, 0x38, 0xA5, 0x2A, 0xE9, 0x00, 0xA5, 0x2B, 0xE9, 0xE0, 0xD0, 0x08, 0xA9, 0x00, 0x85,
  0x2A, 0xA9, 0xD0, 0x85, 0x2B, 0x88, 0xD0, 0xA7, 0x7A, 0xA5, 0x32, 0xD0, 0x08, 0xA5, 0x33, 0xF0,
  0x16, 0xC9, 0xFF, 0xF0, 0x12, 0x88, 0xF0, 0x03, 0x4C, 0xC4, 0x50, 0xB2, 0x2E, 0x85, 0x30, 0x20,
  0xAC, 0x51, 0xA0, 0x08, 0x4C, 0xC4, 0x50, 0x60, 0xE6, 0x2E, 0xD0, 0x02, 0xE6, 0x2F, 0xA5, 0x32,
  0xD0, 0x02, 0xC6, 0x33, 0xC6, 0x32, 0xA5, 0x2F, 0xC9, 0x80, 0x90, 0x0D, 0x43, 0x08, 0x1A, 0x53,
  0x08, 0xA9, 0x00, 0x85, 0x2E, 0xA9, 0x60, 0x85, 0x2F, 0x60,
};
#define LZ_COPY 0x6F	/* repeat a byte from there */
#define LZ_NEXT 0xE8	/* subroutine: next byte of the source */
#define LZ_TAIL 0xC9

/* Colors on the way to others: each of the three parts one step nearer. Always at $51CA, two variables follow. */
static const u8 fade[] = {
  0xB2, 0xF8, 0x85, 0xFC, 0xA0, 0x01, 0xB1, 0xF8, 0x85, 0xFD, 0xB2, 0xFA, 0x85, 0xFE, 0xE6, 0xFA,
  0xD0, 0x02, 0xE6, 0xFB, 0xB2, 0xFA, 0x85, 0xFF, 0xE6, 0xFA, 0xD0, 0x02, 0xE6, 0xFB, 0xA5, 0xFC,
  0x29, 0x07, 0x8D, 0x89, 0x52, 0xA5, 0xFE, 0x29, 0x07, 0x8D, 0x8A, 0x52, 0x20, 0x73, 0x52, 0x85,
  0xA2, 0xA5, 0xFC, 0x4A, 0x4A, 0x4A, 0x29, 0x07, 0x8D, 0x89, 0x52, 0xA5, 0xFE, 0x4A, 0x4A, 0x4A,
  0x29, 0x07, 0x8D, 0x8A, 0x52, 0x20, 0x73, 0x52, 0x0A, 0x0A, 0x0A, 0x04, 0xA2, 0xA5, 0xFC, 0x2A,
  0x2A, 0x2A, 0x29, 0x03, 0x8D, 0x89, 0x52, 0xA5, 0xFD, 0x0A, 0x0A, 0x29, 0x04, 0x0C, 0x89, 0x52,
  0xA5, 0xFE, 0x2A, 0x2A, 0x2A, 0x29, 0x03, 0x8D, 0x8A, 0x52, 0xA5, 0xFF, 0x0A, 0x0A, 0x29, 0x04,
  0x0C, 0x8A, 0x52, 0x20, 0x73, 0x52, 0xA8, 0x4A, 0x4A, 0x29, 0x01, 0x85, 0xA3, 0x98, 0x6A, 0x6A,
  0x6A, 0x29, 0xC0, 0x04, 0xA2, 0xA5, 0xA2, 0x92, 0xF8, 0xE6, 0xF8, 0xD0, 0x02, 0xE6, 0xF9, 0xA5,
  0xA3, 0x92, 0xF8, 0xE6, 0xF8, 0xD0, 0x02, 0xE6, 0xF9, 0xCA, 0xF0, 0x03, 0x4C, 0xCA, 0x51, 0xFA,
  0xCA, 0xF0, 0x03, 0x4C, 0xC8, 0x51, 0x4C, 0xC6, 0x50, 0xAD, 0x89, 0x52, 0xCD, 0x8A, 0x52, 0xF0,
  0x0A, 0x90, 0x05, 0xCE, 0x89, 0x52, 0x80, 0x03, 0xEE, 0x89, 0x52, 0xAD, 0x89, 0x52, 0x60,
};
#define FADE 0x51CA
#define FADE_VARS (FADE + sizeof(fade))

/* Yuna expands a mask to eight bytes, then XORs rows against earlier rows.
 * There are copies at different addresses in the overlays. */
static const u8 expand[] = {
  0xA2, 0x21, 0xF4, 0x29, 0x07, 0xD0, 0x0A, 0xB2, 0xBC, 0x85, 0x22, 0xE6, 0xBC, 0xD0, 0x02, 0xE6,
  0xBD, 0x62, 0x06, 0x22, 0x90, 0x08, 0xB2, 0xBC, 0xE6, 0xBC, 0xD0, 0x02, 0xE6, 0xBD, 0x92, 0xBE,
  0xE6, 0xBE, 0xD0, 0x02, 0xE6, 0xBF, 0xE6, 0x21, 0xA5, 0x2B, 0x38, 0xE9, 0x01, 0x85, 0x2B, 0xB0,
  0x02, 0xC6, 0x2C, 0xA5, 0x2B, 0x05, 0x2C, 0xD0, 0xC7,
};
static const u8 delta[] = {
  0xB2, 0xBC, 0xE6, 0xBC, 0xD0, 0x02, 0xE6, 0xBD, 0x52, 0xBE, 0x92, 0xBE, 0xE6, 0xBE, 0xD0, 0x02,
  0xE6, 0xBF, 0xA5, 0x2B, 0x38, 0xE9, 0x01, 0x85, 0x2B, 0xB0, 0x02, 0xC6, 0x2C, 0xA5, 0x2B, 0x05,
  0x2C, 0xD0, 0xDD,
};

/* Which of them starts at pc? code is the bank. Returns 0 if none, else its number + 1, where it is and how long. */
int loop_at(const u8 *code, u16 pc, u16 *start, u32 *len)
{
  int ofs = pc & 0x1FFF;
  if (code[ofs] == expand[0] || code[ofs] == delta[0]) {
    int xor_rows = code[ofs] == delta[0];
    const u8 *bytes = xor_rows ? delta : expand;
    *len = xor_rows ? sizeof(delta) : sizeof(expand);
    if (ofs + *len <= 0x2000 && !memcmp8(code + ofs, bytes, *len)) {
      *start = pc;
      return 4 + xor_rows;
    }
    /* Fray's fade also starts with LDA (zp). */
  }
  if (pc == FADE) {
    if (code[ofs] != fade[0] || code[ofs + 1] != fade[1])
      return 0;
    for (u32 i = 0; i < sizeof(fade); ++i)
      if (code[ofs + i] != fade[i])
        return 0;
    *start = pc;
    *len = sizeof(fade);
    return 3;
  }
  int copy = code[ofs] == lz[LZ_COPY];
  if (!copy && code[ofs] != lz[0])
    return 0;
  if (copy) {
    ofs -= LZ_COPY;
    pc -= LZ_COPY;
  }
  if (ofs < 0 || ofs + sizeof(lz) > 0x2000)
    return 0;
  for (u32 i = 0; i < sizeof(lz); ++i) {
    int want = lz[i], to = -1;
    switch (i) {	/* jumps within it */
    case 0x29: case 0x4C: case 0x6D: case 0xE0: to = LZ_NEXT; break;
    case 0x45: to = LZ_TAIL; break;
    case 0xD9: case 0xE5: to = 0; break;
    }
    if (to >= 0) {
      if (code[ofs + i] != (u8)(pc + to) || code[ofs + i + 1] != (u8)((pc + to) >> 8))
        return 0;
      ++i;
    } else if (code[ofs + i] != want)
      return 0;
  }
  *start = pc;
  *len = sizeof(lz);
  return 1 + copy;
}

/* Where a store to a goes, or 0 if the guest has to do it: I/O, code, the zero page and the stack */
static inline u8 *dest(u32 a)
{
  u32 page = a >> 13, ofs = a & 0x1FFF;
  if (a < 0x2200)
    return 0;
  u8 *w = g_mpr_write[page];
  if (w)
    return w + ofs;
  u32 bank = g_mprmap_val[page] - RAM_FIRST;
  if (bank >= 32 || code_map[bank][ofs >> 3] >> (ofs & 7) & 1)
    return 0;
  return g_mprmap[page] + ofs;
}

static inline u32 leave(u16 pc, u8 a, u32 carry, u32 nz)
{
  g_cpu.pc = pc;
  g_cpu.a = a;
  return 0x10000 | carry << 8 | nz;	/* V is always 0 */
}

/* LDA, STA, LDX, ... of the guest cost what the table of the interpreter says. */
#define NEXT_COST 48
static u32 unpack(u16 start, int copying)
{
  s32 left = LEFT;
  u32 y = g_cpu.y, s = g_cpu.s, bits = Z(0x30), mode = Z(0x31), src = Z16(0x2E), out = Z16(0x2C), ring = Z16(0x2A),
      from = Z16(0x0E), count = Z16(0x32), done = 0, a = 0, carry = 0, nz = 0;
  const u8 *in = g_mprmap[3];
  if (src >> 13 != 3 || !in || (mode & 1 && VDC_REG != 2))
    return 0;
  in -= 0x6000;

#define CALL(at) (PUSHED(s) = (start + (at) + 2) >> 8, PUSHED(s - 1) = start + (at) + 2)
#define NEXT() do { \
    ++src; \
    left -= NEXT_COST + (src & 0xFF ? 0 : 4) + (count & 0xFF ? 0 : 4); \
    count = (count - 1) & 0xFFFF; \
  } while (0)

  for (;;) {
    u32 v;
    if (!copying) {
      /* The guest does the end, and the change to the next bank. */
      if (left <= 300 || count - 8 >= 0xFF00 - 8 || (src & 0x1FFF) > 0x1FF8)
        break;
      if (!(bits & 1)) {
        u32 b = in[src];
        bits >>= 1;
        CALL(0x4B);
        NEXT();
        from = b | (0xD0 + (in[src] & 15)) << 8;
        PUSHED(s) = y;
        --s;
        y = (in[src] >> 4) + 3;
        CALL(0x6C);
        NEXT();
        left -= 6 + 4 + 7 + 4 + 7 + 2 + 4 + 2 + 4 + 2 + 4 + 4 + 2 + 4 + 3 + 7 + 8 + 2 + 2 + 2;
        copying = done = 1;
        a = src >> 8;
        carry = 0;
        nz = (u8)(a - 0x80);
        continue;
      }
      v = in[src];
    } else {
      if (left <= (y > 1 ? 140 : 300) || (y <= 1 && (count - 8 >= 0xFF00 - 8 || (src & 0x1FFF) > 0x1FF8)))
        break;
      const u8 *p = g_mprmap[from >> 13];
      if (!p || from < 0x2200)
        break;
      v = p[from & 0x1FFF];
    }

    u8 *to_ring = dest(ring), *to = 0;
    if (!to_ring || (!(mode & 1) && !(to = dest(out))))
      break;
    done = 1;
    if (mode & 1) {
      left -= 6 + 22 + (mode & 0x80 ? 13 : 15);
      if (mode & 0x80)
        vdc_w_hi(0, v);
      else
        vdc_w_lo(0, v);
      mode ^= 0x80;
      PUSHED(s) = v;
    } else {
      *to = v;
      out = (out + 1) & 0xFFFF;
      left -= 25 + (out & 0xFF ? 0 : 4);
    }
    *to_ring = v;
    if (copying) {
      from = (from + 1) & 0xFFFF;
      left -= 7 + 7 + 10 + 18 + 10 + 18 + 2 + (from & 0xFF ? 0 : 4);
      if (from >> 8 == 0xE0) {
        from = 0xD000;
        left -= 10;
      }
    } else {
      bits >>= 1;
      CALL(0x28);
      NEXT();
      left -= 6 + 2 + 7 + 7 + 10 + 18 + 4;
    }
    ring = (ring + 1) & 0xFFFF;
    left -= ring & 0xFF ? 0 : 4;
    carry = ring >> 8 == 0xE0;
    a = (u8)((ring >> 8) - 0xE0);
    if (carry) {
      ring = 0xD000;
      a = 0xD0;
      left -= 10;
    } else if (ring >> 8 > 0xE0)
      carry = 1;
    if (copying) {
      if (--y) {
        left -= 4;
        nz = y;
        continue;
      }
      left -= 2 + 4;
      ++s;
      y = PUSHED(s);
      copying = 0;
    }
    /* Any more? The count is not 0 here. */
    a = count & 0xFF;
    left -= 8;
    if (!a) {
      a = count >> 8;
      carry = 0;
      left -= 8;
    }
    y = (y - 1) & 0xFF;
    if (y)
      left -= 2 + 2 + 4;
    else {
      bits = in[src];
      CALL(0xDF);
      NEXT();
      left -= 2 + 4 + 7 + 4 + 2 + 4;
      y = 8;
      a = src >> 8;
      carry = 0;
    }
    nz = y;
  }
  if (!done)
    return 0;
  LEFT = left;
  g_cpu.y = y;
  g_cpu.s = s;
  Z(0x30) = bits;
  Z(0x31) = mode;
  Z(0x2E) = src;
  Z(0x2F) = src >> 8;
  Z(0x2C) = out;
  Z(0x2D) = out >> 8;
  Z(0x2A) = ring;
  Z(0x2B) = ring >> 8;
  Z(0x0E) = from;
  Z(0x0F) = from >> 8;
  Z(0x32) = count;
  Z(0x33) = count >> 8;
  return leave(start + (copying ? LZ_COPY : 0), a, carry, nz);
}

/* One step from a to b */
static inline u32 nearer(u32 a, u32 b, s32 *cost)
{
  if (a == b) {
    *cost += 26;
    return a;
  }
  if (a < b) {
    *cost += 35;
    return a + 1;
  }
  *cost += 37;
  return a - 1;
}

static u32 fade_colors(void)
{
  s32 left = LEFT;
  u32 x = g_cpu.x, at = Z16(0xF8), goal = Z16(0xFA), done = 0, old = 0, new = 0, last = 0, s = g_cpu.s;
  u8 *var = dest(FADE_VARS), *var2 = dest(FADE_VARS + 1);
  if (!var || !var2)
    return 0;
  while (x != 1) {	/* the guest does the last one */
    if ((at & 0x1FFF) == 0x1FFF || (goal & 0x1FFF) == 0x1FFF || goal < 0x2200)
      break;
    const u8 *p = g_mprmap[goal >> 13];
    u8 *lo = dest(at), *hi = dest(at + 1);
    if (!p || !lo || !hi || !g_mprmap[at >> 13])
      break;
    p += goal & 0x1FFF;
    const u8 *q = g_mprmap[at >> 13] + (at & 0x1FFF);
    u32 a = q[0] | q[1] << 8, b = p[0] | p[1] << 8;
    s32 cost = 305;
    u32 c0 = nearer(a & 7, b & 7, &cost), c1 = nearer(a >> 3 & 7, b >> 3 & 7, &cost);
    u32 c2 = nearer(a >> 6 & 7, b >> 6 & 7, &cost);
    if (!(at + 1 & 0xFF) || !(at + 2 & 0xFF))
      cost += 4;
    if (!(goal + 1 & 0xFF) || !(goal + 2 & 0xFF))
      cost += 4;
    if (left <= cost)
      break;
    left -= cost;
    old = a;
    new = b;
    last = c2;
    *var = last;
    *var2 = b >> 6 & 7;
    a = c0 | c1 << 3 | last << 6;
    *lo = a;
    *hi = a >> 8;
    Z(0xA2) = a;
    at = (at + 2) & 0xFFFF;
    goal = (goal + 2) & 0xFFFF;
    x = (x - 1) & 0xFF;
    done = 1;
  }
  if (!done)
    return 0;
  LEFT = left;
  Z(0xFC) = old;
  Z(0xFD) = old >> 8;
  Z(0xFE) = new;
  Z(0xFF) = new >> 8;
  Z(0xA3) = last >> 2;
  Z(0xF8) = at;
  Z(0xF9) = at >> 8;
  Z(0xFA) = goal;
  Z(0xFB) = goal >> 8;
  PUSHED(s) = (FADE + 0x75) >> 8;	/* of the last call */
  PUSHED(s - 1) = (u8)(FADE + 0x75);
  g_cpu.x = x;
  g_cpu.y = last;
  return leave(FADE, last >> 2, last >> 2, x);
}

/* A whole number of iterations in one source and destination bank. Leave
 * writes to translated code, the last byte, and SBC #1 with overflow (which
 * rt_loop cannot return) to the block. INC or DEC of a high byte costs four
 * more cycles than the taken branch over it. */
static u32 picture(u16 start, int xor_rows)
{
  u32 from = Z16(0xBC), to = Z16(0xBE), count = Z16(0x2B);
  const u8 *src = g_mprmap[from >> 13];
  u8 *dst = g_mpr_write[to >> 13];
  if (!src || !dst || src == g_cpuram || dst == g_cpuram)
    return 0;
  u32 i = from & 0x1FFF, j = to & 0x1FFF, initial = j;
  u8 bit = Z(0x21), mask = Z(0x22);
  s32 left = LEFT;
  while (left > 120 && count > 1 && (u8)count != 0x80 && i < 0x1FFF && j < 0x2000) {
    u32 old = i;
    if (xor_rows) {
      dst[j] ^= src[i++];
      left -= 69;
    } else {
      /* LDX / SET / AND #7 masks the bit index in RAM. The branch
       * goes to CLA, so a clear bit emits zero without consuming input. */
      left -= 76;
      bit &= 7;
      if (!bit++) {
        mask = src[i++];
        left -= 19;
      }
      u8 v = 0;
      if (mask & 0x80) {
        v = src[i++];
        left -= 15;
      }
      mask <<= 1;
      dst[j] = v;
    }
    ++j;
    if ((old ^ i) & 0x100) left -= 4;
    if (!(j & 255)) left -= 4;
    if (!(count & 255)) left -= 4;
    --count;
  }
  if (initial == j)
    return 0;
  LEFT = left;
  if (!xor_rows) {
    Z(0x21) = bit;
    Z(0x22) = mask;
    g_cpu.x = 0x21;
  }
  from = (from & 0xE000) + i;
  to = (to & 0xE000) + j;
  Z(0xBC) = from;
  Z(0xBD) = from >> 8;
  Z(0xBE) = to;
  Z(0xBF) = to >> 8;
  Z(0x2B) = count;
  Z(0x2C) = count >> 8;
  u8 a = count | count >> 8;
  return leave(start, a, (u8)count != 255, a);
}

/* The registers of the guest are in g_cpu except for P, and the countdown in LOW_BIOS_LEFT. Returns 0 if nothing was done,
 * else $10000 + C * $100 + a value with N and Z. */
u32 jit_loop(u16 start, int which)
{
  if (!g_cpu.speed)
    return 0;
  if (which >= 3)
    return picture(start, which == 4);
  return which == 2 ? fade_colors() : unpack(start, which);
}
#endif
