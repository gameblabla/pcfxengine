#include "top.h"
#include "cdmem.h"
#include "low.h"
#include "adpcm.h"
#include "disc.h"
#include "save.h"
#include "stop.h"
#include <eris/cd.h>
#include <eris/scsi.h>
#include <pcfx/sound.h>

/* The guest owns ACK. Keep REQ low while ACK is asserted, even if
 * the next byte is already available in the PC-FX read buffer. */
enum { FREE = 0, WAIT = 1 /* for a sector, without REQ */, COMMAND = 0x90, DATA = 0x88, STATUS = 0x98, MESSAGE = 0xb8 };
enum { DONE = 0x20, READY = 0x40 };
static u8 port[16], cmd[12], phase, result, sense, used;
static u32 lba, sectors, pos, length;
static u8 data[256] __attribute__((aligned(4)));
/* Sectors read from the disc, valid from disc_lba on. The drive needs about
 * half a second to start on any command, so read a request in one go and more
 * than that if it follows on from the last one. The scratch window in KRAM is
 * as large, see cdmem.h. */
static u8 disc[DISC_SECTORS * 2048] __attribute__((aligned(4)));
static u32 disc_lba, disc_count;
/* What the drive is reading to KRAM, or has read and disc does not have yet. The guest runs on and sees a drive
 * that is busy. need is how much of it the guest asked for, taken how much was copied. No sectors: nothing. */
static struct { u32 lba, count, need, taken; } job;
static u8 ordered;	/* a command for audio is under way */
#define LATER 2		/* as soon as the drive has told where the audio is */
static u8 asked, place[10];	/* where the audio is, see cd_poll. The answer is under way. */
/* For tests that depend on the time of the guest: wait for the drive, as all reads once did. */
#ifndef CD_BLOCKING
#define CD_BLOCKING DET
#endif
static const u8 *source = data;	/* of the reply */
static u8 audio_irq;
/* End of the audio in CD frames, 0 if unknown, and when to look for it. */
static u32 audio_end, audio_poll;
static u32 fade_ticks;
/* Fast clocks that the access took, for the guest. See cd_io_r in ext2.S. */
u32 cd_cycles;
/* What an access takes with CD_BLOCKING, where the guest cannot run on while the drive seeks: a frame, which delivers the
 * VBlank that came in the meantime. Valis needs one during a read: it starts a load with interrupts masked, and the
 * BIOS turns the VBlank interrupt off after the seek. The VBlank flagged before that has to be left over for
 * the program that was loaded, or it hangs with a black screen.
 * Otherwise the guest sees a busy drive, and a frame at once would jump over its raster interrupts: Fray showed the
 * status bar at the top of the picture for a field whenever a voice started. */
#define DRIVE_CYCLES 119665

/* The drive of the PC-FX always reads data at double speed. It has no command to change that. So the menu
 * chooses when the guest gets a sector: as soon as it is there, or (LOW_CD_1X) at the pace of a PC Engine,
 * 75 per second of guest time, for games that count on it. */
#define SECTOR_CYCLES 95454
#define SEEK_SECTORS 3	/* until the first one is there, as in Mednafen */
static u32 due;	/* when the next sector arrives */
static u8 behind;	/* the drive of the PC-FX is later than that */

/* Guest time in fast clocks, as of the last event */
static u32 now(void) { return g_cpu.frames * DRIVE_CYCLES - g_cpu.frame_left; }

#if HWTESTS
u32 cd_state(void) { return phase << 24 | ordered << 20 | asked << 16 | cmd[0] << 8 | port[3]; }
#endif

int cd_waiting(void) { return phase == WAIT; }

static void ordered_done(int error);
static void order(void);
/* Wait for that */
void cd_finish_command(void)
{
  if (ordered == LATER) {
    disc_wait();
    order();
  }
  if (ordered)
    ordered_done(disc_wait() < 0);
}

int cd_busy(void) { return phase == WAIT || phase == DATA; }

static void set_volume(void)
{
  u32 duration =
      port[15] & 4 ? 358 : 859; /* 2.5 or 6 s at 50k clocks per slice */
  u8 volume = fade_ticks >= duration ? 0 : 63 - fade_ticks * 63 / duration;
  u8 cd = port[15] & 2 ? 63 : volume;
  u8 adpcm = port[15] & 2 ? volume : 63;
  cdda_set_volume(cd, cd);
  adpcm_set_volume(0, adpcm, adpcm);
}

static void update_irq(void)
{
  int state = irq_disable();
  if (port[2] & port[3] & 0x7c)
    g_cpu.irq_pend |= IRQ_IRQ2;
  else
    g_cpu.irq_pend &= ~IRQ_IRQ2;
  irq_restore(state);
}

static void finish(u8 error)
{
  phase = STATUS;
  result = !!error;
  if (error)
    sense = error;
  port[3] &= ~READY;
  port[3] |= DONE;
  port[11] = 0;
  update_irq();
}

static void reply(u32 n)
{
  pos = 0;
  length = n;
  source = data;
  phase = DATA;
  port[3] |= READY;
  update_irq();
}

