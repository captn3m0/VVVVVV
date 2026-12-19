#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <execinfo.h>
#include <getopt.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "hostpd.h"

static double *ftimes;
static size_t nftimes;
#define MAX_FTIMES (1u << 22)

static const char usage[] =
	"usage: hostpd --pdx DIR [--data DIR] [--frames N] [--script FILE] [--shots DIR]\n"
	"              [--shot-every K] [--scale S] [--realtime] [--quiet-sound]\n"
	"              [--heap-stats] [--heap-log K] [--poison] [--heap-limit BYTES] [--frame-times]\n"
	"\n"
	"  --pdx DIR       bundle directory holding pdex.so (read-only game files)\n"
	"  --data DIR      read-write data dir (default ./hostpd-data)\n"
	"  --frames N      run exactly N frames; default: until the script ends, or 60 without one\n"
	"  --script FILE   scripted input, see below\n"
	"  --shots DIR     PNG output directory (default ./shots)\n"
	"  --shot-every K  also write DIR/frame_NNNNN.png every K frames\n"
	"  --scale S       integer PNG upscale, output is 400*S x 240*S gray (default 1)\n"
	"  --realtime      real clock, paced to the refresh rate (default: virtual clock)\n"
	"  --quiet-sound   do not log [snd] lines\n"
	"  --heap-stats    at exit print peak/final live heap relative to just before kEventInit,\n"
	"                  plus a power-of-two histogram (all malloc/new in the process is tracked)\n"
	"  --heap-log K    print live heap bytes every K frames\n"
	"  --poison        new blocks 0xAA (calloc stays 0, realloc tail 0xAA), freed blocks 0xDD\n"
	"  --heap-limit N  fail allocations past N live bytes over baseline (suffix K or M)\n"
	"  --frame-times   host wall time per update: min, median, p95, max, 5 slowest (0-based frames)\n"
	"\n"
	"script: one command per line, # starts a comment, buttons are left right up down a b\n"
	"  wait N          run N frames\n"
	"  press BTN [N]   hold BTN for N frames (default 2), release for 1 frame, continue\n"
	"  down BTN        hold BTN until released\n"
	"  up BTN          release BTN\n"
	"  shot NAME       write the displayed frame to DIR/NAME.png\n"
	"  sameshot NAME   fail unless the displayed frame equals the game's own capture DATA/shots/NAME.pbm\n"
	"  menu \"Title\" [V]  fire a menu item: pause event, toggle/cycle (or set to V), callback, resume\n"
	"  menuimage NAME  open the system menu (pause event), save the menu image to DIR/NAME.png, print its offset, close it\n"
	"  crank DEG       set the crank angle (undocks it); crankby DEG changes it relatively; dock\n"
	"  log TEXT        print [script] TEXT\n"
	"  heap LABEL      print the current heap figures with LABEL\n"
	"  lock | unlock | lowpower   deliver kEventLock, kEventUnlock, kEventLowPower\n"
	"  quit            stop the run (kEventTerminate is still delivered)\n"
	"exit status: 0 ok, 2 bad usage or load failure, 3 game called error(), 4 script error, 128+N signal\n";

static void die(const char *fmt, const char *arg)
{
	fprintf(stderr, fmt, arg);
	fputc('\n', stderr);
	exit(2);
}

static void crash(int sig)
{
	char msg[96] = "hostpd: caught signal ";
	size_t n = strlen(msg);
	msg[n++] = '0' + sig / 10;
	msg[n++] = '0' + sig % 10;
	memcpy(msg + n, " at frame ", 10);
	n += 10;
	int f = hp.frame;
	char dig[12];
	int d = 0;
	do dig[d++] = '0' + f % 10; while ((f /= 10) > 0);
	while (d)
		msg[n++] = dig[--d];
	msg[n++] = '\n';
	write(2, msg, n);
	void *bt[64];
	int cnt = backtrace(bt, 64);
	backtrace_symbols_fd(bt, cnt, 2);
	_exit(128 + sig);
}

static void install_crash_handler(void)
{
	static char altstack[1 << 16];
	stack_t ss = { .ss_sp = altstack, .ss_size = sizeof altstack };
	sigaltstack(&ss, NULL);
	struct sigaction sa = { .sa_handler = crash, .sa_flags = SA_ONSTACK | SA_RESETHAND };
	sigemptyset(&sa.sa_mask);
	int sigs[] = { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL };
	for (size_t i = 0; i < sizeof sigs / sizeof *sigs; i++)
		sigaction(sigs[i], &sa, NULL);
}

static void mkdir_p(const char *path)
{
	char tmp[PATH_MAX];
	snprintf(tmp, sizeof tmp, "%s", path);
	for (char *p = tmp + 1; *p; p++)
		if (*p == '/') {
			*p = 0;
			mkdir(tmp, 0755);
			*p = '/';
		}
	mkdir(tmp, 0755);
}

static int cmp_d(const void *a, const void *b)
{
	double x = *(const double *)a, y = *(const double *)b;
	return (x > y) - (x < y);
}

