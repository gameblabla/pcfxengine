#include "top.h"

/*
PCE timer tick rate: /4/1024
PCFX timer tick rate: /15
ratio: 4096 / 15
implemented as << 12, /15

116 for PCE = 31675.733333 for PCFX
*/

#define TIMER_PCE_SHIFT 12
#define TIMER_PCFX_MULDIV 15

static u8 tmr_val;

void tmr_irq_handler(void)
{
  g_cpu.irq_pend |= IRQ_TIMER;
  eris_timer_ack_irq();
}

void tmr_init(void)
{
  irq_set_handler(LVL_TIMER, tmr_irq_handler);
  irq_level_enable(LVL_TIMER);
  eris_timer_init();
}
void tmr_reset(void)
{
  tmr_val = 0;
}

u8 tmr_io_r(u16 adr)
{
  g_io_buf &= 0x80;
  g_io_buf |= (eris_timer_read_counter() * TIMER_PCFX_MULDIV) >> TIMER_PCE_SHIFT;
  return g_io_buf;
}
void tmr_io_w(u16 adr, u8 dat)
{
  if(adr & 1) { /* Enable */
    if(dat & 1) { /* Start */
      eris_timer_start(1);
    }else{ /* Stop */
      eris_timer_stop();
    }
  }else{ /* Value */
    eris_timer_set_period((dat << TIMER_PCE_SHIFT) / TIMER_PCFX_MULDIV);
  }
  g_io_buf = dat;
}