#if JIT
extern u8 jit_loaded;	/* see jit.c */
#endif

static u32 least(u32 a, u32 b) { return a < b ? a : b; }

static void request(u32 at, u32 n, u32 need)
{
  job.lba = at;
  job.count = n;
  job.need = need;
  job.taken = 0;
#if JIT
  jit_loaded = 1;
#endif
#if CD_BLOCKING
  cd_cycles += DRIVE_CYCLES;
#endif
  disc_start(at, n);
}

/* Some more of the job to RAM, where the guest must have used all of what was there before the first of it.
 * All 128 KiB at once would take almost two frames. When KRAM is empty, the drive goes on with the rest of
 * the request, and ahead of it, while the guest takes these. */
#define COPY_SECTORS 8
static void copy_some(void)
{
  if (!job.taken) {
    disc_lba = job.lba;
    disc_count = 0;
  }
  u32 n = least(COPY_SECTORS, job.count - job.taken);
  disc_copy(disc + disc_count * 2048, job.taken, n);
  disc_count += n;
  job.taken += n;
  if (job.taken < job.count)
    return;
  job.count = 0;
  u32 next = disc_lba + disc_count;
  s32 left = lba + sectors - next;
  if (sectors && left > 0)
    request(next, DISC_SECTORS, least(left, DISC_SECTORS));
}

/* Is the sector at lba in RAM? 0: not yet, -1: it cannot be read */
static int fetch_sector(void)
{
  if (ordered) {	/* the guest did not wait for that */
    disc_wait();
    ordered = 0;
  }
  if (asked) {
    if (!(CD_BLOCKING ? disc_wait() : disc_poll()))
      return 0;
    asked = 0;
  }
  while (lba - disc_lba >= disc_count) {
    if (!job.count) {
      u32 n = least(sectors, DISC_SECTORS);
      request(lba, disc_count && lba == disc_lba + disc_count ? DISC_SECTORS : n, n);
    }
#if CD_BLOCKING
    int state = disc_wait();
#else
    int state = disc_poll();
#endif
    if (!state)
      return 0;
    if (state > 0 && lba - job.lba < job.count)
      copy_some();
    else {
      u32 at = job.lba, n = job.count, need = job.need;
      job.count = 0;	/* failed, or the guest wants something else by now */
      if (state < 0 && lba == at) {
        if (n == need)
          return -1;
        request(at, need, need);	/* Reading ahead can run into the end of the track. */
      }
    }
  }
  return 1;
}

/* Before other commands, which may also change the disc or tell of a change */
static void stop_reading(void)
{
  if (disc_busy())
    disc_wait();
  ordered = asked = 0;
  job.count = disc_count = 0;
}

static void read_chunk(void)
{
  int state = fetch_sector();
  if (state < 0) {
    finish(3);
    return;
  }
  int early = !state;
  if (!state)
    behind = 1;
  else if (LOW8(LOW_CD_1X) == 1) {
    s32 late = now() - due;
    early = late < 0;
    if (late <= SECTOR_CYCLES)
      behind = 0;
    else if (!behind)
      due = now();	/* the guest did not keep up */
  }
  if (early) {
    phase = WAIT;
    if (port[3] & READY) {
      port[3] &= ~READY;
      update_irq();
    }
    return;
  }
  u32 first = lba - disc_lba, n = least(disc_count - first, sectors);
  if (LOW8(LOW_CD_1X) == 1) {
    n = 1;
    due += SECTOR_CYCLES;
  }
  lba += n;
  sectors -= n;
  reply(n * 2048);
  source = disc + first * 2048;
}

/* PC-FX NEC commands share the PCE address formats. Consume the full
 * physical reply, including the padding absent from PCE TOC replies. */
#ifndef DRIVE_TRIES
#define DRIVE_TRIES 4000000 /* about ten seconds */
#endif
/* Seeking across the whole disc takes a second or more. */
static int drive(u8 *cdb, int size, int count)
{
  disc_free_bus();
  stop_command(cdb);
  eris_scsi_command(cdb, size);
  int got = 0;
  for (int tries = 0; tries < DRIVE_TRIES; ++tries) {
    scsi_phase p = eris_scsi_get_phase();
    if (p == SCSI_PHASE_DATA_IN && got < count) {
      got += eris_scsi_data_in(data + got, count - got);
      if (got < count)	/* it waits for seconds itself */
        break;
    }
    if (p == SCSI_PHASE_STATUS) {
      int good = eris_scsi_status() == 0 && got == count;
      stop_result(good ? 1 : 2);
      return good;
    }
    if (p == SCSI_PHASE_BUS_FREE)
      break;
  }
  disc_free_bus();
  return 0;
}

static u32 msf(const u8 *p)
{
  u32 n = 0;
  for (int i = 0; i < 3; ++i)
    n = n * (i == 2 ? 75 : 60) + (p[i] >> 4) * 10 + (p[i] & 15);
  return n;
}

static void order(void)
{
  disc_command(cmd);
  ordered = 1;
}

