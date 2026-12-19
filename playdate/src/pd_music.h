#ifndef PD_MUSIC_H
#define PD_MUSIC_H

// Playdate playback backend for Music.cpp: one FilePlayer for music, eight SamplePlayers for effects.

#include "pd_port.h"
#include "Vlogging.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PDM_MAX_VOLUME 128
#define PDM_VOICES 8
#define PDM_MAX_LOOPS 32
// 2s of ADPCM is under 90KB and rides out flash stalls and long game ticks without a stutter
#define PDM_BUFFER_SECONDS 2.0f

struct PdmLoop
{
    int index;
    float start;
    float end;
};

struct PdmLoops
{
    PdmLoop e[PDM_MAX_LOOPS];
    int n;
};

struct PdmMusic
{
    FilePlayer* player;
    bool started;
    bool paused;
    bool ranged;
    bool pushed_valid;
    volatile bool finished;
    int repeat;
    float volume;
    float pushed;
    float resume_at;
};

struct PdmVoices
{
    SamplePlayer* v[PDM_VOICES];
    unsigned paused_mask;
    float volume;
};

inline PdmMusic& pdm_music(void)
{
    static PdmMusic m;
    return m;
}

inline PdmVoices& pdm_voices(void)
{
    static PdmVoices s;
    return s;
}

inline float pdm_volume(int v)
{
    float f = (float) v / PDM_MAX_VOLUME;
    return f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
}

inline bool pdm_exists(const char* path)
{
    FileStat st;
    if (pd_test_flags & PD_TEST_TRACE)
    {
        vlog_info("stat %s", path);
    }
    return pd->file->stat(path, &st) == 0;
}

// Lines of "<index> <start_seconds> <end_seconds>"; '#' starts a comment.
inline void pdm_load_loops(PdmLoops& loops, const char* path)
{
    char text[1024];
    int len;
    char* line;
    SDFile* f;

    loops.n = 0;
    f = pd->file->open(path, kFileRead);
    if (f == NULL)
    {
        return;
    }
    len = pd->file->read(f, text, sizeof(text) - 1);
    pd->file->close(f);
    if (len <= 0)
    {
        return;
    }
    text[len] = '\0';

    for (line = text; *line != '\0' && loops.n < PDM_MAX_LOOPS;)
    {
        char* next = strchr(line, '\n');
        char* p;
        char* q;
        long index;
        double start;
        double end;

        if (next != NULL)
        {
            *next++ = '\0';
        }
        else
        {
            next = line + strlen(line);
        }
        index = strtol(line, &p, 10);
        start = strtod(p, &q);
        if (p != line && q != p)
        {
            end = strtod(q, &p);
            if (p == q)
            {
                end = 0.0;
            }
            loops.e[loops.n].index = (int) index;
            loops.e[loops.n].start = (float) start;
            loops.e[loops.n].end = (float) end;
            loops.n++;
        }
        line = next;
    }
}

class MusicTrack
{
public:
    MusicTrack(const char* dir, int index, const char* _id, const PdmLoops& loops)
    {
        char file[64];

        memset(this, 0, sizeof(*this));
        snprintf(id, sizeof(id), "%s", _id);
        snprintf(path, sizeof(path), "%s/%d", dir, index);
        snprintf(file, sizeof(file), "%s.pda", path);
        valid = pdm_exists(file);
        for (int i = 0; i < loops.n; i++)
        {
            if (loops.e[i].index == index)
            {
                loopstart = loops.e[i].start;
                loopend = loops.e[i].end;
                hasloop = true;
            }
        }
    }

    void Dispose(void)
    {
    }

    static void Init(void)
    {
        if (!(pd_test_flags & (PD_TEST_NOAUDIO | PD_TEST_LAZYAUDIO)))
        {
            Create();
        }
    }

