#ifndef DESKTOP_APPS_H
#define DESKTOP_APPS_H
#include "ui.h"

enum app_icon { ICON_GENERIC, ICON_QUILL };
struct app {
    const char *program, *title;
    enum label builtin;
    enum app_icon icon;
};

int app_count(void);
const struct app *app_at(int index);
const struct app *find_app(const char *name);
void draw_app(const struct app *app, int x, int y);
#endif
