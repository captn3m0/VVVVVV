#ifndef GFX_GLUE_H
#define GFX_GLUE_H

#ifdef GFX_REAL_SDL
#include <SDL3/SDL.h>
#else
#include "pd_port.h"
bool SDL_GetTextureBlendMode(SDL_Texture* texture, SDL_BlendMode* blendMode);
bool SDL_RenderPresent(SDL_Renderer* renderer);
bool SDL_SetRenderVSync(SDL_Renderer* renderer, int vsync);
bool SDL_SetDefaultTextureScaleMode(SDL_Renderer* renderer, SDL_ScaleMode scale_mode);
#endif

#include <stdint.h>

extern SDL_Renderer* R;

enum
{
    TEX_INDEXED = 0,
    TEX_MASK = 1
};

SDL_Texture* make_static(int w, int h, const uint8_t* rgba, int kind, int flags);
void dump_image(const char* name, SDL_Texture* tex, int tol);
void dump_fact(const char* name, long long value);
void run_cases(void);

#endif
