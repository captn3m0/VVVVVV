#ifndef HOSTPD_H
#define HOSTPD_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "pd_api.h"

typedef struct {
	PlaydateAPI api;
	int (*handler)(PlaydateAPI *, PDSystemEvent, uint32_t);
	PDCallbackFunction *update;
	void *update_ud;
	const char *pdx;
	const char *data;
	bool realtime;
	bool quiet_sound;
	bool quit;
	int exit_code;
	float refresh;
	volatile int frame;
	int display_inverted;
	int script_errors;
} HP;

extern HP hp;

#define HP_STUB(S, N, T) static T hp_stub_##S##_##N() { static int once; if (!once) { once = 1; hp_unimpl(#S, #N); } return 0; }
#define HP_FILL(S, N) if (!p->N) p->N = (__typeof__(p->N))(void *)hp_stub_##S##_##N;

void hp_unimpl(const char *structname, const char *name);
void hp_api_build(void);

// sys.c
void hp_sys_setup(struct playdate_sys *s, struct playdate_display *d);
double hp_now_ms(void);
void hp_clock_advance(void);
void hp_input_down(PDButtons b, bool down);
void hp_input_frame(void);
void hp_crank_set(float deg);
void hp_crank_by(float deg);
void hp_crank_dock(void);
int hp_menu_fire(const char *title, int value);
int hp_menu_image_save(const char *path);

// script.c
extern const char *hp_shots_dir;
extern int hp_shot_scale;
extern bool hp_script_done;
void hp_script_load(const char *path);
bool hp_script_boundary(void);
void hp_write_shot(const char *name);

// heap.c
void hp_heap_start(int poison, int64_t cap);
void hp_heap_pause(int on);
void hp_heap_print(const char *label);
void hp_heap_log(void);
void hp_heap_stats(void);

// file.c
void hp_file_setup(struct playdate_file *f);
const char *hp_file_resolve_bundle(const char *rel, char *out, size_t cap);

// gfx.c
void hp_gfx_setup(struct playdate_graphics *g);
void hp_gfx_flush(void);
int hp_gfx_write_png(const char *path, int scale);
int hp_gfx_diff_pbm(const char *path);
int hp_bitmap_write_png(LCDBitmap *b, const char *path);

// sound.c
void hp_sound_setup(struct playdate_sound *s, struct playdate_sound_channel *ch, struct playdate_sound_fileplayer *fp,
	struct playdate_sound_sample *sm, struct playdate_sound_sampleplayer *sp, struct playdate_sound_source *src);
void hp_sound_tick(double dt_s);

#endif
