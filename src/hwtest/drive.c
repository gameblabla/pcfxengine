/* Tests of the drive, see hwtest.c.
 *
 * raw() goes through a command one line of the bus at a time and writes down where it stopped. The other half runs disc.c, the
 * code of the games, with the commands that they send: both Fray and Dracula X stopped at the seek (D8) after a read. */
#include "hwtest.h"
#include <eris/cd.h>
#include <eris/scsi.h>

enum { SEL = 2, IO = 4, CD = 8, MSG = 0x10, REQ = 0x20, BSY = 0x40, PHASE = MSG | CD | IO };
static u32 lines(void) { return in16(0x602) & 0xFF; }

static void king(u16 reg, u16 v)
{
  int irq = irq_disable();
  out16(0x600, reg);
  out16(0x604, v);
  irq_restore(irq);
}

static u8 data(void)
{
  int irq = irq_disable();
  out16(0x600, 0);
  u8 v = in16(0x604);
  irq_restore(irq);
  return v;
}

/* Where a command stopped, bits 8-15 of the result. The lower bits are the lines of the bus then. */
enum { NOT_FREE = 1, NO_BSY, NO_COMMAND, NO_REQ, NO_ACK, NO_REPLY, NO_STATUS, NO_MESSAGE, NOT_OVER, BY_DISC_C };
#define FAILED(step) (0xDEAD0000 | (step) << 8 | lines())
#define IS_FAILED(r) ((r) >> 16 == 0xDEAD)

static struct { u32 test, result, command; } fails[12];
static int nfails;
static void note(u32 result, const u8 *c)
{
  if (nfails < 12) {
    fails[nfails].test = g_test;
    fails[nfails].result = result;
    fails[nfails].command = c[0] << 24 | c[1] << 16 | c[2] << 8 | c[3];
  }
  ++nfails;
}

void drive_log(void)
{
  if (!nfails)
    return;
  clear();
  ink_set(1);
  printstr("Commands that stopped", 0, 8, 0);
  printstr("test  where    command", 0, 24, 0);
  for (int i = 0; i < nfails && i < 12; ++i) {
    printhex(fails[i].test, 4, 0, 40 + i * 8);
    printhex(fails[i].result, 8, 6, 40 + i * 8);
    printhex(fails[i].command, 8, 15, 40 + i * 8);
  }
  printstr("In all", 0, 144, 0);
  printhex(nfails, 4, 8, 144);
}

static void delay(u32 us)
{
  clock_start();
  while (clock_now() < TICKS(us))
    ++g_alive;
}

/* us: how long to wait at most */
static int wait_for(u32 mask, u32 want, u32 us)
{
  u32 n = 0;
  if ((lines() & mask) == want)
    return 1;
  clock_start();
  do {
    if ((lines() & mask) == want)
      return 1;
    ++g_alive;
    ++n;
  } while (clock_now() < TICKS(us));
  return (lines() & mask) == want;
}

/* How slow we are: after BSY with SEL still on, before each byte of the command, before the status and the message */
static struct { u32 hold, gap, status, message; } slow;
/* How long the drive took, in microseconds */
static struct { u32 bsy, command, bytes, answer, message, over; } took;

static int acknowledged(int ack)
{
  king(1, ack);
  int ok = wait_for(REQ, 0, 100000);
  king(1, 0);
  return ok;
}

