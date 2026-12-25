/* Border color. A PC Engine shows color 0 behind the picture and color 256
 * around it. The TETSU has one color for both, entry 0. Where games shrink the
 * picture and use different colors, entry 0 becomes the border and KING BG0
 * fills the area of the picture with color 0, behind the 7up. */
#include "top.h"
#include "low.h"

/* First color of a sprite palette, which the 7up never shows. BG0 gets it as
 * pixel 2. vce.S leaves this and entry 0 alone while LOW_BACKDROP is set. */
#define FILL_ENTRY 0x110
#define FILL_PIXELS 0xAAAA
#define FILL_KRAM 0x2000	/* after the text of ui.c */
#define FILL_CG (FILL_KRAM >> 10)

/* 7up timing of a picture that starts in the corner of KING's */
#define FIRST_LINE 22
#define FIRST_CHAR 2

static int inside_now, border_now;
static u32 area_now;

void backdrop_off(void)
{
  if(!LOW8(LOW_BACKDROP)) return;
  LOW8(LOW_BACKDROP) = 0;
  ui_tetsu_set_mode(0);
  eris_tetsu_set_priorities(0, 0, 1, 2, 3, 4, 5);
  eris_tetsu_set_king_palette(KING_PAL_BASE, KING_PAL_BASE, KING_PAL_BASE, KING_PAL_BASE);
  eris_king_set_bat_cg_addr(KING_BG0, 0, 0);
  vce_show(0, vce_palcache[0]);
  vce_show(FILL_ENTRY, vce_palcache[FILL_ENTRY]);
}

static void fill(int x0, int y0, int x1, int y1)
{
  eris_king_set_kram_write(FILL_KRAM, 1);
  for(int y = 0; y < 240; ++y)
    for(int x = 0; x < 32; ++x)
      eris_king_kram_write(x >= x0 && x < x1 && y >= y0 && y < y1 ? FILL_PIXELS : 0);
}

/* Once per guest frame */
void backdrop_update(void)
{
  int inside = vce_palcache[0] & 0x1FF, border = vce_palcache[256] & 0x1FF;
  int x0 = (vdc_regbuf[10] >> 8 & 0x7F) - FIRST_CHAR, x1 = x0 + (vdc_regbuf[11] & 0x7F) + 1;
  int y0 = (vdc_regbuf[12] & 0x1F) + 1 + (vdc_regbuf[12] >> 8) + 2 - FIRST_LINE;
  int y1 = y0 + (vdc_regbuf[13] & 0x1FF) + 1;
  if(ui_debugging()) return;
  /* An ordinary picture hides the border of most screens. KING has no pixels
   * for the higher dot clocks. */
  if(inside == border || (x1 - x0 > 29 && y1 - y0 > 200) || (vce_mode() & 8)) {
    backdrop_off();
    return;
  }
  if(x0 < 0) x0 = 0;
  if(y0 < 0) y0 = 0;
  if(x1 > 32) x1 = 32;
  if(y1 > 240) y1 = 240;
  u32 area = 1u << 31 | x0 << 24 | x1 << 16 | y0 << 8 | y1;
  if(area != area_now) {
    area_now = area;
    fill(x0, y0, x1, y1);
  }
  int on = LOW8(LOW_BACKDROP);
  LOW8(LOW_BACKDROP) = 1;
  if(!on || inside != inside_now) vce_show(FILL_ENTRY, inside);
  if(!on) {
    eris_tetsu_set_king_palette(FILL_ENTRY - 2, FILL_ENTRY - 2, FILL_ENTRY - 2, FILL_ENTRY - 2);
    eris_king_set_bat_cg_addr(KING_BG0, 0, FILL_CG);
    eris_tetsu_set_priorities(1, 1, 0, 2, 3, 4, 5);
    ui_tetsu_set_mode(1);
  }
  if(!on || border != border_now) vce_show(0, border);
  inside_now = inside;
  border_now = border;
}
