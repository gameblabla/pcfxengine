#ifndef FXENG_CPU_H_
#define FXENG_CPU_H_

typedef struct CpuState CpuState;
struct CpuState {
/* +0 */
  s32 cyc_left;

/* +4 */
  u16 pc;
/* +6 */
  u16 pad1;
/* +8 */
  u8 s;
/* +9 */
  u8 pad2_fix1;

/* +A */
  u8 a;
/* +B */
  u8 p;
/* +C */
  u8 x;
/* +D */
  u8 y;

/* +E */
  u8 speed;
/* +F */
  u8 pad3;
/* +10 */
  u8 irq_mask;
/* +11 */
  u8 irq_pend;
  u8 timer_enabled;
  u8 reserved;
  s32 timer_left;
  s32 timer_period;
  s32 frame_left;
/* +32: cycles granted to the live countdown register (ASM core) */
  s32 span;
/* +36: VBlank pacing, see vdc.S */
  u8 frame_ready;
  u8 frame_restart;
  u8 vblank_latched;
  u8 pad4;
/* +40: guest frames completed */
  u32 frames;
/* +44: guest cycles to the next raster interrupt */
  s32 raster_left;
};

#if CPUCORE_C
extern CpuState g_cpu;
#else
#include "low.h"
#define g_cpu (*(CpuState*)LOW_CPU)
#endif

#ifndef DET
#define DET 0
#endif

void cpu_init(void);
void cpu_reset(void);

/* Force an IRQ */
void cpu_irq(int vec);
/* Force a call */
void cpu_makecall(u16 npc);

/* Things to implement per core */
void cpucore_init(void);
s32 cpu_run(s32 cycles);
void cpu_run_once(void);
/* Poll interrupts after the current instruction (called by I/O handlers) */
void cpu_force_event(void);
/* Halt until an unmasked guest interrupt is pending */
void cpu_wait_irq(void);
/* Wait loop detection, see idle.c */
int idle_classify(u16 pc, u16 *counter);
s32 idle_skip(s32 left, u32 pc, u32 p);
s32 idle_spend(s32 left, s32 cost, u32 counter, u32 p);
/* Translator, see jit/jit.c */
void jit_init(void);
void jit_reset(void);
void jit_update(int page);
void jit_poll(void);
void jit_ahead(void);
/* Push a byte */
void cpu_push(u8 v);
/* Pop a byte */
u8 cpu_pop(void);

#define CPUV_RESET 0xFFFE
#define CPUV_NMI 0xFFFC
#define CPUV_TIQ 0xFFFA
#define CPUV_IRQ1 0xFFF8
#define CPUV_IRQ2 0xFFF6
#define CPUV_BRK CPUV_IRQ2

#define PFLG_C 0x01
#define PFLG_Z 0x02
#define PFLG_I 0x04
#define PFLG_D 0x08
#define PFLG_B 0x10
#define PFLG_T 0x20
#define PFLG_V 0x40
#define PFLG_N 0x80

#endif
