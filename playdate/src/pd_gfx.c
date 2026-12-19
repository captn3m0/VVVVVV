#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "pd_gfx_internal.h"
#include "pd_tone.h"

#define LCD_ROW 52
#define IMG_X 5
#define IMG_BYTES (PD_SCREEN_W / 8)
#define CHUNK 512

static PD_Tex s_win;
static PD_Tex* s_cur;
static char s_renderer_tag;
static char s_window_tag;
static size_t s_bytes;
static uint8_t s_blendmode;
static uint8_t s_dg;
static uint8_t s_da = 255;
static uint8_t s_pm;
static PD_Tex* s_props[8];
static unsigned s_props_n;

static uint8_t s_tone[256];
static int s_thresh[16];
static uint8_t s_prev[PD_SCREEN_H][IMG_BYTES];
static int s_prev_valid;
static uint32_t s_row_hash[PD_SCREEN_H];
static PD_Tex* s_alias;
static uint8_t s_alias_flip;
static PD_Tex* s_owed;
static PD_Tex* s_lender;
enum { OWED_MAX_ROWS = 352 };
static uint32_t s_owed_rows[OWED_MAX_ROWS / 32];
static PD_Tex* s_owed2;
static PD_Tex* s_lender2;
static uint32_t s_owed_rows2[OWED_MAX_ROWS / 32];
static uint8_t s_win_cleared;
static uint8_t s_win_gray;
static int s_thresh_used[16];
static SDFile* s_dump;
static void dump_write(void);

unsigned pd_present_ms;
struct PD_GfxStats pd_gfx_stats;
unsigned pd_gfx_timed;
unsigned pd_gfx_noretain;
volatile unsigned pd_prof_mark;

#if defined(TARGET_PLAYDATE) && defined(__arm__)
// The game's own stack is slow external RAM; entry points below run on spare OS stack instead when pd_fast_top is set
#define PD_FAST 1
uintptr_t pd_fast_call(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, void* fn);
__asm__(
    ".syntax unified\n"
    ".section .text.pd_fast_call,\"ax\",%progbits\n"
    ".thumb\n"
    ".thumb_func\n"
    ".global pd_fast_call\n"
    ".hidden pd_fast_call\n"
    ".type pd_fast_call, %function\n"
    "pd_fast_call:\n"
    "    ldr r12, [sp]\n"
    "    push {r4, lr}\n"
    "    mov r4, sp\n"
    "    ldr lr, 1f\n"
    "    ldr lr, [lr]\n"
    "    mov sp, lr\n"
    "    blx r12\n"
    "    mov sp, r4\n"
    "    pop {r4, pc}\n"
    "    .align 2\n"
    "1:  .word pd_fast_top\n"
    ".size pd_fast_call, .-pd_fast_call\n"
);
#define FAST_CALL(fn, a, b, c, d) \
    do \
    { \
        if (pd_fast_top && !pd_fast_busy) \
        { \
            pd_fast_busy = 1; \
            const uintptr_t fast_result = pd_fast_call((uintptr_t) (a), (uintptr_t) (b), (uintptr_t) (c), (uintptr_t) (d), (void*) (fn)); \
            pd_fast_busy = 0; \
            return (bool) (fast_result & 0xFF); \
        } \
    } while (0)
#else
#define FAST_CALL(fn, a, b, c, d) do { } while (0)
#endif

#ifdef TARGET_SIMULATOR
// PD_GFX_TRACE=N in the environment lists the large operations of frame N on stderr
static unsigned s_frame_no;
static int trace_on(void)
{
    static int want = -2;
    if (want == -2)
    {
        const char* v = getenv("PD_GFX_TRACE");
        want = v ? atoi(v) : -1;
    }
    return want >= 0 && (unsigned) want == s_frame_no;
}
#define GFX_TRACE(...) do { if (trace_on()) fprintf(stderr, __VA_ARGS__); } while (0)
#define GFX_TRACE_ALL (trace_on() && getenv("PD_GFX_TRACE_ALL"))
#else
#define GFX_TRACE(...) do { } while (0)
#define GFX_TRACE_ALL 0
#endif

// Exact floor(x / 255) for 0 <= x <= 65025 without a divide.
static inline unsigned div255(unsigned x)
{
    x += 1;
    return (x + (x >> 8)) >> 8;
}

static inline uint8_t bl_c(unsigned s, unsigned d, unsigned a)
{
    return (uint8_t) div255(s * a + d * (255 - a));
}

static inline uint8_t bl_m(unsigned s, unsigned d, unsigned a)
{
    return (uint8_t) (div255(s * a) + div255(d * (255 - a)));
}

static inline uint8_t bl_s(int s, int d, int a)
{
    return (uint8_t) (d + (((s - d) * a) >> 8));
}

static inline uint8_t bl_a(unsigned a, unsigned da)
{
    return (uint8_t) (a + div255(da * (255 - a)));
}

