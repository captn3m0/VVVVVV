#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fake_pd.h"
#include "glue.h"
#include "pd_gfx_internal.h"
#include "pd_tone.h"

SDL_Texture* PD_TextureFromMask(int w, int h, uint8_t* bits, int rowbytes, int flags);

static int checks;
static int failures;

void* __libc_calloc(size_t n, size_t m);
static int calloc_fail_in = -1;

// Lets a test make the Nth allocation from now on fail
void* calloc(size_t n, size_t m)
{
    if (calloc_fail_in == 0)
    {
        calloc_fail_in = -1;
        return NULL;
    }
    calloc_fail_in -= calloc_fail_in > 0;
    return __libc_calloc(n, m);
}

#define CHECK(cond, ...)                                  \
    do                                                    \
    {                                                     \
        checks++;                                         \
        if (!(cond))                                      \
        {                                                 \
            failures++;                                   \
            printf("FAIL line %d: ", __LINE__);           \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

static SDL_Texture* target(int w, int h)
{
    return SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h);
}

static uint8_t* gray_of(SDL_Texture* t)
{
    return ((PD_Tex*) t)->g;
}

static uint8_t* alpha_of(SDL_Texture* t)
{
    return ((PD_Tex*) t)->a;
}

static SDL_Texture* indexed_ramp(int flags, SDL_Texture* share)
{
    static const SDL_Color pal[6] = {{0, 0, 0, 0}, {PD_INK_THRESHOLD - 1, PD_INK_THRESHOLD - 1, PD_INK_THRESHOLD - 1, 255}, {PD_INK_THRESHOLD, PD_INK_THRESHOLD, PD_INK_THRESHOLD, 255}, {255, 0, 0, 255}, {20, 20, 20, 255}, {200, 200, 200, 128}};
    if (share)
    {
        return PD_TextureSharingPixels(share, pal, 6, flags);
    }
    uint8_t* idx = (uint8_t*) malloc(6);
    for (int i = 0; i < 6; i++)
    {
        idx[i] = (uint8_t) i;
    }
    return PD_TextureFromIndexed(6, 1, idx, pal, 6, flags);
}

static void test_bands(void)
{
    static const uint8_t bands[] = {PD_TONE_BANDS};
    int prev_edge = -1;
    int prev_level = -1;
    for (unsigned i = 0; i < sizeof(bands); i += 2)
    {
        int lv = bands[i + 1];
        CHECK(bands[i] > prev_edge && lv > prev_level, "band %u ascends (edge %d level %d)", i / 2, bands[i], lv);
        CHECK(lv == 0 || lv == 2 || lv == 4 || lv == 8 || lv == 12 || lv == 16, "band %u uses a clean pattern level %d", i / 2, lv);
        prev_edge = bands[i];
        prev_level = lv;
    }
    CHECK(prev_edge == 255, "last band edge is 255");
    for (unsigned i = 0; i + 2 < sizeof(bands); i += 2)
    {
        CHECK(PD_ToneLevel(bands[i]) == bands[i + 1] && PD_ToneLevel(bands[i] + 1u) == bands[i + 3], "edge %d is inclusive", bands[i]);
    }
    CHECK(PD_ToneLevel(0) == bands[1] && PD_ToneLevel(255) == 16, "ends of the gray range map to the first and last level");
}

static int div255_test(int v)
{
    return (v + 127) / 255;
}

static void test_lineart(void)
{
    static const SDL_Color pal[4] = {{0, 0, 0, 0}, {250, 250, 250, 255}, {10, 10, 10, 255}, {100, 100, 100, 255}};
    uint8_t* idx = (uint8_t*) calloc(16 * 8, 1);
    for (int x = 0; x < 8; x++)
    {
        idx[x] = 1;
    }
    for (int y = 0; y < 8; y++)
    {
        for (int x = 8; x < 16; x++)
        {
            idx[y * 16 + x] = 3;
        }
    }
    SDL_Texture* tex = PD_TextureFromIndexed(16, 8, idx, pal, 4, 0);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_Texture* t = target(32, 8);
    SDL_SetRenderTarget(R, t);
    const SDL_FRect cell0 = {0, 0, 8, 8};
    const SDL_FRect cell1 = {8, 0, 8, 8};
    const SDL_FRect span = {4, 0, 8, 8};
    const SDL_FRect dst = {0, 0, 8, 8};
    SDL_FRect dst2 = {8, 0, 8, 8};
    SDL_SetRenderDrawColor(R, 7, 7, 7, 255);
    SDL_RenderClear(R);
    const uint8_t* g = gray_of(t);
    SDL_RenderTexture(R, tex, &cell0, &dst);
    SDL_RenderTexture(R, tex, &cell1, &dst2);
    CHECK(g[0] == 255 && g[3] == 255, "line-art cell boosts a bright pixel (%d)", g[0]);
    CHECK(g[8 * 3 + 2] == 7, "line-art cell leaves transparent texels alone (%d)", g[8 * 3 + 2]);
    CHECK(g[32 * 0 + 8] == 100 && g[32 * 4 + 12] == 100, "filled cell is not boosted (%d)", g[8]);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, tex, &span, &dst);
    CHECK(g[0] == 250 && g[3] == 250 && g[4] == 100, "rect spanning two cells uses the normal lookup (%d %d)", g[0], g[4]);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, tex, NULL, NULL);
    CHECK(g[0] == 250, "whole-sheet copy uses the normal lookup (%d)", g[0]);
    SDL_SetRenderDrawColor(R, 7, 7, 7, 255);
    SDL_SetTextureColorMod(tex, 140, 140, 140);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, tex, &cell0, &dst);
    CHECK(g[0] == div255_test(250 * 140), "colour mod below the bright edge is applied and not boosted (%d)", g[0]);
    SDL_SetTextureColorMod(tex, 160, 160, 160);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, tex, &cell0, &dst);
    CHECK(g[0] == 255, "colour mod above the bright edge boosts (%d)", g[0]);
    SDL_SetTextureColorMod(tex, 255, 255, 255);
    SDL_Texture* ink = PD_TextureSharingPixels(tex, pal, 4, PD_TEX_INK);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, ink, &cell1, &dst2);
    CHECK(g[8] == 255, "ink textures keep ink behaviour (%d)", g[8]);
}

