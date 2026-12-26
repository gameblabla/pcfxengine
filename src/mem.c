#include "top.h"
#include "cdmem.h"
#include "low.h"

#define EMURAM_SIZE 0x2000

u8 *g_cpurom;
size_t g_romsize;

/* g_cpuram, g_mprmap, g_mpr_write and g_mprmap_val live in low RAM, see low.h. */
#if PCE_CD_MEMORY
/* 192 KiB of a Super System Card plus 64 KiB of the CD interface */
static u8 cd_ram[0x40000] __attribute__((aligned(4)));
#endif
/* Keep the byte store path branch-free for read-only banks. */
static u8 g_rom_sink[0x2000];
u8 *g_hw_write[256];
u8 *g_hwmap[0x100]; /* Every 0x2000 */
MmioR8 g_iormap[0x8]; /* Every 0x400 */
MmioW8 g_iowmap[0x8]; /* Every 0x400 */

u8 g_io_buf;

/* A write to $1807 unlocks g_backup RAM. A read of $1803
 * closes it again, including any MPR already pointing at bank F7. */
u8 g_backup[8192] __attribute__((aligned(4))) =
  {'H','U','B','M',0,0x88,0x10,0x80};
u8 g_backup_touched;
static u8 unmapped[8192] __attribute__((aligned(4)));

void mem_backup_enable(int enabled)
{
  u8 *ptr = enabled ? g_backup : unmapped;
  g_backup_touched |= enabled;
  if(g_hwmap[0xf7] == ptr) return;
  g_hwmap[0xf7] = ptr;
  g_hw_write[0xf7] = enabled ? g_backup : g_rom_sink;
  for(int i=0; i<8; ++i)
    if(g_mprmap_val[i]==0xf7) mem_setmpr(i,0xf7);
}

void mem_init(void)
{
  memset32((void*)LOW_BASE, 0, LOW_END-LOW_BASE);
#if PCE_CD_MEMORY == 2
  arcade_init();
#endif
  mem_reset();
}

void mem_reset(void)
{
  int i;
  u8 *ptr;
  memset32(g_cpuram, 0, EMURAM_SIZE);

#if PCE_CD_MEMORY
  memset32(cd_ram, 0, sizeof(cd_ram));
#endif
  g_io_buf = 0;

  /* setup the hw mapping */
  for(i = 0; i < 0x100; i++) {
#if CD_GAMES
    if(g_cd_mode && i < 0xF8) {
      ptr = i < 2 ? bios_bank : unmapped;
    }else
#endif
    if(i < 0xF8) {
      ptr = g_cpurom + ((i * 0x2000) % g_romsize);
    }else if(i < 0xFF) {
      ptr = g_cpuram;
    }else{ /* I/O, Segment FF */
      ptr = NULL;
    }
    g_hwmap[i] = ptr;
    g_hw_write[i] = i < 0xF8 ? g_rom_sink : ptr;
  }

#if PCE_CD_MEMORY
  if(g_cd_mode || BOOT_HUCARD) {
    for(i = 0x68; i < 0x88; ++i)
      g_hw_write[i] = g_hwmap[i] = cd_ram + (i - 0x68) * 0x2000;
  }
#if PCE_CD_MEMORY == 2
  /* No memory: memintf.S passes these on to io/arcade.c. */
  if(g_cd_mode) for(i = 0x40; i < 0x44; ++i) g_hw_write[i] = g_hwmap[i] = NULL;
  arcade_reset();
#endif
#endif

  if(g_cd_mode) {
    memset32(unmapped, ~0u, sizeof(unmapped));
    memset32(g_backup+2048, ~0u, sizeof(g_backup)-2048);
    mem_backup_enable(0);
  }

  /* I/O mapping */
  g_iormap[0] = vdc_io_r;
  g_iormap[1] = vce_io_r;
  g_iormap[2] = psg_io_r;
  g_iormap[3] = tmr_io_r;
  g_iormap[4] = ioprt_io_r;
  g_iormap[5] = intctrl_io_r;
  g_iormap[6] = cd_io_r;
  g_iormap[7] = ext2_io_r;
  g_iowmap[0] = vdc_io_w;
  g_iowmap[1] = vce_io_w;
  g_iowmap[2] = psg_io_w;
  g_iowmap[3] = tmr_io_w;
  g_iowmap[4] = ioprt_io_w;
  g_iowmap[5] = intctrl_io_w;
  g_iowmap[6] = cd_io_w;
  g_iowmap[7] = ext2_io_w;

  /* default mpr mapping */
  mem_setmpr(0, 0xFF);
  mem_setmpr(1, 0xF8);
  mem_setmpr(2, 0x00);
  mem_setmpr(3, 0x01);
  mem_setmpr(4, 0x02);
  mem_setmpr(5, 0x03);
  mem_setmpr(6, 0x04);
  mem_setmpr(7, 0x00);
}

