#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "fake_pd.h"
#include "glue.h"
#include "pd_gfx_internal.h"

static double now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double) ts.tv_sec * 1e6 + (double) ts.tv_nsec / 1e3;
}

static uint32_t rs = 7;

static unsigned rnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

static SDL_Texture* target(int w, int h)
{
    return SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
}

static void report(const char* name, double total_us, int iters, int ops)
{
    printf("%-46s %9.2f us/iter  (%d ops, %7.1f ns/op)\n", name, total_us / iters, ops, total_us * 1000.0 / iters / ops);
}

#define TIME(name, iters, ops, ...)               \
    do                                             \
    {                                              \
        for (int w_ = 0; w_ < 3; w_++)             \
        {                                          \
            __VA_ARGS__;                           \
        }                                          \
        double t0_ = now_us();                     \
        for (int i_ = 0; i_ < (iters); i_++)       \
        {                                          \
            __VA_ARGS__;                           \
        }                                          \
        report(name, now_us() - t0_, iters, ops);  \
    } while (0)

static SDL_Texture* make_atlas(int w, int h, int kind, int density)
{
    uint8_t* px = (uint8_t*) malloc((size_t) w * (size_t) h * 4);
    for (int i = 0; i < w * h; i++)
    {
        int bx = (i % w) / 4;
        int by = (i / w) / 4;
        unsigned hsh = (unsigned) ((unsigned) bx * 73856093u ^ (unsigned) by * 19349663u) % 100u;
        int on = (int) hsh < density;
        uint8_t c = (uint8_t) (hsh % 6 * 40);
        px[i * 4] = c;
        px[i * 4 + 1] = (uint8_t) (255 - c);
        px[i * 4 + 2] = 90;
        px[i * 4 + 3] = on ? 255 : 0;
    }
    SDL_Texture* t = make_static(w, h, px, kind, 0);
    free(px);
    return t;
}

