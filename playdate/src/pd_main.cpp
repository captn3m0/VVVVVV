#include "pd_port.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Exit.h"
#include "FileSystemUtils.h"
#include "Entity.h"
#include "Game.h"
#include "Map.h"
#include "Music.h"
#include "Screen.h"
#include "Vlogging.h"

int PD_GameInit(int argc, char* argv[]);
void PD_GameFrame(int steps);
void PD_KeyInject(int which, int frames);
void PD_KeyVirtual(unsigned buttons);
void PD_KeyFrame(void);
void PD_TasLoad(void);
void PD_TasStep(void);
bool PD_TasActive(void);
SDL_NORETURN void PD_ExitToLauncher(int exit_code);

PlaydateAPI* pd = NULL;
unsigned pd_test_flags = 0;

static PlaydateAPI api_copy;
static struct playdate_sys sys_copy;
static void (*os_error)(const char* fmt, ...) = NULL;

// The device stops the game inside error(), so the message goes to the log file first
static void logged_error(const char* fmt, ...)
{
    char line[256];
    va_list list;
    va_start(list, fmt);
    vsnprintf(line, sizeof(line), fmt, list);
    va_end(list);
    vlog_error("%s", line);
    os_error("%s", line);
}

#ifdef TARGET_PLAYDATE
extern "C" void (*__init_array_start[])(void);
extern "C" void (*__init_array_end[])(void);

static void run_constructors(void)
{
    for (void (**fn)(void) = __init_array_start; fn < __init_array_end; ++fn)
    {
        (*fn)();
    }
}
#endif

enum Phase
{
    Phase_loading_screen,
    Phase_game_init,
    Phase_running
};

static Phase phase = Phase_loading_screen;
static jmp_buf exit_jump;
static bool exit_jump_armed = false;
static bool game_dead = false;
static int exit_status = 0;

static unsigned last_ms = 0;
static int last_timestep = 34;
static int lag_debt = 0;
static int rate_timestep = 0;
static bool title_logged = false;
static unsigned frames_total = 0;
static unsigned frames_double = 0;
static unsigned beat_double = 0;

static const int menu_press_frames = 3;
static bool show_fps = true;

bool PD_FpsShown(void)
{
    return show_fps;
}

void PD_ToggleFps(void)
{
    show_fps = !show_fps;
    if (show_fps)
    {
        pd->file->unlink("fps.off", 0);
        return;
    }
    SDFile* file = pd->file->open("fps.off", kFileWrite);
    if (file != NULL)
    {
        pd->file->close(file);
    }
    PD_GfxInvalidate();
}
static unsigned frame_ms = 0;
static unsigned beat_frames = 0;
unsigned pd_fixed_ms = 0;
unsigned pd_render_ms = 0;

#if defined(__arm__) || defined(__x86_64__)
#define PD_HAVE_CO 1
extern "C" void pd_co_switch(void** save_sp, void* load_sp);
#if defined(__arm__)
__asm__(
    ".syntax unified\n"
    ".section .text.pd_co_switch,\"ax\",%progbits\n"
    ".thumb\n"
    ".thumb_func\n"
    ".global pd_co_switch\n"
    ".hidden pd_co_switch\n"
    ".type pd_co_switch, %function\n"
    "pd_co_switch:\n"
    "    push {r4-r11, lr}\n"
    "    vpush {d8-d15}\n"
    "    mov r2, sp\n"
    "    str r2, [r0]\n"
    "    mov sp, r1\n"
    "    vpop {d8-d15}\n"
    "    pop {r4-r11, pc}\n"
    ".size pd_co_switch, .-pd_co_switch\n"
);
enum { Co_frame_words = 25, Co_pc_slot = 24 };
#else
__asm__(
    ".text\n"
    ".global pd_co_switch\n"
    ".hidden pd_co_switch\n"
    ".type pd_co_switch, @function\n"
    "pd_co_switch:\n"
    "    pushq %rbp\n"
    "    pushq %rbx\n"
    "    pushq %r12\n"
    "    pushq %r13\n"
    "    pushq %r14\n"
    "    pushq %r15\n"
    "    movq %rsp, (%rdi)\n"
    "    movq %rsi, %rsp\n"
    "    popq %r15\n"
    "    popq %r14\n"
    "    popq %r13\n"
    "    popq %r12\n"
    "    popq %rbx\n"
    "    popq %rbp\n"
    "    ret\n"
    ".size pd_co_switch, .-pd_co_switch\n"
);
enum { Co_frame_words = 8, Co_pc_slot = 6 };
#endif
#endif

enum CoState
{
    Co_idle,
    Co_frame,
    Co_busy,
    Co_exit
};

#ifdef TARGET_PLAYDATE
static const size_t co_stack_bytes = 61800;
#else
static const size_t co_stack_bytes = 1024 * 1024;
#endif
static const unsigned co_slice_ms = 200;
static unsigned char* co_stack = NULL;
static void* co_game_sp = NULL;
static void* co_host_sp = NULL;
static void (*co_job)(void) = NULL;
static bool co_inside = false;
static CoState co_state = Co_idle;
static unsigned co_resumed = 0;
static unsigned co_yields = 0;

static void game_main(void);

static bool co_enabled(void)
{
#ifdef PD_HAVE_CO
    return !(pd_test_flags & PD_TEST_NOCORO);
#else
    return false;
#endif
}

uintptr_t pd_fast_top = 0;
uint8_t pd_fast_busy = 0;

// Stores that the QEMU cost profiler watches (qemu/tools/pdcost.c): the game stack's range, the frame count, the phase of a frame
extern "C" { volatile unsigned pd_prof_stack[2]; volatile unsigned pd_prof_frames; }

extern "C" unsigned PD_PhaseBegin(const int phase)
{
    pd_prof_mark = (unsigned) phase;
    return pd->system->getCurrentTimeMilliseconds();
}