static inline uint32_t ld32(const uint8_t* p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static inline void st32(uint8_t* p, uint32_t v)
{
    memcpy(p, &v, 4);
}

static void* gx_alloc(size_t n)
{
    void* p = calloc(1, n ? n : 1);
    if (p)
    {
        s_bytes += n;
    }
    return p;
}

static void gx_free(void* p, size_t n)
{
    if (p)
    {
        s_bytes -= n;
        free(p);
    }
}

uint8_t PD_Gray(uint8_t r, uint8_t g, uint8_t b)
{
    return PD_GrayFormula(r, g, b);
}

// Gray thresholds per 4x4 matrix cell, derived from the tone table so the dither compares raw gray.
static void tone_build(void)
{
    static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    for (int g = 0; g < 256; g++)
    {
        s_tone[g] = PD_ToneLevel((unsigned) g);
    }
    for (int m = 0; m < 16; m++)
    {
        int th = 256;
        for (int g = 0; g < 256; g++)
        {
            if (s_tone[g] > bayer[m])
            {
                th = g;
                break;
            }
        }
        s_thresh[m] = th;
    }
}

void PD_GfxInvalidate(void)
{
    s_prev_valid = 0;
}

// A layer that is cleared and then gets the same tile layer each frame keeps that composite; only the listed rectangles are redone (lazy 2 while pending)
#define KEEP_RECTS 120
#define KEEP_MAX 6
#define KEEP_AREA 64000
typedef struct { int16_t x0, y0, x1, y1; } KRect;
struct PD_Keep
{
    PD_Tex* src;
    uint32_t src_ver;
    uint8_t gray;
    uint8_t valid;
    uint8_t track;
    uint8_t n;
    KRect r[KEEP_RECTS];
};
static struct PD_Keep* s_keeps[KEEP_MAX];
static uint32_t s_ver;
static uint32_t s_row_base[PD_SCREEN_H];
static int16_t s_row_span[PD_SCREEN_H][2];
static uint8_t s_base_gray;
static void direct_fast(PD_Tex* d, const PD_Tex* s, int sx, int sy, int dx, int dy, int w, int h, int wa);

static inline void keep_drop(PD_Tex* d)
{
    if (d->keep)
    {
        d->keep->valid = 0;
        d->keep->track = 0;
    }
}

static void keep_add(struct PD_Keep* k, int x0, int y0, int x1, int y1)
{
    for (int i = k->n > 4 ? k->n - 4 : 0; i < k->n; i++)
    {
        const KRect* r = &k->r[i];
        if (x0 >= r->x0 && y0 >= r->y0 && x1 <= r->x1 && y1 <= r->y1)
        {
            return;
        }
    }
    if (k->n)
    {
        KRect* l = &k->r[k->n - 1];
        const int ux0 = x0 < l->x0 ? x0 : l->x0;
        const int uy0 = y0 < l->y0 ? y0 : l->y0;
        const int ux1 = x1 > l->x1 ? x1 : l->x1;
        const int uy1 = y1 > l->y1 ? y1 : l->y1;
        if ((ux1 - ux0) * (uy1 - uy0) <= (x1 - x0) * (y1 - y0) + (l->x1 - l->x0) * (l->y1 - l->y0) + 160)
        {
            *l = (KRect){(int16_t) ux0, (int16_t) uy0, (int16_t) ux1, (int16_t) uy1};
            return;
        }
    }
    if (k->n == KEEP_RECTS)
    {
        k->valid = 0;
        k->track = 0;
        return;
    }
    k->r[k->n++] = (KRect){(int16_t) x0, (int16_t) y0, (int16_t) x1, (int16_t) y1};
}

// A copy inside the slow external RAM alternates reads and writes on its bus; through a buffer on a fast stack it is 1.5 times quicker
static void plane_copy(uint8_t* d, const uint8_t* s, size_t n)
{
#ifdef PD_FAST
    uint8_t tmp[1024];
    if (n >= 128 && (uintptr_t) tmp < 0x60000000u)
    {
        while (n)
        {
            const size_t c = n < sizeof(tmp) ? n : sizeof(tmp);
            memcpy(tmp, s, c);
            memcpy(d, tmp, c);
            d += c;
            s += c;
            n -= c;
        }
        return;
    }
#endif
    memcpy(d, s, n);
}

// Two such swaps can be pending at once, a frame's layer pair and a scrolling background's; the second waits in s_owed2
static void owed_exchange(void)
{
    PD_Tex* owed = s_owed;
    PD_Tex* lender = s_lender;
    uint32_t rows[OWED_MAX_ROWS / 32];
    memcpy(rows, s_owed_rows, sizeof(rows));
    s_owed = s_owed2;
    s_lender = s_lender2;
    memcpy(s_owed_rows, s_owed_rows2, sizeof(rows));
    s_owed2 = owed;
    s_lender2 = lender;
    memcpy(s_owed_rows2, rows, sizeof(rows));
}

static inline void owed_pick(const PD_Tex* t)
{
    if (s_owed2 && (t == s_owed2 || t == s_lender2))
    {
        owed_exchange();
    }
}

static inline int owed_lends(const PD_Tex* t)
{
    return t == s_lender || (s_owed2 && t == s_lender2);
}

// A full copy between two screen-sized layers swaps their buffers instead: s_owed's rows stay in s_lender's buffer until a write there is about to change them
static void owed_rows(int y0, int y1)
{
    const size_t w = (size_t) s_lender->w;
    for (int y = y0; y < y1; y++)
    {
        if (!(s_owed_rows[y >> 5] & (1u << (y & 31))))
        {
            s_owed_rows[y >> 5] |= 1u << (y & 31);
            plane_copy(s_owed->g + (size_t) y * w, s_lender->g + (size_t) y * w, w);
            if (s_owed->keep && (s_owed->keep->valid || s_owed->keep->track))
            {
                GFX_TRACE("[gfx] owed row %d copied back\n", y);
                keep_add(s_owed->keep, 0, y, (int) w, y + 1);
            }
        }
    }
}

static void owed_settle(void)
{
    if (s_owed)
    {
        owed_rows(0, s_lender->h);
        s_owed = s_lender = NULL;
    }
}

static void owed_settle_all(void)
{
    owed_settle();
    owed_exchange();
    owed_settle();
}

static void owed_make_room(const PD_Tex* s, const PD_Tex* d)
{
    for (int pass = 0; pass < 2; pass++)
    {
        if (s_owed && (s_owed == s || s_owed == d || s_lender == s || s_lender == d))
        {
            owed_settle();
        }
        owed_exchange();
    }
    if (s_owed && s_owed2)
    {
        owed_settle();
    }
    if (s_owed)
    {
        owed_exchange();
    }
}

// The lender is about to be cleared: it hands the borrowed buffer back, once the rows it already gave up are put back in place
static void owed_return(void)
{
    const size_t w = (size_t) s_lender->w;
    for (int y = 0; y < s_lender->h; y++)
    {
        if (s_owed_rows[y >> 5] & (1u << (y & 31)))
        {
            plane_copy(s_lender->g + (size_t) y * w, s_owed->g + (size_t) y * w, w);
        }
    }
    uint8_t* plane = s_lender->g;
    struct PD_Keep* keep = s_lender->keep;
    s_lender->g = s_owed->g;
    s_lender->keep = s_owed->keep;
    s_owed->g = plane;
    s_owed->keep = keep;
    s_owed = s_lender = NULL;
}

static void keep_unpend(PD_Tex* t)
{
    struct PD_Keep* k = t->keep;
    const int w = t->w;
    for (int y = 0; y < t->h; y++)
    {
        int16_t a[KEEP_RECTS];
        int16_t b[KEEP_RECTS];
        int cnt = 0;
        for (int i = 0; i < k->n; i++)
        {
            const KRect r = k->r[i];
            if (y < r.y0 || y >= r.y1)
            {
                continue;
            }
            int at = cnt++;
            for (; at > 0 && a[at - 1] > r.x0; at--)
            {
                a[at] = a[at - 1];
                b[at] = b[at - 1];
            }
            a[at] = r.x0;
            b[at] = r.x1;
        }
        uint8_t* row = t->g + (size_t) y * (size_t) w;
        int x = 0;
        for (int i = 0; i < cnt; i++)
        {
            if (a[i] > x)
            {
                memset(row + x, k->gray, (size_t) (a[i] - x));
            }
            x = b[i] > x ? b[i] : x;
        }
        if (x < w)
        {
            memset(row + x, k->gray, (size_t) (w - x));
        }
    }
    t->lazy = 0;
    k->valid = 0;
    k->track = 1;
}

// An opaque clear of a layer is only noted (lazy); the bytes are written when something needs them, and only those a full-cover write will not replace
static void lazy_real(PD_Tex* t)
{
    if (t->lazy == 2)
    {
        keep_unpend(t);
    }
    else if (t->lazy)
    {
        t->lazy = 0;
        memset(t->g, t->lazy_gray, (size_t) t->w * (size_t) t->h);
    }
}

// Pending: the plane still shows the kept composite though the layer reads as cleared; what is drawn on becomes real, without overlaps in the list
static void keep_under(PD_Tex* d, int x0, int y0, int x1, int y1, int covers)
{
    enum { Work = 12 };
    struct PD_Keep* k = d->keep;
    KRect work[Work];
    int nw = 1;
    work[0] = (KRect){(int16_t) x0, (int16_t) y0, (int16_t) x1, (int16_t) y1};
    for (int i = 0; i < k->n && nw > 0; i++)
    {
        const KRect e = k->r[i];
        KRect next[Work + 4];
        int nn = 0;
        for (int j = 0; j < nw; j++)
        {
            const KRect r = work[j];
            if (nn + 4 > Work + 4)
            {
                lazy_real(d);
                return;
            }
            if (e.x0 >= r.x1 || e.x1 <= r.x0 || e.y0 >= r.y1 || e.y1 <= r.y0)
            {
                next[nn++] = r;
                continue;
            }
            const int16_t ya = r.y0 > e.y0 ? r.y0 : e.y0;
            const int16_t yb = r.y1 < e.y1 ? r.y1 : e.y1;
            if (r.y0 < e.y0) next[nn++] = (KRect){r.x0, r.y0, r.x1, e.y0};
            if (r.y1 > e.y1) next[nn++] = (KRect){r.x0, e.y1, r.x1, r.y1};
            if (r.x0 < e.x0) next[nn++] = (KRect){r.x0, ya, e.x0, yb};
            if (r.x1 > e.x1) next[nn++] = (KRect){e.x1, ya, r.x1, yb};
        }
        if (nn > Work)
        {
            lazy_real(d);
            return;
        }
        memcpy(work, next, sizeof(KRect) * (size_t) nn);
        nw = nn;
    }
    if (k->n + nw > KEEP_RECTS)
    {
        lazy_real(d);
        return;
    }
    for (int j = 0; j < nw; j++)
    {
        const KRect r = work[j];
        for (int y = r.y0; y < r.y1 && !covers; y++)
        {
            memset(d->g + (size_t) y * (size_t) d->w + (size_t) r.x0, k->gray, (size_t) (r.x1 - r.x0));
        }
        k->r[k->n++] = r;
    }
}

static void keep_write(PD_Tex* d, int x0, int y0, int x1, int y1, int covers)
{
    struct PD_Keep* k = d->keep;
    if (d->lazy == 2)
    {
        keep_under(d, x0, y0, x1, y1, covers);
        if (d->lazy == 2)
        {
            return;
        }
    }
    if (k->valid || k->track)
    {
        keep_add(k, x0, y0, x1, y1);
    }
}

static int keep_src_ok(const PD_Tex* d, const PD_Tex* s)
{
    return s->kind == PD_KIND_DIRECT && s->g && s->a && !s->opaque && s->blend == SDL_BLENDMODE_BLEND && !s->modded && s->ca == 255
        && s->w == d->w && s->h == d->h && d->g && !d->a && d->opaque && !owed_lends(d);
}

#ifdef TARGET_SIMULATOR
// PD_GFX_VERIFY in the environment checks the kept composite's promise pixel by pixel and aborts where it is broken
static void keep_verify(const PD_Tex* d, const char* where)
{
    static int want = -1;
    const struct PD_Keep* k = d->keep;
    if (want < 0)
    {
        want = getenv("PD_GFX_VERIFY") != NULL;
    }
    if (!want || !k || !k->valid || !k->src || k->src->ver != k->src_ver || d->lazy == 1 || !keep_src_ok(d, k->src) || k->src->lazy)
    {
        return;
    }
    for (int y = 0; y < d->h; y++)
    {
        uint8_t want_row[PD_SCREEN_W];
        uint8_t skip[PD_SCREEN_W];
        PD_Tex row = *d;
        row.g = want_row;
        row.h = 1;
        memset(want_row, k->gray, sizeof(want_row));
        memset(skip, 0, sizeof(skip));
        direct_fast(&row, k->src, 0, y, 0, 0, d->w, 1, 0);
        for (int i = 0; i < k->n; i++)
        {
            if (y >= k->r[i].y0 && y < k->r[i].y1)
            {
                memset(skip + k->r[i].x0, 1, (size_t) (k->r[i].x1 - k->r[i].x0));
            }
        }
        for (int x = 0; x < d->w; x++)
        {
            if (!skip[x] && d->g[(size_t) y * (size_t) d->w + (size_t) x] != want_row[x])
            {
                fprintf(stderr, "[gfx] kept composite broken %s, frame %u: %p at %d,%d holds %d, expected %d (%d rects, lazy %d)\n", where, s_frame_no,
                    (void*) d, x, y, d->g[(size_t) y * (size_t) d->w + (size_t) x], want_row[x], k->n, d->lazy);
                abort();
            }
        }
    }
}
#else
#define keep_verify(d, where) do { } while (0)
#endif

static void keep_clear(PD_Tex* d)
{
    struct PD_Keep* k = d->keep;
    if (pd_gfx_noretain || d->w != PD_SCREEN_W || d->h != PD_SCREEN_H || !d->target)
    {
        return;
    }
    if (!k)
    {
        int slot = 0;
        for (; slot < KEEP_MAX && s_keeps[slot]; slot++)
        {
        }
        if (slot == KEEP_MAX || !(k = (struct PD_Keep*) gx_alloc(sizeof(struct PD_Keep))))
        {
            return;
        }
        memset(k, 0, sizeof(*k));
        s_keeps[slot] = k;
        d->keep = k;
    }
    keep_verify(d, "at a clear");
    int area = 0;
    for (int i = 0; i < k->n; i++)
    {
        area += (k->r[i].x1 - k->r[i].x0) * (k->r[i].y1 - k->r[i].y0);
        if (GFX_TRACE_ALL)
        {
            GFX_TRACE("[gfx] kept %p rect %d: %d,%d size %dx%d\n", (void*) d, i, k->r[i].x0, k->r[i].y0, k->r[i].x1 - k->r[i].x0, k->r[i].y1 - k->r[i].y0);
        }
    }
    if (k->valid && k->gray == d->lazy_gray && k->src && k->src->ver == k->src_ver && keep_src_ok(d, k->src) && !k->src->lazy && area <= KEEP_AREA)
    {
        for (int i = 0; i < k->n; i++)
        {
            const KRect r = k->r[i];
            for (int y = r.y0; y < r.y1; y++)
            {
                memset(d->g + (size_t) y * (size_t) d->w + (size_t) r.x0, k->gray, (size_t) (r.x1 - r.x0));
            }
            direct_fast(d, k->src, r.x0, r.y0, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, 0);
        }
        pd_gfx_stats.keeps++;
        pd_gfx_stats.keep_px += (unsigned) area;
        k->n = 0;
        d->lazy = 2;
        return;
    }
    // Why not, for the statistics: no composite kept, list overflowed or unknown write, other colour, tile layer redrawn, layer state, too much
    pd_gfx_stats.keep_why[!k->src ? 0 : (!k->valid ? 1 : (k->gray != d->lazy_gray ? 2 : (k->src->ver != k->src_ver ? 3 : (area > KEEP_AREA ? 5 : 4))))]++;
    k->valid = 0;
    k->track = 1;
    k->n = 0;
    k->gray = d->lazy_gray;
    k->src = NULL;
}

static int keep_composite(PD_Tex* d, PD_Tex* s, int full)
{
    struct PD_Keep* k = d->keep;
    if (d->lazy != 2)
    {
        return 0;
    }
    if (!full || k->src != s || k->src_ver != s->ver || !k->valid)
    {
        if (full)
        {
            lazy_real(d);
        }
        return 0;
    }
    int area = 0;
    for (int i = 0; i < k->n; i++)
    {
        const KRect r = k->r[i];
        direct_fast(d, s, r.x0, r.y0, r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0, 0);
        area += (r.x1 - r.x0) * (r.y1 - r.y0);
    }
    pd_gfx_stats.keep_px += (unsigned) area;
    d->lazy = 0;
    d->ver = ++s_ver;
    keep_verify(d, "after a kept composite");
    return 1;
}

static void keep_free(PD_Tex* t)
{
    for (int i = 0; i < KEEP_MAX; i++)
    {
        if (s_keeps[i] && s_keeps[i]->src == t)
        {
            s_keeps[i]->src = NULL;
            s_keeps[i]->valid = 0;
        }
        if (s_keeps[i] && s_keeps[i] == t->keep)
        {
            s_keeps[i] = NULL;
        }
    }
    if (t->keep)
    {
        gx_free(t->keep, sizeof(struct PD_Keep));
        t->keep = NULL;
    }
}

static void lazy_outside(PD_Tex* t, int x0, int y0, int x1, int y1)
{
    const size_t w = (size_t) t->w;
    t->lazy = 0;
    memset(t->g, t->lazy_gray, (size_t) y0 * w);
    for (int y = y0; y < y1 && (x0 > 0 || x1 < t->w); y++)
    {
        memset(t->g + (size_t) y * w, t->lazy_gray, (size_t) x0);
        memset(t->g + (size_t) y * w + (size_t) x1, t->lazy_gray, w - (size_t) x1);
    }
    memset(t->g + (size_t) y1 * w, t->lazy_gray, (size_t) (t->h - y1) * w);
}

// Writes to slow memory are what a frame costs: a cleared or fully copied-over window stays a note until something needs its bytes
static void win_real(void)
{
    if (s_alias)
    {
        const PD_Tex* t = s_alias;
        for (int y = 0; y < PD_SCREEN_H; y++)
        {
            plane_copy(s_win.g + y * PD_SCREEN_W, t->g + (s_alias_flip ? PD_SCREEN_H - 1 - y : y) * PD_SCREEN_W, PD_SCREEN_W);
        }
        s_alias = NULL;
    }
    else if (s_win_cleared)
    {
        memset(s_win.g, s_win_gray, PD_SCREEN_W * PD_SCREEN_H);
    }
    s_win_cleared = 0;
}

static inline void dst_touch(const PD_Tex* d)
{
    if (d == &s_win && (s_alias || s_win_cleared))
    {
        win_real();
    }
}

PD_Tex* PD_GfxWindowTexture(void)
{
    win_real();
    return &s_win;
}

void PD_GfxSettle(PD_Tex* t)
{
    owed_settle_all();
    win_real();
    if (t)
    {
        lazy_real(t);
    }
}

void PD_GfxInit(void)
{
    tone_build();
    memset(&s_win, 0, sizeof(s_win));
    s_win.format = SDL_PIXELFORMAT_ARGB8888;
    s_win.w = PD_SCREEN_W;
    s_win.h = PD_SCREEN_H;
    s_win.refcount = 1;
    s_win.kind = PD_KIND_DIRECT;
    s_win.blend = SDL_BLENDMODE_NONE;
    s_win.opaque = 1;
    s_win.cr = s_win.cg = s_win.cb = s_win.ca = 255;
    s_win.target = 1;
    s_win.g = (uint8_t*) gx_alloc(PD_SCREEN_W * PD_SCREEN_H);
    if (!s_win.g)
    {
        pd->system->error("VVVVVV: out of memory allocating the %dx%d screen buffer", PD_SCREEN_W, PD_SCREEN_H);
        return;
    }
    s_cur = &s_win;
    s_blendmode = SDL_BLENDMODE_NONE;
    s_dg = 0;
    s_da = 255;
    s_prev_valid = 0;
    s_alias = NULL;
    s_win_cleared = 0;
    s_owed = s_lender = NULL;
    s_owed2 = s_lender2 = NULL;
    memset(s_keeps, 0, sizeof(s_keeps));
    memset(s_row_base, 0, sizeof(s_row_base));
#ifdef TARGET_SIMULATOR
    pd_gfx_noretain = getenv("PD_GFX_NORETAIN") != NULL;
#endif
}

void PD_GfxShutdown(void)
{
    gx_free(s_win.g, PD_SCREEN_W * PD_SCREEN_H);
    gx_free(s_win.a, PD_SCREEN_W * PD_SCREEN_H);
    s_alias = NULL;
    s_win_cleared = 0;
    s_owed = s_lender = NULL;
    s_win.g = s_win.a = NULL;
    s_cur = NULL;
}

SDL_Renderer* PD_GfxRenderer(void)
{
    return (SDL_Renderer*) &s_renderer_tag;
}

SDL_Window* PD_GfxWindow(void)
{
    return (SDL_Window*) &s_window_tag;
}

size_t PD_GfxTextureBytes(void)
{
    return s_bytes;
}

// Palette index -> gray and alpha, with colour and alpha mod applied before the gray conversion.
static void lut_build(PD_Tex* t)
{
    int full = 1;
    int bin = 1;
    for (int i = 0; i < t->ncolors; i++)
    {
        unsigned r = div255(t->pal[i].r * (unsigned) t->cr);
        unsigned g = div255(t->pal[i].g * (unsigned) t->cg);
        unsigned b = div255(t->pal[i].b * (unsigned) t->cb);
        unsigned gray = PD_GrayFormula((uint8_t) r, (uint8_t) g, (uint8_t) b);
        if (t->flags & PD_TEX_INK)
        {
            gray = gray >= PD_INK_THRESHOLD ? 255u : 0u;
        }
        unsigned a = div255(t->pal[i].a * (unsigned) t->ca);
        full &= a == 255;
        bin &= a == 0 || a == 255;
        t->lut[i] = (uint16_t) ((a << 8) | gray);
    }
    t->lut2ok = 0;
    t->lut_full = (uint8_t) full;
    t->lut_bin = (uint8_t) bin;
    t->lutok = 1;
}

static void lut2_build(PD_Tex* t)
{
    for (int i = 0; i < t->ncolors; i++)
    {
        unsigned l = t->lut[i];
        t->lut2[i] = (uint16_t) ((l & 0xFF00u) | ((l & 0xFFu) >= PD_LINEART_BRIGHT ? 255u : (l & 0xFFu)));
    }
    t->lut2ok = 1;
}

static void cells_classify(PD_Tex* t)
{
    if (t->kind != PD_KIND_INDEXED || (t->flags & PD_TEX_INK) || t->w % 8 || t->h % 8)
    {
        return;
    }
    int cw = t->w / 8;
    int ch = t->h / 8;
    uint8_t* bits = (uint8_t*) gx_alloc((size_t) (cw * ch + 7) / 8);
    uint8_t pclass[256];
    for (int i = 0; i < t->ncolors; i++)
    {
        unsigned g = PD_GrayFormula(t->pal[i].r, t->pal[i].g, t->pal[i].b);
        pclass[i] = t->pal[i].a == 0 ? 0 : (g >= PD_LINEART_BRIGHT ? 2 : (g <= PD_LINEART_DARK ? 0 : 1));
    }
    int found = 0;
    for (int cy = 0; bits && cy < ch; cy++)
    {
        for (int cx = 0; cx < cw; cx++)
        {
            int bright = 0, mid = 0, dark = 0;
            for (int y = 0; y < 8; y++)
            {
                const uint8_t* row = t->pix->data + (size_t) (cy * 8 + y) * (size_t) t->pix->rowbytes + cx * 8;
                for (int x = 0; x < 8; x++)
                {
                    int c = pclass[row[x]];
                    bright += c == 2;
                    mid += c == 1;
                    dark += c == 0;
                }
            }
            if (bright > 0 && mid == 0 && dark >= PD_LINEART_MIN_DARK)
            {
                bits[(cy * cw + cx) >> 3] |= (uint8_t) (1u << ((cy * cw + cx) & 7));
                found++;
            }
        }
    }
    t->lut2 = found ? (uint16_t*) gx_alloc(sizeof(uint16_t) * (size_t) t->ncolors) : NULL;
    if (!found || !t->lut2)
    {
        gx_free(bits, bits ? (size_t) (cw * ch + 7) / 8 : 0);
        return;
    }
    t->cells = bits;
}

static void mods_changed(PD_Tex* t)
{
    t->modded = !(t->cr == 255 && t->cg == 255 && t->cb == 255 && t->ca == 255);
    t->mgray = PD_GrayFormula(t->cr, t->cg, t->cb);
    t->lutok = 0;
}

static PD_Tex* tex_new(int kind, int w, int h)
{
    PD_Tex* t = (PD_Tex*) gx_alloc(sizeof(PD_Tex));
    if (!t)
    {
        return NULL;
    }
    t->format = SDL_PIXELFORMAT_ARGB8888;
    t->w = w;
    t->h = h;
    t->refcount = 1;
    t->kind = (uint8_t) kind;
    t->blend = SDL_BLENDMODE_BLEND;
    t->cr = t->cg = t->cb = t->ca = 255;
    t->mgray = 255;
    return t;
}

static SDL_Texture* tex_finish_palette(PD_Tex* t, const SDL_Color* palette, int ncolors, int flags)
{
    t->flags = (uint8_t) flags;
    t->ncolors = ncolors;
    t->pal = (SDL_Color*) gx_alloc(sizeof(SDL_Color) * (size_t) ncolors);
    t->lut = (uint16_t*) gx_alloc(sizeof(uint16_t) * (size_t) ncolors);
    if (!t->pal || !t->lut)
    {
        SDL_DestroyTexture((SDL_Texture*) t);
        SDL_SetError("Out of memory");
        return NULL;
    }
    memcpy(t->pal, palette, sizeof(SDL_Color) * (size_t) ncolors);
    cells_classify(t);
    return (SDL_Texture*) t;
}

static int pix_maxindex(const uint8_t* data, size_t n)
{
    uint8_t m = 0;
    for (size_t i = 0; i < n; i++)
    {
        m = data[i] > m ? data[i] : m;
    }
    return m;
}

SDL_Texture* PD_TextureFromIndexed(int w, int h, uint8_t* indices, const SDL_Color* palette, int ncolors, int flags)
{
    if (w <= 0 || h <= 0 || !indices || !palette || ncolors <= 0 || ncolors > 256)
    {
        free(indices);
        SDL_SetError("Invalid indexed texture");
        return NULL;
    }
    int maxi = pix_maxindex(indices, (size_t) w * (size_t) h);
    int n = maxi + 1 > ncolors ? maxi + 1 : ncolors;
    SDL_Color pad[256];
    memset(pad, 0, sizeof(pad));
    memcpy(pad, palette, sizeof(SDL_Color) * (size_t) ncolors);
    PD_Pix* pix = (PD_Pix*) gx_alloc(sizeof(PD_Pix));
    PD_Tex* t = tex_new(PD_KIND_INDEXED, w, h);
    if (!pix || !t)
    {
        gx_free(pix, sizeof(PD_Pix));
        gx_free(t, sizeof(PD_Tex));
        free(indices);
        SDL_SetError("Out of memory");
        return NULL;
    }
    pix->refs = 1;
    pix->w = w;
    pix->h = h;
    pix->rowbytes = w;
    pix->maxindex = maxi;
    pix->data = indices;
    s_bytes += (size_t) w * (size_t) h;
    t->pix = pix;
    return tex_finish_palette(t, pad, n, flags);
}

SDL_Texture* PD_TextureSharingPixels(SDL_Texture* base, const SDL_Color* palette, int ncolors, int flags)
{
    PD_Tex* b = (PD_Tex*) base;
    if (!b || b->kind != PD_KIND_INDEXED || !palette || ncolors <= 0 || ncolors > 256)
    {
        SDL_SetError("Invalid texture to share pixels with");
        return NULL;
    }
    int n = b->pix->maxindex + 1 > ncolors ? b->pix->maxindex + 1 : ncolors;
    SDL_Color pad[256];
    memset(pad, 0, sizeof(pad));
    memcpy(pad, palette, sizeof(SDL_Color) * (size_t) ncolors);
    PD_Tex* t = tex_new(PD_KIND_INDEXED, b->w, b->h);
    if (!t)
    {
        SDL_SetError("Out of memory");
        return NULL;
    }
    t->pix = b->pix;
    b->pix->refs++;
    return tex_finish_palette(t, pad, n, flags);
}

SDL_Texture* PD_TextureFromMask(int w, int h, uint8_t* bits, int rowbytes, int flags)
{
    if (w <= 0 || h <= 0 || !bits || rowbytes < (w + 7) / 8)
    {
        free(bits);
        SDL_SetError("Invalid mask texture");
        return NULL;
    }
    static const SDL_Color pal[2] = {{255, 255, 255, 0}, {255, 255, 255, 255}};
    PD_Pix* pix = (PD_Pix*) gx_alloc(sizeof(PD_Pix));
    PD_Tex* t = tex_new(PD_KIND_MASK, w, h);
    if (!pix || !t)
    {
        gx_free(pix, sizeof(PD_Pix));
        gx_free(t, sizeof(PD_Tex));
        free(bits);
        SDL_SetError("Out of memory");
        return NULL;
    }
    pix->refs = 1;
    pix->w = w;
    pix->h = h;
    pix->rowbytes = rowbytes;
    pix->data = bits;
    s_bytes += (size_t) rowbytes * (size_t) h;
    t->pix = pix;
    return tex_finish_palette(t, pal, 2, flags);
}

SDL_Texture* SDL_CreateTexture(SDL_Renderer* renderer, SDL_PixelFormat format, SDL_TextureAccess access, int w, int h)
{
    (void) renderer;
    if (w <= 0 || h <= 0)
    {
        SDL_SetError("Texture dimensions must be positive");
        return NULL;
    }
    if (format != SDL_PIXELFORMAT_ARGB8888 || access != SDL_TEXTUREACCESS_TARGET)
    {
        SDL_SetError("Only ARGB8888 target textures are supported");
        return NULL;
    }
    PD_Tex* t = tex_new(PD_KIND_DIRECT, w, h);
    if (!t)
    {
        return NULL;
    }
    t->target = 1;
#ifdef TARGET_SIMULATOR
    if (getenv("PD_GFX_TRACE"))
    {
        fprintf(stderr, "[gfx] target texture %p is %dx%d\n", (void*) t, w, h);
    }
#endif
    return (SDL_Texture*) t;
}

void SDL_DestroyTexture(SDL_Texture* texture)
{
    PD_Tex* t = (PD_Tex*) texture;
    if (!t)
    {
        return;
    }
    if (s_cur == t)
    {
        s_cur = &s_win;
    }
    if (t == s_alias)
    {
        win_real();
    }
    owed_pick(t);
    if (t == s_owed)
    {
        s_owed = s_lender = NULL;
    }
    if (t == s_lender)
    {
        owed_settle();
    }
    for (int i = 0; i < 8; i++)
    {
        if (s_props[i] == t)
        {
            s_props[i] = NULL;
        }
    }
    keep_free(t);
    if (t->kind == PD_KIND_DIRECT)
    {
        size_t n = (size_t) t->w * (size_t) t->h;
        gx_free(t->g, n);
        gx_free(t->a, n);
    }
    else
    {
        if (--t->pix->refs == 0)
        {
            s_bytes -= (size_t) t->pix->rowbytes * (size_t) t->pix->h;
            free(t->pix->data);
            gx_free(t->pix, sizeof(PD_Pix));
        }
        gx_free(t->pal, sizeof(SDL_Color) * (size_t) t->ncolors);
        gx_free(t->lut, sizeof(uint16_t) * (size_t) t->ncolors);
        if (t->cells)
        {
            gx_free(t->cells, (size_t) ((t->w / 8) * (t->h / 8) + 7) / 8);
            gx_free(t->lut2, sizeof(uint16_t) * (size_t) t->ncolors);
        }
        if (t->ocells)
        {
            gx_free(t->ocells, (size_t) ((t->w / 8) * (t->h / 8) + 7) / 8);
        }
    }
    gx_free(t, sizeof(PD_Tex));
}

bool SDL_SetRenderTarget(SDL_Renderer* renderer, SDL_Texture* texture)
{
    (void) renderer;
    PD_Tex* t = (PD_Tex*) texture;
    if (!t)
    {
        s_cur = &s_win;
        return true;
    }
    if (t == s_alias)
    {
        win_real();
    }
    if (!t->target)
    {
        return SDL_SetError("Texture not created with SDL_TEXTUREACCESS_TARGET");
    }
    s_cur = t;
    return true;
}

SDL_Texture* SDL_GetRenderTarget(SDL_Renderer* renderer)
{
    (void) renderer;
    return s_cur == &s_win ? NULL : (SDL_Texture*) s_cur;
}

bool SDL_SetTextureColorMod(SDL_Texture* texture, Uint8 r, Uint8 g, Uint8 b)
{
    PD_Tex* t = (PD_Tex*) texture;
    if (!t)
    {
        return SDL_SetError("Parameter 'texture' is invalid");
    }
    if (t->cr != r || t->cg != g || t->cb != b)
    {
        t->cr = r;
        t->cg = g;
        t->cb = b;
        mods_changed(t);
    }
    return true;
}

bool SDL_GetTextureColorMod(SDL_Texture* texture, Uint8* r, Uint8* g, Uint8* b)
{
    PD_Tex* t = (PD_Tex*) texture;
    if (!t)
    {
        return SDL_SetError("Parameter 'texture' is invalid");
    }
    if (r)
    {
        *r = t->cr;
    }
    if (g)
    {
        *g = t->cg;
    }
    if (b)
    {
        *b = t->cb;
    }
    return true;
}

bool SDL_SetTextureAlphaMod(SDL_Texture* texture, Uint8 alpha)
{
    PD_Tex* t = (PD_Tex*) texture;
    if (!t)
    {
        return SDL_SetError("Parameter 'texture' is invalid");
    }
    if (t->ca != alpha)
    {
        t->ca = alpha;
        mods_changed(t);
    }
    return true;
}

bool SDL_GetTextureAlphaMod(SDL_Texture* texture, Uint8* alpha)
{
    PD_Tex* t = (PD_Tex*) texture;
    if (!t)
    {
        return SDL_SetError("Parameter 'texture' is invalid");
    }
    if (alpha)
    {
        *alpha = t->ca;
    }
    return true;
}

bool SDL_SetTextureBlendMode(SDL_Texture* texture, SDL_BlendMode blendMode)
{
    PD_Tex* t = (PD_Tex*) texture;
    if (!t)
    {
        return SDL_SetError("Parameter 'texture' is invalid");
    }
    if (blendMode != SDL_BLENDMODE_NONE && blendMode != SDL_BLENDMODE_BLEND)
    {
        return SDL_SetError("Unsupported blend mode");
    }
    t->blend = (uint8_t) blendMode;
    return true;
}

bool SDL_GetTextureBlendMode(SDL_Texture* texture, SDL_BlendMode* blendMode)
{
    PD_Tex* t = (PD_Tex*) texture;
    if (!t)
    {
        return SDL_SetError("Parameter 'texture' is invalid");
    }
    if (blendMode)
    {
        *blendMode = t->blend;
    }
    return true;
}

bool SDL_SetTextureScaleMode(SDL_Texture* texture, SDL_ScaleMode scaleMode)
{
    (void) scaleMode;
    return texture ? true : SDL_SetError("Parameter 'texture' is invalid");
}

SDL_PropertiesID SDL_GetTextureProperties(SDL_Texture* texture)
{
    if (!texture)
    {
        SDL_SetError("Parameter 'texture' is invalid");
        return 0;
    }
    unsigned slot = s_props_n++ & 7u;
    s_props[slot] = (PD_Tex*) texture;
    return (SDL_PropertiesID) (slot + 1u);
}

// The property names are matched by address first: the game's literals are merged with ours at link time, and any other address takes the strcmp path below.
static const char* const k_pn_format = SDL_PROP_TEXTURE_FORMAT_NUMBER;
static const char* const k_pn_access = SDL_PROP_TEXTURE_ACCESS_NUMBER;
static const char* const k_pn_width = SDL_PROP_TEXTURE_WIDTH_NUMBER;
static const char* const k_pn_height = SDL_PROP_TEXTURE_HEIGHT_NUMBER;

static Sint64 prop_by_name(const PD_Tex* t, const char* name, Sint64 default_value)
{
    if (strcmp(name, k_pn_format) == 0)
    {
        return (Sint64) t->format;
    }
    if (strcmp(name, k_pn_access) == 0)
    {
        return t->target ? SDL_TEXTUREACCESS_TARGET : SDL_TEXTUREACCESS_STATIC;
    }
    if (strcmp(name, k_pn_width) == 0)
    {
        return t->w;
    }
    if (strcmp(name, k_pn_height) == 0)
    {
        return t->h;
    }
    return default_value;
}

Sint64 SDL_GetNumberProperty(SDL_PropertiesID props, const char* name, Sint64 default_value)
{
    if (props < 1 || props > 8 || !name || !s_props[props - 1])
    {
        return default_value;
    }
    const PD_Tex* t = s_props[props - 1];
    if (name == k_pn_width)
    {
        return t->w;
    }
    if (name == k_pn_height)
    {
        return t->h;
    }
    if (name == k_pn_format)
    {
        return (Sint64) t->format;
    }
    if (name == k_pn_access)
    {
        return t->target ? SDL_TEXTUREACCESS_TARGET : SDL_TEXTUREACCESS_STATIC;
    }
    return prop_by_name(t, name, default_value);
}

bool SDL_SetRenderDrawBlendMode(SDL_Renderer* renderer, SDL_BlendMode blendMode)
{
    (void) renderer;
    if (blendMode != SDL_BLENDMODE_NONE && blendMode != SDL_BLENDMODE_BLEND)
    {
        return SDL_SetError("Unsupported blend mode");
    }
    s_blendmode = (uint8_t) blendMode;
    return true;
}

bool SDL_SetRenderDrawColor(SDL_Renderer* renderer, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
    (void) renderer;
    s_dg = PD_GrayFormula(r, g, b);
    s_da = a;
    return true;
}

bool SDL_SetRenderVSync(SDL_Renderer* renderer, int vsync)
{
    (void) renderer;
    (void) vsync;
    return true;
}

bool SDL_SetDefaultTextureScaleMode(SDL_Renderer* renderer, SDL_ScaleMode scale_mode)
{
    (void) renderer;
    (void) scale_mode;
    return true;
}

SDL_Surface* SDL_RenderReadPixels(SDL_Renderer* renderer, const SDL_Rect* rect)
{
    (void) renderer;
    (void) rect;
    SDL_SetError("Reading back pixels is not supported");
    return NULL;
}

bool SDL_UpdateTexture(SDL_Texture* texture, const SDL_Rect* rect, const void* pixels, int pitch)
{
    (void) texture;
    (void) rect;
    (void) pixels;
    (void) pitch;
    return SDL_SetError("Updating textures is not supported");
}

// Called when an operation is about to cover every pixel with opaque colour: the alpha plane goes, so later writes touch one plane
static void set_opaque(PD_Tex* d)
{
    owed_pick(d);
    if (d == s_owed)
    {
        s_owed = s_lender = NULL;
    }
    d->lazy = 0;
    if (d->a)
    {
        gx_free(d->a, (size_t) d->w * (size_t) d->h);
        d->a = NULL;
    }
    d->opaque = 1;
}

static int tex_oom(const PD_Tex* d, const char* what)
{
    pd->system->error("VVVVVV: out of memory adding the %s plane of a %dx%d texture (%u bytes of textures live)", what, d->w, d->h, (unsigned) s_bytes);
    return 0;
}

// Gray exists from the first write on, alpha only while some pixel may be translucent; trans says this write will make one.
static int tex_prep_slow(PD_Tex* d, int trans)
{
    size_t n = (size_t) d->w * (size_t) d->h;
    int fresh = 0;
#ifdef TARGET_SIMULATOR
    if (trans && d->opaque && d->target && getenv("PD_GFX_OPAQUE"))
    {
        fprintf(stderr, "[gfx] frame %u: %p %dx%d stops being opaque\n", s_frame_no, (void*) d, d->w, d->h);
    }
#endif
    if (!d->g)
    {
        d->g = (uint8_t*) gx_alloc(n);
        if (!d->g)
        {
            return tex_oom(d, "gray");
        }
        fresh = 1;
    }
    if (d->a)
    {
        d->opaque = d->opaque && !trans;
        return 1;
    }
    if (d->opaque && !trans)
    {
        return 1;
    }
    d->a = (uint8_t*) gx_alloc(n);
    if (!d->a)
    {
        if (fresh)
        {
            gx_free(d->g, n);
            d->g = NULL;
        }
        return tex_oom(d, "alpha");
    }
    if (d->opaque)
    {
        memset(d->a, 255, n);
    }
    d->opaque = 0;
    return 1;
}

static inline int tex_prep(PD_Tex* d, int trans)
{
    owed_pick(d);
    if (d == s_owed)
    {
        owed_settle();
    }
    if (d->lazy)
    {
        lazy_real(d);
    }
    d->ver = ++s_ver;
    keep_drop(d);
    if (d->g && !d->a && d->opaque && !trans)
    {
        return 1;
    }
    return tex_prep_slow(d, trans);
}

static inline int tex_prep_at(PD_Tex* d, int trans, int x0, int y0, int x1, int y1, int covers)
{
    if (!d->keep || trans)
    {
        return tex_prep(d, trans);
    }
    owed_pick(d);
    if (d == s_owed)
    {
        owed_settle();
    }
    d->ver = ++s_ver;
    keep_write(d, x0, y0, x1, y1, covers);
    if (d->lazy == 1)
    {
        lazy_real(d);
    }
    return d->g && !d->a && d->opaque ? 1 : tex_prep_slow(d, 0);
}

static inline unsigned us_now(void)
{
    return (unsigned) (pd->system->getElapsedTime() * 1000000.0f);
}

static bool clear_inner(SDL_Renderer* renderer);

bool SDL_RenderClear(SDL_Renderer* renderer)
{
    if (!pd_gfx_timed)
    {
        return clear_inner(renderer);
    }
    const unsigned t0 = us_now();
    const bool ok = clear_inner(renderer);
    pd_gfx_stats.us_clear += us_now() - t0;
    return ok;
}

static bool clear_inner(SDL_Renderer* renderer)
{
    (void) renderer;
    PD_Tex* d = s_cur;
    size_t n = (size_t) d->w * (size_t) d->h;
    int opaque = s_da == 255;
    if (d == &s_win && opaque && d->g && !d->a)
    {
        s_alias = NULL;
        s_win_cleared = 1;
        s_win_gray = s_dg;
        d->opaque = 1;
        return true;
    }
    dst_touch(d);
    owed_pick(d);
    if (d == s_lender)
    {
        owed_return();
    }
    else if (d == s_owed && !opaque)
    {
        owed_settle();
    }
    d->ver = ++s_ver;
    if (opaque && d->g && d != &s_win)
    {
        set_opaque(d);
        d->lazy = 1;
        d->lazy_gray = s_dg;
        keep_clear(d);
        return true;
    }
    keep_drop(d);
    d->lazy = 0;
    if (opaque)
    {
        if (!d->g && !(d->g = (uint8_t*) gx_alloc(n)))
        {
            tex_oom(d, "gray");
            return false;
        }
    }
    else if (!tex_prep(d, 1))
    {
        return false;
    }
    GFX_TRACE("[gfx] clear %p %dx%d colour %d alpha %d\n", (void*) d, d->w, d->h, s_dg, s_da);
    pd_gfx_stats.clears++;
    pd_gfx_stats.clear_bytes += (unsigned) n * (opaque ? 1u : 2u);
    memset(d->g, s_dg, n);
    if (opaque)
    {
        set_opaque(d);
    }
    else
    {
        memset(d->a, s_da, n);
    }
    return true;
}

// Primitive modes: 0 draws nothing, 1 writes the colour, 2 blends it.
static void prim_begin(PD_Tex* d, int x0, int y0, int x1, int y1, int fill)
{
    dst_touch(d);
    if (s_blendmode == SDL_BLENDMODE_BLEND)
    {
        s_pm = s_da == 255 ? 1 : (s_da == 0 ? 0 : 2);
    }
    else
    {
        s_pm = 1;
    }
    if (s_pm && !tex_prep_at(d, s_blendmode != SDL_BLENDMODE_BLEND && s_da != 255, x0, y0, x1, y1, fill && s_pm == 1))
    {
        s_pm = 0;
    }
}

static inline void put_px(PD_Tex* d, int x, int y)
{
    if (d == s_lender)
    {
        owed_rows(y, y + 1);
    }
    size_t o = (size_t) y * (size_t) d->w + (size_t) x;
    if (s_pm == 1)
    {
        d->g[o] = s_dg;
        if (!d->opaque)
        {
            d->a[o] = s_da;
        }
    }
    else if (s_pm == 2)
    {
        d->g[o] = bl_m(s_dg, d->g[o], s_da);
        if (!d->opaque)
        {
            d->a[o] = bl_a(s_da, d->a[o]);
        }
    }
}

static void put_span(PD_Tex* d, int x, int y, int n)
{
    if (d == s_lender)
    {
        owed_rows(y, y + 1);
    }
    size_t o = (size_t) y * (size_t) d->w + (size_t) x;
    if (s_pm == 1)
    {
        memset(d->g + o, s_dg, (size_t) n);
        if (!d->opaque)
        {
            memset(d->a + o, s_da, (size_t) n);
        }
    }
    else if (s_pm == 2)
    {
        uint8_t* g = d->g + o;
        uint8_t* a = d->opaque ? NULL : d->a + o;
        int opq = d->opaque;
        for (int i = 0; i < n; i++)
        {
            g[i] = bl_m(s_dg, g[i], s_da);
            if (!opq)
            {
                a[i] = bl_a(s_da, a[i]);
            }
        }
    }
}

static void fill_ints(PD_Tex* d, int x, int y, int w, int h)
{
    if (w < 0)
    {
        x += w;
        w = -w;
    }
    if (h < 0)
    {
        y += h;
        h = -h;
    }
    int x1 = x + w;
    int y1 = y + h;
    x = x < 0 ? 0 : x;
    y = y < 0 ? 0 : y;
    x1 = x1 > d->w ? d->w : x1;
    y1 = y1 > d->h ? d->h : y1;
    if (x >= x1 || y >= y1)
    {
        return;
    }
    if (x == 0 && y == 0 && x1 == d->w && y1 == d->h && s_da == 255 && d->g)
    {
        if (d != &s_win)
        {
            owed_pick(d);
            if (d == s_lender)
            {
                owed_return();
            }
            d->ver = ++s_ver;
            set_opaque(d);
            d->lazy = 1;
            d->lazy_gray = s_dg;
            keep_clear(d);
            pd_gfx_stats.fills++;
            return;
        }
        set_opaque(d);
    }
    prim_begin(d, x, y, x1, y1, 1);
    if ((x1 - x) * (y1 - y) >= 16384 || GFX_TRACE_ALL)
    {
        GFX_TRACE("[gfx] fill %p %dx%d at %d,%d colour %d alpha %d mode %d\n", (void*) d, x1 - x, y1 - y, x, y, s_dg, s_da, s_pm);
    }
    pd_gfx_stats.fills++;
    pd_gfx_stats.fill_bytes += (unsigned) ((x1 - x) * (y1 - y)) * (d->opaque ? 1u : 2u);
    for (int j = y; j < y1; j++)
    {
        put_span(d, x, j, x1 - x);
    }
}

static bool fill_rect_slow(SDL_Renderer* renderer, const SDL_FRect* rect);

static bool fill_rect_fast(SDL_Renderer* renderer, const SDL_FRect* rect)
{
    FAST_CALL(fill_rect_slow, renderer, rect, 0, 0);
    return fill_rect_slow(renderer, rect);
}

bool SDL_RenderFillRect(SDL_Renderer* renderer, const SDL_FRect* rect)
{
    if (!pd_gfx_timed)
    {
        return fill_rect_fast(renderer, rect);
    }
    const unsigned t0 = us_now();
    const bool ok = fill_rect_fast(renderer, rect);
    pd_gfx_stats.us_fill += us_now() - t0;
    return ok;
}

static bool fill_rect_slow(SDL_Renderer* renderer, const SDL_FRect* rect)
{
    (void) renderer;
    PD_Tex* d = s_cur;
    if (!rect)
    {
        fill_ints(d, 0, 0, d->w, d->h);
    }
    else
    {
        fill_ints(d, (int) rect->x, (int) rect->y, (int) rect->w, (int) rect->h);
    }
    return true;
}

static void line_clip_fix(int* v, int lo, int hi)
{
    *v = *v < lo ? lo : (*v > hi ? hi : *v);
}

enum
{
    OC_TOP = 1,
    OC_BOTTOM = 2,
    OC_LEFT = 4,
    OC_RIGHT = 8
};

static int outcode(int x, int y, int w, int h)
{
    int c = 0;
    if (y < 0)
    {
        c |= OC_TOP;
    }
    else if (y > h - 1)
    {
        c |= OC_BOTTOM;
    }
    if (x < 0)
    {
        c |= OC_LEFT;
    }
    else if (x > w - 1)
    {
        c |= OC_RIGHT;
    }
    return c;
}

static inline int muldiv(int a, int b, int c)
{
    if (a > -46000 && a < 46000 && b > -46000 && b < 46000)
    {
        return a * b / c;
    }
    return (int) ((int64_t) a * b / c);
}

// Cohen-Sutherland clipping with the integer arithmetic SDL uses, so clipped lines trace the same pixels.
static bool clip_line(int w, int h, int* X1, int* Y1, int* X2, int* Y2)
{
    int x1 = *X1, y1 = *Y1, x2 = *X2, y2 = *Y2;
    int r = w - 1, b = h - 1;
    if (x1 >= 0 && x1 <= r && x2 >= 0 && x2 <= r && y1 >= 0 && y1 <= b && y2 >= 0 && y2 <= b)
    {
        return true;
    }
    if ((x1 < 0 && x2 < 0) || (x1 > r && x2 > r) || (y1 < 0 && y2 < 0) || (y1 > b && y2 > b))
    {
        return false;
    }
    if (y1 == y2)
    {
        line_clip_fix(&x1, 0, r);
        line_clip_fix(&x2, 0, r);
    }
    else if (x1 == x2)
    {
        line_clip_fix(&y1, 0, b);
        line_clip_fix(&y2, 0, b);
    }
    else
    {
        int oc1 = outcode(x1, y1, w, h);
        int oc2 = outcode(x2, y2, w, h);
        int x = 0, y = 0;
        while (oc1 || oc2)
        {
            if (oc1 & oc2)
            {
                return false;
            }
            int oc = oc1 ? oc1 : oc2;
            if (oc & OC_TOP)
            {
                y = 0;
                x = x1 + muldiv(x2 - x1, y - y1, y2 - y1);
            }
            else if (oc & OC_BOTTOM)
            {
                y = b;
                x = x1 + muldiv(x2 - x1, y - y1, y2 - y1);
            }
            else if (oc & OC_LEFT)
            {
                x = 0;
                y = y1 + muldiv(y2 - y1, x - x1, x2 - x1);
            }
            else
            {
                x = r;
                y = y1 + muldiv(y2 - y1, x - x1, x2 - x1);
            }
            if (oc1)
            {
                x1 = x;
                y1 = y;
                oc1 = outcode(x, y, w, h);
            }
            else
            {
                x2 = x;
                y2 = y;
                oc2 = outcode(x, y, w, h);
            }
        }
    }
    *X1 = x1;
    *Y1 = y1;
    *X2 = x2;
    *Y2 = y2;
    return true;
}

static inline int iabs(int v)
{
    return v < 0 ? -v : v;
}

static void draw_line_raw(PD_Tex* d, int x1, int y1, int x2, int y2, int draw_end)
{
    if (y1 == y2)
    {
        int lo = x1 <= x2 ? x1 : x2;
        int len = iabs(x2 - x1) + 1;
        if (!draw_end)
        {
            len--;
            lo += x1 > x2;
        }
        if (len > 0)
        {
            put_span(d, lo, y1, len);
        }
        return;
    }
    int dx = iabs(x2 - x1);
    int dy = iabs(y2 - y1);
    int xi = x2 >= x1 ? 1 : -1;
    int yi = y2 >= y1 ? 1 : -1;
    if (x1 == x2 || dx == dy)
    {
        int n = dy + (draw_end ? 1 : 0);
        int x = x1, y = y1;
        int sx = x1 == x2 ? 0 : xi;
        while (n-- > 0)
        {
            put_px(d, x, y);
            x += sx;
            y += yi;
        }
        return;
    }
    int n, dd, dinc1, dinc2, xinc1, xinc2, yinc1, yinc2;
    if (dx >= dy)
    {
        n = dx + 1;
        dd = dy * 2 - dx;
        dinc1 = dy * 2;
        dinc2 = (dy - dx) * 2;
        xinc1 = xi;
        xinc2 = xi;
        yinc1 = 0;
        yinc2 = yi;
    }
    else
    {
        n = dy + 1;
        dd = dx * 2 - dy;
        dinc1 = dx * 2;
        dinc2 = (dx - dy) * 2;
        xinc1 = 0;
        xinc2 = xi;
        yinc1 = yi;
        yinc2 = yi;
    }
    if (!draw_end)
    {
        n--;
    }
    int x = x1, y = y1;
    for (int i = 0; i < n; i++)
    {
        put_px(d, x, y);
        if (dd < 0)
        {
            dd += dinc1;
            x += xinc1;
            y += yinc1;
        }
        else
        {
            dd += dinc2;
            x += xinc2;
            y += yinc2;
        }
    }
}

static void poly_lines(PD_Tex* d, const int* px, const int* py, int count)
{
    int bx0 = d->w, by0 = d->h, bx1 = 0, by1 = 0;
    for (int i = 0; i < count; i++)
    {
        bx0 = px[i] < bx0 ? px[i] : bx0;
        by0 = py[i] < by0 ? py[i] : by0;
        bx1 = px[i] + 1 > bx1 ? px[i] + 1 : bx1;
        by1 = py[i] + 1 > by1 ? py[i] + 1 : by1;
    }
    bx0 = bx0 < 0 ? 0 : bx0;
    by0 = by0 < 0 ? 0 : by0;
    bx1 = bx1 > d->w ? d->w : bx1;
    by1 = by1 > d->h ? d->h : by1;
    if (bx0 >= bx1 || by0 >= by1)
    {
        return;
    }
    prim_begin(d, bx0, by0, bx1, by1, 0);
    if (s_pm == 0)
    {
        return;
    }
    int all_same = 1;
    for (int i = 1; i < count; i++)
    {
        all_same &= px[i] == px[0] && py[i] == py[0];
    }
    for (int i = 1; i < count; i++)
    {
        int x1 = px[i - 1], y1 = py[i - 1], x2 = px[i], y2 = py[i];
        if (!clip_line(d->w, d->h, &x1, &y1, &x2, &y2))
        {
            continue;
        }
        int end = x2 != px[i] || y2 != py[i];
        draw_line_raw(d, x1, y1, x2, y2, end);
    }
    int lx = px[count - 1], ly = py[count - 1];
    if ((lx != px[0] || ly != py[0] || (all_same && s_blendmode == SDL_BLENDMODE_NONE)) && lx >= 0 && ly >= 0 && lx < d->w && ly < d->h)
    {
        put_px(d, lx, ly);
    }
}

bool SDL_RenderLine(SDL_Renderer* renderer, float x1, float y1, float x2, float y2)
{
    (void) renderer;
    int px[2] = {(int) x1, (int) x2};
    int py[2] = {(int) y1, (int) y2};
    poly_lines(s_cur, px, py, 2);
    return true;
}

bool SDL_RenderRect(SDL_Renderer* renderer, const SDL_FRect* rect)
{
    (void) renderer;
    PD_Tex* d = s_cur;
    float fx = 0.0f, fy = 0.0f, fw = (float) d->w, fh = (float) d->h;
    if (rect)
    {
        fx = rect->x;
        fy = rect->y;
        fw = rect->w;
        fh = rect->h;
    }
    int x1 = (int) fx;
    int y1 = (int) fy;
    int x2 = (int) (fx + fw - 1.0f);
    int y2 = (int) (fy + fh - 1.0f);
    int px[5] = {x1, x2, x2, x1, x1};
    int py[5] = {y1, y1, y2, y2, y1};
    poly_lines(d, px, py, 5);
    return true;
}

bool SDL_RenderPoint(SDL_Renderer* renderer, float x, float y)
{
    (void) renderer;
    PD_Tex* d = s_cur;
    int ix = (int) x;
    int iy = (int) y;
    if (ix >= 0 && iy >= 0 && ix < d->w && iy < d->h)
    {
        prim_begin(d, ix, iy, ix + 1, iy + 1, 1);
        put_px(d, ix, iy);
    }
    return true;
}

bool SDL_RenderPoints(SDL_Renderer* renderer, const SDL_FPoint* points, int count)
{
    (void) renderer;
    PD_Tex* d = s_cur;
    if (!points || count < 0)
    {
        return SDL_SetError("Invalid points");
    }
    prim_begin(d, 0, 0, d->w, d->h, 0);
    for (int i = 0; i < count; i++)
    {
        int ix = (int) points[i].x;
        int iy = (int) points[i].y;
        if (ix >= 0 && iy >= 0 && ix < d->w && iy < d->h)
        {
            put_px(d, ix, iy);
        }
    }
    return true;
}

// Blend formulas follow the renderer's per-path rounding: 0 exact, 1 separate floors, 2 shifted with forced opaque alpha.
enum
{
    FM_EXACT,
    FM_SEP,
    FM_SHIFT
};

static inline uint8_t* plane_at(uint8_t* p, size_t o)
{
    return p ? p + o : NULL;
}

static inline void comp_line(uint8_t* dg, uint8_t* da, const uint8_t* lg, const uint8_t* la, int n, int blend, int fm, int wa)
{
    if (!blend)
    {
        memcpy(dg, lg, (size_t) n);
        if (wa)
        {
            memcpy(da, la, (size_t) n);
        }
        return;
    }
    for (int i = 0; i < n; i++)
    {
        unsigned a = la[i];
        if (a == 0)
        {
            continue;
        }
        if (a == 255)
        {
            dg[i] = lg[i];
            if (wa)
            {
                da[i] = 255;
            }
            continue;
        }
        if (fm == FM_SHIFT)
        {
            dg[i] = bl_s(lg[i], dg[i], (int) a);
            if (wa)
            {
                da[i] = 255;
            }
            continue;
        }
        dg[i] = fm == FM_SEP ? bl_m(lg[i], dg[i], a) : bl_c(lg[i], dg[i], a);
        if (wa)
        {
            da[i] = bl_a(a, da[i]);
        }
    }
}

// Unscaled copy from a direct texture; keyed rows test alpha eight bytes at a time.
static void direct_fast(PD_Tex* d, const PD_Tex* s, int sx, int sy, int dx, int dy, int w, int h, int wa)
{
    for (int j = 0; j < h; j++)
    {
        const uint8_t* sg = s->g + (size_t) (sy + j) * (size_t) s->w + (size_t) sx;
        const uint8_t* sa = plane_at(s->a, (size_t) (sy + j) * (size_t) s->w + (size_t) sx);
        uint8_t* dg = d->g + (size_t) (dy + j) * (size_t) d->w + (size_t) dx;
        uint8_t* da = wa ? plane_at(d->a, (size_t) (dy + j) * (size_t) d->w + (size_t) dx) : NULL;
        if (s->opaque || s->blend == SDL_BLENDMODE_NONE)
        {
            plane_copy(dg, sg, (size_t) w);
            if (wa)
            {
                if (s->opaque)
                {
                    memset(da, 255, (size_t) w);
                }
                else
                {
                    plane_copy(da, sa, (size_t) w);
                }
            }
            continue;
        }
        int x = 0;
        for (; x + 8 <= w; x += 8)
        {
            uint32_t a0 = ld32(sa + x);
            uint32_t a1 = ld32(sa + x + 4);
            if ((a0 | a1) == 0)
            {
                continue;
            }
            if ((a0 & a1) == 0xFFFFFFFFu)
            {
                st32(dg + x, ld32(sg + x));
                st32(dg + x + 4, ld32(sg + x + 4));
                if (wa)
                {
                    st32(da + x, a0);
                    st32(da + x + 4, a1);
                }
                continue;
            }
            comp_line(dg + x, plane_at(da, (size_t) x), sg + x, sa + x, 8, 1, FM_EXACT, wa);
        }
        if (x < w)
        {
            comp_line(dg + x, plane_at(da, (size_t) x), sg + x, sa + x, w - x, 1, FM_EXACT, wa);
        }
    }
}

static void indexed_fast(PD_Tex* d, const PD_Tex* s, int sx, int sy, int dx, int dy, int w, int h, int blend, int wa)
{
    const uint16_t* lut = s->lut;
    for (int j = 0; j < h; j++)
    {
        const uint8_t* p = s->pix->data + (size_t) (sy + j) * (size_t) s->pix->rowbytes + (size_t) sx;
        uint8_t* dg = d->g + (size_t) (dy + j) * (size_t) d->w + (size_t) dx;
        uint8_t* da = wa ? plane_at(d->a, (size_t) (dy + j) * (size_t) d->w + (size_t) dx) : NULL;
        if (s->lut_full)
        {
            for (int i = 0; i < w; i++)
            {
                dg[i] = (uint8_t) lut[p[i]];
            }
            if (wa)
            {
                memset(da, 255, (size_t) w);
            }
        }
        else if (blend && !wa)
        {
            for (int i = 0; i < w; i++)
            {
                unsigned l = lut[p[i]];
                dg[i] = (l >> 8) ? (uint8_t) l : dg[i];
            }
        }
        else if (blend)
        {
            for (int i = 0; i < w; i++)
            {
                unsigned l = lut[p[i]];
                if (l >> 8)
                {
                    dg[i] = (uint8_t) l;
                    da[i] = 255;
                }
            }
        }
        else
        {
            for (int i = 0; i < w; i++)
            {
                unsigned l = lut[p[i]];
                dg[i] = (uint8_t) l;
                da[i] = (uint8_t) (l >> 8);
            }
        }
    }
}

static inline void span_set(uint8_t* p, uint8_t v, int n)
{
    if (n < 16)
    {
        while (n-- > 0)
        {
            *p++ = v;
        }
        return;
    }
    memset(p, v, (size_t) n);
}

// Opaque-white-bit masks at integer scales: per source row, gather runs of set bits once, then replay them for each repeated destination row.
static int mask_blit(PD_Tex* d, const PD_Tex* s, int sx, int sy, int dx, int dy, int zx, int zy, int cx0, int cy0, int cx1, int cy1, int wa)
{
    int c0 = (cx0 - dx) / zx;
    int c1 = (cx1 - dx + zx - 1) / zx;
    if (c1 - c0 > 256)
    {
        return 0;
    }
    uint8_t g1 = (uint8_t) s->lut[1];
    uint16_t rx[132];
    uint16_t rl[132];
    int oy = (cy0 - dy) / zy;
    int rem = cy0 - dy - oy * zy;
    int built = -1;
    int n = 0;
    for (int y = cy0; y < cy1; y++)
    {
        if (built != oy)
        {
            built = oy;
            n = 0;
            const uint8_t* row = s->pix->data + (size_t) (sy + oy) * (size_t) s->pix->rowbytes;
            int c = c0;
            while (c < c1)
            {
                int bx = sx + c;
                unsigned bits = ((unsigned) row[bx >> 3] << (bx & 7)) & 0xFFu;
                int avail = 8 - (bx & 7);
                avail = avail < c1 - c ? avail : c1 - c;
                bits &= (0xFFu << (8 - avail)) & 0xFFu;
                int pos = 0;
                while (bits)
                {
                    int lz = __builtin_clz(bits) - 24;
                    bits = (bits << lz) & 0xFFu;
                    pos += lz;
                    unsigned inv = ~bits & 0xFFu;
                    int ones = inv ? __builtin_clz(inv) - 24 : 8;
                    if (n && rx[n - 1] + rl[n - 1] == c + pos)
                    {
                        rl[n - 1] = (uint16_t) (rl[n - 1] + ones);
                    }
                    else
                    {
                        rx[n] = (uint16_t) (c + pos);
                        rl[n] = (uint16_t) ones;
                        n++;
                    }
                    bits = (bits << ones) & 0xFFu;
                    pos += ones;
                }
                c += avail;
            }
        }
        size_t o = (size_t) y * (size_t) d->w;
        for (int i = 0; i < n; i++)
        {
            int x0 = dx + rx[i] * zx;
            int x1 = x0 + rl[i] * zx;
            x0 = x0 < cx0 ? cx0 : x0;
            x1 = x1 > cx1 ? cx1 : x1;
            if (x0 < x1)
            {
                span_set(d->g + o + x0, g1, x1 - x0);
                if (wa)
                {
                    span_set(d->a + o + x0, 255, x1 - x0);
                }
            }
        }
        if (++rem == zy)
        {
            rem = 0;
            oy++;
        }
    }
    return 1;
}

static void map_axis(uint16_t* out, int u0, int n, int sn, int dn, int flip)
{
    if (dn % sn == 0)
    {
        int z = dn / sn;
        int q = u0 / z;
        int r = u0 - q * z;
        for (int i = 0; i < n; i++)
        {
            out[i] = (uint16_t) (flip ? sn - 1 - q : q);
            if (++r == z)
            {
                r = 0;
                q++;
            }
        }
        return;
    }
    uint32_t step = ((uint32_t) sn << 16) / (uint32_t) dn;
    uint32_t pos = step / 2 + step * (uint32_t) u0;
    for (int i = 0; i < n; i++)
    {
        int q = (int) (pos >> 16);
        q = q < sn ? q : sn - 1;
        out[i] = (uint16_t) (flip ? sn - 1 - q : q);
        pos += step;
    }
}

static void fetch_line(const PD_Tex* s, int srow, const uint16_t* xm, int sx, int n, uint8_t* lg, uint8_t* la)
{
    if (s->kind == PD_KIND_DIRECT)
    {
        const uint8_t* g = s->g + (size_t) srow * (size_t) s->w + (size_t) sx;
        const uint8_t* a = plane_at(s->a, (size_t) srow * (size_t) s->w + (size_t) sx);
        int cm = s->cr != 255 || s->cg != 255 || s->cb != 255;
        if (!a)
        {
            for (int i = 0; i < n; i++)
            {
                unsigned v = g[xm[i]];
                lg[i] = (uint8_t) (cm ? div255(v * s->mgray) : v);
                la[i] = s->ca;
            }
            return;
        }
        for (int i = 0; i < n; i++)
        {
            unsigned v = g[xm[i]];
            unsigned al = a[xm[i]];
            lg[i] = (uint8_t) (cm ? div255(v * s->mgray) : v);
            la[i] = (uint8_t) (s->ca == 255 ? al : div255(al * s->ca));
        }
    }
    else if (s->kind == PD_KIND_INDEXED)
    {
        const uint8_t* p = s->pix->data + (size_t) srow * (size_t) s->pix->rowbytes + (size_t) sx;
        for (int i = 0; i < n; i++)
        {
            unsigned l = s->lut[p[xm[i]]];
            lg[i] = (uint8_t) l;
            la[i] = (uint8_t) (l >> 8);
        }
    }
    else
    {
        const uint8_t* row = s->pix->data + (size_t) srow * (size_t) s->pix->rowbytes;
        for (int i = 0; i < n; i++)
        {
            int x = sx + xm[i];
            unsigned l = s->lut[(row[x >> 3] >> (7 - (x & 7))) & 1];
            lg[i] = (uint8_t) l;
            la[i] = (uint8_t) (l >> 8);
        }
    }
}

static void blit_general(PD_Tex* d, const PD_Tex* s, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip, int cx0, int cy0, int cx1, int cy1, int wa)
{
    static uint16_t xm[CHUNK];
    static uint16_t ym[CHUNK];
    static uint8_t lg[CHUNK];
    static uint8_t la[CHUNK];
    int blend = s->blend == SDL_BLENDMODE_BLEND;
    // The renderer's flip path writes colour premultiplied by alpha when the blend mode is none.
    int premul = flip && !blend;
    int fm = FM_EXACT;
    int scaled = dw != sw || dh != sh;
    int inside = dx >= 0 && dy >= 0 && dx + dw <= d->w && dy + dh <= d->h;
    if (s->modded || (scaled && !flip && inside))
    {
        fm = FM_SEP;
    }
    else if (!scaled && !flip && s->kind != PD_KIND_DIRECT)
    {
        fm = FM_SHIFT;
    }
    for (int cs = cx0; cs < cx1; cs += CHUNK)
    {
        int n = cx1 - cs < CHUNK ? cx1 - cs : CHUNK;
        map_axis(xm, cs - dx, n, sw, dw, flip & 1);
        for (int ys = cy0; ys < cy1; ys += CHUNK)
        {
            int m = cy1 - ys < CHUNK ? cy1 - ys : CHUNK;
            map_axis(ym, ys - dy, m, sh, dh, flip & 2);
            for (int j = 0; j < m; j++)
            {
                fetch_line(s, sy + ym[j], xm, sx, n, lg, la);
                if (premul)
                {
                    for (int i = 0; i < n; i++)
                    {
                        lg[i] = (uint8_t) div255((unsigned) lg[i] * la[i]);
                    }
                }
                size_t o = (size_t) (ys + j) * (size_t) d->w + (size_t) cs;
                comp_line(d->g + o, wa ? plane_at(d->a, o) : NULL, lg, la, n, blend, fm, wa);
            }
        }
    }
}

static bool clear_rect(PD_Tex* d, int x0, int y0, int x1, int y1)
{
    if (!tex_prep(d, 1))
    {
        return false;
    }
    for (int y = y0; y < y1; y++)
    {
        size_t o = (size_t) y * (size_t) d->w + (size_t) x0;
        memset(d->g + o, 0, (size_t) (x1 - x0));
        memset(d->a + o, 0, (size_t) (x1 - x0));
    }
    return true;
}

static bool blit_core(PD_Tex* d, PD_Tex* s, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip)
{
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
    {
        return true;
    }
    if (sx < 0 || sy < 0 || sx + sw > s->w || sy + sh > s->h)
    {
        int x0 = sx < 0 ? 0 : sx;
        int y0 = sy < 0 ? 0 : sy;
        int x1 = sx + sw > s->w ? s->w : sx + sw;
        int y1 = sy + sh > s->h ? s->h : sy + sh;
        if (x0 >= x1 || y0 >= y1)
        {
            return true;
        }
        sx = x0;
        sy = y0;
        sw = x1 - x0;
        sh = y1 - y0;
    }
    int cx0 = dx < 0 ? 0 : dx;
    int cy0 = dy < 0 ? 0 : dy;
    int cx1 = dx + dw > d->w ? d->w : dx + dw;
    int cy1 = dy + dh > d->h ? d->h : dy + dh;
    if (cx0 >= cx1 || cy0 >= cy1)
    {
        return true;
    }
    if (s->kind != PD_KIND_DIRECT && !s->lutok)
    {
        lut_build(s);
    }
    int blend = s->blend == SDL_BLENDMODE_BLEND;
    owed_pick(s);
    if (s == s_owed)
    {
        owed_settle();
    }
    if (s->lazy)
    {
        lazy_real(s);
    }
    int src_opq = s->kind == PD_KIND_DIRECT ? (s->opaque && s->ca == 255) : s->lut_full;
    if (d != &s_win && s->kind == PD_KIND_DIRECT && s->target && d->target && src_opq && !s->modded && !flip && s != s_alias && s->g && d->g && !s->a
        && s->w == d->w && s->h == d->h && d->h <= OWED_MAX_ROWS && sx == 0 && sy == 0 && sw == s->w && sh == s->h
        && dx == 0 && dy == 0 && dw == d->w && dh == d->h)
    {
        owed_pick(d);
        if (d == s_owed && s == s_lender)
        {
            s_owed = s_lender = NULL;
        }
        else
        {
            owed_make_room(s, d);
        }
        set_opaque(d);
        uint8_t* plane = d->g;
        struct PD_Keep* keep = d->keep;
        d->g = s->g;
        s->g = plane;
        d->keep = s->keep;
        s->keep = keep;
        d->ver = ++s_ver;
        s_owed = s;
        s_lender = d;
        memset(s_owed_rows, 0, sizeof(s_owed_rows));
        pd_gfx_stats.swaps++;
        GFX_TRACE("[gfx] swap %p -> %p\n", (void*) s, (void*) d);
        return true;
    }
    const int keep_full = d->keep && blend && !flip && d != &s_win && sx == 0 && sy == 0 && sw == s->w && sh == s->h && dx == 0 && dy == 0
        && dw == d->w && dh == d->h && keep_src_ok(d, s);
    if (d->keep && keep_composite(d, s, keep_full))
    {
        pd_gfx_stats.blits++;
        return true;
    }
    const int keep_est = keep_full && d->keep->track && !d->keep->valid && d->lazy != 2;
    owed_pick(d);
    if (d == s_lender)
    {
        owed_rows(cy0, cy1);
    }
    if (d->lazy == 1 && src_opq && dw == sw && dh == sh && !flip && s->kind == PD_KIND_DIRECT && s->g && !s->modded)
    {
        lazy_outside(d, cx0, cy0, cx1, cy1);
    }
    if (s->kind == PD_KIND_DIRECT && !s->g)
    {
        return blend || clear_rect(d, cx0, cy0, cx1, cy1);
    }
    if (d == &s_win)
    {
        if (s->kind == PD_KIND_DIRECT && src_opq && !s->modded && !d->a && d->g && (flip == 0 || flip == SDL_FLIP_VERTICAL) && s->w == d->w
            && s->h == d->h && sx == 0 && sy == 0 && sw == s->w && sh == s->h && dx == 0 && dy == 0 && dw == d->w && dh == d->h)
        {
            s_alias = s;
            s_alias_flip = flip != 0;
            s_win_cleared = 0;
            d->opaque = 1;
            return true;
        }
        dst_touch(d);
    }
    if (src_opq && d->g && cx0 == 0 && cy0 == 0 && cx1 == d->w && cy1 == d->h && dx <= 0 && dy <= 0 && dx + dw >= d->w && dy + dh >= d->h)
    {
        set_opaque(d);
    }
    if (keep_est)
    {
        if (d == s_owed)
        {
            owed_settle();
        }
        lazy_real(d);
        d->ver = ++s_ver;
    }
    else if (!tex_prep_at(d, !blend && !src_opq, cx0, cy0, cx1, cy1, src_opq))
    {
        return false;
    }
    int wa = blend ? !d->opaque : !(d->opaque && src_opq);
    const unsigned stat_bytes = (unsigned) ((cx1 - cx0) * (cy1 - cy0)) * (wa ? 2u : 1u);
    if (stat_bytes >= 16384)
    {
        GFX_TRACE("[gfx] copy %p %dx%d -> %p %dx%d at %d,%d size %dx%d blend %d src-opaque %d alpha-written %d flip %d kind %d modded %d\n", (void*) s, s->w, s->h,
            (void*) d, d->w, d->h, dx, dy, dw, dh, blend, src_opq, wa, flip, s->kind, s->modded);
        pd_gfx_stats.layers++;
        pd_gfx_stats.layer_bytes += stat_bytes;
    }
    else
    {
        if (GFX_TRACE_ALL)
        {
            GFX_TRACE("[gfx] blit %p -> %p at %d,%d size %dx%d blend %d\n", (void*) s, (void*) d, cx0, cy0, cx1 - cx0, cy1 - cy0, blend);
        }
        pd_gfx_stats.blits++;
        pd_gfx_stats.blit_bytes += stat_bytes;
    }
    if (dw == sw && dh == sh && !flip)
    {
        int ox = cx0 - dx + sx;
        int oy = cy0 - dy + sy;
        int w = cx1 - cx0;
        int h = cy1 - cy0;
        if (s->kind == PD_KIND_DIRECT && !s->modded)
        {
            direct_fast(d, s, ox, oy, cx0, cy0, w, h, wa);
            if (keep_est && d->keep->track)
            {
                d->keep->valid = 1;
                d->keep->track = 0;
                d->keep->src = s;
                d->keep->src_ver = s->ver;
                keep_verify(d, "when first kept");
            }
            return true;
        }
        if (s->kind == PD_KIND_INDEXED && (s->lut_full || s->lut_bin))
        {
            indexed_fast(d, s, ox, oy, cx0, cy0, w, h, blend, wa);
            return true;
        }
    }
    if (s->kind == PD_KIND_MASK && blend && (s->lut[1] >> 8) == 255 && !flip && dw % sw == 0 && dh % sh == 0)
    {
        if (mask_blit(d, s, sx, sy, dx, dy, dw / sw, dh / sh, cx0, cy0, cx1, cy1, wa))
        {
            return true;
        }
    }
    blit_general(d, s, sx, sy, sw, sh, dx, dy, dw, dh, flip, cx0, cy0, cx1, cy1, wa);
    return true;
}

// Which 8x8 cells of a tile sheet have no transparent pixel: such a tile is copied without looking at what is under it
static void ocells_build(PD_Tex* t)
{
    t->ocells_done = 1;
    if (t->w % 8 || t->h % 8 || !t->pal)
    {
        return;
    }
    const int cw = t->w / 8;
    const int ch = t->h / 8;
    uint8_t solid[256];
    for (int i = 0; i < 256; i++)
    {
        solid[i] = i < t->ncolors && t->pal[i].a == 255;
    }
    uint8_t* bits = (uint8_t*) gx_alloc((size_t) (cw * ch + 7) / 8);
    if (!bits)
    {
        return;
    }
    memset(bits, 0, (size_t) (cw * ch + 7) / 8);
    for (int cy = 0; cy < ch; cy++)
    {
        for (int cx = 0; cx < cw; cx++)
        {
            int all = 1;
            for (int y = 0; y < 8 && all; y++)
            {
                const uint8_t* row = t->pix->data + (size_t) (cy * 8 + y) * (size_t) t->pix->rowbytes + cx * 8;
                for (int x = 0; x < 8; x++)
                {
                    all &= solid[row[x]];
                }
            }
            if (all)
            {
                bits[(cy * cw + cx) >> 3] |= (uint8_t) (1u << ((cy * cw + cx) & 7));
            }
        }
    }
    t->ocells = bits;
}

static bool blit_cells(PD_Tex* d, PD_Tex* s, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip);

static bool blit(PD_Tex* d, PD_Tex* s, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip)
{
    if (s->kind == PD_KIND_INDEXED && sw == 8 && sh == 8 && dw == 8 && dh == 8 && !flip && !((sx | sy) & 7) && s->ca == 255 && sx >= 0 && sy >= 0
        && sx + 8 <= s->w && sy + 8 <= s->h)
    {
        if (!s->ocells_done)
        {
            ocells_build(s);
        }
        const int idx = (sy >> 3) * (s->w >> 3) + (sx >> 3);
        if (s->ocells && (s->ocells[idx >> 3] & (1u << (idx & 7))))
        {
            if (!s->lutok)
            {
                lut_build(s);
            }
            const uint8_t full = s->lut_full;
            s->lut_full = 1;
            const bool ok = blit_cells(d, s, sx, sy, sw, sh, dx, dy, dw, dh, flip);
            s->lut_full = full;
            return ok;
        }
    }
    return blit_cells(d, s, sx, sy, sw, sh, dx, dy, dw, dh, flip);
}

static bool blit_cells(PD_Tex* d, PD_Tex* s, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int flip)
{
    if (!s->cells || dw != sw || dh != sh || sw <= 0 || sh <= 0 || sx < 0 || sy < 0 || sx + sw > s->w || sy + sh > s->h || (sx >> 3) != ((sx + sw - 1) >> 3) || (sy >> 3) != ((sy + sh - 1) >> 3))
    {
        return blit_core(d, s, sx, sy, sw, sh, dx, dy, dw, dh, flip);
    }
    int idx = (sy >> 3) * (s->w >> 3) + (sx >> 3);
    if (!(s->cells[idx >> 3] & (1u << (idx & 7))))
    {
        return blit_core(d, s, sx, sy, sw, sh, dx, dy, dw, dh, flip);
    }
    if (!s->lutok)
    {
        lut_build(s);
    }
    if (!s->lut2ok)
    {
        lut2_build(s);
    }
    uint16_t* normal = s->lut;
    s->lut = s->lut2;
    bool ok = blit_core(d, s, sx, sy, sw, sh, dx, dy, dw, dh, flip);
    s->lut = normal;
    return ok;
}

// Float rects are truncated toward zero like the renderer does; a NULL rect means the whole texture or target.
static bool render_copy_slow(SDL_Texture* texture, const SDL_FRect* srcrect, const SDL_FRect* dstrect, int flip);

static bool render_copy_fast(SDL_Texture* texture, const SDL_FRect* srcrect, const SDL_FRect* dstrect, int flip)
{
    FAST_CALL(render_copy_slow, texture, srcrect, dstrect, flip);
    return render_copy_slow(texture, srcrect, dstrect, flip);
}

static bool render_copy(SDL_Texture* texture, const SDL_FRect* srcrect, const SDL_FRect* dstrect, int flip)
{
    if (!pd_gfx_timed)
    {
        return render_copy_fast(texture, srcrect, dstrect, flip);
    }
    const unsigned t0 = us_now();
    const unsigned layers = pd_gfx_stats.layers;
    const bool ok = render_copy_fast(texture, srcrect, dstrect, flip);
    *(pd_gfx_stats.layers != layers ? &pd_gfx_stats.us_layer : &pd_gfx_stats.us_blit) += us_now() - t0;
    return ok;
}

static bool render_copy_slow(SDL_Texture* texture, const SDL_FRect* srcrect, const SDL_FRect* dstrect, int flip)
{
    PD_Tex* s = (PD_Tex*) texture;
    PD_Tex* d = s_cur;
    if (!s)
    {
        return SDL_SetError("Parameter 'texture' is invalid");
    }
    if (s == d)
    {
        return SDL_SetError("Can't render texture to itself");
    }
    int sx = 0, sy = 0, sw = s->w, sh = s->h;
    if (srcrect)
    {
        sx = (int) srcrect->x;
        sy = (int) srcrect->y;
        sw = (int) srcrect->w;
        sh = (int) srcrect->h;
    }
    int dx = 0, dy = 0, dw = d->w, dh = d->h;
    if (dstrect)
    {
        dx = (int) dstrect->x;
        dy = (int) dstrect->y;
        dw = (int) dstrect->w;
        dh = (int) dstrect->h;
    }
    return blit(d, s, sx, sy, sw, sh, dx, dy, dw, dh, flip);
}

bool SDL_RenderTexture(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_FRect* srcrect, const SDL_FRect* dstrect)
{
    (void) renderer;
    return render_copy(texture, srcrect, dstrect, 0);
}

bool SDL_RenderTextureRotated(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_FRect* srcrect, const SDL_FRect* dstrect, double angle, const SDL_FPoint* center, SDL_FlipMode flip)
{
    (void) renderer;
    if ((float) angle != 0.0f || center)
    {
        return SDL_SetError("Rotation is not supported");
    }
    return render_copy(texture, srcrect, dstrect, (int) flip);
}

bool SDL_RenderPresent(SDL_Renderer* renderer)
{
    (void) renderer;
    PD_GfxPresent();
    return true;
}

static inline uint32_t row_hash(const uint8_t* p)
{
    uint32_t h = 0x811C9DC5u;
    for (int i = 0; i < PD_SCREEN_W; i += 4)
    {
        h ^= ld32(p + i);
        h = ((h << 5) | (h >> 27)) * 0x9E3779B1u;
    }
    return h;
}

static void dither_span(const uint8_t* src, uint8_t* out, int b0, int b1, const int* th)
{
    const int t0 = th[0], t1 = th[1], t2 = th[2], t3 = th[3];
#if defined(PD_FAST) && defined(__ARM_FEATURE_SIMD32)
    if (t0 <= 255 && t1 <= 255 && t2 <= 255 && t3 <= 255 && b0 < b1)
    {
        // usub8 leaves one flag per byte that says pixel >= threshold; sel turns the flags into bit weights
        const uint32_t thresholds = (uint32_t) t0 | ((uint32_t) t1 << 8) | ((uint32_t) t2 << 16) | ((uint32_t) t3 << 24);
        const uint8_t* p = src + b0 * 8;
        uint8_t* o = out + b0;
        int n = b1 - b0;
        uint32_t a, b;
        __asm__ volatile(
            "1:\n"
            "ldr %[a], [%[p]], #4\n"
            "ldr %[b], [%[p]], #4\n"
            "usub8 %[a], %[a], %[t]\n"
            "sel %[a], %[wh], %[zero]\n"
            "usub8 %[b], %[b], %[t]\n"
            "sel %[b], %[wl], %[zero]\n"
            "orr %[a], %[a], %[b]\n"
            "orr %[a], %[a], %[a], lsr #16\n"
            "orr %[a], %[a], %[a], lsr #8\n"
            "strb %[a], [%[o]], #1\n"
            "subs %[n], %[n], #1\n"
            "bne 1b\n"
            : [p] "+r"(p), [o] "+r"(o), [n] "+r"(n), [a] "=&r"(a), [b] "=&r"(b)
            : [t] "r"(thresholds), [wh] "r"(0x10204080u), [wl] "r"(0x01020408u), [zero] "r"(0u)
            : "cc", "memory");
        return;
    }
#endif
    for (int bx = b0; bx < b1; bx++)
    {
        const uint8_t* p = src + bx * 8;
        out[bx] = (uint8_t) (((p[0] >= t0) << 7) | ((p[1] >= t1) << 6) | ((p[2] >= t2) << 5) | ((p[3] >= t3) << 4) | ((p[4] >= t0) << 3) | ((p[5] >= t1) << 2) | ((p[6] >= t2) << 1) | (p[7] >= t3));
    }
}

static void present_slow(void);

void PD_GfxPresent(void)
{
#ifdef PD_FAST
    if (pd_fast_top && !pd_fast_busy)
    {
        pd_fast_busy = 1;
        pd_fast_call(0, 0, 0, 0, (void*) present_slow);
        pd_fast_busy = 0;
        return;
    }
#endif
    present_slow();
}

static void present_slow(void)
{
    const unsigned present_start = pd->system->getCurrentTimeMilliseconds();
    pd_prof_mark = 3;
    uint8_t* frame = pd->graphics->getFrame();
    if (!frame || !s_win.g)
    {
        return;
    }
    if (s_dump)
    {
        dump_write();
    }
    if (!s_alias && s_win_cleared)
    {
        win_real();
    }
    int force = !s_prev_valid;
    if (memcmp(s_thresh_used, s_thresh, sizeof(s_thresh)) != 0)
    {
        force = 1;
        memcpy(s_thresh_used, s_thresh, sizeof(s_thresh));
    }
    if (force)
    {
        for (int y = 0; y < PD_SCREEN_H; y++)
        {
            memset(frame + y * LCD_ROW, 0, LCD_ROW);
        }
    }
    const uint8_t* plane = s_alias ? s_alias->g : s_win.g;
    const int flip = s_alias && s_alias_flip;
#ifdef TARGET_SIMULATOR
    // PD_GFX_HASHLOG=file in the environment appends one hash per presented frame, to compare two runs frame by frame
    static FILE* hash_log;
    if (!hash_log && getenv("PD_GFX_HASHLOG"))
    {
        hash_log = fopen(getenv("PD_GFX_HASHLOG"), "w");
    }
    if (hash_log)
    {
        uint32_t h = 2166136261u;
        for (int y = 0; y < PD_SCREEN_H; y++)
        {
            const uint8_t* row = plane + (flip ? PD_SCREEN_H - 1 - y : y) * PD_SCREEN_W;
            for (int x = 0; x < PD_SCREEN_W; x++)
            {
                h = (h ^ row[x]) * 16777619u;
            }
        }
        fprintf(hash_log, "%08x\n", (unsigned) h);
    }
#endif
    int run = -1;
    unsigned changed = 0;
    uint8_t row[IMG_BYTES];
    // Where the presented layer's kept composite is intact the screen already shows it: per row only the span drawn on is read and compared
    uint32_t base = 0;
    int16_t span0[PD_SCREEN_H];
    int16_t span1[PD_SCREEN_H];
    const struct PD_Keep* k = s_alias && !flip && !s_alias->lazy ? s_alias->keep : NULL;
    if (k && k->valid && !force)
    {
        base = k->src_ver;
        for (int y = 0; y < PD_SCREEN_H; y++)
        {
            span0[y] = PD_SCREEN_W;
            span1[y] = 0;
        }
        for (int i = 0; i < k->n; i++)
        {
            const KRect r = k->r[i];
            for (int y = r.y0; y < r.y1; y++)
            {
                span0[y] = r.x0 < span0[y] ? r.x0 : span0[y];
                span1[y] = r.x1 > span1[y] ? r.x1 : span1[y];
            }
        }
        if (k->gray != s_base_gray)
        {
            memset(s_row_base, 0, sizeof(s_row_base));
            s_base_gray = k->gray;
        }
    }
    for (int y = 0; y < PD_SCREEN_H; y++)
    {
        const uint8_t* src = plane + (flip ? PD_SCREEN_H - 1 - y : y) * PD_SCREEN_W;
        const int* th = s_thresh + ((y & 3) << 2);
        int b0 = 0;
        int b1 = IMG_BYTES;
        int differs = 0;
        if (base && s_row_base[y] == base)
        {
            const int x0 = span0[y] < s_row_span[y][0] ? span0[y] : s_row_span[y][0];
            const int x1 = span1[y] > s_row_span[y][1] ? span1[y] : s_row_span[y][1];
            b0 = x0 >> 3;
            b1 = x0 < x1 ? (x1 + 7) >> 3 : b0;
        }
        if (s_row_base[y] != base)
        {
            s_row_base[y] = base;
        }
        if (base && (s_row_span[y][0] != span0[y] || s_row_span[y][1] != span1[y]))
        {
            s_row_span[y][0] = span0[y];
            s_row_span[y][1] = span1[y];
        }
        if (b0 == 0 && b1 == IMG_BYTES)
        {
            const uint32_t hash = row_hash(src) | 1u;
            differs = force || hash != s_row_hash[y];
            if (differs)
            {
                s_row_hash[y] = hash;
            }
        }
        else if (b0 < b1)
        {
            differs = 1;
            if (s_row_hash[y] != 0)
            {
                s_row_hash[y] = 0;
            }
        }
        else
        {
            pd_gfx_stats.present_skips++;
        }
        if (differs)
        {
            dither_span(src, row, b0, b1, th);
            differs = force || memcmp(row + b0, s_prev[y] + b0, (size_t) (b1 - b0)) != 0;
        }
        if (differs)
        {
            memcpy(s_prev[y] + b0, row + b0, (size_t) (b1 - b0));
            memcpy(frame + y * LCD_ROW + IMG_X + b0, row + b0, (size_t) (b1 - b0));
            run = run < 0 ? y : run;
            changed++;
        }
        else if (run >= 0)
        {
            pd->graphics->markUpdatedRows(run, y - 1);
            run = -1;
        }
#ifdef TARGET_SIMULATOR
        if (getenv("PD_GFX_VERIFY"))
        {
            uint8_t want[IMG_BYTES];
            dither_span(src, want, 0, IMG_BYTES, th);
            if (memcmp(want, s_prev[y], IMG_BYTES) != 0)
            {
                fprintf(stderr, "[gfx] frame %u: screen row %d does not show what the layer holds (span bytes %d-%d)\n", s_frame_no, y, b0, b1);
                abort();
            }
        }
#endif
    }
    if (run >= 0)
    {
        pd->graphics->markUpdatedRows(run, PD_SCREEN_H - 1);
    }
    s_prev_valid = 1;
    GFX_TRACE("[gfx] present window %p alias %p\n", (void*) &s_win, (void*) s_alias);
#ifdef TARGET_SIMULATOR
    s_frame_no++;
#endif
    pd_gfx_stats.presents++;
    pd_gfx_stats.present_rows += changed;
    pd_present_ms += pd->system->getCurrentTimeMilliseconds() - present_start;
    pd_prof_mark = 0;
}

// The window buffer is cleared right after each present, so the dump is armed here and written by the next present.
int PD_GfxDumpWindowGray(const char* path)
{
    if (s_dump)
    {
        pd->file->close(s_dump);
    }
    s_dump = pd->file->open(path, kFileWrite);
    return s_dump ? 0 : -1;
}

static void dump_write(void)
{
    char head[32];
    int n = snprintf(head, sizeof(head), "P5\n%d %d\n255\n", PD_SCREEN_W, PD_SCREEN_H);
    pd->file->write(s_dump, head, (unsigned) n);
    win_real();
    pd->file->write(s_dump, s_win.g, PD_SCREEN_W * PD_SCREEN_H);
    pd->file->close(s_dump);
    s_dump = NULL;
}