    static void Create(void)
    {
        PdmMusic& m = pdm_music();
        if (m.player != NULL || (pd_test_flags & PD_TEST_NOAUDIO))
        {
            return;
        }
        vlog_info("Playdate: creating the music player");
        m.player = pd->sound->fileplayer->newPlayer();
        if (m.player != NULL)
        {
            pd->sound->fileplayer->setStopOnUnderrun(m.player, 0);
            pd->sound->fileplayer->setFinishCallback(m.player, &MusicTrack::onFinish, NULL);
        }
        m.started = false;
        m.paused = false;
        m.ranged = false;
    }

    static void Destroy(void)
    {
        PdmMusic& m = pdm_music();
        if (m.player != NULL)
        {
            pd->sound->fileplayer->stop(m.player);
            pd->sound->fileplayer->freePlayer(m.player);
            m.player = NULL;
        }
        m.started = false;
        m.paused = false;
        m.ranged = false;
        m.pushed_valid = false;
    }

    bool Play(bool loop)
    {
        PdmMusic& m = pdm_music();
        const struct playdate_sound_fileplayer* fp = pd->sound->fileplayer;
        float length;

        if (!valid)
        {
            return false;
        }
        Create();
        if (m.player == NULL)
        {
            return false;
        }

        Halt();
        vlog_info("Starting music \"%s\"...", path);
        if (!fp->loadIntoPlayer(m.player, path))
        {
            return false;
        }
        fp->setBufferLength(m.player, PDM_BUFFER_SECONDS);
        fp->setOffset(m.player, 0.0f);
        length = fp->getLength(m.player);
        if (loop && hasloop)
        {
            fp->setLoopRange(m.player, loopstart, loopend > loopstart ? loopend : length);
            m.ranged = true;
        }
        else if (m.ranged)
        {
            fp->setLoopRange(m.player, 0.0f, length);
            m.ranged = false;
        }

        m.finished = false;
        m.repeat = loop ? 0 : 1;
        // The logic sets the real volume right after Play; start silent so nothing leaks in between
        fp->setVolume(m.player, 0.0f, 0.0f);
        m.pushed = 0.0f;
        m.pushed_valid = true;
        if (!fp->play(m.player, m.repeat))
        {
            return false;
        }
        vlog_info("Music \"%s\" started", path);
        m.started = true;
        m.paused = false;
        return true;
    }

    static void Halt(void)
    {
        PdmMusic& m = pdm_music();
        if (m.started)
        {
            pd->sound->fileplayer->stop(m.player);
            m.started = false;
            m.paused = true;
        }
    }

    static bool IsHalted(void)
    {
        return !pdm_music().started;
    }

    static void Pause(void)
    {
        PdmMusic& m = pdm_music();
        if (m.started && !m.paused)
        {
            m.resume_at = pd->sound->fileplayer->getOffset(m.player);
            pd->sound->fileplayer->pause(m.player);
            m.paused = true;
        }
    }

    static bool IsPaused(void)
    {
        return pdm_music().paused || IsHalted();
    }

    static void Resume(void)
    {
        PdmMusic& m = pdm_music();
        const struct playdate_sound_fileplayer* fp = pd->sound->fileplayer;
        if (m.started && m.paused)
        {
            m.paused = false;
            if (!m.finished)
            {
                fp->play(m.player, m.repeat);
                if (fp->getOffset(m.player) + 0.25f < m.resume_at)
                {
                    fp->setOffset(m.player, m.resume_at);
                }
            }
        }
    }

    static void SetVolume(int controlVolume)
    {
        PdmMusic& m = pdm_music();
        m.volume = pdm_volume(controlVolume);
        if (m.started && (!m.pushed_valid || m.pushed != m.volume))
        {
            pd->sound->fileplayer->setVolume(m.player, m.volume, m.volume);
            m.pushed = m.volume;
            m.pushed_valid = true;
        }
    }

