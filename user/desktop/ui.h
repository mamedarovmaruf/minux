#ifndef DESKTOP_UI_H
#define DESKTOP_UI_H

#include <stdint.h>
#include "syscall.h"

/* assets/desktop-labels.txt and assets/desktop-labels-en.txt */
enum label {
    MINUX, DESKTOP, MOS, SETTINGS, ACCENT, APPEARANCE, RESTART, POWEROFF,
    ASK_RESTART, ASK_OFF, CANCEL, NO_POWER, NO_MOS, MINO,
    WALLPAPERS, GREMLIN, PLANET, NEON, CLOUDS, UNSAVED, LIGHT, DARK,
    FILES, APPS, NAME, BYTES, EMPTY, DISK_ERROR, QUILL, DEMO, NO_TASK, NO_MEMORY,
    RENAME_FILE, COPY_FILE, DELETE_FILE, ASK_DELETE, NAME_TAKEN, BAD_NAME,
    NO_SPACE, RESERVED_FILE, MISSING_FILE, IO_ERROR, REMOVE_LINK, UNPIN_APP,
    SUNSET, AURORA, DESERT, WAVES, ISLANDS, SATURN, LOAD_WALL, DISK_WALLS, APPLY_WALL,
    PICK_WALL, NO_IMAGES, UNSUPPORTED_IMAGE, BAD_IMAGE, LARGE_IMAGE, CHANGED_IMAGE, LOADING_IMAGE,
    LANGUAGE, RUSSIAN, ENGLISH, PNG_LIMITS, PNG_FORMAT,
    WIDGETS, ADD_WIDGET, REMOVE_WIDGET, CONFIGURE_WIDGET, WIDGET_AVAILABLE,
    WIDGET_ACTIVE, ANALOG_CLOCK, DIGITAL_CLOCK, DRAG_RESIZE, STYLE,
    NO_WIDGET_SLOTS, WIDGETS_HELP, CLOCK_UPTIME, LABEL_COUNT
};

struct rect { int x, y, w, h; };
typedef struct rect Rect;

struct palette {
    uint32_t text, muted, panel, surface, edge, hover, danger;
};
extern const struct palette *theme;
extern int light, theme_failed, classic, cursor_failed;
#define LANGUAGE_FILE "MINUX.LNG"
extern int english, language_failed;
void choose_language(int next);
void choose_cursor(int next);
void bibata(int x, int y, int dark);
void choose_theme(int next);
#define TEXT (theme->text)
#define MUTED (theme->muted)
#define PANEL (theme->panel)
#define INK (theme->surface)
#define EDGE (theme->edge)
#define HOVER (theme->hover)
#define DANGER (theme->danger)
#define MAX_PIXELS (1920 * 1080)

extern int width, height;
extern uint32_t accent;

int ui_init(void);
extern int wallpaper, save_failed;
#define WALL_COUNT 11
#define GALLERY_ROWS 5
#define PREVIEW_W 400
#define PREVIEW_H 225
extern char wallpaper_name[13];
void cancel_png(void);
enum label preview_png(const char *name, int slot, int apply);
void draw_png_preview(Rect r, int slot);
void choose_wallpaper(int index);
void thumbnail(Rect r, int index);
void damage(Rect r);
void damage_panel(Rect r);
void compose(void);
void draw_surface(Rect r, uint32_t serial);
int intersects(Rect r);
enum { EDGE_LEFT=1, EDGE_RIGHT=2, EDGE_TOP=4, EDGE_BOTTOM=8 };
int present(int x, int y, int edges);
void tint(Rect r, int radius, uint32_t color, unsigned opacity);
void shadow(Rect r, int radius);
void box(Rect r, int radius, uint32_t color);
void disk(int x, int y, int radius, uint32_t color);
void stroke(int x, int y, int dx, int dy, int weight, uint32_t color);
void ascii_text(const char *text, int x, int cy, uint32_t color);
void label(enum label id, int x, int center_y, uint32_t color);
void centered(enum label id, Rect r, uint32_t color);
void quill_icon(int x, int y, int size);
void terminal_icon(int x, int y, int size);
void gear(int x, int y, uint32_t color, uint32_t bg);
void power_icon(int x, int y, uint32_t color, uint32_t bg);
void trash_icon(int x, int y, int size, int filled);
void widgets_icon(int x, int y, int size);
void draw_rgba(Rect r, const uint8_t *pixels, unsigned source_w, unsigned source_h);
Rect cell(Rect r, int x, int y);
void console(Rect r, const struct tty_screen *s, int focus);

#include "widgets.h"

#endif
