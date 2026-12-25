#include "top.h"
#include "cdmem.h"
#include "low.h"
#include "save.h"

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

#if CD_GAMES
/* A MODE switch was moved: start over, with the menu. The startup code clears all other memory, only the settings
 * and the backup RAM stay. This also works for the second program, while the first is no longer there. */
void menu_return(void)
{
  if(g_cd_mode) {
    save_now();
    cd_stop();
  }
  backdrop_off();
  irq_disable();
  vdc_setreg(0, VDC_REG_CR, 0);
  emu_reset();
  LOW32(LOW_AGAIN) = AGAIN;
  ((void (*)(void))0x8000)();
}
#endif

int main(int argc, char *argv[])
{
  int i, again = LOW32(LOW_AGAIN) == AGAIN;
  LOW32(LOW_AGAIN) = 0;
  if(!again && DISC_PART != 2) LOW32(LOW_KEEP) = 0;
  *(volatile u16*)LOW_KEEP = 1;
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
  ui_boot(again);
#if DISC_PART == 1
  if(g_cd_mode && g_card == CARD_USE) card_start(0);
#endif
#if CD_GAMES
  if(g_cd_mode) save_load();
#endif
  emu_init();

  emu_run();
  return 0;
}
