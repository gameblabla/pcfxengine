#include "top.h"

extern u8 *g_cpurom;
extern size_t g_romsize;

extern u8 g_tmprom[];
#if CD_OR_HUCARD
int g_cd_mode;
#endif

void rom_load(void)
{
#if CD_GAMES
  if(g_cd_mode) {
    bios_install();
    return;
  }
#endif
  g_cpurom = g_tmprom;
  g_romsize = g_tmprom_size;
}