static void test_ink(void)
{
    SDL_Texture* plain = indexed_ramp(0, NULL);
    SDL_Texture* ink = indexed_ramp(PD_TEX_INK, plain);
    SDL_Texture* t = target(6, 2);
    SDL_SetRenderTarget(R, t);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(R, 7, 7, 7, 255);
    SDL_RenderClear(R);
    SDL_SetTextureBlendMode(ink, SDL_BLENDMODE_BLEND);
    SDL_SetTextureBlendMode(plain, SDL_BLENDMODE_BLEND);
    SDL_FRect d0 = {0, 0, 6, 1};
    SDL_FRect d1 = {0, 1, 6, 1};
    SDL_RenderTexture(R, plain, NULL, &d0);
    SDL_RenderTexture(R, ink, NULL, &d1);
    const uint8_t* g = gray_of(t);
    CHECK(g[0] == 7 && g[1] == PD_INK_THRESHOLD - 1 && g[2] == PD_INK_THRESHOLD && g[4] == 20, "plain texture copies grays unchanged");
    CHECK(g[3] == PD_GrayFormula(255, 0, 0), "plain saturated red keeps its gray %d", g[3]);
    CHECK(g[6 + 0] == 7, "ink keeps transparent texel (%d)", g[6]);
    CHECK(g[6 + 1] == 0, "ink just below the threshold snaps to 0 (%d)", g[7]);
    CHECK(g[6 + 2] == 255, "ink at the threshold snaps to 255 (%d)", g[8]);
    CHECK(g[6 + 3] == 255, "ink red snaps to 255 (%d)", g[9]);
    CHECK(g[6 + 4] == 0, "ink 20 snaps to 0 (%d)", g[10]);
    SDL_SetTextureColorMod(ink, 40, 40, 40);
    SDL_SetRenderDrawColor(R, 7, 7, 7, 255);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, ink, NULL, &d1);
    CHECK(g[6 + 2] == 0 && g[6 + 3] == 0, "ink applies after colour mod (%d %d)", g[8], g[9]);
    SDL_SetTextureColorMod(ink, 255, 255, 255);
    SDL_SetTextureAlphaMod(ink, 100);
    SDL_RenderClear(R);
    SDL_RenderTexture(R, ink, NULL, &d1);
    CHECK(g[6 + 2] == 104, "ink with alpha mod blends the snapped value (%d)", g[8]);
    uint8_t* bits = (uint8_t*) malloc(2);
    bits[0] = 0xA5;
    bits[1] = 0x80;
    SDL_Texture* mask = PD_TextureFromMask(9, 1, bits, 2, PD_TEX_INK);
    SDL_Texture* t2 = target(9, 1);
    SDL_SetRenderTarget(R, t2);
    SDL_SetRenderDrawColor(R, 9, 9, 9, 255);
    SDL_RenderClear(R);
    SDL_SetTextureColorMod(mask, 30, 30, 30);
    SDL_RenderTexture(R, mask, NULL, NULL);
    const uint8_t* g2 = gray_of(t2);
    for (int i = 0; i < 9; i++)
    {
        int want = (0xA580 >> (15 - i)) & 1 ? 0 : 9;
        CHECK(g2[i] == want, "ink mask px %d is %d want %d", i, g2[i], want);
    }
    SDL_SetTextureColorMod(mask, 255, 255, 255);
    SDL_RenderTexture(R, mask, NULL, NULL);
    CHECK(g2[0] == 255 && g2[1] == 9, "white mask draws 255 on set bits only");
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);
    SDL_DestroyTexture(t2);
    SDL_DestroyTexture(plain);
    SDL_DestroyTexture(ink);
    SDL_DestroyTexture(mask);
}

