/* Raster effects. The guest runs at its own pace, so it takes a raster
 * interrupt on guest time and not when the 7up reaches the line. Writing BYR
 * restarts the line counter of the background at the current line, so a late
 * write would shift the picture by as many lines as the guest is behind.
 *
 * Instead, writes to BXR, BYR and the display enables are recorded with the
 * line on which they take effect on a PC Engine. The 7up handler (vdc.S)
 * replays the recorded frame with raster interrupts of its own, each a line
 * early to have time for the writes. While the
 * guest repeats the splits of the frame on display, it updates that frame in
 * place and nothing is delayed. Otherwise the new frame is shown next. */
#include "top.h"
#include "low.h"

#if !DET
/* Unused. It only moves the code after it to other places in the instruction cache: without it, the stage of Fray
 * lost 539 instead of 449 fields in 16 runs of 600. */
__asm__(".section .text\n\t.space 32\n");
#endif

#if !DET
#define FRAME (*(s32*)LOW_FRAME)
#define LINE 455
#define LINES 263	/* of the display, and the most that the guest has */
#define lines (*(s32*)LOW_LINES)	/* of the guest */
/* From the start of the VBlank interrupt's line to a raster interrupt, less
 * a line, and from there until BYR is latched for the next line. */
#define phase (*(s32*)LOW_PHASE)	/* the VBlank comes 99 or 100 cycles after the interrupt of the line before it, see set_timing */
#define RASTER_PHASE phase
#define LATCH 92
#define NEVER 0x40000000
/* Lines that the VBlank handler of a guest may take to set the scroll */
#define START_LEAD 16

/* The guest frame counts cycles, but its raster clock may be ahead: see LOW_RP_LATE */
#define SKEW (*(volatile s32*)LOW_RP_SKEW)
/* Cycles from when the last interrupt was due until the guest took it, if it was a raster interrupt */
#define LAG (*(volatile s16*)LOW_RP_LAG)
#define POS (FRAME - g_cpu.frame_left + SKEW)

#define DISP 0x00C0
#define NO_BYR 0x8000
#define END 0x3FF	/* never matches the line counter */
/* The first entry applies a few lines before the picture, where the line
 * counter still counts on from the last one. The others apply during the
 * line before their own. */
#define FIRST (0x40 + 259)
#define RCR_OF(line) (0x3F + (line))

typedef struct {	/* offsets known to vdc.S */
  u16 rcr;
  u16 disp;
  u16 bxr;
  u16 byr;		/* or NO_BYR */
} Split;

#define RP_NEXT (*(Split *volatile*)LOW_RP_NEXT)
#define RP_LIVE (*(Split *volatile*)LOW_RP_LIVE)
#define RP_SPARE (*(Split *volatile*)LOW_RP_SPARE)
#define RP_DISP (*(volatile u16*)LOW_RP_DISP)
#define SELECT (*(volatile u8*)(LOW_VDC+1))
#define STEP (*(volatile u16*)(LOW_VDC+2))
#define CR vdc_regbuf[5]
#define VDC_PORT 0x400

static Split splits[3][LINES+2] __attribute__((aligned(4)));
static Split *rec;	/* being recorded */
static int count;	/* entries in it, 0 once it was handed over */
/* How far it was compared with each of the splits[]: entries of it and of the other.
 * Some effects have a split on every line, so do not start over each time. */
static struct Match { int rec, l; } match[3];
/* RCR of the first raster interrupt that was due when the guest started the frame in each of the
 * splits[], or END. Many games set it for the next frame along with their last split. */
static u16 due[3];
/* BYR less the line for the last entry and the one before. A write that only
 * goes on counting from there needs no replay. */
static int byr_base, byr_prev;
/* Set while the BIOS writes BXR and BYR before it calls the raster interrupt routine of the game, which often
 * writes others a few lines later. The display could get there in between, so it keeps the old values
 * until then. held has 1 for BXR and 2 for BYR that were written like this. */
