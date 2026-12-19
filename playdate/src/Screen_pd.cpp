#define GAMESCREEN_DEFINITION
#include "pd_port.h"
#include "Screen.h"

#include "Constants.h"
#include "CustomLevels.h"
#include "Enums.h"
#include "Game.h"
#include "Graphics.h"
#include "Map.h"
#include "Render.h"

void ScreenSettings_default(struct ScreenSettings* _this)
{
    _this->windowDisplay = 0;
    _this->windowWidth = SCREEN_WIDTH_PIXELS;
    _this->windowHeight = SCREEN_HEIGHT_PIXELS;
    _this->fullscreen = true;
    _this->useVsync = true;
    _this->scalingMode = SCALING_INTEGER;
    _this->linearFilter = false;
    _this->badSignal = false;
}

void Screen::init(const struct ScreenSettings* settings)
{
    PD_GfxInit();
    m_renderer = PD_GfxRenderer();
    m_window = PD_GfxWindow();

    windowDisplay = 0;
    windowWidth = SCREEN_WIDTH_PIXELS;
    windowHeight = SCREEN_HEIGHT_PIXELS;
    isWindowed = false;
    scalingMode = SCALING_INTEGER;
    isFiltered = false;
    badSignalEffect = false;
    vsync = settings->useVsync;
}

void Screen::destroy(void)
{
    PD_GfxShutdown();
    m_renderer = NULL;
    m_window = NULL;
}

void Screen::GetSettings(struct ScreenSettings* settings)
{
    settings->windowDisplay = 0;
    settings->windowWidth = windowWidth;
    settings->windowHeight = windowHeight;
    settings->fullscreen = true;
    settings->useVsync = vsync;
    settings->scalingMode = scalingMode;
    settings->linearFilter = isFiltered;
    settings->badSignal = badSignalEffect;
}

void Screen::LoadIcon(void)
{
}

void Screen::ResizeScreen(int x, int y)
{
    (void) x;
    (void) y;
}

void Screen::ResizeToNearestMultiple(void)
{
}

void Screen::GetScreenSize(int* x, int* y)
{
    *x = PD_SCREEN_W;
    *y = PD_SCREEN_H;
}

void Screen::RenderPresent(void)
{
    PD_GfxPresent();
    graphics.clear();
}

void Screen::toggleFullScreen(void)
{
}

void Screen::toggleScalingMode(void)
{
}

void Screen::toggleLinearFilter(void)
{
}

void Screen::toggleVSync(void)
{
}

void Screen::recacheTextures(void)
{
    graphics.backgrounddrawn = false;
    graphics.foregrounddrawn = false;
    graphics.towerbg.tdrawback = true;
    graphics.titlebg.tdrawback = true;

    if (game.gamestate == MAPMODE || game.ingame_titlemode)
    {
        // Redraw the cached gameplay texture, with alpha 0 so nothing jitters on re-entry
        float oldAlpha = graphics.alpha;
        graphics.alpha = 0;
        gamerender();
        graphics.alpha = oldAlpha;
    }

    if (map.custommode)
    {
        cl.generatecustomminimap();
    }
}

bool Screen::isForcedFullscreen(void)
{
    return true;
}