static void execute(void)
{
  int n = 0;
  /* The guest does not know that we asked the drive something, and if that takes long it must not stand still. */
  int later = !CD_BLOCKING && asked && disc_busy() && cmd[0] >= 0xd8 && cmd[0] <= 0xda;
  sectors = 0;
  /* A read also stops audio, and the disc may have been changed. */
  if (later)
    asked = disc_count = 0;	/* there is no job, or we would not have asked */
  else if (cmd[0] != 3 && cmd[0] != 8) {
    stop_reading();
#if CD_BLOCKING
    cd_cycles += DRIVE_CYCLES;
#endif
  }
  switch (cmd[0]) {
  case 0:
    if (!drive(cmd, 6, 0) && !drive(cmd, 6, 0))
      return finish(2);
    break;
  case 3:
    for (int i = 0; i < 18; ++i)
      data[i] = 0;
    data[0] = 0x70;
    data[2] = sense;
    data[7] = 10;
    data[12] = sense == 2 ? 0x0b : sense == 3 ? 0x11 : sense ? 0x20 : 0;
    sense = 0;
    return reply(18);
  case 8:
    audio_irq = 0;
    lba = ((cmd[1] & 31) << 16) | (cmd[2] << 8) | cmd[3];
    sectors = cmd[4] ? cmd[4] : 256;
    due = now() + SEEK_SECTORS * SECTOR_CYCLES;
    behind = 0;
    return read_chunk();
  case 0xde:
    cmd[1] &= 3;
    if (cmd[1] == 3)
      return finish(5);
    n = 2 + cmd[1];
    if (cmd[1] == 2 && !cmd[2])
      cmd[2] = 1;
    if (cmd[1] == 2 && cmd[2] == 0xaa)
      cmd[1] = 1;
    if (!drive(cmd, 10, 4) && !drive(cmd, 10, 4))
      return finish(2);
    return reply(n);
  case 0xdd:
    cmd[1] = n = 10;
    break;
  case 0xd8:
    audio_irq = 0;
    cmd[1] = cmd[1] ? 1 : 0;
    break;
  case 0xd9:
    /* PCE 1 loops and 2 interrupts. PC-FX 4 loops and 3 plays stereo once. */
    audio_irq = (cmd[1] & 3) == 2;
    audio_end = (cmd[9] & 0xc0) == 0x40 ? msf(cmd + 2) : 0;
    audio_poll = g_cpu.frames;
    cmd[1] &= 3;
    cmd[1] = cmd[1] == 1 ? 4 : cmd[1] ? 3 : 0;
    break;
  case 0xda:
    audio_irq = 0;
    break;
  default:
    return finish(5);
  }
  if (cmd[0] >= 0xd8 && cmd[0] <= 0xda) {
    /* A seek to a track can take a second. The guest runs on and sees a busy drive. */
    if (later)
      ordered = LATER;
    else
      order();
    phase = WAIT;
    if (CD_BLOCKING)
      cd_finish_command();
    return;
  }
  if (cmd[0] && !drive(cmd, 10, n))
    return finish(5);
  if (n) {
    if (data[0] == 1)
      data[0] = 2;
    data[1] = 0;
    return reply(n);
  }
  finish(0);
}

static void ordered_done(int error)
{
  ordered = 0;
  if (phase != WAIT)	/* the guest reset the drive */
    return;
  if (error) {
    audio_irq = 0;
    return finish(5);
  }
  finish(0);
  if (cmd[0] == 0xd9 && audio_irq) {
    /* The drive stays busy with its status to be read until the end of the
     * audio, which cd_poll reports. Games ask for that to follow the music. */
    port[3] &= ~DONE;
    update_irq();
  }
}

/* ADPCM RAM doubles as a data transfer buffer. Only convert on playback. */
static u8 samples[65536] __attribute__((aligned(4))), read_latch;
static u16 read_addr, write_addr;
static u32 remaining;
/* Pages of 256 bytes that were written since the last sample started, see find_sound */
static u8 written[256] __attribute__((aligned(4)));

static void note_written(u32 from, u32 n)
{
  for (u32 page = from >> 8; page <= (from + n - 1) >> 8; ++page)
    written[page & 0xff] = 1;
}

static void king_write(u16 reg, u32 value)
{
  int irq = irq_disable();	/* see disc.c */
  out16(0x600, reg);
  out32(0x604, value);
  irq_restore(irq);
}

static u16 sample_address(void) { return port[8] | (port[9] << 8); }

static void sample_half(int half)
{
  u8 old = port[3];
  port[3] = (old & ~4) | (half ? 4 : 0);
  if (old != port[3])
    update_irq();
}

static void count_writes(u32 n)
{
  /* HALF samples the counter before the last byte. The 17-bit length
   * saturates independently of the wrapping 16-bit address. */
  if (!(port[13] & 16)) {
    remaining += n - 1;
    sample_half(remaining < 32768);
    remaining = remaining >= 0x1ffff ? 0x1ffff : remaining + 1;
  } else
    sample_half(remaining < 32768);
}