static void test_sharing_and_memory(void)
{
    size_t base = PD_GfxTextureBytes();
    SDL_Texture* a = indexed_ramp(0, NULL);
    SDL_Texture* b = indexed_ramp(0, a);
    SDL_Texture* c = indexed_ramp(PD_TEX_INK, a);
    SDL_DestroyTexture(a);
    SDL_Texture* t = target(6, 1);
    SDL_SetRenderTarget(R, t);
    SDL_SetRenderDrawColor(R, 0, 0, 0, 255);
    SDL_RenderClear(R);
    SDL_SetTextureBlendMode(b, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(R, b, NULL, NULL);
    CHECK(gray_of(t)[2] == PD_INK_THRESHOLD, "shared pixels survive destroying the base");
    SDL_SetTextureBlendMode(c, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(R, c, NULL, NULL);
    CHECK(gray_of(t)[2] == 255, "sharing texture keeps its own palette and flags");
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(b);
    SDL_DestroyTexture(c);
    SDL_DestroyTexture(t);
    CHECK(PD_GfxTextureBytes() == base, "memory returns to baseline (%zu vs %zu)", PD_GfxTextureBytes(), base);
    size_t before = PD_GfxTextureBytes();
    SDL_Texture* big = target(336, 336);
    printf("memory: DIRECT 336x336 = %zu bytes\n", PD_GfxTextureBytes() - before);
    SDL_DestroyTexture(big);
    before = PD_GfxTextureBytes();
    big = target(320, 240);
    printf("memory: DIRECT 320x240 = %zu bytes\n", PD_GfxTextureBytes() - before);
    SDL_DestroyTexture(big);
    before = PD_GfxTextureBytes();
    uint8_t* idx = (uint8_t*) calloc(256 * 256, 1);
    SDL_Color pal[16];
    memset(pal, 255, sizeof(pal));
    SDL_Texture* ix = PD_TextureFromIndexed(256, 256, idx, pal, 16, 0);
    printf("memory: INDEXED 256x256 with 16 colours = %zu bytes (pixels %d)\n", PD_GfxTextureBytes() - before, 256 * 256);
    SDL_DestroyTexture(ix);
    before = PD_GfxTextureBytes();
    uint8_t* bits = (uint8_t*) calloc((size_t) 206 * 1656, 1);
    SDL_Texture* mk = PD_TextureFromMask(1644, 1656, bits, 206, 0);
    printf("memory: MASK 1644x1656 = %zu bytes\n", PD_GfxTextureBytes() - before);
    SDL_DestroyTexture(mk);
    CHECK(PD_GfxTextureBytes() == base, "memory baseline after all");
}

static void test_api(void)
{
    SDL_Texture* t = target(4, 4);
    SDL_Texture* s = indexed_ramp(0, NULL);
    CHECK(SDL_RenderReadPixels(R, NULL) == NULL, "RenderReadPixels returns NULL");
    CHECK(strlen(SDL_GetError()) > 0, "RenderReadPixels sets an error");
    CHECK(!SDL_UpdateTexture(t, NULL, NULL, 0), "UpdateTexture fails");
    SDL_SetRenderTarget(R, t);
    CHECK(!SDL_RenderTextureRotated(R, s, NULL, NULL, 90.0, NULL, SDL_FLIP_NONE), "rotation fails");
    CHECK(SDL_RenderTextureRotated(R, s, NULL, NULL, 0.0, NULL, SDL_FLIP_HORIZONTAL), "flip-only succeeds");
    CHECK(!SDL_SetRenderTarget(R, s), "static texture is not a target");
    CHECK(!SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE + 2), "unsupported blend mode fails");
    CHECK(SDL_GetTextureProperties(NULL) == 0, "properties of NULL texture is 0");
    CHECK(SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 4, 4) == NULL, "static CreateTexture unsupported");
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);
    SDL_DestroyTexture(s);
}

static int popcount_row(const uint8_t* p, int bytes)
{
    int n = 0;
    for (int i = 0; i < bytes; i++)
    {
        n += __builtin_popcount(p[i]);
    }
    return n;
}

static void fill_window(int gray)
{
    SDL_SetRenderTarget(R, NULL);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(R, (Uint8) gray, (Uint8) gray, (Uint8) gray, 255);
    SDL_RenderClear(R);
}

