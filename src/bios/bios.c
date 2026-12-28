/* The CD BIOS of the System Card in native code.
 *
 * Bank 0 has the usual entry points at $E000, leading to traps: an unused
 * opcode, the number of the call and an RTS. The interpreter passes it to bios_trap
 * with the guest registers in g_cpu. Variables of the BIOS are where the card keeps
 * them, since games read and write them: $20E6-$20FF and $2200-$22FF. Bank 1 has only
 * the one routine that a game is known to use.
 *
 * Calls that take long do as much as fits before the next event and leave the PC
 * at a trap that goes on, so games get their interrupts meanwhile.
 *
 * The graphics calls (grp_bios) do nothing, see bios_missing.
 */
#include "top.h"
#include "low.h"
#include "cdmem.h"

#if CD_GAMES

/* Fast clocks per byte. The loops of the card take 38 and 70. The disc or a second
 * of standing still is what players wait for, so this is close to the time that the
 * V810 needs. But it must not be zero: games run scripts in the VBlank. */
#ifndef CD_BYTE_CYCLES
#define CD_BYTE_CYCLES 8
#endif
#ifndef ADPCM_BYTE_CYCLES
#define ADPCM_BYTE_CYCLES 12
#endif

#define LEFT (*(volatile s32*)LOW_BIOS_LEFT)
#define Z(a) g_cpuram[a]		/* zero page */
#define R(a) g_cpuram[(a) & 0x1FFF]	/* $2000-$3FFF */
typedef u16 __attribute__((may_alias)) Half;
/* One load if the address is known to be even */
#define W(a) (__builtin_constant_p(a) && !((a) & 1) ? *(Half*)&R(a) : R(a) | R((a) + 1) << 8)
#define A g_cpu.a
#define X g_cpu.x
#define Y g_cpu.y

/* Zero page */
enum {
  PSG_BUSY = 0xE6, PSG_MODE, IRQ2_FLAGS = 0xF2, CR_LOW, CR_HIGH, IRQ_HOOKS, VDC_STATUS, VDC_SELECT,
  AL = 0xF8, AH, BL, BH, CL, CH, DL, DH
};
/* $2200 on */
enum {
  V_IRQ2 = 0x2200, V_IRQ1 = 0x2202, V_TIMER = 0x2204, V_NMI = 0x2206, V_VSYNC = 0x2208, V_RCR = 0x220A,
  BXR = 0x220C, BXR_RCR = 0x220E, BYR = 0x2210, BYR_RCR = 0x2212, SATB = 0x2214, SPRITES = 0x2216,
  SPRITE_DATA = 0x2217, COLOR_CMD = 0x221F, BG_COLORS = 0x2220, BG_COUNT = 0x2222, SPR_COLORS = 0x2223,
  SPR_COUNT = 0x2225, RESET_PADS = 0x2227, PAD = 0x2228, PAD_TRIG = 0x222D, PAD_OLD = 0x2232,
  FRAMES = 0x2241, MWR = 0x2242, DCR = 0x2243, SCREEN = 0x2244, RANDOM = 0x2249, CDB = 0x224C, REPLY = 0x2256,
  SAVED = 0x2260, TRACK = 0x2269, FIRST_TRACK = 0x226A, LAST_TRACK = 0x226B, DISC_END = 0x226C,
  SECOND_BASE = 0x2273, BASE = 0x2274, SENSE = 0x227C, EXEC = 0x2282, V_RESET = 0x2284, END_MODE = 0x229C,
  STREAM_LEFT = 0x229E, STREAM_AT = 0x22A1, STREAM = 0x22A4, REPEAT = 0x22A5, PLAY_LEN = 0x22A6,
  PLAY_AT = 0x22A8, PLAY_RATE = 0x22AA
};

/* Numbers of the calls: the address less $E000, divided by 3 */
enum {
  CD_BOOT, CD_RESET, CD_BASE, CD_READ, CD_SEEK, CD_EXEC, CD_PLAY, CD_SEARCH, CD_PAUSE, CD_STAT, CD_SUBQ,
  CD_DINFO, CD_CONTNTS, CD_SUBRQ, CD_PCMRD, CD_FADE, AD_RESET, AD_TRANS, AD_READ, AD_WRITE, AD_PLAY, AD_CPLAY,
  AD_STOP, AD_STAT, BM_FORMAT, BM_FREE, BM_READ, BM_WRITE, BM_DELETE, BM_FILES, EX_GETVER, EX_SETVEC, EX_GETFNT,
  EX_JOYSNS, EX_JOYREP, EX_SCRSIZ, EX_DOTMOD, EX_SCRMOD, EX_IMODE, EX_VMODE, EX_HMODE, EX_VSYNC, EX_RCRON,
  EX_RCROFF, EX_IRQON, EX_IRQOFF, EX_BGON, EX_BGOFF, EX_SPRON, EX_SPROFF, EX_DSPON, EX_DSPOFF, EX_DMAMOD,
  EX_SPRDMA, EX_SATCLR, EX_SPRPUT, EX_SETRCR, EX_SETRED, EX_SETWRT, EX_SETDMA, EX_BINBCD, EX_BCDBIN, EX_RND,
  MA_MUL8U, MA_MUL8S, MA_MUL16U, MA_DIV16S, MA_DIV16U, MA_SQRT, MA_SIN, MA_COS, MA_ATNI, PSG_BIOS, GRP_BIOS,
  EX_MEMOPEN, PSG_DRIVER, EX_COLORCMD, MA_MUL16S = 79, MA_DIV8U, RESET, CALLS,
  /* Not for games */
  IRQ1 = CALLS, IRQ1_VSYNC, IRQ1_RCR, IRQ2, TIMER, CD_MORE, AD_MORE, AD_WAIT, AUDIO_WAIT, BOOT_DISC, BOOT_LOADED,
  BOOT_COLORS, BOOT_MAP, BOOT_PICTURE, BOOT_GO, TRAPS,
  PRINT = TRAPS	/* in bank 1 */
};
#define ENTRY(n) (0xE000 + (n) * 3)
#define STUBS 0xFEC8	/* free on the card */
#define TRAP(n) (STUBS + ((n) - CALLS) * 3)
#define VSYNC_LOOP (STUBS + 0x60)
#define VECTORS (STUBS + 0x70)
#define RTI_AT 0xE8E2	/* unused hooks point here */
#define PRINT_AT 0xC950	/* a routine of the card's own title in bank 1, which Valis calls */

/* Counts the calls that a game made and that are not here. */
u8 bios_missing[CALLS];

/* RTS, in case of a call to anywhere else. Bank 1 is the same memory, since the few places
 * that are used in either do not overlap. */
u8 bios_bank[0x2000] __attribute__((aligned(4)));

/* Yuna copies the JMP operands of these entries into JSRs in its VBlank
 * handler. Move the traps one page past the entry table. */
static void install_jump(int n)
{
  u8 *p = bios_bank + n * 3;
  u16 to = ENTRY(n) + 0x100;
  p[0x100] = BIOS_OPCODE;
  p[0x101] = n;
  p[0] = 0x4C;
  p[1] = to;
  p[2] = to >> 8;
}

/* Keep this one-time code away from the interrupt handlers in the
 * V810 instruction cache layout. */
static void __attribute__((noinline, section(".text.bios"))) install_jumps(void)
{
  install_jump(EX_JOYSNS);
  install_jump(PSG_DRIVER);
}

void bios_install(void)
{
  u8 *const bank = bios_bank;
  fill32(bank, 0x60606060, sizeof(bios_bank));  /* includes the RTS after each trap */
  for (int n = 0; n < CALLS; ++n) {
    u8 *p = bank + n * 3;
    p[0] = BIOS_OPCODE;
    p[1] = n;
  }
  /* The end of the table is also where a reset starts, in fast mode. */
  u8 *p = bank + (ENTRY(RESET) & 0x1FFF);
  p[0] = 0xD4;
  p[1] = BIOS_OPCODE;
  p[2] = RESET;
  bank[0] = 0x4C;	/* JMP */
  bank[1] = ENTRY(RESET) & 0xFF;
  bank[2] = ENTRY(RESET) >> 8;
  for (int n = CALLS; n < TRAPS; ++n) {
    p = bank + (TRAP(n) & 0x1FFF);
    p[0] = BIOS_OPCODE;
    p[1] = n;
  }
  bank[RTI_AT & 0x1FFF] = 0x40;
  p = bank + (PRINT_AT & 0x1FFF);
  p[0] = BIOS_OPCODE;
  p[1] = PRINT;
  p[2] = 0x60;
  static const u8 loop[] = {0xAD, 0x41, 0x22, 0xCD, 0x41, 0x22, 0xF0, 0xFB, 0x60};
  for (u32 i = 0; i < sizeof(loop); ++i)
    bank[(VSYNC_LOOP & 0x1FFF) + i] = loop[i];
  /* IRQ2, IRQ1, timer and NMI: BBSn $F5, +3 / the trap, or RTI / JMP (vector). A game
   * with a handler of its own gets there without a trap. */
  static const u8 trap[4] = {IRQ2, IRQ1, TIMER, 0};
  for (int i = 0; i < 4; ++i) {
    p = bank + (VECTORS & 0x1FFF) + i * 9;
    p[0] = 0x8F | i << 4;
    p[1] = IRQ_HOOKS;
    p[2] = 3;
    p[3] = trap[i] ? BIOS_OPCODE : 0x40;
    p[4] = trap[i];
    p[5] = 0x40;
    p[6] = 0x6C;
    p[7] = V_IRQ2 + i * 2;
    p[8] = V_IRQ2 >> 8;
    bank[0x1FF6 + i * 2] = VECTORS + i * 9;
    bank[0x1FF7 + i * 2] = (VECTORS + i * 9) >> 8;
  }
  bank[0x1FFE] = ENTRY(RESET) & 0xFF;
  bank[0x1FFF] = ENTRY(RESET) >> 8;
  /* What games look up themselves: the version, and the first banks of RAM */
  bank[0x1EC2] = 3;
  bank[0x1EC3] = 0;
  bank[0x1FF4] = 0x68;
  bank[0x1FF5] = 0x80;
  install_jumps();
}

/* ---- the guest ---- */

static void charge(s32 cycles) { LEFT -= cycles << (g_cpu.speed ? 0 : 2); }

static void drive_time(void)
{
  LEFT -= cd_cycles;
  cd_cycles = 0;
}

static void set_nz(u8 v)
{
  g_cpu.p = (g_cpu.p & ~(PFLG_N | PFLG_Z)) | (v & PFLG_N) | (v ? 0 : PFLG_Z);
}

static void set_c(int c) { g_cpu.p = (g_cpu.p & ~PFLG_C) | !!c; }

static void result(u8 v)
{
  A = v;
  set_nz(v);
}

static u8 pull(void) { return g_cpuram[0x100 | ++g_cpu.s]; }
static void push(u8 v) { g_cpuram[0x100 | g_cpu.s--] = v; }

static void push_return(u16 to)
{
  --to;
  push(to >> 8);
  push(to);
}

