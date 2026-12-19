#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <string>
#include <vector>
#include <algorithm>
#include <dirent.h>

#define LODEPNG_NO_COMPILE_CPP
extern "C"
{
#include "lodepng.h"
}

#include "pd_port.h"
#include "GraphicsUtil.h"

SDL_Texture* PD_LoadImageTexture(const char* filename, int loadtype);
bool PD_LoadImageVariants(const char* filename, SDL_Texture** c, SDL_Texture** w, SDL_Texture** g);
bool PD_LoadSpritesImage(const char* filename, SDL_Texture** texture, SDL_Surface** surface);
SDL_Surface* PD_LoadSurface(const char* filename);
SDL_Texture* PD_TextureFromSurface(SDL_Surface* surface, int loadtype);
bool pd_img_load(const unsigned char* png, size_t len, unsigned variants, SDL_Texture** out, SDL_Surface** surf);

static std::string g_gfx, g_fonts;

static size_t g_live, g_peak;
struct Hdr { size_t size; size_t pad; };

extern "C" void* lodepng_malloc(size_t n)
{
    Hdr* h = (Hdr*)malloc(sizeof(Hdr) + n);
    h->size = n;
    g_live += n;
    if (g_live > g_peak) g_peak = g_live;
    return h + 1;
}
extern "C" void lodepng_free(void* p)
{
    if (!p) return;
    Hdr* h = (Hdr*)p - 1;
    g_live -= h->size;
    free(h);
}
extern "C" void* lodepng_realloc(void* p, size_t n)
{
    if (!p) return lodepng_malloc(n);
    Hdr* h = (Hdr*)p - 1;
    g_live += n;
    g_live -= h->size;
    if (g_live > g_peak) g_peak = g_live;
    Hdr* r = (Hdr*)realloc(h, sizeof(Hdr) + n);
    r->size = n;
    return r + 1;
}

struct FakeTex
{
    SDL_Texture t;
    bool mask;
    int w, h, flags, rowbytes, n;
    uint8_t* data;
    bool owner;
    SDL_Color pal[256];
};
static std::vector<FakeTex*> g_tex;
int vlog_dummy;

PlaydateAPI* pd;
extern "C" SDL_Texture* PD_TextureFromIndexed(int w, int h, uint8_t* idx, const SDL_Color* pal, int n, int flags)
{
    FakeTex* t = new FakeTex();
    t->mask = false; t->w = w; t->h = h; t->flags = flags; t->n = n; t->data = idx; t->owner = true;
    memcpy(t->pal, pal, n * sizeof(SDL_Color));
    g_tex.push_back(t);
    return &t->t;
}
extern "C" SDL_Texture* PD_TextureSharingPixels(SDL_Texture* base, const SDL_Color* pal, int n, int flags)
{
    FakeTex* b = (FakeTex*)base;
    FakeTex* t = new FakeTex();
    t->mask = false; t->w = b->w; t->h = b->h; t->flags = flags; t->n = n; t->data = b->data; t->owner = false;
    memcpy(t->pal, pal, n * sizeof(SDL_Color));
    g_tex.push_back(t);
    return &t->t;
}
extern "C" SDL_Texture* PD_TextureFromMask(int w, int h, uint8_t* bits, int rowbytes, int flags)
{
    FakeTex* t = new FakeTex();
    t->mask = true; t->w = w; t->h = h; t->flags = flags; t->rowbytes = rowbytes; t->data = bits; t->owner = true; t->n = 0;
    g_tex.push_back(t);
    return &t->t;
}
static size_t tex_retained_extra(void)
{
    size_t b = 0;
    for (FakeTex* t : g_tex) b += t->n * 4;
    return b;
}
static void free_textures(void)
{
    for (FakeTex* t : g_tex)
    {
        if (t->owner) lodepng_free(t->data);
        delete t;
    }
    g_tex.clear();
}

void FILESYSTEM_loadAssetToMemory(const char* name, unsigned char** mem, size_t* len)
{
    std::string n = name;
    std::string base = n.substr(n.find('/') + 1);
    std::string path = (n.compare(0, 6, "fonts/") == 0 ? g_fonts : g_gfx) + "/" + base;
    *mem = NULL;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    *mem = (unsigned char*)lodepng_malloc(sz);
    *len = fread(*mem, 1, sz, f);
    fclose(f);
}

