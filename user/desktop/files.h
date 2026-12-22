#ifndef DESKTOP_FILES_H
#define DESKTOP_FILES_H
#include "apps.h"

void folder_icon(int x, int y, int size);
void files_refresh(void);
void files_reset(void);
void files_draw(Rect r);
const struct app *files_click(Rect r, int x, int y, const char **file);
void files_right_click(Rect r, int x, int y);
void files_char(Rect r, int ch);
void files_dismiss(Rect r);
void files_cancel_click(void);
#endif