static void rts(void)
{
  u8 low = pull();
  g_cpu.pc = (low | pull() << 8) + 1;
}

static void rti(void)
{
  g_cpu.p = pull();
  u8 low = pull();
  g_cpu.pc = low | pull() << 8;
}

static void pull_registers(void)
{
  Y = pull();
  X = pull();
  A = pull();
}

static u32 least(u32 a, u32 b) { return a < b ? a : b; }

static inline __attribute__((always_inline)) void set_word(u16 at, u32 v)
{
  if (__builtin_constant_p(at) && !(at & 1)) {
    *(Half*)&R(at) = v;
    return;
  }
  R(at) = v;
  R(at + 1) = v >> 8;
}

/* Copy n bytes to the guest */
static void store(u16 to, const u8 *from, u32 n)
{
  while (n) {
    u8 *host;
    u32 k = cd_writable(to, from, n, &host);
    if (k)
      copy_up(host, from, k);
    else {	/* over code that was translated, or into the zero page or stack */
      bios_store(to, *from);
      k = 1;
    }
    to += k;
    from += k;
    n -= k;
  }
}

static u8 fetch(u16 at)
{
  const u8 *p = g_mprmap[at >> 13];
  return p ? p[at & 0x1FFF] : bios_r8(0x1FE000 | (at & 0x1FFF));
}

/* ---- video ---- */

static void io_w(u32 reg, u8 v) { bios_io_w(reg, v); }
static u8 io_r(u32 reg) { return bios_io_r(reg); }

static void vdc_word(u32 v)
{
  io_w(2, v);
  io_w(3, v >> 8);
}

/* What the rest of the program sees selected as well */
static void vdc_select(u8 reg)
{
  Z(VDC_SELECT) = reg;
  io_w(0, reg);
}

static void vdc_reg(u8 reg, u32 v)
{
  Z(VDC_SELECT) = reg;
  bios_vdc_w(reg, v);
}

/* n words to VRAM, the step being that of the guest */
static void vram_words(const u8 *from, u32 n)
{
  u16 *vdc = (u16*)LOW_VDC, word = 0;
  if (!n)
    return;
  if (!((u32)from & 1)) {
    to_vram(from, n * 2);
    return;
  }
  vdc[2] += vdc[1] * n;
  for (; n; --n, from += 2)
    out16(0x404, word = from[0] | from[1] << 8);
  vdc[4] = word;
}

static void vram_fill(u32 at, u16 word, u32 n)
{
  vdc_reg(0, at);
  vdc_select(2);
  u8 b[2] = {word, word >> 8};
  while (n--)
    vram_words(b, 1);
}

static void write_mwr(void)
{
  vdc_select(9);
  io_w(2, R(MWR));
  A = R(MWR);	/* The card leaves such values in the registers, so they are the same here. */
}

static void write_cr_low(void)
{
  vdc_select(5);
  io_w(2, Z(CR_LOW));
  A = Z(CR_LOW);
}

static void write_cr_high(void)
{
  vdc_select(5);
  io_w(3, Z(CR_HIGH));
  A = Z(CR_HIGH);
}

static void dot_mode(u8 mode)
{
  Y = mode & 0x8F;
  R(MWR) = (R(MWR) & 0x70) | Y;
  write_mwr();
}

static void screen_size(u8 size)
{
  Y = (size & 7) << 4;
  R(MWR) = (R(MWR) & 0x8F) | Y;
  write_mwr();
}

/* Resolution: 256 or 336 dots per line, columns and rows of 8. Returns 1 for the default
 * after values out of range. */
static int screen_mode(u8 mode, u8 columns, u8 rows)
{
  int bad = 0;
  for (;;) {
    mode &= 5;
    int wide = mode & 1;
    if (rows >= 10 && rows < 31 && columns >= (wide ? 16 : 10) && columns < (wide ? 45 : 35))
      break;
    bad = 1;
    mode = 0;
    columns = 32;
    rows = 30;
  }
  R(SCREEN) = mode;
  R(SCREEN + 1) = columns;
  R(SCREEN + 2) = rows;
  int wide = mode & 1, lines = rows * 8;
  int top = 0x87 - (lines >> 1);
  vdc_reg(12, top << 8 | 2);
  vdc_reg(13, lines - 1);
  vdc_select(14);
  io_w(2, (lines >> 1) + 0x7E);
  io_w(3, 0);
  io_w(0x400, mode ^ 4);
  int left = (wide ? 0x18 : 0x12) - (columns >> 1);
  vdc_reg(10, left << 8 | (wide ? 3 : 2));
  vdc_reg(11, ((wide ? 0x34 : 0x26) - left - columns) << 8 | (columns - 1));
  dot_mode(wide ? 10 : 0);
  X = columns - 1;
  return bad;
}

/* Only an explicit EX_COLORCMD returns a result in A. During VBlank the
 * interrupted registers are still live until irq1 calls a game hook. */
static int color_command(void)
{
  if (!R(COLOR_CMD))
    return 0;
  int read = R(COLOR_CMD) & 1;
  for (int sprites = 0; sprites < 2; ++sprites) {
    u16 at = W(sprites ? SPR_COLORS : BG_COLORS);
    u32 n = R(sprites ? SPR_COUNT : BG_COUNT) * 32;
    if (!n)
      continue;
    io_w(0x402, 0);
    io_w(0x403, sprites);
    for (u32 i = 0; i < n;) {
      u16 from = at + i;
      const u8 *page = g_mprmap[from >> 13];
      u32 k = least(n - i, 0x2000 - (from & 0x1FFF)) & ~1;
      if (!read && page && !(i & 1) && k) {
        /* Fray sends all 512 colors in every frame of a scene, and few of them change. */
        vce_tia(page + (from & 0x1FFF), 0, k);
        i += k;
        continue;
      }
      if (read) {
        u8 v = io_r(0x404 | (i & 1));
        store(from, &v, 1);
      } else
        io_w(0x404 | (i & 1), fetch(from));
      ++i;
    }
    charge(n * 6);
  }
  R(COLOR_CMD) = 0;
  return 1;
}

static void sprite_put(void)
{
  if (R(SPRITES) >= 64)
    return;
  vdc_reg(0, W(SATB) + R(SPRITES) * 4);
  vdc_select(2);
  for (int i = 0; i < 8; i += 2)
    vdc_word(W(SPRITE_DATA + i));
  A = R(SPRITE_DATA + 7);
  ++R(SPRITES);
}

/* ---- pads ---- */

/* Returns 1 if RUN and SELECT ask for a reset. There is no multitap, so all pads
 * read as the first. */
static int read_pads(void)
{
  u8 pad = ~bios_pads();
  for (int i = 0; i < 5; ++i) {
    u8 old = R(PAD + i);
    R(PAD_OLD + i) = old;
    R(PAD + i) = pad;
    R(PAD_TRIG + i) = (pad ^ old) & pad;
  }
  for (int i = 0; i < 5; ++i)
    if (R(RESET_PADS) >> i & 1 && R(PAD_TRIG + i) == 4 && R(PAD + i) == 12) {
      Z(PSG_MODE) = 0x80;
      return 1;
    }
  return 0;
}

/* ---- fonts ---- */

/* The number of a character in the card's font, or -1. It is left at AL, and the JIS
 * code if there is no such character. */
static int font_index(u32 sjis)
{
  static const u16 first[] = {0, 94, 108, 170, 253, 339, 387};	/* of JIS rows $21-$27 */
  u32 row = (sjis >> 8) - 0x81, column = (sjis & 0xFF) - 0x40;
  if (row >= 0x6F || (row >= 0x1F && row < 0x3F))
    return -1;
  if (row >= 0x3F)
    row -= 0x40;
  row = row * 2 + 0x21;
  if (column == 0x3F || column >= 0xBD) {
    Z(AH) = row;
    return -1;
  }
  if (column < 0x3F)
    ++column;
  if (column >= 0x5F) {
    ++row;
    column -= 0x3E;
  } else
    column += 0x20;
  Z(AL) = column;
  Z(AH) = row;
  if (row == 0x23)
    column -= column >= 0x61 ? 28 : column >= 0x41 ? 22 : 15;
  else if (row == 0x26 && column >= 0x41)
    column -= 8;
  else if (row == 0x27 && column >= 0x51)
    column -= 15;
  else if (row >= 0x28 && (row < 0x30 || row >= 0x50))
    return -1;
  column -= 0x21;
  return row < 0x28 ? first[row - 0x21] + column : 453 + (row - 0x30) * 94 + column;
}

/* A character as 16 rows of 2 bytes. The font in the ROM of the PC-FX has the same
 * shapes as that of the card, but for some redrawn ones. */
static void get_font(void)
{
  u32 sjis = W(0x20F8);
  int n = font_index(sjis), small = Z(DH) & 1;
  if (n < 0) {
    result(1);
    return;
  }
  u8 out[32];
  const u8 *g = romfont_get(sjis, small ? ROMFONT_KANJI_12x12 : ROMFONT_KANJI_16x16);
  for (int i = 0; i < 32; ++i)
    out[i] = 0;
  if (g && !small)
    for (int i = 0; i < 32; ++i)
      out[i] = g[i];
  else if (g)	/* two rows are three bytes */
    for (int i = 0; i < 24; i += 4, g += 3) {
      out[i] = g[0];
      out[i + 1] = g[1] & 0xF0;
      out[i + 2] = g[1] << 4 | g[2] >> 4;
      out[i + 3] = g[2] << 4;
    }
  u16 at = W(0x20FA);
  store(at, out, 32);
  set_word(0x20F8, n);
  if (small)
    set_word(0x20FA, at + 24);
  charge(400);
  A = 0;
  g_cpu.p = (g_cpu.p & ~(PFLG_N | PFLG_Z)) | PFLG_C;	/* not Z */
  Y = small ? 0xFF : 32;
}

/* ---- numbers ---- */

static u8 from_bcd(u8 v) { return (v >> 4) * 10 + (v & 15); }
static u8 to_bcd(u8 v) { return v / 10 << 4 | v % 10; }

static u8 random_byte(void)
{
  u8 a = R(RANDOM), b = R(RANDOM + 1), c = g_cpu.p & PFLG_C, v = b;
  for (int i = 0; i < 3; ++i) {
    u8 out = v >> 7;
    v = v << 1 | c;
    c = out;
  }
  c = (v ^ a) & 1;
  b ^= a;
  a ^= R(RANDOM + 2);
  u8 carry = a >> 7;
  a = a << 1 | c;
  set_c(b >> 7);
  b = b << 1 | carry;
  R(RANDOM) = a;
  R(RANDOM + 1) = b;
  return a ^ b;
}

/* ---- the CD ---- */

/* The drive may fail for a moment, as after a change of the disc. The card would try
 * again for good. */
#define TRIES 8

static struct {
  u8 tries, exec, vram;
  u8 page, bank, old_bank, banks, rest;	/* for reads to a list of banks */
  u16 column;				/* of the pointer at BL: the card has it in Y */
  u16 then;				/* the trap that follows, 0 = RTS */
} rd;

