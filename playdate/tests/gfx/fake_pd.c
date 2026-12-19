#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fake_pd.h"

PlaydateAPI* pd;

static uint8_t frame[52 * 240];
static int marks;
static int mark_start;
static int mark_end;
static char errbuf[256];
static char sysbuf[256];
static int sys_errors;

static void f_error(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(sysbuf, sizeof(sysbuf), fmt, ap);
    va_end(ap);
    sys_errors++;
}

static uint8_t* f_getFrame(void)
{
    return frame;
}

static void f_mark(int start, int end)
{
    marks++;
    mark_start = start;
    mark_end = end;
}

static SDFile* f_open(const char* name, FileOptions mode)
{
    return (SDFile*) fopen(name, mode & kFileWrite ? "wb" : "rb");
}

static int f_close(SDFile* f)
{
    return fclose((FILE*) f);
}

static int f_write(SDFile* f, const void* buf, unsigned int len)
{
    return (int) fwrite(buf, 1, len, (FILE*) f);
}

const char* SDL_GetError(void)
{
    return errbuf;
}

bool SDL_SetError(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(errbuf, sizeof(errbuf), fmt, ap);
    va_end(ap);
    return false;
}

static unsigned f_ms(void)
{
    return 0;
}

void fake_pd_init(void)
{
    static PlaydateAPI api;
    static struct playdate_graphics gfx;
    static struct playdate_file file;
    static struct playdate_sys sys;
    gfx.getFrame = f_getFrame;
    gfx.markUpdatedRows = f_mark;
    file.open = f_open;
    file.close = f_close;
    file.write = f_write;
    api.graphics = &gfx;
    sys.error = f_error;
    sys.getCurrentTimeMilliseconds = f_ms;
    api.file = &file;
    api.system = &sys;
    pd = &api;
}

uint8_t* fake_pd_frame(void)
{
    return frame;
}

int fake_pd_marked_calls(void)
{
    return marks;
}

void fake_pd_marked_reset(void)
{
    marks = 0;
}

void fake_pd_last_marked(int* start, int* end)
{
    *start = mark_start;
    *end = mark_end;
}

int fake_pd_errors(void)
{
    return sys_errors;
}

const char* fake_pd_last_error(void)
{
    return sysbuf;
}