static int g_fail;
#define CHECK(cond, ...) do { if (!(cond)) { g_fail++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static SDL_Color ref_xform(SDL_Color color, int type)
{
    if (type == 1)
    {
        color.r = 255; color.g = 255; color.b = 255;
    }
    else if (type == 2)
    {
        Uint8 r = color.r * 0.299;
        Uint8 g = color.g * 0.587;
        Uint8 b = color.b * 0.114;
        const double gray = floor(r + g + b + 0.5);
        color.r = gray; color.g = gray; color.b = gray;
    }
    return color;
}

struct Ref
{
    unsigned w, h;
    unsigned char* px;
    int colors;
};

static bool load_ref(const unsigned char* png, size_t len, Ref* r)
{
    r->px = NULL;
    if (lodepng_decode32(&r->px, &r->w, &r->h, png, len)) return false;
    std::vector<uint32_t> v((size_t)r->w * r->h);
    memcpy(v.data(), r->px, v.size() * 4);
    std::sort(v.begin(), v.end());
    r->colors = (int)(std::unique(v.begin(), v.end()) - v.begin());
    return true;
}

static SDL_Color ref_at(const Ref& r, int x, int y)
{
    const unsigned char* p = r.px + 4 * ((size_t)y * r.w + x);
    SDL_Color c = {p[0], p[1], p[2], p[3]};
    return c;
}

static long g_thresholded;

// returns mismatch count
static long verify_tex(FakeTex* t, int type, const Ref& r, const char* label)
{
    long bad = 0;
    CHECK(t->w == (int)r.w && t->h == (int)r.h, "%s size", label);
    if (t->mask) CHECK((t->flags & PD_TEX_INK) != 0, "%s mask without INK", label);
    if (type == 1) CHECK((t->flags & PD_TEX_INK) != 0, "%s white without INK", label);
    if (type != 1 && !t->mask) CHECK((t->flags & PD_TEX_INK) == 0, "%s colour tex with INK", label);
    for (int y = 0; y < (int)r.h; y++)
    {
        for (int x = 0; x < (int)r.w; x++)
        {
            SDL_Color e = ref_xform(ref_at(r, x, y), type);
            SDL_Color g;
            if (t->mask)
            {
                bool on = (t->data[(size_t)y * t->rowbytes + (x >> 3)] >> (7 - (x & 7))) & 1;
                g.r = g.g = g.b = on ? 255 : 0;
                g.a = on ? 255 : 0;
                if (e.a == 0) { if (on) bad++; continue; }
                if (on && e.a > 0 && e.a < 255 && type == 1) { g_thresholded++; continue; }
                if (!on || e.a != 255 || e.r != 255 || e.g != 255 || e.b != 255) bad++;
            }
            else
            {
                CHECK(t->data[(size_t)y * t->w + x] < t->n, "%s index out of palette", label);
                g = t->pal[t->data[(size_t)y * t->w + x]];
                if (g.r != e.r || g.g != e.g || g.b != e.b || g.a != e.a) bad++;
            }
        }
    }
    if (t->mask && (r.w & 7))
    {
        for (int y = 0; y < (int)r.h; y++)
        {
            uint8_t last = t->data[(size_t)y * t->rowbytes + t->rowbytes - 1];
            if (last & (0xff >> (r.w & 7))) { bad++; break; }
        }
    }
    return bad;
}

static long verify_surface(SDL_Surface* s, const Ref& r, const char* label)
{
    long bad = 0;
    CHECK(s && s->w == (int)r.w && s->h == (int)r.h && s->format == (SDL_PixelFormat)0x13000801u, "%s surface header", label);
    for (int y = 0; y < (int)r.h; y++)
    {
        for (int x = 0; x < (int)r.w; x++)
        {
            SDL_Color e = ref_at(r, x, y);
            SDL_Color g = ReadPixel(s, x, y);
            if (g.r != e.r || g.g != e.g || g.b != e.b || g.a != e.a) bad++;
        }
    }
    return bad;
}