static void save_args(void)
{
  for (int i = 0; i < 8; ++i)
    R(SAVED + i) = Z(AL + i);
}

static void restore_args(void)
{
  for (int i = 0; i < 8; ++i)
    Z(AL + i) = R(SAVED + i);
}

static void clear_cdb(u8 op)
{
  R(CDB) = op;
  for (int i = 1; i < 10; ++i)
    R(CDB + i) = 0;
}

static void cdb_args(int reg, int at)
{
  for (int i = 0; i < 3; ++i)
    R(CDB + at + i) = Z(AL + reg + i);
}

/* Make the sector at CL relative to the data track */
static void add_base(void)
{
  int at = BASE + (R(SECOND_BASE) ? 3 : 0);
  u32 lba = Z(CL) << 16 | Z(CH) << 8 | Z(DL);
  lba += R(at) << 16 | R(at + 1) << 8 | R(at + 2);
  Z(CL) = lba >> 16;
  Z(CH) = lba >> 8;
  Z(DL) = lba;
}

static u8 streaming;	/* sectors of the read for ad_cplay that is under way, see stream_more */
static void stream_cancel(void);

static void send(int size)
{
  if (streaming)
    stream_cancel();
  cd_command(&R(CDB), size);
  drive_time();
}

static int status(void)
{
  int error = cd_end();
  if (error)
    R(SENSE) = error;
  return error;
}

/* A command with n bytes of reply for the guest at to. Returns 0 or the error. */
static int transact(int size, u16 to, int n)
{
  int error;
  for (int i = 0; i < TRIES; ++i) {
    send(size);
    cd_finish_command();
    const u8 *from;
    u32 k = least(cd_data(&from), n);
    if (k)
      store(to, from, k);
    error = status();
    if (!error)
      break;
  }
  return error;
}

static void finished(u8 value)
{
  result(value);
  set_c(1);
  rts();
}

static int disc_info(u8 what, u8 track, u16 to)
{
  clear_cdb(0xDE);
  R(CDB + 1) = what;
  R(CDB + 2) = track;
  return transact(10, to, 4);
}

/* First and last track and the end of the disc */
static int contents(void)
{
  Z(AL) = 0;
  set_word(0x20FA, REPLY);
  save_args();
  int error = disc_info(0, Z(AH), REPLY);
  if (error)
    return error;
  R(FIRST_TRACK) = R(REPLY);
  R(LAST_TRACK) = R(REPLY + 1);
  Z(AL) = 1;
  set_word(0x20FA, REPLY);
  save_args();
  error = disc_info(1, Z(AH), REPLY);
  if (error)
    return error;
  for (int i = 0; i < 3; ++i)
    R(DISC_END + i) = R(REPLY + i);
  return 0;
}

/* The time at REPLY as a sector number in AL, AH, BL */
static void reply_to_sector(void)
{
  for (int i = 0; i < 3; ++i)
    R(REPLY + i) = from_bcd(R(REPLY + i));
  u32 lba = (R(REPLY) * 60 + R(REPLY + 1)) * 75 + R(REPLY + 2) - 150;
  Z(AL) = lba >> 16;
  Z(AH) = lba >> 8;
  Z(BL) = lba;
}

static int set_base(void)
{
  int error = 0;
  if (Z(BH)) {
    if (Z(BH) & 0x40) {
      for (int i = 0; i < 3; ++i)
        R(REPLY + i) = Z(AL + i);
    } else {
      Z(AH) = Z(AL);
      Z(AL) = 2;
      set_word(0x20FA, REPLY);
      save_args();
      error = disc_info(2, Z(AH), REPLY);
      if (error)
        return error;
    }
    reply_to_sector();
  }
  for (int i = 0; i < 3; ++i) {
    if (!(Z(CL) & 2))
      R(BASE + i) = Z(AL + i);
    if (!(Z(CL) & 1))
      R(BASE + 3 + i) = Z(AL + i);
  }
  return error;
}

/* To the trap that goes on with it, or back with an error */
static void read_command(void)
{
  u8 kind = Z(DH);
  int count, banks = kind >= 2 && kind < 0xFE;
  clear_cdb(8);
  add_base();
  cdb_args(CL - AL, 1);
  if (kind == 0 || kind == 0xFE)
    count = (W(0x20F8) + 2047) >> 11;
  else
    count = Z(AL);
  if (!count || (banks && kind >= 7)) {
    rd.exec = 0;
    finished(0x22);
    set_c(count);
    return;
  }
  R(CDB + 4) = count;
  rd.vram = 0;
  rd.banks = rd.rest = 0;
  rd.column = 0;
  if (banks) {
    rd.page = kind;
    rd.old_bank = g_mprmap_val[kind];
    rd.bank = Z(BL);
    rd.banks = count >> 2;
    rd.rest = count & 3;
    Z(DL) = rd.bank;
    set_word(0x20FA, kind << 13);
    set_word(0x20F8, count >= 4 ? 0x2000 : count << 11);
    bios_setmpr(kind, rd.bank);
  } else if (kind == 1 || kind == 0xFF)
    set_word(0x20F8, (count << 11) & 0xFFFF);
  send(6);
  if (kind >= 0xFE) {
    vdc_reg(0, W(0x20FA));
    vdc_select(2);
    rd.vram = kind;
    if (kind == 0xFE)
      set_word(0x20FA, 2);
  }
  g_cpu.pc = TRAP(CD_MORE);
}

static void read_start(u16 then)
{
  rd.tries = 0;
  rd.then = then;
  R(SECOND_BASE) = 0;
  save_args();
  read_command();
}

/* A read is over */
static void read_done(u8 value)
{
  int exec = rd.exec;
  rd.exec = 0;
  result(value);
  set_c(1);
  if (exec) {
    if (value)
      g_cpu.pc = ENTRY(RESET);
    else {
      g_cpu.s = 0xFF;
      g_cpu.pc = W(EXEC);
    }
  } else if (rd.then)
    g_cpu.pc = rd.then;
  else
    rts();
}

/* One piece. Returns 0 if there is no more to do. */
static int read_piece(void)
{
  const u8 *from;
  u32 need = W(0x20F8), n = cd_data(&from);
  if (!need && rd.banks) {
    if (!--rd.banks && !rd.rest)
      return 0;
    ++rd.bank;
    Z(DL) = rd.bank;
    bios_setmpr(rd.page, rd.bank);
    set_word(0x20FA, rd.page << 13);
    rd.column = 0;
    need = rd.banks ? 0x2000 : rd.rest << 11;
    set_word(0x20F8, need);
  }
  /* In sector mode the drive gives exactly the data for VRAM. A full
   * 32-sector load starts with zero in the 16-bit byte counter. */
  if (rd.vram != 0xFF)
    n = least(need, n);
  n = least(n, (LEFT / CD_BYTE_CYCLES + 2) & ~1);
  if (!n)
    return 0;
  if (rd.vram) {
    /* Only the last byte can be odd, as sectors and pieces are even. */
    vram_words(from, n >> 1);
    if (n & 1)
      io_w(2, from[n - 1]);
    if (rd.vram == 0xFE)
      Z(BL) = 2 | (n & 1);
  } else {
    u32 at = rd.column;
    if (at == 256) {
      at = 0;
      ++Z(BH);
    }
    store(W(0x20FA) + at, from, n);
    at += n - 1;
    Z(BH) += at >> 8;
    rd.column = (at & 0xFF) + 1;
  }
  cd_take(n);
  set_word(0x20F8, need - n);
  charge(n * CD_BYTE_CYCLES);
  drive_time();
  return 1;
}

static void read_more(void)
{
  while (LEFT > 0)
    if (cd_waiting())
      LEFT = -1;	/* on to the next event */
    else if (!read_piece()) {
      int banks = rd.page && Z(DH) >= 2 && Z(DH) < 0xFE, complete = !W(0x20F8);
      int error = status();
      if (banks) {
        bios_setmpr(rd.page, rd.old_bank);
        rd.page = 0;
      }
      if (!error && complete)
        read_done(0);
      else if (++rd.tries < TRIES) {
        restore_args();
        if (error >= 0x10)
          R(SECOND_BASE) = 1;	/* some discs have their data twice */
        read_command();
      } else
        read_done(error ? error : 0x20);
      return;
    }
  g_cpu.pc = TRAP(CD_MORE);
}

static int seek(void)
{
  int error;
  R(SECOND_BASE) = 0;
  save_args();
  clear_cdb(8);
  add_base();
  cdb_args(CL - AL, 1);
  R(CDB + 4) = 1;
  error = transact(6, 0, 0);
  return error;
}

/* The address in registers from reg on: a sector, a time or a track, by the upper
 * bits of kind */
static void audio_address(int reg, u8 kind)
{
  R(CDB + 9) = kind & 0xC0;
  if ((kind & 0xC0) == 0x80)
    Z(AL + reg + 1) = Z(AL + reg + 2) = 0;
  cdb_args(reg, kind & 0xC0 ? 2 : 3);
}

/* Seeking for audio and starting it. Until the drive is there, the guest gets its interrupts. */
static struct { u8 tries, kind, end, more; } audio;

static void audio_send(int more)
{
  audio.more = more;
  send(10);
  g_cpu.pc = TRAP(AUDIO_WAIT);
}

static void play_from_there(void)
{
  if (audio.kind & 1) {
    finished(0);
    return;
  }
  clear_cdb(0xD9);
  u8 end = audio.end, mode = end & 7, as_before = mode == 4;
  R(CDB + 1) = mode;
  if ((end & 0xC0) == 0xC0) {	/* up to the last frame of the disc */
    u32 frames = (from_bcd(R(DISC_END)) * 60 + from_bcd(R(DISC_END + 1))) * 75 + from_bcd(R(DISC_END + 2)) - 1;
    R(CDB + 2) = to_bcd(frames / 4500);
    R(CDB + 3) = to_bcd(frames / 75 % 60);
    R(CDB + 4) = to_bcd(frames % 75);
    R(CDB + 9) = 0x40;
  } else
    audio_address(CL - AL, end);
  if (as_before)
    mode = R(END_MODE);
  if (mode != 1 && mode != 2) {
    if (as_before)
      R(END_MODE) = mode;
    audio.tries = 0;
    audio_send(0);
    return;
  }
  R(END_MODE) = mode;
  /* The drive keeps its status until the audio ends. An interrupt tells of it. */
  send(10);
  if (mode == 2) {
    R(STREAM) = 0;
    ext1_io_w(2, io_r(0x1802) | 0x20);
  }
  finished(0);
}

static void play(void)
{
  audio.kind = Z(BH);
  audio.end = Z(DH);
  audio.tries = 0;
  save_args();
  if ((audio.kind & 0xC0) == 0xC0) {
    play_from_there();
    return;
  }
  clear_cdb(0xD8);
  audio_address(0, audio.kind);
  audio_send(1);
}

static void search(void)
{
  u8 kind = Z(BH);
  save_args();
  clear_cdb(0xD8);
  audio_address(0, kind);
  R(CDB + 1) = kind >> 1 & 1;
  audio.tries = 0;
  if (!(kind & 1)) {
    audio_send(0);
    return;
  }
  send(10);
  R(STREAM) = 0;
  ext1_io_w(2, io_r(0x1802) | 0x20);
  finished(0);
}

