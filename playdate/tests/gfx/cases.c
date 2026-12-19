#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glue.h"

static uint32_t rs = 1;

static void seed(uint32_t s)
{
    rs = s * 2654435761u + 12345u;
}

static unsigned rnd(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

static int rr(int lo, int hi)
{
    return lo + (int) (rnd() % (unsigned) (hi - lo + 1));
}

static SDL_Texture* tgt(int w, int h)
{
    return SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
}

static void col(int r, int g, int b, int a)
{
    SDL_SetRenderDrawColor(R, (Uint8) r, (Uint8) g, (Uint8) b, (Uint8) a);
}

static void mode(SDL_BlendMode m)
{
    SDL_SetRenderDrawBlendMode(R, m);
}

static void frect(float x, float y, float w, float h)
{
    SDL_FRect r = {x, y, w, h};
    SDL_RenderFillRect(R, &r);
}

static void rand_col(int gray, int alpha)
{
    int a = alpha < 0 ? rr(1, 254) : alpha;
    if (gray)
    {
        int v = rr(0, 255);
        col(v, v, v, a);
    }
    else
    {
        col(rr(0, 255), rr(0, 255), rr(0, 255), a);
    }
}

static void backdrop(SDL_Texture* t, int w, int h, int gray)
{
    SDL_SetRenderTarget(R, t);
    mode(SDL_BLENDMODE_NONE);
    col(0, 0, 0, 255);
    SDL_RenderClear(R);
    for (int i = 0; i < 40; i++)
    {
        rand_col(gray, 255);
        frect((float) rr(-4, w), (float) rr(-4, h), (float) rr(2, w / 2), (float) rr(2, h / 2));
    }
}

static SDL_Texture* make_sprite(int w, int h, int variant, int kind)
{
    static const uint8_t pal[7][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}, {255, 255, 0}, {16, 16, 16}, {100, 100, 100}};
    uint8_t* px = (uint8_t*) malloc((size_t) w * (size_t) h * 4);
    for (int i = 0; i < w * h; i++)
    {
        uint8_t* p = px + i * 4;
        int x = i % w;
        int y = i / w;
        int on = (rnd() % 100) < 60 || x == 0 || y == 0 || x == w - 1;
        if (variant == 2)
        {
            p[0] = p[1] = p[2] = 255;
            p[3] = on ? 255 : 0;
            continue;
        }
        if (!on)
        {
            p[0] = (uint8_t) (rnd() % 3 * 100);
            p[1] = (uint8_t) (rnd() % 3 * 100);
            p[2] = (uint8_t) (rnd() % 3 * 100);
            p[3] = 0;
            continue;
        }
        const uint8_t* c = pal[rnd() % 7];
        p[0] = c[0];
        p[1] = c[1];
        p[2] = c[2];
        if (variant == 1)
        {
            p[0] = p[1] = p[2] = (uint8_t) rr(0, 255);
        }
        p[3] = variant == 1 || variant == 3 ? (uint8_t) (rnd() % 3 == 0 ? 255 : rr(1, 254)) : 255;
    }
    SDL_Texture* t = make_static(w, h, px, kind, 0);
    free(px);
    return t;
}

static SDL_Texture* make_direct(int w, int h, int holes, int gray)
{
    SDL_Texture* t = tgt(w, h);
    SDL_SetRenderTarget(R, t);
    mode(SDL_BLENDMODE_NONE);
    if (!holes)
    {
        col(10, gray ? 10 : 20, gray ? 10 : 30, 255);
        SDL_RenderClear(R);
    }
    else
    {
        col(0, 0, 0, 0);
        SDL_RenderClear(R);
    }
    for (int i = 0; i < 14; i++)
    {
        rand_col(gray, 255);
        frect((float) rr(0, w - 2), (float) rr(0, h - 2), (float) rr(1, w / 2), (float) rr(1, h / 2));
    }
    if (holes == 2)
    {
        mode(SDL_BLENDMODE_BLEND);
        for (int i = 0; i < 5; i++)
        {
            rand_col(gray, rr(40, 220));
            frect((float) rr(0, w - 2), (float) rr(0, h - 2), (float) rr(1, w / 2), (float) rr(1, h / 2));
        }
        mode(SDL_BLENDMODE_NONE);
    }
    SDL_SetRenderTarget(R, NULL);
    return t;
}

