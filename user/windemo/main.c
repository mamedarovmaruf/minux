#include "ulib.h"
#include "font8x16.h"

/* Render in strips so even a maximized demo needs only the initial buffer. */
static uint32_t pixels[WIN_PIXELS];
static int width = WIN_WIDTH, height = WIN_HEIGHT;

static void text(int base, int x, int row, const char *s, uint32_t color) {
    if (row < 0 || row >= 16) return;
    for (; *s && x+8 <= width; s++, x+=8)
        for (int i = 0; i < 8; i++)
            if (font8x16[(uint8_t)*s][row] & (128 >> i)) pixels[base+x+i] = color;
}

static void number(char *out, int value) {
    for (int i = 3; i >= 0; i--, value /= 10)
        out[i] = value ? '0'+value%10 : ' ';
}

static int paint(int full, const char *line, int clicks) {
    int middle = height/2;
    int start = full ? 0 : middle-48;
    int end = full ? height : middle+48;
    char size[] = "0000 x 0000";
    number(size,width);
    number(size+7,height);
    char counter[] = "Clicks: 00";
    counter[8] += clicks/10;
    counter[9] += clicks%10;
    while (start < end) {
        int rows = WIN_PIXELS/width;
        if (rows > end-start) rows = end-start;
        for (int j = 0; j < rows; j++) {
            int y = start+j, base = j*width;
            uint32_t bg = y >= middle-48 && y < middle+48 ?
                          (clicks%2 ? 0x26554e : 0x2d415f) : 0x192331;
            for (int x = 0; x < width; x++) pixels[base+x] = bg;
            text(base,20,y-18,"Window demo",0xeff5ff);
            text(base,width-108,y-18,size,0xace5ee);
            text(base,20,y-middle+27,line,0xffffff);
            text(base,20,y-middle-12,counter,0xace5ee);
            text(base,20,y-height+34,"Esc closes   /   Ctrl+Q exits",0xbfcde1);
        }
        struct win_rect area = {0,start,width,rows};
        int rc = win_present_tile(pixels,width*rows*4,&area);
        if (rc == WIN_STALE) return 0; /* next event requests a fresh layout */
        if (rc < 0) return rc;
        start += rows;
    }
    return 0;
}

int main(void) {
    char line[43] = {0};
    unsigned len = 0;
    int clicks = 0;
    if (win_open_resizable("Window demo") < 0 || paint(1,line,0) < 0) return 1;
    for (;;) {
        struct win_event e;
        int n = win_event(&e);
        if (n < 0) return 0; /* closed by the desktop */
        if (!n) { sys_sleep(10); continue; }
        if (e.input.type == INPUT_CLOSE) return win_close();
        if (e.input.type == INPUT_RESIZE) {
            width = e.x;
            height = e.y;
            if (paint(1,line,clicks) < 0) return 1;
            continue;
        }
        if (e.input.type == INPUT_CHAR) {
            int c = e.input.value;
            if (c == 27) return win_close();
            if (c == 17) return 0;
            if (c == '\b' && len) line[--len] = 0;
            if (c >= 32 && c <= 126 && len < sizeof(line)-1) line[len++] = c;
        } else if (e.input.type == INPUT_BUTTON && e.input.value) {
            clicks = (clicks+1)%100;
        } else continue;
        if (paint(0,line,clicks) < 0) return 1;
    }
}