static void expect_clean(size_t base)
{
    free_textures();
    CHECK(g_live == base, "leak: %zu bytes", g_live - base);
}

static void check_all_variants(const unsigned char* png, size_t len, const char* label)
{
    Ref r;
    if (!load_ref(png, len, &r)) { CHECK(false, "%s reference decode", label); return; }
    size_t base = g_live;
    SDL_Texture* out[3] = {};
    SDL_Surface* surf = NULL;
    bool ok = pd_img_load(png, len, 7, out, &surf);
    CHECK(ok, "%s load all", label);
    for (int t = 0; t < 3; t++)
    {
        CHECK(out[t] != NULL, "%s variant %d missing", label, t);
        if (out[t]) CHECK(verify_tex((FakeTex*)out[t], t, r, label) == 0, "%s variant %d mismatch", label, t);
    }
    CHECK(verify_surface(surf, r, label) == 0, "%s surface mismatch", label);
    SDL_DestroySurface(surf);
    expect_clean(base);
    for (int t = 0; t < 3; t++)
    {
        SDL_Texture* o[3] = {};
        ok = pd_img_load(png, len, 1u << t, o, NULL);
        CHECK(ok && o[t], "%s single %d", label, t);
        if (o[t]) CHECK(verify_tex((FakeTex*)o[t], t, r, label) == 0, "%s single variant %d mismatch", label, t);
        expect_clean(base);
    }
    lodepng_free(r.px);
}

struct Req
{
    const char* file;
    unsigned mask;
    bool sprites;
};

static const Req kReq[] = {
    {"tiles", 7, false}, {"tiles2", 5, false}, {"entcolours", 5, false},
    {"sprites", 2, true}, {"flipsprites", 2, true},
    {"tiles3", 1, false}, {"teleporter", 2, false}, {"levelcomplete", 1, false},
    {"minimap", 1, false}, {"covered", 1, false}, {"elephant", 2, false},
    {"gamecomplete", 1, false}, {"fliplevelcomplete", 1, false}, {"flipgamecomplete", 1, false},
    {"site", 2, false}, {"site2", 2, false}, {"site3", 2, false}, {"ending", 1, false}, {"site4", 2, false},
};

static size_t g_total_retained, g_max_peak, g_font_retained, g_gfx_retained;

static void run_request(const std::string& name, const char* tag, unsigned mask, bool sprites, bool isfont)
{
    std::string path = name;
    unsigned char* file = NULL;
    size_t len;
    FILESYSTEM_loadAssetToMemory(path.c_str(), &file, &len);
    Ref r;
    CHECK(file && load_ref(file, len, &r), "%s ref", path.c_str());
    lodepng_free(file);
    size_t base = g_live;
    g_peak = g_live;
    SDL_Texture* out[3] = {};
    SDL_Surface* surf = NULL;
    bool ok;
    if (sprites) ok = PD_LoadSpritesImage(path.c_str(), &out[1], &surf);
    else if (__builtin_popcount(mask) == 1)
    {
        int t = __builtin_ctz(mask);
        out[t] = PD_LoadImageTexture(path.c_str(), t);
        ok = out[t] != NULL;
    }
    else ok = PD_LoadImageVariants(path.c_str(), (mask & 1) ? &out[0] : NULL, (mask & 2) ? &out[1] : NULL, (mask & 4) ? &out[2] : NULL);
    size_t retained = g_live - base + tex_retained_extra();
    size_t peak = g_peak - base;
    CHECK(ok, "%s request load", path.c_str());
    char kinds[8] = "";
    int nk = 0;
    for (int t = 0; t < 3; t++)
    {
        if (!(mask & (1u << t))) continue;
        CHECK(out[t] != NULL, "%s variant %d null", path.c_str(), t);
        if (!out[t]) continue;
        long bad = verify_tex((FakeTex*)out[t], t, r, path.c_str());
        CHECK(bad == 0, "%s variant %d: %ld mismatches", path.c_str(), t, bad);
        kinds[nk++] = "CWG"[t];
        kinds[nk++] = ((FakeTex*)out[t])->mask ? 'M' : 'I';
    }
    if (sprites)
    {
        CHECK(verify_surface(surf, r, path.c_str()) == 0, "%s surface", path.c_str());
        std::string suffix = "(+surf)";
        (void)suffix;
    }
    printf("%-26s %-7s %-6s %7d %9zu %9zu\n", path.c_str(), sprites ? "W+surf" : tag, kinds, r.colors, retained, peak);
    if (isfont) g_font_retained += retained; else g_gfx_retained += retained;
    g_total_retained += retained;
    if (peak > g_max_peak) g_max_peak = peak;
    if (sprites) SDL_DestroySurface(surf);
    expect_clean(base);
    lodepng_free(r.px);
}

