#include <stdint.h>
#include <string.h>
#include "semi.h"
#include "playghost.h"

#define GUARD_USED 0xA110C8EDu
#define GUARD_FREE 0xF4EEB10Cu
#define HDR 16u
#define TAIL 8u
#define TAILPAT 0x5C
#define MINBLK 32u
#define NBIN 96
#define AUX_SIZE (3u << 20)

typedef struct Blk {
	uint32_t prev, size, req, guard;
} Blk;

typedef struct Links {
	Blk *next, *prev;
} Links;

typedef struct Heap {
	uint8_t *base, *end, *top;
	uint32_t last;
	Blk *bin[NBIN];
	uint32_t map[(NBIN + 31) / 32];
	int64_t live, blocks, peak, calls, fails, maxreq;
	int peak_frame, first_fail, lpeak_frame;
	int64_t lpeak;
	uint32_t hwm;
} Heap;

static Heap mh, ah;
int hq_heap_check_on;
static int paused;
volatile int hq_frame;
uint64_t hq_alloc_ticks;
extern char __heap_base, __heap_end;
#define HEAP_BASE ((uint8_t *)&__heap_base)
#define HEAP_END ((uint8_t *)&__heap_end)

static void fatal(const char *what, const void *p)
{
	hq_eprintf("[heap] FATAL %s at %p (frame %d)\n", what, p, hq_frame);
	hq_exit(98);
}

static Links *lk(Blk *b) { return (Links *)(b + 1); }
static Blk *nextb(Blk *b) { return (Blk *)((uint8_t *)b + b->size); }

static int bin_of(uint32_t size)
{
	if (size < 1024)
		return size / 16;
	int lg = 31 - __builtin_clz(size);
	int i = 64 + (lg - 10) * 4 + ((size >> (lg - 2)) & 3);
	return i >= NBIN ? NBIN - 1 : i;
}

static void bin_add(Heap *h, Blk *b)
{
	int i = bin_of(b->size);
	lk(b)->prev = NULL;
	lk(b)->next = h->bin[i];
	if (h->bin[i])
		lk(h->bin[i])->prev = b;
	h->bin[i] = b;
	h->map[i >> 5] |= 1u << (i & 31);
}

static void bin_del(Heap *h, Blk *b)
{
	int i = bin_of(b->size);
	if (lk(b)->prev)
		lk(lk(b)->prev)->next = lk(b)->next;
	else
		h->bin[i] = lk(b)->next;
	if (lk(b)->next)
		lk(lk(b)->next)->prev = lk(b)->prev;
	if (!h->bin[i])
		h->map[i >> 5] &= ~(1u << (i & 31));
}

static void set_free(Heap *h, Blk *b, uint32_t size)
{
	b->size = size;
	b->req = 0;
	b->guard = GUARD_FREE;
	Blk *n = nextb(b);
	if ((uint8_t *)n < h->top)
		n->prev = size;
	bin_add(h, b);
}

static void note_top(Heap *h)
{
	uint32_t used = (uint32_t)(h->top - h->base);
	if (used > h->hwm)
		h->hwm = used;
}

static void check_free_pattern(Blk *b)
{
	const uint8_t *p = (const uint8_t *)(b + 1);
	uint32_t n = b->size - HDR;
	for (uint32_t i = sizeof(Links); i < n && i < 64; i++)
		if (p[i] != 0xDD)
			fatal("write to a freed block (0xDD pattern damaged)", p + i);
	for (uint32_t i = n > 80 ? n - 16 : n; i < n; i++)
		if (p[i] != 0xDD)
			fatal("write past the end of a freed block", p + i);
}

static Blk *take_free(Heap *h, uint32_t need)
{
	int i = bin_of(need);
	for (int w = i >> 5; w < (int)(sizeof h->map / sizeof *h->map); w++) {
		uint32_t m = h->map[w];
		if (w == (i >> 5))
			m &= ~0u << (i & 31);
		while (m) {
			int j = (w << 5) + __builtin_ctz(m);
			for (Blk *c = h->bin[j]; c; c = lk(c)->next)
				if (c->size >= need)
					return c;
			m &= m - 1;
		}
	}
	return NULL;
}

