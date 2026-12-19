#define _GNU_SOURCE
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "hostpd.h"

#define MAX_MENU 3

struct PDMenuItem {
	int kind; // 0 action, 1 checkmark, 2 options
	char *title;
	int value;
	int nopts;
	char **opts;
	PDMenuItemCallbackFunction *cb;
	void *ud;
};

static struct PDMenuItem *menu[MAX_MENU];
static double vms, real_start, next_deadline;
static time_t epoch0;
static double elapsed_base;
static PDButtons script_btn, cur_btn, pushed_btn, released_btn;
static PDButtonCallbackFunction *btn_cb;
static void *btn_cb_ud;
static float crank_angle, crank_change;
static int crank_docked = 1, crank_sounds_off, display_scale = 1;
static int display_w = 400, display_h = 240;
static struct PDInfo info = { 30102, kPDLanguageEnglish, 0 };

static double mono_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

double hp_now_ms(void)
{
	return hp.realtime ? mono_ms() - real_start : vms;
}

static float frame_ms(void)
{
	return 1000.0f / (hp.refresh > 0 ? hp.refresh : 50.0f);
}

void hp_clock_advance(void)
{
	vms += frame_ms();
	if (!hp.realtime)
		return;
	next_deadline += frame_ms();
	double wait = next_deadline - mono_ms();
	if (wait > 0) {
		struct timespec ts = { (time_t)(wait / 1000), (long)(fmod(wait, 1000.0) * 1e6) };
		nanosleep(&ts, NULL);
	}
}

static void *s_realloc(void *p, size_t n)
{
	if (n == 0) {
		free(p);
		return NULL;
	}
	return realloc(p, n);
}

static int s_vformat(char **ret, const char *fmt, va_list ap)
{
	return vasprintf(ret, fmt, ap);
}

static int s_format(char **ret, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = vasprintf(ret, fmt, ap);
	va_end(ap);
	return n;
}

static int s_parse(const char *str, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = vsscanf(str, fmt, ap);
	va_end(ap);
	return n;
}

static void s_log(const char *fmt, ...)
{
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	printf("[log] %s\n", buf);
	fflush(stdout);
}

static void s_error(const char *fmt, ...)
{
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	fflush(stdout);
	fprintf(stderr, "hostpd: game error at frame %d: %s\n", hp.frame, buf);
	exit(3);
}

static PDLanguage s_lang(void) { return kPDLanguageEnglish; }
static unsigned s_ms(void) { return (unsigned)hp_now_ms(); }

static unsigned s_epoch(unsigned *ms)
{
	double t = hp_now_ms();
	if (ms)
		*ms = (unsigned)fmod(t, 1000.0);
	return (unsigned)(epoch0 + (time_t)(t / 1000.0));
}

static void s_fps(int x, int y) { (void)x; (void)y; }

static void s_set_update(PDCallbackFunction *f, void *ud)
{
	hp.update = f;
	hp.update_ud = ud;
}

static void s_buttons(PDButtons *c, PDButtons *p, PDButtons *r)
{
	if (c) *c = cur_btn;
	if (p) *p = pushed_btn;
	if (r) *r = released_btn;
}

static void s_set_btn_cb(PDButtonCallbackFunction *cb, void *ud, int q)
{
	(void)q;
	btn_cb = cb;
	btn_cb_ud = ud;
}

void hp_input_down(PDButtons b, bool down)
{
	script_btn = down ? (script_btn | b) : (script_btn & ~b);
}

void hp_input_frame(void)
{
	PDButtons prev = cur_btn;
	cur_btn = script_btn;
	pushed_btn = cur_btn & ~prev;
	released_btn = prev & ~cur_btn;
	if (!btn_cb)
		return;
	for (int i = 0; i < 6; i++) {
		PDButtons b = 1 << i;
		if ((pushed_btn | released_btn) & b)
			btn_cb(b, (pushed_btn & b) != 0, (uint32_t)hp_now_ms(), btn_cb_ud);
	}
}

