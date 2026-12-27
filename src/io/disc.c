/* Reads that go on while the guest runs. eris_cd_read_dma waits for the drive, which takes about half a
 * second to start, and the picture stood still for that long.
 *
 * This does the same steps as cd.c of libgamefx, which work on a console: one READ(10), one DMA transfer
 * to KRAM without a count, and a mark in each sector of KRAM that has to be gone at the end, since the
 * status of the drive does not tell of data that got lost. Only the waits are gone: disc_poll looks where
 * the drive is, and goes on from there. Interrupt handlers leave the KING alone, so they can stay on, only not between
 * the choice of a register and its access: on a console that spoiled reads (cd_timer_guard_begin in cd.c). */
#include "top.h"
#include "cdmem.h"
#include "disc.h"
#include "stop.h"
#include <eris/cd.h>
#include <eris/scsi.h>

enum { OVER, SELECTING, SENT, MOVING, PAUSED, FAILED };
enum { READS = 1, REPLIES };
static u8 state, attempt, reads, cdb[10];
static u32 from, count, since;
static u16 mark;
static u8 *reply_to;	/* REPLIES: where, how much was asked for and has come, and what the drive said at the end */
static u32 reply_size, reply_got;
static int reply_status;

#define ATTEMPTS 3
#define PAUSE 20	/* fields between them */
#define TOO_LONG (reads == REPLIES ? 180 : 600)	/* fields for one of them */
/* After a reset of the bus the drive first tells of it, and then is not ready for a second or more. */
static u8 was_reset;
#define RESET_ATTEMPTS 12
static u32 attempts(void)
{
  return reads == REPLIES ? 1 : was_reset ? RESET_ATTEMPTS : reads ? ATTEMPTS : 1;
}

/* Lines of the SCSI bus */
enum { SEL = 2, IO = 4, CD = 8, MSG = 0x10, REQ = 0x20, BSY = 0x40, PHASE = MSG | CD | IO };
static u32 lines(void) { return in16(0x602); }

static int wait_for(u32 mask, u32 want)
{
  for (u32 n = 0x40000; n; --n)
    if ((lines() & mask) == want)
      return 1;
  return 0;
}

static void king(u16 reg, u16 v)
{
  int irq = irq_disable();
  out16(0x600, reg);
  out16(0x604, v);
  irq_restore(irq);
}

static u8 bus_byte(void)
{
  int irq = irq_disable();
  out16(0x600, 0);
  u8 v = in16(0x604);
  irq_restore(irq);
  return v;
}

static int acknowledge(void)
{
  king(1, 0x10);
  int ok = wait_for(REQ, 0);
  king(1, 0);
  return ok;
}

static void settle(void)
{
  for (int i = 0; i < 8; ++i)
    __asm__ volatile ("");
  for (int i = 0; i < 4; ++i)
    (void)lines();
}

/* eris_scsi_command also waits for the answer to the command.
 * The drive answers at once most of the time, but takes several fields if it still has something to do. So
 * do not wait for long, disc_poll looks again. The other registers of the KING can be used meanwhile. */
#define ANSWER 100
static int select_drive(void)
{
  if (!wait_for(BSY | SEL, 0))
    return 0;
  settle();
  king(3, 0);
  king(0, 0x84);	/* from 7 to 2, the drive */
  king(1, 1);
  settle();
  king(1, 5);		/* select it */
  return 1;
}

static int answered(void)
{
  for (int n = ANSWER; n; --n)
    if (lines() & BSY)
      return 1;
  return 0;
}

static int send(void)
{
  king(1, 0);
  int ok = wait_for(BSY | REQ | PHASE, BSY | REQ | CD);
  if (ok)
    king(3, 2);
  for (int i = 0; ok && i < 10; ++i) {
    ok = wait_for(REQ, REQ) && (lines() & (BSY | PHASE)) == (BSY | CD);
    if (!ok)
      break;
    king(0, cdb[i]);
    king(1, 1);
    king(1, 0x11);	/* ACK */
    ok = wait_for(REQ, 0);
    king(1, 0);
  }
  king(1, 0);
  king(3, 0);
  return ok;
}

/* Take what the drive still has to say. eris_cd_bus_settle does that too, but waits seconds for each byte and starts
 * over 131072 times: with a drive that stops in the middle of a reply it never came back, nor to the reset below.
 * This gives up after about half a second without a byte in all. */
static int drained(void)
{
  u32 bytes = 0x20000;
  for (u32 n = 0x80000; n; --n) {
    u32 l = lines();
    if (!(l & (BSY | SEL)))
      return 1;
    if ((l & (BSY | REQ)) != (BSY | REQ))
      continue;
    if (!(l & IO) || !bytes--)	/* it wants something from us */
      return 0;
    bus_byte();
    if (!acknowledge())
      return 0;
  }
  return 0;
}

void disc_free_bus(void)
{
  if (drained())
    return;
  /* A drive that is still at work takes no other command, and one sent anyway
   * leaves the bus hanging for good. */
  eris_scsi_reset();
  was_reset = 1;
  for (int tries = 0; tries < 200000; ++tries)
    if (eris_scsi_get_phase() == SCSI_PHASE_BUS_FREE)
      break;
}

