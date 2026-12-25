/* Deterministic test mode (make DET=1). VBlank and raster interrupts come
 * from guest time instead of the 7up, so two CPU cores running the same ROM
 * must agree on every register and byte. A hash of the guest state goes into
 * det_log once per guest frame, and the core stops after DET_FRAMES. */
#include "top.h"
#include "low.h"

#if DET
#ifndef DET_FRAMES
#define DET_FRAMES 3000
#endif
#ifndef DET_TRACE
#define DET_TRACE 0
#endif
#ifndef DET_STEP
#define DET_STEP 128
#endif
/* DET_LOOSE=1 leaves out what the translator may get wrong because nobody
 * reads it: A, the flags, and the stack, where interrupts save them. */
#ifndef DET_LOOSE
#define DET_LOOSE 0
#endif
#define P_MASK (DET_LOOSE ? 0x3C : 0xFF)
#define A_MASK (DET_LOOSE ? 0 : 0xFF)
#define IN_HASH(i) (!DET_LOOSE || (i) < 0x40 || (i) >= 0x80)
#define FRAME 119665
#define LINE 455

extern u16 vdc_regbuf[32];
u32 det_log[DET_FRAMES];
/* Registers at each event of the frame DET_TRACE. */
u32 det_trace[2048][4];
static u32 traced;

static void trace(s32 pos)
{
  if(!DET_TRACE || g_cpu.frames != DET_TRACE || traced >= 2048) return;
  u32 *t = det_trace[traced++];
  t[0] = g_cpu.pc | ((g_cpu.p & P_MASK) << 16) | (g_cpu.irq_pend << 24);
  t[1] = (g_cpu.a & A_MASK) | (g_cpu.x << 8) | (g_cpu.y << 16) | (g_cpu.s << 24);
  t[2] = pos;
  u32 h = 0, *r = (u32*)g_cpuram, *v = (u32*)LOW_VDC;
  for(int i = 0; i < 0x800; ++i) if(IN_HASH(i)) h = h * 33 + r[i];
  for(int i = 0; i < 17; ++i) h = h * 33 + v[i];
  t[3] = h;
}

/* Guest cycle of the next raster interrupt after pos, or past the frame. */
static s32 raster(s32 pos)
{
  if(!(vdc_regbuf[5] & 4)) return 1 << 30;
  s32 line = (vdc_regbuf[6] & 0x3FF) - 64;
  if(line < 0 || line > 240) return 1 << 30;
  s32 t = (line + 22) * LINE;
  return t > pos ? t : 1 << 30;
}

void det_event(s32 elapsed)
{
  s32 *pos = (s32*)LOW_DET, now = *pos + elapsed;
  s32 r = raster(*pos);
  trace(now);
  if(r <= now) {
    vdc_flags |= 4;
    g_cpu.irq_pend |= 2;
  }
  if(now >= FRAME) {
    now -= FRAME;
    if(vdc_regbuf[5] & 8) g_cpu.irq_pend |= 2;
    vdc_flags |= 0x20;
    u32 h = g_cpu.pc ^ ((g_cpu.p & P_MASK) << 16) ^ (g_cpu.timer_left << 8);
    h = h * 33 + ((g_cpu.a & A_MASK) | (g_cpu.x << 8) | (g_cpu.y << 16) | (g_cpu.s << 24));
    u32 *ram = (u32*)g_cpuram, *v = (u32*)LOW_VDC;
    for(int i = 0; i < 0x800; ++i) if(IN_HASH(i)) h = h * 33 + ram[i];
    for(int i = 0; i < 17; ++i) h = h * 33 + v[i];
    h = h * 33 + now;
    det_log[g_cpu.frames++] = h;
    if(g_cpu.frames == DET_FRAMES) for(;;) {}
    LOW8(LOW_PAD_VALID) = 0;
  }
  *pos = now;
  r = raster(now);
  g_cpu.frame_left = (r < FRAME ? r : FRAME) - now;
  /* Look more closely at the frame being traced. */
  if(DET_TRACE && g_cpu.frames == DET_TRACE && g_cpu.frame_left > DET_STEP)
    g_cpu.frame_left = DET_STEP;
}
#endif

#if DET || PAD_SCRIPT
/* Input as a function of the guest frame, so builds of different speed play
 * the same game: RUN now and then, plus a random walk. Active-high, in the
 * order the PC-FX pad reports it. */
u32 pad_script(void)
{
  u32 f = g_cpu.frames;
  if((f & 127) < 8) return 1 << 7;
  if(f < 600) return 0;
  u32 h = (f >> 4) * 0x9E3779B1u;
  h ^= h >> 15;
  /* I, II and one or two directions, never SELECT. */
  return (h & 3) | ((h >> 3) & 0xF00);
}
#endif
