// The level editor needs a keyboard and a mouse and nothing on a Playdate leads to it: these stand in for the 66 KB of Editor.cpp
#include "Editor.h"

#include <SDL3/SDL.h>

editorclass::editorclass(void)
{
    reset();
}

void editorclass::reset(void)
{
    state = EditorState_DRAW;
    substate = EditorSubState_MAIN;
    levx = 0;
    levy = 0;
    keydelay = 0;
    roomnamehide = 0;
    note_timer = 0;
    old_note_timer = 0;
    return_message_timer = 0;
    old_return_message_timer = 0;
    settingskey = false;
    ghosts.clear();
    loaded_filepath = "";
    filename = "";
    SDL_zeroa(kludgewarpdir);
}

void editorclass::show_note(const char* text)
{
    (void) text;
}

void editorrender(void)
{
}

void editorrenderfixed(void)
{
}

void editorlogic(void)
{
}

void editorinput(void)
{
}
