#define _GNU_SOURCE
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "hostpd.h"

#define RATE_HZ 44100.0

struct AudioSample {
	char name[160];
	uint8_t *data;
	uint8_t *base;
	int bytes;
	SoundFormat fmt;
	uint32_t rate;
	float length;
	bool owned;
};

struct Player {
	int kind; // 0 fileplayer, 1 sampleplayer; first member so SoundSource calls work on both
	char name[160];
	bool loaded, playing, paused;
	float lvol, rvol, rate, length, loop_start, loop_end;
	double offset;
	int plays_left, repeat;
	AudioSample *sample;
	sndCallbackProc *finish, *loopcb, *fade_cb;
	void *finish_ud, *loop_ud, *fade_ud;
	bool fading;
	float fl, fr, tl, tr;
	double fade_left;
	struct Player *next;
};

struct SoundChannel {
	float vol, pan;
};

static struct Player *players;
static struct SoundChannel default_channel = { 1.0f, 0.0f };
static char snd_error[200];

static void slog(const char *fmt, ...)
{
	if (hp.quiet_sound)
		return;
	va_list ap;
	va_start(ap, fmt);
	printf("[snd] ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
	fflush(stdout);
}

static const char *pname(struct Player *p)
{
	const char *n = p->kind == 1 && p->sample ? p->sample->name : p->name;
	return *n ? n : "(none)";
}

static const char *kname(struct Player *p) { return p->kind ? "sampleplayer" : "fileplayer"; }

static bool is_reg(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

// pdc turns .wav into .pda, so try the name as given, then each extension.
static int find_audio(const char *name, char *out, size_t cap)
{
	static const char *ext[] = { "", ".pda", ".wav", ".mp3" };
	char rel[PATH_MAX];
	for (int i = 0; i < 4; i++) {
		snprintf(rel, sizeof rel, "%s%s", name, ext[i]);
		if (hp_file_resolve_bundle(rel, out, cap) && is_reg(out))
			return 0;
	}
	return -1;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd16(const uint8_t *p) { return p[0] | p[1] << 8; }

static float seconds_for(int bytes, SoundFormat fmt, uint32_t rate)
{
	double frames = fmt >= kSoundADPCMMono ? bytes * 2.0 / (SoundFormatIsStereo(fmt) ? 2 : 1)
	                                       : (double)bytes / SoundFormat_bytesPerFrame(fmt);
	return rate ? (float)(frames / rate) : 0;
}

// Fills s from a file's bytes: reads WAV/PDA headers, estimates anything else (mp3).
static int load_file(AudioSample *s, const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return -1;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *buf = malloc(n > 0 ? n : 1);
	if (!buf || fread(buf, 1, n, f) != (size_t)n) {
		fclose(f);
		free(buf);
		return -1;
	}
	fclose(f);
	free(s->base);
	s->base = buf;
	s->data = buf;
	s->bytes = (int)n;
	s->fmt = kSound16bitMono;
	s->rate = 44100;
	s->length = (float)n * 8 / 128000;
	if (n > 16 && !memcmp(buf, "Playdate AUD", 12)) {
		s->rate = buf[12] | buf[13] << 8 | buf[14] << 16;
		s->fmt = buf[15];
		s->data = buf + 16;
		s->bytes = (int)n - 16;
		s->length = seconds_for(s->bytes, s->fmt, s->rate);
	} else if (n > 44 && !memcmp(buf, "RIFF", 4) && !memcmp(buf + 8, "WAVE", 4)) {
		uint32_t ch = 1, bits = 16;
		for (long p = 12; p + 8 <= n;) {
			uint32_t sz = rd32(buf + p + 4);
			if (!memcmp(buf + p, "fmt ", 4) && p + 24 <= n) {
				ch = rd16(buf + p + 10);
				s->rate = rd32(buf + p + 12);
				bits = rd16(buf + p + 22);
			} else if (!memcmp(buf + p, "data", 4)) {
				s->data = buf + p + 8;
				s->bytes = (long)sz > n - p - 8 ? (int)(n - p - 8) : (int)sz;
				s->fmt = (bits == 8 ? kSound8bitMono : kSound16bitMono) + (ch > 1 ? 1 : 0);
				s->length = seconds_for(s->bytes, s->fmt, s->rate);
				break;
			}
			p += 8 + sz + (sz & 1);
		}
	}
	return 0;
}

// Like load_file for a streamed file: a PDA is sized from its header so the host does not hold the whole track.
static int probe_file(AudioSample *s, const char *path)
{
	FILE *f = fopen(path, "rb");
	uint8_t h[16];
	if (!f)
		return -1;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	int pda = n > 16 && fread(h, 1, 16, f) == 16 && !memcmp(h, "Playdate AUD", 12);
	fclose(f);
	if (!pda)
		return load_file(s, path);
	s->base = NULL;
	s->rate = h[12] | h[13] << 8 | h[14] << 16;
	s->fmt = h[15];
	s->bytes = (int)n - 16;
	s->length = seconds_for(s->bytes, s->fmt, s->rate);
	return 0;
}

static void set_name(char *dst, const char *name) { snprintf(dst, 160, "%s", name); }

static AudioSample *sample_load(const char *path)
{
	char full[PATH_MAX];
	if (find_audio(path, full, sizeof full)) {
		snprintf(snd_error, sizeof snd_error, "Couldn't open file %s", path);
		return NULL;
	}
	AudioSample *s = calloc(1, sizeof *s);
	if (load_file(s, full)) {
		free(s);
		return NULL;
	}
	set_name(s->name, path);
	s->owned = true;
	return s;
}

static AudioSample *sm_new_buffer(int n)
{
	AudioSample *s = calloc(1, sizeof *s);
	s->base = s->data = calloc(1, n > 0 ? n : 1);
	s->bytes = n;
	s->fmt = kSound16bitMono;
	s->rate = 44100;
	s->length = seconds_for(n, s->fmt, s->rate);
	slog("sample newbuffer %d bytes", n);
	return s;
}

static int sm_load_into(AudioSample *s, const char *path)
{
	char full[PATH_MAX];
	int ok = !find_audio(path, full, sizeof full) && !load_file(s, full);
	if (ok)
		set_name(s->name, path);
	else
		snprintf(snd_error, sizeof snd_error, "Couldn't open file %s", path);
	slog("sample loadinto %s -> %s", path, ok ? "ok" : "fail");
	return ok;
}

static AudioSample *sm_load(const char *path)
{
	AudioSample *s = sample_load(path);
	slog("sample load %s -> %s", path, s ? "ok" : "missing");
	return s;
}

static AudioSample *sm_from_data(uint8_t *data, SoundFormat fmt, uint32_t rate, int n, int free_data)
{
	AudioSample *s = calloc(1, sizeof *s);
	s->data = data;
	s->base = free_data ? data : NULL;
	s->bytes = n;
	s->fmt = fmt;
	s->rate = rate;
	s->length = seconds_for(n, fmt, rate);
	slog("sample fromdata %d bytes %u Hz", n, rate);
	return s;
}

static void sm_get_data(AudioSample *s, uint8_t **d, SoundFormat *f, uint32_t *r, uint32_t *n)
{
	if (d) *d = s->data;
	if (f) *f = s->fmt;
	if (r) *r = s->rate;
	if (n) *n = s->bytes;
}

static void sm_free(AudioSample *s)
{
	if (!s)
		return;
	slog("sample free %s", s->name[0] ? s->name : "(buffer)");
	free(s->base);
	free(s);
}

static float sm_length(AudioSample *s) { return s ? s->length : 0; }
static int sm_decompress(AudioSample *s) { (void)s; return 1; }

static struct Player *player_new(int kind)
{
	struct Player *p = calloc(1, sizeof *p);
	p->kind = kind;
	p->lvol = p->rvol = p->rate = 1.0f;
	p->next = players;
	players = p;
	return p;
}

static void player_free(struct Player *p)
{
	if (!p)
		return;
	slog("%s free %s", kname(p), pname(p));
	for (struct Player **q = &players; *q; q = &(*q)->next)
		if (*q == p) {
			*q = p->next;
			break;
		}
	free(p);
}

static FilePlayer *fp_new(void)
{
	slog("fileplayer new");
	return (FilePlayer *)player_new(0);
}

static void fp_free(FilePlayer *p) { player_free((struct Player *)p); }

static int fp_load(FilePlayer *fp, const char *path)
{
	struct Player *p = (struct Player *)fp;
	char full[PATH_MAX];
	AudioSample probe = { 0 };
	int ok = !find_audio(path, full, sizeof full) && !probe_file(&probe, full);
	p->loaded = ok;
	p->offset = 0;
	p->playing = false;
	p->length = ok ? probe.length : 0;
	set_name(p->name, ok ? path : "");
	free(probe.base);
	if (!ok)
		snprintf(snd_error, sizeof snd_error, "Couldn't open file %s", path);
	slog("fileplayer load %s -> %s", path, ok ? "ok" : "fail (file not found)");
	return ok;
}

static void fp_buflen(FilePlayer *p, float len) { slog("fileplayer setBufferLength %s %.2f", pname((struct Player *)p), len); }

static int pl_play_common(struct Player *p, int repeat, float rate)
{
	bool ok = p->kind ? p->sample != NULL : p->loaded;
	if (rate != 0 && p->kind)
		p->rate = rate;
	if (ok) {
		p->playing = true;
		p->paused = false;
		p->repeat = repeat;
		p->plays_left = repeat < 0 ? 0 : repeat;
	}
	slog("%s play %s repeat=%d -> %d%s", kname(p), pname(p), repeat, ok, ok ? "" : " (nothing loaded)");
	return ok;
}

static int fp_play(FilePlayer *p, int repeat) { return pl_play_common((struct Player *)p, repeat, 0); }
static int pl_is_playing(void *p) { return ((struct Player *)p)->playing && !((struct Player *)p)->paused; }

static void fp_pause(FilePlayer *fp)
{
	struct Player *p = (struct Player *)fp;
	p->playing = false;
	slog("fileplayer pause %s", pname(p));
}

static void pl_stop(void *vp)
{
	struct Player *p = vp;
	p->playing = false;
	p->offset = 0;
	slog("%s stop %s", kname(p), pname(p));
}

static void pl_set_vol(void *vp, float l, float r)
{
	struct Player *p = vp;
	p->lvol = l;
	p->rvol = r;
	p->fading = false;
	slog("%s setVolume %s %.2f %.2f", kname(p), pname(p), l, r);
}

static void pl_get_vol(void *vp, float *l, float *r)
{
	struct Player *p = vp;
	if (l) *l = p->lvol;
	if (r) *r = p->rvol;
}

static float fp_length(FilePlayer *p) { return ((struct Player *)p)->length; }

static void pl_set_offset(void *vp, float off)
{
	struct Player *p = vp;
	float len = p->kind ? (p->sample ? p->sample->length : 0) : p->length;
	p->offset = off < 0 ? 0 : off > len ? len : off;
	slog("%s setOffset %s %.3f", kname(p), pname(p), off);
}

static float pl_get_offset(void *vp) { return (float)((struct Player *)vp)->offset; }

static void pl_set_rate(void *vp, float r)
{
	struct Player *p = vp;
	p->rate = r;
	slog("%s setRate %s %.3f", kname(p), pname(p), r);
}

static float pl_get_rate(void *vp) { return ((struct Player *)vp)->rate; }

static void fp_loop_range(FilePlayer *fp, float s, float e)
{
	struct Player *p = (struct Player *)fp;
	p->loop_start = s;
	p->loop_end = e;
	slog("fileplayer setLoopRange %s %.3f %.3f", pname(p), s, e);
}

static int fp_underrun(FilePlayer *p) { (void)p; return 0; }

static void pl_set_finish(void *vp, sndCallbackProc cb, void *ud)
{
	struct Player *p = vp;
	p->finish = cb;
	p->finish_ud = ud;
	slog("%s setFinishCallback %s %s", kname(p), pname(p), cb ? "set" : "cleared");
}

static void pl_set_loop_cb(void *vp, sndCallbackProc cb, void *ud)
{
	struct Player *p = vp;
	p->loopcb = cb;
	p->loop_ud = ud;
	slog("%s setLoopCallback %s %s", kname(p), pname(p), cb ? "set" : "cleared");
}

static void fp_stop_underrun(FilePlayer *p, int f) { slog("fileplayer setStopOnUnderrun %s %d", pname((struct Player *)p), f); }

static void fp_fade(FilePlayer *fp, float l, float r, int32_t len, sndCallbackProc cb, void *ud)
{
	struct Player *p = (struct Player *)fp;
	p->fading = true;
	p->fl = p->lvol;
	p->fr = p->rvol;
	p->tl = l;
	p->tr = r;
	p->fade_left = len / RATE_HZ;
	p->fade_cb = cb;
	p->fade_ud = ud;
	slog("fileplayer fadeVolume %s -> %.2f %.2f over %d frames", pname(p), l, r, len);
}

static void fp_mp3_source(FilePlayer *p, int (*src)(uint8_t *, int, void *), void *ud, float len)
{
	(void)src; (void)ud;
	slog("fileplayer setMP3StreamSource %s %.2f", pname((struct Player *)p), len);
}

static SamplePlayer *sp_new(void)
{
	slog("sampleplayer new");
	return (SamplePlayer *)player_new(1);
}

static void sp_free(SamplePlayer *p) { player_free((struct Player *)p); }

static void sp_set_sample(SamplePlayer *sp, AudioSample *s)
{
	struct Player *p = (struct Player *)sp;
	p->sample = s;
	p->offset = 0;
	slog("sampleplayer setSample %s", s && s->name[0] ? s->name : s ? "(buffer)" : "(null)");
}

static int sp_play(SamplePlayer *p, int repeat, float rate) { return pl_play_common((struct Player *)p, repeat, rate); }

static float sp_length(SamplePlayer *vp)
{
	struct Player *p = (struct Player *)vp;
	return p->sample && p->rate ? p->sample->length / fabsf(p->rate) : 0;
}

static void sp_play_range(SamplePlayer *vp, int start, int end)
{
	struct Player *p = (struct Player *)vp;
	double sr = p->sample && p->sample->rate ? p->sample->rate : 44100;
	p->loop_start = (float)(start / sr);
	p->loop_end = (float)(end / sr);
	slog("sampleplayer setPlayRange %s %d %d", pname(p), start, end);
}

static void sp_paused(SamplePlayer *vp, int f)
{
	struct Player *p = (struct Player *)vp;
	p->paused = f != 0;
	slog("sampleplayer setPaused %s %d", pname(p), f);
}

static void src_set_vol(SoundSource *s, float l, float r) { pl_set_vol(s, l, r); }
static void src_get_vol(SoundSource *s, float *l, float *r) { pl_get_vol(s, l, r); }
static int src_playing(SoundSource *s) { return pl_is_playing(s); }
static void src_finish(SoundSource *s, sndCallbackProc cb, void *ud) { pl_set_finish(s, cb, ud); }

static void ended(struct Player *p)
{
	p->playing = false;
	p->offset = 0;
	slog("%s %s finished", kname(p), pname(p));
	if (p->finish)
		p->finish((SoundSource *)p, p->finish_ud);
}

void hp_sound_tick(double dt)
{
	for (struct Player *p = players, *nx; p; p = nx) {
		nx = p->next;
		if (p->fading) {
			p->fade_left -= dt;
			if (p->fade_left <= 0) {
				p->lvol = p->tl;
				p->rvol = p->tr;
				p->fading = false;
				if (p->fade_cb)
					p->fade_cb((SoundSource *)p, p->fade_ud);
			} else {
				float k = (float)(dt / (p->fade_left + dt));
				p->lvol += (p->tl - p->lvol) * k;
				p->rvol += (p->tr - p->rvol) * k;
			}
		}
		if (!p->playing || p->paused)
			continue;
		float len = p->kind ? (p->sample ? p->sample->length : 0) : p->length;
		float end = p->loop_end > 0 && p->loop_end < len ? p->loop_end : len;
		p->offset += dt * fabsf(p->rate);
		if (p->offset < end)
			continue;
		if (p->repeat <= 0 || p->plays_left > 1) {
			if (p->plays_left > 1)
				p->plays_left--;
			p->offset = p->loop_start;
			slog("%s %s loop", kname(p), pname(p));
			if (p->loopcb)
				p->loopcb((SoundSource *)p, p->loop_ud);
		} else {
			ended(p);
		}
	}
}

static SoundChannel *ch_new(void)
{
	slog("channel new");
	struct SoundChannel *c = calloc(1, sizeof *c);
	c->vol = 1.0f;
	return (SoundChannel *)c;
}

static void ch_free(SoundChannel *c)
{
	slog("channel free");
	if ((struct SoundChannel *)c != &default_channel)
		free(c);
}

static int ch_add_source(SoundChannel *c, SoundSource *s)
{
	(void)c;
	slog("channel addSource %s", pname((struct Player *)s));
	return 1;
}

static int ch_remove_source(SoundChannel *c, SoundSource *s)
{
	(void)c;
	slog("channel removeSource %s", pname((struct Player *)s));
	return 1;
}

static int ch_add_effect(SoundChannel *c, SoundEffect *e) { (void)c; (void)e; slog("channel addEffect"); return 1; }
static int ch_remove_effect(SoundChannel *c, SoundEffect *e) { (void)c; (void)e; slog("channel removeEffect"); return 1; }

static void ch_set_vol(SoundChannel *c, float v)
{
	((struct SoundChannel *)c)->vol = v;
	slog("channel setVolume %.2f", v);
}

static float ch_get_vol(SoundChannel *c) { return ((struct SoundChannel *)c)->vol; }

static void ch_set_pan(SoundChannel *c, float v)
{
	((struct SoundChannel *)c)->pan = v;
	slog("channel setPan %.2f", v);
}

static uint32_t s_time(void) { return (uint32_t)(hp_now_ms() * 44.1); }
static SoundChannel *s_default(void) { return (SoundChannel *)&default_channel; }
static int s_add_channel(SoundChannel *c) { (void)c; slog("addChannel"); return 1; }
static int s_remove_channel(SoundChannel *c) { (void)c; slog("removeChannel"); return 1; }
static int s_remove_source(SoundSource *s) { (void)s; slog("removeSource"); return 1; }
static const char *s_error(void) { return snd_error; }

static void s_headphones(int *hp_out, int *mic, void (*cb)(int, int))
{
	(void)cb;
	if (hp_out) *hp_out = 0;
	if (mic) *mic = 0;
}

static void s_outputs(int hpn, int spk) { slog("setOutputsActive headphone=%d speaker=%d", hpn, spk); }

void hp_sound_setup(struct playdate_sound *s, struct playdate_sound_channel *ch, struct playdate_sound_fileplayer *fp,
	struct playdate_sound_sample *sm, struct playdate_sound_sampleplayer *sp, struct playdate_sound_source *src)
{
	*ch = (struct playdate_sound_channel){ .newChannel = ch_new, .freeChannel = ch_free, .addSource = ch_add_source,
		.removeSource = ch_remove_source, .addEffect = ch_add_effect, .removeEffect = ch_remove_effect,
		.setVolume = ch_set_vol, .getVolume = ch_get_vol, .setPan = ch_set_pan };
	*fp = (struct playdate_sound_fileplayer){ .newPlayer = fp_new, .freePlayer = fp_free, .loadIntoPlayer = fp_load,
		.setBufferLength = fp_buflen, .play = fp_play, .isPlaying = (int (*)(FilePlayer *))pl_is_playing,
		.pause = fp_pause, .stop = (void (*)(FilePlayer *))pl_stop,
		.setVolume = (void (*)(FilePlayer *, float, float))pl_set_vol,
		.getVolume = (void (*)(FilePlayer *, float *, float *))pl_get_vol, .getLength = fp_length,
		.setOffset = (void (*)(FilePlayer *, float))pl_set_offset, .setRate = (void (*)(FilePlayer *, float))pl_set_rate,
		.setLoopRange = fp_loop_range, .didUnderrun = fp_underrun,
		.setFinishCallback = (void (*)(FilePlayer *, sndCallbackProc, void *))pl_set_finish,
		.setLoopCallback = (void (*)(FilePlayer *, sndCallbackProc, void *))pl_set_loop_cb,
		.getOffset = (float (*)(FilePlayer *))pl_get_offset, .getRate = (float (*)(FilePlayer *))pl_get_rate,
		.setStopOnUnderrun = fp_stop_underrun, .fadeVolume = fp_fade, .setMP3StreamSource = fp_mp3_source };
	*sm = (struct playdate_sound_sample){ .newSampleBuffer = sm_new_buffer, .loadIntoSample = sm_load_into,
		.load = sm_load, .newSampleFromData = sm_from_data, .getData = sm_get_data, .freeSample = sm_free,
		.getLength = sm_length, .decompress = sm_decompress };
	*sp = (struct playdate_sound_sampleplayer){ .newPlayer = sp_new, .freePlayer = sp_free, .setSample = sp_set_sample,
		.play = sp_play, .isPlaying = (int (*)(SamplePlayer *))pl_is_playing, .stop = (void (*)(SamplePlayer *))pl_stop,
		.setVolume = (void (*)(SamplePlayer *, float, float))pl_set_vol,
		.getVolume = (void (*)(SamplePlayer *, float *, float *))pl_get_vol, .getLength = sp_length,
		.setOffset = (void (*)(SamplePlayer *, float))pl_set_offset, .setRate = (void (*)(SamplePlayer *, float))pl_set_rate,
		.setPlayRange = sp_play_range,
		.setFinishCallback = (void (*)(SamplePlayer *, sndCallbackProc, void *))pl_set_finish,
		.setLoopCallback = (void (*)(SamplePlayer *, sndCallbackProc, void *))pl_set_loop_cb,
		.getOffset = (float (*)(SamplePlayer *))pl_get_offset, .getRate = (float (*)(SamplePlayer *))pl_get_rate,
		.setPaused = sp_paused };
	*src = (struct playdate_sound_source){ .setVolume = src_set_vol, .getVolume = src_get_vol,
		.isPlaying = src_playing, .setFinishCallback = src_finish };
	s->getCurrentTime = s_time;
	s->getDefaultChannel = s_default;
	s->addChannel = s_add_channel;
	s->removeChannel = s_remove_channel;
	s->getHeadphoneState = s_headphones;
	s->setOutputsActive = s_outputs;
	s->removeSource = s_remove_source;
	s->getError = s_error;
}
