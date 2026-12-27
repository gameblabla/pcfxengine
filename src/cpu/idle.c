#include "top.h"
#include "low.h"

/* Wait loops. A short backward loop that neither stores nor reads I/O and
 * whose registers depend only on memory repeats unchanged until an interrupt,
 * so whole iterations can be skipped. The HuC runtime also bumps a random
 * seed in its loop: INC lo / BNE / INC hi. That is skipped by adding. */

extern s32 cpu_tbl_base[256]; /* signed cycle cost in the top byte */
#define COST(op) (-(cpu_tbl_base[op] >> 24))

#define R_A 1
#define R_X 2
#define R_Y 4
#define R_C 8

static u8 *rd_ptr(u16 adr)
{
  u8 *p = g_mprmap[adr >> 13];
  return p ? p + (adr & 0x1FFF) : NULL;
}

/* Cycles per iteration of the loop closed by the branch at pc, or 0 if it is
 * not a wait loop. BBR and BBS often branch to themselves until a handler changes the byte. *counter is set to the address of a 16-bit counter. */
int idle_classify(u16 pc, u16 *counter)
{
  u8 *end = rd_ptr(pc);
  *counter = 0;
  if(!end || (pc & 0x1FFF) == 0x1FFF) return 0;
  int len = -((s8)end[1] + 2);
  if(*end == 0x4C) {	/* JMP */
    if((pc & 0x1FFF) > 0x1FFD) return 0;
    len = pc - (end[1] | (end[2] << 8));
  }
  int bit = (*end & 0x0F) == 0x0F;	/* BBR and BBS */
  if(bit) {
    if((pc & 0x1FFF) > 0x1FFD) return 0;
    len = -((s8)end[2] + 3);
  }
  if(len < 0 || len > 22 || (pc & 0x1FFF) < len) return 0;
  u8 *p = end - len;
  int cost = 0, wrote = 0, early = 0, flags = 0;

  /* INC abs / BNE +3 / INC abs+1 */
  if(len >= 8 && p[0] == 0xEE && p[3] == 0xD0 && p[4] == 3 && p[5] == 0xEE) {
    u16 lo = p[1] | (p[2] << 8), hi = p[6] | (p[7] << 8);
    if(hi != lo + 1 || (lo >> 13) != 1 || (hi >> 13) != 1) return 0;
    if(g_mprmap_val[1] != 0xF8) return 0;
    *counter = lo;
    cost = 7 + 4;
    p += 8;
  }

  while(p < end) {
    int op = *p, rd = 0, wr = 0, size = 2, mode = -1;
    switch(op) {
    case 0xA9: wr = R_A; break;
    case 0xA2: wr = R_X; break;
    case 0xA0: wr = R_Y; break;
    case 0xA5: wr = R_A; mode = 0; break;
    case 0xA6: wr = R_X; mode = 0; break;
    case 0xA4: wr = R_Y; mode = 0; break;
    case 0xAD: wr = R_A; mode = 1; break;
    case 0xAE: wr = R_X; mode = 1; break;
    case 0xAC: wr = R_Y; mode = 1; break;
    case 0xB2: wr = R_A; mode = 2; break;
    case 0x29: case 0x09: case 0x49: rd = wr = R_A; break;
    case 0x25: case 0x05: case 0x45: rd = wr = R_A; mode = 0; break;
    case 0x2D: case 0x0D: case 0x4D: rd = wr = R_A; mode = 1; break;
    case 0x89: rd = R_A; break;
    case 0x24: rd = R_A; mode = 0; break;
    case 0x2C: rd = R_A; mode = 1; break;
    case 0xC9: rd = R_A; wr = R_C; break;
    case 0xC5: rd = R_A; wr = R_C; mode = 0; break;
    case 0xCD: rd = R_A; wr = R_C; mode = 1; break;
    case 0xE0: rd = R_X; wr = R_C; break;
    case 0xE4: rd = R_X; wr = R_C; mode = 0; break;
    case 0xEC: rd = R_X; wr = R_C; mode = 1; break;
    case 0xC0: rd = R_Y; wr = R_C; break;
    case 0xC4: rd = R_Y; wr = R_C; mode = 0; break;
    case 0xCC: rd = R_Y; wr = R_C; mode = 1; break;
    case 0x8A: rd = R_X; wr = R_A; size = 1; break;
    case 0x98: rd = R_Y; wr = R_A; size = 1; break;
    case 0xAA: rd = R_A; wr = R_X; size = 1; break;
    case 0xA8: rd = R_A; wr = R_Y; size = 1; break;
    case 0xEA: size = 1; break;
    default: return 0;
    }
    if(op != 0xEA) flags = 1;
    if(mode >= 0) {
      u16 adr = 0x2000 | p[1];
      if(mode) {
        size = 3;
        adr = p[1] | (p[2] << 8);
      }
      if(mode == 2) {
        size = 2;
        u8 *z = rd_ptr(0x2000 | p[1]);
        if(!z || p[1] == 0xFF) return 0;
        adr = z[0] | (z[1] << 8);
      }
      if(!rd_ptr(adr)) return 0;
      if(*counter && (u16)(adr - *counter) < 2) return 0;
    }
    early |= rd & ~wrote;
    wrote |= wr;
    cost += COST(op);
    p += size;
  }
  if(p != end || (early & wrote)) return 0;

  if(bit) {
    u16 adr = 0x2000 | end[1];
    if(!rd_ptr(adr) || (*counter && (u16)(adr - *counter) < 2)) return 0;
    cost += 8;
  } else switch(*end) {
  case 0x80: case 0x4C: cost += 4; break;
  case 0x90: case 0xB0: cost += 4; break;
  case 0xD0: case 0xF0: case 0x10: case 0x30: case 0x50: case 0x70:
    cost += 4; break;
  default: return 0;
  }
  /* The counter must not leave its own flags behind. */
  if(*counter && !flags) return 0;
  return cost;
}

