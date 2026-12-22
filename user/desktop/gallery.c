#include "gallery.h"
#include "fat.h"
#include "kstring.h"

static struct fat_entry entries[GALLERY_ROWS];
static enum label errors[GALLERY_ROWS], status;
static int opened, page, count, more, selected;
static int active = -1, applying, progress;

static int extension(const char *name, const char *suffix) {
    int pos = (int)kstrlen(name)-(int)kstrlen(suffix);
    if (pos < 1) return 0;
    for (; *suffix; suffix++,pos++)
        if ((name[pos]|32) != *suffix) return 0;
    return 1;
}

static int image_file(const char *name) {
    static const char *ext[] = {".bmp",".png",".jpg",".gif",".tga",".pcx",".ppm",".tif"};
    for (unsigned i = 0; i < sizeof(ext)/sizeof(*ext); i++)
        if (extension(name,ext[i])) return 1;
    return 0;
}

static void read_page(void) {
    cancel_bmp();
    active = -1;
    applying = progress = 0;
    uint32_t cursor = 0;
    struct fat_entry entry;
    int rc, skip = page*GALLERY_ROWS;
    count = more = 0;
    selected = -1;
    status = NO_IMAGES;
    while ((rc = fat_readdir(&cursor,&entry)) > 0) {
        if (entry.is_dir || !image_file(entry.name)) continue;
        if (skip) { skip--; continue; }
        if (count == GALLERY_ROWS) { more = 1; break; }
        entries[count++] = entry;
    }
    if (rc < 0) { count = 0; status = IO_ERROR; return; }
    for (int i = 0; i < count; i++) {
        const char *name = entries[i].name;
        errors[i] = extension(name,".bmp") ? LOADING_IMAGE : UNSUPPORTED_IMAGE;
        if (errors[i] == LOADING_IMAGE && (selected < 0 || !kstrcmp(name,wallpaper_name)))
            selected = i;
    }
    if (count) {
        if (selected < 0) selected = 0;
        status = errors[selected];
    }
}

int gallery_open(void) { return opened; }
void gallery_close(void) {
    cancel_bmp();
    opened = 0;
}

void gallery_step(Rect r) {
    if (!opened) return;
    if (active < 0) {
        if (selected >= 0 && errors[selected] == LOADING_IMAGE) active = selected;
        else for (int i = 0; i < count; i++)
            if (errors[i] == LOADING_IMAGE) { active = i; break; }
        if (active < 0) return;
    }
    enum label result = preview_bmp(entries[active].name,active,applying);
    if (result == LOADING_IMAGE) {
        int next = bmp_progress()/10;
        if (progress != next) {
            progress = next;
            damage((Rect){r.x+327,r.y+368,400,4});
        }
        return;
    }
    if (applying && result == LABEL_COUNT) gallery_close();
    if (!applying) errors[active] = result;
    if (active == selected) status = result;
    active = -1;
    applying = progress = 0;
    damage(r);
}
void gallery_start(void) {
    opened = 1;
    page = 0;
    read_page();
}

static Rect row(Rect r, int i) { return (Rect){r.x+18,r.y+95+57*i,284,53}; }
static Rect action(Rect r, int apply) { return (Rect){r.x+426+155*apply,r.y+395,146,38}; }
static Rect arrow(Rect r, int next) { return (Rect){r.x+18+50*next,r.y+395,42,38}; }
static int hit(Rect r, int x, int y) {
    return x >= r.x && x < r.x+r.w && y >= r.y && y < r.y+r.h;
}

void gallery_draw(Rect r) {
    label(DISK_WALLS,r.x+20,r.y+66,TEXT);
    ascii_text("FAT16  /  BMP 24-bit  /  1920 x 1080 max",r.x+408,r.y+66,MUTED);
    box((Rect){r.x+18,r.y+86,r.w-36,1},0,EDGE);
    for (int i = 0; i < count; i++) {
        Rect t = row(r,i);
        if (selected == i) tint(t,8,accent,65);
        Rect icon = {t.x+7,t.y+6,72,41};
        if (errors[i] == LABEL_COUNT) draw_bmp_preview(icon,i);
        else {
            box(icon,6,PANEL);
            if (errors[i] == LOADING_IMAGE) ascii_text("...",icon.x+24,icon.y+20,MUTED);
            else ascii_text("!",icon.x+32,icon.y+20,DANGER);
        }
        ascii_text(entries[i].name,t.x+94,t.y+26,TEXT);
    }
    Rect view = {r.x+327,r.y+105,PREVIEW_W,PREVIEW_H};
    box((Rect){view.x-3,view.y-3,view.w+6,view.h+6},5,EDGE);
    if (selected >= 0 && errors[selected] == LABEL_COUNT) draw_bmp_preview(view,selected);
    else box(view,3,PANEL);
    if (status != LABEL_COUNT) {
        box(view,3,PANEL);
        centered(status,view,status == NO_IMAGES || status == LOADING_IMAGE ? MUTED : DANGER);
    }
    if (progress) box((Rect){r.x+327,r.y+368,40*progress,4},2,accent);
    if (selected >= 0)
        ascii_text(entries[selected].name,view.x,view.y+PREVIEW_H+25,TEXT);
    for (int i = 0; i < 2; i++) {
        if (i ? more : page) {
            Rect t = arrow(r,i);
            box(t,8,PANEL);
            ascii_text(i ? ">" : "<",t.x+17,t.y+19,TEXT);
        }
    }
    box(action(r,0),9,PANEL);
    centered(CANCEL,action(r,0),TEXT);
    int enabled = status == LABEL_COUNT;
    box(action(r,1),9,enabled ? accent : PANEL);
    centered(APPLY_WALL,action(r,1),enabled ? 0x202024 : MUTED);
}

void gallery_click(Rect r, int x, int y) {
    damage(r);
    if (hit(action(r,0),x,y)) { gallery_close(); return; }
    if (applying) return;
    if (hit(action(r,1),x,y) && status == LABEL_COUNT) {
        cancel_bmp();
        active = selected;
        progress = 0;
        applying = 1;
        status = LOADING_IMAGE;
        return;
    }
    for (int i = 0; i < 2; i++) {
        if ((i ? more : page) && hit(arrow(r,i),x,y)) {
            page += i ? 1 : -1;
            read_page();
            return;
        }
    }
    for (int i = 0; i < count; i++)
        if (hit(row(r,i),x,y)) {
            selected = i;
            status = errors[i];
            break;
        }
}
