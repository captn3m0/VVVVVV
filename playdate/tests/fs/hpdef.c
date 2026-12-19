#include "playghost.h"
#include <stddef.h>

HP hp;

void hp_unimpl(const char* structname, const char* name)
{
    (void) structname;
    (void) name;
}

#include <string.h>

size_t SDL_strlcpy(char* dst, const char* src, size_t maxlen)
{
    size_t n = strlen(src);
    if (maxlen > 0)
    {
        size_t c = n < maxlen - 1 ? n : maxlen - 1;
        memcpy(dst, src, c);
        dst[c] = '\0';
    }
    return n;
}

size_t SDL_strlcat(char* dst, const char* src, size_t maxlen)
{
    size_t d = strlen(dst);
    return d + SDL_strlcpy(dst + d, src, maxlen > d ? maxlen - d : 0);
}