static void report_times(void)
{
	size_t n = nftimes, p95 = (size_t)(n * 0.95), top[5];
	int nt = 0;
	double *s = malloc(n * sizeof *s);
	memcpy(s, ftimes, n * sizeof *s);
	qsort(s, n, sizeof *s, cmp_d);
	printf("[times] update ms over %zu frames: min %.3f median %.3f p95 %.3f max %.3f\n", n, s[0], s[n / 2],
		s[p95 >= n ? n - 1 : p95], s[n - 1]);
	for (size_t i = 0; i < n; i++) {
		if (nt == 5 && ftimes[i] <= ftimes[top[4]])
			continue;
		int j = nt < 5 ? nt++ : 4;
		top[j] = i;
		for (; j > 0 && ftimes[top[j]] > ftimes[top[j - 1]]; j--) {
			size_t t = top[j];
			top[j] = top[j - 1];
			top[j - 1] = t;
		}
	}
	printf("[times] slowest:");
	for (int k = 0; k < nt; k++)
		printf(" frame %zu %.3f ms%s", top[k], ftimes[top[k]], k + 1 < nt ? "," : "");
	printf("\n");
	free(s);
}

int main(int argc, char **argv)
{
	const char *pdx = NULL, *data = "hostpd-data", *script = NULL;
	int frames = -1, shot_every = 0, heap_stats = 0, heap_log = 0, poison = 0, frame_times = 0;
	int64_t heap_limit = 0;
	static struct option opts[] = { { "pdx", 1, 0, 'p' }, { "data", 1, 0, 'd' }, { "frames", 1, 0, 'f' },
		{ "script", 1, 0, 's' }, { "shots", 1, 0, 'o' }, { "shot-every", 1, 0, 'k' }, { "scale", 1, 0, 'S' },
		{ "realtime", 0, 0, 'r' }, { "quiet-sound", 0, 0, 'q' }, { "help", 0, 0, 'h' }, { "heap-stats", 0, 0, 'H' }, { "heap-log", 1, 0, 'L' },
		{ "poison", 0, 0, 'P' }, { "heap-limit", 1, 0, 'M' }, { "frame-times", 0, 0, 'T' }, { 0 } };
	int c;
	while ((c = getopt_long(argc, argv, "h", opts, NULL)) != -1) {
		switch (c) {
		case 'p': pdx = optarg; break;
		case 'd': data = optarg; break;
		case 'f': frames = atoi(optarg); break;
		case 's': script = optarg; break;
		case 'o': hp_shots_dir = optarg; break;
		case 'k': shot_every = atoi(optarg); break;
		case 'S': hp_shot_scale = atoi(optarg); break;
		case 'r': hp.realtime = true; break;
		case 'q': hp.quiet_sound = true; break;
		case 'H': heap_stats = 1; break;
		case 'L': heap_log = atoi(optarg); break;
		case 'P': poison = 1; break;
		case 'T': frame_times = 1; break;
		case 'M': {
			char *end;
			heap_limit = strtoll(optarg, &end, 10);
			if (*end == 'K' || *end == 'k') heap_limit <<= 10;
			else if (*end == 'M' || *end == 'm') heap_limit <<= 20;
			else if (*end) die("hostpd: bad --heap-limit %s", optarg);
			break;
		}
		case 'h': fputs(usage, stdout); return 0;
		default: fputs(usage, stderr); return 2;
		}
	}
	if (!pdx || hp_shot_scale < 1 || hp_shot_scale > 16) {
		fputs(usage, stderr);
		return 2;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	hp.pdx = pdx;
	hp.data = data;
	install_crash_handler();
	if (script)
		hp_script_load(script);
	mkdir_p(hp_shots_dir);
	mkdir_p(data);
	hp_api_build();

	char so[PATH_MAX];
	snprintf(so, sizeof so, "%s/pdex.so", pdx);
	void *lib = dlopen(so, RTLD_NOW | RTLD_LOCAL);
	if (!lib)
		die("hostpd: %s", dlerror());
	*(void **)&hp.handler = dlsym(lib, "eventHandler");
	if (!hp.handler)
		die("hostpd: no eventHandler symbol in %s", so);
	printf("[hostpd] loaded %s\n", so);

	if (frame_times)
		ftimes = mmap(NULL, MAX_FTIMES * sizeof(double), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	hp_heap_start(poison, heap_limit);
	hp.handler(&hp.api, kEventInit, 0);
	if (!hp.update)
		fprintf(stderr, "hostpd: warning: game did not set an update callback\n");
	int limit = frames >= 0 ? frames : script ? INT_MAX : 60;
	while (!hp.quit && hp.frame < limit) {
		if (script && !hp_script_done && !hp_script_boundary() && frames < 0)
			break;
		if (hp.quit)
			break;
		hp_input_frame();
		struct timespec t0, t1;
		if (ftimes)
			clock_gettime(CLOCK_MONOTONIC, &t0);
		int shown = hp.update ? hp.update(hp.update_ud) : 0;
		if (ftimes && nftimes < MAX_FTIMES) {
			clock_gettime(CLOCK_MONOTONIC, &t1);
			ftimes[nftimes++] = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
		}
		if (shown)
			hp_gfx_flush();
		hp.frame++;
		hp_sound_tick(1.0 / (hp.refresh > 0 ? hp.refresh : 50.0));
		hp_clock_advance();
		if (heap_log > 0 && hp.frame % heap_log == 0)
			hp_heap_log();
		if (shot_every > 0 && hp.frame % shot_every == 0) {
			char name[64];
			snprintf(name, sizeof name, "frame_%05d", hp.frame);
			hp_write_shot(name);
		}
	}
	hp.handler(&hp.api, kEventTerminate, 0);
	printf("[hostpd] done after %d frames\n", hp.frame);
	if (heap_stats)
		hp_heap_stats();
	if (ftimes && nftimes)
		report_times();
	return hp.script_errors ? 4 : 0;
}
