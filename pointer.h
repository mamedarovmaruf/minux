#ifndef POINTER_H
#define POINTER_H

#include <stdint.h>

void pointer_enable(int enabled);
void pointer_move(int dx, int dy);

/* Remove a conflicting overlay before a framebuffer write, then refresh it. */
void pointer_before(uint32_t x, uint32_t y, uint32_t w, uint32_t h);
void pointer_refresh(void);

#endif
