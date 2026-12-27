#ifndef FXENG_STOP_H_
#define FXENG_STOP_H_
#if HWTESTS
/* See stop.S */
enum { STOP_EXCEPTION = 1, STOP_STUCK, STOP_ASKED };
void stop_exception(void);
void stop_nmi(void);
void stop_vblank(void);
void stop_show(void);
void stop_init(void);	/* catch exceptions */
/* Each VBlank: stop if the program has not said that it goes on for STUCK_FIELDS, or if III, VI and SELECT are held */
void stop_watch(u32 pad);
extern volatile u8 g_alive;	/* the main loop counts it up */

/* The last commands to the drive, for that screen */
#define STOP_COMMANDS 8
struct stop_command { u16 field; u8 cdb[5], result; };
#define stop_commands ((volatile struct stop_command*)LOW_STOP_COMMANDS)
void stop_command(const u8 *cdb);
void stop_result(int result);	/* of the last one: 1 good, 2 failed, 3 tried again */
/* disc.c and cdrom.c: what they are waiting for, as bytes of a word */
u32 disc_state(void);
u32 cd_state(void);
#else
/* Builds without the hardware tests have no screen for a program that cannot go on. An NMI after a misaligned load is still
 * nothing to stop for: the BIOS jumps here, and would never return. See EMULATION.md. */
static inline void stop_init(void)
{
  *(volatile u16*)0x7FF4 = 0x6400;	/* RETI */
  cache_clear(0, 128);
}
#define stop_watch(pad) ((void)0)
#define stop_command(cdb) ((void)0)
#define stop_result(result) ((void)0)
#endif
#endif