static void paint_tail(Blk *b)
{
	memset((uint8_t *)(b + 1) + b->req, TAILPAT, b->size - HDR - b->req);
}

// The real allocator keeps its next header right after a block, so one byte too many is fatal there
static void check_tail(const Blk *b)
{
	const uint8_t *p = (const uint8_t *)(b + 1);
	for (uint32_t i = b->req; i < b->size - HDR; i++)
		if (p[i] != TAILPAT) {
			hq_eprintf("[heap] block %p of %u bytes: byte %u past its end holds 0x%02x\n", p, (unsigned)b->req,
				(unsigned)(i - b->req), p[i]);
			fatal("write past the end of a live block", p + i);
		}
}

static void stat_add(Heap *h, uint32_t n)
{
	h->live += n;
	h->blocks++;
	if (n > h->maxreq)
		h->maxreq = n;
	if (h->live > h->peak) {
		h->peak = h->live;
		h->peak_frame = hq_frame;
	}
	if (h->live > h->lpeak) {
		h->lpeak = h->live;
		h->lpeak_frame = hq_frame;
	}
}

static void *do_alloc(Heap *h, size_t n)
{
	uint32_t need = ((uint32_t)n + HDR + TAIL + 15u) & ~15u;
	if (n > 0x7fffff00u || need < n)
		return NULL;
	if (need < MINBLK)
		need = MINBLK;
	h->calls++;
	Blk *b = take_free(h, need);
	if (b) {
		check_free_pattern(b);
		bin_del(h, b);
		uint32_t rest = b->size - need;
		if (rest >= MINBLK) {
			b->size = need;
			set_free(h, (Blk *)((uint8_t *)b + need), rest);
			((Blk *)((uint8_t *)b + need))->prev = need;
		}
	} else {
		if (h->top + need > h->end) {
			if (!h->fails++)
				h->first_fail = hq_frame;
			return NULL;
		}
		b = (Blk *)h->top;
		b->prev = h->last;
		b->size = need;
		h->last = need;
		h->top += need;
		note_top(h);
	}
	b->req = (uint32_t)n;
	b->guard = GUARD_USED;
	memset(b + 1, 0xAA, b->size - HDR);
	paint_tail(b);
	stat_add(h, (uint32_t)n);
	return b + 1;
}

static Blk *used_blk(Heap *h, void *p)
{
	Blk *b = (Blk *)p - 1;
	if ((uint8_t *)p >= h->top && (uint8_t *)p < h->end)
		fatal("double free or use of a freed block (beyond the used part of the heap)", p);
	if ((uint8_t *)b < h->base || (uint8_t *)p >= h->top || ((uintptr_t)p & 15u))
		fatal("pointer outside the heap or misaligned", p);
	if (b->guard == GUARD_FREE)
		fatal("double free or use of a freed block", p);
	if (b->guard != GUARD_USED)
		fatal("guard word before the block is not this allocator's (a foreign allocator's header was assumed)", p);
	if (b->size < MINBLK || (b->size & 15u) || (uint8_t *)b + b->size > h->top)
		fatal("corrupt block size", p);
	check_tail(b);
	return b;
}

static void release(Heap *h, Blk *b)
{
	uint32_t size = b->size;
	if (b->prev) {
		Blk *p = (Blk *)((uint8_t *)b - b->prev);
		if (p->guard == GUARD_FREE) {
			bin_del(h, p);
			memset(b, 0xDD, 32);
			size += p->size;
			b = p;
		}
	}
	Blk *n = (Blk *)((uint8_t *)b + size);
	if ((uint8_t *)n < h->top && n->guard == GUARD_FREE) {
		bin_del(h, n);
		size += n->size;
		memset(n, 0xDD, 32);
	}
	if ((uint8_t *)b + size == h->top) {
		h->top = (uint8_t *)b;
		h->last = b->prev;
		return;
	}
	set_free(h, b, size);
}

