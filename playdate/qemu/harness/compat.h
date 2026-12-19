#ifndef HQ_COMPAT_H
#define HQ_COMPAT_H
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

int hq_printf(const char *fmt, ...);
int hq_vprintf(const char *fmt, va_list ap);
int hq_eprintf(const char *fmt, ...);
void hq_exit(int code) __attribute__((noreturn));
void *hq_amalloc(size_t n);
void *hq_acalloc(size_t a, size_t b);
void *hq_arealloc(void *p, size_t n);
void hq_afree(void *p);
char *hq_astrdup(const char *s);
unsigned hq_save_file(const unsigned char *buf, size_t n, const char *path);
time_t hq_time(time_t *t);
int hq_clock_gettime(int id, struct timespec *ts);
int hq_nanosleep(const struct timespec *a, struct timespec *b);
int hq_stat(const char *path, struct stat *st);

typedef struct HQFile HQFile;
HQFile *hq_fopen(const char *path, const char *mode);
int hq_fseek(HQFile *f, long off, int whence);
long hq_ftell(HQFile *f);
size_t hq_fread(void *buf, size_t sz, size_t n, HQFile *f);
int hq_fclose(HQFile *f);
char *hq_fgets(char *buf, int n, HQFile *f);

#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 1
#endif
time_t hq_timegm(struct tm *tm);
#define timegm hq_timegm

#define printf hq_printf
#define vprintf hq_vprintf
#define fprintf(f, ...) hq_eprintf(__VA_ARGS__)
#define fflush(f) 0
#define exit(c) hq_exit(c)
#define malloc hq_amalloc
#define calloc hq_acalloc
#define realloc hq_arealloc
#define free hq_afree
#define strdup hq_astrdup
#define lodepng_save_file hq_save_file
#define time hq_time
#define clock_gettime hq_clock_gettime
#define nanosleep hq_nanosleep
#define stat(p, s) hq_stat(p, s)
#define FILE HQFile
#define fopen hq_fopen
#define fseek hq_fseek
#define ftell hq_ftell
#define fread hq_fread
#define fclose hq_fclose
#define fgets hq_fgets
#endif
