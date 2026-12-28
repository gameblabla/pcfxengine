#include "top.h"
#include "low.h"
#include "cdmem.h"
#include "save.h"
#include "stop.h"
#include "revision.h"
#include "io/disc.h"

void ui_king_setup(void)
{
	int i;
	u16 microprog[16];
	king_init();

	king_set_bg_prio(KING_BGPRIO_3, KING_BGPRIO_HIDE, KING_BGPRIO_HIDE, KING_BGPRIO_HIDE, 0);
	king_set_bg_mode(KING_BGMODE_4_PAL, 0, 0, 0);
	king_set_kram_pages(0, 0, 0, 0);

	for(i = 0; i < 16; i++) {
		microprog[i] = KING_CODE_NOP;
	}

	microprog[0] = KING_CODE_BG0_CG_0;
	king_disable_microprogram();
	king_write_microprogram(microprog, 0, 16);
	king_enable_microprogram();

	king_set_bat_cg_addr(KING_BG0, 0, 0);
	king_set_bat_cg_addr(KING_BG0SUB, 0, 0);
	king_set_scroll(KING_BG0, 0, 0);
	king_set_bg_size(KING_BG0, KING_BGSIZE_256, KING_BGSIZE_256, KING_BGSIZE_256, KING_BGSIZE_256);

	king_set_kram_read(0, 1);
	king_set_kram_write(0, 1);
	// Clear BG0's RAM
	for(i = 0; i < 0x1E00; i++) {
		king_kram_write(0);
	}
}

static volatile int booting = 1;
static volatile u32 boot_pad;
volatile u32 g_fields;	/* of the PC-FX, for time that goes on without the guest */

/* The pad answers 1500 cycles after it is asked. contrlr_pad_read waits for that, and it was needed twice a frame.
 * So each VBlank takes the answer to the last one and asks again, and a game that wants to know
 * the buttons later in the frame mostly finds the answer there. */
static volatile u8 pad_asked;
static u32 pad_buttons;
#define PAD_WAITS() (pad_asked && (in16(0) & 9) == 1)

static u32 pad_take(void)
{
  if(pad_asked) {
    while(PAD_WAITS()) {}
    pad_buttons = in32(0x40);
    pad_asked = 0;
  }
  return pad_buttons;
}

/* For the guest, see ioprt.S */
u32 pad_now(void)
{
  while(PAD_WAITS()) {}
  u32 psw = irq_disable();
  u32 pad = pad_take();
  irq_restore(psw);
  return pad;
}

/* 7up-A follows the game. Only 7up-B has fixed timing. Its interrupt
 * can still arrive late (e.g. after a disc command), so check TETSU
 * before each bank and leave any remaining bits for the next field. */
static void send_colors(void)
{
  u32 dirty = LOW32(LOW_PAL_DIRTY);
  if(!dirty) return;
  unsigned reg = in16(VCE_BASE) & 31;  /* interrupted between select and data */
  for(unsigned first = 0; dirty; first += 16, dirty >>= 1) {
    if(!(dirty & 1)) continue;
    if(!vce_blank_before(20)) break;
    tetsu_set_palette_n(first, (const u16*)LOW_PAL_YUV + first, 16);
    LOW32(LOW_PAL_DIRTY) &= ~(1u << (first >> 4));
  }
  out16(VCE_BASE, reg);
}

void ui_vdc_irq_handler(void)
{
  in16(0x500);
  ++g_fields;
  u32 pad = pad_take();
  out16(0, 7);
  pad_asked = 1;
  if(booting) boot_pad = pad;
  else {
    if(!ui_debugging()) send_colors();
    ui_update(pad);
    stop_watch(pad);
  }
}

void ui_7upb_setup(void)
{
#if HWTESTS
  irq_set_raw_handler(LVL_7UPB, stop_vblank);	/* calls ui_vdc_irq_handler */
#else
  irq_set_handler(LVL_7UPB, ui_vdc_irq_handler);
#endif
  irq_level_enable(LVL_7UPB);

  /* Clears VRAM. Then only the timing matters, for a VBlank interrupt. */
  vdc_init_5MHz(1);
  for(int reg = VDC_REG_DVSSR; reg >= VDC_REG_CR; --reg) vdc_setreg(1, reg, 0);
  vdc_setreg(1, VDC_REG_HSR, 0x0202);
  vdc_setreg(1, VDC_REG_HDR, 0x041F);
  /* Hardware test B18: VBlank at TETSU line 262, not 21 (B19). */
  vdc_setreg(1, VDC_REG_VPR, 0x1102);
  vdc_setreg(1, VDC_REG_VDR, 0x00EF);
  vdc_setreg(1, VDC_REG_VCR, 2);
  vdc_setreg(1, VDC_REG_CR, VDC_CR_IRQ_VC);
}