static bool read_file(const std::string& path, std::vector<unsigned char>& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    out.resize(ftell(f));
    fseek(f, 0, SEEK_SET);
    size_t n = fread(out.data(), 1, out.size(), f);
    fclose(f);
    return n == out.size();
}

// Upstream GetSubSurface blits the BLEND-mode sheet onto a zeroed surface, so Hitest's red test sees r * a / 255
static bool ref_red(const Ref& r, int x, int y)
{
    const SDL_Color c = ref_at(r, x, y);
    return c.r * c.a / 255 != 0;
}

static void test_hitest(const char* name)
{
    std::string path = std::string("graphics/") + name + ".png";
    unsigned char* file = NULL;
    size_t len;
    FILESYSTEM_loadAssetToMemory(path.c_str(), &file, &len);
    Ref r;
    load_ref(file, len, &r);
    lodepng_free(file);
    size_t base = g_live;
    SDL_Texture* tex;
    SDL_Surface* sheet;
    PD_LoadSpritesImage(path.c_str(), &tex, &sheet);
    size_t sheetbytes = g_live - base;
    std::vector<SDL_Surface*> cells;
    long badcells = 0;
    for (int j = 0; j < sheet->h / 32; j++)
    {
        for (int i = 0; i < sheet->w / 32; i++)
        {
            SDL_Surface* c = GetSubSurface(sheet, i * 32, j * 32, 32, 32);
            cells.push_back(c);
            for (int y = 0; y < 32; y++)
                for (int x = 0; x < 32; x++)
                {
                    bool got = ReadPixel(c, x, y).r != 0;
                    bool exp = ref_red(r, i * 32 + x, j * 32 + y);
                    if (got != exp) badcells++;
                }
        }
    }
    size_t cellbytes = g_live - base - sheetbytes;
    // Destroy order from Graphics::reloadresources: sheet first, cells later
    SDL_DestroySurface(sheet);
    long bad2 = 0;
    for (size_t k = 0; k < cells.size(); k++)
    {
        int i = k % (r.w / 32), j = k / (r.w / 32);
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++)
                if ((ReadPixel(cells[k], x, y).r != 0) != ref_red(r, i * 32 + x, j * 32 + y)) bad2++;
    }
    for (SDL_Surface* c : cells) SDL_DestroySurface(c);
    printf("hitest %-12s cells=%zu red-mismatch=%ld after-sheet-freed=%ld sheet=%zuB cells(total)=%zuB\n", name, cells.size(), badcells, bad2, sheetbytes, cellbytes);
    CHECK(badcells == 0 && bad2 == 0, "hitest %s", name);
    expect_clean(base);
    lodepng_free(r.px);
}

