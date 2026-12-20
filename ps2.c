#include "ps2.h"
#include "keyboard.h"
#include "irq.h"
#include "pic.h"
#include "io.h"
#include "pointer.h"

#define DATA 0x60
#define STATUS 0x64
#define COMMAND 0x64
#define OUTPUT_FULL 1
#define INPUT_FULL 2
#define AUX_DATA 0x20
#define POLL_LIMIT 50000
#define EVENT_COUNT 256

/* Both IRQs and the syscall gate run with interrupts disabled. */
static struct input_event events[EVENT_COUNT];
static unsigned head, tail;
static int captured;
static int mouse_ready;

void input_capture(int enabled) {
    captured = enabled;
    head = tail = 0;
    pointer_enable(mouse_ready && !enabled);
}

int input_captured(void) {
    return captured;
}

void input_push(uint16_t type, uint16_t code, int32_t value) {
    if (!captured) return;
    unsigned next = (head + 1) % EVENT_COUNT;
    if (next == tail) tail = (tail + 1) % EVENT_COUNT;
    events[head] = (struct input_event){type, code, value};
    head = next;
}

int input_poll(struct input_event *out) {
    if (head == tail) return 0;
    *out = events[tail];
    tail = (tail + 1) % EVENT_COUNT;
    return 1;
}

static unsigned packet_pos;

static void mouse_byte(uint8_t byte) {
    static uint8_t packet[3], buttons;
    if (!packet_pos && !(byte & 8)) return; /* first byte always has bit 3 */
    packet[packet_pos++] = byte;
    if (packet_pos < 3) return;
    packet_pos = 0;

    uint8_t flags = packet[0];
    /* Each axis is signed 9-bit. Screen Y increases downwards. */
    int dx = packet[1] - ((flags & 0x10) ? 256 : 0);
    int dy = ((flags & 0x20) ? 256 : 0) - packet[2];
    if (flags & 0x40) dx = 0;
    if (flags & 0x80) dy = 0;
    if (dx) input_push(INPUT_REL, REL_X, dx);
    if (dy) input_push(INPUT_REL, REL_Y, dy);
    if (!captured && (dx || dy)) pointer_move(dx, dy);

    for (unsigned i = 0; i < 3; i++) {
        unsigned mask = 1u << i;
        if ((buttons ^ flags) & mask)
            input_push(INPUT_BUTTON, BTN_LEFT + i, !!(flags & mask));
    }
    buttons = flags & 7;
}

static void ps2_irq(struct regs *r) {
    (void)r;
    /* The interrupt line may be stale. Sample AUX before consuming each byte. */
    for (int i = 0; i < 64; i++) {
        uint8_t status = inb(STATUS);
        if (!(status & OUTPUT_FULL)) break;
        uint8_t data = inb(DATA);
        if (status & 0xc0) { /* parity or timeout */
            if (status & AUX_DATA) packet_pos = 0;
            continue;
        }
        if (!(status & AUX_DATA)) keyboard_scancode(data);
        else if (mouse_ready) mouse_byte(data);
    }
}

static int write_port(uint16_t port, uint8_t value) {
    for (int i = 0; i < POLL_LIMIT; i++) {
        if (!(inb(STATUS) & INPUT_FULL)) {
            outb(port, value);
            return 1;
        }
    }
    return 0;
}

static int reply(int aux) {
    for (int i = 0; i < POLL_LIMIT; i++) {
        uint8_t status = inb(STATUS);
        if (!(status & OUTPUT_FULL)) continue;
        uint8_t data = inb(DATA);
        if (status & 0xc0) continue;
        if (!!(status & AUX_DATA) == aux) return data;
        if (!(status & AUX_DATA)) keyboard_scancode(data);
    }
    return -1;
}

static int mouse_command(uint8_t cmd) {
    for (int i = 0; i < 3; i++) {
        if (!write_port(COMMAND, 0xd4) || !write_port(DATA, cmd)) return 0;
        int ack = reply(1);
        if (ack != 0xfe) return ack == 0xfa;
    }
    return 0;
}

void ps2_init(void) {
    irq_install_handler(1, ps2_irq);
    irq_install_handler(12, ps2_irq);
    pic_unmask(1);

    /* Quiesce both ports so the command byte cannot be a scan code. */
    write_port(COMMAND, 0xad);
    write_port(COMMAND, 0xa7);
    ps2_irq(0);
    int config = write_port(COMMAND, 0x20) ? reply(0) : -1;
    if (config >= 0 && write_port(COMMAND, 0x60) &&
        write_port(DATA, (config & ~0x30) | 3)) {
        /* Preserve translation, enable clocks and IRQs, request 3-byte packets. */
        mouse_ready = mouse_command(0xf6) && mouse_command(0xf4);
    }
    if (mouse_ready) {
        pic_unmask(2);
        pic_unmask(12);
    } else {
        write_port(COMMAND, 0xa7);
    }
    write_port(COMMAND, 0xae);
}
