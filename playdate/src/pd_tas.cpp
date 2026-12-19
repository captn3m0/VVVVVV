#include "pd_port.h"

#include <stdlib.h>
#include <string.h>

#include <map>

#include "Entity.h"
#include "Enums.h"
#include "Game.h"
#include "UtilityClass.h"
#include "Vlogging.h"

static const int tas_max_bytes = 512 * 1024;
static const unsigned tas_beat = 300;

static char* tas_text = NULL;
static char* tas_next = NULL;
static SDL_Keycode tas_keys[16];
static int tas_nkeys = 0;
static unsigned tas_mask = 0;
static unsigned tas_run = 0;
static unsigned tas_frame = 0;
static unsigned tas_ticks = 0;
static unsigned tas_period = 34;
static unsigned tas_started = 0;
static bool tas_on = false;

static int seen_state = -1, seen_rx = -1, seen_ry = -1, seen_trinkets = 0, seen_crew = 0, seen_deaths = 0;
static bool seen_complete = false;
static unsigned dump_from = 1, dump_to = 0;
static bool tas_quiet = false;
static unsigned tas_watch = 0;
static const unsigned tas_watch_frames = 1800;

static void tas_dump(const unsigned frame)
{
    for (size_t i = 0; i < obj.entities.size(); ++i)
    {
        const entclass& e = obj.entities[i];
        vlog_info("TAS %u ent %d: type %d rule %d size %d xp %d yp %d vx/1000 %d vy %d ax %d ay %d frame %d/%d state %d life %d harm %d",
            frame, (int) i, (int) e.type, e.rule, e.size, e.xp, e.yp, (int) (e.vx * 1000), (int) (e.vy * 1000), (int) (e.ax * 1000),
            (int) (e.ay * 1000), e.drawframe, e.collisiondrawframe, e.state, e.life, (int) e.harmful);
    }
}

static char* tas_line(void)
{
    while (tas_next != NULL && *tas_next != '\0')
    {
        char* line = tas_next;
        char* end = strchr(line, '\n');
        tas_next = end != NULL ? end + 1 : line + strlen(line);
        if (end != NULL)
        {
            *end = '\0';
        }
        if (line[0] != '#' && line[0] != '\0' && line[0] != '\r')
        {
            return line;
        }
    }
    return NULL;
}

static int crew_count(void)
{
    int n = 0;
    for (int i = 0; i < Game::numcrew; ++i)
    {
        n += game.crewstats[i] ? 1 : 0;
    }
    return n;
}

static void tas_where(const char* what, const unsigned frame)
{
    const int p = obj.getplayer();
    const int x = INBOUNDS_VEC(p, obj.entities) ? obj.entities[p].xp : -1;
    const int y = INBOUNDS_VEC(p, obj.entities) ? obj.entities[p].yp : -1;
    vlog_info("TAS %u %s: gs %d room %d,%d pos %d,%d state %d trinkets %d crew %d deaths %d", frame, what, game.gamestate,
        game.roomx - 100, game.roomy - 100, x, y, game.state, game.trinkets(), crew_count(), game.deathcounts);
}

static void tas_observe(const unsigned frame)
{
    const int trinkets = game.trinkets();
    const int crew = crew_count();
    if (game.gamestate != seen_state)
    {
        seen_state = game.gamestate;
        tas_where("gamestate", frame);
    }
    if (game.roomx != seen_rx || game.roomy != seen_ry)
    {
        seen_rx = game.roomx;
        seen_ry = game.roomy;
        if (!tas_quiet)
        {
            tas_where("room", frame);
        }
    }
    if (trinkets != seen_trinkets)
    {
        seen_trinkets = trinkets;
        tas_where("trinket", frame);
    }
    if (crew != seen_crew)
    {
        seen_crew = crew;
        tas_where("crewmate", frame);
    }
    if (game.deathcounts != seen_deaths)
    {
        seen_deaths = game.deathcounts;
        tas_where("death", frame);
    }
    if (!seen_complete && (game.gamestate == GAMECOMPLETE || game.gamestate == GAMECOMPLETE2))
    {
        seen_complete = true;
        tas_watch = 0;
        vlog_info("TAS %u: game complete after %u ms", frame, pd->system->getCurrentTimeMilliseconds() - tas_started);
    }
    if (frame % tas_beat == 0 && !tas_quiet)
    {
        tas_where("beat", frame);
    }
    if (frame >= dump_from && frame <= dump_to)
    {
        tas_dump(frame);
    }
}

bool PD_TasActive(void)
{
    return tas_on || tas_watch > 0;
}

