#ifndef FXENG_HWTEST_H_
#define FXENG_HWTEST_H_
#include "top.h"
#include "low.h"
#include "cdmem.h"
#include "stop.h"
#include "io/disc.h"

struct test {
  char id[4], *name;
  u32 (*run)(int);
  int arg;
  u8 slack;	/* 0: has to be as in the emulator, n: may be off by 1/2^n of that, LINES: 1 in each half, BYTES: 1 in each byte */
};
#define LINES 31
#define BYTES 30
#define SKIPPED 0x534B4950	/* "SKIP" */

extern const struct test chip_tests[], drive_tests[];
extern const int chip_count, drive_count, drive_music, drive_mixed;	/* the last two: where these parts start */
extern volatile u32 g_test;

enum { BUTTON_I = 1, BUTTON_II = 2, BUTTON_III = 4, BUTTON_IV = 8, BUTTON_V = 16, BUTTON_VI = 32 };
u32 pressed(void);	/* since the last call */
void ink_set(int color);
void clear(void);
void printhex(u32 v, int digits, int x, int y);
void field(void);	/* wait for the next */

/* Ticks of the timer, 1.4318 MHz, since clock_start. Look at least each 16 ms. While the timer makes noise the lines of the
 * display have to do. */
void clock_start(void);
u32 clock_now(void);
#define US(ticks) ((ticks) * 715u >> 10)
#define TICKS(us) ((us) * 1466u >> 10)
void noise(int on);	/* a timer interrupt at 7 kHz, as games have for samples */

/* drive.c */
void drive_start(void);
void drive_endless(void);
void drive_log(void);
#endif
