#include "top.h"
#include "adpcm.h"
#include <eris/cd.h>
#include <eris/scsi.h>
#include <eris/low/soundbox.h>

/* The guest owns ACK. Keep REQ low while ACK is asserted, even if
 * the next byte is already available in the PC-FX read buffer. */
enum { FREE = 0, COMMAND = 0x90, DATA = 0x88, STATUS = 0x98, MESSAGE = 0xb8 };
enum { DONE = 0x20, READY = 0x40 };
static u8 port[16], cmd[12], phase, result, sense, used;
static u32 lba, sectors, pos, length;
static u8 data[256] __attribute__((aligned(4)));
/* Sectors read from the disc, valid from disc_lba on. The drive needs about
 * half a second to start on any command, so read a request in one go and more
 * than that if it follows on from the last one. The scratch window in KRAM is
 * as large and ends below the ADPCM blocks. */
#if PCE_CD_MEMORY == 1
#define DISC_SECTORS 64
#else
#define DISC_SECTORS 8
#endif
static u8 disc[DISC_SECTORS * 2048] __attribute__((aligned(4)));
static u32 disc_lba, disc_count;
static const u8 *source = data;	/* of the reply */
static u8 audio_irq;
/* End of the audio in CD frames, 0 if unknown, and when to look for it. */
static u32 audio_end, audio_poll;
static u32 fade_ticks;
/* Fast clocks that the access took, for the guest. See cd_io_r in ext2.S. */
u32 cd_cycles;
/* The V810 waits for the drive, which holds up the guest. On a PC Engine the
 * guest runs on and sees VBlanks during any seek. Valis needs one: it starts a
 * load with interrupts masked, and the System Card turns the VBlank interrupt
 * off after the seek. The VBlank flagged before that has to be left over for
 * the program that was loaded, or it hangs with a black screen. So let a guest
 * frame pass, which delivers the VBlank that came in the meantime. */
#define DRIVE_CYCLES 119665

