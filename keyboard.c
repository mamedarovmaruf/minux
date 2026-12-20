#include <stdint.h>
#include "keyboard.h"
#include "ps2.h"
#include "sched.h"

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

static void buffer_push(char c) {
    if (input_captured()) {
        input_push(INPUT_CHAR, 0, (uint8_t)c);
        return;
    }
    uint32_t next = (head + 1) & (BUF_SIZE - 1);
    if (next == tail) {
        return;
    }
    buffer[head] = c;
    head = next;
    sched_wake_key();               /* let blocked readers retry */
}

void keyboard_scancode(uint8_t sc) {
    if (sc == 0xE0) {
        extended = 1;
        return;
    }
    int was_extended = extended;
    if (was_extended) extended = 0;

    int released = sc & 0x80;
    uint8_t code = sc & 0x7F;

    input_push(INPUT_KEY, code | (was_extended ? 0x100 : 0), !released);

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
