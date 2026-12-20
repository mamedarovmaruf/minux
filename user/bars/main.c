#include "ulib.h"
#include "terminal.h"
#include "kstring.h"

static uint32_t frame[1920 * 1080];

int main(void) {
    static const uint32_t colors[] = {
        0xffffff, 0xffdd00, 0x00ddee, 0x00bb66, 0xcc44ee, 0xff3344, 0x2244ff, 0x111122
    };
    struct video_mode mode;
    if (sys_video_mode(&mode) < 0) {
        print_string("bars: graphics unavailable in text mode\n");
        return 1;
    }
    if (mode.width > sizeof(frame) / 4 / mode.height) {
        print_string("bars: display exceeds demo buffer\n");
        return 1;
    }

    for (unsigned phase = 0; ; phase++) {
        for (uint32_t x = 0; x < mode.width; x++)
            frame[x] = colors[(x * 8 / mode.width + phase) % 8];
        for (uint32_t y = 1; y < mode.height; y++)
            kmemcpy(frame + y * mode.width, frame, mode.width * sizeof(*frame));
        if (sys_video_present(frame, mode.width * mode.height * 4) < 0) {
            print_string("bars: cannot present frame\n");
            return 1;
        }
        for (;;) {
            struct input_event e;
            int result = sys_input_event(&e);
            if (result < 0) return 1;
            if (!result) {
                sys_sleep(10);
                continue;
            }
            if (e.type != INPUT_KEY || !e.value) continue;
            if (e.code == 1) return 0;
            break;
        }
    }
}
