#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define LODEPNG_NO_COMPILE_CPP
extern "C"
{
#include "lodepng.h"
void* lodepng_malloc(size_t size);
void* lodepng_realloc(void* ptr, size_t new_size);
void lodepng_free(void* ptr);
}

#include "pd_port.h"
#include "Vlogging.h"

void FILESYSTEM_loadAssetToMemory(const char* name, unsigned char** mem, size_t* len);

#define PD_INDEX8 SDL_PIXELFORMAT_INDEX8

enum
{
    V_COLOR = 0,
    V_WHITE = 1,
    V_GRAY = 2
};

struct PDImg
{
    int w, h, bd;
    size_t pitch;
    uint8_t* data;
    int n;
    SDL_Color col[256];
    bool used[256];
};

struct SurfPriv
{
    SDL_Color* pal;
    int n;
    SDL_BlendMode blend;
    SDL_Surface* parent;
};

struct SurfBlock
{
    SDL_Surface s;
    SurfPriv p;
};

static SurfPriv* priv(const SDL_Surface* s)
{
    return &((SurfBlock*)s)->p;
}

static SurfPriv* palowner(const SDL_Surface* s)
{
    SurfPriv* p = priv(s);
    return p->parent != NULL ? priv(p->parent) : p;
}

static bool same_color(SDL_Color a, SDL_Color b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static SDL_Color xform(SDL_Color c, int type)
{
    if (type == V_WHITE)
    {
        c.r = c.g = c.b = 255;
    }
    else if (type == V_GRAY)
    {
        const uint8_t r = (uint8_t)(c.r * 0.299);
        const uint8_t g = (uint8_t)(c.g * 0.587);
        const uint8_t b = (uint8_t)(c.b * 0.114);
        const uint8_t gray = (uint8_t)(r + g + b);
        c.r = c.g = c.b = gray;
    }
    return c;
}

static bool mask_ok(SDL_Color c, int type)
{
    // Partial alpha in a white variant is thresholded to opaque so line art can stay a mask
    const bool solid = c.a == 255 || (type == V_WHITE && c.a > 0);
    return c.a == 0 || (c.r == 255 && c.g == 255 && c.b == 255 && solid);
}

static int nearest(const SDL_Color* pal, int n, SDL_Color c)
{
    int best = 0;
    int bestd = 0x7fffffff;
    for (int i = 0; i < n; i++)
    {
        const int dr = pal[i].r - c.r;
        const int dg = pal[i].g - c.g;
        const int db = pal[i].b - c.b;
        const int da = pal[i].a - c.a;
        const int d = dr * dr + dg * dg + db * db + da * da;
        if (d < bestd)
        {
            bestd = d;
            best = i;
        }
    }
    return best;
}

static int pal_find_or_add(SurfPriv* p, SDL_Color c)
{
    for (int i = 0; i < p->n; i++)
    {
        if (same_color(p->pal[i], c))
        {
            return i;
        }
    }
    if (p->n < 256)
    {
        p->pal[p->n] = c;
        return p->n++;
    }
    return nearest(p->pal, p->n, c);
}

struct LodeState
{
    LodePNGState st;
    LodeState(void) { lodepng_state_init(&st); }
    ~LodeState(void) { lodepng_state_cleanup(&st); }
};

static void raw_table(const LodePNGColorMode* mode, int bd, SDL_Color* out)
{
    const int count = 1 << bd;
    uint8_t packed[256];
    uint8_t rgba[256 * 4];
    memset(packed, 0, sizeof(packed));
    for (int i = 0; i < count; i++)
    {
        const int bit = i * bd;
        packed[bit / 8] |= (uint8_t)(i << (8 - bd - bit % 8));
    }
    LodePNGColorMode dst;
    lodepng_color_mode_init(&dst);
    lodepng_convert(rgba, packed, &dst, mode, count, 1);
    for (int i = 0; i < count; i++)
    {
        out[i].r = rgba[i * 4];
        out[i].g = rgba[i * 4 + 1];
        out[i].b = rgba[i * 4 + 2];
        out[i].a = rgba[i * 4 + 3];
    }
}

static int raw_value(const uint8_t* data, int bd, size_t pixel)
{
    const size_t bit = pixel * bd;
    return (data[bit >> 3] >> (8 - bd - (int)(bit & 7))) & ((1 << bd) - 1);
}

static void mark_used(PDImg* im)
{
    // lodepng packs sub-byte pixels back to back across rows, with no row padding
    const size_t count = (size_t)im->w * im->h;
    const int per = 8 / im->bd;
    const size_t full = count / per;

    bool present[256] = {};
    for (size_t i = 0; i < full; i++)
    {
        present[im->data[i]] = true;
    }
    for (int b = 0; b < 256; b++)
    {
        for (int k = 0; present[b] && k < per; k++)
        {
            im->used[(b >> (8 - im->bd * (k + 1))) & ((1 << im->bd) - 1)] = true;
        }
    }
    for (size_t p = full * per; p < count; p++)
    {
        im->used[raw_value(im->data, im->bd, p)] = true;
    }
}

static bool index_rgba(uint8_t* buf, size_t count, PDImg* im)
{
    // Writing indices over the RGBA buffer is safe because index i is stored at or before byte 4*i
    uint32_t* keys = (uint32_t*)lodepng_malloc(1024 * sizeof(uint32_t) + 1024 * sizeof(int16_t));
    if (keys == NULL)
    {
        return false;
    }
    int16_t* vals = (int16_t*)(keys + 1024);
    for (int i = 0; i < 1024; i++)
    {
        vals[i] = -1;
    }
    int n = 0;
    uint32_t lastkey = 0;
    int lastidx = -1;
    for (size_t i = 0; i < count; i++)
    {
        const uint32_t key = buf[4 * i] | (buf[4 * i + 1] << 8) | (buf[4 * i + 2] << 16) | ((uint32_t)buf[4 * i + 3] << 24);
        int idx;
        if (lastidx >= 0 && key == lastkey)
        {
            idx = lastidx;
        }
        else
        {
            uint32_t slot = (key * 2654435761u) >> 22;
            while (vals[slot] >= 0 && keys[slot] != key)
            {
                slot = (slot + 1) & 1023;
            }
            if (vals[slot] >= 0)
            {
                idx = vals[slot];
            }
            else if (n < 256)
            {
                keys[slot] = key;
                vals[slot] = (int16_t)n;
                im->col[n].r = key & 255;
                im->col[n].g = (key >> 8) & 255;
                im->col[n].b = (key >> 16) & 255;
                im->col[n].a = key >> 24;
                idx = n++;
            }
            else
            {
                SDL_Color c;
                c.r = key & 255;
                c.g = (key >> 8) & 255;
                c.b = (key >> 16) & 255;
                c.a = key >> 24;
                idx = nearest(im->col, 256, c);
            }
            lastkey = key;
            lastidx = idx;
        }
        buf[i] = (uint8_t)idx;
    }
    lodepng_free(keys);
    im->n = n;
    for (int i = 0; i < n; i++)
    {
        im->used[i] = true;
    }
    return true;
}

static bool decode_png(const unsigned char* in, size_t len, PDImg* im)
{
    memset(im, 0, sizeof(*im));
    LodeState ls;
    unsigned w, h;
    if (lodepng_inspect(&w, &h, &ls.st, in, len) != 0)
    {
        return false;
    }
    const LodePNGColorMode* c = &ls.st.info_png.color;
    const bool native = c->colortype == LCT_PALETTE || (c->colortype == LCT_GREY && c->bitdepth < 8);
    if (native)
    {
        ls.st.decoder.color_convert = 0;
    }
    unsigned char* out = NULL;
    if (lodepng_decode(&out, &w, &h, &ls.st, in, len) != 0)
    {
        lodepng_free(out);
        return false;
    }
    im->w = (int)w;
    im->h = (int)h;
    if (native)
    {
        im->bd = (int)ls.st.info_png.color.bitdepth;
        im->pitch = im->bd == 8 ? w : 0;
        im->data = out;
        raw_table(&ls.st.info_png.color, im->bd, im->col);
        if (im->bd == 8)
        {
            memset(im->used, 0, sizeof(im->used));
            for (size_t i = 0; i < (size_t)w * h; i++)
            {
                im->used[out[i]] = true;
            }
            im->n = 1;
            for (int i = 0; i < 256; i++)
            {
                if (im->used[i])
                {
                    im->n = i + 1;
                }
            }
        }
        else
        {
            mark_used(im);
            im->n = 1 << im->bd;
        }
        return true;
    }
    im->bd = 8;
    im->pitch = w;
    if (!index_rgba(out, (size_t)w * h, im))
    {
        lodepng_free(out);
        return false;
    }
    void* shrunk = lodepng_realloc(out, (size_t)w * h);
    im->data = (uint8_t*)(shrunk != NULL ? shrunk : out);
    return true;
}

static uint8_t* unpack_plane(const PDImg* im)
{
    const size_t count = (size_t)im->w * im->h;
    uint8_t* plane = (uint8_t*)lodepng_malloc(count > 0 ? count : 1);
    if (plane == NULL)
    {
        return NULL;
    }
    if (im->bd == 8)
    {
        for (int y = 0; y < im->h; y++)
        {
            memcpy(plane + (size_t)y * im->w, im->data + (size_t)y * im->pitch, im->w);
        }
        return plane;
    }
    for (size_t p = 0; p < count; p++)
    {
        plane[p] = (uint8_t)raw_value(im->data, im->bd, p);
    }
    return plane;
}

static uint8_t* build_mask(PDImg* im, const bool* lut, bool steal)
{
    const int rowbytes = (im->w + 7) / 8;
    const size_t total = (size_t)rowbytes * im->h;
    const size_t databytes = ((size_t)im->w * im->h * im->bd + 7) / 8;
    const bool l0 = lut[0], l1 = lut[1];
    uint8_t* bits;
    if (steal && im->bd == 1 && (im->w & 7) == 0)
    {
        bits = im->data;
        for (size_t i = 0; i < total; i++)
        {
            bits[i] = l0 ? (l1 ? 0xff : (uint8_t)~bits[i]) : (l1 ? bits[i] : 0);
        }
        return bits;
    }
    bits = (uint8_t*)lodepng_malloc(total > 0 ? total : 1);
    if (bits == NULL)
    {
        return NULL;
    }
    memset(bits, 0, total);
    for (int y = 0; y < im->h; y++)
    {
        uint8_t* dst = bits + (size_t)y * rowbytes;
        if (im->bd == 1)
        {
            for (int i = 0; i < rowbytes; i++)
            {
                const size_t bitpos = (size_t)y * im->w + (size_t)i * 8;
                const size_t at = bitpos >> 3;
                const int sh = (int)(bitpos & 7);
                unsigned b = (unsigned)im->data[at] << sh;
                if (sh != 0 && at + 1 < databytes)
                {
                    b |= im->data[at + 1] >> (8 - sh);
                }
                const uint8_t v = (uint8_t)b;
                dst[i] = (uint8_t)((l1 ? v : 0) | (l0 ? (uint8_t)~v : 0));
            }
        }
        else
        {
            for (int x = 0; x < im->w; x++)
            {
                const int v = im->bd == 8 ? im->data[(size_t)y * im->pitch + x] : raw_value(im->data, im->bd, (size_t)y * im->w + x);
                if (lut[v])
                {
                    dst[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
                }
            }
        }
    }
    if (im->w & 7)
    {
        const uint8_t keep = (uint8_t)(0xff00 >> (im->w & 7));
        for (int y = 0; y < im->h; y++)
        {
            bits[(size_t)y * rowbytes + rowbytes - 1] &= keep;
        }
    }
    return bits;
}

static SDL_Surface* make_surface_raw(int w, int h, uint8_t* pixels, int pitch, SurfPriv** outp, bool view)
{
    SurfBlock* b = (SurfBlock*)lodepng_malloc(sizeof(SurfBlock) + (view ? 0 : 256 * sizeof(SDL_Color)));
    if (b == NULL)
    {
        return NULL;
    }
    memset(b, 0, sizeof(SurfBlock) + (view ? 0 : 256 * sizeof(SDL_Color)));
    b->p.pal = view ? NULL : (SDL_Color*)(b + 1);
    b->s.flags = 0;
    b->s.format = PD_INDEX8;
    b->s.w = w;
    b->s.h = h;
    b->s.pitch = pitch;
    b->s.pixels = pixels;
    b->s.refcount = 1;
    b->s.reserved = &b->p;
    b->p.blend = SDL_BLENDMODE_NONE;
    *outp = &b->p;
    return &b->s;
}

static SDL_Surface* surface_from_plane(int w, int h, uint8_t* plane, const SDL_Color* pal, int n)
{
    SurfPriv* p;
    SDL_Surface* s = make_surface_raw(w, h, plane, w, &p, false);
    if (s == NULL)
    {
        return NULL;
    }
    memcpy(p->pal, pal, (size_t)n * sizeof(SDL_Color));
    p->n = n;
    p->blend = SDL_BLENDMODE_BLEND;
    return s;
}

static bool build_all(PDImg* im, bool owned, unsigned variants, SDL_Texture** out, SDL_Surface** surf)
{
    struct Scratch
    {
        SDL_Color pal[3][256];
        bool lut[3][256];
    };
    Scratch* sc = (Scratch*)lodepng_malloc(sizeof(Scratch));
    if (sc == NULL)
    {
        return false;
    }
    memset(sc, 0, sizeof(*sc));
    SDL_Color (*pal)[256] = sc->pal;
    bool (*lut)[256] = sc->lut;
    bool ismask[3] = {};
    int nmask = 0;
    int nindexed = 0;
    for (int t = 0; t < 3; t++)
    {
        if (!(variants & (1u << t)))
        {
            continue;
        }
        bool ok = true;
        for (int v = 0; v < im->n; v++)
        {
            pal[t][v] = xform(im->col[v], t);
            lut[t][v] = pal[t][v].a != 0;
            if (im->used[v] && !mask_ok(pal[t][v], t))
            {
                ok = false;
            }
        }
        for (int v = 0; v < im->n; v++)
        {
            lut[t][v] = lut[t][v] && im->used[v];
        }
        ismask[t] = ok;
        ok ? nmask++ : nindexed++;
    }
    bool data_taken = false;
    bool good = true;
    // Texture constructors adopt the pixel buffers they are given (lodepng allocator)
    const bool steal = owned && nmask == 1 && nindexed == 0 && surf == NULL;
    for (int t = 0; t < 3; t++)
    {
        if (!(variants & (1u << t)) || !ismask[t])
        {
            continue;
        }
        uint8_t* bits = build_mask(im, lut[t], steal);
        if (bits == im->data)
        {
            data_taken = true;
        }
        out[t] = bits != NULL ? PD_TextureFromMask(im->w, im->h, bits, (im->w + 7) / 8, PD_TEX_INK) : NULL;
        good = good && out[t] != NULL;
    }
    uint8_t* plane = NULL;
    bool plane_is_data = false;
    if (nindexed > 0 || (surf != NULL && owned))
    {
        if (im->bd == 8 && owned)
        {
            plane = im->data;
            plane_is_data = true;
        }
        else
        {
            plane = unpack_plane(im);
        }
    }
    uint8_t* surfplane = NULL;
    if (surf != NULL)
    {
        const size_t count = (size_t)im->w * im->h;
        if (nindexed > 0 && plane != NULL)
        {
            surfplane = (uint8_t*)lodepng_malloc(count > 0 ? count : 1);
            if (surfplane != NULL)
            {
                memcpy(surfplane, plane, count);
            }
        }
        else
        {
            surfplane = plane;
            if (plane_is_data)
            {
                data_taken = true;
            }
            plane = NULL;
        }
        *surf = surfplane != NULL ? surface_from_plane(im->w, im->h, surfplane, im->col, im->n) : NULL;
        good = good && *surf != NULL;
    }
    SDL_Texture* base = NULL;
    for (int t = 0; t < 3; t++)
    {
        if (!(variants & (1u << t)) || ismask[t])
        {
            continue;
        }
        const int flags = t == V_WHITE ? PD_TEX_INK : 0;
        if (base == NULL)
        {
            if (plane == NULL)
            {
                good = false;
                continue;
            }
            base = PD_TextureFromIndexed(im->w, im->h, plane, pal[t], im->n, flags);
            if (plane_is_data)
            {
                data_taken = true;
            }
            out[t] = base;
        }
        else
        {
            out[t] = PD_TextureSharingPixels(base, pal[t], im->n, flags);
        }
        good = good && out[t] != NULL;
    }
    if (owned && !data_taken)
    {
        lodepng_free(im->data);
    }
    lodepng_free(sc);
    return good;
}

bool pd_img_load(const unsigned char* png, size_t len, unsigned variants, SDL_Texture** out, SDL_Surface** surf)
{
    PDImg* im = (PDImg*)lodepng_malloc(sizeof(PDImg));
    if (im == NULL)
    {
        return false;
    }
    if (!decode_png(png, len, im))
    {
        lodepng_free(im);
        return false;
    }
    const bool ok = build_all(im, true, variants, out, surf);
    lodepng_free(im);
    return ok;
}

static bool load_file(const char* filename, unsigned variants, SDL_Texture** out, SDL_Surface** surf)
{
    unsigned char* file = NULL;
    size_t len = 0;
    vlog_info("Loading image \"%s\"...", filename);
    FILESYSTEM_loadAssetToMemory(filename, &file, &len);
    if (file == NULL)
    {
        return false;
    }
    PDImg* im = (PDImg*)lodepng_malloc(sizeof(PDImg));
    const bool decoded = im != NULL && decode_png(file, len, im);
    lodepng_free(file);
    if (!decoded)
    {
        lodepng_free(im);
        return false;
    }
    const bool ok = build_all(im, true, variants, out, surf);
    lodepng_free(im);
    return ok;
}

SDL_Texture* PD_LoadImageTexture(const char* filename, int loadtype)
{
    SDL_Texture* out[3] = {};
    load_file(filename, 1u << loadtype, out, NULL);
    return out[loadtype];
}

bool PD_LoadImageVariants(const char* filename, SDL_Texture** colored, SDL_Texture** white, SDL_Texture** grayscale)
{
    SDL_Texture* out[3] = {};
    const unsigned want = (colored != NULL ? 1u : 0u) | (white != NULL ? 2u : 0u) | (grayscale != NULL ? 4u : 0u);
    const bool ok = load_file(filename, want, out, NULL);
    if (colored != NULL)
    {
        *colored = out[V_COLOR];
    }
    if (white != NULL)
    {
        *white = out[V_WHITE];
    }
    if (grayscale != NULL)
    {
        *grayscale = out[V_GRAY];
    }
    return ok;
}

bool PD_LoadSpritesImage(const char* filename, SDL_Texture** texture, SDL_Surface** surface)
{
    SDL_Texture* out[3] = {};
    *surface = NULL;
    const bool ok = load_file(filename, 1u << V_WHITE, out, surface);
    *texture = out[V_WHITE];
    return ok;
}

SDL_Surface* PD_LoadSurface(const char* filename)
{
    SDL_Surface* surf = NULL;
    SDL_Texture* out[3] = {};
    load_file(filename, 0, out, &surf);
    return surf;
}

SDL_Texture* PD_TextureFromSurface(SDL_Surface* surface, int loadtype)
{
    if (surface == NULL || surface->format != PD_INDEX8)
    {
        return NULL;
    }
    const SurfPriv* p = palowner(surface);
    PDImg* im = (PDImg*)lodepng_malloc(sizeof(PDImg));
    if (im == NULL)
    {
        return NULL;
    }
    memset(im, 0, sizeof(*im));
    im->w = surface->w;
    im->h = surface->h;
    im->bd = 8;
    im->pitch = (size_t)surface->pitch;
    im->data = (uint8_t*)surface->pixels;
    im->n = p->n;
    memcpy(im->col, p->pal, (size_t)p->n * sizeof(SDL_Color));
    for (int i = 0; i < p->n; i++)
    {
        im->used[i] = true;
    }
    SDL_Texture* out[3] = {};
    build_all(im, false, 1u << loadtype, out, NULL);
    lodepng_free(im);
    return out[loadtype];
}

SDL_Surface* PD_SurfaceView(SDL_Surface* parent, int x, int y, int w, int h)
{
    SurfPriv* p;
    SurfPriv* root = palowner(parent);
    SDL_Surface* rs = priv(parent)->parent != NULL ? priv(parent)->parent : parent;
    uint8_t* base = (uint8_t*)parent->pixels + (size_t)y * parent->pitch + x;
    SDL_Surface* s = make_surface_raw(w, h, base, parent->pitch, &p, true);
    if (s == NULL)
    {
        return NULL;
    }
    p->parent = rs;
    p->blend = root->blend;
    rs->refcount++;
    return s;
}

void SDL_DestroySurface(SDL_Surface* surface)
{
    if (surface == NULL || --surface->refcount > 0)
    {
        return;
    }
    SDL_Surface* parent = priv(surface)->parent;
    if (parent != NULL)
    {
        SDL_DestroySurface(parent);
    }
    else
    {
        lodepng_free(surface->pixels);
    }
    lodepng_free(surface);
}

SDL_Surface* SDL_CreateSurface(int width, int height, SDL_PixelFormat format)
{
    if (format != PD_INDEX8 || width < 0 || height < 0)
    {
        return NULL;
    }
    const size_t count = (size_t)width * height;
    uint8_t* pixels = (uint8_t*)lodepng_malloc(count > 0 ? count : 1);
    if (pixels == NULL)
    {
        return NULL;
    }
    memset(pixels, 0, count);
    SurfPriv* p;
    SDL_Surface* s = make_surface_raw(width, height, pixels, width, &p, false);
    if (s == NULL)
    {
        lodepng_free(pixels);
        return NULL;
    }
    p->n = 1;
    return s;
}

bool SDL_SetSurfaceBlendMode(SDL_Surface* surface, SDL_BlendMode blendMode)
{
    if (surface == NULL)
    {
        return false;
    }
    priv(surface)->blend = blendMode;
    return true;
}

bool SDL_GetSurfaceBlendMode(SDL_Surface* surface, SDL_BlendMode* blendMode)
{
    if (surface == NULL)
    {
        return false;
    }
    if (blendMode != NULL)
    {
        *blendMode = priv(surface)->blend;
    }
    return true;
}

bool SDL_ReadSurfacePixel(SDL_Surface* surface, int x, int y, Uint8* r, Uint8* g, Uint8* b, Uint8* a)
{
    if (surface == NULL || x < 0 || y < 0 || x >= surface->w || y >= surface->h)
    {
        return false;
    }
    SDL_Color c = palowner(surface)->pal[((const uint8_t*)surface->pixels)[(size_t)y * surface->pitch + x]];
    // A view stands in for upstream's sub-surface, a blended copy onto zero: Hitest sees red only where alpha is set
    if (priv(surface)->parent != NULL && priv(surface)->blend != SDL_BLENDMODE_NONE && c.a != 255)
    {
        c.r = (uint8_t)(c.r * c.a / 255);
        c.g = (uint8_t)(c.g * c.a / 255);
        c.b = (uint8_t)(c.b * c.a / 255);
    }
    if (r != NULL) *r = c.r;
    if (g != NULL) *g = c.g;
    if (b != NULL) *b = c.b;
    if (a != NULL) *a = c.a;
    return true;
}

bool SDL_WriteSurfacePixel(SDL_Surface* surface, int x, int y, Uint8 r, Uint8 g, Uint8 b, Uint8 a)
{
    if (surface == NULL || priv(surface)->parent != NULL || x < 0 || y < 0 || x >= surface->w || y >= surface->h)
    {
        return false;
    }
    SDL_Color c;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    ((uint8_t*)surface->pixels)[(size_t)y * surface->pitch + x] = (uint8_t)pal_find_or_add(priv(surface), c);
    return true;
}

bool SDL_BlitSurface(SDL_Surface* src, const SDL_Rect* srcrect, SDL_Surface* dst, const SDL_Rect* dstrect)
{
    if (src == NULL || dst == NULL || src->format != PD_INDEX8 || dst->format != PD_INDEX8 || priv(dst)->parent != NULL)
    {
        return false;
    }
    int sx = 0, sy = 0, w = src->w, h = src->h;
    if (srcrect != NULL)
    {
        sx = srcrect->x;
        sy = srcrect->y;
        w = srcrect->w;
        h = srcrect->h;
    }
    int dx = dstrect != NULL ? dstrect->x : 0;
    int dy = dstrect != NULL ? dstrect->y : 0;
    if (sx < 0) { w += sx; dx -= sx; sx = 0; }
    if (sy < 0) { h += sy; dy -= sy; sy = 0; }
    if (sx + w > src->w) w = src->w - sx;
    if (sy + h > src->h) h = src->h - sy;
    if (dx < 0) { w += dx; sx -= dx; dx = 0; }
    if (dy < 0) { h += dy; sy -= dy; dy = 0; }
    if (dx + w > dst->w) w = dst->w - dx;
    if (dy + h > dst->h) h = dst->h - dy;
    if (w <= 0 || h <= 0)
    {
        return true;
    }
    const SurfPriv* sp = palowner(src);
    SurfPriv* dp = priv(dst);
    const bool blend = priv(src)->blend != SDL_BLENDMODE_NONE;
    int16_t map[256];
    for (int i = 0; i < 256; i++)
    {
        map[i] = -1;
    }
    for (int y = 0; y < h; y++)
    {
        const uint8_t* srow = (const uint8_t*)src->pixels + (size_t)(sy + y) * src->pitch + sx;
        uint8_t* drow = (uint8_t*)dst->pixels + (size_t)(dy + y) * dst->pitch + dx;
        for (int x = 0; x < w; x++)
        {
            const SDL_Color c = sp->pal[srow[x]];
            if (blend && c.a == 0)
            {
                continue;
            }
            if (blend && c.a != 255)
            {
                const SDL_Color d = dp->pal[drow[x]];
                SDL_Color o;
                o.r = (uint8_t)((c.r * c.a + d.r * (255 - c.a)) / 255);
                o.g = (uint8_t)((c.g * c.a + d.g * (255 - c.a)) / 255);
                o.b = (uint8_t)((c.b * c.a + d.b * (255 - c.a)) / 255);
                o.a = (uint8_t)(c.a + d.a * (255 - c.a) / 255);
                drow[x] = (uint8_t)pal_find_or_add(dp, o);
                continue;
            }
            if (map[srow[x]] < 0)
            {
                map[srow[x]] = (int16_t)pal_find_or_add(dp, c);
            }
            drow[x] = (uint8_t)map[srow[x]];
        }
    }
    return true;
}

void PD_FatalImage(const char* filename)
{
    pd->system->error("Cannot load %s (out of memory?)", filename);
}
