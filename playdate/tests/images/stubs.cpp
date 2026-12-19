#include <stdio.h>
#include <stdarg.h>

extern "C" void vlog_error(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

extern "C" void vlog_info(const char* fmt, ...)
{
    (void) fmt;
}
