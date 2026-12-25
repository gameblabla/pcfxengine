#ifndef FXENG_UI_H_
#define FXENG_UI_H_

void ui_boot(void);
void ui_init(void);
void ui_tetsu_set_mode(int bg0disp);
int ui_debugging(void);
void ui_update(void);
extern volatile u32 g_fields;

#endif
