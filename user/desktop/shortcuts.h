#ifndef DESKTOP_SHORTCUTS_H
#define DESKTOP_SHORTCUTS_H
#include "apps.h"

void shortcuts_load(void);
void shortcuts_draw(int x, int y);
void shortcuts_overlay(int x, int y);
const struct app *shortcut_at(int x, int y);
void shortcut_press(const struct app *app, int x, int y, int catalog, int launch);
int shortcut_active(void);
int shortcut_moving(void);
void shortcuts_damage(int old_x, int old_y, int old_moving, int x, int y);
void shortcut_move(int x, int y);
const struct app *shortcut_release(int x, int y, Rect dock, int blocked);
void shortcut_remove(const struct app *app, int pin);
int pinned_apps(const struct app **apps);
extern int layout_failed;
#endif
