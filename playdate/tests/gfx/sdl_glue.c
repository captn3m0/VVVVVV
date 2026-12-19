#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glue.h"

SDL_Renderer* R;
static FILE* out;

SDL_Texture* make_static(int w, int h, const uint8_t* rgba, int kind, int flags)
{
    (void) kind;
    (void) flags;
    SDL_Surface* s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, (void*) rgba, w * 4);
    SDL_Texture* t = SDL_CreateTextureFromSurface(R, s);
    SDL_DestroySurface(s);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
    return t;
}

static void rec_head(char type, int tol, const char* name)
{
    uint16_t n = (uint16_t) strlen(name);
    fputc(type, out);
    fputc(tol, out);
    fwrite(&n, 2, 1, out);
    fwrite(name, 1, n, out);
}

void dump_image(const char* name, SDL_Texture* tex, int tol)
{
    SDL_Texture* prev = SDL_GetRenderTarget(R);
    SDL_SetRenderTarget(R, tex);
    SDL_Surface* s = SDL_RenderReadPixels(R, NULL);
    SDL_Surface* c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
    int32_t wh[2] = {c->w, c->h};
    rec_head('I', tol, name);
    fwrite(wh, 4, 2, out);
    for (int y = 0; y < c->h; y++)
    {
        fwrite((char*) c->pixels + y * c->pitch, 4, (size_t) c->w, out);
    }
    SDL_DestroySurface(s);
    SDL_DestroySurface(c);
    SDL_SetRenderTarget(R, prev);
}

void dump_fact(const char* name, long long value)
{
    rec_head('F', 0, name);
    fwrite(&value, 8, 1, out);
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        return 2;
    }
    out = fopen(argv[1], "wb");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* w = SDL_CreateWindow("gfx", 320, 240, 0);
    R = SDL_CreateRenderer(w, "software");
    SDL_SetDefaultTextureScaleMode(R, SDL_SCALEMODE_NEAREST);
    run_cases();
    fclose(out);
    SDL_Quit();
    return 0;
}
