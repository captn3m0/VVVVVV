#define _GNU_SOURCE
#include <errno.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "hostpd.h"

extern void *__libc_malloc(size_t);
extern void *__libc_calloc(size_t, size_t);
extern void *__libc_realloc(void *, size_t);
extern void __libc_free(void *);
extern void *__libc_memalign(size_t, size_t);

#define NB 48

static int64_t live, blocks, peak, hist[NB];
static int64_t base_live, base_blocks, base_hist[NB];
static int64_t limit, refused;
static int peak_frame;
static volatile int tracking, poison_on, paused, limit_msg;

static inline int bucket(size_t n) { return n <= 1 ? 0 : 64 - __builtin_clzl(n - 1); }

static void note_alloc(void *p)
{
	if (!p || paused)
		return;
	size_t u = malloc_usable_size(p);
	int64_t l = __atomic_add_fetch(&live, (int64_t)u, __ATOMIC_RELAXED);
	__atomic_add_fetch(&blocks, 1, __ATOMIC_RELAXED);
	__atomic_add_fetch(&hist[bucket(u)], 1, __ATOMIC_RELAXED);
	if (tracking && l > peak) {
		peak = l;
		peak_frame = hp.frame;
	}
}

static void note_free(void *p)
{
	if (!p || paused)
		return;
	size_t u = malloc_usable_size(p);
	__atomic_sub_fetch(&live, (int64_t)u, __ATOMIC_RELAXED);
	__atomic_sub_fetch(&blocks, 1, __ATOMIC_RELAXED);
	__atomic_sub_fetch(&hist[bucket(u)], 1, __ATOMIC_RELAXED);
}

// Refuses when baseline-relative live bytes plus the request would pass the cap.
static int over(size_t req)
{
	if (limit <= 0 || !tracking || paused)
		return 0;
	if (live - base_live + (int64_t)req <= limit)
		return 0;
	refused++;
	if (!limit_msg) {
		limit_msg = 1;
		char buf[200];
		int n = snprintf(buf, sizeof buf, "hostpd: heap limit %lld exceeded at frame %d: request of %zu bytes refused (live %lld)\n",
			(long long)limit, hp.frame, req, (long long)(live - base_live));
		write(2, buf, n);
	}
	errno = ENOMEM;
	return 1;
}

static void *fresh(void *p)
{
	if (p && poison_on)
		memset(p, 0xAA, malloc_usable_size(p));
	note_alloc(p);
	return p;
}

void *malloc(size_t n)
{
	if (over(n))
		return NULL;
	return fresh(__libc_malloc(n));
}

void *calloc(size_t a, size_t b)
{
	size_t n;
	if (__builtin_mul_overflow(a, b, &n))
		n = SIZE_MAX;
	if (over(n))
		return NULL;
	void *p = __libc_calloc(a, b);
	note_alloc(p);
	return p;
}

void free(void *p)
{
	if (!p)
		return;
	if (poison_on)
		memset(p, 0xDD, malloc_usable_size(p));
	note_free(p);
	__libc_free(p);
}

void *realloc(void *p, size_t n)
{
	if (!p)
		return malloc(n);
	if (n == 0) {
		free(p);
		return NULL;
	}
	size_t old = malloc_usable_size(p);
	if (n > old && over(n - old))
		return NULL;
	note_free(p);
	void *q = __libc_realloc(p, n);
	if (!q) {
		note_alloc(p);
		return NULL;
	}
	size_t u = malloc_usable_size(q);
	if (poison_on && u > old)
		memset((char *)q + old, 0xAA, u - old);
	note_alloc(q);
	return q;
}

void *reallocarray(void *p, size_t a, size_t b)
{
	size_t n;
	if (__builtin_mul_overflow(a, b, &n)) {
		errno = ENOMEM;
		return NULL;
	}
	return realloc(p, n);
}

void *memalign(size_t align, size_t n)
{
	if (over(n))
		return NULL;
	return fresh(__libc_memalign(align, n));
}

void *aligned_alloc(size_t align, size_t n) { return memalign(align, n); }

int posix_memalign(void **out, size_t align, size_t n)
{
	if (align < sizeof(void *) || (align & (align - 1)))
		return EINVAL;
	void *p = memalign(align, n);
	if (!p)
		return ENOMEM;
	*out = p;
	return 0;
}

void *valloc(size_t n) { return memalign(sysconf(_SC_PAGESIZE), n); }

void *pvalloc(size_t n)
{
	size_t pg = sysconf(_SC_PAGESIZE);
	return memalign(pg, (n + pg - 1) & ~(pg - 1));
}

void hp_heap_start(int poison, int64_t cap)
{
	base_live = live;
	base_blocks = blocks;
	memcpy(base_hist, hist, sizeof hist);
	peak = live;
	peak_frame = 0;
	limit = cap;
	poison_on = poison;
	tracking = 1;
}

void hp_heap_pause(int on) { paused = on; }

void hp_heap_print(const char *label)
{
	int64_t l = live - base_live, b = blocks - base_blocks, p = peak - base_live;
	int pf = peak_frame;
	printf("[heap] %s live=%lld B blocks=%lld peak=%lld B (frame %d)\n", label, (long long)l, (long long)b, (long long)p, pf);
}

void hp_heap_log(void)
{
	int64_t l = live - base_live, b = blocks - base_blocks;
	printf("[heap] frame %d live=%lld B blocks=%lld\n", hp.frame, (long long)l, (long long)b);
}

void hp_heap_stats(void)
{
	int64_t h[NB], l = live - base_live, b = blocks - base_blocks, p = peak - base_live, r = refused;
	for (int i = 0; i < NB; i++)
		h[i] = hist[i] - base_hist[i];
	printf("[heap] baseline: %lld B in %lld blocks before kEventInit\n", (long long)base_live, (long long)base_blocks);
	printf("[heap] peak (relative to baseline): %lld B at frame %d\n", (long long)p, peak_frame);
	printf("[heap] final live (relative): %lld B in %lld blocks\n", (long long)l, (long long)b);
	if (r)
		printf("[heap] allocations refused by --heap-limit: %lld\n", (long long)r);
	printf("[heap] live blocks by size (change from baseline):\n");
	for (int i = 0; i < NB; i++)
		if (h[i])
			printf("[heap]   <= %10lld B: %lld\n", (long long)1 << i, (long long)h[i]);
}
