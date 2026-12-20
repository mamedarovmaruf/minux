#include <stdint.h>
#include "mos.h"
#include "terminal.h"
#include "keyboard.h"
#include "kstring.h"
#include "fat.h"
#include "mino.h"
#include "ulib.h"

#define LINE_MAX 128
#define ARGS_MAX 16

typedef void (*mos_cmd_fn)(int argc, char **argv);

struct mos_cmd {
    const char *name;
    const char *help;
    mos_cmd_fn fn;
};

static void cmd_bars(int argc, char **argv);
static void cmd_help(int argc, char **argv);
static void cmd_clear(int argc, char **argv);
static void cmd_echo(int argc, char **argv);
static void cmd_mos(int argc, char **argv);
static void cmd_mem(int argc, char **argv);
static void cmd_video(int argc, char **argv);
static void cmd_ls(int argc, char **argv);
static void cmd_cat(int argc, char **argv);
static void cmd_touch(int argc, char **argv);
static void cmd_write(int argc, char **argv);
static void cmd_append(int argc, char **argv);
static void cmd_rm(int argc, char **argv);
static void cmd_df(int argc, char **argv);
static void cmd_format(int argc, char **argv);
static void cmd_reboot(int argc, char **argv);
static void cmd_halt(int argc, char **argv);
static void cmd_mino(int argc, char **argv);
static void cmd_uptime(int argc, char **argv);
static void cmd_ps(int argc, char **argv);
static void cmd_spawn(int argc, char **argv);
static void cmd_kill(int argc, char **argv);

static const struct mos_cmd commands[] = {
    { "help",   "show this list",                  cmd_help   },
    { "fetch",  "show Minux and system information", cmd_fetch  },
    { "bars",   "test graphics (Esc to return)",    cmd_bars   },
    { "clear",  "clear the screen",                cmd_clear  },
    { "echo",   "print arguments",                 cmd_echo   },
    { "mos",    "show shell information",          cmd_mos    },
    { "mem",    "show memory information",         cmd_mem    },
    { "video",  "show display mode and resolution", cmd_video  },
    { "ls",     "list files",                      cmd_ls     },
    { "cat",    "print a file",                    cmd_cat    },
    { "touch",  "create an empty file",            cmd_touch  },
    { "write",  "write text to a file",            cmd_write  },
    { "append", "append a line to a file",         cmd_append },
    { "rm",     "delete a file",                   cmd_rm     },
    { "df",     "show disk usage",                 cmd_df     },
    { "format", "format the disk (format yes)",    cmd_format },
    { "reboot", "restart the computer",            cmd_reboot },
    { "halt",   "stop the system",                 cmd_halt   },
    { "mino",   "edit a text file",                 cmd_mino   },
    { "uptime", "show time since boot",            cmd_uptime },
    { "ps",     "list running programs",           cmd_ps     },
    { "spawn",  "start a program (e.g. clock)",    cmd_spawn  },
    { "kill",   "stop a program by pid",           cmd_kill   },
};

#define CMD_COUNT ((int)(sizeof(commands) / sizeof(commands[0])))

