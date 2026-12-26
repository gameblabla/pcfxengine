#ifndef FXENG_BIOS_H_
#define FXENG_BIOS_H_

#include "cdmem.h"

#if CD_GAMES
/* An opcode without a function on the HuC6280, which calls bios_trap from bank 0 in
 * CD mode. The number of the call follows. */
#define BIOS_OPCODE 0xFC
#define BIOS_CD_STAT 9
#define BIOS_STAT_CYCLES 20

/* Bank 0 of the guest, and bank 1 as well */
extern u8 bios_bank[0x2000];
void bios_install(void);
void bios_trap(void);

/* trap.S: access through the guest's memory map, with the countdown where the I/O
 * handlers expect it. C code must not call the ones in mem.h for I/O. */
u32 bios_r8(u32 physical);
void bios_w8(u32 physical, u32 data);
u32 bios_io_r(u32 reg);	/* the same for $0000-$1FFF of the I/O bank */
void bios_io_w(u32 reg, u32 data);
u32 bios_status(u32 zero);	/* of the VDC */
u32 bios_pads(void);	/* directions, then buttons in the lower half, active low */
void bios_vdc_w(u32 reg, u32 value);	/* leaves the register selected */
void bios_store(u32 adr, u32 data);
void bios_setmpr(u32 page, u32 bank);

/* psg.c, the sound driver */
u8 psg_call(int n, u8 al, u8 ah);
u32 psg_step(void);

/* cdrom.c */
u8 *cd_borrow(void);
void cd_stop(void);
void cd_command(const u8 *c, int n);
u32 cd_data(const u8 **from);
void cd_take(u32 n);
int cd_end(void);
int cd_waiting(void);
int cd_busy(void);
void cd_finish_command(void);
u32 adpcm_get(u8 *to, u32 n);
void adpcm_put(const u8 *from, u32 n);
extern u32 cd_cycles;
#endif

/* cdrom.c, also in test builds with a HuCard */
#if PCE_CD_MEMORY == 2
/* Sapphire gains nothing from a look at the new bytes, and is slower if the code behind it moves. */
u32 cd_writable(u32 to, u32 n, u8 **host);
#define cd_writable(to, from, n, host) cd_writable(to, n, host)
#else
u32 cd_writable(u32 to, const u8 *from, u32 n, u8 **host);
#endif

#endif
