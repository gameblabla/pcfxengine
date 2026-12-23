#include "top.h"
#include <eris/cd.h>
#include <eris/scsi.h>
#include <eris/low/soundbox.h>

/* The guest owns ACK. Keep REQ low while ACK is asserted, even if
 * the next byte is already available in the PC-FX read buffer. */
enum { FREE = 0, COMMAND = 0x90, DATA = 0x88, STATUS = 0x98, MESSAGE = 0xb8 };
enum { DONE = 0x20, READY = 0x40 };
static u8 port[16], cmd[12], phase, result, sense, used;
static u32 lba, sectors, pos, length;
static u8 data[16384] __attribute__((aligned(4)));
static u8 audio_irq;
static u32 fade_ticks;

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
  phase = DATA;
  port[3] |= READY;
  update_irq();
}

static void read_chunk(void)
{
  u32 n = sectors > 8 ? 8 : sectors;
  if (!eris_cd_read_dma(lba, data, n * 2048, 0x8000, 8192)) {
    finish(3);
    return;
  }
  lba += n;
  sectors -= n;
  reply(n * 2048);
}

/* PC-FX NEC commands share the PCE address formats. Consume the full
 * physical reply, including the padding absent from PCE TOC replies. */
static int drive(u8 *cdb, int size, int count)
{
  eris_cd_bus_settle();
  eris_scsi_command(cdb, size);
  int got = 0;
  for (int tries = 0; tries < 200000; ++tries) {
    scsi_phase p = eris_scsi_get_phase();
    if (p == SCSI_PHASE_DATA_IN && got < count)
      got += eris_scsi_data_in(data + got, count - got);
    if (p == SCSI_PHASE_STATUS)
      return eris_scsi_status() == 0 && got == count;
    if (p == SCSI_PHASE_BUS_FREE)
      break;
  }
  eris_cd_bus_settle();
  return 0;
}

static void execute(void)
{
  int n = 0;
  sectors = 0;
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
}

/* The PCE ADPCM RAM has independent, wrapping read and write cursors.
 * KING plays low nibble first and requires a 256-word aligned start.
 * Stage a snapshot above the SCSI scratch window when playback starts. */
static u8 samples[65536], read_latch;
static u16 read_addr, write_addr, remaining;

static void king_write(u16 reg, u32 value)
{
  out16(0x600, reg);
  out32(0x604, value);
}

static u16 sample_address(void) { return port[8] | (port[9] << 8); }

static void write_sample(u8 v)
{
  samples[write_addr++] = v;
  if (!(port[13] & 16) && remaining != 65535)
    ++remaining;
}

static void sample_dma(void)
{
  while (phase == DATA && (port[11] & 3)) {
    while (pos < length)
      write_sample(data[pos++]);
    if (sectors)
      read_chunk();
    else
      finish(0);
  }
}

static void play_samples(void)
{
  u32 words = (remaining + 2) / 2;
  int divisor = 16 - (port[14] & 15);
  int rate = divisor < 2 ? 0 : divisor < 3 ? 1 : divisor < 6 ? 2 : 3;
  king_write(0x50, 0);
  eris_low_adpcm_set_control(rate, 1, 0, 1, 1);
  eris_king_set_kram_write(0x10000, 1);
  for (u32 i = 0; i < words; ++i) {
    u16 a = read_addr + 2 * i;
    u16 word = samples[a] | (samples[(u16)(a + 1)] << 8);
    eris_king_kram_write(((word & 0x0f0f) << 4) | ((word & 0xf0f0) >> 4));
  }
  king_write(0x51, 0);
  king_write(0x58, 0x100);
  king_write(0x59, 0x10000 + words - 1);
  king_write(0x5a, 0x400 + (words > 16384 ? (words - 16384) / 64 : 0));
  out16(0x600, 0x53);
  in16(0x604);
  set_volume();
  eris_low_adpcm_set_control(rate, 1, 0, 0, 1);
  king_write(0x50, 1 | (rate << 2));
  port[12] = 8;
  port[3] &= ~12;
  if (remaining < 32768)
    port[3] |= 4;
}

static void sample_poll(void)
{
  if (!(port[12] & 8))
    return;
  out16(0x600, 0x53);
  u16 status = in16(0x604);
  if (status & 2)
    port[3] |= 4;
  if (status & 1) {
    port[12] = 1;
    port[3] |= 8;
    read_addr += remaining + 1;
    remaining = 0;
  }
  update_irq();
}

void cd_poll(void)
{
  if ((port[15] & 8) && fade_ticks < 859) {
    ++fade_ticks;
    set_volume();
  }
  /* Only poll at bus idle. Sub-Q shares the sector response buffer. */
  if (audio_irq && phase == FREE) {
    static u8 q[10] = {0xdd, 10, 0, 0, 0, 0, 0, 0, 0, 0};
    if (drive(q, 10, 10) && data[0] == 3) {
      audio_irq = 0;
      port[3] |= DONE;
      update_irq();
    }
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

u8 ext1_io_r(u16 adr)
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
    return phase == DATA      ? data[pos]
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
    value = data[pos];
    advance();
    return value;
  case 10:
    value = read_latch;
    read_latch = samples[read_addr++];
    if (!(port[13] & 16) && remaining)
      --remaining;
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
    write_sample(dat);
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
