#include <stdio.h>
#include "hostpd.h"

static struct playdate_sys sys;
static struct playdate_file file;
static struct playdate_graphics gfx;
static struct playdate_video video;
static struct playdate_videostream videostream;
static struct playdate_tilemap tilemap;
static struct playdate_sprite sprite;
static struct playdate_display display;
static struct playdate_sound sound;
static struct playdate_sound_channel s_channel;
static struct playdate_sound_fileplayer s_fileplayer;
static struct playdate_sound_sample s_sample;
static struct playdate_sound_sampleplayer s_sampleplayer;
static struct playdate_sound_synth s_synth;
static struct playdate_sound_sequence s_sequence;
static struct playdate_sound_effect s_effect;
static struct playdate_sound_effect_twopolefilter s_twopole;
static struct playdate_sound_effect_onepolefilter s_onepole;
static struct playdate_sound_effect_bitcrusher s_bitcrusher;
static struct playdate_sound_effect_ringmodulator s_ringmod;
static struct playdate_sound_effect_delayline s_delayline;
static struct playdate_sound_effect_overdrive s_overdrive;
static struct playdate_sound_lfo s_lfo;
static struct playdate_sound_envelope s_envelope;
static struct playdate_sound_source s_source;
static struct playdate_control_signal s_controlsignal;
static struct playdate_sound_track s_track;
static struct playdate_sound_instrument s_instrument;
static struct playdate_sound_signal s_signal;
static struct playdate_lua lua;
static struct playdate_json json;
static struct playdate_scoreboards scoreboards;
static struct playdate_network network;
static struct playdate_http http;
static struct playdate_tcp tcp;

HP hp;

void hp_unimpl(const char *structname, const char *name)
{
	fflush(stdout);
	fprintf(stderr, "hostpd: unimplemented %s->%s\n", structname, name);
}

#include "stubs_gen.h"

void hp_api_build(void)
{
	hp_sys_setup(&sys, &display);
	hp_file_setup(&file);
	hp_gfx_setup(&gfx);
	hp_sound_setup(&sound, &s_channel, &s_fileplayer, &s_sample, &s_sampleplayer, &s_source);
	hp_fill_sys(&sys);
	hp_fill_file(&file);
	hp_fill_display(&display);
	hp_fill_video(&video);
	hp_fill_videostream(&videostream);
	hp_fill_tilemap(&tilemap);
	gfx.video = &video;
	gfx.tilemap = &tilemap;
	gfx.videostream = &videostream;
	hp_fill_graphics(&gfx);
	hp_fill_sprite(&sprite);
	hp_fill_sound_channel(&s_channel);
	hp_fill_sound_fileplayer(&s_fileplayer);
	hp_fill_sound_sample(&s_sample);
	hp_fill_sound_sampleplayer(&s_sampleplayer);
	hp_fill_sound_synth(&s_synth);
	hp_fill_sound_sequence(&s_sequence);
	hp_fill_sound_effect_twopolefilter(&s_twopole);
	hp_fill_sound_effect_onepolefilter(&s_onepole);
	hp_fill_sound_effect_bitcrusher(&s_bitcrusher);
	hp_fill_sound_effect_ringmodulator(&s_ringmod);
	hp_fill_sound_effect_delayline(&s_delayline);
	hp_fill_sound_effect_overdrive(&s_overdrive);
	s_effect.twopolefilter = &s_twopole;
	s_effect.onepolefilter = &s_onepole;
	s_effect.bitcrusher = &s_bitcrusher;
	s_effect.ringmodulator = &s_ringmod;
	s_effect.delayline = &s_delayline;
	s_effect.overdrive = &s_overdrive;
	hp_fill_sound_effect(&s_effect);
	hp_fill_sound_lfo(&s_lfo);
	hp_fill_sound_envelope(&s_envelope);
	hp_fill_sound_source(&s_source);
	hp_fill_control_signal(&s_controlsignal);
	hp_fill_sound_track(&s_track);
	hp_fill_sound_instrument(&s_instrument);
	hp_fill_sound_signal(&s_signal);
	sound.channel = &s_channel;
	sound.fileplayer = &s_fileplayer;
	sound.sample = &s_sample;
	sound.sampleplayer = &s_sampleplayer;
	sound.synth = &s_synth;
	sound.sequence = &s_sequence;
	sound.effect = &s_effect;
	sound.lfo = &s_lfo;
	sound.envelope = &s_envelope;
	sound.source = &s_source;
	sound.controlsignal = &s_controlsignal;
	sound.track = &s_track;
	sound.instrument = &s_instrument;
	sound.signal = &s_signal;
	hp_fill_sound(&sound);
	hp_fill_lua(&lua);
	hp_fill_json(&json);
	hp_fill_scoreboards(&scoreboards);
	hp_fill_http(&http);
	hp_fill_tcp(&tcp);
	network.http = &http;
	network.tcp = &tcp;
	hp_fill_network(&network);
	hp.api = (PlaydateAPI){ .system = &sys, .file = &file, .graphics = &gfx, .sprite = &sprite, .display = &display,
		.sound = &sound, .lua = &lua, .json = &json, .scoreboards = &scoreboards, .network = &network };
}
