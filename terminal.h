#ifndef TERMINAL_H
#define TERMINAL_H

#include <stdint.h>

enum vga_color {
    VGA_BLACK = 0,  VGA_BLUE = 1,        VGA_GREEN = 2,       VGA_CYAN = 3,
    VGA_RED = 4,    VGA_MAGENTA = 5,     VGA_BROWN = 6,       VGA_LIGHT_GREY = 7,
    VGA_DARK_GREY = 8, VGA_LIGHT_BLUE = 9, VGA_LIGHT_GREEN = 10, VGA_LIGHT_CYAN = 11,
    VGA_LIGHT_RED = 12, VGA_LIGHT_MAGENTA = 13, VGA_YELLOW = 14, VGA_WHITE = 15
};

void clear_screen(void);
void set_color(enum vga_color fg, enum vga_color bg);
void print_char(char c);
void print_string(const char *s);
void print_hex(uint32_t value);
void print_dec(uint32_t value);
void put_char_at(uint32_t row, uint32_t col, char c, uint8_t color);
void set_cursor(uint32_t row, uint32_t col);
void clear_line(uint32_t row);

struct tty_screen;
void terminal_mode(uint32_t mode);
void terminal_offscreen(int enable);
int terminal_snapshot(struct tty_screen *out);
void terminal_redraw(void);
void terminal_init(void);

uint32_t term_cols(void);
uint32_t term_rows(void);

void terminal_print_video_info(void);

#endif