static void no_answer(void)
{
  king(1, 0);
  disc_free_bus();
  attempt += 3;		/* each of them may have taken TOO_LONG */
  stop_result(3);
  since = g_fields;
  state = PAUSED;
}

static void done(void)
{
  was_reset = 0;
  stop_result(1);
  state = OVER;
}

static void selecting(void)
{
  if (answered()) {
    if (send())
      state = SENT;
    else
      no_answer();
  } else if (g_fields - since > TOO_LONG)
    no_answer();
}

static void command(void)
{
  since = g_fields;
  stop_command(cdb);
  state = SELECTING;
  if (select_drive())
    selecting();
  else
    no_answer();
}

void disc_start(u32 lba, u32 n)
{
  const u8 read[10] = {0x28, 0, lba >> 24, lba >> 16, lba >> 8, lba, 0, 0, n, 0};
  for (int i = 0; i < 10; ++i)
    cdb[i] = read[i];
  from = lba;
  count = n;
  attempt = 0;
  reads = READS;
  command();
}

void disc_command(const u8 *c)
{
  for (int i = 0; i < 10; ++i)
    cdb[i] = c[i];
  attempt = 0;
  reads = 0;
  command();
}

void disc_query(const u8 *c, u8 *to, u32 n)
{
  for (int i = 0; i < 10; ++i)
    cdb[i] = c[i];
  attempt = 0;
  reads = REPLIES;
  reply_to = to;
  reply_size = n;
  reply_got = 0;
  reply_status = -1;
  command();
}

#if HWTESTS
u32 disc_state(void) { return state << 24 | attempt << 16 | reads << 8 | was_reset; }
#endif

int disc_busy(void) { return state != OVER && state != FAILED; }

static void again(void)
{
  stop_result(3);
  disc_free_bus();
  since = g_fields;
  state = PAUSED;
}

/* The first word of each sector, and the last of all */
static u32 marked(u32 i) { return ARCADE_SCRATCH + (i < count ? i * 1024 : count * 1024 - 1); }

/* Take what there is of a reply, the status and the message at the end. The drive needs a good part of
 * a line of the display for each byte, up to a frame in all, so do not wait for them. */
static void take_reply(void)
{
  for (;;) {
    u32 l, n = 16;
    while (((l = lines()) & (BSY | REQ)) == BSY && --n)
      ;
    if (!(l & BSY)) {
      state = reply_status == 0 && reply_got == reply_size ? OVER : FAILED;
      stop_result(state == OVER ? 1 : 2);
      return;
    }
    if (!(l & REQ)) {
      if (g_fields - since > TOO_LONG)
        break;
      return;
    }
    u8 v = bus_byte();
    if ((l & PHASE) == IO) {
      if (reply_got < reply_size)
        reply_to[reply_got++] = v;
    } else if ((l & PHASE) == (CD | IO))
      reply_status = v;
    else if ((l & PHASE) != PHASE)
      break;
    if (!acknowledge())
      break;
  }
  disc_free_bus();
  state = FAILED;
}

int disc_poll(void)
{
  u32 l;
  switch (state) {
  case SELECTING:
    selecting();
    break;
  case SENT:
    if (reads == REPLIES) {
      take_reply();
      break;
    }
    l = lines();
    if ((l & (BSY | REQ)) == (BSY | REQ)) {
      if (!reads) {
        if (eris_scsi_status() == 0)
          done();
        else
          again();
        break;
      }
      if ((l & PHASE) != IO) {	/* a status instead of data */
        again();
        break;
      }
      mark = 0xA55A ^ from ^ attempt << 12;
      for (u32 i = 0; i <= count; ++i) {
        king_set_kram_write(marked(i), 1);
        king_kram_write(mark);
      }
      eris_scsi_begin_dma(ARCADE_SCRATCH, 0);
      state = MOVING;
    } else if (!(l & BSY) || g_fields - since > TOO_LONG)
      again();
    break;
  case MOVING:
    l = lines();
    if ((l & BSY) && (l & PHASE) == IO) {
      if (g_fields - since > TOO_LONG) {
        king(11, 0);
        king(2, 0);
        king(3, 0);
        again();
      }
      break;
    }
    eris_scsi_finish_dma();
    int good = wait_for(BSY | REQ | PHASE, BSY | REQ | CD | IO) && eris_scsi_status() == 0;
    for (u32 i = 0; i <= count; ++i) {
      king_set_kram_read(marked(i), 1);
      good &= king_kram_read() != mark;
    }
    if (good)
      done();
    else
      again();
    break;
  case PAUSED:
    if (attempt + 1 >= attempts())
      state = FAILED;
    else if (g_fields - since > PAUSE) {
      ++attempt;
      command();
    }
    break;
  }
  return state == OVER ? 1 : state == FAILED ? -1 : 0;
}

int disc_wait(void)
{
  int r;
  /* Without interrupts nobody counts fields. */
  for (u32 n = 0; !(r = disc_poll()); ++n)
    if (n > 10000000) {
      disc_free_bus();
      state = FAILED;
    }
  return r;
}

void disc_copy(u8 *to, u32 first, u32 n)
{
  king_set_kram_read(ARCADE_SCRATCH + first * 1024, 1);
  king_kram_read_bytes(to, n * 2048);
}
