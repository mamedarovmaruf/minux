#ifndef SYSCALL_H
#define SYSCALL_H

#include <stdint.h>

/* int 0x80 ABI: eax = number, ebx/ecx/edx/esi = args, result in eax. */
enum {
    SYS_EXIT = 1,
    SYS_PUTC,
    SYS_WRITE,
    SYS_SET_COLOR,
    SYS_CLEAR,
    SYS_PUT_CHAR_AT,
    SYS_SET_CURSOR,
    SYS_CLEAR_LINE,
    SYS_TERM_SIZE,
    SYS_VIDEO_INFO,
    SYS_GETCHAR,
    SYS_HAS_CHAR,
    SYS_SLEEP,
    SYS_YIELD,
    SYS_UPTIME,
    SYS_SPAWN,
    SYS_KILL,
    SYS_PS,
    SYS_MEMINFO,
    SYS_FAT_READDIR,
    SYS_FAT_CREATE,
    SYS_FAT_READ,
    SYS_FAT_WRITE,
    SYS_FAT_APPEND,
    SYS_FAT_REMOVE,
    SYS_FAT_INFO,
    SYS_FAT_FORMAT,
    SYS_REBOOT,
    SYS_HALT,
    SYS_VIDEO_MODE,
    SYS_VIDEO_PRESENT,
    SYS_INPUT_EVENT,
    SYS_DISK_SECTORS,
    SYS_TTY_OPEN,
    SYS_TTY_READ,
    SYS_TTY_INPUT,
    SYS_POWEROFF,
    SYS_VIDEO_RECT,
    SYS_TTY_MODE,
    SYS_WIN_OPEN, SYS_WIN_PRESENT, SYS_WIN_EVENT, SYS_WIN_CLOSE,
    SYS_WM_READ, SYS_WM_SEND, SYS_WM_CLOSE, SYS_WM_BLIT,
    SYS_SPAWN_FILE, SYS_LAUNCH_FILE, SYS_WM_RESIZE, SYS_WIN_TILE,
    SYS_FAT_RENAME, SYS_FAT_COPY, SYS_FAT_TRASH_DELETE, SYS_FAT_TRASH_READDIR, SYS_FAT_TRASH_RESTORE, SYS_FAT_TRASH_REMOVE, SYS_FAT_TRASH_EMPTY, SYS_FAT_TRASH_HAS_ITEMS
};

/* Present exactly width * height packed 0x00RRGGBB words, top row first.
   bpp describes the display, not the user buffer. */
struct video_mode {
    uint32_t width, height, bpp;
};

enum { VIDEO_INVALID = -1, VIDEO_UNAVAILABLE = -2, VIDEO_BUSY = -3 };

/* One off-screen console for the display owner. Cells are VGA attribute:byte. */
#define TTY_COLS 88
#define TTY_ROWS 25
enum tty_mode { TTY_SHELL, TTY_EDITOR };
struct tty_screen {
    uint16_t cells[TTY_ROWS][TTY_COLS];
    uint32_t row, col, mode;
};

enum { INPUT_KEY = 1, INPUT_REL, INPUT_BUTTON, INPUT_CHAR, INPUT_POINTER, INPUT_CLOSE, INPUT_BLUR, INPUT_RESIZE };
enum { REL_X, REL_Y };
enum { BTN_LEFT, BTN_RIGHT, BTN_MIDDLE };
struct input_event {
    uint16_t type, code;    /* Set 1 (bit 8 for E0), axis or button */
    int32_t value;          /* key/button: 1 down, 0 up; axis: signed delta */
};

/* Shared scheduler bound. Each task can own at most one window. */
#define MAX_TASKS 16
#define TASK_NAME_MAX 16
#define SPAWN_NO_TASK (-2)
#define WIN_NO_MEMORY (-2)
#define WIN_WIDTH 384
#define WIN_HEIGHT 224
#define WIN_PIXELS (WIN_WIDTH * WIN_HEIGHT)
#define WIN_TITLE 24
#define WIN_MIN_WIDTH 320
#define WIN_MIN_HEIGHT 192
#define WIN_MAX_PIXELS (1920u * 1080u)
#define WIN_RESIZABLE 1u
#define WIN_STALE (-3) /* consume the outstanding resize before presenting */

struct win_rect { uint32_t x, y, w, h; };
struct win_event {
    struct input_event input;
    int32_t x, y; /* local pointer position, -1 for keyboard, width/height for resize */
};

/* Compositor only. Serial changes even if the same process reopens. */
struct win_update {
    uint32_t serial;
    char title[WIN_TITLE];
    char program[TASK_NAME_MAX]; /* Stable dock identity, independent of the window title. */
    struct win_rect dirty;
    uint32_t flags, width, height;
};

enum task_state {
    TASK_FREE, TASK_READY, TASK_SLEEP, TASK_WAIT_KEY, TASK_ZOMBIE,
    TASK_RUNNING                        /* only reported by SYS_PS */
};

#define LAUNCH_FILE_SIZE 13 /* FAT 8.3 and terminator */

struct psinfo {
    uint32_t pid;
    uint32_t state;
    char     name[TASK_NAME_MAX];
};

int desktop_active(void);
void syscall_release_video(int pid);
struct regs;
uint32_t syscall_handler(struct regs *r);       /* kernel side, called from isr_handler */

struct meminfo {
    uint32_t total_pages, free_pages;
    uint32_t heap_used, heap_free, heap_blocks;
    uint32_t reserved;      /* formerly the framebuffer address */
    uint32_t kernel_end;
};

#endif
