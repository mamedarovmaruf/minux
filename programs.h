#ifndef PROGRAMS_H
#define PROGRAMS_H

/* One entry per embedded user/<id>. WINDOW clients also appear in Files.
   Only use WINDOW for programs that run inside the desktop compositor. */
#define MINUX_PROGRAMS(PROGRAM, WINDOW) \
    WINDOW(quill, "Quill", QUILL) \
    WINDOW(trash, "Trash", TRASH) \
    WINDOW(windemo, "Window demo", GENERIC) \
    PROGRAM(desktop) \
    PROGRAM(bars) \
    PROGRAM(mos) \
    PROGRAM(clock)

#endif
