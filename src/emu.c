#include "top.h"

#define USING_HES 0

void emu_init(void)
{
#if USING_HES
  hes_load();
#else
  rom_load();
#endif
  mem_init();
  cpu_init();

  vdc_init();
  vce_init();
  psg_init();
  tmr_init();
  ioprt_init();
  intctrl_init();
  ext1_init();
  ext2_init();

  emu_reset();
}

void emu_reset(void)
{
  mem_reset();
  cpu_reset();

  vdc_reset();
  vce_reset();
  psg_reset();
  tmr_reset();
  ioprt_reset();
  intctrl_reset();
  ext1_reset();
  ext2_reset();

#if USING_HES
  hes_set();
#endif
}

void emu_loop(void)
{
  if(g_running)
    cpu_run(50000);
}