extern "C" unsigned PD_PhaseEnd(const unsigned start)
{
    pd_prof_mark = 0;
    return pd->system->getCurrentTimeMilliseconds() - start;
}
static uintptr_t fast_first_top = 0;
static size_t fast_room = 0;
static unsigned char* fast_paint_lo = NULL;
static unsigned char* fast_paint_hi = NULL;
static bool fast_frames = false;
static bool fast_wanted = true;
static unsigned fast_logged = 0;
static bool deep_active = false;
static uintptr_t deep_top = 0;

#if defined(TARGET_PLAYDATE) && defined(__arm__)
extern "C" uintptr_t pd_fast_call(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, void* fn);
#endif

static unsigned fast_peak(void)
{
    const unsigned char* p = fast_paint_lo;
    while (p != NULL && p < fast_paint_hi && *p == 0xC5)
    {
        ++p;
    }
    return p != NULL ? (unsigned) (fast_paint_hi - p) : 0;
}

// How far the OS stack reaches below top: FreeRTOS fills a new stack with 0xA5, so its unused part is one long run of that
static size_t native_room(const uintptr_t top)
{
    const uint32_t* p = (const uint32_t*) (top & ~(uintptr_t) 3);
    const uintptr_t floor = top & ~(uintptr_t) 0x1FFFF;
    size_t depth = 0;
    size_t run = 0;
    while ((uintptr_t) (p - 1) >= floor && depth < 48 * 1024)
    {
        --p;
        depth += 4;
        if (*p == 0xA5A5A5A5u)
        {
            run += 4;
        }
        else if (run >= 512)
        {
            return depth - 4;
        }
        else
        {
            run = 0;
        }
    }
    return run >= 512 ? depth : 0;
}

// The library's handler for an uncaught exception prints a demangled type name, which links an 18 KB demangler
namespace __gnu_cxx
{
    void __verbose_terminate_handler(void)
    {
        vlog_error("Playdate: uncaught C++ exception");
        abort();
    }
}

extern "C" bool PD_OnSmallStack(void)
{
    return deep_top != 0 && !deep_active;
}

// Work that nests deeply runs on the game's own large stack when its frame is on the small OS stack
extern "C" void PD_RunDeep(void (*fn)(void*), void* arg)
{
#if defined(TARGET_PLAYDATE) && defined(__arm__)
    if (deep_top != 0 && !deep_active)
    {
        const uintptr_t fast_top = pd_fast_top;
        deep_active = true;
        pd_fast_top = deep_top;
        pd_fast_call((uintptr_t) arg, 0, 0, 0, (void*) fn);
        pd_fast_top = fast_top;
        deep_active = false;
        return;
    }
#endif
    fn(arg);
}

static void fast_arm(const uintptr_t here)
{
    pd_fast_top = 0;
#if defined(TARGET_PLAYDATE) && defined(__arm__)
    if (!fast_wanted && !(pd_test_flags & PD_TEST_FASTSTACK))
    {
        return;
    }
    if (fast_first_top == 0)
    {
        fast_first_top = here;
        fast_room = native_room(here);
        vlog_info("Playdate: OS stack has %u bytes below the update callback", (unsigned) fast_room);
        if (fast_wanted && fast_room >= 8192)
        {
            fast_paint_lo = (unsigned char*) (here - fast_room + 256);
            fast_paint_hi = (unsigned char*) ((here - 1024) & ~(uintptr_t) 7);
            memset(fast_paint_lo, 0xC5, (size_t) (fast_paint_hi - fast_paint_lo));
            fast_frames = true;
        }
    }
    const size_t deeper = fast_first_top > here ? fast_first_top - here : 0;
    if (fast_room >= deeper + 512 + 4096)
    {
        pd_fast_top = (here - 512) & ~(uintptr_t) 7;
    }
#else
    (void) here;
    (void) native_room;
#endif
}

#ifdef PD_HAVE_CO
static void co_yield(const CoState why)
{
    co_state = why;
    pd_co_switch(&co_game_sp, co_host_sp);
}

static void co_entry(void)
{
    game_main();
    for (;;)
    {
        co_yield(Co_exit);
    }
}

// The OS stack has about 9 KB to spare on the device and one update may last about 6 s: the game gets its own stack
static CoState co_resume(void)
{
    if (co_stack == NULL)
    {
        co_stack = (unsigned char*) pd->system->realloc(NULL, co_stack_bytes);
        if (co_stack == NULL)
        {
            pd->system->error("VVVVVV: out of memory allocating the %u byte game stack", (unsigned) co_stack_bytes);
            return Co_exit;
        }
        memset(co_stack, 0xC5, co_stack_bytes);
        pd_prof_stack[0] = (unsigned) (uintptr_t) co_stack;
        pd_prof_stack[1] = (unsigned) (uintptr_t) (co_stack + co_stack_bytes);
        uintptr_t* frame = (uintptr_t*) ((uintptr_t) (co_stack + co_stack_bytes) & ~(uintptr_t) 15) - Co_frame_words;
        memset(frame, 0, Co_frame_words * sizeof(uintptr_t));
        frame[Co_pc_slot] = (uintptr_t) co_entry;
        co_game_sp = frame;
    }
    volatile char here = 0;
    fast_arm((uintptr_t) &here);
    co_resumed = pd->system->getCurrentTimeMilliseconds();
    co_inside = true;
    pd_co_switch(&co_host_sp, co_game_sp);
    co_inside = false;
    pd_fast_top = 0;
    return co_state;
}
#endif

// Runs a piece of game code from an OS event; skipped while the game is parked in the middle of a load
static void co_call(void (*job)(void))
{
#ifdef PD_HAVE_CO
    if (co_enabled())
    {
        if (co_state == Co_frame)
        {
            co_job = job;
            co_resume();
        }
        return;
    }
#endif
    job();
}

static unsigned co_stack_peak(void)
{
    size_t clean = 0;
    while (co_stack != NULL && clean < co_stack_bytes && co_stack[clean] == 0xC5)
    {
        ++clean;
    }
    return co_stack != NULL ? (unsigned) (co_stack_bytes - clean) : 0;
}

static bool test_active = false;
static unsigned test_idle_ms = 0;
static unsigned test_started = 0;
static unsigned test_beats = 0;

