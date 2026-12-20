#include "pointer.h"
#include "video.h"
#include "bibata.h"

/* Only the overlay touches these pixels. Terminal cells never contain it. */
static uint8_t saved[POINTER_SIZE][POINTER_SIZE * 4];
static int enabled, visible, initialized;
static int x, y; /* hotspot */
static unsigned left, top, width, height; /* clipped rectangle */

static uint8_t *screen_row(const struct video_info *v, unsigned row) {
    return (uint8_t *)(uintptr_t)v->fb_addr + (top + row) * v->pitch + left * v->bytes;
}

static void restore(void) {
    if (!visible) return;
    const struct video_info *v = video_get();
    for (unsigned i = 0; i < height; i++)
        video_copy(screen_row(v, i), saved[i], width * v->bytes);
    visible = 0;
}

void pointer_before(uint32_t px, uint32_t py, uint32_t w, uint32_t h) {
    if (visible && px < left + width && left < px + w &&
        py < top + height && top < py + h) restore();
}

static uint32_t blend(uint32_t pixel, unsigned pos, unsigned bits, uint16_t src) {
    unsigned alpha = src >> 8;
    unsigned mask = (1u << bits) - 1;
    unsigned bg = (pixel >> pos) & mask;
    unsigned fg = ((src & 255) * mask + 127) / 255;
    unsigned channel = (fg * alpha + bg * (255 - alpha) + 127) / 255;
    return (pixel & ~(mask << pos)) | (channel << pos);
}

void pointer_refresh(void) {
    if (!enabled || visible) return;
    const struct video_info *v = video_get();
    int ox = x - POINTER_HOT_X, oy = y - POINTER_HOT_Y;
    left = ox < 0 ? 0 : ox;
    top = oy < 0 ? 0 : oy;
    unsigned sx = left - ox, sy = top - oy;
    width = POINTER_SIZE - sx;
    height = POINTER_SIZE - sy;
    if (width > v->width - left) width = v->width - left;
    if (height > v->height - top) height = v->height - top;

    for (unsigned i = 0; i < height; i++) {
        uint8_t *dst = screen_row(v, i);
        video_copy(saved[i], dst, width * v->bytes);
        for (unsigned j = 0; j < width; j++, dst += v->bytes) {
            uint16_t src = pointer_pixels[sy + i][sx + j];
            if (!src) continue;
            uint32_t px = 0;
            for (unsigned b = 0; b < v->bytes; b++)
                px |= (uint32_t)saved[i][j * v->bytes + b] << (8 * b);
            px = blend(px, v->red_pos, v->red_size, src);
            px = blend(px, v->green_pos, v->green_size, src);
            px = blend(px, v->blue_pos, v->blue_size, src);
            for (unsigned b = 0; b < v->bytes; b++) dst[b] = px >> (8 * b);
        }
    }
    visible = 1;
}

void pointer_enable(int on) {
    const struct video_info *v = video_get();
    enabled = on && v->graphics;
    if (!enabled) {
        restore();
        return;
    }
    if (!initialized) {
        x = v->width / 2;
        y = v->height / 2;
        initialized = 1;
    }
    pointer_refresh();
}

static int clamp(int p, int limit) {
    if (p < 0) return 0;
    return p < limit ? p : limit - 1;
}

void pointer_move(int dx, int dy) {
    if (!enabled) return;
    const struct video_info *v = video_get();
    int nx = clamp(x + dx, v->width), ny = clamp(y + dy, v->height);
    if (nx == x && ny == y) return;
    restore();
    x = nx;
    y = ny;
    pointer_refresh();
}
