#ifndef DESKTOP_APPS_H
#define DESKTOP_APPS_H
#include "ui.h"
#include "programs.h"

#define OMIT(id)
#define COUNT_WINDOW(id, title, icon) +1
enum { APP_COUNT = 3 MINUX_PROGRAMS(OMIT, COUNT_WINDOW) };
#undef COUNT_WINDOW
#undef OMIT

enum app_icon { ICON_GENERIC, ICON_QUILL, ICON_TRASH };
struct app {
    const char *program, *title;
    enum label builtin;
    enum app_icon icon;
};

int app_count(void);
const struct app *app_at(int index);
const struct app *find_app(const char *name);
void draw_app_icon(const struct app *app, int x, int y, int size);
void draw_app(const struct app *app, int x, int y);
#endif