void ui_tetsu_set_mode(int bg0disp)
{
  int mode;
  out16(VCE_BASE+0, 0x00);
  mode = in16(VCE_BASE+4);
  if(bg0disp)
    mode |= 1 << 10;
  else
    mode &= ~(1 << 10);
  out16(VCE_BASE+4, mode);
}

void ui_tetsu_set_pal(void)
{
  tetsu_set_palette(KING_PAL_BASE+0, 0x0088);
	tetsu_set_palette(KING_PAL_BASE+1, 0xE088);
	tetsu_set_palette(KING_PAL_BASE+2, 0xE0F0);
	tetsu_set_palette(KING_PAL_BASE+3, 0x602C);
	tetsu_set_palette(KING_PAL_BASE+4, 0x5080);
	tetsu_set_palette(KING_PAL_BASE+5, 0xC422);
	tetsu_set_palette(KING_PAL_BASE+6, 0x9999);
	tetsu_set_palette(KING_PAL_BASE+7, 0x1234);
}

/* The layer with text in the colors of the menu */
void ui_text(void)
{
  ui_king_setup();
  vce_wait_blank();
  ui_tetsu_set_pal();
  tetsu_set_palette(0, 0x18a7);
  tetsu_set_palette(KING_PAL_BASE+2, 0xd0b3);
  tetsu_set_palette(KING_PAL_BASE+3, 0x8988);
  ui_tetsu_set_mode(1);
}

void ui_tetsu_setup(void)
{
  ui_tetsu_set_mode(0);
}

static u16 ink = 1;

void printch(u32 sjis, u32 kram, int tall)
{
	u16 px;
	int x, y;
	u8* glyph = romfont_get(sjis, tall ? ROMFONT_ANK_8x16 : ROMFONT_ANK_8x8);
	for(y = 0; y < (tall ? 16 : 8); y++) {
		px = 0;
		for(x = 0; x < 8; x++) {
			if((glyph[y] >> x) & 1) {
				px |= ink << (x << 1);
			}
		}
		king_set_kram_write(kram + (y << 5), 1);
		king_kram_write(px);
	}
}
void printstr(char* str, int x, int y, int tall)
{
	int i;
	u32 kram = x + (y << 5);
	int len = strlen8(str);
	for(i = 0; i < len; i++) {
		printch(str[i], kram + i, tall);
	}
}
#if DEBUGGER
void printhex(u32 v, int bytes, int x, int y, int tall)
{
	int i;
  u32 c;
	u32 kram = x + (y << 5);
	for(i = 0; i < bytes; i++) {
    c = (v >> ((bytes-i-1) << 2)) & 0xF;
    if(c < 10) {
      c = '0' + c;
    }else{
      c = 'A' + c - 10;
    }
		printch(c, kram + i, tall);
	}
}

#endif

void ui_setup(void);
/* Setup KING and stuff so we can overlay things.
 * Also setup a 7up vsync interrupt so that we can update consistently without
 * breaking the emu loop.
 */
void ui_init(void)
{
  booting = 1;	/* initialized data is not loaded again after a game */
  ink = 1;
  contrlr_pad_init(0);
  stop_init();
  /* Setup KING */
  ui_king_setup();
  /* Setup VCE */
  ui_tetsu_setup();
  /* Setup 7up-B */
  ui_7upb_setup();

  ui_setup();
}

static u32 ui_oldpad;
volatile u8 g_menu;
#if DEBUGGER
static u32 ui_dbgdisp;

int ui_debugging(void) { return ui_dbgdisp != 0; }

#endif

void ui_setup(void)
{
#if DEBUGGER
  printstr("DEM DEBUGGINZ", 9,0x10, 1);
  ui_dbgdisp = 0;
#endif
  ui_oldpad = 0;
  g_running = 1;
}

#if DEBUGGER

/* Debugger controls:
 *
 * 5+1: Run one instruction
 * 5+2: Run to break addr
 * 5+3: Run while held
 * 6+1: Save IMSK
 * 6+2: Restore IMSK
 * 6+3: Mask IRQ1
 * 6+4: Mask TIQ
 * 6+5: Unmask all
 * Run+Sel: Reset
 *
 */

// ISSUE in E340
 
static u8 saved_imsk;

