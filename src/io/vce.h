#ifndef FXENG_IO_VCE_H_
#define FXENG_IO_VCE_H_

void vce_init(void);
/* HuC6261 §2.1.3: lines 22..261 display, and one raster read can
 * be indeterminate. Leave time to finish the transfer before line 22. */
static inline int vce_blank_before(unsigned limit)
{
  unsigned status;
  do {
    status = in16(0x300);
  } while(status != in16(0x300));
  unsigned line = (status >> 5) & 511;
  return !(status & 0x8000) && (line == 262 || line < limit);
}

/* Only at startup, before running the guest. */
static inline void vce_wait_blank(void)
{
  while(!vce_blank_before(4)) {}
}

/* Queue all guest colors again */
void vce_refresh(void);
/* Queue a guest color (9 bits) in a TETSU entry */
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