static void test_present(void)
{
    uint8_t* frame = fake_pd_frame();
    memset(frame, 0xAA, 52 * 240);
    fake_pd_marked_reset();
    fill_window(0);
    SDL_RenderPresent(R);
    int s, e;
    fake_pd_last_marked(&s, &e);
    CHECK(fake_pd_marked_calls() == 1 && s == 0 && e == 239, "first present marks all rows (%d calls %d..%d)", fake_pd_marked_calls(), s, e);
    int borders = 1;
    int image_black = 1;
    for (int y = 0; y < 240; y++)
    {
        for (int b = 0; b < 52; b++)
        {
            if ((b < 5 || b >= 45) && frame[y * 52 + b] != 0)
            {
                borders = 0;
            }
            if (b >= 5 && b < 45 && frame[y * 52 + b] != 0)
            {
                image_black = 0;
            }
        }
    }
    CHECK(borders, "borders are black");
    CHECK(image_black, "black window gives black frame");
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    CHECK(fake_pd_marked_calls() == 0, "static screen marks nothing");
    SDL_SetRenderDrawColor(R, 255, 255, 255, 255);
    SDL_FRect px = {0, 100, 1, 1};
    SDL_RenderFillRect(R, &px);
    SDL_RenderPresent(R);
    fake_pd_last_marked(&s, &e);
    CHECK(fake_pd_marked_calls() == 1 && s == 100 && e == 100, "one changed row marks only it (%d..%d)", s, e);
    CHECK(frame[100 * 52 + 5] == 0x80 || frame[100 * 52 + 5] == 0x00, "pixel 0 maps to byte 5 msb");
    SDL_SetRenderDrawColor(R, 255, 255, 255, 255);
    SDL_FRect px2 = {319, 239, 1, 1};
    SDL_RenderFillRect(R, &px2);
    SDL_FRect px3 = {0, 7, 8, 1};
    SDL_RenderFillRect(R, &px3);
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    fake_pd_last_marked(&s, &e);
    CHECK(fake_pd_marked_calls() == 2 && s == 239 && e == 239, "two changed rows far apart are marked separately (%d..%d)", s, e);
    CHECK(frame[7 * 52 + 5] == 0xFF, "white 8px run sets a full byte (%02x)", frame[7 * 52 + 5]);
    CHECK((frame[239 * 52 + 44] & 1) == 1, "last pixel is byte 44 lsb");
    CHECK(frame[7 * 52 + 4] == 0 && frame[7 * 52 + 45] == 0, "borders untouched by image rows");
    for (int g = 0; g < 256; g += 5)
    {
        fill_window(g);
        PD_GfxInvalidate();
        SDL_RenderPresent(R);
        int white = 0;
        int total = 0;
        for (int y = 0; y < 240; y++)
        {
            white += popcount_row(frame + y * 52 + 5, 40);
            total += 320;
        }
        int per16 = white * 16 / total;
        CHECK(per16 == PD_ToneLevel((unsigned) g), "flat gray %d dithers to %d/16 white (got %d)", g, PD_ToneLevel((unsigned) g), per16);
    }
    fill_window(255);
    PD_GfxInvalidate();
    SDL_RenderPresent(R);
    CHECK(frame[10 * 52 + 20] == 0xFF && frame[10 * 52 + 4] == 0, "white fills image bytes, borders stay black");
    fill_window(128);
    PD_GfxInvalidate();
    SDL_RenderPresent(R);
    int periodic = 1;
    for (int y = 0; y < 236; y++)
    {
        for (int b = 5; b < 45; b++)
        {
            if (frame[y * 52 + b] != frame[(y + 4) * 52 + b])
            {
                periodic = 0;
            }
        }
    }
    CHECK(periodic, "flat tone is a regular 4-row pattern");
}

