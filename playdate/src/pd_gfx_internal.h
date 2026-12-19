#ifndef PD_GFX_INTERNAL_H
#define PD_GFX_INTERNAL_H

#include "pd_port.h"

#ifdef __cplusplus
extern "C" {
#endif

enum
{
    PD_KIND_DIRECT,
    PD_KIND_INDEXED,
    PD_KIND_MASK
};

typedef struct PD_Pix
{
    int refs;
    int w;
    int h;
    int rowbytes;
    int maxindex;
    uint8_t* data;
} PD_Pix;

typedef struct PD_Tex
{
    SDL_PixelFormat format;
    int w;
    int h;
    int refcount;
    uint8_t kind;
    uint8_t flags;
    uint8_t blend;
    uint8_t opaque;
    uint8_t cr, cg, cb, ca;
    uint8_t lutok;
    uint8_t modded;
    uint8_t lut_bin;
    uint8_t lut_full;
    uint8_t mgray;
    uint8_t target;
    uint8_t lazy;
    uint8_t lazy_gray;
    uint8_t* g;
    uint8_t* a;
    PD_Pix* pix;
    SDL_Color* pal;
    uint16_t* lut;
    uint16_t* lut2;
    uint8_t* cells;
    uint8_t lut2ok;
    int ncolors;
    uint32_t ver;
    struct PD_Keep* keep;
    uint8_t* ocells;
    uint8_t ocells_done;
} PD_Tex;

// Missing planes: a never-written texture is transparent black, an opaque one has no alpha plane
static inline uint8_t PD_TexGray(const PD_Tex* t, size_t i)
{
    return t->g ? t->g[i] : 0;
}

static inline uint8_t PD_TexAlpha(const PD_Tex* t, size_t i)
{
    return t->a ? t->a[i] : (uint8_t) (t->opaque ? 255 : 0);
}

PD_Tex* PD_GfxWindowTexture(void);
// Texture planes may be deferred or swapped inside the renderer: call this before reading g or a of t (NULL: the window) from outside it
void PD_GfxSettle(PD_Tex* t);
void PD_GfxInvalidate(void);

#ifdef __cplusplus
}
#endif

#endif
