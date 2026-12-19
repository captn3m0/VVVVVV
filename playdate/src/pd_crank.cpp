#include "pd_port.h"

#include <math.h>

#include "Enums.h"
#include "Game.h"
#include "Graphics.h"
#include "Script.h"

enum StepMode
{
    Step_none,
    Step_title,
    Step_map,
    Step_teleporter
};

static const float step_degrees = 45.0f;
static const float hysteresis_sin = 0.2588f;
static const int max_queue = 8;
static const int flip_frames = 2;
static const int step_frames = 2;
static const int credit_grace = 3;

static bool tracking = false;
static bool upper_half = true;
static float step_accum = 0.0f;
static int step_queue = 0;
static int flip_left = 0;
static int pulse_left = 0;
static int gap_left = 0;
static unsigned pulse_key = 0;
static StepMode pulse_mode = Step_none;
static int credit_hold = 0;

static StepMode current_mode(void)
{
    switch (game.gamestate)
    {
    case TITLEMODE:
        return Step_title;
    case MAPMODE:
        return Step_map;
    case TELEPORTERMODE:
        return Step_teleporter;
    default:
        return Step_none;
    }
}

static bool in_credits(void)
{
    return game.gamestate == GAMECOMPLETE || game.gamestate == GAMECOMPLETE2;
}

// Keys come from titleinput, mapinput and teleporterinput: next is press_right
static unsigned step_key(const StepMode mode, const bool next)
{
    switch (mode)
    {
    case Step_title:
        return (next != graphics.flipmode) ? kButtonDown : kButtonUp;
    case Step_map:
        return next ? kButtonDown : kButtonUp;
    case Step_teleporter:
        return next ? kButtonRight : kButtonLeft;
    default:
        return 0;
    }
}

static void reset_all(void)
{
    tracking = false;
    step_accum = 0.0f;
    step_queue = 0;
    flip_left = 0;
    pulse_left = 0;
    gap_left = 0;
    pulse_key = 0;
    credit_hold = 0;
}

unsigned PD_CrankButtons(void)
{
    unsigned buttons = 0;
    if (flip_left > 0 && game.gamestate == GAMEMODE && !script.running)
    {
        buttons |= kButtonA;
    }
    if (pulse_left > 0 && current_mode() == pulse_mode)
    {
        buttons |= pulse_key;
    }
    if (credit_hold > 0 && in_credits())
    {
        buttons |= kButtonA;
    }
    return buttons;
}

static void on_crossing(const bool up)
{
    if (game.gamestate != GAMEMODE || script.running)
    {
        return;
    }
    // In flip mode the picture is upside down, so game gravity 0 is visibly up
    const int wanted = (up != graphics.flipmode) ? 1 : 0;
    if (game.gravitycontrol != wanted)
    {
        flip_left = flip_frames;
    }
}

void PD_CrankFrame(void)
{
    if (flip_left > 0)
    {
        --flip_left;
    }
    if (pulse_left > 0)
    {
        --pulse_left;
    }
    else if (gap_left > 0)
    {
        --gap_left;
    }

    if (pd->system->isCrankDocked())
    {
        reset_all();
        return;
    }

    const float angle = pd->system->getCrankAngle();
    const float change = pd->system->getCrankChange();
    const float up = cosf(angle * (float) (M_PI / 180.0));

    if (!tracking)
    {
        tracking = true;
        upper_half = up >= 0.0f;
        return;
    }

    if (!upper_half && up > hysteresis_sin)
    {
        upper_half = true;
        on_crossing(true);
    }
    else if (upper_half && up < -hysteresis_sin)
    {
        upper_half = false;
        on_crossing(false);
    }

    const StepMode mode = current_mode();
    if (mode == Step_none)
    {
        step_accum = 0.0f;
        step_queue = 0;
    }
    else
    {
        // A deliberate reversal drops the unfinished part of the old direction
        if ((step_accum > 0.0f && change < -1.0f) || (step_accum < 0.0f && change > 1.0f))
        {
            step_accum = 0.0f;
        }
        step_accum += change;
        while (step_accum >= step_degrees)
        {
            step_accum -= step_degrees;
            step_queue = step_queue < max_queue ? step_queue + 1 : max_queue;
        }
        while (step_accum <= -step_degrees)
        {
            step_accum += step_degrees;
            step_queue = step_queue > -max_queue ? step_queue - 1 : -max_queue;
        }
        if (pulse_left == 0 && gap_left == 0 && step_queue != 0)
        {
            const bool next = step_queue > 0;
            step_queue += next ? -1 : 1;
            pulse_key = step_key(mode, next);
            pulse_mode = mode;
            pulse_left = step_frames;
            gap_left = step_frames;
        }
    }

    if (in_credits() && change > 0.5f)
    {
        credit_hold = credit_grace;
    }
    else if (credit_hold > 0)
    {
        --credit_hold;
    }
}
