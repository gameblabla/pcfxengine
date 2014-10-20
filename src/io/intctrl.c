#include "top.h"

void intctrl_init(void)
{
}
void intctrl_reset(void)
{
  g_cpu.irq_mask = IRQ_TIMER|IRQ_IRQ1|IRQ_IRQ2;
  g_cpu.irq_pend = 0;
}

u8 intctrl_io_r(u16 adr)
{
  if(adr & 2) {
    g_io_buf &= 0xF8;
    if(adr & 1) { /* Pending */
      g_io_buf |= g_cpu.irq_pend;
    }else{ /* Enables */
      g_io_buf |= g_cpu.irq_mask;
    }
  }
  return g_io_buf;
}
void intctrl_io_w(u16 adr, u8 dat)
{
  if(adr & 2) {
    if(adr & 1) { /* Acknowledge */
      /* Any value clears the timer IRQ */
      g_cpu.irq_pend &= ~(IRQ_TIMER);
    }else{ /* Enables */
      g_cpu.irq_mask &= ~(IRQ_TIMER|IRQ_IRQ1|IRQ_IRQ2);
      g_cpu.irq_mask |= dat & (IRQ_TIMER|IRQ_IRQ1|IRQ_IRQ2);
    }
  }
  g_io_buf = dat;
}