// Sets exactly the movie's keys for the current frame; false when no movie is playing
bool PD_TasKeys(std::map<SDL_Keycode, bool>& keymap)
{
    if (!tas_on)
    {
        for (; tas_nkeys > 0; --tas_nkeys)
        {
            keymap[tas_keys[tas_nkeys - 1]] = false;
        }
        return false;
    }
    for (std::map<SDL_Keycode, bool>::iterator it = keymap.begin(); it != keymap.end(); ++it)
    {
        it->second = false;
    }
    for (int i = 0; i < tas_nkeys; ++i)
    {
        keymap[tas_keys[i]] = (tas_mask >> i) & 1;
    }
    return true;
}

void PD_TasStep(void)
{
    if (!tas_on)
    {
        if (tas_watch > 0 && --tas_watch > 0)
        {
            tas_observe(tas_frame++);
        }
        return;
    }
    if (tas_frame > 0)
    {
        tas_observe(tas_frame - 1);
    }
    if (tas_run == 0)
    {
        char* line = tas_line();
        char* end = NULL;
        tas_run = line != NULL ? (unsigned) strtoul(line, &end, 10) : 0;
        tas_mask = end != NULL ? (unsigned) strtoul(end, NULL, 16) : 0;
        if (tas_run == 0)
        {
            tas_on = false;
            tas_mask = 0;
            tas_where("movie end", tas_frame);
            vlog_info("TAS: movie ended after %u frames in %u ms", tas_frame, pd->system->getCurrentTimeMilliseconds() - tas_started);
            tas_watch = seen_complete ? 0 : tas_watch_frames;
            pd->system->setAutoLockDisabled(0);
            pd->system->realloc(tas_text, 0);
            tas_text = NULL;
            tas_next = NULL;
            return;
        }
    }
    --tas_run;
    game.framecounter = (int) (tas_ticks + tas_period * tas_frame);
    ++tas_frame;
}

void PD_TasLoad(void)
{
    SDFile* file = pd->file->open("tas.txt", kFileReadData);
    if (file == NULL)
    {
        return;
    }
    pd->file->seek(file, 0, SEEK_END);
    const int size = pd->file->tell(file);
    pd->file->seek(file, 0, SEEK_SET);
    if (size > 0 && size <= tas_max_bytes)
    {
        tas_text = (char*) pd->system->realloc(NULL, (size_t) size + 1);
    }
    if (tas_text == NULL)
    {
        vlog_error("TAS: tas.txt has %d bytes, cannot load it", size);
        pd->file->close(file);
        return;
    }
    const int got = pd->file->read(file, tas_text, (unsigned) size);
    pd->file->close(file);
    tas_text[got > 0 ? got : 0] = '\0';
    tas_next = tas_text;

    // Header lines first; tools/tas_convert.py documents the format
    while (tas_next != NULL && *tas_next != '\0')
    {
        char* line = tas_next;
        while (*line == '#' || *line == '\n' || *line == '\r')
        {
            line += strcspn(line, "\n");
            line += *line == '\n' ? 1 : 0;
        }
        tas_next = line;
        if (strncmp(line, "keys ", 5) == 0)
        {
            char* p = tas_line() + 5;
            char* end = p;
            while (tas_nkeys < 16 && (tas_keys[tas_nkeys] = (SDL_Keycode) strtoul(p, &end, 16), end != p))
            {
                ++tas_nkeys;
                p = end;
            }
        }
        else if (strncmp(line, "ticks ", 6) == 0)
        {
            char* p = tas_line() + 6;
            tas_ticks = (unsigned) strtoul(p, &p, 10);
            tas_period = (unsigned) strtoul(p, NULL, 10);
        }
        else if (strncmp(line, "quiet", 5) == 0)
        {
            tas_line();
            tas_quiet = true;
        }
        else if (strncmp(line, "dump ", 5) == 0)
        {
            char* p = tas_line() + 5;
            dump_from = (unsigned) strtoul(p, &p, 10);
            dump_to = (unsigned) strtoul(p, NULL, 10);
        }
        else
        {
            break;
        }
    }
    if (tas_nkeys == 0)
    {
        vlog_error("TAS: tas.txt has no keys line, not playing it");
        pd->system->realloc(tas_text, 0);
        tas_text = NULL;
        return;
    }
    tas_on = true;
    pd->system->setAutoLockDisabled(1);
    tas_started = pd->system->getCurrentTimeMilliseconds();
    vlog_info("TAS: playing tas.txt, %d bytes, %d keys, seed clock %u + %u per frame", got, tas_nkeys, tas_ticks, tas_period);
    PD_TasStep();
}
