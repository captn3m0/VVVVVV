#ifndef STUB_VFORMAT_H
#define STUB_VFORMAT_H

#include <stdarg.h>
#include <stddef.h>

size_t vformat_buf_valist(char* buffer, size_t buffer_len, const char* format_string, const char* args_index, va_list args);

#endif