static void prompt(void) {
    set_color(VGA_LIGHT_CYAN, VGA_BLACK);
    print_string("mos");
    set_color(VGA_WHITE, VGA_BLACK);
    print_string("> ");
    set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

static void banner(void) {
    set_color(VGA_WHITE, VGA_BLACK);
    print_string("MOS ");
    print_string(MOS_VERSION);
    print_string(" - Minux Shell\n");
    set_color(VGA_LIGHT_GREY, VGA_BLACK);
    print_string("Type 'help' for a list of commands.\n\n");
}

static void fail(const char *cmd, const char *msg) {
    set_color(VGA_LIGHT_RED, VGA_BLACK);
    print_string(cmd);
    print_string(": ");
    print_string(msg);
    print_char('\n');
    set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

static uint32_t join_args(int argc, char **argv, int start, char *buf) {
    uint32_t len = 0;
    for (int i = start; i < argc; i++) {
        if (i > start) {
            buf[len++] = ' ';
        }
        uint32_t n = kstrlen(argv[i]);
        kmemcpy(buf + len, argv[i], n);
        len += n;
    }
    buf[len++] = '\n';
    return len;
}

static void cmd_help(int argc, char **argv) {
    (void)argc;
    (void)argv;
    for (int i = 0; i < CMD_COUNT; i++) {
        print_string("  ");
        print_string(commands[i].name);
        int pad = 8 - (int)kstrlen(commands[i].name);
        while (pad-- > 0) {
            print_char(' ');
        }
        print_string(commands[i].help);
        print_char('\n');
    }
}

static void cmd_clear(int argc, char **argv) {
    (void)argc;
    (void)argv;
    clear_screen();
}

static void cmd_echo(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) {
            print_char(' ');
        }
        print_string(argv[i]);
    }
    print_char('\n');
}

static void cmd_mos(int argc, char **argv) {
    (void)argc;
    (void)argv;
    banner();
}

static void cmd_mem(int argc, char **argv) {
    (void)argc;
    (void)argv;
    struct meminfo m;
    sys_meminfo(&m);
    print_string("RAM:    "); print_dec(m.total_pages * 4 / 1024); print_string(" MB total, ");
    print_dec(m.free_pages * 4 / 1024); print_string(" MB free\n");
    print_string("Heap:   "); print_dec(m.heap_used); print_string(" B used, ");
    print_dec(m.heap_free); print_string(" B free, "); print_dec(m.heap_blocks); print_string(" blocks\n");
    print_string("Kernel: ends at "); print_hex(m.kernel_end); print_char('\n');
}

static void cmd_uptime(int argc, char **argv) {
    (void)argc;
    (void)argv;
    uint32_t ms = sys_uptime_ms();
    uint32_t s = ms / 1000;
    print_dec(s / 3600); print_string("h ");
    print_dec(s / 60 % 60); print_string("m ");
    print_dec(s % 60); print_string("s (");
    print_dec(ms); print_string(" ms)\n");
}

static void cmd_ps(int argc, char **argv) {
    (void)argc;
    (void)argv;
    static const char *states[] = { "free", "ready", "sleep", "wait key", "zombie", "running" };
    struct psinfo list[16];
    int n = sys_ps(list, 16);
    print_string("  PID  STATE     NAME\n");
    for (int i = 0; i < n; i++) {
        const char *st = states[list[i].state < 6 ? list[i].state : 0];
        print_string("  ");
        print_dec(list[i].pid);
        print_string(list[i].pid < 10 ? "    " : "   ");
        print_string(st);
        int pad = 10 - (int)kstrlen(st);
        while (pad-- > 0) {
            print_char(' ');
        }
        print_string(list[i].name);
        print_char('\n');
    }
}

static void cmd_bars(int argc, char **argv) {
    (void)argc;
    (void)argv;
    struct video_mode mode;
    if (sys_video_mode(&mode) < 0) {
        fail("bars", "graphics unavailable in text mode");
        return;
    }
    int pid = sys_spawn("bars");
    if (pid < 0) {
        fail("bars", "cannot start program");
        return;
    }
    /* Print the next prompt only after the foreground program finishes. */
    for (;;) {
        struct psinfo list[16];
        int n = sys_ps(list, 16);
        int i = 0;
        while (i < n && list[i].pid != (uint32_t)pid) i++;
        if (i >= n || list[i].state == TASK_ZOMBIE) return;
        sys_sleep(20);
    }
}

static void cmd_spawn(int argc, char **argv) {
    if (argc < 2) {
        fail("spawn", "usage: spawn <program>");
        return;
    }
    int pid = sys_spawn(argv[1]);
    if (pid < 0) {
        fail("spawn", "no such program or out of memory");
        return;
    }
    print_string("started, pid ");
    print_dec((uint32_t)pid);
    print_char('\n');
}

