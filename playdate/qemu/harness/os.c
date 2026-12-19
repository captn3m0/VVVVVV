#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <string.h>
#include <time.h>
#include "semi.h"
#include "playghost.h"

#define CODE_BYTES (4u << 20)
#define PROF_SHIFT 4

extern int eventHandlerShim(PlaydateAPI *, PDSystemEvent, uint32_t);
extern uint32_t hq_stack_hwm(void), hq_alt_hwm(void);
extern uint64_t hq_ticks64(void);
extern uint64_t hq_alloc_ticks;
extern void hq_prof_enable(uint32_t period);
extern void hq_files_init(const char *pdx, const char *data, const char *listing);
extern void hq_heap_init(uint32_t size);
extern void *hq_pd_realloc(void *p, size_t n);
extern int64_t hq_heap_live(void);
extern int hq_heap_check_on;

static uint32_t prof_hist[CODE_BYTES >> PROF_SHIFT];
static uint32_t prof_other;
static char log_buf[4096];
static jmp_buf loop_jmp;
static volatile int in_update;
extern void hq_stack_scan(void);
static time_t epoch0;
static uint64_t conv_start;
static int conv_seen;
static uint8_t *(*real_getframe)(void);

extern volatile int hq_prof_on;

void hq_prof_sample(uint32_t pc)
{
	if (!hq_prof_on)
		return;
	if (pc < CODE_BYTES)
		prof_hist[pc >> PROF_SHIFT]++;
	else
		prof_other++;
}

time_t hq_time(time_t *t)
{
	if (t)
		*t = epoch0;
	return epoch0;
}

time_t hq_timegm(struct tm *tm)
{
	int y = tm->tm_year + 1900, m = tm->tm_mon + 1;
	y -= m <= 2;
	int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
	int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + tm->tm_mday - 1;
	int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	long days = (long)era * 146097 + doe - 719468;
	return days * 86400 + tm->tm_hour * 3600 + tm->tm_min * 60 + tm->tm_sec;
}

int hq_clock_gettime(int id, struct timespec *ts)
{
	(void)id;
	ts->tv_sec = 0;
	ts->tv_nsec = 0;
	return 0;
}

int hq_nanosleep(const struct timespec *a, struct timespec *b)
{
	(void)a;
	(void)b;
	return 0;
}

struct logjob {
	const char *fmt;
	va_list ap;
	int kind;
};

static void log_do(void *p)
{
	struct logjob *j = p;
	vsnprintf(log_buf, sizeof log_buf, j->fmt, j->ap);
	if (j->kind == 0) {
		hq_printf("[log] %s\n", log_buf);
	} else {
		hq_eprintf("playghost: game error at frame %d: %s\n", hp.frame, log_buf);
		hq_exit(3);
	}
}

static void os_log(const char *fmt, ...)
{
	struct logjob j;
	j.fmt = fmt;
	j.kind = 0;
	va_start(j.ap, fmt);
	hp_heap_pause(1);
	hq_call_alt(log_do, &j);
	hp_heap_pause(0);
	va_end(j.ap);
}

static void os_error(const char *fmt, ...)
{
	struct logjob j;
	j.fmt = fmt;
	j.kind = 1;
	va_start(j.ap, fmt);
	hq_call_alt(log_do, &j);
	va_end(j.ap);
}

struct fmtjob {
	char **ret;
	const char *fmt;
	va_list ap;
	int n;
};

static void fmt_do(void *p)
{
	struct fmtjob *j = p;
	j->n = vasprintf(j->ret, j->fmt, j->ap);
}

static int os_vformat(char **ret, const char *fmt, va_list ap)
{
	struct fmtjob j;
	j.ret = ret;
	j.fmt = fmt;
	va_copy(j.ap, ap);
	hq_call_alt(fmt_do, &j);
	va_end(j.ap);
	return j.n;
}

static int os_format(char **ret, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = os_vformat(ret, fmt, ap);
	va_end(ap);
	return n;
}

struct scanjob {
	const char *str, *fmt;
	va_list ap;
	int n;
};

static void scan_do(void *p)
{
	struct scanjob *j = p;
	j->n = vsscanf(j->str, j->fmt, j->ap);
}

static int os_parse(const char *str, const char *fmt, ...)
{
	struct scanjob j;
	j.str = str;
	j.fmt = fmt;
	va_start(j.ap, fmt);
	hp_heap_pause(1);
	hq_call_alt(scan_do, &j);
	hp_heap_pause(0);
	va_end(j.ap);
	return j.n;
}

static int __attribute__((noinline)) burn(int n)
{
	volatile char pad[256];
	pad[0] = (char)n;
	return n ? burn(n - 1) + pad[0] : 0;
}