int vdc_line_hold;
static int held;
/* Values that took effect, or -1 */
static int cr_now = -1, rcr_now = -1;

static inline u32 irq_off(void)
{
  u32 psw;
  __asm__ volatile("stsr psw, %0\n\tori 0x1000, %0, r10\n\tldsr r10, psw" : "=r"(psw) : : "r10", "memory");
  return psw;
}

static inline void irq_back(u32 psw)
{
  __asm__ volatile("ldsr %0, psw" : : "r"(psw) : "memory");
}

/* Interrupts must be off. */
static void write_cr(void)
{
  out16(VDC_PORT, 5);
  out16(VDC_PORT+4, (CR & 0xFF33) | 0x0C | RP_DISP);
  out16(VDC_PORT, SELECT);
}

/* Lines from the VBlank interrupt to the first line of the picture. */
static s32 top(void)
{
  s32 height = (vdc_regbuf[13] & 0x1FF) + 1;
  return lines - (height > 243 ? 243 : height);
}

static u32 timing_from = ~0u;	/* the registers that set_timing used last */
static void set_timing(void) __attribute__((noinline));	/* at the end of this file, which leaves the others where they were */

/* Schedule the next raster interrupt more than margin cycles after guest cycle pos of the frame. */
static inline __attribute__((always_inline)) void schedule(s32 pos, int margin)
{
  s32 line = (vdc_regbuf[6] & 0x3FF) - 0x40;
  g_cpu.raster_left = NEVER;
  if(!(CR & 4) || line < 0 || line >= lines) return;
  s32 t = (top() + line - 1) * LINE + RASTER_PHASE;
  if(t >= FRAME) t -= FRAME;
  if(t > pos + margin) g_cpu.raster_left = t - pos;
}

void vdc_line_reset(void)
{
  cr_now = rcr_now = -1;
  timing_from = ~0u;
  lines = LINES;
  FRAME = LINES * LINE;
  phase = 355;
  LOW8(LOW_VCE_CR) = LOW8(LOW_BLANK_WAS) = 0;
  u32 psw = irq_off();
  for(int i = 0; i < 3; ++i) {
    splits[i][0] = (Split){FIRST, 0, 0, 0};
    splits[i][1].rcr = END;
  }
  due[0] = due[1] = due[2] = END;
  RP_LIVE = RP_NEXT = splits[0];
  RP_SPARE = splits[1];
  LOW8(LOW_RP_READY) = 0;
  LOW8(LOW_RP_STARTED) = 1;
  RP_DISP = 0;
  rec = splits[2];
  count = 1;
  SKEW = LAG = 0;
  *(volatile s16*)LOW_RP_TOP = 0;
  LOW8(LOW_RP_LATE) = 0;
  g_cpu.raster_left = NEVER;
  write_cr();
  out16(VDC_PORT, 6);
  out16(VDC_PORT+4, END);
  out16(VDC_PORT, SELECT);
  irq_back(psw);
}

static inline struct Match *match_of(Split *l)
{
  return &match[l == splits[0] ? 0 : l == splits[1] ? 1 : 2];
}

/* An entry after the first that does not scroll. If a VBlank handler takes long, it
 * enables the display inside the picture, and only in that frame. */
static inline int still(const Split *s)
{
  return (s->byr & NO_BYR) && s->bxr == s[-1].bxr;
}

/* The entry of frame l for the last one recorded, or 0 if the splits so far are not
 * the same. */
static Split *find(Split *l)
{
  struct Match *m = match_of(l);
  int i = m->rec, j = m->l, last = count - 1;
  Split *found = 0;
  for(;;) {
    u32 a = rec[i].rcr, b = l[j].rcr;
    if(a == b) {
      if(i == last) {
        found = &l[j];
        break;
      }
      ++i;
      ++j;
    } else if(a < b) {
      if(i == last || !still(&rec[i])) break;
      ++i;
    } else {
      if(!still(&l[j])) break;
      ++j;
    }
  }
  m->rec = i;
  m->l = j;
  return found;
}