static void cmd_kill(int argc, char **argv) {
    if (argc < 2) {
        fail("kill", "usage: kill <pid>");
        return;
    }
    uint32_t pid = 0;
    for (const char *p = argv[1]; *p; p++) {
        if (*p < '0' || *p > '9') {
            fail("kill", "pid must be a number");
            return;
        }
        pid = pid * 10 + (uint32_t)(*p - '0');
    }
    if (sys_kill((int)pid) < 0) {
        fail("kill", "no such program");
    }
}

static void cmd_video(int argc, char **argv) {
    (void)argc;
    (void)argv;
    terminal_print_video_info();
}

static void cmd_ls(int argc, char **argv) {
    (void)argc;
    (void)argv;
    uint32_t cursor = 0;
    struct fat_entry e;
    int count = 0;
    int r;

    while ((r = fat_readdir(&cursor, &e)) > 0) {
        print_string("  ");
        print_string(e.name);
        int pad = FAT_NAME_MAX + 2 - (int)kstrlen(e.name);
        while (pad-- > 0) {
            print_char(' ');
        }
        if (e.is_dir) {
            print_string("<DIR>");
        } else {
            print_dec(e.size);
            print_string(" bytes");
        }
        print_char('\n');
        count++;
    }
    if (r < 0) {
        fail("ls", fat_strerror(r));
        return;
    }
    print_dec((uint32_t)count);
    print_string(" file(s)\n");
}