static int test_read(const char* name, FileOptions mode, char* text, int size)
{
    SDFile* file = pd->file->open(name, mode);
    if (file == NULL)
    {
        return -1;
    }
    const int got = pd->file->read(file, text, (unsigned) size - 1);
    pd->file->close(file);
    text[got > 0 ? got : 0] = '\0';
    return got;
}

// Each launch runs the next line of the bundle's pdtest.txt and keeps the log of the launch before it
static void test_load(void)
{
    char text[200];
    char number[16] = "0";
    char kept[32];
    char* lines[8];
    char* save = NULL;
    int count = 0;

    if (test_read("pdtest.txt", kFileRead, text, sizeof(text)) < 0)
    {
        return;
    }
    test_read("pdtest.count", kFileReadData, number, sizeof(number));
    const int launch = atoi(number);
    SDFile* file = pd->file->open("pdtest.count", kFileWrite);
    if (file != NULL)
    {
        const int len = snprintf(number, sizeof(number), "%d", launch + 1);
        pd->file->write(file, number, (unsigned) len);
        pd->file->close(file);
    }
    if (launch > 0)
    {
        snprintf(kept, sizeof(kept), "vvvvvv-%d.log", launch - 1);
        pd->file->rename("vvvvvv.log", kept);
    }
    for (char* line = strtok_r(text, "\r\n", &save); line != NULL && count < 8; line = strtok_r(NULL, "\r\n", &save))
    {
        lines[count++] = line;
    }
    const char* mode = count > 0 ? lines[launch % count] : "";
    const char* idle = strstr(mode, "idle ");
    test_active = true;
    test_idle_ms = idle != NULL ? (unsigned) atoi(idle + 5) * 1000 : 0;
    pd_test_flags |= strstr(mode, "noaudio") != NULL ? PD_TEST_NOAUDIO : 0;
    pd_test_flags |= strstr(mode, "lazyaudio") != NULL ? PD_TEST_LAZYAUDIO : 0;
    pd_test_flags |= strstr(mode, "trace") != NULL ? PD_TEST_TRACE : 0;
    pd_test_flags |= strstr(mode, "yieldall") != NULL ? PD_TEST_YIELDALL : 0;
    pd_test_flags |= strstr(mode, "nocoro") != NULL ? PD_TEST_NOCORO : 0;
    pd_test_flags |= strstr(mode, "probe") != NULL ? PD_TEST_PROBE : 0;
    pd_test_flags |= strstr(mode, "bench") != NULL ? PD_TEST_BENCH : 0;
    pd_test_flags |= strstr(mode, "faststack") != NULL ? PD_TEST_FASTSTACK : 0;
    fast_wanted = strstr(mode, "slowframe") == NULL;
    pd_test_flags |= strstr(mode, "hwinfo") != NULL ? PD_TEST_HWINFO : 0;
    pd_test_flags |= strstr(mode, "membench") != NULL ? PD_TEST_MEMBENCH : 0;
    pd_gfx_timed = strstr(mode, "times") != NULL;
    pd_gfx_noretain = strstr(mode, "noretain") != NULL;
    test_started = pd->system->getCurrentTimeMilliseconds();
    vlog_init();
    vlog_info("Playdate: test launch %d runs \"%s\" (idle %u ms, flags %u)", launch, mode, test_idle_ms, pd_test_flags);
}

static void test_probe_stack(const char* where)
{
#ifdef TARGET_PLAYDATE
    volatile uint32_t here = 0;
    const uint32_t* sp = (const uint32_t*) ((uintptr_t) &here & ~(uintptr_t) 3);
    const uintptr_t floor = (uintptr_t) sp & ~(uintptr_t) 0x1FFFF;
    static int calls = 0;
    char line[200];
    int used = 0;
    if (!(pd_test_flags & PD_TEST_PROBE) || calls++ >= 2)
    {
        return;
    }
    vlog_info("Playdate: stack probe %s: sp %p, memory block starts %u bytes below", where, (void*) sp, (unsigned) ((uintptr_t) sp - floor));
    for (int kib = 0; kib < 72 && (uintptr_t) (sp - (kib + 1) * 256) >= floor; ++kib)
    {
        const uint32_t* chunk = sp - (kib + 1) * 256;
        int filled = 0;
        for (int i = 0; i < 256; ++i)
        {
            filled += chunk[i] == 0xA5A5A5A5u;
        }
        used += snprintf(line + used, sizeof(line) - (size_t) used, " %d", filled);
        if (kib % 24 == 23)
        {
            vlog_info("Playdate: stack probe KiB %d-%d:%s", kib - 23, kib, line);
            used = 0;
        }
    }
    if (used > 0)
    {
        vlog_info("Playdate: stack probe rest:%s", line);
    }
#else
    (void) where;
#endif
}

void PD_Breathe(void)
{
#ifdef PD_HAVE_CO
    const unsigned slice = (pd_test_flags & PD_TEST_YIELDALL) ? 0 : co_slice_ms;
    if (co_inside && !pd_fast_busy && pd->system->getCurrentTimeMilliseconds() - co_resumed >= slice)
    {
        ++co_yields;
        co_yield(Co_busy);
    }
#endif
}

static unsigned __attribute__((noinline)) bench_calls(unsigned n)
{
    volatile unsigned pad[6];
    pad[0] = n;
    return n < 2 ? pad[0] : bench_calls(n - 1) + bench_calls(n - 2);
}

static unsigned __attribute__((noinline)) bench_sum(const uint32_t* words, size_t count)
{
    unsigned sum = 0;
    for (size_t i = 0; i < count; ++i)
    {
        sum += words[i];
    }
    return sum;
}

#define BENCH_LOOP __attribute__((noinline, optimize("no-tree-loop-distribute-patterns")))

static void BENCH_LOOP bench_copy_bytes(unsigned char* dst, const unsigned char* src, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        dst[i] = src[i];
    }
}

static void BENCH_LOOP bench_copy_words(uint32_t* dst, const uint32_t* src, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        dst[i] = src[i];
    }
}

static void BENCH_LOOP bench_copy_blocks(uint32_t* dst, const uint32_t* src, size_t n)
{
    struct Block { uint32_t w[8]; };
    for (size_t i = 0; i < n / 8; ++i)
    {
        ((Block*) dst)[i] = ((const Block*) src)[i];
    }
}

