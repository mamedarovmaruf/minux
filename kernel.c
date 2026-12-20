#include "terminal.h"
#include "idt.h"
#include "pic.h"
#include "ps2.h"
#include "ata.h"
#include "fat.h"
#include "video.h"
#include "pmm.h"
#include "paging.h"
#include "kheap.h"
#include "gdt.h"
#include "pit.h"
#include "sched.h"
#include "proc.h"
#include "multiboot.h"

/* QEMU prefixes the Multiboot command line with the kernel filename. */
static int console_requested(uint32_t magic, uint32_t info) {
    const struct mb_info *mb = (const struct mb_info *)(uintptr_t)info;
    if (magic != MULTIBOOT_BOOTLOADER_MAGIC || !mb || !(mb->flags & 4)) return 0;
    const char *s = (const char *)(uintptr_t)mb->cmdline;
    while (s && *s) {
        while (*s == ' ') s++;
        if (s[0] == 'm' && s[1] == 'o' && s[2] == 's' && (!s[3] || s[3] == ' ')) return 1;
        while (*s && *s != ' ') s++;
    }
    return 0;
}

/* Spawn with interrupts off: the timer must not see a half-built task. */
static int start_program(const char *name) {
    __asm__ volatile ("cli");
    int pid = proc_spawn(name);
    __asm__ volatile ("sti");
    return pid;
}

void kernel_main(uint32_t mb_magic, uint32_t mb_info) {
    int console = console_requested(mb_magic, mb_info);
    gdt_init();                      /* own GDT before anything else */
    video_init(mb_magic, mb_info);   
    terminal_init();
    clear_screen();

    set_color(VGA_WHITE, VGA_BLACK);
    print_string("MINUX\n");

    set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    print_string("Kernel loaded successfully.\n");
    terminal_print_video_info();

    pic_init();
    idt_init();
    print_string("IDT loaded, exception handlers active.\n");

    /* Memory: needs IDT first so a page fault shows a panic screen. */
    pmm_init(mb_magic, mb_info);
    int paged = (paging_init() == 0);
    if (paged) {
        kheap_init();
        print_dec(pmm_free_pages() * 4 / 1024);
        print_string(" MB free, paging and heap ready.\n");
    } else {
        set_color(VGA_YELLOW, VGA_BLACK);
        print_string("Paging disabled: no memory map.\n");
        set_color(VGA_LIGHT_GREEN, VGA_BLACK);
    }

    ps2_init();
    pit_init(100);                   /* 100 Hz system tick */
    sched_init();                    /* this boot context becomes the idle task */
    __asm__ volatile ("sti");
    print_string("Keyboard driver ready.\n");
    print_string("GDT loaded, timer running at ");
    print_dec(pit_hz());
    print_string(" Hz.\n");

    if (ata_init() == 0) {
        print_string("Disk found: ");
        print_dec(ata_sector_count() / 2048);
        print_string(" MB\n");

        int r = fat_mount();
        if (r == FAT_OK) {
            print_string("FAT16 filesystem mounted.\n");
        } else {
            set_color(VGA_YELLOW, VGA_BLACK);
            print_string(fat_strerror(r));
            print_string("\n");
        }
    } else {
        set_color(VGA_YELLOW, VGA_BLACK);
        print_string("No disk found.\n");
    }
    print_string("\n");

    set_color(VGA_LIGHT_GREY, VGA_BLACK);

    /* Try the desktop once. A failed launch, exit or user fault falls back to MOS. */
    int shell = -1;
    if (paged) {
        __asm__ volatile ("cli");
        input_capture(0);
        __asm__ volatile ("sti");
        if (!console && video_get()->graphics) shell = start_program("desktop");
        if (shell < 0) shell = start_program("mos");
        if (shell < 0) {
            set_color(VGA_YELLOW, VGA_BLACK);
            print_string("Cannot start the shell.\n");
            paged = 0;
        }
    } else {
        set_color(VGA_YELLOW, VGA_BLACK);
        print_string("User mode needs paging, shell not started.\n");
    }

    for (;;) {
        if (paged && !sched_alive(shell)) {
            shell = start_program("mos");
            if (shell < 0) paged = 0;
        }
        __asm__ volatile ("hlt");
    }
}