int run_bench(void)
{
    SDL_Texture* screen = target(320, 240);
    SDL_Texture* cache = target(320, 240);
    SDL_Texture* keyed = target(320, 240);
    SDL_Texture* scatter = target(320, 240);
    SDL_Texture* scr_a = target(336, 336);
    SDL_Texture* scr_b = target(336, 336);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_SetRenderTarget(R, cache);
    SDL_SetRenderDrawColor(R, 40, 40, 40, 255);
    SDL_RenderClear(R);
    SDL_SetRenderTarget(R, keyed);
    SDL_SetRenderDrawColor(R, 0, 0, 0, 0);
    SDL_RenderClear(R);
    SDL_SetRenderDrawColor(R, 200, 200, 200, 255);
    for (int i = 0; i < 300; i++)
    {
        SDL_FRect r = {(float) (rnd() % 40 * 8), (float) (rnd() % 30 * 8), 8, 8};
        SDL_RenderFillRect(R, &r);
    }
    SDL_SetRenderTarget(R, scatter);
    SDL_SetRenderDrawColor(R, 0, 0, 0, 0);
    SDL_RenderClear(R);
    SDL_SetRenderDrawColor(R, 200, 200, 200, 255);
    for (int i = 0; i < 8000; i++)
    {
        SDL_RenderPoint(R, (float) (rnd() % 320), (float) (rnd() % 240));
    }
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(R, 90, 90, 90, 100);
    for (int i = 0; i < 2000; i++)
    {
        SDL_RenderPoint(R, (float) (rnd() % 320), (float) (rnd() % 240));
    }
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_SetRenderTarget(R, scr_a);
    SDL_SetRenderDrawColor(R, 90, 90, 90, 255);
    SDL_RenderClear(R);
    SDL_SetRenderTarget(R, screen);
    SDL_SetTextureBlendMode(cache, SDL_BLENDMODE_BLEND);

    TIME("clear 320x240 (opaque, flag set)", 400, 1, SDL_RenderClear(R));
    SDL_SetRenderDrawColor(R, 0, 0, 0, 0);
    TIME("clear 320x240 (transparent)", 400, 1, SDL_RenderClear(R));
    SDL_SetRenderDrawColor(R, 0, 0, 0, 255);
    SDL_RenderClear(R);
    TIME("copy 320x240 opaque src, BLEND (memcpy)", 400, 1, SDL_RenderTexture(R, cache, NULL, NULL));
    SDL_SetTextureBlendMode(keyed, SDL_BLENDMODE_BLEND);
    TIME("copy 320x240 keyed, 12% opaque in 8x8 blocks", 400, 1, SDL_RenderTexture(R, keyed, NULL, NULL));
    SDL_SetTextureBlendMode(scatter, SDL_BLENDMODE_BLEND);
    TIME("copy 320x240 keyed, 10% scattered + 3% partial", 400, 1, SDL_RenderTexture(R, scatter, NULL, NULL));
    SDL_SetTextureAlphaMod(keyed, 128);
    TIME("copy 320x240 keyed with alpha mod (general)", 100, 1, SDL_RenderTexture(R, keyed, NULL, NULL));
    SDL_SetTextureAlphaMod(keyed, 255);

    SDL_Texture* tiles = make_atlas(128, 64, TEX_INDEXED, 70);
    SDL_FRect tdst[1300];
    SDL_FRect tsrc[1300];
    for (int i = 0; i < 1300; i++)
    {
        tsrc[i] = (SDL_FRect){(float) (rnd() % 16 * 8), (float) (rnd() % 8 * 8), 8, 8};
        tdst[i] = (SDL_FRect){(float) (i % 40 * 8), (float) (i / 40 * 8 % 240), 8, 8};
    }
    SDL_SetRenderDrawColor(R, 0, 0, 0, 255);
    SDL_RenderClear(R);
    TIME("1300 8x8 tile blits (indexed, keyed 70%)", 100, 1300, for (int i = 0; i < 1300; i++) SDL_RenderTexture(R, tiles, &tsrc[i], &tdst[i]));
    SDL_Texture* sheet = make_atlas(256, 256, TEX_INDEXED, 50);
    SDL_SetTextureColorMod(sheet, 255, 100, 40);
    TIME("50 32x32 tinted sprite blits (indexed)", 200, 50, for (int i = 0; i < 50; i++) {
        SDL_FRect s = {(float) (i % 8 * 32), (float) (i / 8 % 8 * 32), 32, 32};
        SDL_FRect d = {(float) (i * 6 % 280), (float) (i * 4 % 200), 32, 32};
        SDL_RenderTexture(R, sheet, &s, &d);
    });
    SDL_SetTextureColorMod(sheet, 255, 255, 255);
    TIME("50 32x32 sprite blits (indexed, untinted)", 200, 50, for (int i = 0; i < 50; i++) {
        SDL_FRect s = {(float) (i % 8 * 32), (float) (i / 8 % 8 * 32), 32, 32};
        SDL_FRect d = {(float) (i * 6 % 280), (float) (i * 4 % 200), 32, 32};
        SDL_RenderTexture(R, sheet, &s, &d);
    });

    int rb = 1644 / 8 + 1;
    uint8_t* bits = (uint8_t*) malloc((size_t) rb * 1656);
    for (int i = 0; i < rb * 1656; i++)
    {
        bits[i] = (uint8_t) ((0xFFu << (rnd() % 6)) & (0xFFu >> (rnd() % 4)));
    }
    SDL_Texture* font = PD_TextureFromMask(1644, 1656, bits, rb, 0);
    SDL_SetTextureBlendMode(font, SDL_BLENDMODE_BLEND);
    for (int scale = 1; scale <= 4; scale += (scale == 1 ? 1 : 1))
    {
        char name[96];
        snprintf(name, sizeof(name), "300 12x12 glyph blits (mask) scale %d", scale);
        TIME(name, 100, 300, for (int i = 0; i < 300; i++) {
            SDL_FRect s = {(float) (i % 100 * 12), (float) (i / 100 * 12), 12, 12};
            SDL_FRect d = {(float) (i * 7 % 280), (float) (i * 5 % 190), 12.0f * (float) scale, 12.0f * (float) scale};
            SDL_RenderTexture(R, font, &s, &d);
        });
    }
    TIME("300 8x8 glyphs outlined (5 draws each, mask)", 50, 1500, for (int i = 0; i < 300; i++) {
        SDL_FRect s = {(float) (i % 100 * 8), (float) (i / 100 * 8), 8, 8};
        for (int k = 0; k < 5; k++)
        {
            SDL_SetTextureColorMod(font, k < 4 ? 0 : 255, k < 4 ? 0 : 255, k < 4 ? 0 : 255);
            SDL_FRect d = {(float) (i * 7 % 280 + (k == 0) - (k == 1)), (float) (i * 5 % 190 + (k == 2) - (k == 3)), 8, 8};
            SDL_RenderTexture(R, font, &s, &d);
        }
    });
    SDL_SetTextureColorMod(font, 255, 255, 255);

    SDL_SetRenderDrawColor(R, 120, 130, 140, 255);
    TIME("200 fill rects (mixed sizes, opaque)", 200, 200, for (int i = 0; i < 200; i++) {
        SDL_FRect r = {(float) (i * 3 % 300), (float) (i * 7 % 220), (float) (4 + i % 40), (float) (2 + i % 20)};
        SDL_RenderFillRect(R, &r);
    });
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(R, 120, 130, 140, 100);
    TIME("20 fill rects 40x20 (alpha blend)", 200, 20, for (int i = 0; i < 20; i++) {
        SDL_FRect r = {(float) (i * 13 % 280), (float) (i * 7 % 210), 40, 20};
        SDL_RenderFillRect(R, &r);
    });
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(R, 255, 255, 255, 255);
    TIME("100 lines (mixed octants)", 200, 100, for (int i = 0; i < 100; i++) SDL_RenderLine(R, (float) (i * 3 % 300), (float) (i * 5 % 230), (float) (i * 7 % 300 + 10), (float) (i * 11 % 230)));

    SDL_SetRenderTarget(R, scr_b);
    TIME("scroll pattern 336x336 (clear + 2 copies)", 100, 3, {
        SDL_FRect src = {0, 0, 336, 336};
        SDL_FRect dst = {3, -5, 336, 336};
        SDL_SetRenderTarget(R, scr_b);
        SDL_SetRenderDrawColor(R, 0, 0, 0, 255);
        SDL_RenderClear(R);
        SDL_RenderTexture(R, scr_a, &src, &dst);
        SDL_SetRenderTarget(R, scr_a);
        SDL_RenderTexture(R, scr_b, &src, &src);
    });
    SDL_SetRenderTarget(R, NULL);
    SDL_Texture* sc = target(160, 120);
    SDL_SetRenderTarget(R, sc);
    SDL_SetRenderDrawColor(R, 0, 0, 0, 0);
    SDL_RenderClear(R);
    SDL_SetRenderTarget(R, NULL);
    SDL_SetTextureBlendMode(sc, SDL_BLENDMODE_NONE);
    TIME("copy 160x120 scaled x2 to window (general)", 200, 1, SDL_RenderTexture(R, sc, NULL, NULL));

    SDL_SetRenderTarget(R, NULL);
    SDL_SetRenderDrawColor(R, 0, 0, 0, 255);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, cache, NULL, NULL);
    PD_GfxInvalidate();
    TIME("present, full dither + all rows changed", 200, 1, {
        PD_GfxInvalidate();
        SDL_RenderPresent(R);
    });
    TIME("present, static screen (no rows changed)", 400, 1, SDL_RenderPresent(R));
    printf("(host x86-64 numbers; the M7 at 180 MHz is roughly 10-20x slower per op)\n");
    return 0;
}
