#include "top.h"
#include "adpcm.h"
#include "cdmem.h"
#include "low.h"
#include <eris/cd.h>
#include <eris/scsi.h>
#include <pcfx/sound.h>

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
 * as large, see cdmem.h. */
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

static int read_disc(u32 n)
{
  disc_lba = lba;
  disc_count = 0;
  cd_cycles += DRIVE_CYCLES;
#if JIT
  jit_loaded = 1;
#endif
  if (!eris_cd_read_dma(lba, disc, n * 2048, ARCADE_SCRATCH, DISC_SECTORS * 1024))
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
enum { BASE = ARCADE_ADPCM, BLOCK = 1024 };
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

/* Blocks are converted a slice per poll, and playback starts after the first
 * slice. A whole block takes most of a frame, which held up both the sample and
 * the guest. A slice lasts two frames, and there are about two polls in each. */
static u32 slice_done, slice_end;	/* in the block that is being converted, or 0 */
static int filling_head;

/* Reading the flags of KING clears them. */
static u16 king_status;
static void read_status(void)
{
  out16(0x600, 0x53);
  king_status |= in16(0x604);
}

/* Multiples of 32 bytes end on a whole KING word at any rate. */
static u32 slice_size(void) { return (512 / divisor + 31) & ~31; }

static void append_slice(void)
{
  u32 n = slice_end - slice_done, size = slice_size();
  if (n > size)
    n = size;
  struct converter before = codec;
  king_set_kram_write(next_word, 1);
  u32 words = convert(&codec, samples, read_addr + (filling_head ? 0 : head) + slice_done, n,
                      divisor, rate);
  read_status();
  if (king_status & 1) {	/* too late, it has stopped. sample_poll starts over. */
    codec = before;
    return;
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
    if (tail || head != BLOCK || !n || next_word + BLOCK > 0x40000 ||
        divisor != 16 - (port[14] & 15))
      return;
    slice_done = 0;
    slice_end = n;
    before_tail = codec;
    king_write(0x5a, next_word >> 6);
  }
  append_slice();
}

static void start_queue(void)
{
  divisor = 16 - (port[14] & 15);
  rate = divisor >= 8 ? 3 : divisor >= 4 ? 2 : divisor >= 2 ? 1 : 0;
  head = available(0);
  tail = slice_done = 0;
  slice_end = head;
  filling_head = 1;
  next_word = BASE;
  king_write(0x51, 0);
  king_write(0x58, BASE >> 8);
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

/* The System Card moves data with loops of a dozen instructions per byte, which
 * the interpreter runs since they read a port. If this read comes from one of
 * them, do as many iterations as fit before the next event, and leave the state
 * of the guest as they would. The one that reads now is left to the guest, and
 * so is the last of the inner loop. The caller charges the time: games run
 * scripts in the VBlank meanwhile, and Valis hangs if a load takes no time. */
#ifndef NO_BULK
#define NO_BULK 0
#endif
#if JIT
extern u8 code_map[][0x400], bank_protected[];	/* see jit.c */
#endif

/* How many of the n bytes from guest address to on can be stored without the
 * translator or a device noticing? At most up to the end of the bank. */
#if BIOS_HLE
u32 cd_writable(u32 to, u32 n, u8 **host)
#define writable cd_writable
#else
static u32 writable(u32 to, u32 n, u8 **host)
#endif
{
  u32 page = to >> 13, ofs = to & 0x1fff;
  u8 *p = g_mpr_write[page];
  if (n > 0x2000 - ofs)
    n = 0x2000 - ofs;
#if JIT && PCE_CD_MEMORY
  if (!p && g_mprmap[page] && bank_protected[g_mprmap_val[page]]) {
    /* Only CD RAM is ever protected. Stop at a byte that was translated. */
    const u8 *map = code_map[g_mprmap_val[page] - 0x68];
    u32 i = ofs, end = ofs + n;
    while (i < end && !(map[i >> 3] >> (i & 7) & 1))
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

static int code_is(u32 pc, const u8 *code, u32 n)
{
  for (u32 i = 0; i < n; ++i)
    if (mem_r8(pc + i) != code[i])
      return 0;
  return 1;
}

static u32 least(u32 a, u32 b) { return a < b ? a : b; }

#define WORD(p, i) ((p)[i] | (p)[(i) + 1] << 8)
#define SET_WORD(p, i, v) ((p)[i] = (v), (p)[(i) + 1] = (v) >> 8)
/* A borrow or carry to an upper byte of the pointer or count takes a DEC or INC
 * in place of a taken branch. */
#define CARRY_CYCLES 4
#define COPY_OUT_CYCLES 58	/* per byte in write_samples */

/* How many iterations fit into left cycles with n carries at most? */
static u32 fitting(s32 left, u32 cost, u32 carries)
{
  left -= 1 + carries * CARRY_CYCLES;
  return left > 0 ? left / cost : 0;
}

static void charge(u32 cycles) { cd_cycles += cycles << (g_cpu.speed ? 0 : 2); }

#if PCE_CD_MEMORY == 2
/* LDA $1808 / STA $1A00 / some NOPs / DEY or DEX / BNE back: how games fill the Arcade
 * Card. The NOPs wait for the drive, which is not needed here, so charge less. */
#define TO_ARCADE_CYCLES 10
static int copy_to_arcade(u32 pc, s32 left)
{
  static const u8 load[] = {0xad, 0x08, 0x18, 0x8d};
  if (g_mprmap_val[0] != 0xff || !code_is(pc, load, sizeof(load)) || mem_r8(pc + 5) != 0x1a)
    return 0;
  u32 to = mem_r8(pc + 4), at = pc + 6;
  if (to & 0x8e)
    return 0;
  while (at < pc + 24 && mem_r8(at) == 0xea)
    ++at;
  u8 op = mem_r8(at), *count = op == 0x88 ? &g_cpu.y : op == 0xca ? &g_cpu.x : 0;
  if (!count || mem_r8(at + 1) != 0xd0 || ((at + 3 + (s8)mem_r8(at + 2)) & 0xffff) != pc)
    return 0;
  u32 n = least(least((*count - 1) & 0xff, length - pos - 1), fitting(left, TO_ARCADE_CYCLES, 0));
  arcade_put(to >> 4 & 3, source + pos, n);
  pos += n;
  *count -= n;
  charge(n * TO_ARCADE_CYCLES);
  return 1;
}
#endif

/* LDA $1808 of a read to memory at ($FA),Y or to VRAM. pc is that of the next
 * instruction, left the cycles to the next event. */
static void copy_data(u32 pc, s32 left)
{
  static const u8 to_ram[] = {
    0xad, 0x08, 0x18, 0x91, 0xfa, 0xa5, 0xf8, 0xd0, 0x02, 0xc6, 0xf9,
    0x3a, 0x85, 0xf8, 0x05, 0xf9, 0xf0, 0x0a, 0xc8, 0xd0, 0xeb, 0xe6,
    0xfb, 0xca, 0xd0, 0xe6, 0x80, 0xc4};
  static const u8 to_vram[] = {
    0xad, 0x08, 0x18, 0x8d, 0x02, 0x00, 0xea, 0xea, 0xea, 0xea, 0xea, 0xea,
    0xea, 0xea, 0xad, 0x08, 0x18, 0x8d, 0x03, 0x00, 0xa5, 0xf8, 0x38, 0xe9,
    0x02, 0x85, 0xf8, 0xa5, 0xf9, 0xe9, 0x00, 0x85, 0xf9, 0x05, 0xf8, 0xf0,
    0x08, 0x88, 0xd0, 0xd8};
  u8 *zp = g_mpr_write[1], *to;
  u32 y = g_cpu.y, n, i;
  if (NO_BULK || length - pos < 4 || zp != g_cpuram)
    return;
  if (!g_cpu.speed)
    left >>= 2;
  pc = (pc - 3) & 0xffff;
#if PCE_CD_MEMORY == 2
  if (copy_to_arcade(pc, left))
    return;
#endif
  const u8 *from = source + pos;
  u32 count = WORD(zp, 0xf8);
  n = (count - 1) & 0xffff;
  if (code_is(pc, to_ram, sizeof(to_ram))) {
    n = least(least(n, length - pos - 1), least(255 - y, fitting(left, 38, 1)));
    n = writable((WORD(zp, 0xfa) + y) & 0xffff, n, &to);
    if (!n)
      return;
    for (i = 0; i < n; ++i)
      to[i] = from[i];
    pos += n;
    g_cpu.y = y + n;
    SET_WORD(zp, 0xf8, count - n);
    charge(n * 38 + ((count & 0xff) < n ? CARRY_CYCLES : 0));
  } else if (g_mprmap_val[0] == 0xff && LOW8(LOW_VDC + 1) == 2 &&
             code_is(pc, to_vram, sizeof(to_vram))) {
    n = least(least(n, length - pos - 1) / 2,
              least((y - 1) & 0xff, fitting(left, 70, 0)));
    if (!n)
      return;
    u32 word = 0;
    for (i = 0; i < n; ++i) {
      word = from[0] | from[1] << 8;
      out16(0x404, word);
      from += 2;
    }
    /* The write address and the latch of the data port, see vdc.S */
    u16 *vdc = (u16 *)LOW_VDC;
    vdc[2] += vdc[1] * n;
    vdc[4] = word;
    pos += 2 * n;
    g_cpu.y = y - n;
    SET_WORD(zp, 0xf8, count - 2 * n);
    charge(n * 70);
  }
}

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
  u8 latch = read_latch;
  for (u32 i = 0; i < n; ++i) {
    to[i] = latch;
    latch = samples[read_addr++];
  }
  read_latch = latch;
  /* As the last of these reads leaves it */
  if (counting) {
    remaining -= n;
    sample_half(remaining + 1 < 32768);
  } else if (!ended)
    sample_half(remaining < 32768);
  return n;
}

/* LDA $180A in the subroutine that waits for ADPCM RAM and reads a byte. Two
 * loops of the System Card store it at ($FA). */
static void copy_samples(u32 pc, s32 left)
{
  static const u8 wait[] = {0xad, 0x0c, 0x18, 0x30, 0xfb, 0xad, 0x0a, 0x18, 0x60};
  static const u8 body[] = {
    0x92, 0xfa, 0xe6, 0xfa, 0xd0, 0x02, 0xe6, 0xfb, 0xa5, 0xf8, 0xd0, 0x02,
    0xc6, 0xf9, 0xc6, 0xf8, 0xa5, 0xf8, 0x05, 0xf9};
  static const u8 by_y[] = {0xf0, 0x0a, 0x88, 0xd0, 0xe4}, by_count[] = {0xd0, 0xe8};
  u8 *zp = g_mpr_write[1], *to;
  if (NO_BULK || zp != g_cpuram || port[12] & 8 || !writable(WORD(zp, 0xfa), 1, &to))
    return;
  pc = (pc - 8) & 0xffff;
  if (!code_is(pc, wait, sizeof(wait)))
    return;
  u32 s = g_cpu.s;
  u32 back = zp[0x100 | ((s + 1) & 0xff)] | zp[0x100 | ((s + 2) & 0xff)] << 8;
  if (!code_is(back + 1, body, sizeof(body)))
    return;
  if (!g_cpu.speed)
    left >>= 2;
  u32 count = WORD(zp, 0xf8), at = WORD(zp, 0xfa), n = (count - 1) & 0xffff, cost;
  int counts_y = 0;
  u32 tail = back + 1 + sizeof(body);
  if (mem_r8(back - 2) == 0x20 && mem_r8(back - 1) == (pc & 0xff) && mem_r8(back) == pc >> 8 &&
      code_is(tail, by_y, sizeof(by_y))) {
    counts_y = 1;
    cost = 73;
    n = least(n, (g_cpu.y - 1) & 0xff);
  } else if (mem_r8(back - 1) == 0x44 && ((back + 1 + (s8)mem_r8(back)) & 0xffff) == pc &&
             code_is(tail, by_count, sizeof(by_count))) {
    cost = 70;
    n = least(n, 255);
  } else
    return;
  n = writable(at, least(n, fitting(left, cost, 2)), &to);
  n = take_samples(to, n);
  if (!n)
    return;
  SET_WORD(zp, 0xf8, count - n);
  SET_WORD(zp, 0xfa, at + n);
  if (counts_y)
    g_cpu.y -= n;
  charge(n * cost + ((count & 0xff) < n ? CARRY_CYCLES : 0) +
         ((at & 0xff) + n > 0xff ? CARRY_CYCLES : 0));
}

/* STA $180A was done in the loop that copies from ($FA) to ADPCM RAM. Go on up
 * to the same place in a later iteration. A is not needed any more there. */
static void write_samples(u32 pc, s32 left)
{
  static const u8 loop[] = {
    0xb2, 0xfa, 0x8d, 0x0a, 0x18, 0x93, 0x04, 0x0c, 0x18, 0xd0, 0xfa, 0xe6,
    0xfa, 0xd0, 0x02, 0xe6, 0xfb, 0xa5, 0xf8, 0xd0, 0x02, 0xc6, 0xf9, 0xc6,
    0xf8, 0xa5, 0xf8, 0x05, 0xf9, 0xd0, 0xe1};
  u8 *zp = g_mpr_write[1];
  if (NO_BULK || zp != g_cpuram || !code_is((pc - 5) & 0xffff, loop, sizeof(loop)))
    return;
  if (!g_cpu.speed)
    left >>= 2;
  u32 count = WORD(zp, 0xf8), at = WORD(zp, 0xfa);
  const u8 *from = g_mprmap[at >> 13];
  u32 n = least((count - 1) & 0xffff, fitting(left, COPY_OUT_CYCLES, 32));
  n = least(n, 0x1fff - (at & 0x1fff));
  if (!n || !from || (from == g_cpuram && (at & 0x1fff) < 0x200))
    return;
  from += (at & 0x1fff) + 1;
  for (u32 i = 0; i < n; ++i)
    samples[write_addr++] = from[i];
  count_writes(n);
  SET_WORD(zp, 0xf8, count - n);
  SET_WORD(zp, 0xfa, at + n);
  charge(n * COPY_OUT_CYCLES +
         (((at + n) >> 8) - (at >> 8) + (count >> 8) - ((count - n) >> 8)) * CARRY_CYCLES);
}

/* Y and S of the guest are in g_cpu, and Y is taken back from there. */
u8 ext1_io_r(u16 adr, u32 pc, s32 left)
{
  if (!g_cd_mode)
    return 0xff;
#if PCE_CD_MEMORY == 2
  if ((adr & 0x300) == 0x200)
    return arcade_r(adr & 0xff);
#endif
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
    copy_data(pc, left);
    value = source[pos];
    advance();
    return value;
  case 10:
    copy_samples(pc, left);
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

void ext1_io_w(u16 adr, u8 dat, u32 pc, s32 left)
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
    samples[write_addr++] = dat;
    count_writes(1);
    write_samples(pc, left);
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

#if BIOS_HLE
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
  if (phase == DATA) {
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
  for (u32 i = 0; i < n; ++i)
    samples[write_addr++] = from[i];
  count_writes(n);
}
#endif
