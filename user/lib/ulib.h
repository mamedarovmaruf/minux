#ifndef ULIB_H
#define ULIB_H

#include <stdint.h>
#include "syscall.h"
#include "fat.h"

void     sys_exit(int code) __attribute__((noreturn));
void     sys_sleep(uint32_t ms);
void     sys_yield(void);
uint32_t sys_uptime_ms(void);
int      sys_spawn_file(const char *app, const char *file);
int      sys_launch_file(char out[LAUNCH_FILE_SIZE]);
int      sys_spawn(const char *name);
int      sys_kill(int pid);
int      sys_ps(struct psinfo *out, int max);
void     sys_meminfo(struct meminfo *out);
int      sys_video_mode(struct video_mode *out);
int      sys_video_present(const uint32_t *pixels, uint32_t bytes);
int sys_video_rect(const uint32_t *pixels, uint32_t bytes, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
int      sys_input_event(struct input_event *out);
uint32_t sys_disk_sectors(void);
int      sys_tty_mode(enum tty_mode mode);
int      sys_tty_open(void);
int      sys_tty_read(struct tty_screen *out);
int      sys_tty_input(uint8_t c);
int      sys_poweroff(void);
int fat_trash_delete(const char *name);
int fat_trash_readdir(uint32_t *cursor, struct fat_trash_entry *out);
int fat_trash_restore(const char *storage, const char *dest);
int fat_trash_remove(const char *storage);
int fat_trash_empty(void);
int fat_trash_has_items(void);
void     sys_reboot(void) __attribute__((noreturn));
void     sys_halt(void) __attribute__((noreturn));

int win_open(const char *title);
int win_open_resizable(const char *title);
int win_present_tile(const uint32_t *pixels, uint32_t bytes, const struct win_rect *area);
int wm_resize(uint32_t serial, unsigned width, unsigned height);
int win_present(const uint32_t *pixels, uint32_t bytes, const struct win_rect *area);
int win_event(struct win_event *event);
int win_close(void);

int wm_read(unsigned slot, struct win_update *update, uint32_t *pixels, uint32_t bytes);
int wm_blit(uint32_t serial, uint32_t *dst, unsigned stride, const struct win_rect *area);
int wm_send(uint32_t serial, const struct win_event *event);
int wm_close(uint32_t serial);

#endif