    char id[48];
    char path[40];
    bool loose_extra;
    bool valid;
    bool hasloop;
    float loopstart;
    float loopend;

private:
    static void onFinish(SoundSource* source, void* userdata)
    {
        (void) source;
        (void) userdata;
        pdm_music().finished = true;
    }
};

class SoundTrack
{
public:
    SoundTrack(const char* _id, bool _extra)
    {
        char file[64];

        memset(this, 0, sizeof(*this));
        snprintf(id, sizeof(id), "%s", _id);
        extra = _extra;
        snprintf(file, sizeof(file), "sounds/%s", id);
        if (!(pd_test_flags & PD_TEST_NOAUDIO))
        {
            PD_Breathe();
            vlog_info("Loading sound \"%s\"...", file);
            sample = pd->sound->sample->load(file);
        }
        valid = sample != NULL;
    }

    void Dispose(void)
    {
        if (sample != NULL)
        {
            pd->sound->sample->freeSample(sample);
            sample = NULL;
        }
        valid = false;
    }

    void Play(void)
    {
        PdmVoices& s = pdm_voices();
        const struct playdate_sound_sampleplayer* sp = pd->sound->sampleplayer;

        if (!valid)
        {
            return;
        }
        Create();
        for (int i = 0; i < PDM_VOICES; i++)
        {
            if (s.v[i] != NULL && !(s.paused_mask & (1u << i)) && !sp->isPlaying(s.v[i]))
            {
                sp->setSample(s.v[i], sample);
                sp->setVolume(s.v[i], s.volume, s.volume);
                sp->play(s.v[i], 1, 1.0f);
                return;
            }
        }
    }

    static void Init(void)
    {
        if (!(pd_test_flags & (PD_TEST_NOAUDIO | PD_TEST_LAZYAUDIO)))
        {
            Create();
        }
        pdm_voices().paused_mask = 0;
    }

    static void Create(void)
    {
        PdmVoices& s = pdm_voices();
        if (s.v[0] != NULL || (pd_test_flags & PD_TEST_NOAUDIO))
        {
            return;
        }
        vlog_info("Playdate: creating %d sound players", PDM_VOICES);
        for (int i = 0; i < PDM_VOICES; i++)
        {
            s.v[i] = pd->sound->sampleplayer->newPlayer();
        }
    }

    static void Pause(void)
    {
        PdmVoices& s = pdm_voices();
        for (int i = 0; i < PDM_VOICES; i++)
        {
            if (s.v[i] != NULL && !(s.paused_mask & (1u << i)) && pd->sound->sampleplayer->isPlaying(s.v[i]))
            {
                pd->sound->sampleplayer->setPaused(s.v[i], 1);
                s.paused_mask |= 1u << i;
            }
        }
    }

    static void Resume(void)
    {
        PdmVoices& s = pdm_voices();
        for (int i = 0; i < PDM_VOICES; i++)
        {
            if (s.paused_mask & (1u << i))
            {
                pd->sound->sampleplayer->setPaused(s.v[i], 0);
            }
        }
        s.paused_mask = 0;
    }

    static void Destroy(void)
    {
        PdmVoices& s = pdm_voices();
        for (int i = 0; i < PDM_VOICES; i++)
        {
            if (s.v[i] != NULL)
            {
                pd->sound->sampleplayer->stop(s.v[i]);
                pd->sound->sampleplayer->freePlayer(s.v[i]);
                s.v[i] = NULL;
            }
        }
        s.paused_mask = 0;
    }

    static void SetVolume(int soundVolume)
    {
        PdmVoices& s = pdm_voices();
        float v = pdm_volume(soundVolume);
        if (v == s.volume)
        {
            return;
        }
        s.volume = v;
        for (int i = 0; i < PDM_VOICES; i++)
        {
            if (s.v[i] != NULL)
            {
                pd->sound->sampleplayer->setVolume(s.v[i], v, v);
            }
        }
    }

    AudioSample* sample;
    char id[32];
    bool extra;
    bool valid;
};

#endif
