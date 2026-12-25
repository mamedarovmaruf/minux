#include "apps.h"
#include "files.h"
#include "fat.h"
#include "kstring.h"
#include "programs.h"

#define SKIP(id)
#define CLIENT_ENTRY(id, title, icon) { #id, title, LABEL_COUNT, ICON_##icon },
static const struct app catalog[] = {
    {"@settings",0,SETTINGS,ICON_GENERIC},
    {"@files",0,FILES,ICON_GENERIC},
    {"@widgets",0,WIDGETS,ICON_GENERIC},
    MINUX_PROGRAMS(SKIP, CLIENT_ENTRY)
    {"mos",0,MOS,ICON_GENERIC},
};

int app_count(void) { return sizeof(catalog)/sizeof(catalog[0]); }

const struct app *app_at(int index) {
    return index >= 0 && index < app_count() ? catalog+index : 0;
}

const struct app *find_app(const char *name) {
    for (int i = 0; i < app_count(); i++)
        if (catalog[i].program && !kstrcmp(catalog[i].program,name)) return catalog+i;
    return 0;
}

_Static_assert(APP_COUNT == sizeof(catalog)/sizeof(*catalog), "app count mismatch");

void draw_app_icon(const struct app *app, int x, int y, int size) {
    if (app->builtin == FILES) folder_icon(x,y,size);
    else if (app->builtin == MOS) terminal_icon(x,y,size);
    else if (app->builtin == SETTINGS) {
        if (size > 24) disk(x,y,size/2,HOVER);
        gear(x,y,TEXT,size > 24 ? HOVER : INK);
    } else if (app->builtin == WIDGETS) {
        disk(x,y,size/2,INK);
        disk(x,y,size/2-3,accent);
        disk(x,y,size/2-8,PANEL);
        stroke(x,y,0,-size/4,2,TEXT);
        stroke(x,y,size/4,size/6,2,TEXT);
    } else if (app->icon == ICON_QUILL) quill_icon(x,y,size);
    else if (app->icon == ICON_TRASH) trash_icon(x,y,size,fat_trash_has_items() > 0);
    else {
        int w = size/2, h = size*3/8;
        box((Rect){x-w,y-h,2*w,2*h},size/8,MUTED);
        box((Rect){x-w+2,y-h/2,2*w-4,h+h/2-2},size/10,INK);
        box((Rect){x-w+5,y+2,w,3},1,accent);
    }
}

void draw_app(const struct app *app, int x, int y) {
    draw_app_icon(app,x,y,24);
    if (app->title) ascii_text(app->title,x+26,y,TEXT);
    else label(app->builtin,x+26,y,TEXT);
}