/* Does b differ from a in the high byte only? Then the guest probably wrote the low one
 * just now, and the other follows. */
static inline int half(int a, int b)
{
  return a != b && !((a ^ b) & 0xFF);
}

/* The VBlank handler writes the scroll for the top of the picture. Are the splits of frame l, which it is meant
 * for, where those of the new frame will be? Fray moves its first split along with the scroll, to skip the status bar
 * in the tile map, and has none for some positions. The new scroll with the old splits shows neither
 * of the frames, but the status bar in the middle of the picture. So if the split has moved a bit, move it
 * as well (2), and otherwise leave the old frame alone until the new one is complete (0). */
#define MOVED 16
static int in_step(Split *l, int reg)
{
  int was = due[match_of(l) - match], now = due[match_of(rec) - match];
  int late = l[1].rcr - was;	/* the guest may have had its interrupts off for some lines */
  if(was == now || late < 0 || late > 3) return 1;	/* or it was not known in time last time either */
  /* The last split is that of the status bar on screen, which stays where it is. */
  if(reg != 8 || now == END || was == END || l[2].rcr == END || now >= l[2].rcr || now - was > MOVED || was - now > MOVED) return 0;
  return 2;
}

/* Copy the last entry to frame l, which is on display or comes next, after a write to
 * register reg. The guest takes some lines to write BXR and BYR byte by byte, and the display
 * may get to the split meanwhile. So keep the old values until the new ones are complete. The
 * recorded frame has the right ones in any case. */
#define ALL 0	/* for reg: what was held */
static void update(Split *l, int reg)
{
  Split *to = find(l);
  int step = 1;
  if(!to || (count == 1 && reg != 5 && !(step = in_step(l, reg)))) return;
  Split new = rec[count-1];
  /* The entry starts out with what the end of the last frame or the split before had. Sapphire
   * turns the sprites off for its status bar, and its VBlank handler sets the scroll first and turns
   * them on later. If the display starts in between, it must not take the old value for the new one. */
  if(reg != 5) new.disp = to->disp;
  /* Nor may it take what the last split left for the other scroll register. */
  if(count == 1) {
    if((reg == 5 || reg == 8) && step != 2) new.bxr = to->bxr;	/* it was left out before if the split moves */
    if(reg == 5 || reg == 7) new.byr = to->byr;
  }
  if(held & 1) new.bxr = to->bxr;
  if(held & 2) new.byr = to->byr;
  if(count > 1) {
    if(half(to->bxr, new.bxr)) new.bxr = to->bxr;
    if(new.byr & NO_BYR) {
      if(reg != 8 && reg != ALL) new.byr = to->byr;
    } else if(!(to->byr & NO_BYR) && half(to->byr, new.byr)) new.byr = to->byr;
  }
  u32 psw = irq_off();
  if(RP_LIVE == l || (LOW8(LOW_RP_READY) && RP_SPARE == l)) {
    /* The picture may start any time, and has to begin with the scroll and the split of the same frame. */
    if(step != 2) *to = new;
    else if(l != RP_LIVE || !LOW8(LOW_RP_STARTED)) {
      *to = new;
      l[1].rcr = due[match_of(l) - match] = due[match_of(rec) - match];
    }
  }
  irq_back(psw);
}

/* The last entry to the frame on display. If the guest is late, the frame before this one may still wait for its
 * VBlank. The guest has changed VRAM since, so that needs the new values too. */
static void show_entry(int reg)
{
  u32 psw = irq_off();
  Split *live = RP_LIVE, *next = LOW8(LOW_RP_READY) ? RP_SPARE : 0;
  irq_back(psw);
  update(live, reg);
  if(next) update(next, reg);
}