static void BENCH_LOOP bench_fill_bytes(unsigned char* dst, unsigned char v, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        dst[i] = v;
    }
}

static void BENCH_LOOP bench_fill_words(uint32_t* dst, uint32_t v, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        dst[i] = v;
    }
}

// Times memory writes, copies and reads on the heap and on the current stack, and call-heavy code on the current stack
static void test_bench(const char* where)
{
    enum { Big = 64 * 1024, Small = 1024 };
    if (!(pd_test_flags & PD_TEST_BENCH))
    {
        return;
    }
    unsigned char* a = (unsigned char*) pd->system->realloc(NULL, Big);
    unsigned char* b = (unsigned char*) pd->system->realloc(NULL, Big);
    volatile unsigned char local[Small * 2];
    unsigned char* stack = (unsigned char*) local;
    unsigned t[8];
    volatile unsigned sink = 0;
    if (a == NULL || b == NULL)
    {
        return;
    }
    t[0] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) memset(a, i, Big);
    t[1] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) memcpy(b, a, Big);
    t[2] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) sink += bench_sum((const uint32_t*) a, Big / 4);
    t[3] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 2048; ++i) memset(stack, i, Small);
    t[4] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 2048; ++i) memcpy(stack + Small, stack, Small);
    t[5] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 2048; ++i) sink += bench_sum((const uint32_t*) stack, Small / 4);
    t[6] = pd->system->getCurrentTimeMilliseconds();
    sink += bench_calls(27);
    t[7] = pd->system->getCurrentTimeMilliseconds();
    vlog_info("Playdate: bench %s, 2 MB each: heap fill %u ms, heap copy %u, heap read %u; stack fill %u, stack copy %u, stack read %u; calls %u ms",
        where, t[1] - t[0], t[2] - t[1], t[3] - t[2], t[4] - t[3], t[5] - t[4], t[6] - t[5], t[7] - t[6]);
    t[0] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) bench_copy_bytes(b, a, Big);
    t[1] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) bench_copy_words((uint32_t*) b, (const uint32_t*) a, Big / 4);
    t[2] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) bench_copy_blocks((uint32_t*) b, (const uint32_t*) a, Big / 4);
    t[3] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) bench_fill_bytes(b, (unsigned char) i, Big);
    t[4] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) bench_fill_words((uint32_t*) b, (uint32_t) i, Big / 4);
    t[5] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 32; ++i) memcpy(b + 1, a + 2, Big - 4);
    t[6] = pd->system->getCurrentTimeMilliseconds();
    for (int i = 0; i < 2048; ++i) bench_copy_words((uint32_t*) (b + (i % 32) * 1024), (const uint32_t*) stack, Small / 4);
    t[7] = pd->system->getCurrentTimeMilliseconds();
    vlog_info("Playdate: bench %s, heap 2 MB: copy by bytes %u ms, by words %u, by 32-byte blocks %u; fill by bytes %u, by words %u; unaligned memcpy %u; stack to heap by words %u",
        where, t[1] - t[0], t[2] - t[1], t[3] - t[2], t[4] - t[3], t[5] - t[4], t[6] - t[5], t[7] - t[6]);
    pd->system->realloc(a, 0);
    pd->system->realloc(b, 0);
}

static unsigned char bench_table[256] = {1, 2, 3};

static void BENCH_LOOP bench_keyed(unsigned char* dst, const unsigned char* src, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        if (src[i])
        {
            dst[i] = src[i];
        }
    }
}

static void BENCH_LOOP bench_bounce(unsigned char* dst, const unsigned char* src, size_t n, unsigned char* tmp, size_t chunk)
{
    for (size_t off = 0; off < n; off += chunk)
    {
        memcpy(tmp, src + off, chunk);
        memcpy(dst + off, tmp, chunk);
    }
}

static void BENCH_LOOP bench_keyed_bounce(unsigned char* dst, const unsigned char* src, size_t n, unsigned char* tmp, size_t chunk)
{
    for (size_t off = 0; off < n; off += chunk)
    {
        memcpy(tmp, src + off, chunk);
        for (size_t i = 0; i < chunk; ++i)
        {
            if (tmp[i])
            {
                dst[off + i] = tmp[i];
            }
        }
    }
}

static unsigned BENCH_LOOP bench_sum2(const uint32_t* x, const uint32_t* y, size_t count)
{
    unsigned sum = 0;
    for (size_t i = 0; i < count; ++i)
    {
        sum += x[i] + y[i];
    }
    return sum;
}

static void BENCH_LOOP bench_fill2(uint32_t* x, uint32_t* y, uint32_t v, size_t count)
{
    for (size_t i = 0; i < count; ++i)
    {
        x[i] = v;
        y[i] = v;
    }
}

static void BENCH_LOOP bench_lookup(unsigned char* dst, const unsigned char* table, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        dst[i] = table[i & 255];
    }
}

static void BENCH_LOOP bench_bursts(unsigned char* dst, size_t span, size_t stride, unsigned count)
{
    size_t at = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        ((uint32_t*) (dst + at))[0] = i;
        ((uint32_t*) (dst + at))[1] = i;
        at += stride;
        at = at + 8 > span ? 0 : at;
    }
}

