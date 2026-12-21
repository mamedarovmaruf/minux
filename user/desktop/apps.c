#include "apps.h"
#include "files.h"
#include "kstring.h"
#include "programs.h"

#define SKIP(id)
#define CLIENT_ENTRY(id, title, icon) { #id, title, LABEL_COUNT, ICON_##icon },
static const struct app catalog[] = {
    {0,0,SETTINGS,ICON_GENERIC},
    {0,0,FILES,ICON_GENERIC},
    MINUX_PROGRAMS(SKIP, CLIENT_ENTRY)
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

void draw_app(const struct app *app, int x, int y) {
    if (app->builtin == FILES) folder_icon(x,y,24);
    else if (app->builtin == SETTINGS) gear(x,y,TEXT,INK);
    else if (app->icon == ICON_QUILL) quill_icon(x,y,24);
    else {
        box((Rect){x-11,y-9,22,18},3,MUTED);
        box((Rect){x-9,y-5,18,12},1,INK);
    }
    if (app->program) ascii_text(app->title,x+26,y,TEXT);
    else label(app->builtin,x+26,y,TEXT);
}
