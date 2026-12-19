// Drives musicclass (Music.cpp built with VVV_PLAYDATE) against the playghost sound stubs.
#include "pd_port.h"

#include "Game.h"
#include "Graphics.h"
#include "Map.h"
#include "Music.h"
#include "Script.h"
#include "Vlogging.h"
#include "pd_music.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Game globals the music logic reads; storage only, the constructors never run
alignas(16) char game_storage[sizeof(Game)] __asm__("game");
alignas(16) char graphics_storage[sizeof(Graphics)] __asm__("graphics");
alignas(16) char map_storage[sizeof(mapclass)] __asm__("map");
alignas(16) char script_storage[sizeof(scriptclass)] __asm__("script");

musicclass music;

binaryBlob::binaryBlob(void) {}
int Game::get_timestep(void) { return 34; }
void vlog_error(const char* text, ...) { (void) text; }
void vlog_info(const char* text, ...) { (void) text; }
unsigned pd_test_flags = 0;
void PD_Breathe(void) {}
size_t SDL_strlcpy(char* dst, const char* src, size_t maxlen)
{
    size_t n = strlen(src);
    if (maxlen > 0)
    {
        size_t c = n >= maxlen ? maxlen - 1 : n;
        memcpy(dst, src, c);
        dst[c] = '\0';
    }
    return n;
}

PlaydateAPI* pd;

static int failed;
static int step;
static int wait_frames;
static int offset_before;

