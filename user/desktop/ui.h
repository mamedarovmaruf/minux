#ifndef DESKTOP_UI_H
#define DESKTOP_UI_H

#include <stdint.h>
#include "syscall.h"

/* assets/desktop-labels.txt */
enum label {
    MINUX, DESKTOP, MOS, SETTINGS, ACCENT, DESCRIPTION, RESTART, POWEROFF,
    ASK_RESTART, ASK_OFF, CANCEL, NO_POWER, NO_MOS, MINO,
    WALLPAPERS, GREMLIN, PLANET, NEON, CLOUDS, UNSAVED, LABEL_COUNT
};

struct rect { int x, y, w, h; };
typedef struct rect Rect;

#define WHITE 0xf3f7ff
#define MUTED 0xa2b1ca
#define PANEL 0x141d2e
#define INK 0x090f1b
#define MAX_PIXELS (1920 * 1080)

extern int width, height;
extern uint32_t accent;

int ui_init(void);
extern int wallpaper, save_failed;
void choose_wallpaper(int index);
void thumbnail(Rect r, int index);
void damage(Rect r);
void damage_panel(Rect r);
void compose(void);
int intersects(Rect r);
int present(int x, int y);
void tint(Rect r, int radius, uint32_t color, unsigned opacity);
void shadow(Rect r, int radius);
void box(Rect r, int radius, uint32_t color);
void disk(int x, int y, int radius, uint32_t color);
void stroke(int x, int y, int dx, int dy, int weight, uint32_t color);
void label(enum label id, int x, int center_y, uint32_t color);
void centered(enum label id, Rect r, uint32_t color);
void terminal_icon(int x, int y, int size);
void gear(int x, int y, uint32_t color, uint32_t bg);
void power_icon(int x, int y, uint32_t color, uint32_t bg);
Rect cell(Rect r, int x, int y);
void console(Rect r, const struct tty_screen *s, int focus);

#endif