static u32 raw_try(const u8 *cdb, int n, u8 *reply, u32 size)
{
  u32 got = 0, status = 0x100;
  if (!wait_for(BSY | SEL, 0, 1000000))
    return FAILED(NOT_FREE);
  king(3, 0);
  king(0, 0x84);
  king(1, 1);
  delay(5);
  king(1, 5);
  int ok = wait_for(BSY, BSY, 5000000);
  took.bsy = US(clock_now());
  if (!ok) {
    u32 r = FAILED(NO_BSY);
    king(1, 0);
    return r;
  }
  if (slow.hold)
    delay(slow.hold);
  king(1, 0);
  clock_start();
  ok = wait_for(BSY | REQ | PHASE, BSY | REQ | CD, 5000000);
  took.command = US(clock_now());
  if (!ok)
    return FAILED(NO_COMMAND);
  king(3, 2);
  u32 bytes = 0;
  for (int i = 0; i < n; ++i) {
    if (slow.gap)
      delay(slow.gap);
    clock_start();
    if (!wait_for(BSY | REQ | PHASE, BSY | REQ | CD, 1000000))
      return FAILED(NO_REQ);
    king(0, cdb[i]);
    king(1, 1);
    if (!acknowledged(0x11))
      return FAILED(NO_ACK);
    bytes += US(clock_now());
  }
  took.bytes = bytes;
  king(3, 0);
  clock_start();
  ok = wait_for(REQ, REQ, 12000000);
  took.answer = US(clock_now());
  if (!ok)
    return FAILED(NO_REPLY);
  for (;;) {
    if (!wait_for(REQ, REQ, 1000000))
      return FAILED(status == 0x100 ? NO_STATUS : NO_MESSAGE);
    u32 phase = lines() & PHASE;
    if (phase == IO) {
      u8 v = data();
      if (got < size)
        reply[got] = v;
      ++got;
    } else if (phase == (CD | IO)) {
      if (slow.status)
        delay(slow.status);
      status = data();
    } else if (phase == PHASE) {
      if (slow.message)
        delay(slow.message);
      data();
      clock_start();
      if (!acknowledged(0x10))
        return FAILED(NO_ACK);
      if (!wait_for(BSY, 0, 1000000))
        return FAILED(NOT_OVER);
      took.over = US(clock_now());
      return status | got << 8;
    } else
      return FAILED(NO_STATUS);
    if (!acknowledged(0x10))
      return FAILED(NO_ACK);
    if (status != 0x100) {
      clock_start();
      if (!wait_for(REQ, REQ, 1000000))
        return FAILED(NO_MESSAGE);
      took.message = US(clock_now());
    }
  }
}

static void ready(void);

/* The status and the number of bytes that came, or where it stopped. After that the drive is reset. */
static u32 raw(const u8 *cdb, int n, u8 *reply, u32 size)
{
  ++g_alive;
  stop_command(cdb);
  u32 r = raw_try(cdb, n, reply, size);
  king(1, 0);
  king(3, 0);
  stop_result(IS_FAILED(r) ? 2 : 1);
  if (IS_FAILED(r)) {
    note(r, cdb);
    disc_free_bus();
    slow.hold = slow.gap = slow.status = slow.message = 0;
    ready();
  }
  return r;
}

static u32 test_unit(void)
{
  static const u8 c[6];
  return raw_try(c, 6, 0, 0);
}

/* Until it takes commands, 20 seconds at most */
static void ready(void)
{
  static const u8 sense[6] = {3, 0, 0, 0, 18, 0};
  u8 to[18];
  for (int i = 0; i < 40; ++i) {
    u32 r = test_unit();
    ++g_alive;
    if (r == 0)
      return;
    if (IS_FAILED(r))
      disc_free_bus();
    else
      raw_try(sense, 6, to, 18);
    delay(500000);
  }
}

static u32 from_bcd(u8 v) { return (v >> 4) * 10 + (v & 15); }
static u8 to_bcd(u32 v) { return v / 10 << 4 | v % 10; }

static u32 data_at, audio_at, audio_end;	/* sectors, or 0 */
static u8 audio_track, tracks[4];

static u32 toc(u8 what, u8 track, u8 *to)
{
  u8 c[10] = {0xDE, what, track};
  return raw(c, 10, to, 4);
}

void drive_start(void)
{
  u8 t[4];
  nfails = 0;
  data_at = audio_at = 0;
  g_test = 0xD0;
  disc_free_bus();
  ready();
  if (toc(0, 0, tracks) != 0x400)
    return;
  int last = from_bcd(tracks[1]);
  for (int i = from_bcd(tracks[0]); i <= last && !(data_at && audio_end); ++i) {
    if (toc(2, to_bcd(i), t) != 0x400)
      return;
    u32 lba = (from_bcd(t[0]) * 60 + from_bcd(t[1])) * 75 + from_bcd(t[2]) - 150;
    if (audio_at && !audio_end)
      audio_end = lba;
    if (t[3] & 4) {
      if (!data_at)
        data_at = lba + 1;
      /* The first track of many game discs is a warning, the next audio is music. */
    } else if (!audio_at && (i > 1 || last == 1)) {
      audio_at = lba;
      audio_track = to_bcd(i);
      audio_end = 0;
    }
  }
}