/* The game's routine has returned to the BIOS: what it did not write itself is right. */
void vdc_line_release(void)
{
  if(!held) return;
  held = 0;
  if(count) show_entry(ALL);
}

/* Sprites. The VDC copies its table of them from VRAM at the VBlank, on its own if the guest set that in
 * DCR. The 7up does so on the time of the display, and a guest that is behind may be just writing the
 * table: then some sprites are missing and others are there twice. So the 7up is only told to copy when
 * the guest gets to its own VBlank, where the table is complete. If the guest is on time and waits
 * for the display, it can be copied from where it is. Otherwise the guest goes on and soon writes
 * the next one, so the 7up gets a copy, above the 32K words of VRAM that a PC Engine has. */
#define SPRITES 0xFE00	/* two of 256 words, as the 7up may not have taken the last one */

static u32 copy_sprites(u32 from)
{
  static u8 other;
  u32 to = SPRITES + (other ^= 1) * 256;
  /* The 7up handler selects the register in SELECT when it returns, and takes CR from the guest's. */
  u8 select = SELECT;
  u16 cr = CR;
  if(cr & 0x1800) {	/* a step of more than 1 */
    CR = cr & ~0x1800;
    u32 psw = irq_off();
    write_cr();
    irq_back(psw);
  }
  SELECT = 0;
  out16(VDC_PORT, 0);
  out16(VDC_PORT+4, to);
  SELECT = 1;
  out16(VDC_PORT, 1);
  out16(VDC_PORT+4, from);
  SELECT = 2;
  out16(VDC_PORT, 2);
  for(int i = 256 / 8; i; --i) {
    out16(VDC_PORT+4, in16(VDC_PORT+4));
    out16(VDC_PORT+4, in16(VDC_PORT+4));
    out16(VDC_PORT+4, in16(VDC_PORT+4));
    out16(VDC_PORT+4, in16(VDC_PORT+4));
    out16(VDC_PORT+4, in16(VDC_PORT+4));
    out16(VDC_PORT+4, in16(VDC_PORT+4));
    out16(VDC_PORT+4, in16(VDC_PORT+4));
    out16(VDC_PORT+4, in16(VDC_PORT+4));
  }
  if(cr & 0x1800) {
    CR = cr;
    u32 psw = irq_off();
    write_cr();
    irq_back(psw);
  }
  /* The addresses of the guest. The one for reads was already one step further. */
  SELECT = 0;
  out16(VDC_PORT, 0);
  out16(VDC_PORT+4, vdc_regbuf[0]);
  SELECT = 1;
  out16(VDC_PORT, 1);
  out16(VDC_PORT+4, vdc_regbuf[1] - STEP);
  SELECT = select;
  out16(VDC_PORT, select);
  return to;
}

static void show_sprites(void)
{
  if(!(vdc_regbuf[15] & 0x10) && !LOW8(LOW_SAT)) return;
  LOW8(LOW_SAT) = 0;
  u32 from = vdc_regbuf[19];
  if(!g_cpu.frame_ready) from = copy_sprites(from);
  u32 psw = irq_off();
  out16(VDC_PORT, 19);
  out16(VDC_PORT+4, from);
  out16(VDC_PORT, SELECT);
  irq_back(psw);
}

/* The guest finished a frame: show its splits from the next VBlank on, or
 * now if the picture has not started yet. */
