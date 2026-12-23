#include "top.h"

extern u8 *g_cpurom;
extern size_t g_romsize;

extern u8 g_tmprom[];
extern u8 g_syscard[];
int g_cd_mode;

void rom_load(void)
{
  g_cpurom = g_cd_mode ? g_syscard : g_tmprom;
  g_romsize = g_cd_mode ? g_syscard_size : g_tmprom_size;
}
