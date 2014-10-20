#include "top.h"

#define PCE_REGION 1 /* 1=PCE, 0=TG16 */
#define PCECD_USE 1 /* 1=No, 0=Yes */

/* TODO:
 * Support Turbo Tap
 * Support 6btn pad
 * PCFX peripherals I guess
 */

#define IOPRT_PAD 0

static u8 ioprt_state;

void ioprt_init(void)
{
  eris_pad_init(IOPRT_PAD);
}
void ioprt_reset(void)
{
  ioprt_state = 0x30;
  ioprt_state |= PCE_REGION << 6;
  ioprt_state |= PCECD_USE << 7;
}

u8 ioprt_io_r(u16 adr)
{
  int simpad;
  u32 val = eris_pad_read(IOPRT_PAD);
  g_io_buf = ioprt_state & 0xF0;
  if(ioprt_state & 2)
    return g_io_buf;

  simpad = (((val >> 8) & 1) << 0) | /* Up */
           (((val >> 9) & 1) << 2) | /* Right */
           (((val >>10) & 1) << 1) | /* Down */
           (((val >>11) & 1) << 3) | /* Left */
           (((val >> 0) & 1) << 4) | /* BtnI */
           (((val >> 1) & 1) << 6) | /* BtnII */
           (((val >> 6) & 1) << 7) | /* Select */
           (((val >> 7) & 1) << 8);  /* Run */
  simpad = ~simpad;

  if(ioprt_state & 1) /* Dirpad */
    g_io_buf |= simpad & 0xF;
  else /* Buttons */
    g_io_buf |= (simpad >> 4) & 0xF;
  return g_io_buf;
}
void ioprt_io_w(u16 adr, u8 dat)
{
  (void)adr;
  ioprt_state &= ~3;
  ioprt_state |= dat & 3;
  g_io_buf = dat;
}
