#include "top.h"
#include "cdmem.h"
#include "low.h"

#define EMURAM_SIZE 0x2000

u8 *g_cpurom;
size_t g_romsize;

/* g_cpuram, g_mprmap, g_mpr_write and g_mprmap_val live in low RAM, see low.h. */
#if PCE_CD_MEMORY
/* 192 KiB from the System Card plus 64 KiB from the CD interface. */
static u8 cd_ram[0x40000] __attribute__((aligned(4)));
#endif
/* Keep the byte store path branch-free for read-only banks. */
static u8 g_rom_sink[0x2000];
u8 *g_hw_write[256];
u8 *g_hwmap[0x100]; /* Every 0x2000 */
MmioR8 g_iormap[0x8]; /* Every 0x400 */
MmioW8 g_iowmap[0x8]; /* Every 0x400 */

u8 g_io_buf;

/* The System Card unlocks g_backup RAM with $1807. A read of $1803
 * closes it again, including any MPR already pointing at bank F7. */
u8 g_backup[8192] __attribute__((aligned(4))) =
  {'H','U','B','M',0,0x88,0x10,0x80};
static u8 unmapped[8192] __attribute__((aligned(4)));

void mem_backup_enable(int enabled)
{
  u8 *ptr = enabled ? g_backup : unmapped;
  if(g_hwmap[0xf7] == ptr) return;
  g_hwmap[0xf7] = ptr;
  g_hw_write[0xf7] = enabled ? g_backup : g_rom_sink;
  for(int i=0; i<8; ++i)
    if(g_mprmap_val[i]==0xf7) mem_setmpr(i,0xf7);
}

void mem_init(void)
{
  memset32((void*)LOW_BASE, 0, LOW_END-LOW_BASE);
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
    /* The System Card ends at $40, that of bios.c after two banks. */
    if(g_cd_mode && (i >= 0x40 || (i >= 2 && g_romsize == 0x4000)) && i < 0xF8) {
      ptr = unmapped;
    }else if(i < 0xF8) {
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
  if(g_cd_mode || !g_syscard_size) {
    for(i = 0x68; i < 0x88; ++i)
      g_hw_write[i] = g_hwmap[i] = cd_ram + (i - 0x68) * 0x2000;
  }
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

#if PCE_CD_MEMORY == 2
/* Reserve the first 16 KiB for the KING debug plane. The first
 * 1040 KiB of Arcade memory lives in main RAM, the rest in KRAM.
 * KING takes word addresses with page select in bit 31. */
#define ARCADE_MAIN_SIZE (0x100000 + 0x4000)
static u8 arcade_main[ARCADE_MAIN_SIZE];

static u32 arcade_word(u32 offset)
{
  return ((offset & 0x80000) << 12) | ((offset & 0x7FFFF) >> 1);
}

u8 arcade_ram_read(u32 offset)
{
  offset &= 0x1FFFFF;
  if(offset < ARCADE_MAIN_SIZE)
    return arcade_main[offset];

  int state = irq_disable();
  king_set_kram_read(arcade_word(offset), 0);
  u16 word = king_kram_read();
  irq_restore(state);
  return word >> ((offset & 1) * 8);
}

void arcade_ram_write(u32 offset, u8 value)
{
  offset &= 0x1FFFFF;
  if(offset < ARCADE_MAIN_SIZE) {
    arcade_main[offset] = value;
    return;
  }

  int state = irq_disable();
  u32 addr = arcade_word(offset);
  unsigned shift = (offset & 1) * 8;
  king_set_kram_read(addr, 0);
  u16 word = king_kram_read();
  king_set_kram_write(addr, 0);
  king_kram_write((word & ~(0xFF << shift)) | (value << shift));
  irq_restore(state);
}
#endif
