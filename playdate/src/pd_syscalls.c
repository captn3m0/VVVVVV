#include "pd_api.h"

#include <errno.h>
#include <string.h>

#ifdef TARGET_PLAYDATE

extern PlaydateAPI* pd;

void* __dso_handle __attribute__((visibility("hidden"))) = 0;

void _init(void) {}
void _fini(void) {}

// The device heap is poisoned with 0xAA, so growing newlib's atexit list on it crashes: refuse every registration
int __aeabi_atexit(void* obj, void (*fn)(void*), void* dso) { (void) obj; (void) fn; (void) dso; return 0; }
int __cxa_atexit(void (*fn)(void*), void* obj, void* dso) { (void) fn; (void) obj; (void) dso; return 0; }
int atexit(void (*fn)(void)) { (void) fn; return 0; }

struct _reent;
void* _malloc_r(struct _reent* r, size_t nbytes);

// newlib's calloc reads a chunk header before the block, which the OS allocator does not have: clear it ourselves
void* _calloc_r(struct _reent* r, size_t count, size_t size)
{
    size_t total;
    if (__builtin_mul_overflow(count, size, &total))
    {
        errno = ENOMEM;
        return NULL;
    }
    void* p = _malloc_r(r, total);
    if (p != NULL)
    {
        memset(p, 0, total);
    }
    return p;
}

void* calloc(size_t count, size_t size) { return _calloc_r(NULL, count, size); }

// These newlib entry points also assume its chunk layout and link silently, so make any use fail loudly
void* _memalign_r(struct _reent* r, size_t align, size_t size)
{
    (void) r; (void) align; (void) size;
    pd->system->error("memalign and aligned_alloc are not supported: the OS allocator has no chunk headers");
    return NULL;
}

size_t _malloc_usable_size_r(struct _reent* r, void* p)
{
    (void) r; (void) p;
    pd->system->error("malloc_usable_size is not supported: the OS allocator has no chunk headers");
    return 0;
}

int _isatty(int fd) { (void) fd; return 0; }
int _kill(int pid, int sig) { (void) pid; (void) sig; return -1; }
int _getpid(void) { return 1; }
int _fstat(int fd, void* st) { (void) fd; (void) st; return -1; }
int _close(int fd) { (void) fd; return -1; }
int _lseek(int fd, int off, int whence) { (void) fd; (void) off; (void) whence; return -1; }
int _read(int fd, char* buf, int len) { (void) fd; (void) buf; (void) len; return -1; }
int _write(int fd, const char* buf, int len) { (void) fd; (void) buf; return len; }

void _exit(int code)
{
    (void) code;
    pd->system->exitToLauncher();
    // exitToLauncher may return here (the update callback copes with that), so never run on into the next function
    for (;;)
    {
    }
}

#endif
