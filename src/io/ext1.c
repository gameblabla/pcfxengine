#include "top.h"

void ext1_init(void)
{
}
void ext1_reset(void)
{
}

u8 ext1_io_r(u16 adr)
{
  (void)adr;
  return 0xFF;
}
void ext1_io_w(u16 adr, u8 dat)
{
  (void)adr;
  (void)dat;
}
