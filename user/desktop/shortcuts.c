#include "shortcuts.h"
#include "files.h"
#include "fat.h"

/* Stable on-disk IDs, independent of translated labels and catalog order. */
enum { TERM, FOLDER, EDITOR, SHORTCUTS, PREF = SHORTCUTS, LAUNCHERS };
static const enum label titles[] = {MOS, FILES, QUILL, SETTINGS};
struct cell_pos { uint8_t col, row; };
struct layout {
    uint8_t magic[4];
    struct cell_pos cells[SHORTCUTS];
    uint8_t pins[LAUNCHERS];
};
static struct layout layout = {{'M','S','C',1},{{0,0},{1,0},{2,0}}, {TERM,PREF,FOLDER,255}};
#define LAYOUT_FILE "MINUX.LAY"
static int held = -1, moving, start_x, start_y;
int layout_failed;

static Rect tile(struct cell_pos cell) {
    return (Rect){20+112*cell.col,68+120*cell.row,104,116};
}

static int fits(Rect r) {
    return r.x+r.w <= width && r.y+r.h <= height-84;
}

static int valid(const struct layout *s) {
    if (s->magic[0]!='M' || s->magic[1]!='S' || s->magic[2]!='C' || s->magic[3]!=1) return 0;
    for (int i = 0; i < SHORTCUTS; i++)
        for (int j = 0; j < i; j++)
            if (s->cells[i].col == s->cells[j].col && s->cells[i].row == s->cells[j].row) return 0;
    unsigned seen = 0;
    for (int i = 0; i < LAUNCHERS; i++) {
        unsigned id = s->pins[i];
        if (id == 255 && i == LAUNCHERS-1) break;
        if (id >= LAUNCHERS || (seen & (1u<<id))) return 0;
        seen |= 1u<<id;
    }
    return 1;
}

static int read_layout(struct layout *s) {
    uint8_t buf[sizeof(*s)+1];
    int n = fat_read(LAYOUT_FILE,0,buf,sizeof(buf));
    if (n == FAT_ERR_NOTFOUND) return 0;
    if (n != sizeof(*s)) return -1;
    for (unsigned i = 0; i < sizeof(*s); i++) ((uint8_t *)s)[i] = buf[i];
    return valid(s) ? 1 : -1;
}

void shortcuts_load(void) {
    struct layout saved;
    if (read_layout(&saved) != 1) return;
    for (int i = 0; i < LAUNCHERS; i++) layout.pins[i] = saved.pins[i];
    for (int i = 0; i < SHORTCUTS; i++)
        if (!fits(tile(saved.cells[i]))) return;
    layout = saved;
}

static void save(void) {
    struct layout previous;
    /* Don't replace an unrelated file with the same name. */
    layout_failed = read_layout(&previous) < 0 ||
                    fat_write(LAYOUT_FILE,&layout,sizeof(layout)) != FAT_OK;
}

static void icon(int id, int x, int y, int size) {
    if (id == TERM) terminal_icon(x,y,size);
    if (id == FOLDER) folder_icon(x,y,size);
    if (id == EDITOR) quill_icon(x,y,size);
    if (id == PREF) {
        disk(x,y,21,HOVER);
        gear(x,y,TEXT,HOVER);
    }
}

static int hit(Rect r, int x, int y) {
    return x >= r.x && x < r.x+r.w && y >= r.y && y < r.y+r.h;
}

void shortcuts_draw(int x, int y) {
    for (int i = 0; i < SHORTCUTS; i++) {
        Rect r = tile(layout.cells[i]);
        if (hit(r,x,y)) tint(r,18,0x709ad1,44);
        icon(i,r.x+52,r.y+42,66);
        Rect name = {r.x,r.y+80,r.w,30};
        centered(titles[i],name,0x19191c);
        name.y--;
        centered(titles[i],name,0xffffff);
    }
}

void shortcuts_overlay(int x, int y) {
    if (moving) icon(held,x,y,42);
}

int shortcut_active(void) { return held >= 0; }

int shortcut_press(int x, int y) {
    for (int i = 0; i < SHORTCUTS; i++) {
        if (!hit(tile(layout.cells[i]),x,y)) continue;
        held = i;
        start_x = x;
        start_y = y;
        return 1;
    }
    return 0;
}

void shortcut_move(int x, int y) {
    int dx = x-start_x, dy = y-start_y;
    if (dx*dx+dy*dy >= 36) moving = 1;
}

/* Invalidate only changed highlights and the two drag preview positions. */
void shortcuts_damage(int old_x, int old_y, int old_moving, int x, int y) {
    for (int i = 0; i < SHORTCUTS; i++) {
        Rect r = tile(layout.cells[i]);
        if (hit(r,x,y) != hit(r,old_x,old_y)) damage(r);
    }
    if (old_x == x && old_y == y && moving == old_moving) return;
    if (old_moving) damage_panel((Rect){old_x-21,old_y-21,42,42});
    if (moving) damage_panel((Rect){x-21,y-21,42,42});
}

int shortcut_moving(void) { return moving; }

static int pin_count(void) {
    return layout.pins[LAUNCHERS-1] == 255 ? LAUNCHERS-1 : LAUNCHERS;
}

int pins_width(void) { return 16+58*pin_count(); }

void pins_draw(Rect d) {
    for (int i = 0; i < pin_count(); i++)
        icon(layout.pins[i],d.x+36+58*i,d.y+34,42);
}

enum label pin_at(Rect d, int x) {
    int offset = x-d.x-7;
    if (offset < 0 || offset >= 58*pin_count()) return LABEL_COUNT;
    return titles[layout.pins[offset/58]];
}

enum label shortcut_release(int x, int y, Rect dock, int blocked) {
    int id = held, dragged = moving;
    held = -1;
    moving = 0;
    Rect old = tile(layout.cells[id]);
    if (!dragged) return !blocked && hit(old,x,y) ? titles[id] : LABEL_COUNT;
    if (hit(dock,x,y)) {
        int n = pin_count();
        for (int i = 0; i < n; i++) if (layout.pins[i] == id) return LABEL_COUNT;
        if (n < LAUNCHERS) {
            layout.pins[n] = id;
            save();
        }
    } else if (!blocked && x >= 16 && y >= 64 && y < dock.y) {
        struct cell_pos next = {(x-16)/112,(y-64)/120};
        Rect r = tile(next);
        if (!fits(r)) return LABEL_COUNT;
        for (int i = 0; i < SHORTCUTS; i++)
            if (layout.cells[i].col == next.col && layout.cells[i].row == next.row)
                return LABEL_COUNT;
        damage_panel(old);
        layout.cells[id] = next;
        damage_panel(r);
        save();
    }
    return LABEL_COUNT;
}