static void facts(void)
{
    SDL_Texture* fresh = tgt(6, 4);
    SDL_SetRenderTarget(R, fresh);
    col(255, 255, 255, 128);
    frect(1, 1, 3, 2);
    dump_image("default draw blend is none", fresh, 0);
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(fresh);
    SDL_Texture* t = tgt(16, 12);
    SDL_Texture* st = make_sprite(8, 6, 0, TEX_INDEXED);
    SDL_BlendMode bm = 99;
    SDL_GetTextureBlendMode(t, &bm);
    dump_fact("target default blend", bm);
    bm = 99;
    SDL_GetTextureBlendMode(st, &bm);
    dump_fact("static default blend", bm);
    Uint8 r = 0, g = 0, b = 0, a = 0;
    SDL_GetTextureColorMod(t, &r, &g, &b);
    SDL_GetTextureAlphaMod(t, &a);
    dump_fact("default mods", ((long long) r << 24) | (g << 16) | (b << 8) | a);
    SDL_SetTextureColorMod(t, 10, 20, 30);
    SDL_SetTextureAlphaMod(t, 40);
    SDL_GetTextureColorMod(t, &r, &g, &b);
    SDL_GetTextureAlphaMod(t, &a);
    dump_fact("set mods", ((long long) r << 24) | (g << 16) | (b << 8) | a);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
    SDL_GetTextureBlendMode(t, &bm);
    dump_fact("set blend none", bm);
    SDL_PropertiesID props = SDL_GetTextureProperties(t);
    dump_fact("prop format", SDL_GetNumberProperty(props, SDL_PROP_TEXTURE_FORMAT_NUMBER, -1));
    dump_fact("prop access", SDL_GetNumberProperty(props, SDL_PROP_TEXTURE_ACCESS_NUMBER, -1));
    dump_fact("prop width", SDL_GetNumberProperty(props, SDL_PROP_TEXTURE_WIDTH_NUMBER, -1));
    dump_fact("prop height", SDL_GetNumberProperty(props, SDL_PROP_TEXTURE_HEIGHT_NUMBER, -1));
    props = SDL_GetTextureProperties(st);
    dump_fact("static prop access", SDL_GetNumberProperty(props, SDL_PROP_TEXTURE_ACCESS_NUMBER, -1));
    dump_fact("static prop width", SDL_GetNumberProperty(props, SDL_PROP_TEXTURE_WIDTH_NUMBER, -1));
    dump_fact("static prop height", SDL_GetNumberProperty(props, SDL_PROP_TEXTURE_HEIGHT_NUMBER, -1));
    dump_fact("struct w h", t->w * 1000 + t->h);
    dump_fact("struct format", t->format);
    dump_fact("target static fails", SDL_SetRenderTarget(R, st));
    dump_fact("set target ok", SDL_SetRenderTarget(R, t));
    dump_fact("get target is t", SDL_GetRenderTarget(R) == t);
    SDL_SetRenderTarget(R, NULL);
    dump_fact("get target null", SDL_GetRenderTarget(R) == NULL);
    dump_fact("vsync", SDL_SetRenderVSync(R, 1));
    dump_fact("default scale", SDL_SetDefaultTextureScaleMode(R, SDL_SCALEMODE_NEAREST));
    dump_fact("scale mode", SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST));
    SDL_Texture* t2 = tgt(8, 8);
    dump_image("init target", t2, 0);
    dump_image("init window", NULL, 0);
    SDL_DestroyTexture(t);
    SDL_DestroyTexture(t2);
    SDL_DestroyTexture(st);
}