/* ---- the bus ---- */
static u32 t_toc(int i) { return i ? data_at << 8 | audio_track : tracks[0] << 8 | tracks[1]; }

static u32 worst[6], mean[6];	/* of 64 */
static u32 t_unit(int i)
{
  static const u8 c[6];
  if (i)
    return i > 6 ? mean[i - 7] >> 6 : worst[i - 1];
  u32 bad = 0;
  for (int k = 0; k < 6; ++k)
    worst[k] = mean[k] = 0;
  for (int n = 0; n < 64; ++n) {
    if (raw(c, 6, 0, 0))
      ++bad;
    u32 *t = &took.bsy;
    for (int k = 0; k < 6; ++k) {
      mean[k] += t[k];
      if (t[k] > worst[k])
        worst[k] = t[k];
    }
    delay(1000 + n * 300);
  }
  return bad;
}

static u32 query(u8 *to)
{
  static const u8 c[10] = {0xDD, 10};
  return raw(c, 10, to, 10);
}

enum { HOLD, GAP, STATUS, MESSAGE };
/* SEL stays on after BSY, or we are slow elsewhere. Games run on for a part of a frame at each of these places. */
static u32 t_slow(int arg)
{
  static const u32 us[] = {100, 1000, 8000, 40000, 200000, 1000000};
  u8 q[10];
  u32 bad = 0;
  for (int i = 0; i < 6; ++i) {
    if ((arg == GAP && i == 5))
      break;
    *(&slow.hold + arg) = us[i];
    for (int n = i < 4 ? 8 : 2; n; --n)
      if (query(q) != 0xA00) {
        bad |= 1 << i;
        *(&slow.hold + arg) = us[i];
      }
    *(&slow.hold + arg) = 0;
  }
  return bad;
}

/* SEL without an answer in time, then taken back, as when disc.c gives up */
static u32 t_give_up(int us)
{
  u8 q[10];
  u32 bad = 0;
  for (int n = 0; n < 16; ++n) {
    if (!wait_for(BSY | SEL, 0, 1000000))
      ++bad;
    king(3, 0);
    king(0, 0x84);
    king(1, 1);
    king(1, 5);
    delay(us);
    king(1, 0);
    /* It may have seen that, and then waits for a command. */
    wait_for(BSY, BSY, 10000);
    disc_free_bus();
    ready();
    if (query(q) != 0xA00)
      bad += 0x10000;
  }
  return bad;
}

static u32 t_reset(int arg)
{
  if (arg)
    return worst[arg];
  eris_scsi_reset();
  u32 f = g_fields;
  ready();
  worst[1] = g_fields - f;
  return test_unit();
}

/* ---- with disc.c, as in a game ---- */
static u32 longest, refused;	/* fields, commands */
static int pace;	/* polls in a frame: 0 as many as there can be */
static u32 finish(const u8 *c)
{
  u32 since = g_fields;
  int r;
  while (!(r = disc_poll())) {
    ++g_alive;
    if (pace) {
      u32 at = tetsu_get_raster();
      while (((tetsu_get_raster() - at + 263) % 263) < 131)
        ;
    }
  }
  since = g_fields - since;
  if (since > longest)
    longest = since;
  if (r > 0)
    return 0;
  /* The drive refuses some, as a pause after the end of the music, or to play up to a place before the start. That is an
   * answer. Only those that got none count. */
  if ((c[0] == 0xD8 || c[0] == 0xD9 || c[0] == 0xDA) && since < 170) {
    ++refused;
    return 0;
  }
  note(0xDEAD0000 | BY_DISC_C << 8 | lines(), c);
  return 1;
}

static void msf(u8 *c, u32 lba)
{
  lba += 150;
  c[2] = to_bcd(lba / 4500);
  c[3] = to_bcd(lba / 75 % 60);
  c[4] = to_bcd(lba % 75);
  c[9] = 0x40;
}

static u32 seek(u32 at, int play)
{
  u8 c[10] = {0xD8, play};
  msf(c, at);
  disc_command(c);
  return finish(c);
}

static u32 play_to(u32 at, int mode)
{
  u8 c[10] = {0xD9, mode};
  msf(c, at);
  disc_command(c);
  return finish(c);
}