static void audio_wait(void)
{
  if (cd_waiting()) {
    g_cpu.pc = TRAP(AUDIO_WAIT);
    LEFT = -1;	/* on to the next event */
    return;
  }
  int error = status();
  if (error && ++audio.tries < TRIES)
    audio_send(audio.more);
  else if (error || !audio.more)
    finished(error);
  else
    play_from_there();
}

static int sub_q(u16 to)
{
  clear_cdb(0xDD);
  R(CDB + 1) = 10;
  return transact(10, to, 10);
}

static int pause_audio(void)
{
  set_word(0x20FA, REPLY);
  save_args();
  int error = sub_q(REPLY);
  if (error)
    return error;
  set_word(0x20F8, 0);
  set_word(0x20FA, REPLY + 10);
  if (R(REPLY))	/* not playing */
    return 0;
  clear_cdb(0xDA);
  return transact(10, 0, 0);
}

/* ---- ADPCM ---- */

static u8 ad_port(int n) { return ext1_io_r(n, 0, 0); }
static void ad_set(int n, u8 v) { ext1_io_w(n, v); }
static void ad_bits(int n, u8 set, u8 clear) { ad_set(n, (ad_port(n) | set) & ~clear); }

static void ad_pointer(u16 v)
{
  ad_set(8, v);
  ad_set(9, v >> 8);
}

static void ad_read_from(u16 at)
{
  ad_pointer(at);
  ad_bits(13, 8, 0);
  ad_port(10);
  ad_bits(13, 0, 8);
}

static void ad_write_to(u16 at)
{
  ad_pointer(at);
  ad_bits(13, 3, 0);
  ad_bits(13, 0, 1);
  ad_bits(13, 0, 2);
}

static void ad_length(u16 n)
{
  ad_pointer(n);
  ad_bits(13, 16, 0);
  ad_bits(13, 0, 16);
}

static void ad_reset(void)
{
  ad_set(13, 128);
  ad_set(13, 0);
  ad_set(11, 0);
  ad_bits(2, 0, 0x6F);
  ad_set(14, 0);
}

/* Leaves the end or half of the data in X */
static u8 ad_status(void)
{
  X = ad_port(12) & 1;
  if (!X)
    X = ad_port(3) & 4;
  /* A read of $1803 flips bit 1. */
  u8 v = ad_port(13) & 0x20;
  return v ? v : ad_port(12) & 8;
}

/* Sectors from the disc, which are in the command already, by DMA. cd_poll goes on with it. */
static void disc_to_adpcm(void)
{
  send(6);
  ad_set(11, 2);
  drive_time();
}

enum { FOR_GAME, FOR_STREAM, FOR_BOOT };
static struct { u8 tries, use; } trans;

static void trans_send(void)
{
  if (!Z(DH))
    ad_write_to(W(0x20FA));
  clear_cdb(8);
  add_base();
  cdb_args(CL - AL, 1);
  R(CDB + 4) = Z(AL);
  disc_to_adpcm();
  g_cpu.pc = TRAP(AD_WAIT);
}

static void ad_trans(int use)
{
  trans.tries = 0;
  trans.use = use;
  R(SECOND_BASE) = 0;
  save_args();
  trans_send();
}

static void stream_play(void);
static void boot_sample(int error);

/* Until the drive has finished */
static void ad_wait(void)
{
  if (cd_busy()) {
    g_cpu.pc = TRAP(AD_WAIT);
    LEFT = -1;	/* on to the next event */
    return;
  }
  ad_set(11, 0);
  int error = status();
  if (error) {
    restore_args();
    if (error >= 0x10)
      R(SECOND_BASE) = 1;
    if (++trans.tries < TRIES) {
      trans_send();
      return;
    }
  }
  if (trans.use != FOR_STREAM) {
    if (trans.use == FOR_BOOT)
      boot_sample(error);
    else
      finished(error);
    return;
  }
  if (!error)
    stream_play();
  result(error);
  rts();
}

/* The current copy between ADPCM RAM and the guest */
static struct {
  u8 write, page, old_bank;
} ad;

static void ad_copy(int write)
{
  u8 kind = Z(DH);
  if (write ? ad_port(11) & 3 : 0) {
    finished(A);
    return;
  }
  if (!write && ad_status()) {	/* until it stops playing */
    g_cpu.pc = ENTRY(AD_READ);
    LEFT = idle_spend(LEFT, 60, 0, g_cpu.p);
    return;
  }
  if (!write || W(0x20FC) != 0xFFFF)
    (write ? ad_write_to : ad_read_from)(W(0x20FC));
  if (!write)
    ad_port(10);
  if (kind && kind != 0xFF && kind >= 7) {
    result(0x22);
    rts();
    return;
  }
  ad.write = write;
  ad.page = 0;
  if (kind == 0xFF) {
    vdc_reg(write ? 1 : 0, W(0x20FA));
    vdc_select(2);
    set_word(0x20FA, 2);
  } else if (kind) {
    ad.page = kind;
    ad.old_bank = g_mprmap_val[kind];
    Z(DL) = Z(BL);
    set_word(0x20FA, kind << 13);
    bios_setmpr(kind, Z(DL));
  }
  g_cpu.pc = TRAP(AD_MORE);
}

static void ad_piece(void)
{
  u8 buffer[256] __attribute__((aligned(4)));
  u32 at = W(0x20FA), n = (W(0x20F8) - 1) & 0xFFFF;	/* 0 is 64 KiB */
  n = least(n + 1, least(sizeof(buffer), LEFT / ADPCM_BYTE_CYCLES + 1));
  if (Z(DH) == 0xFF) {
    if (ad.write)
      for (u32 i = 0; i < n; ++i)
        buffer[i] = io_r(2 | ((at ^ i) & 1));
    else {
      n = adpcm_get(buffer, n);
      u32 i = 0;
      if (!(at & 1)) {
        vram_words(buffer, n >> 1);
        i = n & ~1;
      }
      for (; i < n; ++i)
        io_w(2 | ((at ^ i) & 1), buffer[i]);
    }
    if (ad.write)
      adpcm_put(buffer, n);
    Z(BL) = at ^ (n & 1);
  } else {
    if (ad.page && at == (u32)(ad.page + 1) << 13) {
      bios_setmpr(ad.page, ++Z(DL));
      at = ad.page << 13;
    }
    n = least(n, 0x2000 - (at & 0x1FFF));
    if (ad.write) {
      const u8 *from = g_mprmap[at >> 13];
      if (!from) {
        n = 1;
        *buffer = fetch(at);
        from = buffer;
      } else
        from += at & 0x1FFF;
      adpcm_put(from, n);
    } else {
      n = adpcm_get(buffer, n);
      store(at, buffer, n);
    }
    set_word(0x20FA, at + n);
  }
  set_word(0x20F8, W(0x20F8) - n);
  charge(n * ADPCM_BYTE_CYCLES);
}

static void ad_more(void)
{
  g_cpu.pc = TRAP(AD_MORE);
  while (LEFT > 0) {
    ad_piece();
    if (!W(0x20F8)) {
      if (ad.page)
        bios_setmpr(ad.page, ad.old_bank);
      result(0);
      rts();
      return;
    }
  }
}

static void ad_start(void)
{
  ad_read_from(W(PLAY_AT));
  ad_length(W(PLAY_LEN));
  ad_set(14, R(PLAY_RATE));
}

static u8 ad_play(void)
{
  u8 busy = ad_status();
  if (busy)
    return busy;
  R(REPEAT) = Z(DL) & 0x80;
  if (!(Z(DL) & 0x7F)) {
    set_word(PLAY_AT, W(0x20FA));
    set_word(PLAY_LEN, W(0x20F8));
    if (Z(DH) >= 16)
      return Z(DH);
    R(PLAY_RATE) = Z(DH);
    ad_start();
  }
  ad_bits(2, 8, 0);
  ad_set(13, 0x60);
  return 0;
}

/* Sectors that ad_cplay still has to fetch */
static u32 stream_left(void) { return W(STREAM_LEFT) | R(STREAM_LEFT + 2) << 16; }

static void stream_advance(u32 n)
{
  u32 left = stream_left(), lba = (R(STREAM_AT) << 16 | R(STREAM_AT + 1) << 8 | R(STREAM_AT + 2)) + n;
  left = left > n ? left - n : 0;
  set_word(STREAM_LEFT, left);
  R(STREAM_LEFT + 2) = left >> 16;
  R(STREAM_AT) = lba >> 16;
  R(STREAM_AT + 1) = lba >> 8;
  R(STREAM_AT + 2) = lba;
}

static void stream_end(void)
{
  R(STREAM_LEFT) = R(STREAM_LEFT + 1) = R(STREAM_LEFT + 2) = 0;
}

static void stream_play(void)
{
  stream_advance(Z(AL));
  ad_length(0xFFFF);
  R(REPEAT) = 0;
  ad_bits(2, 12, 0);
  ad_set(13, 0x60);
}

static void ad_stream(void)
{
  u8 busy = ad_status();
  if (busy) {
    result(busy);
    rts();
    return;
  }
  if (streaming)
    stream_cancel();
  u32 lba = Z(CL) << 16 | Z(CH) << 8 | Z(DL);
  lba += R(BASE) << 16 | R(BASE + 1) << 8 | R(BASE + 2);
  R(STREAM_LEFT) = Z(AL);
  R(STREAM_LEFT + 1) = Z(AH);
  R(STREAM_LEFT + 2) = Z(BL);
  R(STREAM_AT) = lba >> 16;
  R(STREAM_AT + 1) = lba >> 8;
  R(STREAM_AT + 2) = lba;
  ad_reset();
  if (Z(DH) >= 16) {
    result(Z(DH));
    rts();
    return;
  }
  ad_set(14, Z(DH));
  u32 n = least(32, stream_left());
  Z(AL) = n;
  Z(DH) = Z(BL) = Z(BH) = 0;
  if (n)
    ad_trans(FOR_STREAM);
  else {
    stream_play();
    result(0);
    rts();
  }
}

static void stream_more(void)
{
  u32 n = least(16, stream_left());
  if (!n)
    return;
  if (ad_port(0) & 0x80) {
    stream_end();
    return;
  }
  clear_cdb(8);
  for (int i = 0; i < 3; ++i)
    R(CDB + 1 + i) = R(STREAM_AT + i);
  R(CDB + 4) = n;
  /* An interrupt tells of the end, while the sample plays on. */
  disc_to_adpcm();
  streaming = n;
  ad_bits(2, 0x20, 0);
}

static void stream_loaded(void)
{
  u32 n = streaming;
  streaming = 0;
  ad_set(11, 0);
  if (status())
    stream_end();
  else {
    stream_advance(n);
    ad_bits(2, 4, 0);
  }
}

/* The guest has a command of its own. */
static void stream_cancel(void)
{
  streaming = 0;
  ad_set(11, 0);
  ad_bits(2, 0, 0x20);
  stream_end();
}

