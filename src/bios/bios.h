#ifndef FXENG_BIOS_H_
#define FXENG_BIOS_H_

#if BIOS_HLE
/* An opcode without a function on the HuC6280, which calls bios_trap from bank 0 in
 * CD mode. The number of the call follows. */
#define BIOS_OPCODE 0xFC
#define BIOS_CD_STAT 9
#define BIOS_STAT_CYCLES 20

/* Put the calls into bank 0. card: the rest of the System Card is there. */
void bios_install(u8 *bank, int card);
void bios_trap(void);

/* trap.S: access through the guest's memory map, with the countdown where the I/O
 * handlers expect it. C code must not call the ones in mem.h for I/O. */
u32 bios_r8(u32 physical);
void bios_w8(u32 physical, u32 data);
void bios_store(u32 adr, u32 data);
void bios_setmpr(u32 page, u32 bank);

/* psg.c, the sound driver */
u8 psg_call(int n, u8 al, u8 ah);
u32 psg_step(void);

/* cdrom.c */
void cd_command(const u8 *c, int n);
u32 cd_data(const u8 **from);
void cd_take(u32 n);
int cd_end(void);
u32 cd_writable(u32 to, u32 n, u8 **host);
u32 adpcm_get(u8 *to, u32 n);
void adpcm_put(const u8 *from, u32 n);
extern u32 cd_cycles;
#endif

#endif
