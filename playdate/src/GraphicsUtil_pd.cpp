#include <SDL3/SDL.h>
#include <stddef.h>

#include "GraphicsUtil.h"
#include "UtilityClass.h"
#include "Vlogging.h"

SDL_Surface* PD_SurfaceView(SDL_Surface* parent, int x, int y, int w, int h);

void setRect(SDL_Rect& _r, int x, int y, int w, int h)
{
    _r.x = x;
    _r.y = y;
    _r.w = w;
    _r.h = h;
}

void setRect(SDL_FRect& _r, int x, int y, int w, int h)
{
    _r.x = x;
    _r.y = y;
    _r.w = w;
    _r.h = h;
}

SDL_Surface* GetSubSurface(SDL_Surface* metaSurface, int x, int y, int width, int height)
{
    if (metaSurface == NULL)
    {
        return NULL;
    }

    // Strict sub-rectangles become read-only views; whole-surface requests are real copies
    const bool inside = x >= 0 && y >= 0 && width > 0 && height > 0
        && x + width <= metaSurface->w && y + height <= metaSurface->h;
    const bool whole = width == metaSurface->w && height == metaSurface->h;
    if (inside && !whole)
    {
        return PD_SurfaceView(metaSurface, x, y, width, height);
    }

    SDL_Rect area;
    setRect(area, x, y, width, height);

    SDL_Surface* retval = SDL_CreateSurface(width, height, metaSurface->format);
    if (retval == NULL)
    {
        return NULL;
    }

    SDL_BlendMode blend_mode;
    SDL_GetSurfaceBlendMode(metaSurface, &blend_mode);
    SDL_SetSurfaceBlendMode(retval, blend_mode);

    SDL_BlitSurface(metaSurface, &area, retval, 0);

    return retval;
}

void DrawPixel(SDL_Surface* surface, const int x, const int y, const SDL_Color color)
{
    const SDL_Point point = {x, y};
    const SDL_Rect rect = {0, 0, surface->w, surface->h};
    if (!SDL_PointInRect(&point, &rect))
    {
        WHINE_ONCE_ARGS((
            "Pixel draw is not inbounds: "
            "Attempted to draw to %i,%i in %ix%i surface",
            x, y, surface->w, surface->h
        ));
        SDL_assert(0 && "Pixel draw is not inbounds!");
        return;
    }

    SDL_WriteSurfacePixel(surface, x, y, color.r, color.g, color.b, color.a);
}

SDL_Color ReadPixel(SDL_Surface* surface, const int x, const int y)
{
    SDL_Color color = {0, 0, 0, 0};
    const SDL_Point point = {x, y};
    const SDL_Rect rect = {0, 0, surface->w, surface->h};
    if (!SDL_PointInRect(&point, &rect))
    {
        WHINE_ONCE_ARGS((
            "Pixel read is not inbounds: "
            "Attempted to read %i,%i in %ix%i surface",
            x, y, surface->w, surface->h
        ));
        SDL_assert(0 && "Pixel read is not inbounds!");
        return color;
    }

    SDL_ReadSurfacePixel(surface, x, y, &color.r, &color.g, &color.b, &color.a);

    return color;
}

void UpdateFilter(void)
{
}

void ApplyFilter(SDL_Surface** src, SDL_Surface** dest)
{
    (void) src;
    (void) dest;
}

bool TakeScreenshot(SDL_Surface** surface)
{
    (void) surface;
    return false;
}

bool UpscaleScreenshot2x(SDL_Surface* src, SDL_Surface** dest)
{
    (void) src;
    (void) dest;
    return false;
}