void vdc_frame_end(void)
{
  if(!count) return;
  show_sprites();
  rec[count].rcr = END;
  count = held = 0;
  Split *done = rec;
  u32 psw = irq_off();
  s32 ahead = done[1].rcr + *(volatile s16*)LOW_RP_BASE - ((in16(0x300) >> 5) & 511);
  Split *live = RP_LIVE;
  int moved = done[1].rcr - live[1].rcr;
  if(moved >= MOVED || moved <= -MOVED || ((done[0].byr + moved - live[0].byr) & 0x1FF)) moved = 0;
  /* If one of them has only the split of the status bar on screen, that must not move, so the old frame stays. */
  int other = moved && (done[2].rcr == END || live[2].rcr == END);
  if(LOW8(LOW_RP_STARTED) && !LOW8(LOW_RP_READY) && RP_NEXT == live + 1 && ahead >= 4 && !other) {
    /* The display has not got to a split yet, so it can still take the new ones. But its picture began with
     * the old scroll. If the first split follows a row of the tile map, as in Fray, it has to stay with that. */
    rec = live;
    if(moved) {
      done[0] = rec[0];
      done[1].rcr = rec[1].rcr;
      due[match_of(done) - match] = due[match_of(rec) - match];
    }
    RP_LIVE = done;
    RP_NEXT = done + 1;
    out16(VDC_PORT, 6);
    out16(VDC_PORT+4, done[1].rcr);
    out16(VDC_PORT, SELECT);
  } else if(LOW8(LOW_RP_STARTED)) {
    rec = RP_SPARE;
    RP_SPARE = done;
    LOW8(LOW_RP_READY) = 1;
  } else {
    rec = RP_LIVE;
    RP_LIVE = RP_NEXT = done;
    RP_DISP = done->disp;
    write_cr();
  }
  irq_back(psw);
}

/* A VBlank was delivered to the guest. */
void vdc_frame_start(void)
{
  vdc_frame_end();
  LOW8(LOW_BLANK_WAS) = 0;
  set_timing();
  *(volatile u16*)LOW_IDLED = 0;
  /* It calls into vce.S with r20 in use, see ext2.S. */
  u8 run = LOW8(LOW_RUN);
  LOW8(LOW_RUN) = 0;
  backdrop_update();
  LOW8(LOW_RUN) = run;
  rec[0] = (Split){FIRST, CR & DISP, vdc_regbuf[7], vdc_regbuf[8] & 0x1FF};
  count = 1;
  for(int i = 0; i < 3; ++i) match[i] = (struct Match){0, 0};
  byr_base = byr_prev = (vdc_regbuf[8] - 1) & 0x1FF;
  /* VSW + VDS, both of which count from zero, after the start of VSYNC. */
  s32 base = (vdc_regbuf[12] & 0x1F) + 1 + (vdc_regbuf[12] >> 8) + 2 - 0x40;
  *(volatile s16*)LOW_RP_BASE = base;
  /* A split at the end of the last frame may have left its scroll, which the VBlank handler is about to
   * change. If the picture starts before that, the display goes on with the values it has. */
  s32 lead = base + FIRST - LINES - ((in16(0x300) >> 5) & 511);
  if(RP_LIVE[1].rcr == END && (lead < 0 || lead >= START_LEAD)) RP_LIVE[0] = rec[0];
  *(volatile s16*)LOW_RP_TOP = top() + LINES - lines - RCR_OF(0) - RASTER_LEAD;
  SKEW = LAG = 0;
  if(LOW8(LOW_RP_LATE) == 2) LOW8(LOW_RP_LATE) = 0;
  schedule(POS, 0);
  s32 line = (vdc_regbuf[6] & 0x3FF) - 0x40;
  due[match_of(rec) - match] = (CR & 4) && line >= 0 && line < lines - top() ? line + 0x40 : END;
}

/* The VBlank interrupt was turned on or off. If the end of the frame falls in this instruction, it comes before the write,
 * and the interrupt depends on the old value. */
static void __attribute__((noinline)) blank_written(int ended)
{
  if(ended) LOW8(LOW_BLANK_WAS) |= 8;
  if(CR & 8) LOW8(LOW_BLANK_WAS) |= 1;
}

#if JIT
/* See vdc_late in jit.c. */
static inline s32 late_at(u32 from)
{
  extern struct { u32 at; s32 late; } jit_late_sites[64];
  int n = (from >> 1) & 63;
  return jit_late_sites[n].at == from ? jit_late_sites[n].late : 0;
}
#endif

