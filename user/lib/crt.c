#include "ulib.h"
#include "kstring.h"
#include <stddef.h>

/* GCC may emit memory calls for struct copies and initializers even with -ffreestanding. */
void *memcpy(void *dst, const void *src, size_t n) {
    kmemcpy(dst, src, n);
    return dst;
}

void *memset(void *dst, int value, size_t n) {
    kmemset(dst, (uint8_t)value, n);
    return dst;
}

extern int main(void);

__attribute__((section(".text._start")))
void _start(void) {
    sys_exit(main());
}