/* ---- interrupts ---- */

#if PCE_CD_MEMORY == 2 && !DET && !NO_KERNELS
/* Ginga Fukei Densetsu Sapphire bends the background with a raster interrupt on every line, up to 180 in a row
 * in the fight with a boss. Each took four ways between the interpreter, traps and code in work RAM, half the
 * speed of the game in all. Its routine stays at $35AA. For a zone of this kind it takes BYR for the next line
 * from a table. This does it for all lines that end before the next event, but for the last, where the routine
 * starts the next zone. The interrupt has written BXR and BYR already. */
#define ROWS_AT 0x35AA
#define ROW_CYCLES 385	/* those of the routine and the BIOS for one line, see irq1 */
#define ROWS_SUM 0xE8A7AC2A	/* of its code, see below */
static int rows(void)
{
  enum { ZONE = 0x59, LINE = 0x6A, LINE_HIGH = 0x7A, KIND = 0x8A, INDEX = 0xC3, LEFT_ROWS = 0xC5, AT = 0xC6 };
  int zone = Z(ZONE), index = Z(INDEX), n = Z(LEFT_ROWS) - 1;
  if (W(V_RCR) != ROWS_AT || (Z(IRQ_HOOKS) & 0x80) || zone > 14 || Z(KIND + zone) != 3)
    return 0;
  int at = index ? W(0x2000 + AT) : Z(LINE + zone) | Z(LINE_HIGH + zone) << 8;
  int end = Z(LINE + 1 + zone) | Z(LINE_HIGH + 1 + zone) << 8;
  if (at != vdc_regbuf[6])
    return 0;
  if (n > end - 1 - at)
    n = end - 1 - at;
  if (n > 256 - index)
    n = 256 - index;
  if (n * ROW_CYCLES > LEFT)
    n = LEFT / ROW_CYCLES;
  const u8 *table = g_hwmap[(0x1D + Z(0x42)) & 0xFF];
  if (n < 2 || !table)
    return 0;
  /* Is it that routine? The operand of its JMP at $35C1 changes. */
  u32 sum = 0;
  for (const u32 *p = (const u32*)&R(0x35AC); p != (const u32*)&R(0x365C); ++p)
    if (p != (const u32*)&R(0x35C0))
      sum = (sum << 5 | sum >> 27) + *p;
  if (sum != ROWS_SUM)
    return 0;
  table += 0x1900 + index;
  if (!vdc_line_rows(at + 1, n - 1, table, R(BYR_RCR + 1) << 8))
    return 0;
  vdc_regbuf[8] = table[n - 2] | R(BYR_RCR + 1) << 8;
  R(BYR_RCR) = table[n - 1];
  Z(INDEX) = index + n;
  Z(LEFT_ROWS) -= n;
  set_word(0x2000 + AT, at + n);
  charge((n - 1) * ROW_CYCLES);
  bios_vdc_w(6, at + n);
  charge(193);	/* irq1 does the rest of ROW_CYCLES */
  return 1;
}
#else
static int rows(void) { return 0; }
#endif

/* Do not show the scroll of the BIOS before the game's routine had its turn, see vdcline.c. */
#if DET
#define HOLD(on) ((void)0)
#define RELEASE() ((void)0)
#else
#define HOLD(on) (vdc_line_hold = (on))
#define RELEASE() vdc_line_release()
#endif

/* Cycles of the card for a raster interrupt. These have to be right: Sapphire asks for the next line in the interrupt of
 * the one before, twice in a row, and waits for good if the second time comes after that line. The trap has charged
 * IRQ_ENTRY before (the interrupt itself, BBS, the opcode and BIOS_STAT_CYCLES), and TRAP_BACK when the game's routine returns. */
#define IRQ_ENTRY 36
#define TRAP_BACK 22
#define RASTER_SCROLL (155 - IRQ_ENTRY)	/* until BYR is written. BXR would be 36 earlier, which is the same line. */
#define RASTER_PLAIN (55 - IRQ_ENTRY)	/* the game wants no scroll */
#define RASTER_CALL 21	/* from there to its routine */
#define RASTER_SKIP 8	/* there is none */
#define RASTER_BACK 29	/* from there on */

/* The rest of the VBlank or raster interrupt, from a stage on. The user's routines
 * run in between, with the registers on the stack as the card leaves them. */
static void irq1(int stage)
{
  int stacked = stage != IRQ1;
#define CALL(to, back) do { \
    if (!stacked) { push(A); push(X); push(Y); } \
    push_return(TRAP(back)); \
    g_cpu.pc = to; \
    return; \
  } while (0)
  switch (stage) {
  case IRQ1:
    Z(VDC_STATUS) = bios_status(0);
    if (!(Z(VDC_STATUS) & 0x20))
      goto raster;
    charge(120);
    bios_vdc_w(5, Z(CR_LOW) | Z(CR_HIGH) << 8);
    ++R(FRAMES);
    if (Z(IRQ_HOOKS) & 0x20)
      goto vsync;
    bios_vdc_w(7, W(BXR));
    bios_vdc_w(8, W(BYR));
    color_command();
    ++R(RANDOM);
    if (Z(PSG_MODE) == 1)
      charge(psg_step());
    charge(200);
    if (read_pads()) {
      g_cpu.pc = W(V_RESET);
      return;
    }
  vsync:
    if (Z(IRQ_HOOKS) & 0x10)
      CALL(W(V_VSYNC), IRQ1_VSYNC);
    /* fall through */
  case IRQ1_VSYNC:
  raster:
    if (Z(VDC_STATUS) & 4) {
      int plain = Z(IRQ_HOOKS) & 0x80;
      charge(plain ? RASTER_PLAIN : RASTER_SCROLL);
      if (!plain) {
        HOLD(Z(IRQ_HOOKS) & 0x40);
        bios_vdc_w(7, W(BXR_RCR));
        bios_vdc_w(8, W(BYR_RCR));
        HOLD(0);
      }
      if ((Z(IRQ_HOOKS) & 0x40) && !rows()) {
        charge(RASTER_CALL);
        CALL(W(V_RCR), IRQ1_RCR);
      }
      if (!stacked)
        charge(RASTER_SKIP + RASTER_BACK);
    }
    /* fall through */
  case IRQ1_RCR:
    if (stage == IRQ1_RCR)
      charge(RASTER_BACK - TRAP_BACK);
    RELEASE();
    io_w(0, Z(VDC_SELECT));
    if (stacked)
      pull_registers();
    rti();
  }
#undef CALL
}

static void irq2(void)
{
  u8 due = Z(IRQ2_FLAGS) | (ad_port(2) & ad_port(3));
  charge(200);
  Z(IRQ2_FLAGS) = 0;
  if (due & 4) {	/* ADPCM RAM is half empty */
    ad_bits(2, 0, 4);
    stream_more();
  }
  if (due & 0x40)
    ad_bits(2, 0, 0x40);
  if (due & 0x20) {	/* the drive has finished */
    ad_bits(2, 0, 0x20);
    if (streaming)
      stream_loaded();
    else if (status()) {
      R(STREAM) = 0;
      stream_end();
    }
  }
  if (due & 0x10)
    R(0x227E) = ad_port(7);
  if (due & 8) {	/* the end of the sample */
    ad_bits(2, 0, 12);
    ad_bits(13, 0, 0x60);
    stream_end();
    if (R(REPEAT)) {
      ad_start();
      ad_bits(2, 8, 0);
      ad_set(13, 0x60);
    }
  }
  rti();
}

/* ---- starting the disc ---- */

static void print(int x, int y, const char *s)
{
  vdc_reg(0, y * 32 + x);
  vdc_select(2);
  while (*s)
    vdc_word(0x200 + *s++);
}

/* Strings of tiles at ($F8), each a palette, a column, a row and characters up to $FF.
 * Another $FF is the end. */
static void print_list(void)
{
  u16 at = W(0x20F8);
  u8 y = 0, c;
  while ((c = fetch(at + y)) != 0xFF) {
    Z(DH) = c + 3;
    u8 column = fetch(at + (u8)(y + 1)), row = fetch(at + (u8)(y + 2));
    y += 3;
    u32 to = row * 32 | (column & 63);
    set_word(0x20EC, to);
    X = column;
    vdc_reg(0, to);
    vdc_select(2);
    while (c = fetch(at + y), ++y, c != 0xFF) {
      vdc_word(c | Z(DH) << 8);
      charge(30);
    }
  }
  A = 0xFF;
  Y = y;
  set_nz(0);
  set_c(1);
}

static void boot(void)
{
  g_cpu.p = PFLG_I;
  g_cpu.s = 0xFF;
  bios_setmpr(0, 0xFF);
  bios_setmpr(1, 0xF8);
  for (int i = 0; i < 5; ++i)
    bios_setmpr(2 + i, 0x80 + i);
  for (int i = 0; i < 0x2000; ++i)
    if (i < 0x100 || i >= 0x200)
      g_cpuram[i] = 0;
  rd.exec = 0;

  set_word(V_RESET, 0xE000);
  for (int i = V_IRQ2; i < BXR; i += 2)
    set_word(i, RTI_AT);
  Z(PSG_MODE) = 0x80;

  /* Stop the drive, in case a game was playing */
  ad_set(4, 2);
  ad_set(4, 0);
  ad_set(2, 0);
  ad_set(15, 0);
  ad_reset();
  clear_cdb(0xDA);
  send(10);
  cd_finish_command();
  cd_end();

  io_w(0x800, 0);
  io_w(0x801, 0);
  io_w(0xC00, 0);
  io_w(0xC01, 0);
  io_w(0x1403, 0);
  io_w(0x1000, 0);
  io_w(0x1402, 0);
  R(MWR) = 0x10;
  write_cr_high();
  write_cr_low();
  screen_mode(0, 32, 30);
  screen_size(0);
  R(DCR) = 0;
  vdc_reg(15, 0);
  set_word(SATB, 0x1000);
  read_pads();
  read_pads();
  R(RESET_PADS) = 0x1F;

  /* A blank screen, and letters at $2000 that some programs might use */
  vram_fill(0, 0x0200, 0x1000);
  vram_fill(0x1000, 0, 0x100);
  vdc_reg(19, 0x1000);
  vdc_reg(0, 0x2000);
  vdc_select(2);
  for (int c = 0; c < 256; ++c) {
    const u8 *g = romfont_get(c, ROMFONT_ANK_8x8);
    for (int i = 0; i < 16; ++i) {
      u8 row = g ? g[i & 7] : 0;
      vdc_word(row | row << 8);
    }
  }
  io_w(0x402, 0);
  io_w(0x403, 0);
  for (int i = 0; i < 512; ++i) {
    u16 color = i & 15 ? 0x1FF : 0;
    io_w(0x404, color);
    io_w(0x405, color >> 8);
  }
  Z(CR_LOW) = 0x88;
  write_cr_low();
  g_cpu.p &= ~PFLG_I;
  g_cpu.pc = TRAP(BOOT_DISC);
}

