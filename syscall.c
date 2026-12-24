#include "syscall.h"
#include "sched.h"
#include "proc.h"
#include "paging.h"
#include "pmm.h"
#include "kheap.h"
#include "kstring.h"
#include "terminal.h"
#include "keyboard.h"
#include "ps2.h"
#include "video.h"
#include "fat.h"
#include "ata.h"
#include "pit.h"
#include "io.h"
#include "panic.h"
#include "userbin.h"

extern char kernel_end;

/* ---- user pointer checks: ring 3 must never make the kernel touch
   memory outside its own mapped pages ---- */

static int user_range_ok(uint32_t addr, uint32_t len) {
    if (addr < USER_BASE || len > USER_STACK_TOP - USER_BASE) return 0;
    if (addr > USER_STACK_TOP - len) return 0;
    addrspace_t *as = sched_space();
    for (uint32_t p = addr & ~(PAGE_SIZE - 1); p < addr + len; p += PAGE_SIZE) {
        if (!paging_user_page(as, p)) return 0;
    }
    return 1;
}

/* Returns the string length, or -1 if it is not terminated within max. */
static int user_str_len(uint32_t addr, uint32_t max) {
    for (uint32_t i = 0; i < max; i++) {
        if ((i == 0 || ((addr + i) & (PAGE_SIZE - 1)) == 0) && !user_range_ok(addr + i, 1)) {
            return -1;
        }
        if (((const char *)(uintptr_t)addr)[i] == 0) return (int)i;
    }
    return -1;
}

#define NAME_MAX_LEN 64