static void test_translation(void)
{
    unsigned char *f1 = NULL, *f2 = NULL;
    size_t l1, l2;
    FILESYSTEM_loadAssetToMemory("graphics/sprites.png", &f1, &l1);
    FILESYSTEM_loadAssetToMemory("graphics/flipsprites.png", &f2, &l2);
    Ref a, b;
    load_ref(f1, l1, &a);
    load_ref(f2, l2, &b);
    lodepng_free(f1);
    lodepng_free(f2);
    size_t base = g_live;
    SDL_Texture* t1;
    SDL_Surface* eng;
    PD_LoadSpritesImage("graphics/sprites.png", &t1, &eng);
    size_t before = g_live;
    SDL_Surface* working = GetSubSurface(eng, 0, 0, eng->w, eng->h);
    SDL_Surface* translated = PD_LoadSurface("graphics/flipsprites.png");
    SDL_SetSurfaceBlendMode(translated, SDL_BLENDMODE_NONE);
    std::vector<SDL_Color> exp((size_t)a.w * a.h);
    for (int y = 0; y < (int)a.h; y++)
        for (int x = 0; x < (int)a.w; x++)
        {
            SDL_Color c = ref_at(a, x, y);
            if (c.a == 0) { c.r = c.g = c.b = 0; }
            else if (c.a != 255) { c.r = c.r * c.a / 255; c.g = c.g * c.a / 255; c.b = c.b * c.a / 255; }
            exp[(size_t)y * a.w + x] = c;
        }
    int rects[][6] = {{0, 0, 3, 2, 5, 7}, {4, 4, 8, 6, 0, 0}, {10, 12, 2, 4, 1, 1}, {0, 8, 12, 8, 0, 8}};
    for (auto& q : rects)
    {
        SDL_Rect src = {q[0] * 32, q[1] * 32, q[2] * 32, q[3] * 32};
        SDL_Rect dst = {q[4] * 32, q[5] * 32, 0, 0};
        SDL_BlitSurface(translated, &src, working, &dst);
        for (int y = 0; y < src.h; y++)
            for (int x = 0; x < src.w; x++)
            {
                int dx = dst.x + x, dy = dst.y + y;
                if (dx >= (int)a.w || dy >= (int)a.h) continue;
                exp[(size_t)dy * a.w + dx] = ref_at(b, src.x + x, src.y + y);
            }
    }
    SDL_Texture* tex = PD_TextureFromSurface(working, 1);
    FakeTex* ft = (FakeTex*)tex;
    long bad = 0;
    for (int y = 0; y < (int)a.h; y++)
        for (int x = 0; x < (int)a.w; x++)
        {
            SDL_Color e = exp[(size_t)y * a.w + x];
            e.r = e.g = e.b = 255;
            bool on;
            SDL_Color g;
            if (ft->mask) on = (ft->data[(size_t)y * ft->rowbytes + (x >> 3)] >> (7 - (x & 7))) & 1;
            else { g = ft->pal[ft->data[(size_t)y * ft->w + x]]; on = g.a > 0; if (g.a != e.a) bad++; }
            if (on != (e.a > 0)) { if (bad < 5) printf("mm %d,%d on=%d e.a=%d\n", x, y, on, e.a); bad++; }
        }
    CHECK(bad == 0, "translation mismatches %ld", bad);
    // english surface must be untouched
    CHECK(verify_surface(eng, a, "english after translation") == 0, "english surface modified");
    printf("translation: working copy %zuB, texture kind %s, mismatches %ld\n", g_live - before - 0, ft->mask ? "mask" : "indexed", bad);
    SDL_DestroySurface(working);
    SDL_DestroySurface(translated);
    SDL_DestroySurface(eng);
    expect_clean(base);
    lodepng_free(a.px);
    lodepng_free(b.px);
}

static void encode_and_check(LodePNGState& st, const std::vector<unsigned char>& raw, unsigned w, unsigned h, const char* label)
{
    unsigned char* png = NULL;
    size_t len = 0;
    unsigned err = lodepng_encode(&png, &len, raw.data(), w, h, &st);
    CHECK(err == 0, "%s encode: %s", label, lodepng_error_text(err));
    if (err) return;
    check_all_variants(png, len, label);
    lodepng_free(png);
}

