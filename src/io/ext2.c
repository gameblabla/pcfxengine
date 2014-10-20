#include "top.h"

void ext2_init(void)
{
}
void ext2_reset(void)
{
}

u8 ext2_io_r(u16 adr)
{
  (void)adr;
  return 0xFF;
}
void ext2_io_w(u16 adr, u8 dat)
{
  (void)adr;
  (void)dat;
}