static void sample_dma(void)
{
  while (phase == DATA && (port[11] & 3)) {
    while (pos < length) {
      u32 n = length - pos;
      if (n > 65536u - write_addr)
        n = 65536u - write_addr;
      copy_up(samples + write_addr, source + pos, n);
      note_written(write_addr, n);
      write_addr += n;
      pos += n;
      count_writes(n);
    }
    if (sectors)
      read_chunk();
    else
      finish(0);
  }
}

/* Two source blocks at most. KING's intermediate flag retires the first.
 * Extend the end address only after upload, so a slow poll or blocking
 * disc read can cause a gap but cannot play stale KRAM. */
enum { BASE = ARCADE_ADPCM, LIMIT = 0x40000, BLOCK = 1024 };
static struct converter codec, before_tail;
static u32 head, tail, next_word;
static int divisor, rate;

/* Games play the same few sounds over and over, and converting one again each time took Sapphire up to
 * a sixth of its time. So what was converted stays in KRAM until the guest writes to that part of ADPCM RAM, or
 * there is no more room. All of the ADPCM RAM fits at the rates that games use. A sound that was cut off
 * is there up to where it got, and goes on from the state at the end of that. */
#define SOUNDS 32
#define NOWHERE 0x10000
static struct sound {
  u32 from;	/* in ADPCM RAM, or NOWHERE: not to be found again */
  u32 at, limit;	/* KRAM words */
  u32 done;	/* bytes, in whole slices */
  u32 last;	/* bytes of an incomplete slice behind that, where the sound ended */
  int divisor;
  struct converter end;	/* after done */
} sounds[SOUNDS], *sound = sounds;
static u32 sound_count, free_word = BASE;
static u32 offset;	/* of read_addr in the sound */

/* The words that convert() makes of so many bytes */
static u32 words_for(u32 bytes) { return ((bytes * 2 * divisor >> rate) + 3) >> 2; }

/* The room that the rest of the sound takes: all if it has no end */
static u32 words_left(void)
{
  if ((port[13] & 16) || !(port[13] & 64))
    return LIMIT - BASE;
  u32 n = (words_for(remaining) + 255) & ~255;
  return n < LIMIT - BASE ? n : LIMIT - BASE;
}

/* The one that starts at read_addr, if it is still what is in ADPCM RAM */
static struct sound *find_sound(void)
{
  typedef u32 alias_word __attribute__((may_alias));
  u32 any = 0;
  for (int i = 0; i < 64; ++i)
    any |= ((alias_word *)written)[i];
  if (any) {
    for (struct sound *s = sounds; s < sounds + sound_count; ++s)
      if (s->from != NOWHERE && s->done + s->last)
        for (u32 page = s->from >> 8; page <= (s->from + s->done + s->last - 1) >> 8; ++page)
          if (written[page & 0xff]) {
            s->from = NOWHERE;
            break;
          }
    for (int i = 0; i < 64; ++i)
      ((alias_word *)written)[i] = 0;
  }
  u32 need = words_left();
  for (struct sound *s = sounds; s < sounds + sound_count; ++s)
    if (s->from == read_addr && s->divisor == divisor) {
      if (s->at + need <= s->limit)
        return s;
      s->from = NOWHERE;	/* It was shorter then. */
    }
  return 0;
}

static struct sound *new_sound(u32 from)
{
  u32 need = words_left();
  if (sound_count == SOUNDS || free_word + need > LIMIT) {
    sound_count = 0;
    free_word = BASE;
  }
  struct sound *s = &sounds[sound_count++];
  s->from = from;
  s->at = free_word;
  s->limit = free_word += need;
  s->done = s->last = 0;
  s->divisor = divisor;
  s->end = codec;
  return s;
}

static u32 available(u32 queued)
{
  if ((port[13] & 16) || !(port[13] & 64))
    return BLOCK;
  if (remaining <= queued)
    return 0;
  return remaining - queued > BLOCK ? BLOCK : remaining - queued;
}

/* Blocks are converted a slice per poll, and playback starts after the first
 * slice. A whole block takes most of a frame, which held up both the sample and
 * the guest. A slice lasts two frames, and there are about two polls in each. */
static u32 slice_done, slice_end;	/* in the block that is being converted, or 0 */
static int filling_head;

/* Reading the flags of KING clears them. */
static u16 king_status;
static void read_status(void)
{
  int irq = irq_disable();
  out16(0x600, 0x53);
  king_status |= in16(0x604);
  irq_restore(irq);
}

/* Multiples of 32 bytes end on a whole KING word at any rate. */
static u32 slice_size(void) { return (512 / divisor + 31) & ~31; }

/* May the sound go on up to this word? It gets longer if the guest adds to it while it plays. */
static int more_room(u32 end)
{
  if (end <= sound->limit)
    return 1;
  end = (end + 255) & ~255;
  if (sound->limit != free_word || end > LIMIT)
    return 0;
  sound->limit = free_word = end;
  return 1;
}