static void test_membench(void)
{
    enum { Big = 64 * 1024, Hot = 4096, Reps = 32 };
    if (!(pd_test_flags & PD_TEST_MEMBENCH))
    {
        return;
    }
    unsigned char* a = (unsigned char*) pd->system->realloc(NULL, Big);
    unsigned char* b = (unsigned char*) pd->system->realloc(NULL, Big);
    unsigned char tmp[2048];
    unsigned t[9];
    volatile unsigned sink = 0;
    if (a == NULL || b == NULL)
    {
        return;
    }
#define NOW() pd->system->getCurrentTimeMilliseconds()
    memset(a, 7, Big);
    memset(b, 7, Big);
    t[0] = NOW();
    for (int i = 0; i < Reps * 16; ++i) bench_fill_words((uint32_t*) a, (uint32_t) i, Hot / 4);
    t[1] = NOW();
    for (int i = 0; i < Reps * 16; ++i) sink += bench_sum((const uint32_t*) a, Hot / 4);
    t[2] = NOW();
    for (int i = 0; i < Reps * 16; ++i) bench_copy_words((uint32_t*) (a + Hot), (const uint32_t*) a, Hot / 4);
    t[3] = NOW();
    for (int i = 0; i < Reps * 16; ++i)
    {
        bench_fill_words((uint32_t*) a, (uint32_t) i, Hot / 8);
        sink += bench_sum((const uint32_t*) a, Hot / 8);
    }
    t[4] = NOW();
    for (int i = 0; i < Reps; ++i) sink += bench_sum2((const uint32_t*) a, (const uint32_t*) b, Big / 8);
    t[5] = NOW();
    for (int i = 0; i < Reps; ++i) bench_fill2((uint32_t*) a, (uint32_t*) b, (uint32_t) i, Big / 8);
    t[6] = NOW();
    for (int i = 0; i < Reps; ++i) bench_lookup(a, bench_table, Big);
    t[7] = NOW();
    for (int i = 0; i < Reps; ++i) bench_lookup(a, tmp, Big);
    t[8] = NOW();
    vlog_info("Playdate: membench 2 MB each: hot 4 KB fill %u ms, read %u, copy %u, fill+read %u; two read streams %u, two write streams %u; "
        "bytes from a heap table %u, from a stack table %u", t[1] - t[0], t[2] - t[1], t[3] - t[2], t[4] - t[3], t[5] - t[4], t[6] - t[5],
        t[7] - t[6], t[8] - t[7]);
    for (size_t i = 0; i < Big; ++i)
    {
        a[i] = (i & 16) ? (unsigned char) (i | 1) : 0;
    }
    t[0] = NOW();
    for (int i = 0; i < Reps; ++i) memcpy(b, a, Big);
    t[1] = NOW();
    for (int i = 0; i < Reps; ++i) bench_bounce(b, a, Big, tmp, 256);
    t[2] = NOW();
    for (int i = 0; i < Reps; ++i) bench_bounce(b, a, Big, tmp, 1024);
    t[3] = NOW();
    for (int i = 0; i < Reps; ++i) bench_bounce(b, a, Big, tmp, 2048);
    t[4] = NOW();
    for (int i = 0; i < Reps; ++i) bench_keyed(b, a, Big);
    t[5] = NOW();
    for (int i = 0; i < Reps; ++i) bench_keyed_bounce(b, a, Big, tmp, 1024);
    t[6] = NOW();
    for (int i = 0; i < Reps; ++i) bench_bounce(b, a, Big, tmp, 64);
    t[7] = NOW();
    for (int i = 0; i < Reps; ++i) sink += bench_sum((const uint32_t*) a, Big / 4);
    t[8] = NOW();
    vlog_info("Playdate: membench 2 MB each: memcpy %u ms; through the stack in 256 B %u, 1 KB %u, 2 KB %u, 64 B %u; keyed copy half set %u, "
        "keyed through the stack %u; read %u", t[1] - t[0], t[2] - t[1], t[3] - t[2], t[4] - t[3], t[7] - t[6], t[5] - t[4], t[6] - t[5],
        t[8] - t[7]);
    t[0] = NOW();
    bench_bursts(a, Big, 8, 65536);
    t[1] = NOW();
    bench_bursts(a, Big, 64, 65536);
    t[2] = NOW();
    bench_bursts(a, Big, 320, 65536);
    t[3] = NOW();
    bench_bursts(tmp, sizeof(tmp), 320, 65536);
    t[4] = NOW();
    vlog_info("Playdate: membench 65536 writes of 8 bytes: back to back %u ms, every 64 bytes %u, every 320 bytes %u; on the stack %u",
        t[1] - t[0], t[2] - t[1], t[3] - t[2], t[4] - t[3]);
#undef NOW
    pd->system->realloc(a, 0);
    pd->system->realloc(b, 0);
}

static void test_hwinfo(void)
{
#if defined(TARGET_PLAYDATE) && defined(__arm__)
    if (!(pd_test_flags & PD_TEST_HWINFO))
    {
        return;
    }
    unsigned control = 0;
    unsigned ipsr = 0;
    volatile unsigned here = 0;
    __asm__ volatile("mrs %0, CONTROL" : "=r"(control));
    __asm__ volatile("mrs %0, IPSR" : "=r"(ipsr));
    void* heap = pd->system->realloc(NULL, 64);
    vlog_info("Playdate: hwinfo CONTROL %08x IPSR %u; stack %p, LCD frame %p, heap %p, data %p, code %p, API %p, an API function %p", control,
        ipsr, (void*) &here, (void*) pd->graphics->getFrame(), heap, (void*) bench_table, (void*) test_membench, (void*) pd,
        (void*) pd->system->getCurrentTimeMilliseconds);
    pd->system->realloc(heap, 0);
    if (control & 1)
    {
        vlog_info("Playdate: hwinfo: the game runs unprivileged, system registers are out of reach");
        return;
    }
    volatile uint32_t* const scb = (volatile uint32_t*) 0xE000ED00;
    const uint32_t mpu_type = scb[0x90 / 4];
    vlog_info("Playdate: hwinfo CPUID %08x CCR %08x (data cache %s, code cache %s) MPU_TYPE %08x MPU_CTRL %08x CLIDR %08x", (unsigned) scb[0],
        (unsigned) scb[0x14 / 4], (scb[0x14 / 4] & (1u << 16)) ? "on" : "off", (scb[0x14 / 4] & (1u << 17)) ? "on" : "off", (unsigned) mpu_type,
        (unsigned) scb[0x94 / 4], (unsigned) scb[0x78 / 4]);
    const unsigned regions = (mpu_type >> 8) & 0xFF;
    for (unsigned r = 0; r < regions && r < 16; ++r)
    {
        unsigned mask = 0;
        __asm__ volatile("mrs %0, PRIMASK\n cpsid i" : "=r"(mask));
        const uint32_t old = scb[0x98 / 4];
        scb[0x98 / 4] = r;
        const uint32_t rbar = scb[0x9C / 4];
        const uint32_t rasr = scb[0xA0 / 4];
        scb[0x98 / 4] = old;
        __asm__ volatile("msr PRIMASK, %0" : : "r"(mask));
        if (rasr & 1)
        {
            vlog_info("Playdate: hwinfo MPU region %u: base %08x size 2^%u RASR %08x: AP %u TEX %u S %u C %u B %u XN %u SRD %02x", r,
                (unsigned) (rbar & ~0x1Fu), (unsigned) (((rasr >> 1) & 0x1F) + 1), (unsigned) rasr, (unsigned) ((rasr >> 24) & 7),
                (unsigned) ((rasr >> 19) & 7), (unsigned) ((rasr >> 18) & 1), (unsigned) ((rasr >> 17) & 1), (unsigned) ((rasr >> 16) & 1),
                (unsigned) ((rasr >> 28) & 1), (unsigned) ((rasr >> 8) & 0xFF));
        }
    }
#endif
}