static const uint8_t bayer_ref[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

static void ref_row(const uint8_t* g, int y, uint8_t* out)
{
    for (int b = 0; b < 40; b++)
    {
        int v = 0;
        for (int k = 0; k < 8; k++)
        {
            int x = b * 8 + k;
            v = (v << 1) | (PD_ToneLevel(g[x]) > bayer_ref[(y & 3) * 4 + (x & 3)]);
        }
        out[b] = (uint8_t) v;
    }
}

static int frame_matches(const uint8_t* g)
{
    const uint8_t* frame = fake_pd_frame();
    uint8_t r[40];
    for (int y = 0; y < 240; y++)
    {
        ref_row(g + y * 320, y, r);
        if (memcmp(r, frame + y * 52 + 5, 40) != 0)
        {
            return 0;
        }
    }
    return 1;
}

static void present_skip_checks(const char* tag)
{
    uint8_t* g = PD_GfxWindowTexture()->g;
    uint8_t* frame = fake_pd_frame();
    int s, e;
    srand(1234);
    for (int i = 0; i < 320 * 240; i++)
    {
        g[i] = (uint8_t) rand();
    }
    memset(frame, 0xAA, 52 * 240);
    PD_GfxInvalidate();
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    fake_pd_last_marked(&s, &e);
    CHECK(fake_pd_marked_calls() == 1 && s == 0 && e == 239 && frame_matches(g), "%s: invalidated present converts and reports everything", tag);
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    CHECK(fake_pd_marked_calls() == 0 && frame_matches(g), "%s: unchanged screen reports nothing", tag);
    g[91 * 320 + 3] ^= 1;
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    CHECK(frame_matches(g), "%s: display equals reference after a small edit", tag);
    int bit_before_row = 120;
    memset(g + bit_before_row * 320, 0, 320);
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    fake_pd_last_marked(&s, &e);
    CHECK(fake_pd_marked_calls() == 1 && s <= bit_before_row && e >= bit_before_row && frame_matches(g), "%s: edited row reported (%d..%d)", tag, s, e);
    memset(g + 33 * 320, 255, 320);
    memset(g + 33 * 320 + 100, 0, 8);
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    fake_pd_last_marked(&s, &e);
    CHECK(fake_pd_marked_calls() == 1 && s == 33 && e == 33 && frame_matches(g), "%s: one changed row reports only that row (%d..%d)", tag, s, e);
    uint8_t* row = g + 200 * 320;
    uint8_t saved = row[5];
    int flipped = 0;
    for (int v = 0; v < 256 && !flipped; v++)
    {
        if (v != saved && PD_ToneLevel((unsigned) v) == PD_ToneLevel(saved))
        {
            row[5] = (uint8_t) v;
            flipped = 1;
        }
    }
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    CHECK(!flipped || (fake_pd_marked_calls() == 0 && frame_matches(g)), "%s: gray change with the same dithered bits reports nothing", tag);
    PD_GfxInvalidate();
    memset(frame, 0x55, 52 * 240);
    fake_pd_marked_reset();
    SDL_RenderPresent(R);
    fake_pd_last_marked(&s, &e);
    CHECK(fake_pd_marked_calls() == 1 && s == 0 && e == 239 && frame_matches(g) && frame[0] == 0 && frame[52 * 239 + 51] == 0, "%s: invalidate forces a full conversion of unchanged content", tag);
    int bad = 0;
    for (int it = 0; it < 300; it++)
    {
        int n = 1 + rand() % 4;
        for (int k = 0; k < n; k++)
        {
            int y = rand() % 240;
            int x = rand() % 320;
            int w = 1 + rand() % (320 - x);
            memset(g + y * 320 + x, rand() % 3 == 0 ? rand() & 255 : (rand() & 1) * 255, (size_t) w);
        }
        if (it % 50 == 49)
        {
            PD_GfxInvalidate();
        }
        SDL_RenderPresent(R);
        if (!frame_matches(g))
        {
            bad++;
        }
    }
    CHECK(bad == 0, "%s: %d of 300 random incremental presents differ from a full conversion", tag, bad);
}

static void test_present_skip(void)
{
    present_skip_checks("row hashes");
    PD_GfxShutdown();
    PD_GfxInit();
    R = PD_GfxRenderer();
}

static void test_properties(void)
{
    const char* names[4] = {SDL_PROP_TEXTURE_FORMAT_NUMBER, SDL_PROP_TEXTURE_ACCESS_NUMBER, SDL_PROP_TEXTURE_WIDTH_NUMBER, SDL_PROP_TEXTURE_HEIGHT_NUMBER};
    Sint64 want[4] = {SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 7, 5};
    SDL_Texture* t = target(7, 5);
    SDL_Texture* u = indexed_ramp(0, NULL);
    SDL_PropertiesID p = SDL_GetTextureProperties(t);
    CHECK(p != 0, "properties id for a texture is not 0");
    for (int i = 0; i < 4; i++)
    {
        char copy[40];
        snprintf(copy, sizeof(copy), "%s", names[i]);
        CHECK(SDL_GetNumberProperty(p, names[i], -9) == want[i], "literal name %d", i);
        CHECK(SDL_GetNumberProperty(p, copy, -9) == want[i], "copied name %d at another address", i);
        CHECK(SDL_GetNumberProperty(p, copy + 1, -9) == -9, "name %d without its first character is unknown", i);
        copy[strlen(copy) - 1] ^= 1;
        CHECK(SDL_GetNumberProperty(p, copy, -9) == -9, "name %d with the last character changed is unknown", i);
        snprintf(copy, sizeof(copy), "%s ", names[i]);
        CHECK(SDL_GetNumberProperty(p, copy, -9) == -9, "name %d with a trailing space is unknown", i);
    }
    CHECK(SDL_GetNumberProperty(p, "SDL.texture.depth", -9) == -9, "unknown name gives the default");
    CHECK(SDL_GetNumberProperty(p, "", -9) == -9, "empty name gives the default");
    CHECK(SDL_GetNumberProperty(p, NULL, -9) == -9, "NULL name gives the default");
    CHECK(SDL_GetNumberProperty(0, SDL_PROP_TEXTURE_WIDTH_NUMBER, -9) == -9, "zero id gives the default");
    CHECK(SDL_GetNumberProperty(9, SDL_PROP_TEXTURE_WIDTH_NUMBER, -9) == -9, "id past the table gives the default");
    CHECK(SDL_GetNumberProperty(0xFFFFFFFFu, SDL_PROP_TEXTURE_WIDTH_NUMBER, -9) == -9, "huge id gives the default");
    SDL_PropertiesID q = SDL_GetTextureProperties(u);
    CHECK(q != p && SDL_GetNumberProperty(q, SDL_PROP_TEXTURE_ACCESS_NUMBER, -9) == SDL_TEXTUREACCESS_STATIC, "second texture has its own id and access");
    CHECK(SDL_GetNumberProperty(p, SDL_PROP_TEXTURE_WIDTH_NUMBER, -9) == 7, "first id still resolves");
    SDL_DestroyTexture(t);
    for (int i = 0; i < 4; i++)
    {
        CHECK(SDL_GetNumberProperty(p, names[i], -9) == -9, "destroyed texture's id gives the default for name %d", i);
    }
    SDL_DestroyTexture(u);
}

static void test_dump(void)
{
    fill_window(77);
    const char* path = "gfx_dump_test.pgm";
    CHECK(PD_GfxDumpWindowGray(path) == 0, "dump arms");
    SDL_RenderPresent(R);
    FILE* f = fopen(path, "rb");
    char head[16] = {0};
    CHECK(f && fread(head, 1, 15, f) == 15 && memcmp(head, "P5\n320 240\n255\n", 15) == 0, "pgm header");
    uint8_t px[2] = {0, 0};
    CHECK(f && fread(px, 1, 2, f) == 2 && px[0] == 77 && px[1] == 77, "pgm body holds gray");
    if (f)
    {
        fclose(f);
    }
    remove(path);
}

static int gray_at(SDL_Texture* t, int x)
{
    PD_GfxSettle((PD_Tex*) t);
    return PD_TexGray((PD_Tex*) t, (size_t) x);
}

static int alpha_at(SDL_Texture* t, int x)
{
    PD_GfxSettle((PD_Tex*) t);
    return PD_TexAlpha((PD_Tex*) t, (size_t) x);
}

static void use(SDL_Texture* t, int mode, int r, int a)
{
    SDL_SetRenderTarget(R, t);
    SDL_SetRenderDrawBlendMode(R, (SDL_BlendMode) mode);
    SDL_SetRenderDrawColor(R, (Uint8) r, (Uint8) r, (Uint8) r, (Uint8) a);
}

// Planes are allocated on first write, and alpha only while a pixel may be translucent.
static void test_lazy_planes(void)
{
    const size_t hdr = sizeof(PD_Tex);
    const int W = 32, H = 24;
    const size_t n = (size_t) W * H;
    const size_t base = PD_GfxTextureBytes();
    const SDL_FRect part = {4, 4, 8, 8};
    SDL_Texture* blank = target(W, H);
    PD_Tex* pb = (PD_Tex*) blank;
    CHECK(PD_GfxTextureBytes() == base + hdr, "a new target costs only its header (%zu)", PD_GfxTextureBytes() - base);
    CHECK(!pb->g && !pb->a && !pb->opaque, "a new target has no planes and no opaque flag");
    CHECK(gray_at(blank, 5) == 0 && alpha_at(blank, 5) == 0, "a never-written target reads as transparent black");

    SDL_Texture* d = target(W, H);
    use(d, SDL_BLENDMODE_NONE, 77, 255);
    SDL_RenderClear(R);
    PD_Tex* pd_ = (PD_Tex*) d;
    CHECK(pd_->g && !pd_->a && pd_->opaque, "an opaque clear allocates gray only");
    CHECK(PD_GfxTextureBytes() == base + 2 * hdr + n, "opaque clear costs one plane (%zu)", PD_GfxTextureBytes() - base);
    CHECK(gray_at(d, 9) == 77 && alpha_at(d, 9) == 255, "an opaque target without alpha reads as 255");
    SDL_SetTextureBlendMode(blank, SDL_BLENDMODE_BLEND);
    SDL_RenderTexture(R, blank, NULL, &part);
    CHECK(pd_->opaque && !pd_->a && gray_at(d, 4 * W + 4) == 77, "never-written source blends to nothing");
    SDL_SetTextureAlphaMod(blank, 100);
    SDL_SetTextureColorMod(blank, 40, 40, 40);
    SDL_RenderTexture(R, blank, NULL, &part);
    CHECK(pd_->opaque && !pd_->a && gray_at(d, 4 * W + 4) == 77, "modulated never-written source still draws nothing");
    CHECK(!pb->g && !pb->a && PD_GfxTextureBytes() == base + 2 * hdr + n, "reading a never-written source allocates nothing");
    SDL_SetTextureBlendMode(blank, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(R, blank, NULL, &part);
    CHECK(!pd_->opaque && pd_->a, "unblended never-written source makes the target translucent");
    CHECK(PD_GfxTextureBytes() == base + 2 * hdr + 2 * n, "alpha plane appears (%zu)", PD_GfxTextureBytes() - base);
    CHECK(gray_at(d, 4 * W + 4) == 0 && alpha_at(d, 4 * W + 4) == 0 && gray_at(d, 11 * W + 11) == 0 && alpha_at(d, 11 * W + 11) == 0, "the covered rect is transparent black");
    CHECK(gray_at(d, 12 * W + 12) == 77 && alpha_at(d, 12 * W + 12) == 255 && alpha_at(d, 3 * W + 4) == 255, "the rest keeps 77 and alpha 255");
    CHECK(!pb->g && !pb->a, "the source stays unallocated");

    use(d, SDL_BLENDMODE_NONE, 10, 255);
    SDL_RenderClear(R);
    CHECK(pd_->opaque && !pd_->a && alpha_at(d, 7) == 255 && PD_GfxTextureBytes() == base + 2 * hdr + n, "an opaque clear drops the alpha plane");
    use(d, SDL_BLENDMODE_BLEND, 200, 128);
    SDL_RenderFillRect(R, &part);
    CHECK(pd_->opaque && alpha_at(d, 4 * W + 4) == 255 && gray_at(d, 4 * W + 4) != 10, "translucent blend onto an opaque target keeps it opaque");
    use(d, SDL_BLENDMODE_NONE, 90, 100);
    SDL_RenderFillRect(R, &part);
    CHECK(!pd_->opaque && alpha_at(d, 4 * W + 4) == 100 && alpha_at(d, 20) == 255, "a translucent unblended fill clears the flag");
    use(d, SDL_BLENDMODE_NONE, 0, 0);
    SDL_RenderClear(R);
    CHECK(!pd_->opaque && alpha_at(d, 3) == 0 && alpha_at(d, 600) == 0, "a transparent clear zeroes alpha");
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(d);
    SDL_DestroyTexture(blank);
    CHECK(PD_GfxTextureBytes() == base, "memory returns to baseline after never-written tests (%zu)", PD_GfxTextureBytes() - base);

    SDL_Texture* t = target(W, H);
    use(t, SDL_BLENDMODE_BLEND, 50, 0);
    SDL_RenderFillRect(R, NULL);
    SDL_RenderLine(R, 0, 0, 30, 20);
    SDL_RenderPoint(R, 3, 3);
    use(t, SDL_BLENDMODE_BLEND, 50, 255);
    SDL_FRect off = {W + 5, H + 5, 4, 4};
    SDL_RenderFillRect(R, &off);
    SDL_RenderPoint(R, -3, 2);
    CHECK(PD_GfxTextureBytes() == base + hdr && !((PD_Tex*) t)->g, "invisible and clipped draws allocate nothing");
    SDL_RenderFillRect(R, &part);
    CHECK(((PD_Tex*) t)->g && ((PD_Tex*) t)->a && !((PD_Tex*) t)->opaque, "a visible draw on a blank target creates both planes");
    CHECK(PD_GfxTextureBytes() == base + hdr + 2 * n, "both planes counted (%zu)", PD_GfxTextureBytes() - base);
    CHECK(gray_at(t, 5 * W + 5) == 50 && alpha_at(t, 5 * W + 5) == 255 && alpha_at(t, 0) == 0 && gray_at(t, 0) == 0, "only the rect is written");
    use(t, SDL_BLENDMODE_NONE, 0, 0);
    SDL_RenderClear(R);
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);

    t = target(W, H);
    use(t, SDL_BLENDMODE_NONE, 0, 0);
    SDL_RenderClear(R);
    CHECK(PD_GfxTextureBytes() == base + hdr + 2 * n && !((PD_Tex*) t)->opaque, "a transparent clear of a blank target creates both planes");
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);

    SDL_Texture* src = indexed_ramp(0, NULL);
    SDL_Texture* opq = target(W, H);
    SDL_Texture* dst = target(W, H);
    use(opq, SDL_BLENDMODE_NONE, 120, 255);
    SDL_RenderClear(R);
    use(dst, SDL_BLENDMODE_NONE, 0, 0);
    SDL_RenderClear(R);
    SDL_SetTextureBlendMode(opq, SDL_BLENDMODE_BLEND);
    SDL_RenderTexture(R, opq, NULL, &part);
    CHECK(alpha_at(dst, 4 * W + 4) == 255 && gray_at(dst, 4 * W + 4) == 120 && alpha_at(dst, 3 * W + 3) == 0, "an opaque source without alpha blends in as 255");
    SDL_SetTextureBlendMode(opq, SDL_BLENDMODE_NONE);
    SDL_SetTextureAlphaMod(opq, 128);
    SDL_RenderTexture(R, opq, NULL, &part);
    CHECK(alpha_at(dst, 4 * W + 4) == 128, "alpha mod applies to a source without an alpha plane");
    SDL_SetTextureAlphaMod(opq, 255);
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(dst);
    size_t before = PD_GfxTextureBytes();

    SDL_SetTextureBlendMode(src, SDL_BLENDMODE_BLEND);
    SDL_FRect row = {2, 2, 6, 1};
    use(opq, SDL_BLENDMODE_BLEND, 120, 255);
    SDL_RenderTexture(R, src, NULL, &row);
    CHECK(((PD_Tex*) opq)->opaque && !((PD_Tex*) opq)->a && PD_GfxTextureBytes() == before, "a translucent blended sprite leaves an opaque target opaque");
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(R, 30, 30, 30, 255);
    SDL_RenderFillRect(R, &part);
    CHECK(((PD_Tex*) opq)->opaque && !((PD_Tex*) opq)->a && PD_GfxTextureBytes() == before, "an opaque unblended fill needs no alpha");
    SDL_SetTextureBlendMode(src, SDL_BLENDMODE_NONE);
    SDL_RenderTexture(R, src, NULL, &row);
    CHECK(!((PD_Tex*) opq)->opaque && ((PD_Tex*) opq)->a && PD_GfxTextureBytes() == before + n, "an unblended translucent sprite creates the alpha plane");
    CHECK(alpha_at(opq, 2 * W + 2) == 0 && alpha_at(opq, 2 * W + 3) == 255 && alpha_at(opq, 2 * W + 7) == 128 && alpha_at(opq, 2 * W + 8) == 255 && alpha_at(opq, 0) == 255, "plane starts at 255 and takes the sprite's alpha");
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(opq);
    SDL_DestroyTexture(src);
    CHECK(PD_GfxTextureBytes() == base, "memory returns to baseline (%zu)", PD_GfxTextureBytes() - base);

    t = target(W, H);
    int errors = fake_pd_errors();
    use(t, SDL_BLENDMODE_NONE, 5, 255);
    calloc_fail_in = 0;
    CHECK(!SDL_RenderClear(R) && fake_pd_errors() == errors + 1 && strstr(fake_pd_last_error(), "out of memory"), "a failed gray plane ends in system->error: %s", fake_pd_last_error());
    CHECK(PD_GfxTextureBytes() == base + hdr && !((PD_Tex*) t)->g, "nothing leaks after a failed clear");
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    calloc_fail_in = 1;
    SDL_RenderFillRect(R, &part);
    CHECK(fake_pd_errors() == errors + 2 && PD_GfxTextureBytes() == base + hdr && !((PD_Tex*) t)->g && !((PD_Tex*) t)->a, "a failed alpha plane releases the gray plane again");
    SDL_RenderClear(R);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_RenderClear(R);
    SDL_SetRenderDrawColor(R, 5, 5, 5, 200);
    calloc_fail_in = 0;
    SDL_RenderFillRect(R, &part);
    CHECK(fake_pd_errors() == errors + 3 && ((PD_Tex*) t)->opaque && !((PD_Tex*) t)->a, "a failed transition leaves the opaque state intact");
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(t);
    CHECK(PD_GfxTextureBytes() == base, "memory baseline after failures (%zu)", PD_GfxTextureBytes() - base);
}