/* Skip a loop with a counter. Its flags are those of the later test. extra
 * is what an iteration with a carry costs in addition. */
s32 idle_count(s32 left, s32 cost, u32 counter, int finish)
{
  s32 extra = g_cpu.speed ? 5 : 20;
  /* Step from carry to carry: the INC of the high byte replaces a taken
   * branch, for five extra cycles. */
  u8 *c = g_cpuram + (counter & 0x1FFF);
  u32 v = c[0] | (c[1] << 8);
  for(;;) {
    s32 carry = 0x100 - (v & 0xFF);
    if(left - 1 < carry * cost + extra) {
      s32 n = (left - 1) / cost;
      if(n >= carry) n = carry - 1;
      v += n;
      left -= n * cost;
      break;
    }
    v += carry;
    left -= carry * cost + extra;
  }
#if !DET
  /* Translated code finishes the iteration in which the next event falls. */
  if(finish && left > 0 && (v & 0xFF) != 0xFF) {
    ++v;
    left -= cost;
  }
#endif
  c[0] = v;
  c[1] = v >> 8;
  return left;
}

#if !DET
/* The guest finished its frame before the display. If it is not in a wait loop, it has more to do than fits in a
 * frame. Its VBlank interrupt is due now, and not when the display gets there: it would come at a place where it
 * never does on a PC Engine, and what the guest writes meanwhile, like its table of sprites, would be on display too early.
 * So hold it here, as idle_spend does. */
void cpu_frame_end(void)
{
  vdc_frame_end();
  int was = LOW8(LOW_BLANK_WAS) & 8;	/* what counts is CR as it was, so do not let the guest go on */
  if(!was && !(vdc_regbuf[5] & 0x0C) && !LOW8(LOW_HOLD)) return;
  /* idle_spend holds wait loops, but only if the guest will get this interrupt. */
  if(!was && *(volatile u16*)LOW_IDLED && vdc_vblank_enabled() && !(g_cpu.irq_mask & 2)) return;
#if JIT
  jit_ahead();
#endif
  while(*(volatile u8*)&g_cpu.frame_ready) cpu_wait_irq();
}
#endif

/* Let a wait loop with this cost pass the time to the next event. Returns the
 * new countdown. */
s32 idle_spend(s32 left, s32 cost, u32 counter, u32 p)
{
#if !DET
  *(volatile u16*)LOW_IDLED = 1;
  /* The guest finished its frame early. Hold its clock until the display
   * catches up, so its timer keeps time with the picture. */
  if(g_cpu.frame_left <= 0 && g_cpu.frame_ready && !(p & PFLG_I) && !(g_cpu.irq_mask & 2)
     && vdc_vblank_enabled()) {
#if JIT
    jit_ahead();
#endif
    cpu_wait_irq();
    g_cpu.span -= left;
    return 0;
  }
  /* The frame is about to restart, and only an event does that. */
  if(g_cpu.frame_restart) {
    g_cpu.span -= left;
    return 0;
  }
  /* Without a VBlank to wait for, guest time runs freely. */
  if(g_cpu.frame_left <= 0) return left;
#endif

  /* An event is due already. Rounding would turn 1 - cost into 1 again, and with that
   * the loop would never end. */
  if(left <= 0) return left;
  if(!counter) return left - (left - 1) / cost * cost;
  return idle_count(left, cost, counter, 0);
}

/* Called after the loop's branch at pc was taken, with the live countdown.
 * Returns the new countdown. */
s32 idle_skip(s32 left, u32 pc, u32 p)
{
  u16 counter;
#if NO_IDLE
  return left;
#endif
  int cost = idle_classify(pc, &counter);
  if(!cost) {
    ((u16*)LOW_IDLE_NEG)[pc & 0x3F] = pc;
    return left;
  }
  return idle_spend(left, g_cpu.speed ? cost : cost << 2, counter, p);
}
