#ifndef FXENG_UI_H_
#define FXENG_UI_H_

void ui_boot(int again);	/* again: back from a game */
void ui_init(void);
void ui_tetsu_set_mode(int bg0disp);
#if DEBUGGER
int ui_debugging(void);
#else
#define ui_debugging() 0
#endif
void ui_update(u32 pad);
u32 pad_now(void);
extern volatile u8 g_menu;	/* the user wants the menu */
extern volatile u32 g_fields;

#endif