static void test_opaque_flag(void)
{
    SDL_Texture* a = target(8, 8);
    SDL_Texture* b = target(8, 8);
    SDL_SetRenderTarget(R, a);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(R, 100, 100, 100, 255);
    SDL_RenderClear(R);
    CHECK(((PD_Tex*) a)->opaque == 1, "opaque clear sets flag");
    SDL_SetRenderDrawColor(R, 10, 10, 10, 128);
    SDL_FRect r = {1, 1, 2, 2};
    SDL_RenderFillRect(R, &r);
    CHECK(((PD_Tex*) a)->opaque == 0 && alpha_of(a)[9] == 128, "translucent NONE write clears flag and writes alpha");
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(R, 10, 10, 10, 255);
    SDL_RenderFillRect(R, &r);
    CHECK(alpha_of(a)[9] == 255, "opaque BLEND fill restores alpha");
    SDL_SetRenderTarget(R, b);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(R, 0, 0, 0, 0);
    SDL_RenderClear(R);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    SDL_SetTextureBlendMode(a, SDL_BLENDMODE_BLEND);
    SDL_RenderTexture(R, a, NULL, NULL);
    CHECK(((PD_Tex*) b)->opaque == 0 && alpha_of(b)[0] == 255, "opaque source over transparent target gives alpha 255");
    SDL_SetRenderTarget(R, NULL);
    SDL_DestroyTexture(a);
    SDL_DestroyTexture(b);
}

int pd_only_tests(void)
{
    test_bands();
    test_lineart();
    test_ink();
    test_sharing_and_memory();
    test_api();
    test_present();
    test_present_skip();
    test_properties();
    test_dump();
    test_opaque_flag();
    test_lazy_planes();
    printf("pd-only: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
