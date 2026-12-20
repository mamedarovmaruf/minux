#include "ulib.h"
#include "kstring.h"
#include <stddef.h>

/* GCC can lower struct assignments to memcpy even with -ffreestanding. */
void *memcpy(void *dst, const void *src, size_t n) {
    kmemcpy(dst, src, n);
    return dst;
}

extern int main(void);

__attribute__((section(".text._start")))
void _start(void) {
    sys_exit(main());
}