static void set_volume(void)
{
  u32 duration =
      port[15] & 4 ? 358 : 859; /* 2.5 or 6 s at 50k clocks per slice */
  u8 volume = fade_ticks >= duration ? 0 : 63 - fade_ticks * 63 / duration;
  u8 cd = port[15] & 2 ? 63 : volume;
  u8 adpcm = port[15] & 2 ? volume : 63;
  eris_low_cdda_set_volume(cd, cd);
  eris_low_adpcm_set_volume(0, adpcm, adpcm);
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

static int read_disc(u32 n)
{
  disc_lba = lba;
  disc_count = 0;
  cd_cycles += DRIVE_CYCLES;
  if (!eris_cd_read_dma(lba, disc, n * 2048, 0x8000, DISC_SECTORS * 1024))
    return 0;
  disc_count = n;
  return 1;
}

static void read_chunk(void)
{
  if (lba - disc_lba >= disc_count) {
    u32 n = sectors > DISC_SECTORS ? DISC_SECTORS : sectors;
    int ahead = disc_count && lba == disc_lba + disc_count;
    /* Reading ahead can run into the end of the track. */
    if (!(ahead && read_disc(DISC_SECTORS)) && !read_disc(n)) {
      finish(3);
      return;
    }
  }
  u32 first = lba - disc_lba, n = disc_count - first;
  if (n > sectors)
    n = sectors;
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
static void free_bus(void)
{
  eris_cd_bus_settle();
  if (eris_scsi_get_phase() == SCSI_PHASE_BUS_FREE)
    return;
  /* A drive that is still at work takes no other command, and one sent anyway
   * leaves the bus hanging for good. */
  eris_scsi_reset();
  for (int tries = 0; tries < 200000; ++tries)
    if (eris_scsi_get_phase() == SCSI_PHASE_BUS_FREE)
      break;
}

/* Seeking across the whole disc takes a second or more. */
static int drive(u8 *cdb, int size, int count)
{
  free_bus();
  eris_scsi_command(cdb, size);
  int got = 0;
  for (int tries = 0; tries < DRIVE_TRIES; ++tries) {
    scsi_phase p = eris_scsi_get_phase();
    if (p == SCSI_PHASE_DATA_IN && got < count)
      got += eris_scsi_data_in(data + got, count - got);
    if (p == SCSI_PHASE_STATUS)
      return eris_scsi_status() == 0 && got == count;
    if (p == SCSI_PHASE_BUS_FREE)
      break;
  }
  free_bus();
  return 0;
}

static u32 msf(const u8 *p)
{
  u32 n = 0;
  for (int i = 0; i < 3; ++i)
    n = n * (i == 2 ? 75 : 60) + (p[i] >> 4) * 10 + (p[i] & 15);
  return n;
}

static void execute(void)
{
  int n = 0;
  sectors = 0;
  /* A read also stops audio, and the disc may have been changed. */
  if (cmd[0] != 3 && cmd[0] != 8) {
    disc_count = 0;
    cd_cycles += DRIVE_CYCLES;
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
  if (cmd[0] && !drive(cmd, 10, n)) {
    if (cmd[0] == 0xd9)
      audio_irq = 0;
    return finish(5);
  }
  if (n) {
    if (data[0] == 1)
      data[0] = 2;
    data[1] = 0;
    return reply(n);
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

static void king_write(u16 reg, u32 value)
{
  out16(0x600, reg);
  out32(0x604, value);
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
  typedef u32 alias_word __attribute__((may_alias));
  while (phase == DATA && (port[11] & 3)) {
    while (pos < length) {
      u32 n = length - pos;
      if (n > 65536u - write_addr)
        n = 65536u - write_addr;
      u8 *dst = samples + write_addr;
      const u8 *src = source + pos;
      u32 i = 0;
      if (!((write_addr | pos) & 3))
        for (; i + 4 <= n; i += 4)
          *(alias_word *)(dst + i) = *(const alias_word *)(src + i);
      for (; i < n; ++i)
        dst[i] = src[i];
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
enum { BASE = 0x20000, BLOCK = 1024 };
static struct converter codec, before_tail;
static u32 head, tail, next_word;
static int divisor, rate;

static u32 available(u32 queued)
{
  if ((port[13] & 16) || !(port[13] & 64))
    return BLOCK;
  if (remaining <= queued)
    return 0;
  return remaining - queued > BLOCK ? BLOCK : remaining - queued;
}

/* Convert the second block a slice per poll. In one go it would hold up the
 * guest for most of a frame. */
static u32 slice_done, slice_end;

static void append_samples(void)
{
  if (!slice_end) {
    u32 n = available(head);
    if (tail || head != BLOCK || !n || next_word + BLOCK > 0x40000 ||
        divisor != 16 - (port[14] & 15))
      return;
    slice_done = 0;
    slice_end = n;
    before_tail = codec;
    king_write(0x5a, next_word >> 6);
  }
  u32 n = slice_end - slice_done;
  if (n > 256)
    n = 256;
  eris_king_set_kram_write(next_word, 1);
  next_word += convert(&codec, samples, read_addr + head + slice_done, n,
                       divisor, rate);
  slice_done += n;
  if (slice_done == slice_end) {
    tail = slice_end;
    slice_end = 0;
    king_write(0x59, next_word - 1);
  }
}

static void start_queue(void)
{
  divisor = 16 - (port[14] & 15);
  rate = divisor >= 8 ? 3 : divisor >= 4 ? 2 : divisor >= 2 ? 1 : 0;
  head = available(0);
  tail = slice_end = 0;
  eris_king_set_kram_write(BASE, 1);
  next_word = BASE + convert(&codec, samples, read_addr, head, divisor, rate);
  king_write(0x51, 0);
  king_write(0x58, BASE >> 8);
  king_write(0x59, next_word - 1);
  king_write(0x5a, 0);
  out16(0x600, 0x53);
  in16(0x604);
  eris_low_adpcm_set_control(rate, 1, 0, 0, 1);
  king_write(0x50, 1 | (rate << 2));
  append_samples();
}

static void retire_samples(u32 n)
{
  int half = remaining < 32768;
  read_addr += n;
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
  eris_low_adpcm_set_control(0, 1, 0, 1, 1);
  codec = (struct converter){0};
  slice_end = 0;
  set_volume();
  port[12] |= 8;
  sample_half(remaining < 32768);
  if (available(0))
    start_queue();
  else
    retire_samples(0);
}

static void sample_poll(void)
{
  if (!(port[12] & 8))
    return;
  out16(0x600, 0x53);
  u16 status = in16(0x604);
  if (!(status & 3)) {
    if (slice_end)
      append_samples();
    return;
  }
  /* KING got to the second block already. */
  if (status & 2)
    while (slice_end)
      append_samples();
  if ((status & 2) && tail) {
    retire_samples(head);
    head = tail;
    tail = 0;
    if (!(port[12] & 8))
      return;
  }
  if (status & 1) {
    /* END without INTERMEDIATE means KING stopped before the extension. */
    if (tail || slice_end)
      codec = before_tail;
    retire_samples(head);
    if (port[12] & 8)
      start_queue();
  } else
    append_samples();
}

void cd_poll(void)
{
  if ((port[15] & 8) && fade_ticks < 859) {
    ++fade_ticks;
    set_volume();
  }
  /* Only poll at bus idle, or while the play command itself still waits for
   * the end. Sub-Q shares the sector response buffer. The
   * command blocks for more than a frame, so wait for half of the time left
   * before asking again. */
  if (audio_irq && (phase == FREE || phase == STATUS) && (s32)(g_cpu.frames - audio_poll) >= 0) {
    static u8 q[10] = {0xdd, 10, 0, 0, 0, 0, 0, 0, 0, 0};
    u32 wait = 16;
    if (drive(q, 10, 10)) {
      u32 now = msf(data + 7);
      if (data[0] == 3) {
        audio_irq = 0;
        port[3] |= DONE;
        update_irq();
      } else if (audio_end) /* 75 CD frames per 60 guest frames */
        wait = audio_end > now + 20 ? (audio_end - now) * 2 / 5 : 8;
    }
    audio_poll = g_cpu.frames + wait;
  }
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
  if (g_cd_mode)
    eris_cd_set_attempts(3);
}

void ext1_reset(void)
{
  audio_irq = fade_ticks = sense = 0;
  if (g_cd_mode)
    sample_control(0, 128);
  phase = FREE;
  for (int i = 0; i < 16; ++i)
    port[i] = 0;
  if (g_cd_mode)
    set_volume();
}

/* The System Card reads into RAM with a loop of about ten instructions per
 * byte. If this read comes from there, copy a page and leave the byte after
 * it to the loop. A page takes it back to the same Y with the pointer one
 * page on, and it uses X only to look at the phase again. The caller charges
 * the time of the loop: games run scripts in the VBlank meanwhile, and Valis
 * hangs if a load takes no time.
 * Banks with translated code are not writable here: the store of the loop
 * itself drops the translations, then the next read gets on with the copy. */
static void copy_page(u32 pc, u32 y)
{
  static const u8 loop[] = {
    0xad, 0x08, 0x18, 0x91, 0xfa, 0xa5, 0xf8, 0xd0, 0x02, 0xc6, 0xf9,
    0x3a, 0x85, 0xf8, 0x05, 0xf9, 0xf0, 0x0a, 0xc8, 0xd0, 0xeb, 0xe6,
    0xfb, 0xca, 0xd0, 0xe6, 0x80, 0xc4};
  u32 i;
  if (phase != DATA || length - pos <= 256)
    return;
  pc = (pc - 3) & 0xffff;
  for (i = 0; i < sizeof(loop); ++i)
    if (mem_r8(pc + i) != loop[i])
      return;
  u8 *zp = g_mpr_write[1];
  if (!zp)
    return;
  u32 left = ((zp[0xf8] | zp[0xf9] << 8) - 1) & 0xffff;
  u32 to = (zp[0xfa] | zp[0xfb] << 8) + (y & 0xff);
  /* The pointer and the count are not to be overwritten. */
  if (left < 256 || to < 0x4000 || to > 0xff00)
    return;
  u8 *bank = g_mpr_write[to >> 13], *next = g_mpr_write[(to + 255) >> 13];
  if (!bank || !next)
    return;
  const u8 *from = source + pos;
  for (i = to; i < to + 256; ++i)
    (i >> 13 == to >> 13 ? bank : next)[i & 0x1fff] = *from++;
  pos += 256;
  --zp[0xf9];
  ++zp[0xfb];
  cd_cycles += (256 * 38 + 16) << (g_cpu.speed ? 0 : 2);
}

u8 ext1_io_r(u16 adr, u32 pc, u32 y)
{
  if (!g_cd_mode)
    return 0xff;
  if ((adr & 0xc0) == 0xc0) {
    static const u8 id[8] = {0xff, 0xaa, 0x55, 0, 0xff, 0xaa, 0x55, 3};
    return adr & 8 ? 0xff : id[adr & 7];
  }
  u8 value;
  switch (adr & 15) {
  case 0:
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
    copy_page(pc, y);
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
     * System Card takes that first if it interrupts audio. */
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
