#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fake_pd.h"
#include "glue.h"
#include "pd_gfx_internal.h"

SDL_Renderer* R;
static FILE* out;

SDL_Texture* make_static(int w, int h, const uint8_t* rgba, int kind, int flags)
{
    if (kind == TEX_MASK)
    {
        int rb = (w + 7) / 8;
        uint8_t* bits = (uint8_t*) calloc((size_t) rb * (size_t) h, 1);
        for (int y = 0; y < h; y++)
        {
            for (int x = 0; x < w; x++)
            {
                if (rgba[(y * w + x) * 4 + 3])
                {
                    bits[y * rb + (x >> 3)] |= (uint8_t) (0x80 >> (x & 7));
                }
            }
        }
        return PD_TextureFromMask(w, h, bits, rb, flags);
    }
    SDL_Color pal[256];
    int n = 0;
    uint8_t* idx = (uint8_t*) malloc((size_t) w * (size_t) h);
    for (int i = 0; i < w * h; i++)
    {
        const uint8_t* p = rgba + i * 4;
        int k;
        for (k = 0; k < n; k++)
        {
            if (pal[k].r == p[0] && pal[k].g == p[1] && pal[k].b == p[2] && pal[k].a == p[3])
            {
                break;
            }
        }
        if (k == n)
        {
            pal[n].r = p[0];
            pal[n].g = p[1];
            pal[n].b = p[2];
            pal[n].a = p[3];
            n++;
        }
        idx[i] = (uint8_t) k;
    }
    return PD_TextureFromIndexed(w, h, idx, pal, n, flags);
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
    PD_GfxSettle((PD_Tex*) tex);
    const PD_Tex* t = tex ? (const PD_Tex*) tex : PD_GfxWindowTexture();
    int32_t wh[2] = {t->w, t->h};
    rec_head('I', tol, name);
    fwrite(wh, 4, 2, out);
    for (int i = 0; i < t->w * t->h; i++)
    {
        uint8_t px[4] = {PD_TexGray(t, (size_t) i), PD_TexGray(t, (size_t) i), PD_TexGray(t, (size_t) i), PD_TexAlpha(t, (size_t) i)};
        fwrite(px, 1, 4, out);
    }
}

void dump_fact(const char* name, long long value)
{
    rec_head('F', 0, name);
    fwrite(&value, 8, 1, out);
}

int pd_only_tests(void);
int run_bench(void);

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        return 2;
    }
    fake_pd_init();
    PD_GfxInit();
    R = PD_GfxRenderer();
    if (strcmp(argv[1], "diff") == 0)
    {
        out = fopen(argv[2], "wb");
        run_cases();
        fclose(out);
        return 0;
    }
    if (strcmp(argv[1], "only") == 0)
    {
        return pd_only_tests();
    }
    return run_bench();
}