static void test_synthetic(void)
{
    srand(7);
    // 1-bit grey with colour-key transparency, odd width, interlaced and not
    for (int inter = 0; inter < 2; inter++)
        for (int key = 0; key < 3; key++)
        {
            LodePNGState st;
            lodepng_state_init(&st);
            st.info_raw.colortype = st.info_png.color.colortype = LCT_GREY;
            st.info_raw.bitdepth = st.info_png.color.bitdepth = 1;
            st.encoder.auto_convert = 0;
            st.info_png.interlace_method = inter;
            if (key < 2) { st.info_png.color.key_defined = 1; st.info_png.color.key_r = st.info_png.color.key_g = st.info_png.color.key_b = key; st.info_raw.key_defined = 1; st.info_raw.key_r = st.info_raw.key_g = st.info_raw.key_b = key; }
            unsigned w = 13, h = 9;
            std::vector<unsigned char> raw(((w + 7) / 8) * h);
            for (auto& b : raw) b = rand();
            char l[64]; snprintf(l, sizeof l, "grey1 inter=%d key=%d", inter, key - 0);
            encode_and_check(st, raw, w, h, l);
            lodepng_state_cleanup(&st);
        }
    // palettes with tRNS at several depths
    for (int bd = 1; bd <= 8; bd *= 2)
    {
        LodePNGState st;
        lodepng_state_init(&st);
        st.info_raw.colortype = st.info_png.color.colortype = LCT_PALETTE;
        st.info_raw.bitdepth = st.info_png.color.bitdepth = bd;
        st.encoder.auto_convert = 0;
        int n = bd == 8 ? 40 : (1 << bd);
        for (int i = 0; i < n; i++)
        {
            unsigned char a = (i % 5 == 0) ? 0 : (i % 7 == 0 ? 128 : 255);
            unsigned char rr = rand(), gg = rand(), bb = rand();
            if (i == 1) rr = gg = bb = 255;
            lodepng_palette_add(&st.info_png.color, rr, gg, bb, a);
            lodepng_palette_add(&st.info_raw, rr, gg, bb, a);
        }
        unsigned w = 21, h = 11;
        size_t rb = (w * bd + 7) / 8;
        std::vector<unsigned char> raw(rb * h);
        for (auto& b : raw) b = rand();
        if (bd == 8) for (auto& b : raw) b %= n;
        char l[64]; snprintf(l, sizeof l, "palette%d", bd);
        encode_and_check(st, raw, w, h, l);
        lodepng_state_cleanup(&st);
    }
    // grey 2/4/16-bit and grey-alpha, RGB 16, RGBA 8 and RGB 8 to exercise the RGBA path
    struct { LodePNGColorType ct; int bd; const char* name; } modes[] = {
        {LCT_GREY, 2, "grey2"}, {LCT_GREY, 4, "grey4"}, {LCT_GREY, 8, "grey8"}, {LCT_GREY, 16, "grey16"},
        {LCT_GREY_ALPHA, 8, "greyalpha8"}, {LCT_RGB, 8, "rgb8"}, {LCT_RGB, 16, "rgb16"}, {LCT_RGBA, 8, "rgba8"}, {LCT_RGBA, 16, "rgba16"}};
    for (auto& m : modes)
    {
        LodePNGState st;
        lodepng_state_init(&st);
        st.info_raw.colortype = st.info_png.color.colortype = m.ct;
        st.info_raw.bitdepth = st.info_png.color.bitdepth = m.bd;
        st.encoder.auto_convert = 0;
        unsigned w = 19, h = 7;
        size_t rb = (w * lodepng_get_bpp(&st.info_raw) + 7) / 8;
        std::vector<unsigned char> raw(rb * h);
        for (auto& b : raw) b = (rand() & 3) ? 0xff : rand();
        encode_and_check(st, raw, w, h, m.name);
        lodepng_state_cleanup(&st);
    }
    // white-on-transparent 8-bit RGBA picks a mask
    {
        unsigned w = 70, h = 5;
        std::vector<unsigned char> raw(w * h * 4);
        for (size_t i = 0; i < w * h; i++)
        {
            bool on = rand() & 1;
            raw[4 * i] = raw[4 * i + 1] = raw[4 * i + 2] = on ? 255 : 0;
            raw[4 * i + 3] = on ? 255 : 0;
        }
        unsigned char* png; size_t len;
        lodepng_encode32(&png, &len, raw.data(), w, h);
        SDL_Texture* o[3] = {};
        pd_img_load(png, len, 1, o, NULL);
        CHECK(o[0] && ((FakeTex*)o[0])->mask, "white rgba8 should be mask");
        free_textures();
        check_all_variants(png, len, "white-rgba8");
        lodepng_free(png);
    }
    // more than 256 colours degrades to nearest palette entry
    {
        unsigned w = 64, h = 64;
        std::vector<unsigned char> raw(w * h * 4);
        for (size_t i = 0; i < w * h; i++)
        {
            int c = (int)(i % 700);
            raw[4 * i] = c & 255; raw[4 * i + 1] = (c * 3) & 255; raw[4 * i + 2] = (c >> 2) & 255; raw[4 * i + 3] = 255;
        }
        unsigned char* png; size_t len;
        lodepng_encode32(&png, &len, raw.data(), w, h);
        size_t base = g_live;
        SDL_Texture* o[3] = {};
        bool ok = pd_img_load(png, len, 1, o, NULL);
        CHECK(ok && o[0], "overflow image failed");
        FakeTex* t = (FakeTex*)o[0];
        CHECK(t && !t->mask && t->n == 256, "overflow palette size");
        long bad = 0;
        for (size_t i = 0; t && i < w * h; i++)
        {
            SDL_Color g = t->pal[t->data[i]];
            SDL_Color want = {raw[4 * i], raw[4 * i + 1], raw[4 * i + 2], raw[4 * i + 3]};
            int best = 1 << 30;
            for (int k = 0; k < 256; k++)
            {
                int d = (t->pal[k].r - want.r) * (t->pal[k].r - want.r) + (t->pal[k].g - want.g) * (t->pal[k].g - want.g) + (t->pal[k].b - want.b) * (t->pal[k].b - want.b) + (t->pal[k].a - want.a) * (t->pal[k].a - want.a);
                best = std::min(best, d);
            }
            int dg = (g.r - want.r) * (g.r - want.r) + (g.g - want.g) * (g.g - want.g) + (g.b - want.b) * (g.b - want.b) + (g.a - want.a) * (g.a - want.a);
            if (dg != best) bad++;
        }
        CHECK(bad == 0, "overflow nearest mismatches %ld", bad);
        printf("synthetic >256 colours: palette %d, non-nearest pixels %ld\n", t ? t->n : -1, bad);
        free_textures();
        CHECK(g_live == base, "overflow leak");
        lodepng_free(png);
    }
}

