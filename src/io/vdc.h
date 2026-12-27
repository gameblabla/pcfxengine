#ifndef FXENG_IO_VDC_H_
#define FXENG_IO_VDC_H_

void vdc_init(void);
void vdc_reset(void);

u8 vdc_io_r(u16 adr);
u8 vdc_io_r_wait(u16 adr);	/* for the interpreter, see late.S */
void vdc_io_w(u16 adr, u8 dat);

/* vdcline.c */
void vdc_line_reset(void);
void vdc_frame_start(void);
void vdc_frame_end(void);
extern int vdc_line_hold;
void vdc_line_release(void);
int vdc_line_write(int reg, s32 left, s32 late, u32 from);
void vdc_dma_event(s32 elapsed);
int vdc_contact_read(s32 left, u32 from);
int vdc_line_rows(int line, int n, const u8 *table, int high);
int vdc_line_run(s32 elapsed, int rcr, int want, const u8 *table, volatile u8 *index, int size, int base);

#include "low.h"
#define vdc_flags (*(volatile u8*)LOW_VDC)
#define vdc_regbuf (*(u16 (*)[32])(LOW_VDC + 4))
#define vdc_vblank_enabled() (vdc_regbuf[5] & 8)

#endif
