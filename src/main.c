#include "top.h"
#include "cdmem.h"

int g_running;

#if DISC_PART == 1
u8 g_card;

/* The game wants an Arcade Card: go on with the program that has one, which boots the disc in the
 * drive once more. running: the guest was already, so silence what it may have started. */
void card_start(int running)
{
  irq_disable();
  if(running) emu_reset();
  ((void (*)(void))KEPT)();
}
#endif

int main(int argc, char *argv[])
{
  int i;
  /* Mask off all the IRQs then let the CPU manage interrupts */
  irq_set_mask(0xFF);
  irq_enable();

  /* Basic setup for the VCE */
	tetsu_init();
	tetsu_set_priorities(0, 0, 1, 2, 3, 4, 5);
	tetsu_set_king_palette(KING_PAL_BASE,KING_PAL_BASE,KING_PAL_BASE,KING_PAL_BASE);
  /* Set the 7up palettes */
  out16(VCE_BASE+0, 0x04);
  out16(VCE_BASE+4, 0x8000);


  for(i = 0; i < KING_PAL_BASE; i++)
    tetsu_set_palette(i, (i << 12) ^ (i << 8) ^ (i << 1) ^ (i << 4) ^ (i >> 3));

  g_running = 1;

  ui_init();
  ui_boot();
#if DISC_PART == 1
  if(g_cd_mode && g_card == CARD_USE) card_start(0);
#endif
  emu_init();

  emu_run();
  return 0;
}