static u32 pause(void)
{
  static const u8 c[10] = {0xDA};
  disc_command(c);
  return finish(c);
}

static u8 where[10];
static u32 position(void)
{
  static const u8 c[10] = {0xDD, 10};
  disc_query(c, where, 10);
  return finish(c);
}

static u32 read(u32 at, int n)
{
  const u8 c[10] = {0x28, 0, 0, at >> 16, at >> 8, at};
  disc_start(at, n);
  return finish(c);
}

static u32 seed;
static u32 any(u32 n) { return (seed = seed * 1103515245 + 12345, seed >> 16) % n; }

static u32 t_read(int n)
{
  if (!data_at)
    return SKIPPED;
  u32 bad = 0;
  seed = 1;
  longest = 0;
  for (int i = 0; i < 24; ++i)
    bad += read(data_at + any(64), n);
  return bad;
}
static u32 t_longest(int i) { return longest; }

/* The same sector has to be the same each time. */
static u32 t_same(int noisy)
{
  static u8 buffer[2048] __attribute__((aligned(4)));
  if (!data_at)
    return SKIPPED;
  u32 first = 0, bad = 0;
  noise(noisy);
  for (int i = 0; i < 16; ++i) {
    bad += read(data_at + (i & 1), 16);
    disc_copy(buffer, 4 - (i & 1), 1);
    u32 sum = 0;
    for (int k = 0; k < 512; ++k)
      sum = (sum << 1 | sum >> 31) + ((u32*)buffer)[k];
    if (!i)
      first = sum;
    else
      bad += (sum != first) << 8;
  }
  noise(0);
  return bad;
}

enum { NOISY = 1, PACED = 2, STILL_READING = 4, AS_PLAYING = 8 };
/* What both games do where they stopped: read, music off, seek, play */
static u32 t_scene(int how)
{
  if (!audio_at || !data_at)
    return SKIPPED;
  u32 bad = 0;
  longest = 0;
  noise(how & NOISY);
  pace = how & PACED;
  for (int i = 0; i < 12; ++i) {
    bad += position();
    if (where[0] == 0)
      bad += pause();
    bad += read(data_at + i * 5, 32);
    if (how & STILL_READING) {	/* what cdrom.c does with a read ahead that nobody wants */
      disc_start(data_at + i * 5 + 32, 32);
      bad += disc_wait() < 0;
    }
    bad += seek(audio_at + i * 40, !!(how & AS_PLAYING));
    bad += play_to(audio_at + i * 40 + 300, 3);
    for (int k = 0; k < i * 3; ++k)
      bad += position();
  }
  pace = 0;
  noise(0);
  bad += pause();
  return bad;
}

/* Music plays to its end, and we keep asking. */
static u32 t_end(int noisy)
{
  if (!audio_at)
    return SKIPPED;
  u32 bad = 0, status[5] = {0};
  noise(noisy);
  for (int i = 0; i < 4; ++i) {
    bad += seek(audio_at, 0);
    bad += play_to(audio_at + 40 + i, 3);
    u32 since = g_fields;
    while (g_fields - since < 150) {
      bad += position();
      ++status[where[0] < 4 ? where[0] : 4];
    }
  }
  noise(0);
  /* what it said: playing, idle, paused, stopped, else */
  return bad << 8 | !!status[0] | !!status[1] << 1 | !!status[2] << 2 | !!status[3] << 3 | !!status[4] << 4;
}

/* Any command after any other */
static u32 one_of_all(void)
{
  switch (any(8)) {
  case 0: case 1: return data_at ? read(data_at + any(200), 1 + any(32)) : 0;
  case 2: case 3: return audio_at ? seek(audio_at + any(200), any(2)) : 0;
  case 4: return audio_at ? play_to(audio_at + 200 + any(300), any(2) ? 3 : 1) : 0;
  case 5: return position() ? 1 : where[0] == 0 ? pause() : 0;
  case 6: delay(any(60000)); return 0;
  }
  return position();
}

static u32 t_mix(int from)
{
  u32 bad = 0;
  seed = from;
  longest = 0;
  noise(from & 1);
  pace = from & 2;
  for (int i = 0; i < 100; ++i)
    bad += one_of_all();
  noise(0);
  pace = 0;
  if (audio_at)
    pause();
  return bad;
}

