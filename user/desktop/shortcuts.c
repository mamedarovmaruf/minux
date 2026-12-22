#include "shortcuts.h"
#include "fat.h"
#include "kstring.h"

#define LAYOUT_FILE "MINUX.LAY"
#define NONE 255
/* MSC2 stores stable registry keys, never catalog indices or translated titles.
   Pins are ordered by record order. A missing cell has both coordinates 255. */
struct item {
    char key[32];
    uint8_t col, row, pinned;
};
struct layout {
    uint8_t magic[4];
    struct item items[APP_COUNT];
};
static struct layout layout;
static int count;
static const struct app *held;
static int moving, start_x, start_y, from_catalog, launch_on_release;
int layout_failed;

static Rect tile(const struct item *item) {
    return (Rect){20+112*item->col,68+120*item->row,104,116};
}

static int fits(Rect r) {
    return r.x+r.w <= width && r.y+r.h <= height-84;
}

static int hit(Rect r, int x, int y) {
    return x >= r.x && x < r.x+r.w && y >= r.y && y < r.y+r.h;
}

static struct item *lookup(const struct app *app) {
    for (int i = 0; i < count; i++)
        if (!kstrcmp(layout.items[i].key,app->program)) return &layout.items[i];
    return 0;
}

static struct item *ensure(const struct app *app) {
    if (!app) return 0;
    struct item *item = lookup(app);
    if (item) return item;
    if (count == APP_COUNT || kstrlen(app->program) >= sizeof(item->key)) return 0;
    item = &layout.items[count++];
    *item = (struct item){.col=NONE,.row=NONE};
    kmemcpy(item->key,app->program,kstrlen(app->program)+1);
    return item;
}

static int occupied(int col, int row) {
    for (int i = 0; i < count; i++)
        if (layout.items[i].col == col && layout.items[i].row == row) return 1;
    return 0;
}

/* Original numeric IDs are used only when importing MSC1 and its defaults. */
static int legacy(const uint8_t *data) {
    static const char *keys[] = {"mos","@files","quill","@settings"};
    for (int i = 10; i < 14; i++) {
        unsigned id = data[i];
        if (i == 13 && id == NONE) break;
        if (id >= 4) return 0;
        struct item *item = ensure(find_app(keys[id]));
        if (!item || item->pinned) return 0;
        item->pinned = 1;
    }
    for (int i = 0; i < 3; i++) {
        struct item *item = ensure(find_app(keys[i]));
        int col = data[4+2*i], row = data[5+2*i];
        if (!item || occupied(col,row) || col == NONE || row == NONE) return 0;
        item->col = col;
        item->row = row;
    }
    return 1;
}

static int decode(const uint8_t *data, int n) {
    count = 0;
    layout = (struct layout){.magic={'M','S','C',2}};
    if (n < 4 || data[0]!='M' || data[1]!='S' || data[2]!='C') return 0;
    if (data[3] == 1) return n == 14 && legacy(data);
    if (data[3] != 2 || n > (int)sizeof(layout) || (n-4)%sizeof(struct item)) return 0;
    for (int pos = 4; pos < n; pos += sizeof(struct item)) {
        struct item s;
        kmemcpy(&s,data+pos,sizeof(s));
        if (s.key[sizeof(s.key)-1] || s.pinned > 1 || (s.col == NONE) != (s.row == NONE))
            return 0;
        const struct app *app = find_app(s.key);
        if (!app || lookup(app) || (s.col != NONE && occupied(s.col,s.row))) return 0;
        layout.items[count++] = s;
    }
    return 1;
}

static uint8_t saved[sizeof(layout)+1];
static int saved_size, protected_layout;

void shortcuts_load(void) {
    static const uint8_t defaults[] = {'M','S','C',1,0,0,1,0,2,0,0,3,1,NONE};
    saved_size = fat_read(LAYOUT_FILE,0,saved,sizeof(saved));
    if (!decode(saved,saved_size)) {
        protected_layout = layout_failed = saved_size != FAT_ERR_NOTFOUND;
        decode(defaults,sizeof(defaults));
    }
    for (int i = 0; i < count; i++) {
        struct item *s = &layout.items[i];
        if (s->col == NONE || fits(tile(s))) continue;
        for (int row = 0; row < height/120 && !fits(tile(s)); row++)
            for (int col = 0; col < width/112; col++) {
                struct item candidate = {.col=col,.row=row};
                if (fits(tile(&candidate)) && !occupied(col,row)) {
                    s->col = col;
                    s->row = row;
                    break;
                }
            }
    }
}