static void append_slice(void)
{
  u32 n = slice_end - slice_done, size = slice_size();
  u32 at = offset + (filling_head ? 0 : head) + slice_done;
  struct converter before = codec;
  int have = at < sound->done || (at == sound->done && n == sound->last);
  u32 words;
  if (have) {
    if (at < sound->done && n > sound->done - at)
      n = sound->done - at;
    words = words_for(n);
    codec = sound->end;
  } else {
    if (n > size)
      n = size;
    king_set_kram_write(next_word, 1);
    words = convert(&codec, samples, read_addr + (filling_head ? 0 : head) + slice_done, n,
                    divisor, rate);
  }
  read_status();
  if (king_status & 1) {	/* too late, it has stopped. sample_poll starts over. */
    codec = before;
    return;
  }
  if (!have) {
    if (at != sound->done)
      sound->from = NOWHERE;	/* It goes on where it once ended. */
    else if (n & 31)
      sound->last = n;
    else {
      sound->done += n;
      sound->last = 0;
      sound->end = codec;
    }
  }
  next_word += words;
  slice_done += n;
  king_write(0x59, next_word - 1);
  if (slice_done == slice_end) {
    if (!filling_head)
      tail = slice_end;
    slice_end = 0;
    filling_head = 0;
  }
}

static void append_samples(void)
{
  if (!slice_end) {
    u32 n = available(head);
    if (tail || head != BLOCK || !n || !more_room(next_word + words_for(n)) ||
        divisor != 16 - (port[14] & 15))
      return;
    slice_done = 0;
    slice_end = n;
    before_tail = codec;
    king_write(0x5a, next_word >> 6);
  }
  append_slice();
}

/* Play from read_addr on: a new sound, or the rest of one that stopped because the conversion was late.
 * KING starts at multiples of 256 words. */
static void start_queue(int fresh)
{
  divisor = 16 - (port[14] & 15);
  rate = divisor >= 8 ? 3 : divisor >= 4 ? 2 : divisor >= 2 ? 1 : 0;
  head = available(0);
  tail = slice_done = 0;
  slice_end = head;
  filling_head = 1;
  struct sound *s;
  if (fresh)
    s = find_sound();
  else {
    u32 at = words_for(offset);
    s = sound->divisor == divisor && offset <= sound->done && !(at & 255) &&
        sound->at + at + words_for(head) <= sound->limit ? sound : 0;
  }
  if (!s) {
    s = new_sound(fresh ? read_addr : NOWHERE);
    offset = 0;
  }
  sound = s;
  next_word = s->at + words_for(offset);
  king_write(0x51, 0);
  king_write(0x58, next_word >> 8);
  king_write(0x5a, 0);
  read_status();
  king_status = 0;
  append_slice();
  adpcm_set_control(rate, 1, 0, 0, 1);
  king_write(0x50, 1 | (rate << 2));
}

static void retire_samples(u32 n)
{
  int half = remaining < 32768;
  read_addr += n;
  offset += n;
  if (!(port[13] & 16)) {
    half = remaining < n + 32767;
    if (n > remaining || (n == remaining && (port[13] & 64))) {
      /* Stop mode fetches one final byte without decoding it. */
      half = !(port[12] & 1);
      if (n == remaining)
        ++read_addr;
      remaining = 0;
      port[12] |= 1;
      port[3] |= 8;
      if (port[13] & 64) {
        king_write(0x50, 0);
        port[12] &= ~8;
      }
    } else
      remaining -= n;
  }
  sample_half(half);
  update_irq();
}

static void play_samples(void)
{
  king_write(0x50, 0);
  adpcm_set_control(0, 1, 0, 1, 1);
  codec = (struct converter){0};
  slice_end = offset = 0;
  set_volume();
  port[12] |= 8;
  sample_half(remaining < 32768);
  if (available(0))
    start_queue(1);
  else
    retire_samples(0);
}

static void sample_poll(void)
{
  if (!(port[12] & 8))
    return;
  read_status();
  u16 status = king_status;
  king_status = 0;
  if ((status & 2) && !filling_head && (tail || slice_end)) {
    /* KING got to the second block. If that is not complete, it becomes the
     * first one and goes on filling. */
    retire_samples(head);
    if (tail) {
      head = tail;
      tail = 0;
    } else {
      head = slice_end;
      filling_head = 1;
    }
    if (!(port[12] & 8))
      return;
  }
  if (status & 1) {
    if (tail || (slice_end && !filling_head))
      codec = before_tail;	/* END without INTERMEDIATE: it stopped before the second block */
    else if (slice_end)
      head = slice_done;	/* KING was faster than the conversion */
    slice_end = 0;
    retire_samples(head);
    if (port[12] & 8)
      start_queue(0);
  } else
    append_samples();
}

/* The drive told where the audio is, if ok. Has it come to its end? If not, look again after half of the time
 * that is left. */
static void where_audio(int ok)
{
  u32 wait = 16;
  if (ok) {
    u32 now = msf(place + 7);
    if (place[0] == 3) {
      audio_irq = 0;
      port[3] |= DONE;
      update_irq();
    } else if (audio_end) /* 75 CD frames per 60 guest frames */
      wait = audio_end > now + 20 ? (audio_end - now) * 2 / 5 : 8;
  }
  audio_poll = g_cpu.frames + wait;
}

