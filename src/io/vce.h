#ifndef FXENG_IO_VCE_H_
#define FXENG_IO_VCE_H_

void vce_init(void);
/* Show all guest colors again */
void vce_refresh(void);
/* Show a guest color (9 bits) in a TETSU entry */
void vce_show(u32 entry, u32 color);
static inline int vce_mode(void)
{
  out16(0x300, 0);
  return in16(0x304);
}
extern u16 vce_palcache[512];
/* n bytes, an even number and not 0, to the data port. C code may only call this while LOW_RUN is
 * clear, as in the calls of the BIOS: an interrupt may change r20 meanwhile. */
int vce_tia(const u8 *from, u32 unused, u32 n);
/* Border color, see backdrop.c */
void backdrop_update(void);
void backdrop_off(void);
void vce_reset(void);

u8 vce_io_r(u16 adr);
void vce_io_w(u16 adr, u8 dat);

#endif
