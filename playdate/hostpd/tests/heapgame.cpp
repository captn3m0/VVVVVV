#include <cstdlib>
#include <cstring>
#include <string>
extern "C" {
#include "pd_api.h"
}

static PlaydateAPI *pd;
static int frames;
static void *leaks[64];
static volatile unsigned char sink;

static void report(const char *what, volatile unsigned char *p, size_t at)
{
	pd->system->logToConsole("%s byte[%zu]=0x%02x byte[%zu]=0x%02x", what, (size_t)0, p[0], at, p[at]);
}

static int update(void *)
{
	if (frames < 20 && frames < 64) {
		leaks[frames] = malloc(1024);
		memset(leaks[frames], 1, 1024);
	}
	if (frames == 6) {
		void *big = malloc(3 * 1024 * 1024);
		pd->system->logToConsole("big alloc: %s", big ? "ok" : "NULL");
		free(big);
	}
	if (frames == 8) {
		std::string s(100, 'x');
		pd->system->logToConsole("std::string ok %zu", s.size());
		char *d = strdup("dup");
		pd->system->logToConsole("strdup %s", d);
		free(d);
	}
	frames++;
	return 0;
}

extern "C" int eventHandler(PlaydateAPI *p, PDSystemEvent e, uint32_t)
{
	if (e == kEventInit) {
		pd = p;
		volatile unsigned char *m = (volatile unsigned char *)malloc(64);
		report("malloc", m, 63);
		volatile unsigned char *n = new unsigned char[64];
		report("new", n, 63);
		volatile unsigned char *c = (volatile unsigned char *)calloc(1, 64);
		report("calloc", c, 63);
		volatile unsigned char *r = (volatile unsigned char *)malloc(16);
		memset((void *)r, 7, 16);
		r = (volatile unsigned char *)realloc((void *)r, 4096);
		report("realloc-grown", r, 2000);
		volatile unsigned char *s = (volatile unsigned char *)p->system->realloc(NULL, 64);
		report("system->realloc", s, 63);
		volatile unsigned char *f = (volatile unsigned char *)malloc(128);
		free((void *)f);
		report("freed", f, 100);
		p->system->setUpdateCallback(update, NULL);
	}
	if (e == kEventLock) p->system->logToConsole("event lock");
	if (e == kEventUnlock) p->system->logToConsole("event unlock");
	if (e == kEventLowPower) p->system->logToConsole("event lowpower");
	if (e == kEventTerminate) p->system->logToConsole("event terminate");
	return 0;
}
