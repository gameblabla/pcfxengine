#ifndef FXENG_MEM_H_
#define FXENG_MEM_H_
#include "low.h"

typedef u8 (*MmioR8)(u16 adr);
typedef void (*MmioW8)(u16 adr, u8 dat);

void mem_backup_enable(int enabled);
void mem_init(void);
void mem_reset(void);

/* The assembly returns bytes as ld.b loads them, with the sign in the upper
 * bits. clang expects a function returning u8 to have cleared those, unlike
 * GCC, so C code has to go through these. */
#define MEM_BYTE_FN(name, arg) \
  u32 name##_raw(arg); \
  static inline u8 name(arg a) { return (u8)name##_raw(a); }
MEM_BYTE_FN(mem_fetch8, u16)
MEM_BYTE_FN(mem_r8, u16)
MEM_BYTE_FN(mem_r8_hw, u32)
void mem_w8(u16 adr, u8 dat);
void mem_w8_hw(u32 adr, u8 dat);

void mem_setmpr(int mpr, int bank);
MEM_BYTE_FN(mem_getmpr, int)

extern u8 g_io_buf;
extern u8 g_backup_touched;	/* it was open, or the BIOS wrote there, see save_poll */
/* What a PC Engine has of it. The recording of the card for tests/bios.py had all 8 KiB. */
#ifndef BACKUP_SIZE
#define BACKUP_SIZE 2048
#endif
extern u8 g_backup[BACKUP_SIZE + 8192]; /* Bank F7, then what other banks without memory read */
/* What is in low RAM (low.h) has its address in the program: the compiler needs one instruction to get
 * there, not two, as it would with a symbol. Assembly has symbols for them. */
#define g_cpuram (*(u8 (*)[0x2000])LOW_CPURAM) /* Bank F8 */

extern u8 *g_hwmap[0x100]; /* Every 0x2000 */
#define g_mprmap (*(u8 *(*)[8])LOW_MPRMAP) /* Every 0x2000 */
#define g_mpr_write (*(u8 *(*)[8])LOW_MPRWRITE)
#define g_mprmap_val (*(u8 (*)[8])LOW_MPRVAL) /* Every 0x2000 */
extern MmioR8 g_iormap[0x8]; /* Every 0x400 */
extern MmioW8 g_iowmap[0x8]; /* Every 0x400 */

/* Ascending, see copy.S */
void copy_up(u8 *to, const u8 *from, u32 n);
/* n is a multiple of 4 */
void fill32(void *to, u32 value, u32 n);
/* n bytes to the data port of the VDC. Both are even, and n is not 0. */
void to_vram(const u8 *from, u32 n);

#endif