/* Block transfers through several banks: from memory to the data port of the VDC, and copies and fills of
 * memory. Sapphire sets up its stages with some of 30 KB, which took half a second a byte at a time.
 * Do not call the routines in memintf.S and vdc.S for this: in those, interrupts take R20 for the cycles
 * that the guest has left. */
typedef u32 __attribute__((may_alias)) Word;
enum { TIA, TII, TIN, TAI };	/* as in cpu/asm/prims.inc.S */

static int all_mapped(u8 *const *map, u32 a, u32 n)
{
  if(a + n > 0x10000) return 0;
  for(u32 page = a >> 13; page <= (a + n - 1) >> 13; ++page) if(!map[page]) return 0;
  return 1;
}

static inline u8 *host(u8 *const *map, u32 a) { return map[a >> 13] + a % 0x2000; }
/* Up to n bytes that are left in the bank */
static inline u32 piece(u32 a, u32 n) { return n < 0x2000 - a % 0x2000 ? n : 0x2000 - a % 0x2000; }

/* Ascending, as the guest may repeat a pattern with it */
static void copy(u8 *to, const u8 *from, u32 n)
{
  if(!(((u32)to ^ (u32)from) & 3) && (u32)(to - from) >= 4) {
    for(; n && ((u32)to & 3); --n) *to++ = *from++;
    for(; n >= 4; n -= 4, to += 4, from += 4) *(Word*)to = *(const Word*)from;
  }
  for(; n; --n) *to++ = *from++;
}

static void to_vram(const u8 *from, u32 n)
{
  u16 *vdc = (u16*)LOW_VDC;	/* see vdc.S */
  u32 word = 0;
  vdc[2] += vdc[1] * (n >> 1);	/* MAWR */
  if((u32)from & 2) {
    out16(0x404, word = *(const u16*)from);
    from += 2;
    n -= 2;
  }
  for(; n >= 4; n -= 4, from += 4) {
    word = *(const Word*)from;
    out16(0x404, word);
    word >>= 16;
    out16(0x404, word);
  }
  if(n) out16(0x404, word = *(const u16*)from);
  vdc[4] = word;
}

static void fill(u8 *to, u32 n, u32 even, u32 odd)
{
  for(; n && ((u32)to & 3); --n) {
    u32 first = even;
    *to++ = first;
    even = odd;
    odd = first;
  }
  u32 word = even | odd << 8;
  word |= word << 16;
  for(; n >= 4; n -= 4, to += 4) *(Word*)to = word;
  for(; n; --n, word >>= 8) *to++ = word;
}

/* Returns 0 if nothing was done. */
int mem_block(u32 from, u32 to, u32 n, int kind)
{
  u32 k, done;
  if(n) switch(kind) {
  case TIA:
    if((from & 1) || (n & 1) || g_mprmap_val[to >> 13] != 0xFF || to % 0x2000 != 2 || LOW8(LOW_VDC + 1) != 2
       || !all_mapped(g_mprmap, from, n)) break;
    for(done = 0; done < n; done += k) to_vram(host(g_mprmap, from + done), k = piece(from + done, n - done));
    return 1;
  case TII:
    if(!all_mapped(g_mprmap, from, n) || !all_mapped(g_mpr_write, to, n)) break;
    for(done = 0; done < n; done += k) {
      k = piece(to + done, piece(from + done, n - done));
      copy(host(g_mpr_write, to + done), host(g_mprmap, from + done), k);
    }
    return 1;
  case TAI:
    if(!all_mapped(g_mprmap, from, 2) || !all_mapped(g_mpr_write, to, n)) break;
    const u8 *a = host(g_mprmap, from), *b = host(g_mprmap, from + 1);
    /* What it writes must not be what it reads. */
    for(done = 0; done < n; done += k) {
      u8 *p = host(g_mpr_write, to + done);
      k = piece(to + done, n - done);
      if((u32)(a - p) < k || (u32)(b - p) < k) return 0;
    }
    u32 even = *a, odd = *b;
    for(done = 0; done < n; done += k) {
      k = piece(to + done, n - done);
      if(done & 1) fill(host(g_mpr_write, to + done), k, odd, even);
      else fill(host(g_mpr_write, to + done), k, even, odd);
    }
    return 1;
  }
#if PCE_CD_MEMORY == 2
  return arcade_block(from, to, n, kind);
#else
  return 0;
#endif
}
