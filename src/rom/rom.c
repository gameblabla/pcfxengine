#include "top.h"

extern u8 *g_cpurom;
extern size_t g_romsize;

extern u8 g_tmprom[];
extern u8 g_syscard[];
int g_cd_mode;

void rom_load(void)
{
#if BIOS_HLE
  if(g_cd_mode) bios_install(g_syscard, g_syscard_size > 0x4000);
#endif
  g_cpurom = g_cd_mode ? g_syscard : g_tmprom;
  g_romsize = g_cd_mode ? g_syscard_size : g_tmprom_size;
}