void cd_poll(void)
{
#if HWTESTS
  ++g_alive;
#endif
  if (ordered) {
    int state = disc_poll();
    if (state && ordered == LATER) {
      if (phase == WAIT)
        order();
      else
        ordered = 0;	/* the guest reset the drive */
    } else if (state)
      ordered_done(state < 0);
  } else if (phase == WAIT) {
    read_chunk();
    sample_dma();
  }
  /* What was there before is used up once the first of it was copied. */
  if (job.count && job.taken)
    copy_some();
  if ((port[15] & 8) && fade_ticks < 859) {
    ++fade_ticks;
    set_volume();
  }
  if (asked) {
    int state = disc_poll();
    if (state) {
      asked = 0;
      if (audio_irq)
        where_audio(state > 0);
    }
  }
  /* Only ask at bus idle, or while the play command itself still waits for
   * the end. */
  if (audio_irq && !asked && !disc_busy() && !job.count && (phase == FREE || phase == STATUS) &&
      (s32)(g_cpu.frames - audio_poll) >= 0) {
    static const u8 q[10] = {0xdd, 10};
    disc_query(q, place, sizeof(place));
    asked = 1;
#if CD_BLOCKING
    asked = 0;
    where_audio(disc_wait() > 0);
#endif
  }
#if CD_GAMES
  if (g_cd_mode)
    save_poll();
#endif
  sample_poll();
}

static void sample_control(u8 old, u8 value)
{
  u16 address = sample_address();
  if (value & 128) {
    king_write(0x50, 0);
    port[8] = port[9] = port[11] = port[12] = port[13] = 0;
    port[3] &= ~12;
    read_addr = write_addr = remaining = read_latch = 0;
  } else {
    if ((value & ~old) & 2)
      write_addr = address - !(value & 1);
    if ((value & ~old) & 8)
      read_addr = address - !(value & 4);
    if (value & 16) {
      remaining = address;
      port[12] &= ~1;
      port[3] &= ~8;
    }
    if (value & 32) {
      if (!(port[12] & 8))
        play_samples();
    } else if (port[12] & 8) {
      king_write(0x50, 0);
      port[12] &= ~8;
    }
  }
  update_irq();
}

static void advance(void)
{
  switch (phase) {
  case COMMAND:
    cmd[used++] = port[1];
    if (used == (cmd[0] < 0x20 ? 6 : (cmd[0] & 0xe0) == 0xa0 ? 12 : 10))
      execute();
    break;
  case DATA:
    if (++pos == length) {
      if (sectors)
        read_chunk();
      else
        finish(0);
    }
    break;
  case STATUS:
    phase = MESSAGE;
    break;
  case MESSAGE:
    phase = FREE;
    port[3] &= ~DONE;
    update_irq();
    break;
  }
}

void ext1_init(void)
{
}

void ext1_reset(void)
{
  audio_irq = fade_ticks = sense = sectors = 0;
  if (g_cd_mode) {
    stop_reading();
    sample_control(0, 128);
  }
  phase = FREE;
  for (int i = 0; i < 16; ++i)
    port[i] = 0;
  if (g_cd_mode)
    set_volume();
}

#if JIT
extern u8 code_map[][0x400], bank_protected[];	/* see jit.c */
#endif

/* How many of the n bytes at from can be stored at guest address to and after it without the
 * translator or a device noticing? At most up to the end of the bank. */
u32 cd_writable(u32 to, const u8 *from, u32 n, u8 **host)
{
  u32 page = to >> 13, ofs = to & 0x1fff;
  u8 *p = g_mpr_write[page];
  if (n > 0x2000 - ofs)
    n = 0x2000 - ofs;
#if JIT && PCE_CD_MEMORY
  if (!p && g_mprmap[page] && bank_protected[g_mprmap_val[page]]) {
    /* Only CD RAM is ever protected. Stop at a byte that was translated and changes. Games load the same code again. */
    const u8 *map = code_map[g_mprmap_val[page] - 0x68];
    u32 i = ofs, end = ofs + n;
#if PCE_CD_MEMORY == 2
#define SAME(i) 0
#else
    from -= ofs;
    const u8 *old = g_mprmap[page];
#define SAME(i) (old[i] == from[i])
#endif
    while (i < end && (!(map[i >> 3] >> (i & 7) & 1) || SAME(i)))
      i += map[i >> 3] ? 1 : 8 - (i & 7);
    n = (i < end ? i : end) - ofs;
    p = g_mprmap[page];
  }
#endif
  /* The pointer, the count and the stack are not to be overwritten. */
  if (!p || (p == g_cpuram && ofs < 0x200))
    return 0;
  *host = p + ofs;
  return n;
}

#if PCE_CD_MEMORY
#ifndef NO_BULK
#define NO_BULK 0
#endif
static int code_is(u32 pc, const u8 *code, u32 n)
{
  for (u32 i = 0; i < n; ++i)
    if (mem_r8(pc + i) != code[i])
      return 0;
  return 1;
}

/* n bytes of the reply to guest address to. Returns how many were stored: less at the end of
 * a bank, or if the translator or a device has to know. */