static void save(void) {
    /* Never overwrite an invalid layout or a file changed by another task. */
    uint8_t previous[sizeof(saved)];
    int n = fat_read(LAYOUT_FILE,0,previous,sizeof(previous));
    if (protected_layout || n != saved_size || (n < 0 && n != FAT_ERR_NOTFOUND)) { layout_failed = 1; return; }
    for (int i = 0; i < n; i++)
        if (previous[i] != saved[i]) { layout_failed = 1; return; }
    int size = 4 + count*sizeof(struct item);
    layout_failed = fat_write(LAYOUT_FILE,&layout,size) != FAT_OK;
    if (!layout_failed) {
        kmemcpy(saved,&layout,size);
        saved_size = size;
    }
}

const struct app *shortcut_at(int x, int y) {
    for (int i = 0; i < count; i++)
        if (hit(tile(&layout.items[i]),x,y)) return find_app(layout.items[i].key);
    return 0;
}

void shortcuts_draw(int x, int y) {
    for (int i = 0; i < count; i++) {
        Rect r = tile(&layout.items[i]);
        if (!fits(r) || !intersects(r)) continue;
        const struct app *app = find_app(layout.items[i].key);
        if (hit(r,x,y)) tint(r,18,accent,44);
        draw_app_icon(app,r.x+52,r.y+42,66);
        Rect name = {r.x,r.y+80,r.w,30};
        for (int j = 0; j < 2; j++) {
            uint32_t color = j ? 0xffffff : 0x19191c;
            if (app->title) {
                char title[13] = {0};
                for (int k = 0; k < 12 && app->title[k]; k++) title[k] = app->title[k];
                ascii_text(title,r.x+52-4*(int)kstrlen(title),name.y+15,color);
            } else centered(app->builtin,name,color);
            name.y--;
        }
    }
}

void shortcuts_overlay(int x, int y) {
    if (moving) draw_app_icon(held,x,y,42);
}

int shortcut_active(void) { return held != 0; }
int shortcut_moving(void) { return moving; }

void shortcut_press(const struct app *app, int x, int y, int catalog, int launch) {
    held = app;
    from_catalog = catalog;
    launch_on_release = launch;
    start_x = x;
    start_y = y;
}

void shortcut_move(int x, int y) {
    int dx = x-start_x, dy = y-start_y;
    if (dx*dx+dy*dy >= 36) moving = 1;
}

void shortcuts_damage(int old_x, int old_y, int old_moving, int x, int y) {
    for (int i = 0; i < count; i++) {
        Rect r = tile(&layout.items[i]);
        if (hit(r,x,y) != hit(r,old_x,old_y)) damage(r);
    }
    if (old_x == x && old_y == y && moving == old_moving) return;
    if (old_moving) damage_panel((Rect){old_x-21,old_y-21,42,42});
    if (moving) damage_panel((Rect){x-21,y-21,42,42});
}

int pins_width(void) {
    int w = 16;
    for (int i = 0; i < count; i++) if (layout.items[i].pinned) w += 58;
    return w;
}

void pins_draw(Rect d) {
    int x = d.x+36;
    for (int i = 0; i < count; i++) {
        if (!layout.items[i].pinned) continue;
        draw_app_icon(find_app(layout.items[i].key),x,d.y+34,42);
        x += 58;
    }
}

const struct app *pin_at(Rect d, int x) {
    int offset = x-d.x-7;
    if (offset < 0) return 0;
    for (int i = 0; i < count; i++) {
        if (!layout.items[i].pinned) continue;
        if (offset < 58) return find_app(layout.items[i].key);
        offset -= 58;
    }
    return 0;
}

void shortcut_remove(const struct app *app, int pin) {
    struct item *item = lookup(app);
    if (!item) return;
    if (pin) item->pinned = 0;
    else {
        damage_panel(tile(item));
        item->col = item->row = NONE;
    }
    save();
}

const struct app *shortcut_release(int x, int y, Rect dock, int blocked) {
    const struct app *app = held;
    int dragged = moving;
    held = 0;
    moving = 0;
    if (!dragged) {
        if (from_catalog) return launch_on_release ? app : 0;
        return !blocked && shortcut_at(x,y) == app ? app : 0;
    }
    if (hit(dock,x,y)) {
        struct item *item = ensure(app);
        if (!item || item->pinned) return 0;
        struct item next = *item;
        next.pinned = 1;
        for (; item < layout.items+count-1; item++) *item = item[1];
        *item = next;
        save();
    } else if (!blocked && x >= 16 && y >= 64 && y < dock.y) {
        struct item next = {.col=(x-16)/112,.row=(y-64)/120};
        if (!fits(tile(&next)) || occupied(next.col,next.row)) return 0;
        struct item *item = ensure(app);
        if (!item || (from_catalog && item->col != NONE)) return 0;
        if (item->col != NONE) damage_panel(tile(item));
        item->col = next.col;
        item->row = next.row;
        damage_panel(tile(item));
        save();
    }
    return 0;
}