void ui_dbg_ctrl(u32 pad, u32 paddown, u32 padup)
{
  if(pad & (1<<4)) {
    if(paddown & (1<<0)) {
      cpu_run_once();
    }
    if(paddown & (1<<1)) {
      while(g_cpu.pc != 0xE340)
        cpu_run_once();
    }
    if(pad & (1<<2)) {
      cpu_run_once();
    }
  }
  if(pad & (1<<5)) {
    if(paddown & (1<<0)) {
      saved_imsk = g_cpu.irq_mask;
    }
    if(paddown & (1<<1)) {
      g_cpu.irq_mask = saved_imsk;
    }
    if(paddown & (1<<2)) {
      g_cpu.irq_mask |= 2;
    }
    if(paddown & (1<<3)) {
      g_cpu.irq_mask |= 4;
    }
    if(paddown & (1<<4)) {
      g_cpu.irq_mask &= 1;
    }
  }
  if((pad & (3 << 6)) == (3 << 6))
    emu_reset();
}

#define DBGREG_XOFF 1
#define DBGREG_XSHF 3
#define DBGREG_YOFF 0x20
#define DBGREG_YSHF 3
#define DBGREG_VXOFF 5

typedef struct {
  u32 x, y;
  char* name;
  void* ptr;
  int size;
} DbgInfo;

static DbgInfo dbginfo[] = {
  { .x = 0, .y = 0, .name = "   A", .ptr = &g_cpu.a, .size = 2 },
  { .x = 0, .y = 1, .name = "   X", .ptr = &g_cpu.x, .size = 2 },
  { .x = 0, .y = 2, .name = "   Y", .ptr = &g_cpu.y, .size = 2 },
  { .x = 0, .y = 3, .name = "   P", .ptr = &g_cpu.p, .size = 2 },
  { .x = 0, .y = 4, .name = "   S", .ptr = &g_cpu.s, .size = 2 },
  { .x = 0, .y = 5, .name = "  PC", .ptr = &g_cpu.pc, .size = 4 },
  { .x = 0, .y = 6, .name = "IPND", .ptr = &g_cpu.irq_pend, .size = 1 },
  { .x = 0, .y = 7, .name = "IMSK", .ptr = &g_cpu.irq_mask, .size = 1 },
  { .x = 0, .y = 8, .name = " SPD", .ptr = &g_cpu.speed, .size = 1 },
  { 0,0,NULL,NULL,0 },
};
void ui_dbg_update(void)
{
  u32 val = 0;
  DbgInfo *ptr;
  for(ptr = dbginfo; ptr->ptr != NULL; ptr++) {
    switch(ptr->size) {
      case 1: case 2: val = *((u8*)ptr->ptr); break;
      case 3: case 4: val = *((u16*)ptr->ptr); break;
      case 5: case 6: case 7: case 8: val = *((u32*)ptr->ptr); break;
    }
    printstr(ptr->name, DBGREG_XOFF + (ptr->x << DBGREG_XSHF),
                        DBGREG_YOFF + (ptr->y << DBGREG_YSHF), 0);
    printhex(val, ptr->size,
                  DBGREG_VXOFF + DBGREG_XOFF + (ptr->x << DBGREG_XSHF),
                  DBGREG_YOFF + (ptr->y << DBGREG_YSHF), 0);
  }
}

void ui_update(u32 pad)
{
  u32 paddown = (ui_oldpad ^ pad) & pad;
  u32 padup = (ui_oldpad ^ pad) & ui_oldpad;

  /* Mode 2 shows debug display. mode 1 implies mode 2 */
  u32 dbgdisp = pad & ((1 << 12) | (1 << 14));

  /* Mode 1 switch enables debug controls and pauses emulation */
  if(pad & (1 << 12)) { /* is on */
    g_running = 0;
  }else {
    g_running = 1;
  }

  if(pad & (1 << 12)) {
    ui_dbg_ctrl(pad, paddown, padup);
  }

  if(!ui_dbgdisp && dbgdisp) { /* turn on */
    if(!vce_blank_before(18)) return;
    backdrop_off();
    ui_tetsu_set_mode(1);
    ui_tetsu_set_pal();
  }else if(ui_dbgdisp && !dbgdisp) { /* turn off */
    ui_tetsu_set_mode(0);
    vce_refresh();	/* the text used some of its entries */
  }

  if(dbgdisp) {
    ui_dbg_update();
  }
  ui_dbgdisp = dbgdisp;
  ui_oldpad = pad;
}
#else
/* Moving one of the two MODE switches of the pad leads back to the menu. Where they are does not matter, and
 * a contact that bounces does not count. */
