#ifndef DESKTOP_GALLERY_H
#define DESKTOP_GALLERY_H
#include "ui.h"

int gallery_open(void);
void gallery_start(void);
void gallery_close(void);
void gallery_step(Rect r);
void gallery_draw(Rect r);
void gallery_click(Rect r, int x, int y);
#endif