static void selftest(const char *what)
{
	hq_printf("[selftest] %s\n", what);
	if (!strcmp(what, "stack")) {
		burn(1000);
	} else if (!strcmp(what, "foreign-free")) {
		void *p = hq_pd_realloc(NULL, 64);
		hq_pd_realloc((char *)p + 16, 0);
	} else if (!strcmp(what, "double-free")) {
		void *p = hq_pd_realloc(NULL, 64);
		hq_pd_realloc(p, 0);
		hq_pd_realloc(p, 0);
	} else if (!strcmp(what, "write-after-free")) {
		char *p = hq_pd_realloc(NULL, 64);
		hq_pd_realloc(NULL, 64);
		hq_pd_realloc(p, 0);
		p[40] = 1;
		hq_pd_realloc(NULL, 32);
	}
	hq_printf("[selftest] no fault\n");
}

static void os_exit(void)
{
	hq_printf("[sys] exitToLauncher requested at frame %d\n", hp.frame);
	hp.quit = true;
	hq_stack_scan();
	if (in_update)
		longjmp(loop_jmp, 1);
	hq_eprintf("harness: exitToLauncher outside the update callback\n");
	hq_exit(5);
}

static void os_rate(float r)
{
	hp.refresh = r;
	int t = (int)(r * 10.0f + 0.5f);
	hq_printf("[display] setRefreshRate %d.%d\n", t / 10, t % 10);
}

static unsigned (*real_ms)(void);
static int trace_time;

static unsigned os_ms(void)
{
	unsigned v = real_ms();
	if (trace_time)
		hq_eprintf("T %d %u %llu\n", hp.frame, v, (unsigned long long)hq_ticks64());
	return v;
}

static uint8_t *os_getframe(void)
{
	if (!conv_seen) {
		conv_seen = 1;
		conv_start = hq_ticks64();
	}
	return real_getframe();
}

struct pngjob {
	const char *path;
	LCDBitmap *bmp;
	int scale, rc;
};

static void png_job(void *p)
{
	struct pngjob *j = p;
	j->rc = j->bmp ? hp_bitmap_write_png(j->bmp, j->path) : hp_gfx_write_png(j->path, j->scale);
}

int hq_png_alt(const char *path, int scale)
{
	struct pngjob j = { path, NULL, scale, 0 };
	hq_call_alt(png_job, &j);
	return j.rc;
}

int hq_bmp_png_alt(LCDBitmap *b, const char *path)
{
	struct pngjob j = { path, b, 1, 0 };
	hq_call_alt(png_job, &j);
	return j.rc;
}

static void calibrate(void)
{
	uint64_t t0 = hq_ticks64();
	uint32_t n = 100000;
	__asm__ volatile("1: subs %0, %0, #1\n bne 1b\n" : "+r"(n)::"cc");
	hq_printf("[calib] 200000 instructions took %u ticks\n", (unsigned)(hq_ticks64() - t0));
}

typedef struct {
	const char *pdx, *data, *list, *script, *shots, *profout;
	int heap, frames, shot_every, perf, prof, trace_time, prof_from, prof_to, heapcheck;
	const char *selftest;
	long epoch;
} Opts;

static char cmdline[1024];

static void parse(Opts *o)
{
	static char *argv[32];
	int argc = 0;
	if (hq_sh_cmdline(cmdline, sizeof cmdline - 1) < 0)
		hq_exit(2);
	for (char *p = cmdline; *p;) {
		while (*p == ' ')
			p++;
		if (!*p)
			break;
		argv[argc++] = p;
		while (*p && *p != ' ')
			p++;
		if (*p)
			*p++ = 0;
		if (argc == 31)
			break;
	}
	o->heap = 12 << 20;
	o->frames = -1;
	for (int i = 1; i < argc; i++) {
		const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
		if (!strcmp(a, "--pdx")) o->pdx = v, i++;
		else if (!strcmp(a, "--data")) o->data = v, i++;
		else if (!strcmp(a, "--list")) o->list = v, i++;
		else if (!strcmp(a, "--script")) o->script = v, i++;
		else if (!strcmp(a, "--shots")) o->shots = v, i++;
		else if (!strcmp(a, "--heap")) o->heap = atoi(v), i++;
		else if (!strcmp(a, "--frames")) o->frames = atoi(v), i++;
		else if (!strcmp(a, "--shot-every")) o->shot_every = atoi(v), i++;
		else if (!strcmp(a, "--epoch")) o->epoch = atol(v), i++;
		else if (!strcmp(a, "--prof")) o->prof = atoi(v), i++;
		else if (!strcmp(a, "--profout")) o->profout = v, i++;
		else if (!strcmp(a, "--prof-from")) o->prof_from = atoi(v), i++;
		else if (!strcmp(a, "--prof-to")) o->prof_to = atoi(v), i++;
		else if (!strcmp(a, "--selftest")) o->selftest = v, i++;
		else if (!strcmp(a, "--heapcheck")) o->heapcheck = 1 + (*v == '2'), i += (*v == '2');
		else if (!strcmp(a, "--perf")) o->perf = 1;
		else if (!strcmp(a, "--trace-time")) o->trace_time = 1;
	}
	if (!o->pdx || !o->data || !o->list || !o->shots) {
		hq_eprintf("harness: need --pdx --data --list --shots\n");
		hq_exit(2);
	}
}