static float norm_delta(float d)
{
	d = fmodf(d, 360.0f);
	return d > 180 ? d - 360 : d < -180 ? d + 360 : d;
}

void hp_crank_set(float deg)
{
	float a = fmodf(deg, 360.0f);
	if (a < 0) a += 360;
	if (!crank_docked)
		crank_change += norm_delta(a - crank_angle);
	crank_docked = 0;
	crank_angle = a;
}

void hp_crank_by(float deg)
{
	crank_docked = 0;
	crank_change += deg;
	crank_angle = fmodf(crank_angle + deg, 360.0f);
	if (crank_angle < 0) crank_angle += 360;
}

void hp_crank_dock(void) { crank_docked = 1; crank_change = 0; }

static float s_crank_change(void)
{
	float c = crank_docked ? 0 : crank_change;
	crank_change = 0;
	return c;
}

static float s_crank_angle(void) { return crank_angle; }
static int s_crank_docked(void) { return crank_docked; }

static int s_crank_sounds(int f)
{
	int old = crank_sounds_off;
	crank_sounds_off = f;
	return old;
}

static void s_accel(float *x, float *y, float *z)
{
	if (x) *x = 0;
	if (y) *y = 0;
	if (z) *z = 1;
}

static int s_zero(void) { return 0; }
static void s_autolock(int d) { printf("[sys] setAutoLockDisabled %d\n", d); }
static void s_periph(PDPeripherals m) { (void)m; }
static LCDBitmap *menu_img;
static int menu_img_x;

static void s_menu_image(LCDBitmap *b, int x)
{
	menu_img = b;
	menu_img_x = x;
}

// Opens the system menu as the OS does, saves the registered menu image and its offset, closes it.
int hp_menu_image_save(const char *path)
{
	hp.handler(&hp.api, kEventPause, 0);
	int r = 0;
	if (!menu_img) {
		printf("[menuimage] none set\n");
		r = 1;
	} else {
		printf("[menuimage] %s offset=%d\n", path, menu_img_x);
		r = hp_bitmap_write_png(menu_img, path);
	}
	hp.handler(&hp.api, kEventResume, 0);
	return r;
}

static struct PDMenuItem *menu_add(int kind, const char *title, int value, const char **opts, int n,
	PDMenuItemCallbackFunction *cb, void *ud)
{
	for (int i = 0; i < MAX_MENU; i++) {
		if (menu[i])
			continue;
		struct PDMenuItem *m = calloc(1, sizeof *m);
		m->kind = kind;
		m->title = strdup(title ? title : "");
		m->value = value;
		m->cb = cb;
		m->ud = ud;
		if (kind == 2) {
			m->nopts = n;
			m->opts = calloc(n > 0 ? n : 1, sizeof(char *));
			for (int j = 0; j < n; j++)
				m->opts[j] = strdup(opts[j]);
		}
		menu[i] = m;
		static const char *names[] = { "action", "checkmark", "options" };
		printf("[menu] added %s \"%s\"", names[kind], m->title);
		for (int j = 0; j < m->nopts; j++)
			printf("%s%s", j ? ", " : " options: ", m->opts[j]);
		printf("\n");
		return m;
	}
	fprintf(stderr, "hostpd: menu full, at most %d items; \"%s\" refused\n", MAX_MENU, title);
	return NULL;
}

static struct PDMenuItem *s_add_menu(const char *t, PDMenuItemCallbackFunction *cb, void *ud)
{
	return menu_add(0, t, 0, NULL, 0, cb, ud);
}

static struct PDMenuItem *s_add_check(const char *t, int v, PDMenuItemCallbackFunction *cb, void *ud)
{
	return menu_add(1, t, v != 0, NULL, 0, cb, ud);
}

static struct PDMenuItem *s_add_opts(const char *t, const char **o, int n, PDMenuItemCallbackFunction *cb, void *ud)
{
	return menu_add(2, t, 0, o, n, cb, ud);
}