int main(int argc, char** argv)
{
    if (argc < 3) { fprintf(stderr, "usage: %s gfxdir fontdir\n", argv[0]); return 2; }
    g_gfx = argv[1];
    g_fonts = argv[2];
    printf("%-26s %-7s %-6s %7s %9s %9s\n", "file", "request", "kinds", "colours", "retained", "peak");
    for (const Req& q : kReq) run_request(std::string("graphics/") + q.file + ".png", "", q.mask, q.sprites, false);
    size_t gfx_total = g_gfx_retained, gfx_peak = g_max_peak;
    const char* fonts[] = {"font", "font_ar", "font_ja", "font_ko", "font_sc", "font_tc", "buttons_8x8", "buttons_10x10", "buttons_12x12"};
    for (const char* f : fonts) run_request(std::string("fonts/") + f + ".png", "C", 1, false, true);
    printf("stock graphics retained: %zu bytes\nfonts retained: %zu bytes\ntotal: %zu bytes\nlargest transient peak: %zu bytes (graphics-only max %zu)\n", gfx_total, g_font_retained, g_total_retained, g_max_peak, gfx_peak);

    // every file in both directories, all variants, all combinations
    for (int pass = 0; pass < 2; pass++)
    {
        std::string dir = pass ? g_fonts : g_gfx;
        DIR* d = opendir(dir.c_str());
        std::vector<std::string> names;
        while (dirent* e = readdir(d)) { std::string n = e->d_name; if (n.size() > 4 && n.substr(n.size() - 4) == ".png") names.push_back(n); }
        closedir(d);
        std::sort(names.begin(), names.end());
        for (auto& n : names)
        {
            std::vector<unsigned char> png;
            read_file(dir + "/" + n, png);
            check_all_variants(png.data(), png.size(), (std::string(pass ? "fonts/" : "graphics/") + n).c_str());
        }
        printf("all-variant check of %zu files in %s done\n", names.size(), dir.c_str());
    }
    printf("alpha thresholded (white variant, 0<a<255) pixel-variants seen: %ld\n", g_thresholded);
    test_hitest("sprites");
    test_hitest("flipsprites");
    test_translation();
    test_synthetic();
    printf(g_fail ? "FAILED: %d\n" : "ALL PASSED\n", g_fail);
    return g_fail ? 1 : 0;
}