static void dump_prof(const char *path)
{
	int h = hq_sh_open(path, 5);
	char line[40];
	for (uint32_t i = 0; i < CODE_BYTES >> PROF_SHIFT; i++) {
		if (!prof_hist[i])
			continue;
		int n = snprintf(line, sizeof line, "%x %u\n", (unsigned)(i << PROF_SHIFT), (unsigned)prof_hist[i]);
		hq_sh_write(h, line, n);
	}
	hq_sh_close(h);
}

void os_main(void)
{
	Opts o = { 0 };
	parse(&o);
	epoch0 = o.epoch;
	hq_heap_init((uint32_t)o.heap);
	hq_heap_check_on = o.heapcheck;
	hp.pdx = o.pdx;
	hp.data = o.data;
	hp_shots_dir = o.shots;
	hq_files_init(o.pdx, o.data, o.list);
	hp_api_build();
	struct playdate_sys *sys = (struct playdate_sys *)hp.api.system;
	real_ms = sys->getCurrentTimeMilliseconds;
	trace_time = o.trace_time;
	sys->getCurrentTimeMilliseconds = os_ms;
	sys->exitToLauncher = os_exit;
	sys->realloc = hq_pd_realloc;
	sys->logToConsole = os_log;
	sys->error = os_error;
	sys->formatString = os_format;
	sys->vaFormatString = os_vformat;
	sys->parseString = os_parse;
	((struct playdate_display *)hp.api.display)->setRefreshRate = os_rate;
	struct playdate_graphics *gfx = (struct playdate_graphics *)hp.api.graphics;
	real_getframe = gfx->getFrame;
	gfx->getFrame = os_getframe;
	hq_printf("[harness] heap %d B, stack 61800 B, pdx %s data %s\n", o.heap, o.pdx, o.data);
	calibrate();
	if (o.selftest)
		selftest(o.selftest);
	if (o.script)
		hp_script_load(o.script);
	if (o.prof) {
		hq_prof_enable((uint32_t)o.prof);
		hq_prof_on = o.prof_from == 0;
		if (!o.prof_to)
			o.prof_to = INT_MAX;
	}
	hp.handler = eventHandlerShim;
	hp.handler(&hp.api, kEventInit, 0);
	if (!hp.update)
		hq_eprintf("playghost: warning: game did not set an update callback\n");
	int limit = o.frames >= 0 ? o.frames : o.script ? INT_MAX : 60;
	uint64_t total = hq_ticks64();
	while (!hp.quit && hp.frame < limit) {
		if (o.script && !hp_script_done && !hp_script_boundary() && o.frames < 0)
			break;
		if (hp.quit)
			break;
		hp_input_frame();
		if (o.prof)
			hq_prof_on = hp.frame >= o.prof_from && hp.frame < o.prof_to;
		conv_seen = 0;
		uint64_t a0 = hq_alloc_ticks, t0 = hq_ticks64();
		int shown = 0;
		if (setjmp(loop_jmp) == 0) {
			in_update = 1;
			shown = hp.update ? hp.update(hp.update_ud) : 0;
		}
		in_update = 0;
		uint64_t t1 = hq_ticks64();
		if (o.perf)
			hq_printf("[perf] f=%d upd=%u conv=%u alloc=%u live=%lld\n", hp.frame, (unsigned)(t1 - t0),
				conv_seen ? (unsigned)(t1 - conv_start) : 0, (unsigned)(hq_alloc_ticks - a0), (long long)hq_heap_live());
		if (shown)
			hp_gfx_flush();
		hp.frame++;
		hq_frame = hp.frame;
		hp_sound_tick(1.0 / (hp.refresh > 0 ? hp.refresh : 50.0));
		hp_clock_advance();
		if (o.shot_every > 0 && hp.frame % o.shot_every == 0) {
			char name[32];
			snprintf(name, sizeof name, "frame_%05d", hp.frame);
			hp_write_shot(name);
		}
	}
	hp.handler(&hp.api, kEventTerminate, 0);
	hq_printf("[playghost] done after %d frames\n", hp.frame);
	hp_heap_stats();
	hq_printf("[stack] high-water %u of 61800 B; harness alternate stack %u B\n", (unsigned)hq_stack_hwm(), (unsigned)hq_alt_hwm());
	hq_printf("[ticks] total %llu, allocator %llu\n", (unsigned long long)(hq_ticks64() - total), (unsigned long long)hq_alloc_ticks);
	if (o.prof && o.profout)
		dump_prof(o.profout);
	hq_sh_exit(hp.script_errors ? 4 : 0);
}
