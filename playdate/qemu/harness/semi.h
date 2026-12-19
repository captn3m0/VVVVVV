#ifndef HQ_SEMI_H
#define HQ_SEMI_H
#include <stddef.h>
#include <stdint.h>

int hq_sh_open(const char *path, int mode);
int hq_sh_close(int h);
int hq_sh_read(int h, void *buf, size_t n);
int hq_sh_write(int h, const void *buf, size_t n);
int hq_sh_seek(int h, int pos);
int hq_sh_flen(int h);
int hq_sh_remove(const char *path);
int hq_sh_rename(const char *from, const char *to);
int hq_sh_cmdline(char *buf, size_t cap);
void hq_sh_exit(int code) __attribute__((noreturn));

void hq_out(const char *s, size_t n);
void hq_err(const char *s, size_t n);
int hq_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int hq_eprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void hq_exit(int code) __attribute__((noreturn));
void hq_call_alt(void (*fn)(void *), void *arg);
uint32_t hq_ticks(void);
uint64_t hq_ticks64(void);
int hq_png_alt(const char *path, int scale);

extern volatile int hq_frame;
#endif
