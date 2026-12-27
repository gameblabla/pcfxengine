/* The screen for a program that cannot go on, see stop.S. On a console there is no other way to learn where it was. */
#include "top.h"
#include "low.h"
#include "cdmem.h"
#include "stop.h"
#include "revision.h"

/* disc.c tries a read three times, for ten seconds each. */
#define STUCK_FIELDS 1920
#define HOLD_FIELDS 120
#define BUTTONS (1 << 2 | 1 << 5 | 1 << 6)

#if HWTEST
extern volatile u32 g_test;	/* number, see hwtest.c */
#define STOP_WHERE g_test
#else
#define STOP_WHERE g_cpu.frames
#endif

volatile u8 g_alive;
static u8 seen, held;
static u16 stuck;

void stop_init(void)
{
  seen = held = stuck = 0;
  LOW8(LOW_STOP_ASK) = 0;
  LOW32(LOW_NMI) = LOW32(LOW_NMI + 4) = 0;
  for(u32 at = 0x7FEC; at <= 0x7FFC; at += 4) {
    u32 d = (u32)(at == 0x7FF4 ? stop_nmi : stop_exception) - at;
    ((volatile u16*)at)[0] = 0xA800 | (d >> 16 & 0x3FF);	/* JR */
    ((volatile u16*)at)[1] = d;
  }
  cache_clear(0, 128);
}

void stop_watch(u32 pad)
{
  if(g_alive != seen) {
    seen = g_alive;
    stuck = 0;
  } else if(++stuck == STUCK_FIELDS)
    LOW8(LOW_STOP_ASK) = STOP_STUCK;
  if((pad & BUTTONS) != BUTTONS)
    held = 0;
  else if(++held == HOLD_FIELDS)
    LOW8(LOW_STOP_ASK) = STOP_ASKED;
}

void stop_command(const u8 *cdb)
{
  int irq = irq_disable();
  for(int i = 0; i < STOP_COMMANDS - 1; ++i) stop_commands[i] = stop_commands[i + 1];
  volatile struct stop_command *c = &stop_commands[STOP_COMMANDS - 1];
  c->field = g_fields;
  c->cdb[0] = cdb[0];
  for(int i = 1; i < 5; ++i) c->cdb[i] = cdb[cdb[0] == 0x28 && i > 1 ? i + 1 : i];
  c->result = 0;
  irq_restore(irq);
}

void stop_result(int result) { stop_commands[STOP_COMMANDS - 1].result = result; }

static int row, column;
static void hex(u32 v, int digits)
{
  while(digits--) printch("0123456789ABCDEF"[v >> digits * 4 & 15], (row * 8 << 5) + column++, 0);
  ++column;
}
static void line(char *name)
{
  ++row;
  printstr(name, 0, row * 8, 0);
  column = 5;
}

void stop_show(void)
{
  static char *const kinds[] = {"", "CPU EXCEPTION", "STUCK", "III+VI+SELECT"};
  volatile u32 *r = (volatile u32*)LOW_STOP;
  u32 bus = in16(0x602);	/* before the KING is set up again */
  vdc_setreg(0, VDC_REG_CR, 0);
  tetsu_init();
  tetsu_set_priorities(0, 0, 1, 2, 3, 4, 5);
  tetsu_set_king_palette(KING_PAL_BASE, KING_PAL_BASE, KING_PAL_BASE, KING_PAL_BASE);
  ui_text();
  row = 0;
  printstr("STOPPED:", 0, 8, 0);
  printstr(kinds[r[0] & 3], 9, 8, 0);
  printstr("NMI", 23, 8, 0);
  column = 26;
  row = 1;
  hex(LOW32(LOW_NMI), 6);
  row = 0;
  ++row;
  printstr(REVISION, 0, 16, 0);
  ++row;
  line("ECR"); hex(r[32], 8); hex(r[37], 8);
  line("EI"); hex(r[33], 8); hex(r[34], 8);
  line("FE"); hex(r[35], 8); hex(r[36], 8); hex(LOW32(LOW_NMI + 4), 8);	/* the last is that of the NMI above */
  for(int i = 1; i < 32; ++i) {
    if(i % 3 == 1) {
      line("R");
      column = 1;
      hex(i, 2);
      column = 5;
    }
    hex(r[i], 8);
  }
  volatile u32 *s = (volatile u32*)(r[3] & 0x1FFFFC);
  line("SP"); hex(s[0], 8); hex(s[1], 8); hex(s[2], 8);
#if !HWTEST
  line("GUES"); hex(g_cpu.pc, 4); hex(g_cpu.a << 16 | g_cpu.x << 8 | g_cpu.y, 6); hex(g_cpu.s << 8 | g_cpu.p, 4);
  hex(g_cpu.irq_pend << 8 | g_cpu.irq_mask, 4);
  line("MPR");
  for(int i = 0; i < 8; ++i) hex(g_mprmap_val[i], 2);
#endif
  line("DISC"); hex(bus, 4); hex(disc_state(), 8); hex(cd_state(), 8);
  line("TIME"); hex(g_fields, 8); hex(STOP_WHERE, 8); hex(stuck, 4);
  for(int i = 0; i < STOP_COMMANDS; ++i) {
    volatile struct stop_command *c = &stop_commands[i];
    line("CD");
    hex(c->field, 4);
    hex(c->cdb[0], 2);
    hex(c->cdb[1] << 24 | c->cdb[2] << 16 | c->cdb[3] << 8 | c->cdb[4], 8);
    hex(c->result, 2);
  }
}