static void do_free(Heap *h, void *p)
{
	Blk *b = used_blk(h, p);
	h->live -= b->req;
	h->blocks--;
	b->guard = GUARD_FREE;
	memset(p, 0xDD, b->size - HDR);
	release(h, b);
}

static void *do_realloc(Heap *h, void *p, size_t n)
{
	Blk *b = used_blk(h, p);
	uint32_t need = ((uint32_t)n + HDR + TAIL + 15u) & ~15u;
	if (n > 0x7fffff00u || need < n)
		return NULL;
	if (need < MINBLK)
		need = MINBLK;
	uint32_t old_cap = b->size - HDR, old_req = b->req;
	Blk *nx = nextb(b);
	int at_top = (uint8_t *)nx == h->top;
	if (need <= b->size) {
		uint32_t rest = b->size - need;
		if (rest >= MINBLK) {
			Blk *r = (Blk *)((uint8_t *)b + need);
			b->size = need;
			r->prev = need;
			r->size = rest;
			r->req = 0;
			r->guard = GUARD_FREE;
			memset(r + 1, 0xDD, rest - HDR);
			if (at_top)
				h->last = rest;
			else
				nx->prev = rest;
			release(h, r);
		}
	} else if (at_top && (uint8_t *)b + need <= h->end) {
		h->top = (uint8_t *)b + need;
		b->size = need;
		h->last = need;
		note_top(h);
	} else if (!at_top && nx->guard == GUARD_FREE && b->size + nx->size >= need) {
		bin_del(h, nx);
		uint32_t total = b->size + nx->size, rest = total - need;
		b->size = total;
		if (rest >= MINBLK) {
			b->size = need;
			set_free(h, (Blk *)((uint8_t *)b + need), rest);
			((Blk *)((uint8_t *)b + need))->prev = need;
		} else if ((uint8_t *)nextb(b) < h->top) {
			nextb(b)->prev = total;
		} else {
			h->last = total;
		}
	} else {
		void *q = do_alloc(h, n);
		if (!q)
			return NULL;
		memcpy(q, p, old_req < n ? old_req : n);
		do_free(h, p);
		return q;
	}
	if (b->size - HDR > old_cap)
		memset((uint8_t *)(b + 1) + old_cap, 0xAA, b->size - HDR - old_cap);
	h->live += (int64_t)n - old_req;
	b->req = (uint32_t)n;
	if (n > old_req)
		memset((uint8_t *)p + old_req, 0xAA, n - old_req);
	paint_tail(b);
	if (h->live > h->peak) {
		h->peak = h->live;
		h->peak_frame = hq_frame;
	}
	if (h->live > h->lpeak) {
		h->lpeak = h->live;
		h->lpeak_frame = hq_frame;
	}
	return p;
}

static void heap_check(Heap *h, const char *op)
{
	uint32_t prev = 0;
	uint8_t *p = h->base;
	while (p < h->top) {
		Blk *b = (Blk *)p;
		if (b->prev != prev || b->size < MINBLK || (b->size & 15u) || p + b->size > h->top ||
			(b->guard != GUARD_USED && b->guard != GUARD_FREE)) {
			hq_eprintf("[heap] check after %s: block %p prev=%u size=%u guard=%x (expected prev %u)\n", op, p, b->prev, b->size,
				(unsigned)b->guard, prev);
			fatal("heap structure inconsistent", p);
		}
		if (b->guard == GUARD_USED)
			check_tail(b);
		prev = b->size;
		p += b->size;
	}
	if (prev != h->last) {
		hq_eprintf("[heap] check after %s: heap %s last=%u but final block size=%u top-base=%u\n", op, h == &mh ? "main" : "aux",
			(unsigned)h->last, (unsigned)prev, (unsigned)(h->top - h->base));
		fatal("last-block size does not match", p);
	}
}

static int in_aux(const void *p) { return (const uint8_t *)p >= ah.base && (const uint8_t *)p < ah.end; }