/* Look for a data track after the one at TRACK and load its first two sectors. */
static void boot_track(void)
{
  while (R(TRACK) != R(LAST_TRACK)) {
    u8 track = R(TRACK) ? to_bcd(from_bcd(R(TRACK)) + 1) : R(FIRST_TRACK);
    R(TRACK) = track;
    if (disc_info(2, track, REPLY))
      break;
    if (!(R(REPLY + 3) & 4))
      continue;
    reply_to_sector();
    for (int i = 0; i < 3; ++i)
      R(BASE + i) = R(BASE + 3 + i) = Z(AL + i);
    Z(AL) = 2;
    Z(AH) = Z(CL) = Z(CH) = Z(DL) = 0;
    Z(DH) = 1;
    set_word(0x20FA, 0x2800);
    read_start(TRAP(BOOT_LOADED));
    return;
  }
  /* No program on this disc, or no disc. Ask again after a frame. */
  print(5, 14, "Set a CD-ROM2 disc.");
  R(TRACK) = 0;
  push_return(TRAP(BOOT_DISC));
  g_cpu.pc = VSYNC_LOOP;
}

static void boot_disc(void)
{
  R(TRACK) = 0;
  if (contents())
    R(LAST_TRACK) = 0;
  boot_track();
}

/* The second sector tells what to load, see the manual of the IPL. Fields are at $3000:
 * sector (3), sectors, address (2), start (2), banks (5), what to show, sector and length
 * of a picture and its address, and the same with a rate for an ADPCM sample. */
#define IPL 0x3000

static void ipl_sector(int at, u32 add)
{
  u32 lba = (R(IPL + at) << 16 | R(IPL + at + 1) << 8 | R(IPL + at + 2)) + add;
  Z(CL) = lba >> 16;
  Z(CH) = lba >> 8;
  Z(DL) = lba;
}

static void boot_program(void);

static void boot_loaded(void)
{
  static const char name[] = "PC Engine CD-ROM SYSTEM";
  int ok = !A;
  for (u32 i = 0; i < sizeof(name); ++i)
    ok &= R(IPL + 0x20 + i) == name[i];
  if (!ok) {
    boot_track();
    return;
  }
  Z(0) = R(IPL + 13) ? R(IPL + 13) : 0x60;
  if (!(Z(0) & 1)) {
    boot_program();
    return;
  }
  Z(CR_LOW) &= 0x3F;
  if (!R(IPL + 0x11) || R(IPL + 0x11) >= 0x22) {
    Z(0) &= ~1;
    boot_program();
    return;
  }
  ipl_sector(14, 0);
  Z(DH) = 0;
  set_word(0x20FA, 0x3800);
  set_word(0x20F8, 0x200);
  read_start(TRAP(BOOT_COLORS));
}

/* The picture: colors, then the BAT, then the tiles */
static void boot_picture(int stage)
{
  if (A) {
    Z(0) &= ~1;
    boot_program();
    return;
  }
  if (stage == BOOT_PICTURE) {
    boot_program();
    return;
  }
  Z(DH) = 0xFF;
  if (stage == BOOT_COLORS) {
    set_word(BG_COLORS, 0x3800);
    set_word(SPR_COLORS, 0x3900);
    R(BG_COUNT) = R(SPR_COUNT) = 16;
    R(COLOR_CMD) = 2;
    ipl_sector(14, 1);
    Z(AL) = 1;
    set_word(0x20FA, 0);
    read_start(TRAP(BOOT_MAP));
  } else {
    ipl_sector(14, 2);
    Z(AL) = R(IPL + 0x11);
    set_word(0x20FA, W(IPL + 0x12));
    read_start(TRAP(BOOT_PICTURE));
  }
}

static void boot_start(void)
{
  g_cpu.s = 0xFF;
  g_cpu.pc = W(0x2007);
}

static void boot_load(void);

static void boot_program(void)
{
  u8 n = R(IPL + 0x17);
  if (Z(0) & 2 && n && n < 0x21) {
    ipl_sector(0x14, 0);
    Z(AL) = n;
    Z(DH) = 0;
    set_word(0x20FA, 0);
    ad_trans(FOR_BOOT);
    return;
  }
  boot_load();
}

static void boot_sample(int error)
{
  u8 n = R(IPL + 0x17);
  if (!error && !(Z(0) & 0x40)) {
    set_word(0x20FA, 0);
    set_word(0x20F8, n < 0x20 ? n << 11 : 0xFFFF);
    Z(DH) = R(IPL + 0x18);
    Z(DL) = Z(0) & 0x80;
    ad_play();
  }
  boot_load();
}

static void boot_load(void)
{
  if (!(Z(0) & 0x20) && Z(0) & 1)
    Z(CR_LOW) |= 0x80;
  for (int i = 0; i < 5; ++i)
    bios_setmpr(2 + i, R(IPL + 8 + i) + 0x80);
  for (int i = 0; i < 8; ++i)
    Z(1 + i) = R(IPL + i);
  if (!Z(4)) {	/* the program is in the sector itself */
    set_word(0x2007, W(0x2007) + 0x3000);
    boot_start();
    return;
  }
  for (int i = 0; i < 3; ++i)
    Z(CL + i) = Z(1 + i);
  Z(DH) = 1;
  Z(AL) = Z(4);
  Z(AH) = 0;
  set_word(0x20FA, W(0x2005));
  read_start(TRAP(BOOT_GO));
}

/* ---- calls ---- */

/* ---- arithmetic ----
 *
 * As the card does it, step by step, since games may look at what is left in the
 * registers and flags. Binary mode only. */

#define P g_cpu.p
static u8 op_adc(u8 a, u8 m)
{
  u32 r = a + m + (P & PFLG_C);
  P &= ~(PFLG_C | PFLG_V);
  P |= r >> 8 & 1;
  if (~(a ^ m) & (a ^ r) & 0x80)
    P |= PFLG_V;
  set_nz(r);
  return r;
}
static u8 op_sbc(u8 a, u8 m) { return op_adc(a, ~m); }
static void op_cmp(u8 r, u8 m) { set_c(r >= m); set_nz(r - m); }
static u8 op_asl(u8 v) { set_c(v >> 7); v <<= 1; set_nz(v); return v; }
static u8 op_rol(u8 v) { int c = P & 1; set_c(v >> 7); v = v << 1 | c; set_nz(v); return v; }
static u8 op_ror(u8 v) { int c = P & 1; set_c(v & 1); v = v >> 1 | c << 7; set_nz(v); return v; }
static void bit80(void) { P = (P & ~(PFLG_Z | PFLG_V)) | PFLG_N | (A & 0x80 ? 0 : PFLG_Z); }
#define LD(r, v) (set_nz(r = (v)), r)
#define SWAP() do { u8 t_ = A; A = X; X = t_; } while (0)
/* 0 less the word at zero page z */
static void negate(u8 z, int bytes)
{
  u32 v = Z(z) | Z(z + 1) << 8, m;
  if (bytes == 4)
    v |= Z(z + 2) << 16 | Z(z + 3) << 24;
  else
    v <<= 16;	/* so the sign is in the same place */
  m = v;
  v = -v;
  u32 r = v;
  if (bytes == 2)
    r >>= 16;
  for (int i = 0; i < bytes; ++i, r >>= 8)
    Z(z + i) = r;
  A = v >> 24;
  P = (P & ~(PFLG_N | PFLG_V | PFLG_Z | PFLG_C)) | (A & PFLG_N) | (A ? 0 : PFLG_Z) | (m ? 0 : PFLG_C) | ((m & v) >> 31 ? PFLG_V : 0);
}

/* The rest is done at once, but leaves what the loops of the card do: A and V are from the last addition
 * or subtraction, and the counter in X or Y is 0. */
static void over(u32 a, u32 m, u32 r)	/* V of a + m = r, in bit 7 */
{
  P &= ~PFLG_V;
  if (~(a ^ m) & (a ^ r) & 0x80)
    P |= PFLG_V;
}

/* A times X, to CX */
static void mul8(void)
{
  u32 m = A, x = X, p = m * x, k = x;
  int c = 0;
  if (x) {
    u32 q = p;	/* when the lowest bit of X that is set was added, the last to do so */
    for (; !(k & 1); k >>= 1)
      q >>= 1;
    over(q - m, m, q);
    if (x & 1)
      c = ((p - m) & 0xFF) + m > 0xFF;
  }
  Y = 0;
  P = (P & ~(PFLG_N | PFLG_C)) | PFLG_Z | c;
  Z(CL) = A = p;
  Z(CH) = X = p >> 8;
}

/* AX times BX, to CX and DX */
static void mul16(void)
{
  u32 a = Z(AL) | Z(AH) << 8, b = Z(BL) | Z(BH) << 8, p = a * b;
  Z(0xEC) = P & PFLG_C;
  Z(0xED) = 0;
  A = 0;
  if (a) {
    u32 before = p, after = p;	/* the upper half when the highest bit of AX was added */
    u32 top = b;
    for (u32 k = a; k >>= 1;) {
      after >>= 1;
      top <<= 1;
    }
    before = (p - top);
    for (u32 k = a; k >>= 1;)
      before >>= 1;
    A = after >> 8;
    over(before >> 8, b >> 8, after >> 8);
  }
  X = 0;
  P = (P & ~(PFLG_N | PFLG_C)) | PFLG_Z;
  Z(CL) = p;
  Z(CH) = p >> 8;
  Z(DL) = p >> 16;
  Z(DH) = p >> 24;
}

/* The quotient to CX and the rest to DX. d is at $EC as well. */
static void divide(u32 n, u32 d)
{
  u32 q, r;
  if (d - 1 < 0x8000) {
    q = n / d;
    r = n - q * d;
    if (q) {	/* the last subtraction */
      u32 k = q, m = n;
      for (; !(k & 1); k >>= 1)
        m >>= 1;
      m -= k * d;
      over((m + d) >> 8, ~d >> 8, m >> 8);
    }
    A = !(q & 1) && r >> 8 == d >> 8 ? r : r >> 8;
  } else {	/* The rest has no room for bit 16, which the card loses. */
    r = q = 0;
    for (int i = 0; i < 16; ++i) {
      r = (r << 1 | (n >> 15 & 1)) & 0xFFFF;
      n <<= 1;
      q <<= 1;
      if (r >= d) {
        over(r >> 8, ~d >> 8, (r - d) >> 8);
        r -= d;
        ++q;
        A = r >> 8;
      } else
        A = r >> 8 == d >> 8 ? r : r >> 8;
    }
  }
  X = 0;
  P = (P & ~(PFLG_N | PFLG_C)) | PFLG_Z;
  Z(CL) = q;
  Z(CH) = q >> 8;
  Z(DL) = r;
  Z(DH) = r >> 8;
}