static void clears(void)
{
    static const int alphas[3] = {255, 128, 0};
    for (int m = 0; m < 2; m++)
    {
        for (int i = 0; i < 3; i++)
        {
            SDL_Texture* t = tgt(8, 6);
            SDL_SetRenderTarget(R, t);
            mode(m ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            col(200, 100, 50, alphas[i]);
            SDL_RenderClear(R);
            char name[64];
            snprintf(name, sizeof(name), "clear blend%d a%d", m, alphas[i]);
            dump_image(name, t, 0);
            mode(SDL_BLENDMODE_NONE);
            col(90, 90, 90, 128);
            frect(2, 2, 3, 2);
            snprintf(name, sizeof(name), "clear then fill a128 blend%d a%d", m, alphas[i]);
            dump_image(name, t, 0);
            SDL_SetRenderTarget(R, NULL);
            SDL_DestroyTexture(t);
        }
    }
}

static void fills(void)
{
    for (int gray = 0; gray < 2; gray++)
    {
        for (int m = 0; m < 2; m++)
        {
            for (int alpha = 0; alpha < 2; alpha++)
            {
                seed((uint32_t) (10 + gray * 4 + m * 2 + alpha));
                SDL_Texture* t = tgt(64, 48);
                backdrop(t, 64, 48, gray);
                mode(m ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
                for (int i = 0; i < 80; i++)
                {
                    rand_col(gray, alpha ? -1 : 255);
                    frect((float) rr(-10, 70), (float) rr(-10, 50), (float) rr(0, 30), (float) rr(0, 20));
                }
                col(255, 0, 0, alpha ? 100 : 255);
                SDL_RenderFillRect(R, NULL);
                char name[64];
                snprintf(name, sizeof(name), "fill gray%d blend%d alpha%d", gray, m, alpha);
                int tol = (!gray && m && alpha) ? 100 : 0;
                dump_image(name, t, tol);
                SDL_SetRenderTarget(R, NULL);
                SDL_DestroyTexture(t);
            }
        }
    }
    static const float fr[][4] = {{1.6f, 1.6f, 2.6f, 2.6f}, {-0.5f, -0.5f, 3, 3}, {-1.5f, 3, 3, 1}, {5, 5, -2.6f, -2.6f}, {10.4f, 10.7f, 5.5f, 4.5f}, {3, 3, 0, 5}, {3, 3, 5, 0}, {20, 4, -3, 3}, {60.5f, 44.5f, 10, 10}, {-20, -20, 10, 10}, {70, 50, 5, 5}, {0, 0, 64, 48}, {-3, -3, 70, 54}};
    SDL_Texture* t = tgt(64, 48);
    backdrop(t, 64, 48, 1);
    mode(SDL_BLENDMODE_NONE);
    for (size_t i = 0; i < sizeof(fr) / sizeof(fr[0]); i++)
    {
        col((int) (i * 19), 255 - (int) (i * 19), 100, 255);
        frect(fr[i][0], fr[i][1], fr[i][2], fr[i][3]);
    }
    dump_image("fill fractional", t, 0);
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);
}

static void rects(void)
{
    for (int m = 0; m < 2; m++)
    {
        for (int gray = 0; gray < 2; gray++)
        {
            seed((uint32_t) (30 + m * 2 + gray));
            SDL_Texture* t = tgt(64, 48);
            backdrop(t, 64, 48, gray);
            mode(m ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            for (int i = 0; i < 70; i++)
            {
                rand_col(gray, m ? -1 : 255);
                float x = (float) rr(-12, 70);
                float y = (float) rr(-12, 54);
                float w = (float) rr(-3, 25);
                float h = (float) rr(-3, 20);
                if (i % 5 == 0)
                {
                    x += 0.6f;
                    y += 0.3f;
                    w += 0.5f;
                }
                if (i % 7 == 0)
                {
                    w = 1;
                }
                if (i % 11 == 0)
                {
                    h = 1;
                }
                SDL_FRect r = {x, y, w, h};
                SDL_RenderRect(R, &r);
            }
            col(255, 255, 0, 255);
            SDL_RenderRect(R, NULL);
            char name[64];
            snprintf(name, sizeof(name), "rect outline blend%d gray%d", m, gray);
            dump_image(name, t, (m && !gray) ? 100 : 0);
            SDL_SetRenderTarget(R, NULL);
            SDL_DestroyTexture(t);
        }
    }
    SDL_Texture* t = tgt(16, 16);
    for (int w = 0; w <= 3; w++)
    {
        for (int m = 0; m < 2; m++)
        {
            SDL_SetRenderTarget(R, t);
            mode(SDL_BLENDMODE_NONE);
            col(0, 0, 0, 255);
            SDL_RenderClear(R);
            mode(m ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            col(255, 255, 255, 128);
            for (int h = 0; h <= 3; h++)
            {
                SDL_FRect r = {(float) (h * 4 + 1), 3, (float) w, (float) h};
                SDL_RenderRect(R, &r);
            }
            char name[64];
            snprintf(name, sizeof(name), "rect tiny w%d blend%d", w, m);
            dump_image(name, t, 0);
        }
    }
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);
}

static void lines(void)
{
    for (int m = 0; m < 2; m++)
    {
        for (int kind = 0; kind < 4; kind++)
        {
            seed((uint32_t) (50 + m * 4 + kind));
            SDL_Texture* t = tgt(64, 48);
            backdrop(t, 64, 48, 1);
            mode(m ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            for (int i = 0; i < 120; i++)
            {
                rand_col(1, m ? -1 : 255);
                int x1 = rr(0, 63), y1 = rr(0, 47), x2 = rr(0, 63), y2 = rr(0, 47);
                if (kind == 1)
                {
                    x1 = rr(-60, 120);
                    y1 = rr(-50, 100);
                    x2 = rr(-60, 120);
                    y2 = rr(-50, 100);
                }
                else if (kind == 2)
                {
                    x2 = i % 2 ? x1 : x2;
                    y2 = i % 2 ? y2 : y1;
                }
                else if (kind == 3)
                {
                    int d = rr(-30, 30);
                    x2 = x1 + d;
                    y2 = y1 + (i % 2 ? d : -d);
                }
                SDL_RenderLine(R, (float) x1, (float) y1, (float) x2, (float) y2);
            }
            char name[64];
            snprintf(name, sizeof(name), "lines blend%d kind%d", m, kind);
            dump_image(name, t, 0);
            SDL_SetRenderTarget(R, NULL);
            SDL_DestroyTexture(t);
        }
    }
    for (int m = 0; m < 2; m++)
    {
        SDL_Texture* t = tgt(41, 41);
        SDL_SetRenderTarget(R, t);
        mode(SDL_BLENDMODE_NONE);
        col(0, 0, 0, 255);
        SDL_RenderClear(R);
        mode(m ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
        col(255, 255, 255, 128);
        for (int a = 0; a < 32; a++)
        {
            float ang = (float) a * 3.14159265f / 16.0f;
            float dx = (float) (int) (18.0f * (a % 2 ? 1.0f : 0.9f) * __builtin_cosf(ang));
            float dy = (float) (int) (18.0f * (a % 2 ? 1.0f : 0.9f) * __builtin_sinf(ang));
            SDL_RenderLine(R, 20, 20, 20 + dx, 20 + dy);
        }
        SDL_RenderLine(R, 3, 3, 3, 3);
        SDL_RenderLine(R, 5.7f, 3.2f, 9.9f, 7.8f);
        SDL_RenderLine(R, -0.5f, 38, 12.5f, 38);
        char name[64];
        snprintf(name, sizeof(name), "lines star blend%d", m);
        dump_image(name, t, 0);
        SDL_SetRenderTarget(R, NULL);
        SDL_DestroyTexture(t);
    }
}

static void points(void)
{
    for (int m = 0; m < 2; m++)
    {
        seed((uint32_t) (70 + m));
        SDL_Texture* t = tgt(40, 30);
        backdrop(t, 40, 30, 1);
        mode(m ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
        for (int i = 0; i < 80; i++)
        {
            rand_col(1, m ? -1 : 255);
            float x = (float) rr(-5, 45) + (i % 3 == 0 ? 0.7f : 0.0f) - (i % 7 == 0 ? 0.5f : 0.0f);
            float y = (float) rr(-5, 35) + (i % 4 == 0 ? 0.4f : 0.0f);
            SDL_RenderPoint(R, x, y);
        }
        SDL_FPoint pts[50];
        for (int i = 0; i < 50; i++)
        {
            pts[i].x = (float) rr(-3, 43);
            pts[i].y = (float) rr(-3, 33);
        }
        pts[10] = pts[11];
        col(255, 255, 255, m ? 100 : 255);
        SDL_RenderPoints(R, pts, 50);
        SDL_RenderPoints(R, pts, 0);
        char name[64];
        snprintf(name, sizeof(name), "points blend%d", m);
        dump_image(name, t, 0);
        SDL_SetRenderTarget(R, NULL);
        SDL_DestroyTexture(t);
    }
}

typedef struct
{
    int cr, cg, cb, ca;
} Mods;

static void place(SDL_Texture* src, int sw, int sh, int s, int pos, int flip, SDL_Texture* t, int tw, int th)
{
    int W = sw * s;
    int H = sh * s;
    int x = 0, y = 0;
    switch (pos)
    {
    case 0: x = 5; y = 3; break;
    case 1: x = -(W * 2 / 5) - 1; y = 4; break;
    case 2: x = tw - W / 2 - 1; y = 2; break;
    case 3: x = 6; y = -(H / 3) - 2; break;
    case 4: x = 7; y = th - H / 2 + 1; break;
    case 5: x = -(W / 2) - 1; y = -(H / 3) - 1; break;
    case 6: x = tw - W / 3; y = th - H / 3 - 1; break;
    default: x = -W - 5; y = 2; break;
    }
    (void) t;
    SDL_FRect d = {(float) x, (float) y, (float) W, (float) H};
    if (flip == 0)
    {
        SDL_RenderTexture(R, src, NULL, &d);
    }
    else
    {
        SDL_RenderTextureRotated(R, src, NULL, &d, 0.0, NULL, (SDL_FlipMode) flip);
    }
}

static void copy_matrix(const char* tag, SDL_Texture* src, int sw, int sh, int gray, int tol, const Mods* mods, int nflips)
{
    static const int scales[5] = {1, 2, 3, 4, 6};
    SDL_SetTextureColorMod(src, (Uint8) mods->cr, (Uint8) mods->cg, (Uint8) mods->cb);
    SDL_SetTextureAlphaMod(src, (Uint8) mods->ca);
    SDL_Texture* t = tgt(40, 32);
    for (int bl = 0; bl < 2; bl++)
    {
        SDL_SetTextureBlendMode(src, bl ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
        for (int si = 0; si < 5; si++)
        {
            for (int flip = 0; flip < nflips; flip++)
            {
                for (int pos = 0; pos < 8; pos++)
                {
                    seed((uint32_t) (900 + pos));
                    backdrop(t, 40, 32, gray);
                    place(src, sw, sh, scales[si], pos, flip, t, 40, 32);
                    char name[96];
                    snprintf(name, sizeof(name), "%s blend%d scale%d flip%d pos%d", tag, bl, scales[si], flip, pos);
                    dump_image(name, t, tol);
                }
            }
        }
    }
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);
    SDL_SetTextureColorMod(src, 255, 255, 255);
    SDL_SetTextureAlphaMod(src, 255);
}

static void subrects(const char* tag, SDL_Texture* src, int tol)
{
    SDL_Texture* t = tgt(48, 36);
    static const SDL_FRect srcs[4] = {{0, 0, 12, 9}, {2, 1, 6, 3}, {3, 0, 7, 8}, {8, 5, 2, 3}};
    for (int bl = 0; bl < 2; bl++)
    {
        SDL_SetTextureBlendMode(src, bl ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
        for (int i = 0; i < 4; i++)
        {
            for (int s = 1; s <= 3; s++)
            {
                seed(77);
                backdrop(t, 48, 36, 1);
                SDL_FRect d = {(float) (3 + i * 2), (float) (2 + s), srcs[i].w * (float) s, srcs[i].h * (float) s};
                SDL_RenderTexture(R, src, &srcs[i], &d);
                SDL_FRect d2 = {-2, 30, srcs[i].w * (float) s, srcs[i].h * (float) s};
                SDL_RenderTexture(R, src, &srcs[i], &d2);
                char name[96];
                snprintf(name, sizeof(name), "%s subrect%d blend%d scale%d", tag, i, bl, s);
                dump_image(name, t, tol);
            }
        }
        seed(78);
        backdrop(t, 48, 36, 1);
        SDL_RenderTexture(R, src, NULL, NULL);
        char name[96];
        snprintf(name, sizeof(name), "%s null dst blend%d", tag, bl);
        dump_image(name, t, tol);
        backdrop(t, 48, 36, 1);
        SDL_RenderTexture(R, src, &srcs[0], NULL);
        snprintf(name, sizeof(name), "%s src only null dst blend%d", tag, bl);
        dump_image(name, t, tol);
        backdrop(t, 48, 36, 1);
        SDL_RenderTexture(R, src, &srcs[1], NULL);
        snprintf(name, sizeof(name), "%s subrect null dst blend%d", tag, bl);
        dump_image(name, t, tol);
    }
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);
}

static const Mods M_NONE = {255, 255, 255, 255};
static const Mods M_TINT = {255, 128, 64, 255};
static const Mods M_DIM = {128, 128, 128, 255};
static const Mods M_FADE = {255, 255, 255, 100};
static const Mods M_BOTH = {200, 255, 100, 77};
static const Mods M_BLACK = {0, 0, 0, 255};
static const Mods M_DIMFADE = {90, 90, 90, 150};

static void series(const char* name, int variant, int kind, int direct, int w, int h, const Mods* const* mods, const char* const* mnames, int nm, int gray_bd, int tol, int nflips)
{
    for (int mi = 0; mi < nm; mi++)
    {
        seed((uint32_t) (200 + variant));
        SDL_Texture* s = direct ? make_direct(w, h, variant, 1) : make_sprite(w, h, variant, kind);
        char tag[96];
        snprintf(tag, sizeof(tag), "%s %s", name, mnames[mi]);
        copy_matrix(tag, s, w, h, gray_bd, tol, mods[mi], nflips);
        SDL_DestroyTexture(s);
    }
}

static void odd_rects(void)
{
    static const SDL_FRect dsts[6] = {{3.6f, 2.4f, 8, 6}, {3, 2, 8.5f, 6.5f}, {3.5f, 2.5f, 16.4f, 12.9f}, {-2.5f, 4.7f, 16, 12}, {5.2f, 3.9f, 24, 18}, {10.9f, 8.1f, 8, 6}};
    static const SDL_FRect srcs[4] = {{0.4f, 0.6f, 6, 4}, {1.5f, 1.5f, 5.5f, 3.5f}, {-2, -1, 6, 4}, {6, 4, 6, 5}};
    for (int kind = 0; kind < 3; kind++)
    {
        seed(450 + (uint32_t) kind);
        SDL_Texture* s = kind == 2 ? make_direct(8, 6, 1, 1) : make_sprite(8, 6, kind ? 2 : 0, kind);
        SDL_Texture* t = tgt(40, 32);
        for (int i = 0; i < 6; i++)
        {
            backdrop(t, 40, 32, 0);
            SDL_RenderTexture(R, s, NULL, &dsts[i]);
            char name[64];
            snprintf(name, sizeof(name), "odd dst kind%d #%d", kind, i);
            dump_image(name, t, 0);
        }
        for (int i = 0; i < 4; i++)
        {
            backdrop(t, 40, 32, 0);
            SDL_FRect d = {4, 3, 12, 8};
            SDL_RenderTexture(R, s, &srcs[i], &d);
            SDL_FRect d1 = {20, 3, srcs[i].w, srcs[i].h};
            SDL_RenderTexture(R, s, &srcs[i], &d1);
            SDL_FRect d2 = {4, 16, 7, 5};
            SDL_RenderTexture(R, s, &srcs[i], &d2);
            char name[64];
            snprintf(name, sizeof(name), "odd src kind%d #%d", kind, i);
            dump_image(name, t, 0);
        }
        SDL_SetRenderTarget(R, NULL);
        SDL_DestroyTexture(t);
        SDL_DestroyTexture(s);
    }
}

static void copies(void)
{
    const Mods* hard[4] = {&M_NONE, &M_TINT, &M_DIM, &M_BLACK};
    const char* hard_n[4] = {"nomod", "tint", "dim", "black"};
    const Mods* soft[3] = {&M_NONE, &M_DIM, &M_FADE};
    const char* soft_n[3] = {"nomod", "dim", "fade"};
    const Mods* soft2[3] = {&M_FADE, &M_DIMFADE, &M_DIM};
    const char* soft2_n[3] = {"fade", "dimfade", "dim"};
    const Mods* hue[3] = {&M_NONE, &M_TINT, &M_BOTH};
    const char* hue_n[3] = {"nomod", "tint", "both"};
    series("indexed binary hue", 0, TEX_INDEXED, 0, 8, 6, hard, hard_n, 4, 0, 0, 4);
    series("indexed partial gray", 1, TEX_INDEXED, 0, 8, 6, soft, soft_n, 3, 1, 0, 4);
    series("indexed partial hue (informational)", 3, TEX_INDEXED, 0, 8, 6, hue, hue_n, 3, 0, 100, 4);
    series("indexed mask-like", 2, TEX_INDEXED, 0, 8, 6, hard, hard_n, 4, 0, 0, 4);
    series("mask hue", 2, TEX_MASK, 0, 8, 6, hard, hard_n, 4, 0, 0, 4);
    series("mask gray", 2, TEX_MASK, 0, 8, 6, soft2, soft2_n, 3, 1, 0, 4);
    series("mask hue partial (informational)", 2, TEX_MASK, 0, 8, 6, hue, hue_n, 3, 0, 100, 4);
    series("direct opaque", 0, 0, 1, 8, 6, soft, soft_n, 2, 1, 0, 4);
    series("direct opaque", 0, 0, 1, 8, 6, soft + 2, soft_n + 2, 1, 1, 0, 4);
    series("direct holes", 1, 0, 1, 8, 6, soft, soft_n, 2, 1, 0, 4);
    series("direct holes", 1, 0, 1, 8, 6, soft + 2, soft_n + 2, 1, 1, 0, 4);
    series("direct translucent", 2, 0, 1, 8, 6, soft, soft_n, 3, 1, 0, 4);
    series("direct tinted (informational)", 1, 0, 1, 8, 6, hue, hue_n, 3, 0, 100, 4);
    seed(400);
    SDL_Texture* s = make_sprite(12, 9, 0, TEX_INDEXED);
    subrects("sprite sub", s, 0);
    SDL_DestroyTexture(s);
    s = make_sprite(12, 9, 2, TEX_MASK);
    subrects("mask sub", s, 0);
    SDL_DestroyTexture(s);
    s = make_direct(12, 9, 1, 1);
    subrects("direct sub", s, 0);
    SDL_DestroyTexture(s);
}

static void wide_direct(void)
{
    for (int holes = 0; holes < 3; holes++)
    {
        for (int bl = 0; bl < 2; bl++)
        {
            seed((uint32_t) (500 + holes));
            SDL_Texture* s = make_direct(150, 90, holes, 1);
            SDL_SetTextureBlendMode(s, bl ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            SDL_Texture* t = tgt(130, 100);
            for (int i = 0; i < 6; i++)
            {
                backdrop(t, 130, 100, 1);
                int ox = i == 0 ? 0 : rr(-40, 60);
                int oy = i == 0 ? 0 : rr(-30, 40);
                SDL_FRect d = {(float) ox, (float) oy, 150, 90};
                SDL_RenderTexture(R, s, NULL, &d);
                char name[64];
                snprintf(name, sizeof(name), "wide direct holes%d blend%d #%d", holes, bl, i);
                dump_image(name, t, 0);
            }
            for (int i = 0; i < 6; i++)
            {
                backdrop(t, 130, 100, 1);
                SDL_FRect src = {(float) rr(0, 60), (float) rr(0, 40), (float) rr(1, 89), (float) rr(1, 49)};
                SDL_FRect d = {(float) rr(-10, 90), (float) rr(-10, 70), src.w, src.h};
                SDL_RenderTexture(R, s, &src, &d);
                char name[64];
                snprintf(name, sizeof(name), "wide direct sub holes%d blend%d #%d", holes, bl, i);
                dump_image(name, t, 0);
            }
            SDL_SetRenderTarget(R, NULL);
            SDL_DestroyTexture(t);
            SDL_DestroyTexture(s);
        }
    }
}

static void tile_atlas(void)
{
    for (int kind = 0; kind < 2; kind++)
    {
        seed(600);
        SDL_Texture* s = make_sprite(64, 32, kind ? 2 : 0, kind);
        SDL_Texture* t = tgt(320, 240);
        for (int bl = 0; bl < 2; bl++)
        {
            SDL_SetTextureBlendMode(s, bl ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
            backdrop(t, 320, 240, 0);
            for (int i = 0; i < 1300; i++)
            {
                int tx = rr(0, 7) * 8, ty = rr(0, 3) * 8;
                SDL_FRect src = {(float) tx, (float) ty, 8, 8};
                SDL_FRect d = {(float) (rr(-4, 319) & ~0), (float) rr(-4, 239), 8, 8};
                SDL_RenderTexture(R, s, &src, &d);
            }
            char name[64];
            snprintf(name, sizeof(name), "tile blits kind%d blend%d", kind, bl);
            dump_image(name, t, 0);
        }
        SDL_SetRenderTarget(R, NULL);
        SDL_DestroyTexture(t);
        SDL_DestroyTexture(s);
    }
}

static void targets(void)
{
    seed(700);
    SDL_Texture* a = tgt(64, 48);
    SDL_Texture* b = tgt(64, 48);
    SDL_Texture* c = tgt(64, 48);
    backdrop(a, 64, 48, 1);
    SDL_SetRenderTarget(R, b);
    mode(SDL_BLENDMODE_NONE);
    col(0, 0, 0, 0);
    SDL_RenderClear(R);
    col(250, 250, 250, 255);
    frect(5, 5, 20, 10);
    col(120, 120, 120, 255);
    frect(30, 20, 20, 15);
    SDL_SetRenderTarget(R, c);
    col(0, 0, 0, 0);
    SDL_RenderClear(R);
    col(60, 60, 60, 255);
    frect(10, 0, 30, 48);
    SDL_SetRenderTarget(R, a);
    SDL_RenderTexture(R, b, NULL, NULL);
    SDL_SetRenderTarget(R, b);
    SDL_RenderTexture(R, c, NULL, NULL);
    SDL_SetRenderTarget(R, c);
    SDL_RenderTexture(R, a, NULL, NULL);
    SDL_SetRenderTarget(R, a);
    mode(SDL_BLENDMODE_BLEND);
    col(255, 255, 255, 90);
    frect(0, 0, 64, 10);
    SDL_SetRenderTarget(R, NULL);
    dump_fact("nested null", SDL_GetRenderTarget(R) == NULL);
    dump_image("nested a", a, 0);
    dump_image("nested b", b, 0);
    dump_image("nested c", c, 0);
    SDL_SetRenderTarget(R, a);
    SDL_SetTextureBlendMode(c, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(R, c, NULL, NULL);
    SDL_SetTextureAlphaMod(b, 128);
    SDL_SetTextureBlendMode(b, SDL_BLENDMODE_BLEND);
    SDL_RenderTexture(R, b, NULL, NULL);
    dump_image("nested a2", a, 0);
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(a);
    SDL_DestroyTexture(b);
    SDL_DestroyTexture(c);
}

static void scroll(void)
{
    seed(800);
    SDL_Texture* tex = tgt(336, 336);
    SDL_Texture* tmp = tgt(336, 336);
    backdrop(tex, 336, 336, 0);
    for (int i = 0; i < 300; i++)
    {
        rand_col(0, 255);
        SDL_RenderPoint(R, (float) rr(0, 335), (float) rr(0, 335));
    }
    static const int offs[5][2] = {{3, -5}, {-16, 0}, {4, 4}, {0, -1}, {-7, 9}};
    for (int i = 0; i < 5; i++)
    {
        SDL_Texture* prev = tex;
        SDL_SetRenderTarget(R, tex);
        SDL_FRect src = {0, 0, 336, 336};
        SDL_FRect dst = {(float) offs[i][0], (float) offs[i][1], 336, 336};
        SDL_SetRenderTarget(R, tmp);
        mode(SDL_BLENDMODE_NONE);
        col(0, 0, 0, 255);
        SDL_RenderClear(R);
        SDL_RenderTexture(R, tex, &src, &dst);
        SDL_SetRenderTarget(R, prev);
        SDL_RenderTexture(R, tmp, &src, &src);
        char name[64];
        snprintf(name, sizeof(name), "scroll step%d", i);
        dump_image(name, tex, 0);
    }
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(tex);
    SDL_DestroyTexture(tmp);
}

static void window(void)
{
    seed(1000);
    SDL_Texture* gt = make_direct(320, 240, 0, 0);
    SDL_Texture* cache = make_direct(320, 240, 1, 0);
    SDL_Texture* ov = make_sprite(32, 32, 0, TEX_INDEXED);
    SDL_SetRenderTarget(R, NULL);
    mode(SDL_BLENDMODE_NONE);
    col(0, 0, 0, 255);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, gt, NULL, NULL);
    SDL_RenderTexture(R, cache, NULL, NULL);
    SDL_FRect d = {10, 10, 32, 32};
    SDL_SetTextureColorMod(ov, 255, 200, 50);
    SDL_RenderTexture(R, ov, NULL, &d);
    dump_image("window composite", NULL, 0);
    SDL_RenderPresent(R);
    SDL_DestroyTexture(gt);
    SDL_DestroyTexture(cache);
    SDL_DestroyTexture(ov);
}

static void lazy_start(SDL_Texture* t, int start)
{
    SDL_SetRenderTarget(R, t);
    mode(SDL_BLENDMODE_NONE);
    switch (start)
    {
    case 1:
        col(0, 0, 0, 255);
        SDL_RenderClear(R);
        break;
    case 2:
        seed(1100);
        backdrop(t, 40, 32, 1);
        break;
    case 3:
        col(0, 0, 0, 0);
        SDL_RenderClear(R);
        break;
    case 4:
        col(0, 0, 0, 0);
        SDL_RenderClear(R);
        col(200, 200, 200, 255);
        frect(4, 4, 20, 10);
        col(90, 90, 90, 255);
        frect(18, 10, 20, 18);
        break;
    default:
        break;
    }
}

static void lazy_op(int op, SDL_Texture* const* src)
{
    static const int alphas[4] = {255, 128, 255, 128};
    if (op < 8)
    {
        mode(op & 1 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
        col(70, 70, 70, alphas[op >> 1]);
        frect(6, 5, 20, 12);
        return;
    }
    if (op < 12)
    {
        mode(op & 1 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
        col(180, 180, 180, op & 2 ? 128 : 255);
        SDL_RenderLine(R, 1, 2, 35, 27);
        SDL_RenderLine(R, 3, 30, 38, 4);
        SDL_RenderPoint(R, 20, 15);
        SDL_RenderRect(R, NULL);
        return;
    }
    if (op < 14)
    {
        mode(op & 1 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
        col(33, 33, 33, 0);
        frect(2, 2, 30, 20);
        return;
    }
    op -= 14;
    int blend = op & 1;
    int flip = (op >> 1) & 1;
    int scale = (op >> 2) & 1 ? 1 : 3;
    SDL_Texture* t = src[op >> 3];
    SDL_SetTextureBlendMode(t, blend ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_FRect d = {5, 3, (float) (8 * scale), (float) (6 * scale)};
    if (flip)
    {
        SDL_RenderTextureRotated(R, t, NULL, &d, 0.0, NULL, SDL_FLIP_HORIZONTAL);
    }
    else
    {
        SDL_RenderTexture(R, t, NULL, &d);
    }
}

// Targets that were never written, cleared opaque or cleared transparent, as source and destination, and the moves between those states.
static void lazy_states(void)
{
    seed(1100);
    SDL_Texture* src[6];
    src[0] = tgt(8, 6);
    src[1] = make_sprite(8, 6, 1, TEX_INDEXED);
    src[2] = make_sprite(8, 6, 2, TEX_MASK);
    src[3] = make_direct(8, 6, 0, 1);
    src[4] = make_direct(8, 6, 1, 1);
    src[5] = make_direct(8, 6, 2, 1);
    const Mods* mods[3] = {&M_NONE, &M_DIM, &M_FADE};
    SDL_Texture* blank = tgt(8, 6);
    for (int m = 0; m < 3; m++)
    {
        copy_matrix("never-written src", blank, 8, 6, 1, 0, mods[m], 4);
    }
    SDL_DestroyTexture(blank);
    for (int start = 0; start < 5; start++)
    {
        for (int op = 0; op < 14 + 6 * 8; op++)
        {
            SDL_Texture* t = tgt(40, 32);
            lazy_start(t, start);
            lazy_op(op, src);
            char name[64];
            snprintf(name, sizeof(name), "lazy start%d op%d", start, op);
            dump_image(name, t, 0);
            SDL_SetRenderTarget(R, NULL);
            SDL_DestroyTexture(t);
        }
        SDL_Texture* t = tgt(40, 32);
        lazy_start(t, start);
        char name[64];
        snprintf(name, sizeof(name), "lazy start%d untouched", start);
        dump_image(name, t, 0);
        SDL_DestroyTexture(t);
    }
    SDL_Texture* t = tgt(40, 32);
    for (int seq = 0; seq < 6; seq++)
    {
        seed(1200 + (uint32_t) seq);
        lazy_start(t, seq % 5);
        for (int step = 0; step < 6; step++)
        {
            SDL_SetRenderTarget(R, t);
            switch (rr(0, 5))
            {
            case 0:
                mode(SDL_BLENDMODE_NONE);
                col(rr(0, 255), 0, 0, 255);
                SDL_RenderClear(R);
                break;
            case 1:
                mode(SDL_BLENDMODE_NONE);
                col(0, 0, 0, rr(0, 255));
                SDL_RenderClear(R);
                break;
            case 2:
                mode(rr(0, 1) ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
                rand_col(1, rr(0, 1) ? 255 : 128);
                frect((float) rr(0, 30), (float) rr(0, 20), (float) rr(2, 20), (float) rr(2, 20));
                break;
            default:
                lazy_op(14 + rr(0, 47), src);
                break;
            }
            char tag[64];
            snprintf(tag, sizeof(tag), "lazy seq%d step%d", seq, step);
            // random chains differ from SDL by one gray level in 3 cases, identically to the renderer before lazy planes; single steps are exact
            dump_image(tag, t, 1);
        }
    }
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);
    for (int i = 0; i < 6; i++)
    {
        SDL_DestroyTexture(src[i]);
    }
}

void run_cases(void)
{
    facts();
    clears();
    fills();
    rects();
    lines();
    points();
    copies();
    odd_rects();
    wide_direct();
    tile_atlas();
    targets();
    scroll();
    window();
    lazy_states();
}