static u32 store_reply(u32 to, u32 n)
{
#if PCE_CD_MEMORY == 2
  int bank = g_mprmap_val[to >> 13];
  if ((bank & 0xfc) == 0x40) {
    n = least(n, 0x2000 - (to & 0x1fff));
    arcade_put(bank & 3, source + pos, n);
    return n;
  }
#endif
  u8 *host;
  const u8 *from = source + pos;
  n = cd_writable(to, from, n, &host);
  if (n)
    copy_up(host, from, n);
  return n;
}

/* Two loops with which games take data from the drive:
 *   LDA $1808 / STA $1A00 / some NOPs / DEY or DEX / BNE back
 *   LDA $1808 / STA (zp),Y / some NOPs / INY / maybe CPY # / BNE back
 * If this read comes from there, do as many iterations as fit before the next event, and
 * leave the state of the guest as they would. The one that reads now is left to the guest, and
 * so is the last of the loop. pc is that of the next instruction, left the cycles to the next
 * event. The NOPs wait for the drive, which is not needed here, so charge less. */
#define LOOP_CYCLES 10
static void run_loop(u32 pc, s32 left)
{
  static const u8 load[] = {0xad, 0x08, 0x18};
  if (NO_BULK || length - pos < 4)
    return;
  pc = (pc - 3) & 0xffff;
  if (g_mprmap_val[0] != 0xff || !code_is(pc, load, sizeof(load)))
    return;
  u32 to = 0, at = pc + 5, n;
  u8 op = mem_r8(pc + 3), *count;
  int up = op == 0x91;
  if (up)
    to = mem_r8(0x2000 + mem_r8(pc + 4)) | mem_r8(0x2000 + ((mem_r8(pc + 4) + 1) & 0xff)) << 8;
#if PCE_CD_MEMORY == 2
  else if (op == 0x8d && mem_r8(pc + 5) == 0x1a && !(mem_r8(pc + 4) & 0x8e)) {
    to = mem_r8(pc + 4);
    ++at;
  }
#endif
  else
    return;
  while (at < pc + 24 && mem_r8(at) == 0xea)
    ++at;
  op = mem_r8(at++);
  if (up) {
    if (op != 0xc8)
      return;
    u8 end = 0;
    if (mem_r8(at) == 0xc0) {
      end = mem_r8(at + 1);
      at += 2;
    }
    count = &g_cpu.y;
    n = (end - *count - 1) & 0xff;
  } else {
    count = op == 0x88 ? &g_cpu.y : op == 0xca ? &g_cpu.x : 0;
    if (!count)
      return;
    n = (*count - 1) & 0xff;
  }
  if (mem_r8(at) != 0xd0 || ((at + 2 + (s8)mem_r8(at + 1)) & 0xffff) != pc)
    return;
  int slow = g_cpu.speed ? 0 : 2;
  left = (left >> slow) - 1;
  if (left <= 0)
    return;
  n = least(least(n, length - pos - 1), left / LOOP_CYCLES);
  if (up) {
    n = store_reply((to + *count) & 0xffff, least(n, 256 - *count));
    *count += n;
  } else {
#if PCE_CD_MEMORY == 2
    arcade_put(to >> 4 & 3, source + pos, n);
#endif
    *count -= n;
  }
  pos += n;
  cd_cycles += n * LOOP_CYCLES << slow;
}
#endif

/* Up to n reads of $180A at once, or 0 if they do more than read. */
static u32 take_samples(u8 *to, u32 n)
{
  /* Reads past the length only set flags, which stay as they are after the
   * first one. Valis reads all of its pictures like this. */
  int counting = !(port[13] & 16) && remaining, ended = !(port[13] & 16) && !remaining;
  if (counting)
    n = least(n, remaining);
  if (!n || (ended && (!(port[12] & 1) || (port[3] & 12) != 8)))
    return 0;
  /* Each read gives the byte of the one before. */
  *to++ = read_latch;
  for (u32 left = n - 1; left;) {
    u32 k = least(left, 65536u - read_addr);
    copy_up(to, samples + read_addr, k);
    to += k;
    read_addr += k;
    left -= k;
  }
  read_latch = samples[read_addr++];
  /* As the last of these reads leaves it */
  if (counting) {
    remaining -= n;
    sample_half(remaining + 1 < 32768);
  } else if (!ended)
    sample_half(remaining < 32768);
  return n;
}