static void machine_reboot(void) {
    __asm__ volatile ("cli");
    for (int i = 0; i < 1000; i++) {
        if (!(inb(0x64) & 2)) break;
    }
    outb(0x64, 0xFE);
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

/* QEMU pc (i440FX) exposes PIIX4 PM at 00:01.3. SeaBIOS sets its PMBASE.
   Only request S5 on this device. SYS_HALT retains its original semantics. */
static int machine_poweroff(void) {
    outl(0xcf8, 0x80000b00);
    if (inl(0xcfc) != 0x71138086) return -1;
    outl(0xcf8, 0x80000b40);
    uint16_t base = inl(0xcfc) & 0xffc0;
    if (!base) return -1;
    outw(base + 4, 1u << 13); /* PM1_CNT: SLP_TYP=0, SLP_EN */
    return -1; /* still running: report failure, never halt as a substitute */
}

static int video_owner, tty_pid, tty_active;
static uint8_t tty_keys[128];
static unsigned tty_head, tty_tail;

/* Syscalls and task teardown run with interrupts disabled. Never keep
   a user pointer across a context switch. */
#define WIN_QUEUE 64
#define PAGE_PIXELS (PAGE_SIZE / sizeof(uint32_t))
struct client {
    int pid;
    struct win_update update;
    uint32_t *pages[(WIN_MAX_PIXELS+PAGE_PIXELS-1)/PAGE_PIXELS];
    unsigned count, resize_pending;
    struct win_event events[WIN_QUEUE];
    unsigned head, tail;
};
/* One page list per live client, independent of the kernel heap size. */
static struct client *clients[MAX_TASKS];
static int allocation_failed;
static uint32_t serial;
static int compositor;

static int client_index(int pid) {
    for (int i = 0; i < MAX_TASKS; i++)
        if ((clients[i] ? clients[i]->pid : 0) == pid) return i;
    return -1;
}

static void trim_surface(struct client *w, unsigned count) {
    while (w->count > count) pmm_free((uintptr_t)w->pages[--w->count]);
}

static void release_client(int index) {
    if (index < 0 || !clients[index]) return;
    trim_surface(clients[index],0);
    kfree(clients[index]);
    clients[index] = 0;
}

/* Grow transactionally. A failed resize keeps the old pixels and geometry. */
static int resize_surface(struct client *w, unsigned width, unsigned height) {
    if (width < WIN_MIN_WIDTH || height < WIN_MIN_HEIGHT ||
        width > video_get()->width || height > video_get()->height ||
        width > WIN_MAX_PIXELS/height) return -1;
    unsigned count = (width*height+PAGE_PIXELS-1)/PAGE_PIXELS;
    unsigned old = w->count;
    while (w->count < count) {
        uint32_t page = pmm_alloc();
        if (!page) {
            trim_surface(w,old);
            return WIN_NO_MEMORY;
        }
        w->pages[w->count++] = (uint32_t *)page;
    }
    trim_surface(w,count);
    for (unsigned i = 0; i < count; i++) kmemset(w->pages[i],0,PAGE_SIZE);
    w->update.width = width;
    w->update.height = height;
    w->update.dirty = (struct win_rect){0,0,width,height};
    return 0;
}

static int valid_area(const struct client *w, struct win_rect r) {
    unsigned width = w->update.width, height = w->update.height;
    return r.w && r.h && r.x < width && r.y < height &&
           r.w <= width-r.x && r.h <= height-r.y;
}

/* User memory starts at the rectangle's first pixel. Kernel pages need
   not be contiguous, and a scanline may cross several page boundaries. */
static void copy_area(struct client *w, struct win_rect r, uint32_t *user,
                      unsigned stride, int upload) {
    for (unsigned y = 0; y < r.h; y++) {
        unsigned offset = (y+r.y)*w->update.width+r.x;
        for (unsigned x = 0; x < r.w;) {
            unsigned pos = (offset+x)%PAGE_PIXELS;
            unsigned n = PAGE_PIXELS-pos;
            if (n > r.w-x) n = r.w-x;
            uint32_t *p = w->pages[(offset+x)/PAGE_PIXELS]+pos;
            uint32_t *q = user+y*stride+x;
            if (upload) kmemcpy(p,q,n*4);
            else kmemcpy(q,p,n*4);
            x += n;
        }
    }
}

static void include_area(struct win_rect *d, struct win_rect r) {
    if (!d->w) { *d = r; return; }
    unsigned right = d->x+d->w, bottom = d->y+d->h;
    if (r.x < d->x) d->x = r.x;
    if (r.y < d->y) d->y = r.y;
    d->w = (right > r.x+r.w ? right : r.x+r.w) - d->x;
    d->h = (bottom > r.y+r.h ? bottom : r.y+r.h) - d->y;
}

static int window_call(int pid, unsigned op, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    if (!compositor) return -1;
    int index = client_index(pid);
    struct client *w = index < 0 ? 0 : clients[index];
    if (op == SYS_WIN_OPEN) {
        int n = user_str_len(a,WIN_TITLE);
        if ((b & ~WIN_RESIZABLE) || w || pid == compositor || pid == tty_pid || n < 1) return -1;
        const char *title = (const char *)a;
        for (int i = 0; i < n; i++)
            if (title[i] < 32 || title[i] > 126) return -1;
        index = client_index(0);
        if (index < 0 || !(w = kcalloc(sizeof(*w))) ||
            resize_surface(w,WIN_WIDTH,WIN_HEIGHT) < 0) {
            kfree(w);
            allocation_failed = 1;
            return WIN_NO_MEMORY;
        }
        clients[index] = w;
        w->pid = pid;
        if (++serial == 0) ++serial;
        w->update.serial = serial;
        kmemcpy(w->update.title,title,n+1);
        const char *program = sched_current()->name;
        kmemcpy(w->update.program,program,kstrlen(program)+1);
        w->update.flags = b;
        return 0;
    }
    if (op == SYS_WIN_CLOSE) {
        if (!w) return -1;
        release_client(index);
        return 0;
    }
    if (op == SYS_WIN_PRESENT || op == SYS_WIN_TILE) {
        if (!w || (a & 3) || !user_range_ok(c,sizeof(struct win_rect))) return -1;
        if (w->resize_pending) return WIN_STALE;
        struct win_rect r = *(const struct win_rect *)c;
        if (!valid_area(w,r)) return -1;
        int tile = op == SYS_WIN_TILE;
        unsigned stride = tile ? r.w : w->update.width;
        unsigned rows = tile ? r.h : w->update.height;
        if (b != stride*rows*4 || !user_range_ok(a,b)) return -1;
        unsigned offset = tile ? 0 : r.y*stride+r.x;
        copy_area(w,r,(uint32_t *)a+offset,stride,1);
        include_area(&w->update.dirty,r);
        return 0;
    }
    if (op == SYS_WIN_EVENT) {
        if (!w || !user_range_ok(a,sizeof(struct win_event))) return -1;
        /* Size changes cannot be lost to FIFO overflow or stale frames. */
        if (w->resize_pending) {
            *(struct win_event *)a = (struct win_event){{INPUT_RESIZE,0,0},
                                                      w->update.width,w->update.height};
            w->resize_pending = 0;
            return 1;
        }
        if (w->head == w->tail) return 0;
        *(struct win_event *)a = w->events[w->tail];
        w->tail = (w->tail+1)%WIN_QUEUE;
        return 1;
    }
    if (pid != compositor) return -1;
    if (op == SYS_WM_READ) {
        if (a >= MAX_TASKS) return -1;
        if (allocation_failed) {
            allocation_failed = 0;
            return WIN_NO_MEMORY;
        }
        w = clients[a];
        if (!w) return 0;
        if (!w->update.dirty.w) return 1;
        if (!user_range_ok(b,sizeof(w->update))) return -1;
        /* Metadata-only polls let the desktop compose directly from the
           live surface. Keep the original read-with-pixels ABI too. */
        if (c || d) {
            if ((c & 3) || d != w->update.width*w->update.height*4 || !user_range_ok(c,d)) return -1;
            struct win_rect r = w->update.dirty;
            copy_area(w,r,(uint32_t *)c+r.y*w->update.width+r.x,w->update.width,0);
        }
        kmemcpy((void *)b,&w->update,sizeof(w->update));
        w->update.dirty.w = 0;
        return 2;
    }
    for (int i = 0; i < MAX_TASKS; i++) {
        w = clients[i];
        if (!w || w->update.serial != a) continue;
        if (op == SYS_WM_CLOSE) { release_client(i); return 0; }
        if (op == SYS_WM_RESIZE) {
            if (!(w->update.flags & WIN_RESIZABLE)) return -1;
            if (b == w->update.width && c == w->update.height) return 0;
            int rc = resize_surface(w,b,c);
            if (rc < 0) return rc;
            w->resize_pending = 1;
            /* Drop old local coordinates, retaining keys and close requests. */
            unsigned out = w->tail;
            for (unsigned j = w->tail; j != w->head; j = (j+1)%WIN_QUEUE) {
                unsigned type = w->events[j].input.type;
                if (type == INPUT_POINTER || type == INPUT_BUTTON) continue;
                w->events[out] = w->events[j];
                out = (out+1)%WIN_QUEUE;
            }
            w->head = out;
            return 0;
        }
        if (op == SYS_WM_BLIT) {
            /* b points at the top-left destination pixel, c is row stride
               in pixels. Bound the stride before computing the byte span. */
            if ((b & 3) || !user_range_ok(d,sizeof(struct win_rect))) return -1;
            struct win_rect r = *(const struct win_rect *)d;
            if (!valid_area(w,r) || c < r.w || c > video_get()->width ||
                c > UINT32_MAX / 4 / r.h ||
                !user_range_ok(b,((r.h-1)*c+r.w)*4)) return -1;
            copy_area(w,r,(uint32_t *)b,c,0);
            return 0;
        }
        if (op != SYS_WM_SEND || !user_range_ok(b,sizeof(struct win_event))) return -1;
        struct win_event e = *(const struct win_event *)b;
        if (e.input.type == INPUT_POINTER || e.input.type == INPUT_BUTTON) {
            if ((unsigned)e.x >= w->update.width || (unsigned)e.y >= w->update.height) return -1;
        } else if (e.input.type != INPUT_KEY && e.input.type != INPUT_CHAR &&
                   e.input.type != INPUT_CLOSE && e.input.type != INPUT_BLUR) return -1;
        unsigned prev = (w->head+WIN_QUEUE-1)%WIN_QUEUE;
        if (e.input.type == INPUT_POINTER && w->head != w->tail &&
            w->events[prev].input.type == INPUT_POINTER) {
            w->events[prev] = e;
            return 0;
        }
        unsigned next = (w->head+1)%WIN_QUEUE;
        if (next == w->tail) w->tail = (w->tail+1)%WIN_QUEUE;
        w->events[w->head] = e;
        w->head = next;
        return 0;
    }
    return -1;
}

int desktop_active(void) { return compositor != 0; }

void syscall_release_video(int pid) {
    release_client(client_index(pid));
    if (pid == compositor) {
        compositor = 0;
        allocation_failed = 0;
        for (int i = 0; i < MAX_TASKS; i++) release_client(i);
    }
    if (pid == tty_pid) tty_pid = 0;
    if (video_owner != pid) return;
    video_owner = 0;
    if (tty_pid) sched_kill(tty_pid);
    if (tty_active) terminal_offscreen(0);
    else terminal_redraw();
    tty_active = 0;
    input_capture(0);
}

static int present(uint32_t addr, uint32_t bytes) {
    const struct video_info *v = video_get();
    if (!v->graphics) return VIDEO_UNAVAILABLE;
    int pid = sched_current()->pid;
    if (video_owner && video_owner != pid) return VIDEO_BUSY;
    if ((addr & 3) || v->width > UINT32_MAX / 4 / v->height ||
        bytes != v->width * v->height * 4 || !user_range_ok(addr, bytes))
        return VIDEO_INVALID;
    if (!video_owner) {
        video_owner = pid;
        if (!kstrcmp(sched_current()->name,"desktop")) compositor = pid;
        input_capture(1);
    }
    video_present((const uint32_t *)(uintptr_t)addr);
    return 0;
}

uint32_t syscall_handler(struct regs *r) {
    uint32_t a = r->ebx, b = r->ecx, c = r->edx, d = r->esi;
    int ret = 0;

    /* Keep background writers (including clock) off the owned display. */
    int pid = sched_current()->pid;
    if (video_owner && pid != tty_pid && ((r->eax >= SYS_PUTC && r->eax <= SYS_CLEAR_LINE) ||
                        r->eax == SYS_VIDEO_INFO)) {
        r->eax = VIDEO_BUSY;
        return (uint32_t)(uintptr_t)r;
    }

    switch (r->eax) {
    case SYS_WIN_OPEN: case SYS_WIN_PRESENT: case SYS_WIN_EVENT: case SYS_WIN_CLOSE:
    case SYS_WM_RESIZE: case SYS_WIN_TILE:
    case SYS_WM_READ: case SYS_WM_SEND: case SYS_WM_CLOSE: case SYS_WM_BLIT:
        ret = window_call(pid,r->eax,a,b,c,d);
        break;
    case SYS_EXIT:
        return sched_exit(r);

    /* terminal */
    case SYS_PUTC:
        print_char((char)a);
        break;
    case SYS_WRITE:
        if (!user_range_ok(a, b)) { ret = -1; break; }
        for (uint32_t i = 0; i < b; i++) print_char(((const char *)(uintptr_t)a)[i]);
        break;
    case SYS_SET_COLOR:
        set_color((enum vga_color)(a & 15), (enum vga_color)(b & 15));
        break;
    case SYS_CLEAR:
        clear_screen();
        break;
    case SYS_PUT_CHAR_AT:
        put_char_at(a, b, (char)c, (uint8_t)d);
        break;
    case SYS_SET_CURSOR:
        set_cursor(a, b);
        break;
    case SYS_CLEAR_LINE:
        clear_line(a);
        break;
    case SYS_TERM_SIZE:
        ret = (int)((term_cols() << 16) | (term_rows() & 0xFFFF));
        break;
    case SYS_VIDEO_INFO:
        terminal_print_video_info();
        break;

    case SYS_VIDEO_MODE: {
        const struct video_info *v = video_get();
        if (!v->graphics) { ret = VIDEO_UNAVAILABLE; break; }
        if (!user_range_ok(a, sizeof(struct video_mode))) { ret = VIDEO_INVALID; break; }
        *(struct video_mode *)(uintptr_t)a = (struct video_mode){v->width, v->height, v->bpp};
        break;
    }
    case SYS_VIDEO_PRESENT:
        ret = present(a, b);
        break;
    case SYS_VIDEO_RECT: {
        /* Same full-width source layout as PRESENT. Validate every accessed
           row before writing any pixels. Coordinates are packed as 16:16. */
        const struct video_info *v = video_get();
        uint32_t x = c >> 16, y = c & 65535, w = d >> 16, h = d & 65535;
        if (!v->graphics) { ret = VIDEO_UNAVAILABLE; break; }
        if (pid != video_owner) { ret = VIDEO_BUSY; break; }
        ret = VIDEO_INVALID;
        if (!w || !h || x >= v->width || y >= v->height ||
            w > v->width-x || h > v->height-y || (a & 3) ||
            v->width > UINT32_MAX / 4 / v->height || b != v->width*v->height*4 ||
            a < USER_BASE || a >= USER_STACK_TOP || b > USER_STACK_TOP-a) break;
        uint32_t row = 0;
        for (; row < h; row++)
            if (!user_range_ok(a + ((y+row)*v->width+x)*4, w*4)) break;
        if (row != h) break;
        video_present_rect((const uint32_t *)(uintptr_t)a, x, y, w, h);
        ret = 0;
        break;
    }
    case SYS_INPUT_EVENT:
        if (video_owner != sched_current()->pid) { ret = VIDEO_BUSY; break; }
        if (!user_range_ok(a, sizeof(struct input_event))) { ret = VIDEO_INVALID; break; }
        ret = input_poll((struct input_event *)(uintptr_t)a);
        break;
    case SYS_DISK_SECTORS:
        ret = (int)ata_sector_count();
        break;

    /* Only the current presenter may start and drive the single console.
       Spawn and attachment are atomic under the syscall interrupt gate. */
    case SYS_TTY_OPEN:
        if (pid != video_owner || tty_pid) { ret = -1; break; }
        ret = proc_spawn("mos");
        if (ret > 0) {
            tty_pid = ret;
            tty_head = tty_tail = 0;
            tty_active = 1;
            terminal_offscreen(1);
        }
        break;
    case SYS_TTY_MODE:
        if (pid != tty_pid || a > TTY_EDITOR) { ret = -1; break; }
        terminal_mode(a);
        break;
    case SYS_TTY_READ:
        if (pid != video_owner || !tty_pid || !user_range_ok(a, sizeof(struct tty_screen))) {
            ret = -1;
            break;
        }
        ret = terminal_snapshot((struct tty_screen *)(uintptr_t)a);
        break;
    case SYS_TTY_INPUT: {
        unsigned next = (tty_head + 1) % sizeof(tty_keys);
        if (pid != video_owner || !tty_pid || next == tty_tail) { ret = -1; break; }
        tty_keys[tty_head] = (uint8_t)a;
        tty_head = next;
        sched_wake_key();
        break;
    }

    /* keyboard: no data yet -> block and run the syscall again later */
    case SYS_GETCHAR: {
        if (pid == tty_pid) {
            if (tty_head == tty_tail) return sched_wait_key(r);
            ret = tty_keys[tty_tail];
            tty_tail = (tty_tail + 1) % sizeof(tty_keys);
            break;
        }
        if (compositor) { ret = -1; break; }
        int ch = keyboard_read_nowait();
        if (ch < 0) return sched_wait_key(r);
        ret = ch;
        break;
    }
    case SYS_HAS_CHAR:
        ret = pid == tty_pid ? tty_head != tty_tail : !compositor && keyboard_has_char();
        break;

    /* time and tasks */
    case SYS_SLEEP:
        if (a > 3600000u) a = 3600000u;
        r->eax = 0;
        return sched_sleep(r, (a * pit_hz() + 999) / 1000);
    case SYS_YIELD:
        r->eax = 0;
        return sched_yield(r);
    case SYS_UPTIME:
        ret = (int)pit_uptime_ms();
        break;
    case SYS_SPAWN_FILE: {
        int n = user_str_len(b, LAUNCH_FILE_SIZE);
        if (n < 1 || user_str_len(a, TASK_NAME_MAX) < 1) { ret = -1; break; }
        ret = proc_spawn((const char *)a);
        if (ret > 0) sched_set_launch_file(ret, (const char *)b, n+1);
        break;
    }
    case SYS_LAUNCH_FILE:
        if (!user_range_ok(a, LAUNCH_FILE_SIZE)) { ret = -1; break; }
        kmemcpy((void *)a, sched_current()->launch_file, LAUNCH_FILE_SIZE);
        break;
    case SYS_SPAWN:
        ret = user_str_len(a, TASK_NAME_MAX) < 0 ? -1 : proc_spawn((const char *)(uintptr_t)a);
        break;
    case SYS_KILL:
        /* Keep MOS process management, but clients cannot kill the desktop
           or other clients. The desktop itself owns console teardown. */
        if (compositor && ((int)a == compositor || (pid != compositor && pid != tty_pid)))
            ret = -1;
        else ret = sched_kill((int)a);
        break;
    case SYS_PS:
        if (b == 0 || b > MAX_TASKS || !user_range_ok(a, b * sizeof(struct psinfo))) { ret = -1; break; }
        ret = sched_ps((struct psinfo *)(uintptr_t)a, (int)b);
        break;
    case SYS_MEMINFO: {
        if (!user_range_ok(a, sizeof(struct meminfo))) { ret = -1; break; }
        struct meminfo *m = (struct meminfo *)(uintptr_t)a;
        m->total_pages = pmm_total_pages();
        m->free_pages  = pmm_free_pages();
        kheap_stats(&m->heap_used, &m->heap_free, &m->heap_blocks);
        m->reserved    = 0;
        m->kernel_end  = (uint32_t)(uintptr_t)&kernel_end;
        break;
    }

    /* filesystem */
    case SYS_FAT_READDIR:
        if (!user_range_ok(a, sizeof(uint32_t)) || !user_range_ok(b, sizeof(struct fat_entry))) { ret = -1; break; }
        ret = fat_readdir((uint32_t *)(uintptr_t)a, (struct fat_entry *)(uintptr_t)b);
        break;
    case SYS_FAT_CREATE:
        if (user_str_len(a, NAME_MAX_LEN) < 0) { ret = FAT_ERR_NAME; break; }
        ret = fat_create((const char *)(uintptr_t)a);
        break;
    case SYS_FAT_RENAME:
    case SYS_FAT_COPY:
        if (user_str_len(a, FAT_NAME_MAX+1) < 0 || user_str_len(b, FAT_NAME_MAX+1) < 0) {
            ret = FAT_ERR_NAME;
            break;
        }
        ret = r->eax == SYS_FAT_COPY
            ? fat_copy((const char *)(uintptr_t)a, (const char *)(uintptr_t)b)
            : fat_rename((const char *)(uintptr_t)a, (const char *)(uintptr_t)b);
        break;
    case SYS_FAT_REMOVE:
        if (user_str_len(a, NAME_MAX_LEN) < 0) { ret = FAT_ERR_NAME; break; }
        ret = fat_remove((const char *)(uintptr_t)a);
        break;
    case SYS_FAT_TRASH_DELETE:
        if (user_str_len(a, FAT_NAME_MAX+1) < 0) { ret = FAT_ERR_NAME; break; }
        ret = fat_trash_delete((const char *)(uintptr_t)a);
        break;
    case SYS_FAT_TRASH_READDIR:
        if (!user_range_ok(a, sizeof(uint32_t)) || !user_range_ok(b, sizeof(struct fat_trash_entry))) { ret = -1; break; }
        ret = fat_trash_readdir((uint32_t *)(uintptr_t)a, (struct fat_trash_entry *)(uintptr_t)b);
        break;
    case SYS_FAT_TRASH_RESTORE:
        if (user_str_len(a, FAT_NAME_MAX+1) < 0 || user_str_len(b, FAT_NAME_MAX+1) < 0) { ret = FAT_ERR_NAME; break; }
        ret = fat_trash_restore((const char *)(uintptr_t)a, (const char *)(uintptr_t)b);
        break;
    case SYS_FAT_TRASH_REMOVE:
        if (user_str_len(a, FAT_NAME_MAX+1) < 0) { ret = FAT_ERR_NAME; break; }
        ret = fat_trash_remove((const char *)(uintptr_t)a);
        break;
    case SYS_FAT_TRASH_EMPTY:
        ret = fat_trash_empty();
        break;
    case SYS_FAT_TRASH_HAS_ITEMS:
        ret = fat_trash_has_items();
        break;
    case SYS_FAT_READ:      /* name, offset, buf, len */
        if (user_str_len(a, NAME_MAX_LEN) < 0 || !user_range_ok(c, d)) { ret = FAT_ERR_NAME; break; }
        ret = fat_read((const char *)(uintptr_t)a, b, (void *)(uintptr_t)c, d);
        break;
    case SYS_FAT_WRITE:     /* name, data, len */
        if (user_str_len(a, NAME_MAX_LEN) < 0 || !user_range_ok(b, c)) { ret = FAT_ERR_NAME; break; }
        ret = fat_write((const char *)(uintptr_t)a, (const void *)(uintptr_t)b, c);
        break;
    case SYS_FAT_APPEND:
        if (user_str_len(a, NAME_MAX_LEN) < 0 || !user_range_ok(b, c)) { ret = FAT_ERR_NAME; break; }
        ret = fat_append((const char *)(uintptr_t)a, (const void *)(uintptr_t)b, c);
        break;
    case SYS_FAT_INFO:
        if (!user_range_ok(a, sizeof(struct fat_info))) { ret = -1; break; }
        ret = fat_get_info((struct fat_info *)(uintptr_t)a);
        break;
    case SYS_FAT_FORMAT:
        ret = fat_format();
        break;

    /* machine */
    case SYS_POWEROFF:
        ret = machine_poweroff();
        break;
    case SYS_REBOOT:
        machine_reboot();
        break;
    case SYS_HALT:
        for (;;) {
            __asm__ volatile ("cli; hlt");
        }
        break;

    default:
        ret = -1;
        break;
    }

    r->eax = (uint32_t)ret;
    return (uint32_t)(uintptr_t)r;
}