static void menu_free(int i)
{
	struct PDMenuItem *m = menu[i];
	for (int j = 0; j < m->nopts; j++)
		free(m->opts[j]);
	free(m->opts);
	free(m->title);
	free(m);
	menu[i] = NULL;
}

static void s_menu_remove_all(void)
{
	for (int i = 0; i < MAX_MENU; i++)
		if (menu[i])
			menu_free(i);
}

static void s_menu_remove(struct PDMenuItem *m)
{
	for (int i = 0; i < MAX_MENU; i++)
		if (menu[i] && menu[i] == m)
			menu_free(i);
}

static int s_menu_get(struct PDMenuItem *m) { return m ? m->value : 0; }

static void s_menu_set(struct PDMenuItem *m, int v)
{
	if (!m)
		return;
	if (m->kind == 1)
		v = v != 0;
	else if (m->kind == 2)
		v = v < 0 ? 0 : v >= m->nopts ? m->nopts - 1 : v;
	m->value = v;
}

static const char *s_menu_title(struct PDMenuItem *m) { return m ? m->title : NULL; }

static void s_menu_set_title(struct PDMenuItem *m, const char *t)
{
	if (!m)
		return;
	free(m->title);
	m->title = strdup(t ? t : "");
}

static void *s_menu_ud(struct PDMenuItem *m) { return m ? m->ud : NULL; }
static void s_menu_set_ud(struct PDMenuItem *m, void *ud) { if (m) m->ud = ud; }

int hp_menu_fire(const char *title, int value)
{
	for (int i = 0; i < MAX_MENU; i++) {
		struct PDMenuItem *m = menu[i];
		if (!m || strcmp(m->title, title))
			continue;
		hp.handler(&hp.api, kEventPause, 0);
		if (m->kind == 1)
			m->value = value >= 0 ? value != 0 : !m->value;
		else if (m->kind == 2 && m->nopts > 0)
			m->value = value >= 0 ? (value < m->nopts ? value : m->nopts - 1) : (m->value + 1) % m->nopts;
		printf("[menu] fired \"%s\" value=%d\n", m->title, m->value);
		if (m->cb)
			m->cb(m->ud);
		hp.handler(&hp.api, kEventResume, 0);
		return 0;
	}
	return -1;
}

static float s_elapsed(void) { return (float)((hp_now_ms() - elapsed_base) / 1000.0); }
static void s_reset_elapsed(void) { elapsed_base = hp_now_ms(); }
static float s_batt_pct(void) { return 100.0f; }
static float s_batt_v(void) { return 4.2f; }
static float s_volume(void) { return 1.0f; }
static PDPowerStatus s_power(void) { return 0; }

static void s_epoch_to_dt(uint32_t e, struct PDDateTime *dt)
{
	time_t t = e;
	struct tm tm;
	gmtime_r(&t, &tm);
	dt->year = tm.tm_year + 1900;
	dt->month = tm.tm_mon + 1;
	dt->day = tm.tm_mday;
	dt->weekday = tm.tm_wday == 0 ? 7 : tm.tm_wday;
	dt->hour = tm.tm_hour;
	dt->minute = tm.tm_min;
	dt->second = tm.tm_sec;
}

static uint32_t s_dt_to_epoch(struct PDDateTime *dt)
{
	struct tm tm = { .tm_year = dt->year - 1900, .tm_mon = dt->month - 1, .tm_mday = dt->day,
		.tm_hour = dt->hour, .tm_min = dt->minute, .tm_sec = dt->second };
	return (uint32_t)timegm(&tm);
}

static void s_delay(uint32_t ms)
{
	if (hp.realtime) {
		struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
		nanosleep(&ts, NULL);
	} else {
		vms += ms;
	}
}

static void s_exit(void)
{
	printf("[sys] exitToLauncher requested at frame %d\n", hp.frame);
	hp.quit = true;
}

