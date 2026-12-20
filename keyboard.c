#include <stdint.h>
#include "keyboard.h"
#include "irq.h"
#include "pic.h"
#include "io.h"
#include "sched.h"

#define KBD_DATA 0x60
#define KBD_STATUS 0x64
#define BUF_SIZE 256

static const char map_normal[58] = {
    0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
    0, 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
    0, '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,
    '*', 0, ' '
};

static const char map_shift[58] = {
    0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
    0, 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
    0, '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0,
    '*', 0, ' '
};

static volatile char buffer[BUF_SIZE];
static volatile uint32_t head = 0;
static volatile uint32_t tail = 0;

static int shift_down = 0;
static int ctrl_down = 0;
static int caps_on = 0;
static int extended = 0;

/* IRQ1 and the syscall gate both run with interrupts disabled. */
static struct input_event events[BUF_SIZE];
static uint32_t event_head, event_tail;
static int captured;

void keyboard_capture(int enabled) {
    captured = enabled;
    event_head = event_tail = 0;
}

int keyboard_event(struct input_event *out) {
    if (event_head == event_tail) return 0;
    *out = events[event_tail];
    event_tail = (event_tail + 1) % BUF_SIZE;
    return 1;
}

static void buffer_push(char c) {
    if (captured) return;
    uint32_t next = (head + 1) & (BUF_SIZE - 1);
    if (next == tail) {
        return;
    }
    buffer[head] = c;
    head = next;
    sched_wake_key();               /* let blocked readers retry */
}

static void keyboard_irq(struct regs *r) {
    (void)r;
    uint8_t sc = inb(KBD_DATA);

    if (sc == 0xE0) {
        extended = 1;
        return;
    }
    int was_extended = extended;
    if (was_extended) extended = 0;

    int released = sc & 0x80;
    uint8_t code = sc & 0x7F;

    if (captured) {
        uint32_t next = (event_head + 1) % BUF_SIZE;
        if (next == event_tail) event_tail = (event_tail + 1) % BUF_SIZE;
        events[event_head] = (struct input_event){
            INPUT_KEY, code | (was_extended ? 0x100 : 0), !released
        };
        event_head = next;
    }

    if (was_extended) {
        if (released) return;
        switch (code) {
            case 0x48: buffer_push(KEY_UP); return;
            case 0x50: buffer_push(KEY_DOWN); return;
            case 0x4B: buffer_push(KEY_LEFT); return;
            case 0x4D: buffer_push(KEY_RIGHT); return;
            case 0x47: buffer_push(KEY_HOME); return;
            case 0x4F: buffer_push(KEY_END); return;
            case 0x49: buffer_push(KEY_PGUP); return;
            case 0x51: buffer_push(KEY_PGDN); return;
            case 0x53: buffer_push(KEY_DELETE); return;
            default: return;
        }
    }

    switch (code) {
        case 0x2A:
        case 0x36:
            shift_down = !released;
            return;
        case 0x1D:
            ctrl_down = !released;
            return;
        case 0x3A:
            if (!released) {
                caps_on = !caps_on;
            }
            return;
        default:
            break;
    }

    if (released || code >= sizeof(map_normal)) {
        return;
    }

    char c = map_normal[code];
    if (!c) {
        return;
    }

    if (c >= 'a' && c <= 'z') {
        if (shift_down ^ caps_on) {
            c = (char)(c - 'a' + 'A');
        }
        if (ctrl_down) {
            c = (char)(c & 0x1F);
        }
    } else if (shift_down) {
        c = map_shift[code];
    }

    buffer_push(c);
}

void keyboard_init(void) {
    while (inb(KBD_STATUS) & 1) {
        (void)inb(KBD_DATA);
    }
    irq_install_handler(1, keyboard_irq);
    pic_unmask(1);
}

int keyboard_has_char(void) {
    return head != tail;
}

int keyboard_read_nowait(void) {
    if (head == tail) {
        return -1;
    }
    char c = buffer[tail];
    tail = (tail + 1) & (BUF_SIZE - 1);
    return (uint8_t)c;
}

char keyboard_getchar(void) {
    for (;;) {
        __asm__ volatile ("cli");
        if (head != tail) {
            char c = buffer[tail];
            tail = (tail + 1) & (BUF_SIZE - 1);
            __asm__ volatile ("sti");
            return c;
        }
        __asm__ volatile ("sti; hlt");
    }
}
