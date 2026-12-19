#ifndef PD_PORT_H
#define PD_PORT_H

// Shared contract between the Playdate port modules; change it only through the lead.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#define eventHandler eventHandler_cpp_decl_unused
#endif
#include "pd_api.h"
#ifdef __cplusplus
#undef eventHandler
#endif

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

extern PlaydateAPI* pd;

// Device experiments, set from an optional pdtest.txt in the bundle
enum
{
    PD_TEST_NOAUDIO = 1,
    PD_TEST_LAZYAUDIO = 2,
    PD_TEST_TRACE = 4,
    PD_TEST_YIELDALL = 8,
    PD_TEST_NOCORO = 16,
    PD_TEST_PROBE = 64,
    PD_TEST_BENCH = 128,
    PD_TEST_FASTSTACK = 256,
    PD_TEST_UNUSED = 512,
    PD_TEST_HWINFO = 1024,
    PD_TEST_MEMBENCH = 2048,
    PD_TEST_TIMES = 4096
};
extern unsigned pd_test_flags;

// Top of the spare OS stack the renderer may borrow while the game runs on its own stack; 0 when there is none
extern uintptr_t pd_fast_top;
extern uint8_t pd_fast_busy;

// Called from loading paths: hands the frame back to the OS when the game has held it too long
void PD_Breathe(void);

#define PD_SCREEN_W 320
#define PD_SCREEN_H 240

enum
{
    PD_TEX_INK = 1
};

void PD_GfxInit(void);
void PD_GfxShutdown(void);
SDL_Renderer* PD_GfxRenderer(void);
SDL_Window* PD_GfxWindow(void);
void PD_GfxPresent(void);
void PD_GfxInvalidate(void);

uint8_t PD_Gray(uint8_t r, uint8_t g, uint8_t b);

// indices and bits are malloc-family buffers adopted on every call, success or failure; palettes are copied
SDL_Texture* PD_TextureFromIndexed(int w, int h, uint8_t* indices, const SDL_Color* palette, int ncolors, int flags);
SDL_Texture* PD_TextureSharingPixels(SDL_Texture* base, const SDL_Color* palette, int ncolors, int flags);
SDL_Texture* PD_TextureFromMask(int w, int h, uint8_t* bits, int rowbytes, int flags);

int PD_GfxDumpWindowGray(const char* path);
extern unsigned pd_present_ms;

// Bytes the renderer wrote since the counters were last cleared, by kind of operation
struct PD_GfxStats
{
    unsigned clears, clear_bytes;
    unsigned fills, fill_bytes;
    unsigned layers, layer_bytes;
    unsigned blits, blit_bytes;
    unsigned presents, present_rows;
    unsigned swaps;
    unsigned us_clear, us_fill, us_layer, us_blit;
    unsigned keeps, keep_px, keep_why[6];
    unsigned present_skips;
};
extern struct PD_GfxStats pd_gfx_stats;
extern unsigned pd_gfx_timed;
extern unsigned pd_gfx_noretain;
extern volatile unsigned pd_prof_mark;
unsigned PD_PhaseBegin(int phase);
unsigned PD_PhaseEnd(unsigned start);
extern unsigned pd_fixed_ms;
extern unsigned pd_render_ms;
size_t PD_GfxTextureBytes(void);

unsigned PD_CrankButtons(void);
void PD_CrankFrame(void);
void PD_SysMenuFrame(void);
bool PD_SysMenuDeep(void);
void PD_RunDeep(void (*fn)(void*), void* arg);
void PD_SysMenuPause(void);

#ifdef __cplusplus
}
#endif

#endif