static void s_restart(const char *args)
{
	printf("[sys] restartGame(%s) requested at frame %d\n", args ? args : "", hp.frame);
	hp.quit = true;
}

static const char *s_launch_args(const char **outpath)
{
	if (outpath)
		*outpath = NULL;
	return NULL;
}

static const struct PDInfo *s_sysinfo(void) { return &info; }
static char *s_localized(const char *key, PDLanguage l) { (void)l; return (char *)key; }

static int d_w(void) { return display_w / display_scale; }
static int d_h(void) { return display_h / display_scale; }

static void d_rate(float r)
{
	hp.refresh = r;
	printf("[display] setRefreshRate %.1f\n", r);
}

static float d_get_rate(void) { return hp.refresh; }
static void d_inverted(int f) { hp.display_inverted = f != 0; }
static void d_scale(unsigned s) { display_scale = (s == 2 || s == 4 || s == 8) ? (int)s : 1; }
static void d_mosaic(unsigned x, unsigned y) { (void)x; (void)y; }
static void d_flipped(int x, int y) { (void)x; (void)y; }
static void d_offset(int x, int y) { (void)x; (void)y; }

void hp_sys_setup(struct playdate_sys *s, struct playdate_display *d)
{
	real_start = next_deadline = mono_ms();
	epoch0 = time(NULL);
	hp.refresh = 30.0f;
	*s = (struct playdate_sys){
		.realloc = s_realloc, .formatString = s_format, .logToConsole = s_log, .error = s_error,
		.getLanguage = s_lang, .getCurrentTimeMilliseconds = s_ms, .getSecondsSinceEpoch = s_epoch,
		.drawFPS = s_fps, .setUpdateCallback = s_set_update, .getButtonState = s_buttons,
		.setPeripheralsEnabled = s_periph, .getAccelerometer = s_accel, .getCrankChange = s_crank_change,
		.getCrankAngle = s_crank_angle, .isCrankDocked = s_crank_docked, .setCrankSoundsDisabled = s_crank_sounds,
		.getFlipped = s_zero, .setAutoLockDisabled = s_autolock, .setMenuImage = s_menu_image,
		.addMenuItem = s_add_menu, .addCheckmarkMenuItem = s_add_check, .addOptionsMenuItem = s_add_opts,
		.removeAllMenuItems = s_menu_remove_all, .removeMenuItem = s_menu_remove,
		.getMenuItemValue = s_menu_get, .setMenuItemValue = s_menu_set, .getMenuItemTitle = s_menu_title,
		.setMenuItemTitle = s_menu_set_title, .getMenuItemUserdata = s_menu_ud, .setMenuItemUserdata = s_menu_set_ud,
		.getReduceFlashing = s_zero, .getElapsedTime = s_elapsed, .resetElapsedTime = s_reset_elapsed,
		.getBatteryPercentage = s_batt_pct, .getBatteryVoltage = s_batt_v, .getTimezoneOffset = s_zero,
		.shouldDisplay24HourTime = s_zero, .convertEpochToDateTime = s_epoch_to_dt,
		.convertDateTimeToEpoch = s_dt_to_epoch, .setButtonCallback = s_set_btn_cb,
		.vaFormatString = s_vformat, .parseString = s_parse, .delay = s_delay, .restartGame = s_restart,
		.getLaunchArgs = s_launch_args, .getSystemInfo = s_sysinfo, .getLocalizedText = s_localized,
		.getVolume = s_volume, .getPowerStatus = s_power, .exitToLauncher = s_exit,
	};
	*d = (struct playdate_display){
		.getWidth = d_w, .getHeight = d_h, .setRefreshRate = d_rate, .setInverted = d_inverted,
		.setScale = d_scale, .setMosaic = d_mosaic, .setFlipped = d_flipped, .setOffset = d_offset,
		.getRefreshRate = d_get_rate, .getFPS = d_get_rate,
	};
}
