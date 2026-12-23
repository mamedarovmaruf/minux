/*-
 * MIT License
 *
 * Copyright (c) 2019 kikuchan
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

/* Pngle v1.1.0, b1c68193f1d3f8642b3e0e095d457a828038e6fb.
 * Minux scanline-only adaptation. Fixed storage, no gamma conversion,
 * direct RGB output on black and strict end-of-image checking.
 * Included only by png.c after validation of IHDR, PLTE and tRNS. */
#define PNGLE_ERROR(message) (-1)
typedef struct {
    struct { unsigned width, height, depth, color_type; } hdr;
    unsigned channels, n_palettes, n_trans_palettes;
    uint8_t palette[768], trans_palette[256];
    uint8_t scanline_ringbuf[PNG_MAX_WIDTH * 8 + 16];
    size_t scanline_ringbuf_size, scanline_ringbuf_cidx;
    int scanline_remain_bytes_to_render, filter_type;
    unsigned drawing_x, drawing_y, interlace_pass, pixels;
    uint8_t *rgb;
} pngle_t;

static const uint32_t interlace_off_x[8] = { 0,  0, 4, 0, 2, 0, 1, 0 };
static const uint32_t interlace_off_y[8] = { 0,  0, 0, 4, 0, 2, 0, 1 };
static const uint32_t interlace_div_x[8] = { 1,  8, 8, 4, 4, 2, 2, 1 };
static const uint32_t interlace_div_y[8] = { 1,  8, 8, 8, 4, 4, 2, 2 };


static inline uint32_t U32_CLAMP_ADD(uint32_t a, uint32_t b, uint32_t top)
{
    uint32_t v = a + b;
    if (v < a) return top; // uint32 overflow
    if (v > top) return top; // clamp
    return v;
}

static inline uint16_t MAXVAL(pngle_t *pngle)
{
    uint8_t pixel_depth = (pngle->hdr.color_type & 1) ? 8 : pngle->hdr.depth;
    return (1UL << pixel_depth) - 1;
}

static int is_trans_color(pngle_t *pngle, uint16_t *value, size_t n)
{
    if (pngle->n_trans_palettes != 1) return 0; // false (none or indexed)

    for (size_t i = 0; i < n; i++) {
        if (value[i] != (pngle->trans_palette[i * 2 + 0] * 0x100 + pngle->trans_palette[i * 2 + 1])) return 0; // false
    }
    return 1; // true
}

static inline void scanline_ringbuf_push(pngle_t *pngle, uint8_t value)
{
    pngle->scanline_ringbuf[pngle->scanline_ringbuf_cidx] = value;
    pngle->scanline_ringbuf_cidx = (pngle->scanline_ringbuf_cidx + 1) % pngle->scanline_ringbuf_size;
}

static inline uint16_t read_pixel_value(const uint8_t *buf, size_t *ridx, int *bitcount, int depth, size_t buf_size)
{
    uint16_t v;

    switch (depth) {
    case 1:
    case 2:
    case 4:
        {
            if (*bitcount >= 8) {
                *bitcount = 0;
                *ridx = (*ridx + 1) % buf_size;
            }
            *bitcount += depth;
            const uint8_t mask = ((1UL << depth) - 1);
            const uint8_t shift = (8 - *bitcount);
            return (buf[*ridx] >> shift) & mask;
        }

    case 8:
        v = buf[*ridx];
        *ridx = (*ridx + 1) % buf_size;
        return v;

    case 16:
        v = buf[*ridx];
        *ridx = (*ridx + 1) % buf_size;

        v = v * 0x100 + buf[*ridx];
        *ridx = (*ridx + 1) % buf_size;
        return v;
    }

    return 0;
}

static const uint8_t *adjust_color(pngle_t *pngle, uint16_t v[4])
{
    static uint8_t rgba[4];
    uint16_t maxval = MAXVAL(pngle);

    if (pngle->hdr.color_type & 2) {
        // color
        if (pngle->hdr.color_type & 1) {
            // indexed color: type 3

            // lookup palette info
            uint16_t pidx = v[0];
            if (pidx >= pngle->n_palettes) {
                return NULL;
            }

            v[0] = pngle->palette[pidx * 3 + 0];
            v[1] = pngle->palette[pidx * 3 + 1];
            v[2] = pngle->palette[pidx * 3 + 2];

            // tRNS as an indexed alpha value table (for color type 3)
            v[3] = pidx < pngle->n_trans_palettes ? pngle->trans_palette[pidx] : maxval;
        } else {
            // true color: 2, and 6
            v[3] = (pngle->hdr.color_type & 4) ? v[3] : is_trans_color(pngle, v, 3) ? 0 : maxval;
        }
    } else {
        // alpha, tRNS, or opaque
        v[3] = (pngle->hdr.color_type & 4) ? v[1] : is_trans_color(pngle, v, 1) ? 0 : maxval;

        // monochrome
        v[1] = v[2] = v[0];
    }

    rgba[0] = (v[0] * 255 + maxval / 2) / maxval;
    rgba[1] = (v[1] * 255 + maxval / 2) / maxval;
    rgba[2] = (v[2] * 255 + maxval / 2) / maxval;
    rgba[3] = (v[3] * 255 + maxval / 2) / maxval;

    return rgba;
}