// One line a second while a test bundle runs, so the log shows how long the game lived
static void test_beat(void)
{
    const unsigned elapsed = pd->system->getCurrentTimeMilliseconds() - test_started;
    if (test_active && elapsed / 1000 >= test_beats && test_beats < 120)
    {
        test_beats = elapsed / 1000 + 1;
        vlog_info("Playdate: alive, frame %u: %u frames took %u ms (logic %u, render %u, present %u), %u double steps", frames_total,
            frames_total - beat_frames, frame_ms, pd_fixed_ms, pd_render_ms, pd_present_ms, frames_double - beat_double);
        {
            const int player = obj.getplayer();
            const bool have = player >= 0 && player < (int) obj.entities.size();
            vlog_info("Playdate: state: mode %d room %d,%d player %d,%d deaths %d dying %d invincible %d speed %d", (int) game.gamestate,
                game.roomx, game.roomy, have ? obj.entities[player].xp : -1, have ? obj.entities[player].yp : -1, game.deathcounts,
                game.deathseq, (int) map.invincibility, game.slowdown);
        }
        const unsigned n = frames_total > beat_frames ? frames_total - beat_frames : 1;
        const struct PD_GfxStats& g = pd_gfx_stats;
        vlog_info("Playdate: per frame: %u clears %u KB, %u fills %u KB, %u layer copies %u KB, %u small blits %u KB, %u rows presented, %u swaps in all",
            g.clears / n, g.clear_bytes / n / 1024, g.fills / n, g.fill_bytes / n / 1024, g.layers / n, g.layer_bytes / n / 1024,
            g.blits / n, g.blit_bytes / n / 1024, g.present_rows / n, g.swaps);
        if (pd_gfx_timed)
        {
            vlog_info("Playdate: per frame, microseconds: clears %u, fills %u, layer copies %u, small blits %u; %u of %u frames kept, %u px redone; "
                "not kept: %u new, %u lost, %u colour, %u redrawn, %u state, %u large; %u rows a frame not read",
                g.us_clear / n, g.us_fill / n, g.us_layer / n, g.us_blit / n, g.keeps, n, g.keep_px / n, g.keep_why[0], g.keep_why[1],
                g.keep_why[2], g.keep_why[3], g.keep_why[4], g.keep_why[5], g.present_skips / n);
        }
        memset(&pd_gfx_stats, 0, sizeof(pd_gfx_stats));
        beat_frames = frames_total;
        beat_double = frames_double;
        frame_ms = 0;
        pd_present_ms = 0;
        pd_fixed_ms = 0;
        pd_render_ms = 0;
    }
}

static void menu_pause(void* userdata)
{
    (void) userdata;
    if (phase == Phase_running)
    {
        PD_KeyInject(0, menu_press_frames);
    }
}

static void menu_respawn(void* userdata)
{
    (void) userdata;
    if (phase == Phase_running)
    {
        PD_KeyInject(1, menu_press_frames);
    }
}

SDL_NORETURN void PD_ExitToLauncher(const int exit_code)
{
    exit_status = exit_code;
    game_dead = true;
#ifdef PD_HAVE_CO
    while (co_inside)
    {
        co_yield(Co_exit);
    }
#endif
    if (exit_jump_armed)
    {
        longjmp(exit_jump, 1);
    }
    pd->system->error("VVV_exit(%d) outside the update callback", exit_code);
    for (;;)
    {
    }
}


static char* script_text = NULL;
static size_t script_pos = 0;
static int script_wait = 0;
static bool script_release = false;

static void script_load(void)
{
    SDFile* file = pd->file->open("autotest.txt", kFileReadData);
    if (file == NULL)
    {
        return;
    }
    pd->file->seek(file, 0, SEEK_END);
    const int size = pd->file->tell(file);
    pd->file->seek(file, 0, SEEK_SET);
    if (size > 0)
    {
        script_text = (char*) pd->system->realloc(NULL, (size_t) size + 1);
        const int got = pd->file->read(file, script_text, (unsigned) size);
        script_text[got > 0 ? got : 0] = '\0';
        pd->system->logToConsole("autotest: %d bytes", size);
    }
    pd->file->close(file);
}

static void script_shot(const char* name)
{
    char path[96];
    snprintf(path, sizeof(path), "shots/%s.pbm", name);
    pd->file->mkdir("shots");
    SDFile* file = pd->file->open(path, kFileWrite);
    if (file == NULL)
    {
        pd->system->logToConsole("autotest: cannot write %s", path);
        return;
    }
    const uint8_t* frame = pd->graphics->getFrame();
    uint8_t row[LCD_COLUMNS / 8];
    pd->file->write(file, "P4\n400 240\n", 11);
    for (int y = 0; y < LCD_ROWS; ++y)
    {
        for (int x = 0; x < LCD_COLUMNS / 8; ++x)
        {
            row[x] = (uint8_t) ~frame[y * LCD_ROWSIZE + x];
        }
        pd->file->write(file, row, sizeof(row));
    }
    pd->file->close(file);
    pd->system->logToConsole("autotest: wrote %s", path);
}