/* X and Y of the guest are in g_cpu for run_loop, and are taken back from there. */
u8 ext1_io_r(u16 adr, u32 pc, s32 left)
{
  if (!g_cd_mode)
    return 0xff;
#if PCE_CD_MEMORY == 2
  if ((adr & 0x300) == 0x200)
    return arcade_r(adr & 0xff);
#endif
#if DISC_PART == 1
  /* Its ID and version. Games look there right after they were loaded, if at all. */
  if ((adr & 0x3fe) == 0x2fe && g_card == CARD_ASK)
    card_start(1);
#endif
  if ((adr & 0xc0) == 0xc0) {
    static const u8 id[8] = {0xff, 0xaa, 0x55, 0, 0xff, 0xaa, 0x55, 3};
    return adr & 8 ? 0xff : id[adr & 7];
  }
  u8 value;
  switch (adr & 15) {
  case 0:
    if (phase == WAIT)
      return DATA;
    return phase | (phase && !(port[2] & 128) ? 0x40 : 0);
  case 1:
    return phase == DATA      ? source[pos]
           : phase == STATUS  ? result
           : phase == MESSAGE ? 0
                              : port[1];
  case 3:
    mem_backup_enable(0);
    value = port[3];
    port[3] ^= 2;
    return value;
  case 7:
    return 0;
  case 8:
    if (phase != DATA)
      return 0;
#if PCE_CD_MEMORY
    run_loop(pc, left);
#endif
    value = source[pos];
    advance();
    return value;
  case 10:
    value = read_latch;
    read_latch = samples[read_addr++];
    sample_half(remaining < 32768);
    if (!(port[13] & 16)) {
      if (remaining)
        --remaining;
      else {
        port[12] |= 1;
        port[3] |= 8;
        sample_half(0);
        if ((port[13] & 64) && (port[12] & 8)) {
          king_write(0x50, 0);
          port[12] &= ~8;
        }
        update_irq();
      }
    }
    return value;
  case 12:
    sample_poll();
    return port[12];
  default:
    return port[adr & 15];
  }
}

void ext1_io_w(u16 adr, u8 dat)
{
  if (!g_cd_mode)
    return;
#if PCE_CD_MEMORY == 2
  if ((adr & 0x300) == 0x200)
    return arcade_w(adr & 0xff, dat);
#endif
  adr &= 15;
  u8 old = port[adr];
  if (adr == 3 || adr == 12)
    return;
  port[adr] = dat;
  switch (adr) {
  case 7:
    if (dat & 128)
      mem_backup_enable(1);
    break;
  case 8:
  case 9:
    if (port[13] & 16)
      remaining = sample_address();
    break;
  case 10:
    written[write_addr >> 8] = 1;
    samples[write_addr++] = dat;
    count_writes(1);
    break;
  case 11:
    sample_dma();
    break;
  case 13:
    sample_control(old, dat);
    break;
  case 15:
    if (!(dat & 8))
      fade_ticks = 0;
    set_volume();
    break;
  case 0:
    /* The drive ignores a selection while it has a status to deliver. The
     * BIOS takes that first if it interrupts audio. */
    if (phase == STATUS || phase == MESSAGE)
      break;
    phase = COMMAND;
    used = 0;
    port[3] &= ~(DONE | READY);
    update_irq();
    break;
  case 2:
    if ((old & ~dat) & 128) {
      advance();
      if (port[11] & 3)
        sample_dma();
    }
    update_irq();
    break;
  case 4:
    if (dat & 2) {
      phase = FREE;
      audio_irq = 0;
      port[11] = 0;
      port[3] &= ~(DONE | READY);
      update_irq();
    }
    break;
  }
}

#if CD_GAMES
/* 16 KiB or more for a moment, or 0 while a game takes data from there */
u8 *cd_borrow(void)
{
  if (phase == DATA || (job.count && job.taken))
    return 0;
  disc_count = 0;
  return disc;
}

/* Before the menu comes back */
void cd_stop(void)
{
  static const u8 pause[10] = {0xda};
  phase = FREE;
  sectors = 0;
  stop_reading();
  drive((u8*)pause, 10, 0);
}

/* ---- what the native BIOS calls, see bios/bios.c ---- */

/* Send a command of n bytes. A status that nobody took yet is dropped. */
void cd_command(const u8 *c, int n)
{
  phase = FREE;
  port[3] &= ~(DONE | READY);
  port[11] = 0;
  for (int i = 0; i < n; ++i)
    cmd[i] = c[i];
  execute();
}

/* The part of the reply that is there already */
u32 cd_data(const u8 **from)
{
  *from = source + pos;
  return phase == DATA ? length - pos : 0;
}

void cd_take(u32 n)
{
  pos += n;
  if (pos < length)
    return;
  if (sectors)
    read_chunk();
  else
    finish(0);
}

/* Take the status and message. Returns the sense code of an error or 0. */
int cd_end(void)
{
  if (phase == DATA || phase == WAIT) {	/* it does not want the rest */
    sectors = 0;
    finish(0);
  }
  int bad = phase == STATUS && result, code = sense == 2 ? 0x0b : sense == 3 ? 0x11 : 0x20;
  phase = FREE;
  port[3] &= ~(DONE | READY);
  update_irq();
  if (!bad)
    return 0;
  sense = 0;
  return code;
}

/* Bytes from and to ADPCM RAM at its current addresses. At least one of n is read. */
u32 adpcm_get(u8 *to, u32 n)
{
  u32 got = port[12] & 8 ? 0 : take_samples(to, n);
  if (got)
    return got;
  *to = ext1_io_r(10, 0, 0);
  return 1;
}

void adpcm_put(const u8 *from, u32 n)
{
  note_written(write_addr, n);
  for (u32 left = n; left;) {
    u32 k = least(left, 65536u - write_addr);
    copy_up(samples + write_addr, from, k);
    from += k;
    write_addr += k;
    left -= k;
  }
  count_writes(n);
}
#endif
