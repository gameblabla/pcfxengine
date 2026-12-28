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
typedef struct {
  Split *rec;	/* being recorded */
  s32 next_due, due_extra;	/* from the next of them to the raster interrupt */
  s32 line_base_cyc;
  s32 last_x_lo;
  /* Values that took effect, or -1 */
  int cr_now, rcr_now;
  s32 sat_due, copy_due, arm_due;	/* cycles of the frame, or NEVER */
  s32 look_due, contact_due, over_due;	/* the same for sprites, see contact_look */
  /* BYR less the line for the last entry and the one before. A write that only
   * goes on counting from there needs no replay. */
  s16 count, byr_base, byr_prev, last_n;
  u16 last_vdr;
  /* RCR of the first raster interrupt that was due when the guest started the frame in each of the
   * splits[], or END. Many games set it for the next frame along with their last split. */
  u16 due[3];
  /* How far it was compared with each of the splits[]: entries of it and of the other.
   * Some effects have a split on every line, so do not start over each time. */
  struct Match { u16 ri, l; } match[3];
  s8 held;
} LineState;

static LineState rp;
/* Set while the BIOS writes BXR and BYR before it calls the raster interrupt routine of the game, which often
 * writes others a few lines later. The display could get there in between, so it keeps the old values
 * until then. held has 1 for BXR and 2 for BYR that were written like this. */
int vdc_line_hold;

#define rec rp.rec
#define count rp.count
#define match rp.match
#define due rp.due
#define byr_base rp.byr_base
#define byr_prev rp.byr_prev
#define held rp.held
#define cr_now rp.cr_now
#define rcr_now rp.rcr_now
#define sat_due rp.sat_due
#define copy_due rp.copy_due
#define arm_due rp.arm_due
#define look_due rp.look_due
#define contact_due rp.contact_due
#define over_due rp.over_due
#define due_extra rp.due_extra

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
  out16(VDC_PORT+4, (CR & 0xFF30) | 0x0C | RP_DISP);
  out16(VDC_PORT, SELECT);
}

/* Lines from the VBlank interrupt to the first line of the picture. */
static s32 top(void)
{
  s32 height = (vdc_regbuf[13] & 0x1FF) + 1;
  return lines - (height > 243 ? 243 : height);
}

int vram_mode;
#if JIT
extern u8 jit_retry;
void jit_close(u16 pc);
#endif
static u32 timing_from = ~0u;	/* the registers that set_timing used last */
static void set_timing(void) __attribute__((noinline));	/* at the end of this file, which leaves the others where they were */

static int burst;	/* neither background nor sprites in this frame, or -1 before that is decided */
static u8 sprites_new;	/* the VDC copied its sprites since the last frame started */
static void burst_check(s32 pos) __attribute__((noinline));

/* The Arcade build has little room, and nothing of this runs often. */
#ifdef __clang__
#define SMALL __attribute__((minsize))
#else
#define SMALL __attribute__((optimize("Os")))
#endif

/* Transfers of the VDC, see the end of this file */
static void due_raster(void);
static void due_next(void);
static void dma_reset(void);
static void dma_frame(s32 cycles, int all) __attribute__((noinline));
static int dma_write(int reg, s32 pos, s32 elapsed) __attribute__((noinline));
static int line_dots(void);
static int contact_change(s32 pos, u16 old) __attribute__((noinline));
static void load_sprites(u16 from);
static u8 sprite_mode;	/* of this frame */
static int sat_asked(void);
static u16 sat_from(void);
static u8 exact;	/* frames for which the guest may want to know of its sprites */
static u8 scrolls;	/* frames of the guest with a split that scrolls, less those without, up to 2 * STEADY */
/* Writes next to the VBlank count exactly, and frames start exactly on time. But a guest that is late needs an early raster
 * interrupt and a late start to keep its status bar in place. Valis asks for the interrupt for too many sprites in every
 * frame, and does not care when it comes. The split has to be there for some frames: a program that sets up the screen
 * may write BYR once in the middle of the picture. */
#define STEADY 4
#define BAR (scrolls >= STEADY)
#define EXACT (exact && !BAR)
static u8 sat_now;	/* the VDC copies the table in this VBlank */
static u8 sat_shot;	/* and the 7up has got a copy already */

SMALL static __attribute__((noinline)) void update_line_origin(u16 vdr)
{
  rp.last_vdr = vdr;
  s32 height = (vdr & 0x1FF) + 1;
  rp.line_base_cyc = (lines - (height > 243 ? 243 : height) - 1) * LINE + RASTER_PHASE;
  rp.last_x_lo = 0x40000000;
}

static inline __attribute__((always_inline)) void sync_line_origin(void)
{
  u16 vdr = vdc_regbuf[13];
  if(vdr != rp.last_vdr) update_line_origin(vdr);
}

static inline void reset_line_origin(void)
{
  update_line_origin(vdc_regbuf[13]);
}

SMALL static __attribute__((noinline)) void update_next_due(void)
{
  s32 t = sat_due < copy_due ? sat_due : copy_due;
  if(arm_due < t) t = arm_due;
  if(look_due < t) t = look_due;
  if(contact_due < t) t = contact_due;
  if(over_due < t) t = over_due;
  rp.next_due = t;
}

