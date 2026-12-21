#include "ulib.h"
#include "font8x16.h"

static uint32_t pixels[WIN_HEIGHT][WIN_WIDTH];

static void text(int x, int y, const char *s, uint32_t color) {
    for (; *s && x+8 <= WIN_WIDTH; s++, x+=8)
        for (int j = 0; j < 16; j++)
            for (int i = 0; i < 8; i++)
                if (font8x16[(uint8_t)*s][j] & (128 >> i)) pixels[y+j][x+i] = color;
}

static int paint(int first, const char *line, int clicks) {
    struct win_rect area = {0,64,WIN_WIDTH,96};
    if (first) area = (struct win_rect){0,0,WIN_WIDTH,WIN_HEIGHT};
    for (unsigned y = area.y; y < area.y+area.h; y++)
        for (int x = 0; x < WIN_WIDTH; x++)
            pixels[y][x] = y >= 64 && y < 160 ? (clicks%2 ? 0x26554e : 0x2d415f) : 0x192331;
    if (first) {
        text(20,24,"Window demo   /   type or click",0xeff5ff);
        text(20,184,"Esc closes   /   Ctrl+Q exits",0xbfcde1);
    }
    text(20,85,line,0xffffff);
    char counter[] = "Clicks: 00";
    counter[8] += clicks/10;
    counter[9] += clicks%10;
    text(20,124,counter,0xace5ee);
    return win_present(&pixels[0][0],sizeof(pixels),&area);
}

int main(void) {
    char line[43] = {0};
    unsigned len = 0;
    int clicks = 0;
    if (win_open("Window demo") < 0 || paint(1,line,0) < 0) return 1;
    for (;;) {
        struct win_event e;
        int n = win_event(&e);
        if (n < 0) return 0; /* closed by the desktop */
        if (!n) { sys_sleep(10); continue; }
        if (e.input.type == INPUT_CLOSE) return win_close();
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
