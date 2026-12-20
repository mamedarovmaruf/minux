#include <cpuid.h>
#include "mos.h"
#include "gremlin.h"
#include "kstring.h"
#include "terminal.h"
#include "ulib.h"

static const char *cpu_brand(void) {
    static uint32_t words[13];
    if (__get_cpuid_max(0x80000000u, 0) < 0x80000004u) return "unavailable";
    for (unsigned i = 0; i < 3; i++) {
        uint32_t *p = words + 4 * i;
        __cpuid(0x80000002u + i, p[0], p[1], p[2], p[3]);
    }
    char *s = (char *)words;
    while (*s == ' ') s++;
    for (int i = (int)kstrlen(s) - 1; i >= 0 && s[i] == ' '; i--) s[i] = 0;
    return *s ? s : "unavailable";
}

static void logo_row(int y) {
    for (int x = 0; x < GREMLIN_W; x++) {
        char c = gremlin_art[y][x];
        if (c != ' ')
            set_color(c == 'K' ? VGA_DARK_GREY : c == 'G' ? VGA_LIGHT_CYAN : VGA_WHITE, VGA_BLACK);
        print_char(c == ' ' ? ' ' : 'M');
    }
    set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

static const char *const labels[] = {"OS", "Shell", "Arch", "CPU", "RAM", "Uptime", "Display", "Disk"};
#define FIELD_COUNT (sizeof(labels) / sizeof(labels[0]))

static void field(unsigned i, const char *cpu) {
    set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    print_string(labels[i]);
    print_string(": ");
    set_color(VGA_LIGHT_GREY, VGA_BLACK);
    switch (i) {
    case 0: print_string("Minux"); break;
    case 1: print_string("MOS " MOS_VERSION); break;
    case 2: print_string("x86 (32-bit)"); break;
    case 3: print_string(cpu); break;
    case 4: {
        struct meminfo m;
        sys_meminfo(&m);
        print_dec((m.total_pages - m.free_pages) * 4);
        print_string(" / ");
        print_dec(m.total_pages * 4);
        print_string(" KiB");
        break;
    }
    case 5: {
        uint32_t s = sys_uptime_ms() / 1000;
        print_dec(s / 3600); print_string("h ");
        print_dec(s / 60 % 60); print_string("m ");
        print_dec(s % 60); print_char('s');
        break;
    }
    case 6: {
        struct video_mode v;
        if (sys_video_mode(&v) < 0) {
            print_string("VGA text");
            break;
        }
        print_dec(v.width); print_char('x'); print_dec(v.height);
        print_string(" @ "); print_dec(v.bpp); print_string(" bpp");
        break;
    }
    case 7: {
        uint32_t sectors = sys_disk_sectors();
        if (!sectors) print_string("unavailable");
        else if (sectors % 2048 == 0) {
            print_dec(sectors / 2048);
            print_string(" MiB");
        } else {
            print_dec(sectors);
            print_string(" x 512 B");
        }
        break;
    }
    }
}

void cmd_fetch(int argc, char **argv) {
    (void)argc;
    (void)argv;
    const char *cpu = cpu_brand();
    /* Leave one spare cell to avoid the terminal auto-wrapping. */
    unsigned width = 5 + kstrlen(cpu);
    if (width < 32) width = 32;
    int side = term_cols() > GREMLIN_W + 2 + width;
    for (unsigned y = 0; y < GREMLIN_H; y++) {
        logo_row(y);
        if (side && y < FIELD_COUNT) {
            print_string("  ");
            field(y, cpu);
        }
        print_char('\n');
    }
    if (!side) {
        for (unsigned i = 0; i < FIELD_COUNT; i++) {
            field(i, cpu);
            print_char('\n');
        }
    }
}