#define MODE_SWITCHES (1 << 12 | 1 << 14)
void ui_update(u32 pad)
{
#if CD_GAMES
  static u8 fields;
  u32 now = pad & MODE_SWITCHES;
  if(!ui_oldpad) ui_oldpad = now | 1;
  if((ui_oldpad ^ 1) == now) fields = 0;
  else if(++fields == 4) {
    g_menu = 1;
    g_running = 0;
  }
#endif
}
#endif

static void clear_menu(void)
{
  king_set_kram_write(0, 1);
  for(int i = 0; i < 32 * 240; ++i)
    king_kram_write(0);
}

#if CD_GAMES
#if DISC_PART == 1
#define SET_CARD(card) g_card = card
#else
#define SET_CARD(card)
#endif
static const struct { char *name; u8 cd, card; } items[] = {
#if CD_OR_HUCARD
  {"HuCard", 0, 0},
#endif
#if DISC_PART == 1
  {"CD-ROM2 (all games)", 1, CARD_ASK}, {"Without Arcade Card", 1, CARD_NONE}, {"With Arcade Card", 1, CARD_USE},
#else
  {PCE_CD_MEMORY == 2 ? "Arcade CD-ROM2" : "CD-ROM2 / Super CD", 1, 0},
#endif
};
/* Below the games */
enum { SPEED = sizeof(items) / sizeof(items[0]), SAVE_TO, BOOT_DISC, TESTS = BOOT_DISC };
#define ENTRIES (int)(BOOT_DISC + (DISC_PART == 2 || (HWTESTS && DISC_PART == 1 && !again)))
/* The Arcade Card took the memory of the HuCard. */
#define FIRST(again) (CD_OR_HUCARD && PCE_CD_MEMORY == 2 && (again))

enum { BUTTON_I = 1, BUTTON_II = 2, UP = 0x100, RIGHT = 0x200, DOWN = 0x400, LEFT = 0x800 };
static u32 buttons(void)
{
  static u32 old = ~0u;
  u32 pad = boot_pad, down = pad & ~old;
  old = pad;
  return down;
}

static u32 wait_button(u32 which)
{
  u32 down;
  while(!((down = buttons()) & which)) {}
  return down;
}

static void title(void)
{
  clear_menu();
  ink = 2;
  printstr("P C   E N G I N E", 7, 36, 1);
  ink = 3;
  printstr("------------------------", 4, 59, 0);
  printstr("By gameblabla", 9, 216, 0);
  printstr(REVISION, 4, 225, 0);
}

#define ROW(i) (72 + (i) * 20)
static void entry(int i, int at, char *text)
{
  if(i == at) {
    ink = 2;
    printstr(">", 5, ROW(i), 1);
  }
  ink = i == at ? 1 : 3;
  printstr(text, 7, ROW(i), 1);
}

static void help(char *text)
{
  ink = 1;
  printstr(text, 4, 204, 0);
}

static void print_free(int bytes, int x, int y)
{
  static char text[] = "    K free";
  int k = bytes >> 10, i = 4;
  text[0] = text[1] = text[2] = ' ';
  do text[--i] = '0' + k % 10; while((k /= 10) && i);
  printstr(text, x, y, 1);
}

/* Where to save. This is asked when the console starts, and by the menu later on. */
static void ask_place(int first)
{
  static char *const names[] = {"Internal", "FX-BMP", "Nowhere"};
  int state[2], free[2], at = LOW8(LOW_SAVE_TO) - 1;
  for(int i = 0; i < 2; ++i) state[i] = save_look(i + 1, &free[i]);
  /* Where there are saves already, else where there is room */
  if(first)
    at = state[0] == PLACE_USED ? 0 : state[1] == PLACE_USED ? 1 : state[0] == PLACE_FREE ? 0 : state[1] == PLACE_FREE ? 1 : 2;
  else if(at < 0) at = 2;
  for(;;) {
    title();
    ink = 1;
    printstr("Keep saves of CD games in:", 3, 72, 1);
    for(int i = 0; i < 3; ++i) {
      entry(i + 1, at + 1, names[i]);
      if(i == 2) break;
      if(state[i] == PLACE_MISSING) printstr("not found", 17, ROW(i + 1), 1);
      else if(state[i] == PLACE_UNFORMATTED) printstr("not formatted", 17, ROW(i + 1), 1);
      else if(state[i] == PLACE_USED) printstr(" has saves", 17, ROW(i + 1), 1);
      else print_free(free[i], 17, ROW(i + 1));
    }
    ink = 2;
    if(at < 2 && state[at] == PLACE_FULL) printstr("Not enough free space.", 4, 158, 1);
    if(at == 2 || state[at] < PLACE_FREE) printstr("Saves end with the power.", 4, 176, 1);
    help("Up/Down  Move   I  Select");
    u32 down = wait_button(UP | DOWN | BUTTON_I);
    if(down & BUTTON_I) break;
    at = (at + (down & DOWN ? 1 : 2)) % 3;
  }
  LOW8(LOW_SAVE_TO) = at < 2 ? at + 1 : SAVE_NOWHERE;
}