/* The guest wrote register reg (5 to 8) with left cycles on its countdown,
 * late of which are for instructions after the write. If that is 0, from may be
 * the return address of a call that jit_late_sites knows. Returns the cycles to
 * take off the countdown because the next raster interrupt falls inside the
 * current span, or -1 if one is due and the span has to end. */
int vdc_line_write(int reg, s32 left, s32 late, u32 from)
{
  int over = g_cpu.frame_left <= 0;
  /* Handlers often write all registers whether they changed or not. */
  if(reg == 5) {
    if(CR == cr_now) return 0;
  } else if(reg == 6) {
    if(vdc_regbuf[6] == rcr_now) return 0;
    rcr_now = vdc_regbuf[6];
  } else if(over || !count || (reg == 7 && rec[count-1].bxr == vdc_regbuf[7])) return 0;
#if JIT
  if(!late) late = late_at(from);
#endif
  s32 elapsed = g_cpu.span - left;
  s32 pos = POS + elapsed - late;
  s32 cut = 0;

  if(reg == 6 || reg == 5) {
    static const u8 steps[4] = {1, 32, 64, 128};
    if(reg == 5) {
      STEP = steps[(CR >> 11) & 3];
      if((CR ^ cr_now) & 8) blank_written(!over && cr_now >= 0 && g_cpu.frame_left <= elapsed - late);
      cr_now = CR;
    }
    s32 old = g_cpu.raster_left;
    int due = 0;
    /* The VDC compares the line 3 cycles before the interrupt, and looks at the enable bit right before it. */
    if(old != NEVER && old <= elapsed - late + (reg == 6 ? 2 : 0)) {
      /* The previous one was due before this write. */
      u32 psw = irq_off();
      vdc_flags |= 4;
      g_cpu.irq_pend |= 2;
      irq_back(psw);
      due = 1;
    }
    schedule(over ? FRAME : pos, reg == 6 ? 2 : due ? 0 : -1);
    /* The countdown in progress still has to be taken off. */
    if(g_cpu.raster_left != NEVER) g_cpu.raster_left += elapsed - late;
    if(due) cut = -1;
    else if(g_cpu.raster_left < g_cpu.span) {
      /* The 7up handler leaves the span alone while C code runs. */
      cut = g_cpu.span - g_cpu.raster_left;
      g_cpu.span -= cut;
    }
    if(reg == 6) return cut;
  }

  s32 n = LINES;
  if(!over && count) {
    /* The BIOS runs in one go and games turn interrupts off, so a raster interrupt may come some lines late.
     * The handler means the line it asked for: Fray would show a line of its status bar in between. */
    n = pos - LAG - ((top() - 1) * LINE + RASTER_PHASE + LATCH);
    n = n < 0 ? 0 : n / LINE + 1;
  }
  u16 disp = CR & DISP;
  if(n < lines - top()) {
    Split *s = &rec[count-1];
    if(reg >= 7 || s->disp != disp) {
      if(n > (count > 1 ? s->rcr - RCR_OF(0) : 0)) {
        s[1] = *s;
        ++s;
        held = 0;
        byr_prev = byr_base;
        s->rcr = RCR_OF(n);
        s->byr = NO_BYR;
        ++count;
      }
      s->disp = disp;
      s->bxr = vdc_regbuf[7];
      if(reg == 8) {
        s->byr = vdc_regbuf[8] & 0x1FF;
        if(count > 1) {
          byr_base = (s->byr - n) & 0x1FF;
          if(byr_base == byr_prev) s->byr = NO_BYR;
        }
      }
      if(vdc_line_hold) held |= reg - 6;
      else {
        if(reg >= 7) held &= ~(reg - 6);
        show_entry(reg);
      }
    }
  }
  if(reg >= 7) return 0;

  u32 psw = irq_off();
  if(RP_LIVE[1].rcr == END || (n == 0 && !LOW8(LOW_RP_STARTED))) {
    if(RP_LIVE[1].rcr == END) RP_LIVE[0].disp = disp;
    RP_DISP = disp;
  }
  write_cr();
  irq_back(psw);
  return cut;
}

