#ifndef DESKTOP_SHORTCUTS_H
#define DESKTOP_SHORTCUTS_H
#include "ui.h"

void shortcuts_load(void);
void shortcuts_draw(int x, int y);
void shortcuts_overlay(int x, int y);
int shortcut_press(int x, int y);
int shortcut_active(void);
int shortcut_moving(void);
void shortcuts_damage(int old_x, int old_y, int old_moving, int x, int y);
void shortcut_move(int x, int y);
enum label shortcut_release(int x, int y, Rect dock, int blocked);
int pins_width(void);
void pins_draw(Rect dock);
enum label pin_at(Rect dock, int x);
extern int layout_failed;
#endif