static void sqrt_digits(void)
{
  Y = 4;
  do {
    Z(CL) = op_asl(Z(CL));
    Z(0xEF) = op_asl(Z(0xEF));
    Z(0xF0) = op_rol(Z(0xF0));
    for (int i = 0; i < 2; ++i) {
      Z(0xEC) = op_asl(Z(0xEC));
      Z(0xED) = op_rol(Z(0xED));
      Z(0xEE) = op_rol(Z(0xEE));
    }
    set_nz(++Z(0xEF));
    set_c(1);
    A = op_sbc(LD(A, Z(0xED)), Z(0xEF));
    A = op_sbc(LD(A, Z(0xEE)), Z(0xF0));
    if (!(P & PFLG_C))
      set_nz(--Z(0xEF));
    else {
      set_c(1);
      A = Z(0xED) = op_sbc(LD(A, Z(0xED)), Z(0xEF));
      A = Z(0xEE) = op_sbc(LD(A, Z(0xEE)), Z(0xF0));
      set_nz(++Z(0xEF));
      set_nz(++Z(CL));
    }
    set_nz(--Y);
  } while (Y);
}

/* 256 times the sine of 0 to 86 degrees, and the arctangent of 0/64 to 64/64 in degrees */
static const u8 sines[87] = {
  0, 4, 9, 13, 18, 22, 27, 31, 36, 40, 44, 49, 53, 58, 62, 66,
  71, 75, 79, 83, 88, 92, 96, 100, 104, 108, 112, 116, 120, 124, 128, 132,
  136, 139, 143, 147, 150, 154, 158, 161, 165, 168, 171, 175, 178, 181, 184, 187,
  190, 193, 196, 199, 202, 204, 207, 210, 212, 215, 217, 219, 222, 224, 226, 228,
  230, 232, 234, 236, 237, 239, 241, 242, 243, 245, 246, 247, 248, 249, 250, 251,
  252, 253, 254, 254, 255, 255, 255
};
static const u8 arctangents[65] = {
  0, 1, 2, 3, 4, 4, 5, 6, 7, 8, 9, 10, 11, 11, 12, 13,
  14, 15, 16, 17, 17, 18, 19, 20, 21, 21, 22, 23, 24, 24, 25, 26,
  27, 27, 28, 29, 29, 30, 31, 31, 32, 33, 33, 34, 35, 35, 36, 36,
  37, 37, 38, 39, 39, 40, 40, 41, 41, 42, 42, 43, 43, 44, 44, 45,
  45
};

static void __attribute__((noinline)) math(int n)
{
  R(0x22BB) = g_mprmap_val[6];
  set_nz(A);
  switch (n) {
  case MA_MUL8U:
    LD(A, Z(AL));
    LD(X, Z(BL));
    mul8();
    charge(200);
    break;
  case MA_MUL8S: {
    u8 a = Z(AL), b = Z(BL), odd = (a ^ b) >> 7, signs = (a >> 7) + (b >> 7);
    A = a & 0x80 ? -a : a;
    X = b & 0x80 ? -b : b;
    P &= ~PFLG_V;
    mul8();
    if (odd)
      negate(CL, 2);
    else {
      A = signs >> 1 | (P & PFLG_C) << 7;
      set_nz(A);
      P &= ~PFLG_C;
    }
    charge(250);
    break;
  }
  case MA_MUL16U:
    mul16();
    charge(700);
    break;
  case MA_MUL16S: {
    Y = 0;
    for (int z = AL; z <= BL; z += 2)
      if (Z(z + 1) & 0x80) {
        negate(z, 2);
        set_nz(++Y);
      }
    mul16();
    A = op_ror(LD(A, Y));
    if (P & PFLG_C)
      negate(CL, 4);
    charge(800);
    break;
  }
  case MA_DIV8U:
    X = 0;
    LD(Y, 8);
    LD(A, Z(AL));
    do {
      A = op_asl(A);
      SWAP();
      A = op_rol(A);
      op_cmp(A, Z(BL));
      if (P & PFLG_C) {
        A = op_sbc(A, Z(BL));
        set_nz(++X);
      }
      SWAP();
      set_nz(--Y);
    } while (Y);
    Z(CL) = A;
    Z(DL) = X;
    charge(250);
    break;
  case MA_DIV16S: {	/* The flags are those of the number, or of its negated rest. */
    u8 p = P, high = Z(AH), sign = high ^ Z(BH);
    u32 n = Z(AL) | high << 8, d = Z(BL) | Z(BH) << 8;
    if (high & 0x80)
      n = -n & 0xFFFF;
    if (d & 0x8000)
      d = -d & 0xFFFF;
    Z(0xEC) = d;
    Z(0xED) = d >> 8;
    divide(n, d);
    if (sign & 0x80)
      negate(CL, 2);
    P = p;
    set_nz(high);
    if (high & 0x80)
      negate(DL, 2);
    charge(800);
    break;
  }
  case MA_DIV16U:
    set_nz(A = Z(BL) | Z(BH));
    if (!A) {
      Z(CL) = Z(CH) = 0;
      break;
    }
    Z(0xEC) = LD(A, Z(BL));
    Z(0xED) = LD(A, Z(BH));
    divide(Z(AL) | Z(AH) << 8, Z(BL) | Z(BH) << 8);
    charge(800);
    break;
  case MA_SQRT:
    Z(0xED) = Z(0xEE) = Z(0xEF) = Z(0xF0) = Z(CL) = 0;
    Z(0xEC) = LD(A, Z(AH));
    sqrt_digits();
    Z(0xEC) = LD(A, Z(AL));
    sqrt_digits();
    charge(700);
    break;
  case MA_COS:
    set_nz(A = ~A);
    set_c(1);
    A = op_adc(A, 0x5A);
    /* fall through */
  case MA_SIN:
    op_cmp(A, 0x57);
    if (!(P & PFLG_C)) {
      LD(X, A);
      LD(A, sines[X]);
      set_c(0);
    }
    charge(30);
    break;
  case MA_ATNI:
    Z(AH) = op_ror(Z(AH));
    Z(AL) = op_ror(Z(AL));
    Z(AL) = op_ror(Z(AL));
    LD(A, arctangents[X < 64 ? X : 64]);
    charge(30);
    break;
  }
}
#undef SWAP

/* ---- backup RAM ----
 *
 * At $8000 in bank $F7: "HUBM", the end and the first free byte, and from $8010 on
 * files of a word for the length with this header, a word that makes the sum of
 * the bytes from the name on zero, 12 bytes of name and the data. A length of 0
 * ends the list. The card's loops for this are copied, down to their quirks. */

/* All that writes there opens it first or is in backup(). */
#define BRAM(a) g_backup[(a) & 0x1FFF]
static u16 bram_word(u16 at) { return BRAM(at) | BRAM(at + 1) << 8; }
static void bram_set(u16 at, u16 v)
{
  BRAM(at) = v;
  BRAM(at + 1) = v >> 8;
}
static u16 zword(u8 at) { return Z(at) | Z(at + 1) << 8; }
static void zset(u8 at, u16 v)
{
  Z(at) = v;
  Z(at + 1) = v >> 8;
}
static void poke(u16 at, u8 v) { store(at, &v, 1); }

/* The card waits for a VBlank with the interrupt of the VDC on and returns with
 * interrupts allowed in fast mode. */
static void bm_done(u8 value, int c)
{
  io_w(0, 5);
  io_w(2, Z(CR_LOW) | 8);
  io_r(0);
  io_w(2, Z(CR_LOW));
  io_w(0, Z(VDC_SELECT));
  g_cpu.speed = 1;
  P &= ~PFLG_I;
  result(value);
  set_c(c);
  charge(20000);
}

static int bm_open(void)
{
  static const char magic[4] = "HUBM";
  for (int i = 3; i >= 0; --i)
    if (BRAM(0x8000 + i) != (u8)magic[i]) {
      bm_done(0xFF, BRAM(0x8000 + i) >= (u8)magic[i]);
      return 0;
    }
  return 1;
}

/* The file named at AX, or the end of the list, at $F0 */
static int bm_find(void)
{
  u16 name = zword(AL), at = 0x8010;
  for (int tries = 0; tries < 0x800; ++tries) {
    u16 n = bram_word(at);
    zset(0xF0, at);
    if (!n)
      return 0;
    int i = 0;
    while (i < 12 && fetch(name + i) == BRAM(at + 4 + i))
      ++i;
    if (i == 12)
      return 1;
    at += n;
  }
  return 0;
}

static u16 bm_sum(u16 at)
{
  u16 sum = 0, n = bram_word(at) - 4;
  at += 4;
  do
    sum += BRAM(at++);
  while (--n);
  return sum;
}

static void backup(int n)
{
  g_backup_touched = 1;
  if (n == BM_FORMAT) {
    static const char key[11] = "!BM FORMAT!";
    for (int i = 10; i >= 0; --i) {
      u8 v = fetch(zword(AL) + i);
      if (v != (u8)key[i]) {
        result(1);
        set_c((u8)key[i] >= v);
        return;
      }
    }
    /* The card writes zeros until one does not stay. */
    fill32(g_backup, 0, BACKUP_SIZE);
    copy_up(g_backup, (const u8*)"HUBM", 4);
    bram_set(0x8004, 0x8000 + BACKUP_SIZE);
    bram_set(0x8006, 0x8010);
    bram_set(0x8010, 0);
    bm_done(0, 1);
    return;
  }
  if (!bm_open())
    return;
  switch (n) {
  case BM_FREE: {
    u16 left = bram_word(0x8004) - bram_word(0x8006), free = left - 0x12;
    zset(CL, free & 0x8000 ? 0 : free);
    bm_done(0, left >= 0x12);
    break;
  }
  case BM_READ: {
    if (!bm_find()) {
      bm_done(1, 1);
      break;
    }
    u16 at = zword(0xF0), size = bram_word(at), from = zword(DL), count = zword(CL);
    if (from >= size) {
      zset(CL, 0);
      bm_done(0, 1);
      break;
    }
    int bad = (u16)(bram_word(at + 2) + bm_sum(at)) != 0;
    u16 over = from + count + 16 - size;
    if (!(over & 0x8000))
      count -= over;
    zset(CL, count);
    for (u16 i = 0, to = zword(BL); i < count; ++i)
      poke(to + i, BRAM(at + 16 + from + i));
    charge(count * 40);
    bm_done(bad ? 2 : 0, 0);
    break;
  }
  case BM_WRITE: {
    if (!bm_find()) {
      u16 at = bram_word(0x8006);
      zset(0xF0, at);
      for (int i = 0; i < 12; ++i)
        BRAM(at + 4 + i) = fetch(zword(AL) + i);
      bram_set(0x8006, at + 16);
      bram_set(at, 16);
    }
    u16 at = zword(0xF0), from = zword(DL), count = zword(CL);
    u16 over = from + count + 16 - bram_word(at);
    if (!(over & 0x8000)) {
      u16 next = bram_word(0x8006) + over;
      if (bram_word(0x8004) < (u16)(next + 2)) {
        bm_done(1, 0);
        break;
      }
      bram_set(0x8006, next);
      u16 end = at + bram_word(at);
      bram_set(at, bram_word(at) + over);
      for (u16 i = next - end; i--;)
        BRAM(end + over + i) = BRAM(end + i);
      bram_set(next, 0);
    }
    for (u16 i = 0, src = zword(BL); i < count; ++i)
      BRAM(at + 16 + from + i) = fetch(src + i);
    bram_set(at + 2, -bm_sum(at));
    charge(count * 60);
    bm_done(0, 0);
    break;
  }
  case BM_DELETE: {
    if (!bm_find()) {
      bm_done(1, 1);
      break;
    }
    u16 at = zword(0xF0), size = bram_word(at), next = bram_word(0x8006) - size;
    u16 count = bram_word(0x8006) - (u16)(at + size);
    bram_set(0x8006, next);
    for (u16 i = 0; i < count; ++i)
      BRAM(at + i) = BRAM(at + size + i);
    bram_set(next, 0);
    bm_done(0, 1);
    break;
  }
  case BM_FILES: {
    u16 at = 0x8010;
    u8 left = Z(AL);
    Z(AL) = 0;
    for (int tries = 0;; ++tries) {
      u16 size = bram_word(at);
      if (!size || tries >= 0x800) {
        zset(0xF0, at);
        bm_done(1, 1);
        return;
      }
      ++Z(AL);
      if (!--left)
        break;
      at += size;
    }
    u16 size = bram_word(at) - 16, to = zword(BL);
    zset(0xF0, at + 4);
    for (int i = 0; i < 12; ++i)
      poke(to + i, BRAM(at + 4 + i));
    poke(to + 12, size);
    poke(to + 13, size >> 8);
    bm_done(0, 1);
    break;
  }
  }
}
#undef P