/* Up to want interrupts in a row, each of which sets BXR to base plus the next word of
 * table and RCR to the next line, which is the same as calling vdc_line_write each time.
 * rcr is the line of the first one, which writes BXR elapsed cycles into the span. Returns
 * how many were done. RCR itself is left to the caller. */
int vdc_line_run(s32 elapsed, int rcr, int want, const u8 *table, volatile u8 *index, int size, int base)
{
  typedef u32 __attribute__((may_alias)) Word;
  s32 n = POS + elapsed - ((top() - 1) * LINE + RASTER_PHASE + LATCH);
  if(g_cpu.frame_left <= 0 || !count || n < 0 || rcr < 0x40) return 0;
  n = n / LINE + 1;
  Split *s = &rec[count-1];
  u16 disp = CR & DISP;
  if(s->disp != disp || (count > 1 && s->rcr >= RCR_OF(n))) return 0;
  s32 room = lines - top() - 1 - (n > rcr - 0x40 ? n : rcr - 0x40);
  if(want > room) want = room;
  if(want <= 0) return 0;

  /* The same place in the frame on display, if that has the same splits so far */
  Split *l = RP_LIVE;
  struct Match *m = match_of(l);
  l = find(l);

  u32 y = *index, last = s->bxr, head = RCR_OF(n) | disp << 16;
  for(int left = want; left; --left, ++head) {
    u32 x = (base + (table[y] | table[(y + 1) & 0xFF] << 8)) & 0xFFFF;
    y = (y + 2) & 0xFF;
    if(y >= size) y = 0;
    if(x == last) continue;
    last = x;
    x |= (u32)NO_BYR << 16;
    ++s;
    ((Word*)s)[0] = head;
    ((Word*)s)[1] = x;
    if(l) {
      ++l;
      if(l->rcr == (head & 0xFFFF)) {
        ((Word*)l)[1] = x;
        l->disp = disp;
        ++m->rec;
        ++m->l;
      } else l = 0;
    }
  }
  if(s != &rec[count-1]) byr_prev = byr_base;
  count = s - rec + 1;
  *index = y;
  return want;
}

#if PCE_CD_MEMORY == 2
/* n raster interrupts on consecutive lines from guest line (RCR) on, which each set BYR to the next byte of table, with
 * high in the upper bits. The same as calling vdc_line_write each time. The interrupt on the line
 * before was the last to write. Returns 0 if that came too late. */
int vdc_line_rows(int line, int n, const u8 *table, int high)
{
  typedef u32 __attribute__((may_alias)) Word;
  Split *s = &rec[count-1], *l[2];
  int row = line - 0x40 + 1;	/* where the first takes effect */
  if(!count || g_cpu.frame_left <= 0 || row < 2 || row + n > lines - top()
     || (count > 1 && s->rcr >= RCR_OF(row))) return 0;
  /* The same place in the frame on display and in one that waits, see vdc_line_write */
  u32 psw = irq_off();
  l[0] = RP_LIVE;
  l[1] = LOW8(LOW_RP_READY) ? RP_SPARE : 0;
  irq_back(psw);
  struct Match *m[2];
  for(int i = 0; i < 2; ++i) if(l[i]) {
    m[i] = match_of(l[i]);
    l[i] = find(l[i]);
  }
  u32 head = RCR_OF(row) | s->disp << 16, bxr = s->bxr;
  int base = byr_base, prev = byr_prev;
  for(; n; --n, ++row, ++head) {
    u32 y = (high | *table++) & 0x1FF;
    prev = base;
    base = (y - row) & 0x1FF;
    if(base == prev) continue;	/* goes on counting */
    y = bxr | y << 16;
    ++s;
    ((Word*)s)[0] = head;
    ((Word*)s)[1] = y;
    for(int i = 0; i < 2; ++i) if(l[i]) {
      if((++l[i])->rcr == (head & 0xFFFF)) {
        ((Word*)l[i])[1] = y;
        ++m[i]->rec;
        ++m[i]->l;
      } else l[i] = 0;
    }
  }
  byr_base = base;
  byr_prev = prev;
  count = s - rec + 1;
  return 1;
}
#endif