static void script_gray(const char* name)
{
    char path[96];
    snprintf(path, sizeof(path), "shots/%s.pgm", name);
    pd->file->mkdir("shots");
    if (PD_GfxDumpWindowGray(path) != 0)
    {
        pd->system->logToConsole("autotest: cannot write %s", path);
    }
}

static unsigned script_button(const char* name)
{
    static const struct { const char* name; unsigned mask; } table[] = {
        {"left", kButtonLeft}, {"right", kButtonRight}, {"up", kButtonUp},
        {"down", kButtonDown}, {"a", kButtonA}, {"b", kButtonB}
    };
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); ++i)
    {
        if (strcmp(name, table[i].name) == 0)
        {
            return table[i].mask;
        }
    }
    return 0;
}

// Runs at the boundary between two frames, like playghost: a wait of N costs N frames
static void script_step(void)
{
    while (script_wait == 0 && (script_release || (script_text != NULL && script_text[script_pos] != '\0')))
    {
        if (script_release)
        {
            PD_KeyVirtual(0);
            script_release = false;
            script_wait = 1;
            continue;
        }
        char* line = script_text + script_pos;
        char* end = strchr(line, '\n');
        script_pos += end != NULL ? (size_t) (end - line) + 1 : strlen(line);
        if (end != NULL)
        {
            *end = '\0';
        }
        char* hash = strchr(line, '#');
        if (hash != NULL)
        {
            *hash = '\0';
        }

        char* save = NULL;
        const char* cmd = strtok_r(line, " \t\r", &save);
        const char* arg = cmd != NULL ? strtok_r(NULL, " \t\r", &save) : NULL;
        const char* arg2 = arg != NULL ? strtok_r(NULL, " \t\r", &save) : NULL;
        if (cmd == NULL)
        {
            continue;
        }

        if (strcmp(cmd, "wait") == 0)
        {
            script_wait = arg != NULL ? atoi(arg) : 1;
        }
        else if (strcmp(cmd, "press") == 0 && arg != NULL && script_button(arg) != 0)
        {
            const int frames = arg2 != NULL ? atoi(arg2) : 2;
            PD_KeyVirtual(script_button(arg));
            script_release = true;
            script_wait = frames > 0 ? frames : 1;
        }
        else if (strcmp(cmd, "shot") == 0 && arg != NULL)
        {
            script_shot(arg);
        }
        else if (strcmp(cmd, "gray") == 0 && arg != NULL)
        {
            script_gray(arg);
        }
        else if (strcmp(cmd, "menu") == 0 && arg != NULL && strcmp(arg, "pause") == 0)
        {
            menu_pause(NULL);
        }
        else if (strcmp(cmd, "menu") == 0 && arg != NULL && strcmp(arg, "respawn") == 0)
        {
            menu_respawn(NULL);
        }
        else if (strcmp(cmd, "quit") == 0)
        {
            VVV_exit(0);
        }
        else
        {
            pd->system->logToConsole("autotest: bad command '%s'", cmd);
        }
    }
    if (script_wait > 0)
    {
        --script_wait;
    }
}


static bool script_active(void)
{
    return script_wait > 0 || script_release
        || (script_text != NULL && script_text[script_pos] != '\0');
}


static void log_pacing(void)
{
    vlog_info("Playdate: %u frames, %u ran two steps, %u hand-backs, stack peak %u of %u bytes, OS stack peak %u", frames_total, frames_double,
        co_yields, co_stack_peak(), (unsigned) co_stack_bytes, fast_peak());
}

static void run_frame(void)
{
    const unsigned now = pd->system->getCurrentTimeMilliseconds();
    if (pd_gfx_timed)
    {
        pd->system->resetElapsedTime();
    }
    const int timestep = game.get_timestep();

    // Time beyond the previous frame's period, ignoring jitter and menu pauses, accrues as debt
    if (last_ms != 0 && now - last_ms < 250)
    {
        const int excess = (int) (now - last_ms) - last_timestep - 2;
        lag_debt = excess > 0 ? lag_debt + excess : (lag_debt > 4 ? lag_debt - lag_debt / 4 : 0);
        if (lag_debt > 2 * timestep)
        {
            lag_debt = 2 * timestep;
        }
    }
    else
    {
        lag_debt = 0;
    }
    last_ms = now;
    last_timestep = timestep;

    int steps = 1;
    // Scripts count frames, so they must never see a double step
    if (script_active() || PD_TasActive())
    {
        lag_debt = 0;
    }
    else
    if (lag_debt >= timestep)
    {
        steps = 2;
        lag_debt -= timestep;
    }

    if (timestep != rate_timestep)
    {
        rate_timestep = timestep;
        pd->display->setRefreshRate(1000.0f / (float) timestep);
    }

    game.over30mode = false;
    gameScreen.badSignalEffect = false;

    ++frames_total;
    // Deaths and the invincibility switch go to the log, so a report that the player cannot die can be checked afterwards
    static int logged_deaths = -1;
    static int logged_invincible = -1;
    if (game.deathcounts != logged_deaths || (int) map.invincibility != logged_invincible)
    {
        if (logged_deaths >= 0)
        {
            vlog_info("Playdate: deaths %d, invincibility %s, room %d,%d", game.deathcounts, map.invincibility ? "on" : "off", game.roomx, game.roomy);
        }
        logged_deaths = game.deathcounts;
        logged_invincible = (int) map.invincibility;
    }
    pd_prof_frames = frames_total;
    frames_double += (unsigned) (steps - 1);

    PD_GameFrame(steps);
    frame_ms += pd->system->getCurrentTimeMilliseconds() - now;
    PD_KeyFrame();
    if (frames_total == 1)
    {
        vlog_info("Playdate: first frame done");
    }
    script_step();
    PD_TasStep();

    if (!title_logged && game.gamestate == TITLEMODE)
    {
        title_logged = true;
        vlog_info("Playdate: textures hold %lu bytes", (unsigned long) PD_GfxTextureBytes());
    }
}

