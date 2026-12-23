#ifndef DESKTOP_PNG_H
#define DESKTOP_PNG_H
#include "ui.h"

#define PNG_MAX_WIDTH 1920
#define PNG_MAX_HEIGHT 1080

struct png_image {
    unsigned width, height;
    uint32_t file_id;
};

/* One cancellable stream. The caller owns a MAX_PIXELS * 3 byte RGB buffer. */
enum label png_step(const char *name, uint8_t *rgb, struct png_image *image);
int png_busy(void);
int png_progress(void);
void png_reset(void);
#endif