/* The VRAM access mode 3 leaves the CPU no access while the background is read. The second one in a row then waits for
 * most of a line. Only ST1 and ST2 in the interpreter do so (_cpuop_st1_wait): hardly any game uses this mode. */
static int waits;
static s32 vram_free;	/* clock of the frame from which on the next access can end */
extern void cpuop_st1_im(void), cpuop_st2_im(void), cpuop_st1_wait(void), cpuop_st2_wait(void);

static int dot_clocks(void)
{
  int d = LOW8(LOW_VCE_CR) & 3;
  return d == 0 ? 4 : d == 1 ? 3 : 2;
}

static void set_waits(int on)
{
  u32 *op = (u32*)LOW_OPS;
  waits = on;
  vram_free = 0;
  op[0x13] = (op[0x13] & 0xFF000000) | (u32)(on ? cpuop_st1_wait : cpuop_st1_im);
  op[0x23] = (op[0x23] & 0xFF000000) | (u32)(on ? cpuop_st2_wait : cpuop_st2_im);
}

/* After ST1 or ST2 to port, with left cycles on the countdown. Returns how many more it takes. */
int vdc_wait(s32 left, int port)
{
  int reg = SELECT, d = dot_clocks(), wait = 0;
  if(reg > 2) return 0;
  s32 z = (POS + g_cpu.span - left) * 3;
  if(vram_free > z) {
    wait = (vram_free - z + 2) / 3;
    if(!g_cpu.speed) wait = (wait + 3) & ~3;
    z += wait * 3;
  }
  if(port == 3 && reg) {
    /* The VBlank interrupt comes 6 dots after the start of the display part. */
    s32 u = z + 6 * d, line = u / (3 * LINE), v = u % (3 * LINE);
    s32 end = (8 * ((vdc_regbuf[11] & 0x7F) + 1) + 18) * d, step = 4 * d;
    if(line >= top() && line < lines && (CR & DISP) && v < end) v = end;
    else v = (v + 3 + step - 1) / step * step;
    vram_free = line * (3 * LINE) + v + (reg == 2 ? 1 : 3) * d + 3;	/* 7 or 9 dots, less those 6 */
  }
  return wait;
}

/* What a frame takes over from the registers when it starts */
static void set_timing(void)
{
  vram_free = 0;
  u32 from = LOW8(LOW_VCE_CR) | (vdc_regbuf[11] & 0x7F) << 8 | (vdc_regbuf[9] & 3) << 16;
  if(from == timing_from) return;
  timing_from = from;
  int n = LOW8(LOW_VCE_CR) & 4 ? 263 : 262;
  if(n != lines) {
    g_cpu.frame_left += (n - lines) * LINE;
    lines = n;
    FRAME = n * LINE;
  }
  /* The raster interrupt comes 17 dots after the display part of a line, and the VBlank 6 after its start. */
  int d = dot_clocks(), clocks = (8 * ((vdc_regbuf[11] & 0x7F) + 1) + 11) * d - d / 2;
  phase = clocks < 600 ? 200 : clocks > 1320 ? 440 : clocks * 21846 >> 16;
  int on = (vdc_regbuf[9] & 3) == 3;
  if(on != waits) set_waits(on);
}
#endif
