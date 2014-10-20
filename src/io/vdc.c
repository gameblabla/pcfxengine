#include "top.h"

#define LVL_7UPEMU LVL_7UPA
#define VDC_BASE 0x400

static u8 vdc_flags;
static u16 vdc_regbuf[0x20];
static u8 vdc_reg;
static u16 vdc_rdbuf;

void vdc_irq_handler(void)
{
  g_cpu.irq_pend |= IRQ_IRQ1;
  vdc_flags = in16(VDC_BASE) & 0x3F;
}
void vdc_init(void)
{
  irq_set_handler(LVL_7UPEMU, vdc_irq_handler);
  irq_level_enable(LVL_7UPEMU);
}
void vdc_reset(void)
{
  vdc_flags = 0;
  vdc_reg = 0;
  vdc_rdbuf = 0xFFFF;
}

u8 vdc_get_status(void)
{
  int flg = in16(VDC_BASE);
  int nflg;
  nflg = (flg & 0xC0) | (vdc_flags & 0x3F);
  vdc_flags = flg & 0x3F;
  g_cpu.irq_pend &= ~IRQ_IRQ1;
  return nflg;
}

u8 vdc_io_r(u16 adr)
{
  switch(adr & 3) {
    case 0:
      return vdc_get_status();
    case 1:
      return 0;
    case 2:
      if(vdc_reg == 2)
        return vdc_rdbuf & 0xFF;
      return in16(VDC_BASE+4) & 0xFF;
    case 3:
      if(vdc_reg == 2) {
        u8 ret = vdc_rdbuf >> 8;
        vdc_rdbuf = in16(VDC_BASE+4);
        return ret;
      }
      return in16(VDC_BASE+4) >> 8;
  }
  return 0;
}
void vdc_io_w(u16 adr, u8 dat)
{
  switch(adr & 3) {
    case 0:
      out16(VDC_BASE, dat);
      vdc_reg = dat;
      break;
    case 2:
      vdc_regbuf[vdc_reg] &= ~0xFF;
      vdc_regbuf[vdc_reg] |= dat;
      if(vdc_reg != 2)
        out16(VDC_BASE+4, vdc_regbuf[vdc_reg]);
      break;
    case 3:
      vdc_regbuf[vdc_reg] &= ~(0xFF << 8);
      vdc_regbuf[vdc_reg] |= dat << 8;
      out16(VDC_BASE+4, vdc_regbuf[vdc_reg]);
      if(vdc_reg == 1) {
        out16(VDC_BASE, 2);
        vdc_rdbuf = in16(VDC_BASE+4);
        out16(VDC_BASE, vdc_reg);
      }
      break;
  }
}
