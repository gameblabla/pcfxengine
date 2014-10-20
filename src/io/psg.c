#include "top.h"

#define SNDBOX_BASE 0x100

void psg_init(void)
{
}
void psg_reset(void)
{
}

u8 psg_io_r(u16 adr)
{
  return g_io_buf;
}
void psg_io_w(u16 adr, u8 dat)
{
  adr &= 0xF;
  adr <<= 1;
  out8(SNDBOX_BASE+adr, dat);
  g_io_buf = dat;
}