/* Calls that return at once. Returns 0 for the others. */
static int simple(int n)
{
  u8 a = A;
  switch (n) {
  case CD_RESET:
    ad_set(4, 2);
    ad_set(4, 0);
    result(0);
    charge(4000);
    break;
  case CD_STAT:
    if (a) {	/* is the drive ready? */
      clear_cdb(0);
      send(6);
      result(status());
      set_c(A);
    } else {
      result(ad_port(0) & 0x80);
      set_c(1);
    }
    break;
  case CD_SUBRQ: set_c(1); break;
  case CD_PCMRD:
    ad_set(5, a);
    X = ad_port(5);
    Y = ad_port(6);
    result(ad_port(3) >> 1 & 1);
    break;
  case CD_FADE:
    ad_set(15, a & 15);
    result(a & 15);
    break;
  case AD_RESET:
    ad_reset();
    A = 0x6F;
    break;
  case AD_PLAY:
    result(ad_play());
    if (!A)
      g_cpu.p &= ~PFLG_Z;	/* as on the card */
    break;
  case AD_STOP:
    ad_bits(2, 0, 12);
    ad_bits(13, 0, 0x60);
    R(REPEAT) = 0;
    stream_end();
    A = 0x60;
    break;
  case AD_STAT: result(ad_status()); break;
  case EX_GETVER:
    X = 3;
    Y = 0;
    set_nz(0);
    break;
  case EX_SETVEC:
    if (a == 6) {
      set_word(V_RESET, X | Y << 8);
      break;
    }
    a *= 2;
    R(0x2200 | a) = X;
    X = a + 1;
    R(0x2200 | X) = Y;
    break;
  case EX_GETFNT: get_font(); break;
  case EX_SCRSIZ: screen_size(a); break;
  case EX_DOTMOD: dot_mode(a); break;
  case EX_SCRMOD:
    a = screen_mode(a, X, Y);
    set_c(a);
    if (a)
      result(1);
    break;
  case EX_IMODE:
    Z(CR_HIGH) = (Z(CR_HIGH) & 0xE7) | (a << 3 & 0x18);
    write_cr_high();
    break;
  case EX_VMODE:	/* step by the width of the screen */
    Z(CR_HIGH) &= 0xE7;
    Z(CR_HIGH) |= R(MWR) & 0x30 ? 0x10 : 8;
    write_cr_high();
    break;
  case EX_HMODE:
    Z(CR_HIGH) &= 0xE7;
    write_cr_high();
    break;
  case EX_RCRON: Z(CR_LOW) |= 4; write_cr_low(); break;
  case EX_RCROFF: Z(CR_LOW) &= ~4; write_cr_low(); break;
  case EX_IRQON: Z(CR_LOW) |= 8; write_cr_low(); break;
  case EX_IRQOFF: Z(CR_LOW) &= ~8; write_cr_low(); break;
  case EX_BGON: Z(CR_LOW) |= 0x80; break;
  case EX_BGOFF: Z(CR_LOW) &= ~0x80; break;
  case EX_SPRON: Z(CR_LOW) |= 0x40; break;
  case EX_SPROFF: Z(CR_LOW) &= ~0x40; break;
  case EX_DSPON: Z(CR_LOW) |= 0xC0; break;
  case EX_DSPOFF: Z(CR_LOW) &= ~0xC0; break;
  case EX_DMAMOD:
    R(DCR) = a & 0x1F;
    vdc_select(15);
    io_w(2, R(DCR));
    break;
  case EX_SPRDMA: vdc_reg(19, W(SATB)); A = R(SATB + 1); break;
  case EX_SATCLR:
    vram_fill(W(SATB), 0, 256);
    R(SPRITES) = 0;
    A = 2;
    charge(3000);
    break;
  case EX_SPRPUT: sprite_put(); break;
  case EX_SETRCR: vdc_reg(6, a | X << 8); break;
  case EX_SETRED:
    vdc_reg(1, a | X << 8);
    vdc_select(2);
    A = 2;
    break;
  case EX_SETWRT:
    vdc_reg(0, a | X << 8);
    vdc_select(2);
    A = 2;
    break;
  case EX_SETDMA: {
    u8 old = Z(VDC_SELECT);
    vdc_reg(16, W(0x20FA));
    vdc_reg(17, W(0x20FE));
    vdc_reg(18, W(0x20FC));
    vdc_select(old);
    A = old;
    break;
  }
  case EX_BINBCD:
    set_c(a >= 100);
    if (a < 100)
      A = to_bcd(a);
    break;
  case EX_BCDBIN: {
    int bad = a >= 0xA0 || (a & 15) >= 10;
    set_c(bad);
    if (!bad)
      A = from_bcd(a);
    break;
  }
  case EX_RND: result(random_byte()); break;
  case EX_MEMOPEN:	/* 192 KiB from bank $68 on */
    A = 0x68;
    X = 3;
    set_c(0);
    break;
  case EX_COLORCMD:
    if (color_command())
      A = 1;
    break;
  case PSG_BIOS:
    A = psg_call(Z(DH), Z(AL), Z(AH));
    set_nz(X);	/* the card restores X last */
    break;
  case PSG_DRIVER: charge(psg_step()); break;
  case MA_MUL8U: case MA_MUL8S: case MA_MUL16U: case MA_DIV16S: case MA_DIV16U: case MA_SQRT: case MA_SIN:
  case MA_COS: case MA_ATNI: case MA_MUL16S: case MA_DIV8U: math(n); break;
  case BM_FORMAT: case BM_FREE: case BM_READ: case BM_WRITE: case BM_DELETE: case BM_FILES: backup(n); break;
  default: return 0;
  }
  rts();
  return 1;
}

static void __attribute__((noinline)) call(int n)
{
  if (simple(n))
    return;
  switch (n) {
  case RESET: boot(); break;
  case CD_BASE: {
    int sector = !Z(BH), c = g_cpu.p & PFLG_C;
    int error = set_base();
    finished(error ? error : Z(BL));
    if (sector)
      set_c(c);	/* nothing to convert */
    break;
  }
  case CD_READ:
    rd.exec = 0;
    read_start(0);
    break;
  case CD_EXEC:
    set_word(EXEC, W(0x20FA));
    rd.exec = 1;
    read_start(0);
    break;
  case CD_MORE: read_more(); break;
  case CD_SEEK: finished(seek()); break;
  case CD_PLAY: play(); break;
  case CD_SEARCH: search(); break;
  case AUDIO_WAIT: audio_wait(); break;
  case CD_PAUSE:
    finished(pause_audio());
    if (R(REPLY))
      g_cpu.p &= ~PFLG_Z;
    break;
  case CD_SUBQ: {
    int error = (save_args(), sub_q(W(0x20FA)));
    set_word(0x20FA, W(0x20FA) + 10);
    set_word(0x20F8, 0);
    finished(error);
    break;
  }
  case CD_DINFO: {
    save_args();
    int error = disc_info(Z(AL), Z(AH), W(0x20FA));
    if (error)
      finished(error);
    else {
      restore_args();
      finished(0);
    }
    break;
  }
  case CD_CONTNTS: finished(contents()); break;
  case AD_TRANS:
    if (ad_port(11) & 3)
      finished(4);
    else
      ad_trans(FOR_GAME);
    break;
  case AD_WAIT: ad_wait(); break;
  case AD_CPLAY: ad_stream(); break;
  case AD_READ: ad_copy(0); break;
  case AD_WRITE: ad_copy(1); break;
  case AD_MORE: ad_more(); break;
  case EX_JOYSNS:
    if (read_pads())
      g_cpu.pc = W(V_RESET);
    else {
      Y = 5;
      rts();
    }
    charge(200);
    break;
  case EX_JOYREP: rts(); break;
  case EX_VSYNC:
    if (Z(IRQ_HOOKS) & 2) {
      rts();
      break;
    }
    g_cpu.p &= ~PFLG_I;
    if (!(Z(CR_LOW) & 8)) {
      Z(CR_LOW) |= 8;
      write_cr_low();
    }
    g_cpu.pc = VSYNC_LOOP;
    break;
  case PRINT:
    print_list();
    rts();
    break;
  case IRQ2: irq2(); break;
  case TIMER:
    io_w(0x1403, 0);
    if (!Z(PSG_BUSY) && !Z(PSG_MODE))
      charge(psg_step());
    rti();
    break;
  case BOOT_DISC: boot_disc(); break;
  case BOOT_LOADED: boot_loaded(); break;
  case BOOT_COLORS: case BOOT_MAP: case BOOT_PICTURE: boot_picture(n); break;
  case BOOT_GO:
    if (A)
      g_cpu.pc = TRAP(BOOT_DISC);
    else
      boot_start();
    break;
  default:
    if (n < CALLS && bios_missing[n] < 255)
      ++bios_missing[n];
    result(0);	/* as if it had nothing to do */
    rts();
  }
}

/* Interrupts come here up to hundreds of times per frame, so they do not go through the code for all calls,
 * which is many times the size of the instruction cache. */
void bios_trap(void)
{
  const u8 *code = g_mprmap[g_cpu.pc >> 13];
  int n = code ? code[g_cpu.pc & 0x1FFF] : 0;
  if (!g_cd_mode || !code || g_mprmap_val[g_cpu.pc >> 13] != (n == PRINT))
    return;	/* anywhere else it does nothing */
  charge(BIOS_STAT_CYCLES);
  if (n >= IRQ1 && n <= IRQ1_RCR)
    irq1(n);
  else
    call(n);
  drive_time();
  /* As cd_io_r does after an access that raised the interrupt of the CD */
  if (g_cpu.irq_pend & 1)
    LOW8(LOW_KICK) = 1;
}
#endif