/* Until I is pressed */
void drive_endless(void)
{
  u32 n = 0, bad = 0, since = g_fields;
  drive_start();
  clear();
  ink_set(1);
  printstr("Drive, without an end", 0, 8, 0);
  printstr("Commands", 0, 32, 0);
  printstr("Failed", 0, 48, 0);
  printstr("Seconds", 0, 64, 0);
  printstr("Longest", 0, 80, 0);
  printstr("I  End", 0, 216, 0);
  longest = 0;
  while (!(pressed() & BUTTON_I)) {
    if (!(n & 63)) {
      noise(n >> 6 & 1);
      pace = n >> 6 & 2;
    }
    if (!n)
      seed = 5;
    g_test = n;
    bad += one_of_all();
    ++n;
    printhex(n, 8, 12, 32);
    printhex(bad, 8, 12, 48);
    printhex((g_fields - since) / 60, 8, 12, 64);
    printhex(longest, 8, 12, 80);
    int at = nfails < 12 ? nfails : 12;
    if (at) {
      printhex(fails[at - 1].result, 8, 0, 100 + at * 8);
      printhex(fails[at - 1].command, 8, 10, 100 + at * 8);
      printhex(fails[at - 1].test, 8, 20, 100 + at * 8);
    }
  }
  noise(0);
  pace = 0;
}

const struct test drive_tests[] = {
  {"D01", "tracks", t_toc, 0, 0},
  {"D02", "data,music", t_toc, 1, 0},
  {"D03", "ready x64", t_unit, 0, 0},
  {"D04", "us to BSY", t_unit, 1, 1},
  {"D05", "to COMMAND", t_unit, 2, 1},
  {"D06", "6 bytes", t_unit, 3, 1},
  {"D07", "to STATUS", t_unit, 4, 1},
  {"D08", "to MESSAGE", t_unit, 5, 1},
  {"D09", "to free", t_unit, 6, 1},
  {"D51", "mean BSY", t_unit, 7, 1},
  {"D52", "COMMAND", t_unit, 8, 1},
  {"D53", "6 bytes", t_unit, 9, 1},
  {"D54", "STATUS", t_unit, 10, 1},
  {"D55", "MESSAGE", t_unit, 11, 1},
  {"D56", "free", t_unit, 12, 1},
  {"D10", "SEL held", t_slow, HOLD, 0},
  {"D11", "slow bytes", t_slow, GAP, 0},
  {"D12", "slow stat.", t_slow, STATUS, 0},
  {"D13", "slow mess.", t_slow, MESSAGE, 0},
  {"D14", "SEL 50us", t_give_up, 50, 0},
  {"D15", "SEL 2ms", t_give_up, 2000, 0},
  {"D16", "SEL 20ms", t_give_up, 20000, 0},
  {"D17", "reset", t_reset, 0, 0},
  {"D18", "its fields", t_reset, 1, 1},
  {"D20", "read 1", t_read, 1, 0},
  {"D21", "its fields", t_longest, 0, 1},
  {"D22", "read 32", t_read, 32, 0},
  {"D23", "its fields", t_longest, 0, 1},
  {"D24", "same data", t_same, 0, 0},
  {"D25", "with timer", t_same, 1, 0},
  {"D30", "D8 scene", t_scene, 0, 0},
  {"D31", "its fields", t_longest, 0, 1},
  {"D32", "with timer", t_scene, NOISY, 0},
  {"D33", "slow polls", t_scene, NOISY | PACED, 0},
  {"D34", "read ahead", t_scene, NOISY | PACED | STILL_READING, 0},
  {"D35", "D8 plays", t_scene, NOISY | PACED | AS_PLAYING, 0},
  {"D36", "its fields", t_longest, 0, 1},
  {"D37", "music ends", t_end, 0, 0},
  {"D38", "with timer", t_end, 1, 0},
  {"D40", "mix", t_mix, 4, 0},
  {"D41", "with timer", t_mix, 5, 0},
  {"D42", "slow polls", t_mix, 6, 0},
  {"D43", "both", t_mix, 7, 0},
};
const int drive_count = sizeof(drive_tests) / sizeof(drive_tests[0]);
/* D01-D25 use the bus and read, D30-D36 play music, D37-D43 mix. Each part works without the others. */
const int drive_music = 30, drive_mixed = 37;
