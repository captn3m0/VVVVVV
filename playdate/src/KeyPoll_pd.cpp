#define KEY_DEFINITION
#include "pd_port.h"
#include "KeyPoll.h"

#include "Enums.h"
#include "Game.h"

bool PD_TasKeys(std::map<SDL_Keycode, bool>& keymap);

static int inject_back = 0;
static int inject_restart = 0;
static unsigned virtual_buttons = 0;
static bool b_down = false;
static bool b_is_back = false;

// Which indices Input.cpp reads Esc for on the map screen: confirmation and pause pages
static bool b_means_back(void)
{
    if (game.gamestate == TITLEMODE)
    {
        return true;
    }
    if (game.gamestate == MAPMODE)
    {
        const int page = game.menupage;
        return page == 9 || page == 10 || page == 11 || page >= 30;
    }
    return false;
}

void PD_KeyInject(const int which, const int frames)
{
    if (which == 0)
    {
        inject_back = frames;
    }
    else
    {
        inject_restart = frames;
    }
}

void PD_KeyVirtual(const unsigned buttons)
{
    virtual_buttons = buttons;
}

void PD_KeyFrame(void)
{
    if (inject_back > 0)
    {
        --inject_back;
    }
    if (inject_restart > 0)
    {
        --inject_restart;
    }
    PD_CrankFrame();
    PD_SysMenuFrame();
}

static void set_both(
    std::map<SDL_Keycode, bool>& keys,
    std::map<SDL_GamepadButton, bool>& buttons,
    const SDL_Keycode keycode,
    const SDL_GamepadButton button,
    const bool down
) {
    keys[keycode] = down;
    buttons[button] = down;
}

KeyPoll::KeyPoll(void)
{
    xVel = 0;
    yVel = 0;
    sensitivity = 2;

    keybuffer = "";
    imebuffer = "";
    imebuffer_start = 0;
    imebuffer_length = 0;
    leftbutton = 0;
    rightbutton = 0;
    middlebutton = 0;
    mousex = 0;
    mousey = 0;
    resetWindow = false;
    pressedbackspace = false;
    wasFullscreen = 0;

    linealreadyemptykludge = false;

    isActive = true;
}

int inline KeyPoll::getThreshold(void)
{
    return 8000;
}

void KeyPoll::enabletextentry(void)
{
}

void KeyPoll::disabletextentry(void)
{
}

bool KeyPoll::textentry(void)
{
    return false;
}

void KeyPoll::toggleFullscreen(void)
{
}

void KeyPoll::Poll(void)
{
    PDButtons current = (PDButtons) 0;
    PDButtons pushed = (PDButtons) 0;
    PDButtons released = (PDButtons) 0;
    pd->system->getButtonState(&current, &pushed, &released);

    // A tap shorter than one frame still shows up in pushed
    const unsigned held = (unsigned) current | (unsigned) pushed | virtual_buttons | PD_CrankButtons();

    const bool b = (held & kButtonB) != 0;
    if (b && !b_down)
    {
        b_is_back = b_means_back();
    }
    b_down = b;

    const bool back = (b && b_is_back) || inject_back > 0;
    const bool map = b && !b_is_back;
    const bool restart = inject_restart > 0;

    set_both(keymap, buttonmap, SDLK_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT, (held & kButtonLeft) != 0);
    set_both(keymap, buttonmap, SDLK_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, (held & kButtonRight) != 0);
    set_both(keymap, buttonmap, SDLK_UP, SDL_GAMEPAD_BUTTON_DPAD_UP, (held & kButtonUp) != 0);
    set_both(keymap, buttonmap, SDLK_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN, (held & kButtonDown) != 0);
    set_both(keymap, buttonmap, SDLK_Z, SDL_GAMEPAD_BUTTON_SOUTH, (held & kButtonA) != 0);
    set_both(keymap, buttonmap, SDLK_ESCAPE, SDL_GAMEPAD_BUTTON_EAST, back);
    set_both(keymap, buttonmap, SDLK_RETURN, SDL_GAMEPAD_BUTTON_NORTH, map);
    set_both(keymap, buttonmap, SDLK_R, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, restart);
    if (PD_TasKeys(keymap))
    {
        for (auto& button : buttonmap)
        {
            button.second = false;
        }
    }
}

bool KeyPoll::isDown(SDL_Keycode key)
{
    return keymap[key];
}

bool KeyPoll::isDown(std::vector<SDL_GamepadButton> buttons)
{
    for (size_t i = 0; i < buttons.size(); i += 1)
    {
        if (buttonmap[buttons[i]])
        {
            return true;
        }
    }
    return false;
}

bool KeyPoll::isDown(SDL_GamepadButton button)
{
    return buttonmap[button];
}

bool KeyPoll::controllerButtonDown(void)
{
    for (
        SDL_GamepadButton button = SDL_GAMEPAD_BUTTON_SOUTH;
        button < SDL_GAMEPAD_BUTTON_DPAD_UP;
        button = (SDL_GamepadButton) (button + 1)
    ) {
        if (isDown(button))
        {
            return true;
        }
    }
    return false;
}

bool KeyPoll::controllerWantsLeft(bool includeVert)
{
    return buttonmap[SDL_GAMEPAD_BUTTON_DPAD_LEFT]
        || (includeVert && buttonmap[SDL_GAMEPAD_BUTTON_DPAD_UP]);
}

bool KeyPoll::controllerWantsRight(bool includeVert)
{
    return buttonmap[SDL_GAMEPAD_BUTTON_DPAD_RIGHT]
        || (includeVert && buttonmap[SDL_GAMEPAD_BUTTON_DPAD_DOWN]);
}

bool KeyPoll::controllerWantsUp(void)
{
    return buttonmap[SDL_GAMEPAD_BUTTON_DPAD_UP];
}

bool KeyPoll::controllerWantsDown(void)
{
    return buttonmap[SDL_GAMEPAD_BUTTON_DPAD_DOWN];
}
