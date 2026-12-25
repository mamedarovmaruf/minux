#ifndef DESKTOP_WIDGETS_H
#define DESKTOP_WIDGETS_H

#include "ui.h"

#define WIDGET_MAX 6

void widgets_load(void);
void widgets_set_work_area(int bottom);
void widgets_draw(int pointer_x, int pointer_y);
void widgets_manager_draw(Rect frame);
void widgets_tick(void);
int widgets_manager_click(Rect frame, int x, int y);
int widgets_pointer_down(int x, int y);
void widgets_pointer_move(int x, int y);
void widgets_pointer_up(void);
int widgets_interacting(void);
int widgets_cursor_edges(int x, int y);

#endif
