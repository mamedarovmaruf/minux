#include "proc.h"
#include "kstring.h"
#include "programs.h"

/* Every catalog entry must resolve to a linked user image. */
#define DECLARE(id) extern const uint8_t _binary_##id##_bin_start[], _binary_##id##_bin_end[];
#define DECLARE_WINDOW(id, title, icon) DECLARE(id)
MINUX_PROGRAMS(DECLARE, DECLARE_WINDOW)

#define ENTRY(id) { #id, _binary_##id##_bin_start, _binary_##id##_bin_end },
#define WINDOW_ENTRY(id, title, icon) ENTRY(id)
static const struct prog progs[] = {
    MINUX_PROGRAMS(ENTRY, WINDOW_ENTRY)
};

const struct prog *prog_find(const char *name) {
    for (uint32_t i = 0; i < sizeof(progs) / sizeof(progs[0]); i++) {
        if (kstrcmp(name, progs[i].name) == 0) {
            return &progs[i];
        }
    }
    return 0;
}