/* Schedule the next raster interrupt more than margin cycles after guest cycle pos of the frame. */
static inline __attribute__((always_inline)) void schedule(s32 pos, int margin)
{
  s32 line = (vdc_regbuf[6] & 0x3FF) - 0x40;
  g_cpu.raster_left = NEVER;
  if(!(CR & 4) || line < 0 || line >= lines) return;
  sync_line_origin();
  s32 t = rp.line_base_cyc + line * LINE;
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
  *(volatile s32*)LOW_VRAM_REQ = 0x80000000;
  *(volatile s32*)LOW_VRAM_MAX = 9;
  vram_mode = 0;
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
  dma_reset();
  reset_line_origin();
  write_cr();
  out16(VDC_PORT, 6);
  out16(VDC_PORT+4, END);
  out16(VDC_PORT, 15);
  out16(VDC_PORT+4, 0);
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

SMALL static __attribute__((noinline)) Split *find_slow(Split *l, struct Match *m, int last)
{
  int i = m->ri, j = m->l;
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
  m->ri = i;
  m->l = j;
  return found;
}

/* The entry of frame l for the last one recorded, or 0 if the splits so far are not
 * the same. */
static inline __attribute__((always_inline)) Split *find_at(Split *l, struct Match *m, int last)
{
  if(m->ri == last && rec[m->ri].rcr == l[m->l].rcr) return &l[m->l];
  return find_slow(l, m, last);
}

static Split *find(Split *l)
{
  return find_at(l, match_of(l), count - 1);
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
SMALL static __attribute__((noinline)) int in_step(Split *l, int reg)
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
  struct Match *m = match_of(l);
  int last = count - 1;
  Split *to = find_at(l, m, last);
  if(!to) return;
  int step = 1;
  if(!last && reg != 5 && !(step = in_step(l, reg))) return;
  typedef u32 __attribute__((may_alias)) Word;
  const Word *src = (const Word*)&rec[last];
  union { Split s; Word w[2]; } nw;
  nw.w[0] = src[0];
  nw.w[1] = src[1];
  Split new = nw.s;
  /* The entry starts out with what the end of the last frame or the split before had. Sapphire
   * turns the sprites off for its status bar, and its VBlank handler sets the scroll first and turns
   * them on later. If the display starts in between, it must not take the old value for the new one. */
  if(reg != 5) new.disp = to->disp;
  /* Nor may it take what the last split left for the other scroll register. */
  if(!last) {
    if((reg == 5 || reg == 8) && step != 2) new.bxr = to->bxr;	/* it was left out before if the split moves */
    if(reg == 5 || reg == 7) new.byr = to->byr;
  }
  if(held & 1) new.bxr = to->bxr;
  if(held & 2) new.byr = to->byr;
  if(last) {
    if(half(to->bxr, new.bxr)) new.bxr = to->bxr;
    /* A write that continues the line counter is still a possible half-write.
     * Compare the actual value before NO_BYR hides its low byte. Otherwise
     * moving a reload down one line can cancel it in the old frame, which
     * has no entry on the next line to take its place. */
    if(new.byr & NO_BYR) {
      if((reg != 8 && reg != ALL) || half(to->byr, vdc_regbuf[8] & 0x1FF)) new.byr = to->byr;
    } else if(!(to->byr & NO_BYR) && half(to->byr, new.byr)) new.byr = to->byr;
  }
  const Word *tw = (const Word*)to;
  nw.s = new;
  if(step != 2 && tw[0] == nw.w[0] && tw[1] == nw.w[1]) return;
  u32 psw = irq_off();
  if(RP_LIVE == l || (LOW8(LOW_RP_READY) && RP_SPARE == l)) {
    /* The picture may start any time, and has to begin with the scroll and the split of the same frame. */
    if(step != 2) {
      ((Word*)to)[0] = nw.w[0];
      ((Word*)to)[1] = nw.w[1];
    } else if(l != RP_LIVE || !LOW8(LOW_RP_STARTED)) {
      ((Word*)to)[0] = nw.w[0];
      ((Word*)to)[1] = nw.w[1];
      l[1].rcr = due[m - match] = due[match_of(rec) - match];
    }
  }
  irq_back(psw);
}

/* The last entry to the frame on display. If the guest is late, the frame before this one may still wait for its
 * VBlank. The guest has changed VRAM since, so that needs the new values too. */
static inline __attribute__((always_inline)) void show_entry(int reg)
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

/* Access to VRAM behind the back of the guest, in steps of 1. The 7up handler selects the register in SELECT when it
 * returns, and takes CR from the guest's. */
SMALL static u16 vram_open(void)
{
  u16 cr = CR;
  if(cr & 0x1800) {
    CR = cr & ~0x1800;
    u32 psw = irq_off();
    write_cr();
    irq_back(psw);
  }
  return cr;
}

SMALL static __attribute__((noinline)) void vram_reg(int reg, u32 value)
{
  SELECT = reg;
  out16(VDC_PORT, reg);
  out16(VDC_PORT+4, value);
}

static inline void vram_data(void)
{
  SELECT = 2;
  out16(VDC_PORT, 2);
}

SMALL static void vram_close(u16 cr, u8 select)
{
  if(cr & 0x1800) {
    CR = cr;
    u32 psw = irq_off();
    write_cr();
    irq_back(psw);
  }
  /* The addresses of the guest. The one for reads was already one step further. */
  vram_reg(0, vdc_regbuf[0]);
  vram_reg(1, vdc_regbuf[1] - STEP);
  SELECT = select;
  out16(VDC_PORT, select);
}

static const u16 *loaded(void);

static inline void mark_sprite(u8 *bits, u16 y, u16 pattern, u16 attr)
{
  int h = (attr >> 12) & 3, wide = (attr >> 8) & 1;
  int row = (y & 1023) - 64;
  if(row >= LINES || row + (h < 2 ? 16 << h : 64) <= 0) return;
  int code = (pattern >> 1) & 511;
  int cells = h == 0 ? 1 : h == 1 ? 5 : 0x55;
  int align = h == 0 ? 7 : h == 1 ? 5 : 1;
  bits[code >> 3] |= (cells + (wide ? cells << 1 : 0)) << (code & align & ~wide);
}

static u8 *begin_patterns(void)
{
  /* Clear READY before reading LIVE so VBlank cannot swap buffers underneath us. */
  LOW8(LOW_PAT_READY) = 0;
  u8 *bits = (u8*)(LOW_PATTERNS + (LOW8(LOW_PAT_LIVE) ^ 64));
  fill32(bits, 0, 64);
  return bits;
}

static void scan_patterns(u16 from)
{
  u8 *bits = begin_patterns();
  const u16 *s = loaded();
  if(s) {
    for(int i = 0; i < 256; i += 4)
      mark_sprite(bits, s[i], s[i+2], s[i+3]);
    return;
  }
  u8 select = SELECT;
  u16 cr = vram_open();
  vram_reg(1, from);
  vram_data();
  for(int i = 0; i < 256; i += 4) {
    u16 y = in16(VDC_PORT+4);
    in16(VDC_PORT+4);
    u16 pattern = in16(VDC_PORT+4);
    u16 attr = in16(VDC_PORT+4);
    mark_sprite(bits, y, pattern, attr);
  }
  vram_close(cr, select);
}

static u32 copy_sprites(u32 from)
{
  static u8 other;
  u32 to = SPRITES + (other ^= 1) * 256;
  u8 select = SELECT;
  u16 cr = vram_open();
  const u16 *s = loaded();
  vram_reg(0, to);
  if(!s) vram_reg(1, from);
  vram_data();
  /* Record the cells of each visible sprite in the next display mask so
   * a late VBlank handler waits before overwriting live sprite patterns. */
  u8 *bits = begin_patterns();
  for(int i = 0; i < 256; i += 4) {
    u16 y = s ? s[i] : in16(VDC_PORT+4);
    u16 x = s ? s[i+1] : in16(VDC_PORT+4);
    u16 pattern = s ? s[i+2] : in16(VDC_PORT+4);
    u16 attr = s ? s[i+3] : in16(VDC_PORT+4);
    out16(VDC_PORT+4, y);
    out16(VDC_PORT+4, x);
    out16(VDC_PORT+4, pattern);
    out16(VDC_PORT+4, attr);
    mark_sprite(bits, y, pattern, attr);
  }
  vram_close(cr, select);
  return to;
}

static void tell_sprites(u32 from, int late)
{
  u32 psw = irq_off();
  LOW8(LOW_PAT_READY) = 1;
  LOW8(LOW_SAT_WAIT) = late;
  out16(VDC_PORT, 19);
  out16(VDC_PORT+4, from);
  out16(VDC_PORT, SELECT);
  irq_back(psw);
}

SMALL static void show_sprites(void)
{
  if(!sat_asked()) return;
  sprites_new = sat_now = 1;
  u32 from = sat_from();
  if(sat_shot) {
    sat_shot = 0;
    return;
  }
  load_sprites(from);
  int late = !g_cpu.frame_ready;
  if(late) from = copy_sprites(from);
  else scan_patterns(from);
  tell_sprites(from, late);
}

/* The guest finished a frame: show its splits from the next VBlank on, or
 * now if the picture has not started yet. */
void vdc_frame_end(void)
{
  if(!count) return;
  show_sprites();
  rec[count].rcr = END;
  int i = 1;
  while(i < count && still(&rec[i])) ++i;
  if(i == count) scrolls -= scrolls != 0;
  else if(scrolls < 2 * STEADY) ++scrolls;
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
  s32 cycles = FRAME;
  int dots = lines * line_dots();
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
  reset_line_origin();
  schedule(POS, 0);
  dma_frame(cycles, dots);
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
extern s32 jit_late_at(u32 from);	/* see vdc_late in jit.c */
#endif

static inline __attribute__((always_inline)) s32 line_of(s32 pos)
{
  sync_line_origin();
  s32 x = pos - LAG - (rp.line_base_cyc + LATCH);
  if(x < 0) return 0;
  if((u32)(x - rp.last_x_lo) < LINE) return rp.last_n;
  s32 n = x / LINE + 1;
  rp.last_x_lo = (n - 1) * LINE;
  rp.last_n = n;
  return n;
}

static inline __attribute__((always_inline)) void record_entry(int reg, s32 n, u16 disp)
{
  Split *s = &rec[count-1];
  if(reg >= 7 || s->disp != disp) {
    if(n > (count > 1 ? s->rcr - RCR_OF(0) : 0)) {
      typedef u32 __attribute__((may_alias)) Word;
      const Word *sw = (const Word*)s;
      Word *dw = (Word*)(s + 1);
      dw[0] = sw[0];
      dw[1] = sw[1];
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

#if PCE_CD_MEMORY == 2
SMALL
#endif
static __attribute__((noinline)) int line_write_ctl(int reg, s32 left, s32 late, u32 from)
{
  static const u8 steps[4] = {1, 32, 64, 128};
  int over = g_cpu.frame_left <= 0;
#if JIT
  if(!late) late = jit_late_at(from);
#endif
  s32 elapsed = g_cpu.span - left;
  s32 pos = POS + elapsed - late;
  s32 cut = 0, cr_old = CR;
  if(reg == 5) {
    STEP = steps[(CR >> 11) & 3];
    if(burst < 0 && !over) burst_check(pos);
    cr_old = cr_now;
    if((CR ^ cr_now) & 8) blank_written(!over && cr_now >= 0 && g_cpu.frame_left <= elapsed - late);
    cr_now = CR;
    if(CR & 3) {
      exact = 255;
      if(!BAR) LOW8(LOW_HOLD) = 255;
    }
    LOW8(LOW_SYNC) = CR & 3;
  }
  due_raster();
  s32 old = g_cpu.raster_left;
  int is_due = 0;
  /* The VDC compares the line 3 cycles before the interrupt, and looks at the enable bit right before it. */
  if(old != NEVER && old <= elapsed - late + (reg == 6 ? 2 : 0)) {
    /* The previous one was due before this write. */
    u32 psw = irq_off();
    vdc_flags |= 4;
    g_cpu.irq_pend |= 2;
    irq_back(psw);
    is_due = 1;
  }
  schedule(over ? FRAME : pos, reg == 6 ? 2 : is_due ? 0 : -1);
  /* The countdown in progress still has to be taken off. */
  if(g_cpu.raster_left != NEVER) g_cpu.raster_left += elapsed - late;
  if((CR ^ cr_old) & 0x43 && contact_change(pos, cr_old)) is_due = 1;
  due_next();
  if(is_due) cut = -1;
  else if(g_cpu.raster_left < g_cpu.span) {
    /* The 7up handler leaves the span alone while C code runs. */
    cut = g_cpu.span - g_cpu.raster_left;
    g_cpu.span -= cut;
  }
  if(reg == 6) return cut;

  s32 n = !over && count ? line_of(pos) : LINES;
  u16 disp = CR & DISP;
  if(n < lines - top()) record_entry(reg, n, disp);

  u32 psw = irq_off();
  if(RP_LIVE[1].rcr == END || (n == 0 && !LOW8(LOW_RP_STARTED))) {
    if(RP_LIVE[1].rcr == END) RP_LIVE[0].disp = disp;
    RP_DISP = disp;
  }
  write_cr();
  irq_back(psw);
  return cut;
}

/* The guest wrote register reg (5 to 8) with left cycles on its countdown,
 * late of which are for instructions after the write. If that is 0, from may be
 * the return address of a call that jit_late_at knows. Returns the cycles to
 * take off the countdown because the next raster interrupt falls inside the
 * current span, or -1 if one is due and the span has to end. */
int vdc_line_write(int reg, s32 left, s32 late, u32 from)
{
  /* Handlers often write all registers whether they changed or not. */
  if(reg == 5) {
    if(CR == cr_now) return 0;
    return line_write_ctl(reg, left, late, from);
  }
  if(reg == 6) {
    if(vdc_regbuf[6] == rcr_now) return 0;
    rcr_now = vdc_regbuf[6];
    return line_write_ctl(reg, left, late, from);
  }
  if(reg >= 15) {
#if JIT
    if(!late) late = jit_late_at(from);
#endif
    s32 elapsed = g_cpu.span - left;
    return dma_write(reg, POS + elapsed - late, elapsed);
  }
  if(g_cpu.frame_left <= 0 || !count || (reg == 7 && rec[count-1].bxr == vdc_regbuf[7])) return 0;
#if JIT
  if(!late) late = jit_late_at(from);
#endif
  s32 pos = POS + (g_cpu.span - left) - late;
  s32 n = line_of(pos);
  if(n < lines - top()) record_entry(reg, n, CR & DISP);
  return 0;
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
        ++m->ri;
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
        ++m[i]->ri;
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

/* The CPU waits for the VRAM. The VDC does an access in the next slot that the background and the sprites leave
 * free, and the CPU can end the one after that only when it is done. The turbo-tests (docs/huc6270.md, section 9) describe the
 * slots. Only the interpreter waits, see _vdc_w_wait in late.S: loops that fill VRAM are translated.
 * In the access modes 0 to 2 the time that the sprites take is left out. */
int vram_mode;		/* of this frame, jit.c reads it too */
static int phase_rest;	/* clocks that phase leaves out */
static s32 vram_free;	/* mode 3: clock of the frame from which on the next access can end */
u16 mwr_late;		/* $100 + the old MWR, if the guest wrote it with the end of the frame */
static struct { u16 y, end; u8 cells; } sprite_at[64];	/* lines of the sprites, for mode 3 */

#define VRAM_REQ (*(volatile s32*)LOW_VRAM_REQ)
#define VRAM_MAX (*(volatile s32*)LOW_VRAM_MAX)
#define LINE_CLOCKS (3 * LINE)

static int dot_clocks(void)
{
  int d = LOW8(LOW_VCE_CR) & 3;
  return d == 0 ? 4 : d == 1 ? 3 : 2;
}

/* The dot where the display part of a line starts */
static inline int display_dot(int d)
{
  return (d == 3 ? 18 : 10) + 8 * ((vdc_regbuf[10] & 0x7F) + 1);
}

/* The clock of the line in the middle of dot n */
static inline int dot_clock(int n, int d)
{
  return 2 + n * d + (d + 1) / 2;
}

/* The clock of the line where the frame of the guest starts: that of the VBlank interrupt. But what a guest can see is how far the
 * raster interrupt is, and that is a third or two of a cycle early (phase). It is taken up to a cycle later. */
static inline int frame_clock(int l, int d)
{
  return dot_clock(l + 6, d) + phase_rest + 1;
}

/* A frame without background and sprites, which is decided in the line before the vertical display start. */
static int is_burst(s32 z, u16 cr)
{
  if(burst < 0) {
    int d = dot_clocks(), l = display_dot(d);
    s32 at = (top() - (vdc_regbuf[12] >> 8) - 3) * LINE_CLOCKS + 2 + (l - 1) * d + (d == 3) - 2;
    if(z + frame_clock(l, d) <= at) return 0;
    burst = !(cr & DISP);
  }
  return burst;
}

/* CR changes at guest cycle pos. */
static void burst_check(s32 pos)
{
  is_burst(3 * pos, cr_now);
}

/* Dots that the VDC reads sprites for in a line, for the row that comes next */
static int sprite_dots(int line, int free)
{
  static const u8 dots[4] = {4, 4, 8, 16};
  int row = line - top() + 1 + 64, cells = 0, cost = dots[(vdc_regbuf[9] >> 2) & 3];
  if(row < 64 || line >= lines - 1) return 0;
  for(int i = 0; i < 64 && cells < 16; ++i)
    if(row >= sprite_at[i].y && row < sprite_at[i].end) cells += sprite_at[i].cells;
  if(cells > 16) cells = 16;
  cells *= cost;
  return cells < free ? cells : free;
}

/* When can the CPU go on after an access that ended in clock z of the frame? The VDC does not count some dots
 * after the sync. Without them the slots are in the same dots of every character, across lines. */
static int sat_f, sat_m, copy_f, copy_m;	/* active dots of the frame in which transfers have the VRAM */
static u8 vram_held;	/* the access waits for the table of sprites */

static s32 vram_done(s32 z, int kind)
{
  int d = dot_clocks();
  int skip = d == 4 ? 5 : d == 3 ? 7 : 2, all = d == 4 ? 336 : d == 3 ? 448 : 680;
  int l = display_dot(d), width = 8 * ((vdc_regbuf[11] & 0x7F) + 1);
  int origin = frame_clock(l, d);
  int from = l + 2 - skip, to = l + width + 18 - skip;	/* the background: after the first dot, up to the second */
  int first = top(), rows = !is_burst(z, CR), mode = vram_mode, ahead = mode == 3 ? 4 : 0;
  z += origin - (kind == 3) - (g_cpu.speed ? 0 : 3);
  int line = z / LINE_CLOCKS, n = (z % LINE_CLOCKS + 3 - dot_clock(0, d) + d - 1) / d;
  int t = n < 2 ? n : n < skip + 2 ? 2 : n - skip;
again:
  for(;;) {
    int c = t + skip - 2;
    t += mode == 3 ? (2 - c) & 3 : c & 1;
    while(t >= all) {
      t -= all;
      ++line;
    }
    if(!mode || !rows) break;
    int x = t + ahead;
    if(line >= first && line < lines && x > from && x <= to) {
      if(mode == 3) {
        t = to + 1 - ahead;
        continue;
      }
      c = (6 - (t + skip - 2)) & 7;
      if(!c) break;
      t += c;
      continue;
    }
    if(mode != 3) break;
    int free = all - width - 16;
    if(free < 0) free = 0;
    int end = to + sprite_dots(line, free);
    if(x > to && x <= end) {
      t = end + 1 - ahead;
      continue;
    }
    end = to + sprite_dots(line - 1, free) - all;
    if(x > end) break;
    t = end + 1 - ahead;
  }
  int at = line * all + t;
  if((at >= sat_f && at < sat_m) || (at >= copy_f && at < copy_m)) {
    if(at >= sat_f && at < sat_m) {
      vram_held = 1;
      at = sat_m;
    } else at = copy_m;
    line = at / all;
    t = at % all;
    goto again;
  }
  t += kind == 2 ? mode == 3 ? 7 : 3 : mode == 3 ? 9 : mode ? 5 : 4;
  if(t >= all) {
    t -= all;
    ++line;
  }
  return line * LINE_CLOCKS + dot_clock(t < 2 ? t : t + skip, d) + 3 - origin;
}

/* The countdown is left. */
static s32 vram_until(s32 now, s32 left)
{
  return VRAM_MAX < 0 ? vram_free : vram_done(now - 3 * (VRAM_REQ - left), LOW8(LOW_VRAM_KIND));
}

#if JIT
#define CLOSE(pc) jit_close(pc)
#else
#define CLOSE(pc)
#endif

static void vram_max(void)
{
  VRAM_MAX = vram_mode == 3 ? -1 : vram_mode ? 28 : 9;	/* in mode 0 it can be more right after the sync, which is left out */
}
static void vram_idle(s32 now);
static void sat_shoot(void);

/* Before an access ends. pc is that of the next instruction. Returns how many cycles more it takes. */
int vdc_wait(s32 left, u16 pc)
{
  CLOSE(pc);
  s32 now = 3 * (POS + g_cpu.span - left), wait = vram_until(now, left) - now;
  if(wait <= 0) return 0;
  wait = (wait + 2) / 3;
  return g_cpu.speed ? wait : (wait + 3) & ~3;
}

/* The status is read a bit before the access ends. */
int vdc_busy(s32 left, u16 pc)
{
  CLOSE(pc);
  s32 now = 3 * (POS + g_cpu.span - left);
  return now - (g_cpu.speed ? 1 : 16) < vram_until(now, left) ? 0x40 : 0;
}

/* After an access in mode 3 */
void vdc_request(s32 left, u16 pc)
{
  CLOSE(pc);
  s32 now = 3 * (POS + g_cpu.span - left);
  vram_held = 0;
  vram_free = vram_done(now, LOW8(LOW_VRAM_KIND));
  if(vram_held) sat_shoot();
  vram_idle(now);
}

/* The sprites that the VDC copies now, see show_sprites */
static void find_sprites(void)
{
  u8 select = SELECT;
  for(int i = 0; i < 64; ++i) {
    u16 word[2];
    for(int k = 0; k < 2; ++k) {
      SELECT = 1;
      out16(VDC_PORT, 1);
      out16(VDC_PORT+4, vdc_regbuf[19] + 4 * i + 3 * k);
      SELECT = 2;
      out16(VDC_PORT, 2);
      word[k] = in16(VDC_PORT+4);
    }
    int size = (word[1] >> 12) & 3;
    sprite_at[i].y = word[0] & 0x3FF;
    sprite_at[i].end = sprite_at[i].y + (size == 0 ? 16 : size == 1 ? 32 : 64);
    sprite_at[i].cells = word[1] & 0x100 ? 2 : 1;
  }
  SELECT = 1;
  out16(VDC_PORT, 1);
  out16(VDC_PORT+4, vdc_regbuf[1] - STEP);
  SELECT = select;
  out16(VDC_PORT, select);
}

/* What a frame takes over from the registers when it starts */
static void set_timing(void)
{
  int mwr = mwr_late ? mwr_late : vdc_regbuf[9];
  mwr_late = 0;
  burst = -1;
  sprite_mode = (mwr >> 2) & 3;
  mwr &= 3;
  if(mwr == 3 && (vram_mode != 3 || sprites_new)) find_sprites();
  sprites_new = 0;
  vram_free = VRAM_MAX < 0 && vram_free > 3 * FRAME ? vram_free - 3 * FRAME : 0;
  if(mwr != vram_mode) {
#if JIT
    if(mwr == 3 || vram_mode == 3) jit_retry = 1;
#endif
    vram_mode = mwr;
  }
  vram_max();
  u32 from = LOW8(LOW_VCE_CR) | (vdc_regbuf[11] & 0x7F) << 8;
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
  phase_rest = clocks % 3;
}

/* Transfers. The 7up would do them on the time of the display, and tell the guest at any place of its frame. So the
 * VDC of the guest is all here: it has the VRAM from one dot to another (sat_f to sat_m, copy_f to copy_m), and its
 * interrupts come when guest time gets there. The turbo-tests (docs/huc6270.md, sections 10 and 11) have the rules.
 * Dots are counted without those that the VDC skips after the sync, from the first line of the VBlank on. */
#define DCR vdc_regbuf[15]
#define SAT_WORDS 256
#define ARM 30	/* cycles before the end of the frame, see exact */
#define UNDO 128

static u8 copy_waits;	/* for the VBlank */
static u8 sat_armed;	/* sat_f is that of the next VBlank */
static s8 sat_fixed;	/* the VDC has decided: 0 or 1, else -1 */
static u8 addr_fixed;
static u16 sat_addr, dvssr_was, dcr_was;
static struct {
  int words, from, d_from, s_dir, d_dir;	/* as many as were copied, and from where to where */
  int first;		/* dot in which the first starts */
  u8 has;		/* the first one had been read before */
  u8 cut;		/* the picture ended it */
  u8 limited;		/* or would */
  u16 data;		/* that word */
} copy;
static u16 undo[UNDO], copy_reg_was[3];	/* SOUR, DESR and LENR before a write */

static struct { int d, skip, all, l, e, word; s32 origin; } dots;

SMALL static int line_dots(void)
{
  int d = dot_clocks();
  return d == 4 ? 336 : d == 3 ? 448 : 680;
}

SMALL static void set_dots(void)
{
  int d = dots.d = dot_clocks();
  dots.skip = d == 4 ? 5 : d == 3 ? 7 : 2;
  dots.all = line_dots();
  dots.l = display_dot(d);
  dots.e = dots.l + 8 * ((vdc_regbuf[11] & 0x7F) + 1);
  dots.word = vram_mode == 3 ? 8 : 4;
  dots.origin = frame_clock(dots.l, d);
}

/* Clock of an active dot: where it starts for the control part of the VDC, or the middle */
SMALL static s32 control_edge(int at)
{
  int t = at % dots.all;
  return at / dots.all * LINE_CLOCKS + 2 + (t <= 2 ? t : t + dots.skip) * dots.d + (dots.d == 3);
}

SMALL static s32 pixel_edge(int at)
{
  return control_edge(at) - (dots.d == 3) + (dots.d + 1) / 2;
}

/* The cycle of the frame in which the CPU sees what happens in this clock */
SMALL static s32 cycle_of(s32 clock)
{
  return (clock - dots.origin + 2) / 3;
}

/* The next dot in which a word can start */
SMALL static int word_dot(int at)
{
  int c = at + dots.skip - 2;
  return at + (dots.word == 8 ? (1 - c) & 7 : (3 - c) & 3);
}

/* The same for a request that ends in clock z */
SMALL static int word_after(s32 z)
{
  int t = (z % LINE_CLOCKS - 2) / dots.d - dots.skip - 2;
  int at = word_dot(z / LINE_CLOCKS * dots.all + (t < 0 ? 0 : t));
  while(control_edge(at) - 3 < z) at = word_dot(at + 1);
  return at;
}

static inline int word_end(int first, int words)
{
  return first + words * dots.word + dots.word / 2 + 2;
}

/* What ends next, a transfer or the time up to the raster interrupt, is in raster_left. due_raster takes the transfer out. */
SMALL static void due_raster(void)
{
  if(!LOW8(LOW_DUE)) return;
  LOW8(LOW_DUE) = 0;
  g_cpu.raster_left += due_extra;
}

SMALL static void due_from(s32 pos)
{
  s32 t = rp.next_due;
  if(t == NEVER) return;
  t -= pos;
  if(t >= g_cpu.raster_left) return;
  due_extra = g_cpu.raster_left - t;
  g_cpu.raster_left = t;
  LOW8(LOW_DUE) = 1;
}

SMALL static void due_next(void)
{
  due_from(POS);
}

/* What to take off the countdown for it */
SMALL static int due_cut(int any)
{
  due_next();
  if(any) return -1;
  if(g_cpu.raster_left >= g_cpu.span) return 0;
  s32 cut = g_cpu.span - g_cpu.raster_left;
  g_cpu.span -= cut;
  return cut;
}

SMALL static void vdc_flag(int bit)
{
  u32 psw = irq_off();
  vdc_flags |= bit;
  g_cpu.irq_pend |= 2;
  irq_back(psw);
}

/* The table that the VDC copies in the next VBlank */
SMALL static void sat_arm(void)
{
  if(sat_armed || !count || !((DCR & 0x10) || LOW8(LOW_SAT))) return;
  set_dots();
  sat_armed = 1;
  sat_f = lines * dots.all + dots.l - dots.skip + (dots.word == 8 ? 1 : 3);
  sat_m = word_end(sat_f, SAT_WORDS);
  if(VRAM_MAX >= 0) vram_free = 0;
  VRAM_MAX = -1;
}

/* Sprites that touch, and too many of them. The 7up could tell, but only when it draws them, and the guest may be ahead of
 * the display or behind it. So look for them here, only if the guest wants to know: with its table as the VDC copied it, and at the start of the
 * picture, when the patterns are ready. Only what comes next is needed, as a flag stays until the guest reads it. */
static u16 table[256];
static u8 table_ready;
static u8 most_cells;	/* no row has more sprite cells than this */
static u16 table_at;	/* where the VDC copied it from */
static int layer_row;	/* a row that began before CR changed */
static u16 layer_was;	/* CR then */

static inline int sprite_height(const u16 *s)
{
  int size = (s[3] >> 12) & 3;
  return size == 0 ? 16 : size == 1 ? 32 : 64;
}

/* The table that load_sprites read right before, if it did */
static const u16 *loaded(void)
{
  return table_ready ? table : 0;
}

static s8 sprite_rows[LINES + 1];	/* shared by load_sprites and next_over */

SMALL static void load_sprites(u16 from)
{
  table_at = from;
  table_ready = exact != 0;
  if(!exact) return;
  u8 select = SELECT;
  u16 cr = vram_open();
  vram_reg(1, from);
  vram_data();
  u8 *cells = (u8*)sprite_rows;	/* that touch each 16 lines of the picture */
  int most = 0;
  for(int k = 0; k <= LINES / 16; ++k) cells[k] = 0;
  for(u16 *s = table; s < table + 256; s += 4) {
    s[0] = in16(VDC_PORT+4);
    s[1] = in16(VDC_PORT+4);
    s[2] = in16(VDC_PORT+4);
    s[3] = in16(VDC_PORT+4);
    int first = (s[0] & 0x3FF) - 64, last = first + sprite_height(s) - 1;
    if(last < 0 || first >= LINES) continue;
    if(first < 0) first = 0;
    if(last >= LINES) last = LINES - 1;
    for(int k = first >> 4; k <= last >> 4; ++k) {
      cells[k] += 1 + ((s[3] >> 8) & 1);
      if(cells[k] > most) most = cells[k];
    }
  }
  most_cells = most;
  vram_close(cr, select);
}

/* The opaque dots of a sprite in a line of it, from the left in bit 31 on. Only so many cells are drawn. */
SMALL static u32 sprite_line(const u16 *s, int line, int cells)
{
  int height = sprite_height(s), wide = (s[3] >> 8) & 1;
  int code = (s[2] >> 1) & 0x3FF & ~(wide | (height == 16 ? 0 : height == 32 ? 2 : 6));
  if(s[3] & 0x8000) line = height - 1 - line;
  int at = code * 64 + (line >> 4) * 128 + (line & 15);
  int plane = 0, planes = 4;
  if(sprite_mode == 1) {
    planes = 2;
    plane = (s[2] & 1) * 2;
  }
  u32 all = 0;
  for(int c = 0; c <= wide && c < cells; ++c) {
    int from = at + ((s[3] & 0x800 ? wide - c : c) + 0) * 64;
    u32 w = 0;
    for(int p = plane; p < plane + planes; ++p) {
      vram_reg(1, from + p * 16);
      vram_data();
      w |= in16(VDC_PORT+4);
    }
    w &= 0xFFFF;
    if(s[3] & 0x800) {
      u32 r = 0;
      for(int i = 0; i < 16; ++i) r |= ((w >> i) & 1) << (15 - i);
      w = r;
    }
    all |= w << (c ? 0 : 16);
  }
  return all;
}

/* Cells that fit in a row */
SMALL static int cell_limit(void)
{
  static const u8 cost[4] = {2, 2, 3, 4};
  int room = dots.all - (dots.e - dots.l) - 16;
  if(room < 0) room = 0;
  room >>= cost[sprite_mode];
  return room < 16 ? room : 16;
}

static inline int layers(int row)
{
  return row == layer_row ? layer_was : CR;
}

/* The next contact of sprite 0 in clock z or later */
SMALL static s32 next_contact(s32 z)
{
  const int limit = cell_limit(), first = top(), width = dots.e - dots.l;
  const int y = table[0] & 0x3FF, x = (table[1] & 0x3FF) - 32;
  int row = z / LINE_CLOCKS - first, end = y + sprite_height(table) - 64;
  s32 found = NEVER;
  if(row < y - 64) row = y - 64;
  if(row < 0) row = 0;
  if(end > lines - first) end = lines - first;
  if(row >= end || !limit) return NEVER;
  u8 near[64], n = 0;
  for(int i = 1; i < 64; ++i) {
    int apart = (table[4*i + 1] & 0x3FF) - 32 - x;
    if(apart > -32 && apart < 32) near[n++] = i;
  }
  if(!n) return NEVER;
  u8 select = SELECT;
  u16 cr = vram_open();
  for(; row < end && found == NEVER; ++row) {
    if(!(layers(row) & 0x40)) continue;
    u32 mine = 0, others = 0;
    int cells = 1 + ((table[3] >> 8) & 1), next = 1;
    const int used = cells;
    for(int k = 0; k < n && cells < limit; ++k) {
      const u16 *s = &table[4 * near[k]];
      int line = row + 64 - (s[0] & 0x3FF);
      if(line < 0 || line >= sprite_height(s)) continue;
      for(; next < near[k]; ++next) {
        int l = row + 64 - (table[4*next] & 0x3FF);
        if(l >= 0 && l < sprite_height(&table[4*next])) cells += 1 + ((table[4*next + 3] >> 8) & 1);
      }
      if(cells >= limit) break;
      if(!mine) {
        mine = sprite_line(table, row + 64 - y, limit < used ? limit : used);
        if(!mine) break;
      }
      int apart = (s[1] & 0x3FF) - 32 - x;
      u32 dots_of = sprite_line(s, line, limit - cells);
      others |= apart >= 0 ? dots_of >> apart : dots_of << -apart;
    }
    others &= mine;
    for(int k = 0; others; ++k, others <<= 1) {
      if(!(others & 0x80000000) || x + k < 0) continue;
      if(x + k >= width) break;
      s32 at = pixel_edge((first + row) * dots.all + dots.l - dots.skip + 31 + x + k);
      if(at + (dots.d + 1) / 2 - 2 < z) continue;
      found = at;
      break;
    }
  }
  vram_close(cr, select);
  return found;
}

/* The next row with too many cells */
SMALL static s32 next_over(s32 z)
{
  const int limit = cell_limit(), first = top(), rows = lines - first;
  s8 *change = sprite_rows;
  for(int i = 0; i <= rows; ++i) change[i] = 0;
  for(int i = 0; i < 64; ++i) {
    const u16 *s = &table[4*i];
    int from = (s[0] & 0x3FF) - 64, to = from + sprite_height(s), cells = 1 + ((s[3] >> 8) & 1);
    if(to <= 0 || from >= rows) continue;
    change[from < 0 ? 0 : from] += cells;
    if(to < rows) change[to] -= cells;
  }
  int cells = 0;
  for(int row = 0; row < rows; ++row) {
    cells += change[row];
    if(cells <= limit || !(layers(row) & DISP)) continue;
    s32 at = control_edge((first + row) * dots.all + dots.l - dots.skip + 9);
    if(at >= z) return at;
  }
  return NEVER;
}

/* Is there nothing to look for in this frame? Usually so, and looking takes long. */
SMALL static int calm(void)
{
  return !(CR & 1) && table_ready && most_cells <= cell_limit();
}

/* In clock z, dots is set. This takes a while, so let the 7up handler in. */
SMALL static void contact_look(s32 z)
{
  s32 start = (top() - 1) * LINE;
  look_due = contact_due = over_due = NEVER;
  if(calm()) {
    update_next_due();
    return;
  }
  if(z < 3 * start) {
    look_due = start;
    update_next_due();
    return;
  }
  look_due = NEVER;
  u32 psw;
  __asm__ volatile("stsr psw, %0\n\tandi 0xEFFF, %0, r10\n\tldsr r10, psw" : "=r"(psw) : : "r10", "memory");
  if(!table_ready) {
    exact = 255;
    load_sprites(table_at);
  }
  s32 at;
  if((CR & 1) && !(vdc_flags & 1) && (at = next_contact(z)) != NEVER) contact_due = cycle_of(at);
  if((CR & 2) && !(vdc_flags & 2) && (at = next_over(z)) != NEVER) over_due = cycle_of(at);
  update_next_due();
  irq_back(psw);
}

SMALL static int dma_due(s32 pos)
{
  int any = 0;
  if(pos < rp.next_due) return 0;
  if(sat_due <= pos) {
    sat_due = NEVER;
    vdc_flag(8);
    any = 1;
  }
  if(copy_due <= pos) {
    copy_due = NEVER;
    vdc_flag(0x10);
    any = 1;
  }
  if(arm_due <= pos) {
    arm_due = NEVER;
    sat_arm();
  }
  if(contact_due <= pos) {
    contact_due = NEVER;
    vdc_flag(1);
    any = 1;
  }
  if(over_due <= pos) {
    over_due = NEVER;
    vdc_flag(2);
    any = 1;
  }
  if(look_due <= pos) {
    look_due = NEVER;
    contact_look(3 * pos + dots.origin);
  }
  update_next_due();
  return any;
}

/* From cpu_event, which has yet to take off the elapsed cycles, with interrupts off */
SMALL void vdc_dma_event(s32 elapsed)
{
  due_raster();
  g_cpu.raster_left -= elapsed;
  if(g_cpu.raster_left <= 0) {
    vdc_flag(4);
    g_cpu.raster_left += NEVER;
  }
  dma_due(POS + elapsed);
  due_from(POS + elapsed);
}

/* Has the next VBlank something that the guest can see in its time? */
SMALL static void hold(void)
{
  LOW8(LOW_HOLD) = EXACT || copy_waits || (DCR & 1);
  LOW8(LOW_WARN) = !EXACT;
}

SMALL static void dma_reset(void)
{
  LOW8(LOW_DUE) = LOW8(LOW_SAT) = LOW8(LOW_SAT_WAIT) = LOW8(LOW_PAT_READY) = LOW8(LOW_PAT_LIVE) = 0;
  fill32((void*)LOW_PATTERNS, 0, 128);
  sat_due = copy_due = arm_due = look_due = contact_due = over_due = rp.next_due = NEVER;
  table_ready = 0;
  layer_row = -1;
  LOW8(LOW_HOLD) = LOW8(LOW_SYNC) = 0;
  LOW8(LOW_WARN) = 1;
  sat_f = sat_m = copy_f = copy_m = 0;
  copy.words = copy_waits = sat_armed = sat_shot = sat_now = addr_fixed = exact = scrolls = 0;
  sat_fixed = -1;
  dcr_was = dvssr_was = 0;
}

SMALL static int sat_asked(void)
{
  int asked = sat_fixed >= 0 ? sat_fixed : (DCR & 0x10) || LOW8(LOW_SAT);
  if(sat_fixed < 0) LOW8(LOW_SAT) = 0;	/* else it is for the next one */
  sat_fixed = -1;
  if(!asked) addr_fixed = 0;
  return asked;
}

SMALL static u16 sat_from(void)
{
  u16 from = addr_fixed ? sat_addr : vdc_regbuf[19];
  addr_fixed = 0;
  return from;
}

/* CR changed in cycle pos: the layers, or whether the guest wants to know of contacts. Returns 1 if something was due before. */
SMALL static int contact_change(s32 pos, u16 old)
{
  set_dots();
  int any = dma_due(pos);
  s32 z = 3 * pos + dots.origin;
  int row = z / LINE_CLOCKS - top();
  if(row != layer_row && z > control_edge((top() + row) * dots.all + dots.l - dots.skip - 1) - 2) {
    layer_row = row;
    layer_was = old;
  }
  if(CR & 3) contact_look(z);
  else {
    look_due = contact_due = over_due = NEVER;
    update_next_due();
  }
  return any;
}

/* The guest has read a flag of the sprites, and took it back. Returns the same as vdc_line_write. */
SMALL int vdc_contact_read(s32 left, u32 from)
{
  s32 elapsed = g_cpu.span - left, pos = POS + elapsed;
#if JIT
  pos -= jit_late_at(from);
#endif
  due_raster();
  set_dots();
  int any = dma_due(pos);
  contact_look(3 * pos + dots.origin + 1);
  return due_cut(any);
}

/* A write to VRAM comes too late for the table, but before the 7up would take it. */
SMALL static void sat_shoot(void)
{
  if(!sat_armed || sat_shot) return;
  sat_shot = 1;
  load_sprites(vdc_regbuf[19]);
  tell_sprites(copy_sprites(vdc_regbuf[19]), 1);
}

/* No transfer has the VRAM any more: the quick look in late.S will do again. */
SMALL static void vram_idle(s32 now)
{
  if(vram_mode == 3 || sat_armed) return;
  int last = sat_m > copy_m ? sat_m : copy_m;
  set_dots();
  if(now >= vram_free || now + dots.origin > control_edge(last) + LINE_CLOCKS) {
    if(now + dots.origin > control_edge(last)) vram_max();
  }
}

/* Copy the words of the transfer, and keep what was there if it is little enough. */
SMALL static void copy_words(int s, int d, int n, int data)
{
  u8 select = SELECT;
  u16 cr = vram_open();
  int s_dir = copy.s_dir, d_dir = copy.d_dir;
  if(n <= UNDO) {
    vram_reg(1, d_dir > 0 ? d : d - n + 1);
    vram_data();
    if(d_dir > 0) for(int i = 0; i < n; ++i) undo[i] = in16(VDC_PORT+4);
    else for(int i = n; i--;) undo[i] = in16(VDC_PORT+4);
  }
  int apart = (d - s) & 0xFFFF;	/* the VDC reads a word ahead */
  if(!copy.has && s_dir > 0 && d_dir > 0 && (d & 0xFFFF) + n <= 0x8000 && (apart == 0 || apart > 2)) {
    vram_reg(0, d);
    vram_reg(1, s);
    vram_data();
    for(; n; --n) out16(VDC_PORT+4, in16(VDC_PORT+4));
  } else for(int i = 0; i < n; ++i) {
    if(i || !copy.has) {
      vram_reg(1, s);
      vram_data();
      data = in16(VDC_PORT+4);
      s += s_dir;
    }
    if(!(d & 0x8000)) {
      vram_reg(0, d);
      vram_data();
      out16(VDC_PORT+4, data);
    }
    d += d_dir;
  }
  vram_close(cr, select);
}

/* The last dot in which a word can start before the picture ends the transfer */
SMALL static int copy_limit(void)
{
  return (top() - 1) * dots.all + dots.e + 16 - dots.skip;
}

/* The copy goes on, or starts, with the word of this dot. All of it is done at once, as translated code does not wait for it. */
SMALL static void copy_go(int first, int limited, int has, int data)
{
  int s = vdc_regbuf[16], d = vdc_regbuf[17], n = vdc_regbuf[18] + 1;
  copy.cut = 0;
  if(limited) {
    int last = copy_limit(), room = first > last ? 0 : (last - first) / dots.word + 1;
    if(n > room) {
      n = room;
      copy.cut = 1;
    }
  }
  copy.first = first;
  copy.words = n;
  copy.from = s;
  copy.d_from = d;
  copy.has = has;
  copy.data = data;
  copy.limited = limited != 0;
  copy.s_dir = DCR & 4 ? -1 : 1;
  copy.d_dir = DCR & 8 ? -1 : 1;
  if(n) copy_words(s, d, n, data);
  vdc_regbuf[16] = s + copy.s_dir * (n - has);
  vdc_regbuf[17] = d + copy.d_dir * n;
  vdc_regbuf[18] -= n;
  copy_f = first;
  copy_m = word_end(first, n);
  copy_due = !copy.cut && (DCR & 2) ? cycle_of(control_edge(copy_m)) : NEVER;
  update_next_due();
  if(VRAM_MAX >= 0) vram_free = 0;
  VRAM_MAX = -1;
}

/* A frame starts. The last one had this many cycles and dots. */
SMALL static void dma_frame(s32 cycles, int all)
{
  LOW8(LOW_DUE) = 0;	/* raster_left is new */
  arm_due = NEVER;
  if(sat_due != NEVER) sat_due -= cycles;
  if(copy_due != NEVER) copy_due -= cycles;
  sat_f = sat_m = sat_armed = 0;
  if(copy_m > all) {
    copy_f = copy_f > all ? copy_f - all : 0;
    copy_m -= all;
    copy.first -= all;
  } else copy_f = copy_m = copy.words = 0;
  if(sat_now || copy_waits || copy_m) {
    set_dots();
    int first = dots.l - dots.skip + (dots.word == 8 ? 1 : 3);
    if(sat_now) {
      sat_f = first;
      sat_m = word_end(first, SAT_WORDS);
      sat_due = DCR & 1 ? cycle_of(control_edge(sat_m)) : NEVER;
      first = word_dot(sat_m);
      if(copy_m > sat_f) {	/* the rest comes after it */
        int done = (sat_f - copy.first + dots.word - 1) / dots.word;
        if(done < copy.words) copy_m = word_end(first, copy.words - done);
        if(copy_due != NEVER) copy_due = cycle_of(control_edge(copy_m));
        copy.words = 0;		/* no changes any more */
      }
    }
    if(copy_waits) {
      copy_waits = 0;
      copy_go(first, CR & DISP, 0, 0);
    }
    if(VRAM_MAX >= 0) VRAM_MAX = -1;
  }
  sat_now = 0;
  if(exact) {
    --exact;
    if(!BAR) arm_due = FRAME - ARM;
  }
  hold();
  layer_row = -1;
  look_due = contact_due = over_due = NEVER;
  if(CR & 3) {
    exact = 255;
    set_dots();
    if(!calm()) look_due = (top() - 1) * LINE;
  }
  for(int i = 0; i < 3; ++i) copy_reg_was[i] = vdc_regbuf[16 + i];
  update_next_due();
  due_next();
}

/* A write to a register of the copy while it runs, in clock z. Returns 0 if it is over. */
SMALL static int copy_change(int reg, int bytes, s32 z)
{
  int n = copy.words, w = dots.word, b, a;
  if(!n || n > UNDO) return 0;
#define S_BACK(i) (pixel_edge(copy.first + (i) * w + w) - 2)
#define D_BACK(i) (pixel_edge(copy.first + (i) * w + w + w / 2) - 2)
  if(z > D_BACK(n - 1) + dots.d) return 0;
  s32 until = reg == 15 ? z - 1 : z;	/* the direction counts until the address goes back */
  for(b = 0; b < n && D_BACK(b) <= until; ++b);
  a = b < n && S_BACK(b) <= until ? b + 1 : b;
  int more = b == n;	/* right after the last word */
  if(more && (reg != 18 || !(bytes & 2) || copy.cut)) return 0;

  /* The registers as they are now, with the bytes that the guest wrote unless the VDC puts its own back */
  int lost = reg == 16 ? a < n && z > S_BACK(a) - (w / 2 - 1) * dots.d
    : reg == 17 ? z > D_BACK(b) - (w / 2 - 1) * dots.d
    : reg == 18 && !more ? z > D_BACK(b) - (w - 1) * dots.d : 0;
  u16 value = vdc_regbuf[reg], now[3];
  int read = a - copy.has;
  now[0] = copy.from + copy.s_dir * (read > 0 ? read : 0);
  now[1] = copy.d_from + copy.d_dir * b;
  now[2] = (reg == 18 ? copy_reg_was[2] : vdc_regbuf[18]) + n - b;
  int word = copy.from + copy.s_dir * (b - copy.has), has = a > b || (copy.has && !b);
  for(int i = 0; i < 3; ++i) vdc_regbuf[16 + i] = now[i];
  if(reg != 15 && !lost) {
    u16 mask = (bytes & 1 ? 0xFF : 0) | (bytes & 2 ? 0xFF00 : 0);
    vdc_regbuf[reg] = (now[reg - 16] & ~mask) | (value & mask);
  }
  int data = 0;
  if(!more) {
    u8 select = SELECT;
    u16 cr = vram_open();
    for(int i = n; i-- > b;) {
      u16 to = copy.d_from + copy.d_dir * i;
      if(to & 0x8000) continue;
      vram_reg(0, to);
      vram_data();
      out16(VDC_PORT+4, undo[i]);
    }
    if(has && copy.has && !b) data = copy.data;
    else if(has) {
      vram_reg(1, word);
      vram_data();
      data = in16(VDC_PORT+4);
    }
    vram_close(cr, select);
  }
  copy_go(copy.first + b * w, copy.limited, has, data);
  return 1;
}

/* A write to DCR (15), SOUR, DESR, LENR or DVSSR (19) that ends in cycle pos of the frame, elapsed cycles into the span. reg also has
 * $100 for the low byte or $200 for the high one, or for both at once. Returns the same as vdc_line_write. */
SMALL static int dma_write(int reg, s32 pos, s32 elapsed)
{
  int bytes = reg >> 8;
  reg &= 0x1F;
  set_dots();
  due_raster();
  int any = dma_due(pos);
  s32 z = 3 * pos + dots.origin;
  s32 next = z - lines * LINE_CLOCKS;	/* in the first line of the next VBlank */
  if(reg == 15 || reg == 19) {
    if(count && next > pixel_edge(dots.l - dots.skip) && sat_fixed < 0) sat_fixed = (dcr_was & 0x10) || LOW8(LOW_SAT);
    if(reg == 19) {
      if(count && next > pixel_edge(dots.l - dots.skip + 8) - 2 && !addr_fixed) {
        addr_fixed = 1;
        sat_addr = dvssr_was;
      }
      dvssr_was = vdc_regbuf[19];
      if(bytes & 2) LOW8(LOW_SAT) = 1;
    } else {
      copy_change(15, 0, z);
      if(sat_m && !sat_armed) {
        s32 end = control_edge(sat_m);
        if(z <= end) sat_due = DCR & 1 ? cycle_of(end) : NEVER;
        else if((DCR & ~dcr_was & 1) && z <= end + 4 * dots.d - 2) {	/* its end lasts for four dots */
          vdc_flag(8);
          any = 1;
        }
      }
      if(copy_m && !copy.cut) {
        s32 end = control_edge(copy_m);
        if(z <= end) copy_due = DCR & 2 ? cycle_of(end) : NEVER;
      }
      dcr_was = DCR;
    }
    if(EXACT && pos > FRAME - ARM) sat_arm();
  } else {
    if(!(bytes & 1) && (vdc_regbuf[reg] ^ copy_reg_was[reg - 16]) & 0xFF) bytes |= 1;	/* both at once */
    if(!copy_change(reg, bytes, z) && reg == 18 && (bytes & 2)) {
      int limited = !is_burst(3 * pos, CR);
      s32 end = control_edge(copy_limit());
      if(copy_m && !copy.cut && z < control_edge(copy_m)) ;	/* the last word is still under way: lost */
      else if(limited && z > end + 51) copy_waits = 1;
      else {
        int first = word_after(z);
        if(first < sat_m && !sat_armed) first = word_dot(sat_m);
        if(!limited || first <= copy_limit()) copy_go(first, limited, 0, 0);
      }
    }
  }
  for(int i = 0; i < 3; ++i) copy_reg_was[i] = vdc_regbuf[16 + i];
  hold();
  update_next_due();
  return due_cut(any);
}
#endif