static void cmd_cat(int argc, char **argv) {
    if (argc < 2) {
        fail("cat", "usage: cat <file>");
        return;
    }
    char buf[512];
    char last = '\n';
    uint32_t off = 0;
    int n;

    while ((n = fat_read(argv[1], off, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++) {
            print_char(buf[i]);
        }
        last = buf[n - 1];
        off += (uint32_t)n;
    }
    if (n < 0) {
        fail("cat", fat_strerror(n));
        return;
    }
    if (last != '\n') {
        print_char('\n');
    }
}

static void cmd_touch(int argc, char **argv) {
    if (argc < 2) {
        fail("touch", "usage: touch <file>");
        return;
    }
    int r = fat_create(argv[1]);
    if (r != FAT_OK && r != FAT_ERR_EXISTS) {
        fail("touch", fat_strerror(r));
    }
}

static void cmd_write(int argc, char **argv) {
    if (argc < 3) {
        fail("write", "usage: write <file> <text>");
        return;
    }
    char buf[LINE_MAX + 2];
    uint32_t len = join_args(argc, argv, 2, buf);
    int r = fat_write(argv[1], buf, len);
    if (r != FAT_OK) {
        fail("write", fat_strerror(r));
    }
}

static void cmd_append(int argc, char **argv) {
    if (argc < 3) {
        fail("append", "usage: append <file> <text>");
        return;
    }
    char buf[LINE_MAX + 2];
    uint32_t len = join_args(argc, argv, 2, buf);
    int r = fat_append(argv[1], buf, len);
    if (r != FAT_OK) {
        fail("append", fat_strerror(r));
    }
}

static void cmd_rm(int argc, char **argv) {
    if (argc < 2) {
        fail("rm", "usage: rm <file>");
        return;
    }
    int r = fat_remove(argv[1]);
    if (r != FAT_OK) {
        fail("rm", fat_strerror(r));
    }
}

static void cmd_df(int argc, char **argv) {
    (void)argc;
    (void)argv;
    struct fat_info info;
    int r = fat_get_info(&info);
    if (r != FAT_OK) {
        fail("df", fat_strerror(r));
        return;
    }
    uint32_t total_kb = info.total_clusters * (info.cluster_bytes / 1024);
    uint32_t free_kb = info.free_clusters * (info.cluster_bytes / 1024);

    print_string("Disk:  ");
    print_dec(info.disk_sectors / 2);
    print_string(" KB\n");
    print_string("Total: ");
    print_dec(total_kb);
    print_string(" KB\n");
    print_string("Used:  ");
    print_dec(total_kb - free_kb);
    print_string(" KB\n");
    print_string("Free:  ");
    print_dec(free_kb);
    print_string(" KB\n");
}

static void cmd_format(int argc, char **argv) {
    if (argc < 2 || kstrcmp(argv[1], "yes") != 0) {
        fail("format", "this erases all files, run 'format yes' to confirm");
        return;
    }
    int r = fat_format();
    if (r != FAT_OK) {
        fail("format", fat_strerror(r));
        return;
    }
    print_string("Disk formatted as FAT16.\n");
}

static void cmd_reboot(int argc, char **argv) {
    (void)argc;
    (void)argv;
    print_string("Rebooting...\n");
    sys_reboot();
}

static void cmd_halt(int argc, char **argv) {
    (void)argc;
    (void)argv;
    print_string("System halted.\n");
    sys_halt();
}

static void cmd_mino(int argc, char **argv) {
    sys_tty_mode(TTY_EDITOR);
    mino_run(argc > 1 ? argv[1] : 0);
    sys_tty_mode(TTY_SHELL);
}

static int tokenize(char *line, char **argv) {
    int argc = 0;
    char *p = line;
    while (*p) {
        while (*p == ' ' || *p == '\t') {
            *p++ = 0;
        }
        if (!*p) {
            break;
        }
        if (argc < ARGS_MAX) {
            argv[argc++] = p;
        }
        while (*p && *p != ' ' && *p != '\t') {
            p++;
        }
    }
    return argc;
}

static void execute(char *line) {
    char *argv[ARGS_MAX];
    int argc = tokenize(line, argv);
    if (argc == 0) {
        return;
    }
    for (int i = 0; i < CMD_COUNT; i++) {
        if (kstrcmp(argv[0], commands[i].name) == 0) {
            commands[i].fn(argc, argv);
            return;
        }
    }
    set_color(VGA_LIGHT_RED, VGA_BLACK);
    print_string("mos: unknown command: ");
    print_string(argv[0]);
    print_char('\n');
    set_color(VGA_LIGHT_GREY, VGA_BLACK);
}

/* Called only at the shell prompt. The command line stays on the MOS stack. */
static void launch_editor(void) {
    char filename[13];
    unsigned len = 0;
    if (sys_tty_mode(TTY_FILENAME) < 0) return;
    clear_screen();
    print_string("Mino  /  Open or create a file (8.3)   [Esc to cancel]\n\nFilename: ");
    for (;;) {
        char c = keyboard_getchar();
        if (c == 27 || c == 3) break;
        if (c == '\n' && len) {
            filename[len] = 0;
            sys_tty_mode(TTY_EDITOR);
            mino_run(filename);
            break;
        }
        if (c == '\b' && len) {
            len--;
            print_char(c);
        } else if (c > 32 && c < 127 && len < sizeof(filename)-1) {
            filename[len++] = c;
            print_char(c);
        }
    }
    sys_tty_mode(TTY_SHELL);
}

void mos_run(void) {
    char line[LINE_MAX];
    uint32_t len = 0;

    banner();
    prompt();

    for (;;) {
        char c = keyboard_getchar();

        if ((uint8_t)c == TTY_OPEN_EDITOR) {
            launch_editor();
        } else if (c == '\n') {
            print_char('\n');
            line[len] = 0;
            execute(line);
            len = 0;
            prompt();
        } else if (c == '\b') {
            if (len > 0) {
                len--;
                print_char('\b');
            }
        } else if (c == 3) {
            print_string("^C\n");
            len = 0;
            prompt();
        } else if (c >= 32 && c < 127) {
            if (len < LINE_MAX - 1) {
                line[len++] = c;
                print_char(c);
            }
        }
    }
}