static void game_start(void)
{
    test_bench("on the game stack");
    static char name[] = "VVVVVV";
    static char* argv[] = {name, NULL};
    const unsigned started = pd->system->getCurrentTimeMilliseconds();
    PD_GameInit(1, argv);
    phase = Phase_running;
    vlog_info("Playdate: start-up took %u ms in %u updates, stack peak %u bytes", pd->system->getCurrentTimeMilliseconds() - started,
        co_yields + 1, co_stack_peak());
    volatile unsigned char here = 0;
    unsigned char* sp = (unsigned char*) &here;
    if (co_stack != NULL && sp > co_stack + 1024 && sp < co_stack + co_stack_bytes)
    {
        memset(co_stack, 0xC5, (size_t) (sp - 1024 - co_stack));
    }
    script_load();
    script_step();
    PD_TasLoad();
}

static void game_main(void)
{
#ifdef PD_HAVE_CO
    game_start();
    for (;;)
    {
        co_yield(Co_frame);
        if (co_job != NULL)
        {
            void (*job)(void) = co_job;
            co_job = NULL;
            job();
        }
        else
        {
#if defined(TARGET_PLAYDATE) && defined(__arm__)
            // Gameplay frames run on the OS stack, which is fast internal RAM; menus and language changes load files and go deeper
            if (fast_frames && pd_fast_top != 0 && game.gamestate == GAMEMODE && !PD_SysMenuDeep())
            {
                volatile char mark = 0;
                deep_top = ((uintptr_t) &mark - 768) & ~(uintptr_t) 7;
                pd_fast_busy = 1;
                pd_fast_call(0, 0, 0, 0, (void*) run_frame);
                pd_fast_busy = 0;
                deep_top = 0;
                if (test_active && fast_peak() > fast_logged + 512)
                {
                    fast_logged = fast_peak();
                    vlog_info("Playdate: OS stack peak %u at frame %u", fast_logged, frames_total);
                }
                if (*(fast_paint_hi - 6144) != 0xC5)
                {
                    fast_frames = false;
                    vlog_warn("Playdate: a frame used %u bytes of OS stack; frames go back to the game stack", fast_peak());
                }
                continue;
            }
#endif
            run_frame();
        }
    }
#endif
}

static void draw_loading(const unsigned step)
{
    static const char* const text[] = {"Loading", "Loading.", "Loading..", "Loading..."};
    const char* line = text[step % 4];
    pd->graphics->clear(kColorWhite);
    pd->graphics->drawText(line, strlen(line), kASCIIEncoding, 160, 112);
}

// Without its own stack the game cannot hand a frame back, so start-up is one long update
static int update_direct(void)
{
    if (setjmp(exit_jump) != 0)
    {
        exit_jump_armed = false;
        pd->system->exitToLauncher();
        return 0;
    }
    exit_jump_armed = true;
    if (phase == Phase_game_init)
    {
        game_start();
    }
    else
    {
        run_frame();
    }
    exit_jump_armed = false;
    return 1;
}

static int update(void* userdata)
{
    (void) userdata;
    if (game_dead)
    {
        return 0;
    }

    test_beat();
    if (phase == Phase_loading_screen)
    {
        test_probe_stack("in the first update");
        test_bench("on the OS stack");
        test_hwinfo();
        test_membench();
        draw_loading(3);
        if (pd->system->getCurrentTimeMilliseconds() - test_started >= test_idle_ms)
        {
            phase = Phase_game_init;
        }
        return 1;
    }
    if (!co_enabled())
    {
        return update_direct();
    }
#ifdef PD_HAVE_CO
    const CoState got = co_resume();
    if (got == Co_exit)
    {
        pd->system->exitToLauncher();
        return 0;
    }
    if (got == Co_busy && phase == Phase_game_init)
    {
        draw_loading(co_yields);
    }
#endif
    if (show_fps && phase == Phase_running)
    {
        pd->system->drawFPS(0, 0);
    }
    return 1;
}

static void audio_focus(const bool gained)
{
    if (game.disablepause)
    {
        return;
    }
    if (gained)
    {
        if ((!game.disableaudiopause || !game.disabletemporaryaudiopause) && music.currentsong != -1)
        {
            music.resume();
            music.resumeef();
        }
    }
    else if (!game.disableaudiopause || !game.disabletemporaryaudiopause)
    {
        music.pause();
        music.pauseef();
    }
    last_ms = 0;
}

static bool job_menu = false;

static void job_suspend(void)
{
    log_pacing();
    if (job_menu)
    {
        PD_SysMenuPause();
    }
    audio_focus(false);
}

static void job_wake(void)
{
    audio_focus(true);
}

static void job_terminate(void)
{
    log_pacing();
    if (FILESYSTEM_isInit())
    {
        game.savestatsandsettings();
    }
}

#ifdef _WINDLL
__declspec(dllexport)
#endif
extern "C" int eventHandler(PlaydateAPI* playdate, PDSystemEvent event, uint32_t arg)
{
    (void) arg;
    switch (event)
    {
    case kEventInit:
        api_copy = *playdate;
        sys_copy = *playdate->system;
        os_error = sys_copy.error;
        sys_copy.error = logged_error;
        api_copy.system = &sys_copy;
        pd = &api_copy;
#ifdef TARGET_PLAYDATE
        run_constructors();
#endif
        pd->display->setRefreshRate(30.0f);
        pd->system->setUpdateCallback(update, NULL);
        pd->system->addMenuItem("pause menu", menu_pause, NULL);
        pd->system->addMenuItem("respawn", menu_respawn, NULL);
        {
            FileStat fps_off;
            show_fps = pd->file->stat("fps.off", &fps_off) != 0;
        }
        test_load();
        test_probe_stack("in the init event");
        break;
    case kEventPause:
    case kEventLock:
    case kEventLowPower:
        if (phase == Phase_running && !game_dead)
        {
            job_menu = event == kEventPause;
            co_call(job_suspend);
        }
        break;
    case kEventResume:
    case kEventUnlock:
        if (phase == Phase_running && !game_dead)
        {
            co_call(job_wake);
        }
        break;
    case kEventTerminate:
        if (phase == Phase_running && !game_dead)
        {
            co_call(job_terminate);
            game_dead = true;
        }
        break;
    default:
        break;
    }
    return 0;
}