/* Waits for the disc. 0: the user went back. */
static int ask_disc(char *one, char *two)
{
  title();
  ink = 1;
  printstr(one, 5, 88, 1);
  printstr(two, 5, 108, 1);
  printstr("I  Start     II  Back", 5, 174, 0);
  return wait_button(BUTTON_I | BUTTON_II) & BUTTON_I;
}

#if HWTESTS && DISC_PART == 1
/* Put the hardware tests in place of the second program and start them. They end with a reset. */
static void tests(void)
{
  title();
  ink = 1;
  printstr("Loading the tests...", 5, 88, 1);
  disc_free_bus();
  disc_start(HWTEST_LBA, HWTEST_SECTORS);
  if(disc_wait() > 0) {
    disc_copy((u8*)KEPT, 0, HWTEST_SECTORS);
    if(((volatile u32*)KEPT)[1] == HWTEST_MAGIC) {
      irq_disable();
      cache_clear(0, 128);
      ((void (*)(void))KEPT)();
    }
  }
  printstr("They are not on this disc.", 3, 108, 1);
  help("I  Back");
  wait_button(BUTTON_I);
}
#endif

static int menu(int again)
{
  static char *const places[] = {"Saves: nowhere", "Saves: internal", "Saves: FX-BMP"};
  int at = FIRST(again);
  if(!again) ask_place(1);
  for(;;) {
    title();
    for(int i = FIRST(again); i < SPEED; ++i) entry(i, at, items[i].name);
    entry(SPEED, at, LOW8(LOW_CD_1X) ? "CD speed: 1X original" : "CD speed: 2X fast");
    entry(SAVE_TO, at, places[LOW8(LOW_SAVE_TO)]);
    if(ENTRIES > BOOT_DISC) entry(BOOT_DISC, at, DISC_PART == 2 ? "Back to the boot disc" : "Hardware tests");
    help(at == SPEED || at == SAVE_TO ? "Up/Down  Move   I  Change" : "Up/Down  Move   I  Select");
    u32 down = wait_button(at == SPEED ? UP | DOWN | LEFT | RIGHT | BUTTON_I : UP | DOWN | BUTTON_I);
    if(down & (UP | DOWN)) {
      at += down & DOWN ? 1 : -1;
      if(at == ENTRIES) at = FIRST(again);
      if(at < FIRST(again)) at = ENTRIES - 1;
    } else if(at == SPEED) LOW8(LOW_CD_1X) ^= 1;
    else if(at == SAVE_TO) ask_place(0);
#if HWTESTS && DISC_PART == 1
    else if(at == TESTS) {
      /* The next menu would go on with the program that this replaced. */
      tests();
      irq_disable();
      ((void (*)(void))0xFFFFFFF0)();
    }
#endif
    else if(at == BOOT_DISC) {
      /* The program that is better for other games is only there. */
      if(ask_disc("Insert the boot disc.", "The console restarts.")) {
        irq_disable();
        ((void (*)(void))0xFFFFFFF0)();
      }
    } else if(!items[at].cd || (again ? ask_disc("Insert a", "PC Engine CD-ROM2.")
                                      : ask_disc("Swap the boot disc for", "a PC Engine CD-ROM2."))) return at;
  }
}
#endif

/* The program for the Arcade Card has no menu if a game asked for it: the disc is in the drive already. */
void ui_boot(int again)
{
#if CD_GAMES
  if(DISC_PART != 2 || again) {
    ui_text();
    int item = menu(again);
    while(boot_pad & 1) {}
#if CD_OR_HUCARD
    g_cd_mode = items[item].cd;
#endif
    SET_CARD(items[item].card);
    ui_tetsu_set_mode(0);
    clear_menu();
    ui_setup();
  }
  vce_wait_blank();
  tetsu_set_palette(0, 0x0088);
#endif
  LOW32(LOW_PAL_DIRTY) = 0;
  booting = 0;
}
