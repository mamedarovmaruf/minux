#ifndef KEYBOARD_H
#define KEYBOARD_H

#define KEY_UP 0x80
#define KEY_DOWN 0x81
#define KEY_LEFT 0x82
#define KEY_RIGHT 0x83
#define KEY_HOME 0x84
#define KEY_END 0x85
#define KEY_PGUP 0x86
#define KEY_PGDN 0x87
#define KEY_DELETE 0x88

struct input_event;
void keyboard_capture(int enabled);
int keyboard_event(struct input_event *out);
void keyboard_init(void);
int keyboard_has_char(void);
char keyboard_getchar(void);
int keyboard_read_nowait(void);         /* -1 if empty; call with IF=0 */

#endif
