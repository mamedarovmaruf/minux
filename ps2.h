#ifndef PS2_H
#define PS2_H

#include "syscall.h"

void ps2_init(void);
void input_capture(int enabled);
int input_poll(struct input_event *out);
void input_push(uint16_t type, uint16_t code, int32_t value);
int input_captured(void);

#endif