void hq_heap_init(uint32_t size)
{
	uint32_t max = (uint32_t)(HEAP_END - HEAP_BASE) - AUX_SIZE;
	if (size > max || size < (64u << 10))
		size = max;
	mh.base = mh.top = HEAP_BASE;
	mh.end = HEAP_BASE + size;
	ah.base = ah.top = HEAP_END - AUX_SIZE;
	ah.end = HEAP_END;
}

uint32_t hq_heap_size(void) { return (uint32_t)(mh.end - mh.base); }

void *hq_pd_realloc(void *p, size_t n)
{
	uint64_t t0 = hq_ticks64();
	void *r;
	Heap *h = p ? (in_aux(p) ? &ah : &mh) : (paused ? &ah : &mh);
	if (!p)
		r = n ? do_alloc(h, n) : NULL;
	else if (!n) {
		do_free(h, p);
		r = NULL;
	} else
		r = do_realloc(h, p, n);
	if (hq_heap_check_on > 1)
		hq_eprintf("[heap] op p=%p n=%u -> %p (main top-base=%u last=%u)\n", p, (unsigned)n, r, (unsigned)(mh.top - mh.base), (unsigned)mh.last);
	if (hq_heap_check_on) {
		heap_check(&mh, "pd_realloc");
		heap_check(&ah, "pd_realloc");
	}
	hq_alloc_ticks += hq_ticks64() - t0;
	return r;
}

void *hq_amalloc(size_t n)
{
	void *p = n ? do_alloc(&ah, n) : NULL;
	if (hq_heap_check_on)
		heap_check(&ah, "amalloc");
	return p;
}

void *hq_acalloc(size_t a, size_t b)
{
	size_t t;
	if (__builtin_mul_overflow(a, b, &t))
		return NULL;
	void *p = hq_amalloc(t);
	if (p)
		memset(p, 0, t);
	return p;
}

void hq_afree(void *p)
{
	if (p)
		do_free(in_aux(p) ? &ah : &mh, p);
	if (hq_heap_check_on)
		heap_check(&ah, "afree");
}

void *hq_arealloc(void *p, size_t n)
{
	if (!p)
		return hq_amalloc(n);
	if (!n) {
		hq_afree(p);
		return NULL;
	}
	return do_realloc(in_aux(p) ? &ah : &mh, p, n);
}

char *hq_astrdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *p = hq_amalloc(n);
	if (p)
		memcpy(p, s, n);
	return p;
}

void hp_heap_start(int poison, int64_t cap) { (void)poison; (void)cap; }
void hp_heap_pause(int on) { paused = on; }
void hp_heap_log(void) { hq_printf("[heap] frame %d live=%lld B blocks=%lld\n", hq_frame, (long long)mh.live, (long long)mh.blocks); }

void hp_heap_print(const char *label)
{
	hq_printf("[heap] %s live=%lld B blocks=%lld peak_since_last=%lld B (frame %d) peak_total=%lld B extent=%u B\n", label,
		(long long)mh.live, (long long)mh.blocks, (long long)mh.lpeak, mh.lpeak_frame, (long long)mh.peak,
		(unsigned)(mh.top - mh.base));
	mh.lpeak = mh.live;
	mh.lpeak_frame = hq_frame;
}

void hp_heap_stats(void)
{
	hq_printf("[heap] size %u B; peak live (requested) %lld B at frame %d; peak extent %u B\n", (unsigned)(mh.end - mh.base),
		(long long)mh.peak, mh.peak_frame, (unsigned)mh.hwm);
	hq_printf("[heap] final live %lld B in %lld blocks; %lld allocations, largest request %lld B\n", (long long)mh.live,
		(long long)mh.blocks, (long long)mh.calls, (long long)mh.maxreq);
	if (mh.fails)
		hq_printf("[heap] %lld allocations FAILED (first at frame %d)\n", (long long)mh.fails, mh.first_fail);
	hq_printf("[heap] harness arena: peak %lld B, extent %u B of %u\n", (long long)ah.peak, (unsigned)ah.hwm, (unsigned)AUX_SIZE);
}

int64_t hq_heap_live(void) { return mh.live; }
int64_t hq_heap_fails(void) { return mh.fails; }