static void logf(const char* fmt, ...)
{
    char buf[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    pd->system->logToConsole("[test] %s", buf);
}

#define CHECK(cond) \
    do \
    { \
        if (!(cond)) \
        { \
            failed++; \
            logf("FAIL line %d: %s", __LINE__, #cond); \
        } \
    } while (0)

static int base(void)
{
    return music.mmmmmm ? music.num_mmmmmm_tracks : 0;
}

static float music_offset(void)
{
    return pd->sound->fileplayer->getOffset(pdm_music().player);
}

static void run_step(void)
{
    switch (step++)
    {
    case 0:
        logf("STEP init");
        music.init();
        if (pdm_exists("mmmmmm/0.pda"))
        {
            CHECK(music.mmmmmm && !music.usingmmmmmm);
            CHECK(music.num_pppppp_tracks == 16 && music.num_mmmmmm_tracks == 16);
            CHECK(strcmp(music.getid(16), "0levelcomplete") == 0 && strcmp(music.getid(31), "predestinedfatefinallevel") == 0);
            CHECK(music.getid(32) == NULL);
            music.usingmmmmmm = true;
            CHECK(music.play(3));
            CHECK(music.halted() && music.currentsong == 3);
            music.usingmmmmmm = false;
            music.currentsong = -1;
            music.safeToProcessMusic = false;
        }
        else
        {
            CHECK(!music.mmmmmm);
            CHECK(music.num_pppppp_tracks == 16 && music.num_mmmmmm_tracks == 0);
            CHECK(music.getid(16) == NULL);
        }
        CHECK(strcmp(music.getid(0), "0levelcomplete") == 0);
        CHECK(strcmp(music.getid(7), "7gamecomplete") == 0);
        CHECK(strcmp(music.getid(15), "predestinedfatefinallevel") == 0);
        CHECK(strcmp(music.getsoundid(0), "jump") == 0);
        CHECK(strcmp(music.getsoundid(27), "rescue") == 0);
        CHECK(music.getsoundid(28) == NULL);
        CHECK(music.idexists("5intermission") && !music.idexists("nosuchtrack"));
        CHECK(music.soundidexists("souleyeminijingle"));
        CHECK(!music.isextra(3) && !music.soundisextra(3));
        CHECK(music.halted());
        CHECK(!music.playef(28));
        wait_frames = 3;
        break;
    case 1:
        logf("STEP play4");
        CHECK(music.play(4));
        CHECK(!music.halted() && music.currentsong == 4 + base());
        wait_frames = 100;
        break;
    case 2:
        logf("STEP fadedone4");
        CHECK(music.controlVolume == 128);
        CHECK(pdm_music().pushed == 1.0f);
        music.niceplay(1);
        CHECK(music.nicefade && music.nicechange == 1);
        wait_frames = 70;
        break;
    case 3:
        logf("STEP nicechanged");
        CHECK(music.currentsong == 1 + base());
        CHECK(!music.halted());
        wait_frames = 100;
        break;
    case 4:
        logf("STEP pause");
        offset_before = (int) (music_offset() * 1000);
        music.pause();
        CHECK(music.halted());
        wait_frames = 10;
        break;
    case 5:
        logf("STEP resumefade");
        CHECK(music.halted());
        music.resumefade(0);
        CHECK(!music.halted());
        CHECK(music.m_doFadeInVol);
        wait_frames = 5;
        break;
    case 6:
        logf("STEP resumed");
        CHECK((int) (music_offset() * 1000) >= offset_before);
        music.haltdasmusik();
        CHECK(music.halted() && music.currentsong == -1 && music.haltedsong == 1 + base());
        music.resume();
        CHECK(!music.halted() && music.currentsong == 1 + base());
        wait_frames = 3;
        break;
    case 7:
        logf("STEP play0");
        CHECK(music.play(0));
        CHECK(!music.halted() && music.controlVolume == 128);
        wait_frames = 60;
        break;
    case 8:
        logf("STEP ended0");
        CHECK(!music.halted());
        CHECK(music.currentsong == 0 + base());
        music.pause();
        CHECK(music.halted());
        music.resume();
        CHECK(!music.halted());
        wait_frames = 3;
        break;
    case 9:
        logf("STEP effects9");
        for (int i = 0; i < 9; i++)
        {
            CHECK(music.playef(0));
        }
        CHECK(music.playefid("coin"));
        CHECK(!music.playefid("nosuchsound"));
        wait_frames = 3;
        break;
    case 10:
        logf("STEP pauseef");
        music.pauseef();
        wait_frames = 45;
        break;
    case 11:
        logf("STEP resumeef");
        music.resumeef();
        wait_frames = 45;
        break;
    case 12:
        logf("STEP effectspaused");
        CHECK(music.playef(1));
        CHECK(music.playef(2));
        music.pauseef();
        CHECK(music.playef(3));
        wait_frames = 5;
        break;
    case 13:
        logf("STEP resumeef2");
        music.resumeef();
        wait_frames = 45;
        break;
    case 14:
        logf("STEP loops");
        CHECK(music.play(3));
        wait_frames = 3;
        break;
    case 15:
        logf("STEP loop5");
        CHECK(music.play(5));
        wait_frames = 3;
        break;
    case 16:
        logf("STEP loop2");
        CHECK(music.play(2));
        wait_frames = 3;
        break;
    case 17:
        logf("STEP destroy");
        music.destroy();
        CHECK(music.halted());
        CHECK(music.getid(0) == NULL && music.getsoundid(0) == NULL);
        wait_frames = 2;
        break;
    case 18:
        logf("STEP reinit");
        music.init();
        CHECK(strcmp(music.getid(15), "predestinedfatefinallevel") == 0);
        music.currentsong = -1;
        CHECK(music.play(6));
        CHECK(!music.halted());
        CHECK(music.playef(0));
        wait_frames = 3;
        break;
    case 19:
        logf("STEP destroy2");
        music.destroy();
        wait_frames = 2;
        break;
    default:
        logf("DONE failed=%d", failed);
        step = 1000;
        break;
    }
}

static int update(void* ud)
{
    (void) ud;
    music.processmusic();
    music.updatemutestate();
    if (wait_frames > 0)
    {
        wait_frames--;
    }
    else if (step < 1000)
    {
        run_step();
    }
    return 0;
}

extern "C" int eventHandler(PlaydateAPI* playdate, PDSystemEvent event, uint32_t arg)
{
    (void) arg;
    if (event == kEventInit)
    {
        pd = playdate;
        reinterpret_cast<Game*>(game_storage)->muted = false;
        reinterpret_cast<Game*>(game_storage)->musicmuted = false;
        music.user_music_volume = USER_VOLUME_MAX;
        music.user_sound_volume = USER_VOLUME_MAX;
        playdate->system->setUpdateCallback(update, NULL);
    }
    return 0;
}
