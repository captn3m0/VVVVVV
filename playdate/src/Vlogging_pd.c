#include "Vlogging.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "pd_port.h"

#define LOG_LINE 384

static SDFile* log_file = NULL;
static unsigned log_start = 0;

static int output_enabled = 1;
static int debug_enabled = 0;
static int info_enabled = 1;
static int warn_enabled = 1;
static int error_enabled = 1;

void vlog_init(void)
{
    if (pd != NULL && log_file == NULL)
    {
        log_file = pd->file->open("vvvvvv.log", kFileWrite);
        log_start = pd->system->getCurrentTimeMilliseconds();
    }
}

void vlog_toggle_output(const int enable_output)
{
    output_enabled = enable_output;
}

void vlog_toggle_color(const int enable_color)
{
    (void) enable_color;
}

void vlog_toggle_debug(const int enable_debug)
{
    debug_enabled = enable_debug;
}

void vlog_toggle_info(const int enable_info)
{
    info_enabled = enable_info;
}

void vlog_toggle_warn(const int enable_warn)
{
    warn_enabled = enable_warn;
}

void vlog_toggle_error(const int enable_error)
{
    error_enabled = enable_error;
}

static void emit(const char* prefix, const char* text, va_list list)
{
    char line[LOG_LINE];
    int len = snprintf(line, sizeof(line), "%s ", prefix);

    if (pd == NULL)
    {
        return;
    }

    vsnprintf(line + len, sizeof(line) - (size_t) len, text, list);

    pd->system->logToConsole("%s", line);

    if (log_file != NULL)
    {
        char stamp[16];
        const int slen = snprintf(stamp, sizeof(stamp), "%7u ", pd->system->getCurrentTimeMilliseconds() - log_start);
        len = (int) strlen(line);
        len = len < LOG_LINE - 2 ? len : LOG_LINE - 2;
        line[len] = '\n';
        pd->file->write(log_file, stamp, (unsigned int) slen);
        pd->file->write(log_file, line, (unsigned int) (len + 1));
        pd->file->flush(log_file);
    }
}

SDL_PRINTF_VARARG_FUNC(1) void vlog_debug(const char* text, ...)
{
    va_list list;

    if (!output_enabled || !debug_enabled)
    {
        return;
    }

    va_start(list, text);
    emit("[DEBUG]", text, list);
    va_end(list);
}

SDL_PRINTF_VARARG_FUNC(1) void vlog_info(const char* text, ...)
{
    va_list list;

    if (!output_enabled || !info_enabled)
    {
        return;
    }

    va_start(list, text);
    emit("[INFO]", text, list);
    va_end(list);
}

SDL_PRINTF_VARARG_FUNC(1) void vlog_warn(const char* text, ...)
{
    va_list list;

    if (!output_enabled || !warn_enabled)
    {
        return;
    }

    va_start(list, text);
    emit("[WARN]", text, list);
    va_end(list);
}

SDL_PRINTF_VARARG_FUNC(1) void vlog_error(const char* text, ...)
{
    va_list list;

    if (!output_enabled || !error_enabled)
    {
        return;
    }

    va_start(list, text);
    emit("[ERROR]", text, list);
    va_end(list);
}