static int pngle_draw_pixels(pngle_t *pngle, size_t scanline_ringbuf_xidx)
{
    uint16_t v[4] = {0}; // MAX_CHANNELS
    int bitcount = 0;

    int n_pixels = pngle->hdr.depth == 16 ? 1 : (8 / pngle->hdr.depth);

    for (; n_pixels-- > 0 && pngle->drawing_x < pngle->hdr.width; pngle->drawing_x = U32_CLAMP_ADD(pngle->drawing_x, interlace_div_x[pngle->interlace_pass], pngle->hdr.width)) {
        for (uint_fast8_t c = 0; c < pngle->channels; c++) {
            v[c] = read_pixel_value(pngle->scanline_ringbuf, &scanline_ringbuf_xidx, &bitcount, pngle->hdr.depth, pngle->scanline_ringbuf_size);
        }

        // color type: 0000 0111
        //                     ^-- indexed color (palette)
        //                    ^--- Color
        //                   ^---- Alpha channel

        const uint8_t *rgba = adjust_color(pngle, v);
        if (!rgba) return -1;

        if (pngle->drawing_y >= pngle->hdr.height) return -1;
        size_t offset = pngle->drawing_y * pngle->hdr.width + pngle->drawing_x;
        for (int i = 0; i < 3; i++)
            pngle->rgb[3 * offset + i] = (rgba[i] * rgba[3] + 127) / 255;
        pngle->pixels++;
    }
    return 0;
}

static inline int paeth(int a, int b, int c)
{
    int p = a + b - c;
    int pa = __builtin_abs(p - a);
    int pb = __builtin_abs(p - b);
    int pc = __builtin_abs(p - c);

    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

static int set_interlace_pass(pngle_t *pngle, uint_fast8_t pass)
{
    pngle->interlace_pass = pass;

    uint_fast8_t bytes_per_pixel = (pngle->channels * pngle->hdr.depth + 7) / 8; // 1 if depth <= 8
    size_t scanline_pixels = pngle->hdr.width <= interlace_off_x[pass] ? 0 : (pngle->hdr.width - interlace_off_x[pngle->interlace_pass] + interlace_div_x[pngle->interlace_pass] - 1) / interlace_div_x[pngle->interlace_pass];
    size_t scanline_stride = (scanline_pixels * pngle->channels * pngle->hdr.depth + 7) / 8;

    pngle->scanline_ringbuf_size = scanline_stride + bytes_per_pixel * 2; // 2 rooms for c/x and a

    if (pngle->scanline_ringbuf_size > sizeof(pngle->scanline_ringbuf)) return -1;
    kmemset(pngle->scanline_ringbuf, 0, pngle->scanline_ringbuf_size);

    pngle->drawing_x = interlace_off_x[pngle->interlace_pass];
    pngle->drawing_y = interlace_off_y[pngle->interlace_pass];
    pngle->filter_type = -1;

    pngle->scanline_ringbuf_cidx = 0;
    pngle->scanline_remain_bytes_to_render = -1;

    return 0;
}

static int pngle_on_data(pngle_t *pngle, const uint8_t *p, int len)
{
    const uint8_t *ep = p + len;

    uint_fast8_t bytes_per_pixel = (pngle->channels * pngle->hdr.depth + 7) / 8; // 1 if depth <= 8

    while (p < ep) {
        if (pngle->drawing_x >= pngle->hdr.width) {
            // New row
            pngle->drawing_x = interlace_off_x[pngle->interlace_pass];
            pngle->drawing_y = U32_CLAMP_ADD(pngle->drawing_y, interlace_div_y[pngle->interlace_pass], pngle->hdr.height);
            pngle->filter_type = -1; // Indicate new line
        }

        if (pngle->drawing_x >= pngle->hdr.width || pngle->drawing_y >= pngle->hdr.height) {
            if (pngle->interlace_pass == 0 || pngle->interlace_pass >= 7) return -1; // Excess image data

            // Interlace: Next pass
            if (set_interlace_pass(pngle, pngle->interlace_pass + 1) < 0) return -1;

            continue; // This is required because "No filter type bytes are present in an empty pass".
        }

        if (pngle->filter_type < 0) {
            if (*p > 4) {
                return PNGLE_ERROR("Invalid filter type is found");
            }

            pngle->filter_type = (int_fast8_t)*p++; // 0 - 4

            // push sentinel bytes for new line
            for (uint_fast8_t i = 0; i < bytes_per_pixel; i++) {
                scanline_ringbuf_push(pngle, 0);
            }

            continue;
        }

        size_t cidx =  pngle->scanline_ringbuf_cidx;
        size_t bidx = (pngle->scanline_ringbuf_cidx                                + bytes_per_pixel) % pngle->scanline_ringbuf_size;
        size_t aidx = (pngle->scanline_ringbuf_cidx + pngle->scanline_ringbuf_size - bytes_per_pixel) % pngle->scanline_ringbuf_size;

        uint8_t c = pngle->scanline_ringbuf[cidx]; // left-up
        uint8_t b = pngle->scanline_ringbuf[bidx]; // up
        uint8_t a = pngle->scanline_ringbuf[aidx]; // left
        uint8_t x = *p++; // target

        // Reverse the filter
        switch (pngle->filter_type) {
        case 0: break; // None
        case 1: x += a; break; // Sub
        case 2: x += b; break; // Up
        case 3: x += (a + b) / 2; break; // Average
        case 4: x += paeth(a, b, c); break; // Paeth
        }

        scanline_ringbuf_push(pngle, x); // updates scanline_ringbuf_cidx

        if (pngle->scanline_remain_bytes_to_render < 0) pngle->scanline_remain_bytes_to_render = bytes_per_pixel;
        if (--pngle->scanline_remain_bytes_to_render == 0) {
            size_t xidx = (pngle->scanline_ringbuf_cidx + pngle->scanline_ringbuf_size - bytes_per_pixel) % pngle->scanline_ringbuf_size;

            if (pngle_draw_pixels(pngle, xidx) < 0) return -1;

            pngle->scanline_remain_bytes_to_render = -1; // reset
        }
    }

    return len;
}
