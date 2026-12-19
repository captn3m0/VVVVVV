#ifndef PD_SDL_SHIM_H
#define PD_SDL_SHIM_H

// Thin SDL3 shim for the Playdate port: only names the game uses, SDL3 values.

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include <inttypes.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int8_t Sint8;
typedef uint8_t Uint8;
typedef int16_t Sint16;
typedef uint16_t Uint16;
typedef int32_t Sint32;
typedef uint32_t Uint32;
typedef int64_t Sint64;
typedef uint64_t Uint64;

#define SDL_INLINE __inline__
#define SDL_FORCE_INLINE static __inline__ __attribute__((always_inline))
#define SDL_NORETURN __attribute__((noreturn))
#define SDL_FALLTHROUGH __attribute__((__fallthrough__))
#define SDL_PRINTF_FORMAT_STRING
#define SDL_PRINTF_VARARG_FUNC(fmtargnumber) __attribute__((format(__printf__, fmtargnumber, fmtargnumber + 1)))
#define SDLCALL
#define SDL_DECLSPEC

#ifdef __has_builtin
#define SDL_HAS_BUILTIN(x) __has_builtin(x)
#else
#define SDL_HAS_BUILTIN(x) 0
#endif

#ifdef __cplusplus
#define SDL_COMPILE_TIME_ASSERT(name, x) static_assert(x, #x)
#else
#define SDL_COMPILE_TIME_ASSERT(name, x) _Static_assert(x, #x)
#endif

#define SDL_LIL_ENDIAN 1234
#define SDL_BIG_ENDIAN 4321
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define SDL_BYTEORDER SDL_BIG_ENDIAN
#else
#define SDL_BYTEORDER SDL_LIL_ENDIAN
#endif

#define SDL_assert(condition) do { (void)sizeof((condition)); } while (0)

#define SDL_arraysize(array) (sizeof(array) / sizeof(array[0]))
#define SDL_min(x, y) (((x) < (y)) ? (x) : (y))
#define SDL_max(x, y) (((x) > (y)) ? (x) : (y))
#define SDL_clamp(x, a, b) (((x) < (a)) ? (a) : (((x) > (b)) ? (b) : (x)))
#define SDL_zero(x) SDL_memset(&(x), 0, sizeof((x)))
#define SDL_zerop(x) SDL_memset((x), 0, sizeof(*(x)))
#define SDL_zeroa(x) SDL_memset((x), 0, sizeof((x)))
#define SDL_stack_alloc(type, count) ((type *)__builtin_alloca(sizeof(type) * (count)))
#define SDL_stack_free(data) ((void)(data))

#define SDL_malloc malloc
#define SDL_calloc calloc
#define SDL_realloc realloc
#define SDL_free free
#define SDL_memcpy memcpy
#define SDL_memmove memmove
#define SDL_memset memset
#define SDL_memcmp memcmp
#define SDL_strlen strlen
#define SDL_strcmp strcmp
#define SDL_strncmp strncmp
#define SDL_strchr strchr
#define SDL_strrchr strrchr
#define SDL_strstr strstr
#define SDL_strdup strdup
#define SDL_strtol strtol
#define SDL_strtoll strtoll
#define SDL_atoi atoi
#define SDL_atof atof
#define SDL_qsort qsort
#define SDL_snprintf snprintf
#define SDL_sscanf sscanf

#define SDL_abs abs
#define SDL_fabsf fabsf
#define SDL_ceil ceil
#define SDL_ceilf ceilf
#define SDL_floor floor
#define SDL_fmodf fmodf
#define SDL_sin sin
#define SDL_cos cos
#define SDL_exp exp
#define SDL_pow pow
#define SDL_log log
#define SDL_scalbn scalbn

static inline int SDL_isdigit(int x) { return x >= '0' && x <= '9'; }
static inline int SDL_isxdigit(int x)
{
	return (x >= '0' && x <= '9') || (x >= 'A' && x <= 'F') || (x >= 'a' && x <= 'f');
}
static inline int SDL_tolower(int x) { return (x >= 'A' && x <= 'Z') ? x + ('a' - 'A') : x; }

// Implemented in playdate/src/pd_sdl.c because libc lacks them on some targets.
size_t SDL_strlcpy(char *dst, const char *src, size_t maxlen);
size_t SDL_strlcat(char *dst, const char *src, size_t maxlen);
int SDL_strcasecmp(const char *str1, const char *str2);

typedef struct SDL_Point { int x; int y; } SDL_Point;
typedef struct SDL_FPoint { float x; float y; } SDL_FPoint;
typedef struct SDL_Rect { int x, y; int w, h; } SDL_Rect;
typedef struct SDL_FRect { float x; float y; float w; float h; } SDL_FRect;
typedef struct SDL_Color { Uint8 r; Uint8 g; Uint8 b; Uint8 a; } SDL_Color;

SDL_FORCE_INLINE void SDL_RectToFRect(const SDL_Rect *rect, SDL_FRect *frect)
{
	frect->x = (float)rect->x;
	frect->y = (float)rect->y;
	frect->w = (float)rect->w;
	frect->h = (float)rect->h;
}

SDL_FORCE_INLINE bool SDL_PointInRect(const SDL_Point *p, const SDL_Rect *r)
{
	return (p && r && (p->x >= r->x) && (p->x < (r->x + r->w)) &&
		(p->y >= r->y) && (p->y < (r->y + r->h))) ? true : false;
}

static inline bool SDL_HasRectIntersection(const SDL_Rect *A, const SDL_Rect *B)
{
	if (!A || !B || A->w <= 0 || A->h <= 0 || B->w <= 0 || B->h <= 0) {
		return false;
	}
	if (A->x >= B->x + B->w || B->x >= A->x + A->w) {
		return false;
	}
	if (A->y >= B->y + B->h || B->y >= A->y + A->h) {
		return false;
	}
	return true;
}

typedef Uint32 SDL_InitFlags;
#define SDL_INIT_AUDIO    0x00000010u
#define SDL_INIT_VIDEO    0x00000020u
#define SDL_INIT_JOYSTICK 0x00000200u
#define SDL_INIT_GAMEPAD  0x00002000u

#define SDL_HINT_IME_IMPLEMENTED_UI "SDL_IME_IMPLEMENTED_UI"
#define SDL_HINT_ORIENTATIONS "SDL_ORIENTATIONS"
#define SDL_HINT_RENDER_DRIVER "SDL_RENDER_DRIVER"
typedef enum SDL_HintPriority { SDL_HINT_DEFAULT, SDL_HINT_NORMAL, SDL_HINT_OVERRIDE } SDL_HintPriority;

typedef Uint32 SDL_MessageBoxFlags;
#define SDL_MESSAGEBOX_ERROR 0x00000010u

typedef struct SDL_Window SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_IOStream SDL_IOStream;
typedef struct SDL_Gamepad SDL_Gamepad;
typedef Uint32 SDL_JoystickID;

typedef Uint32 SDL_Keycode;
#define SDLK_0         0x00000030u
#define SDLK_1         0x00000031u
#define SDLK_2         0x00000032u
#define SDLK_3         0x00000033u
#define SDLK_4         0x00000034u
#define SDLK_5         0x00000035u
#define SDLK_6         0x00000036u
#define SDLK_7         0x00000037u
#define SDLK_8         0x00000038u
#define SDLK_9         0x00000039u
#define SDLK_A         0x00000061u
#define SDLK_B         0x00000062u
#define SDLK_C         0x00000063u
#define SDLK_D         0x00000064u
#define SDLK_E         0x00000065u
#define SDLK_F         0x00000066u
#define SDLK_G         0x00000067u
#define SDLK_H         0x00000068u
#define SDLK_I         0x00000069u
#define SDLK_K         0x0000006bu
#define SDLK_L         0x0000006cu
#define SDLK_M         0x0000006du
#define SDLK_N         0x0000006eu
#define SDLK_O         0x0000006fu
#define SDLK_P         0x00000070u
#define SDLK_R         0x00000072u
#define SDLK_S         0x00000073u
#define SDLK_T         0x00000074u
#define SDLK_U         0x00000075u
#define SDLK_V         0x00000076u
#define SDLK_W         0x00000077u
#define SDLK_X         0x00000078u
#define SDLK_Y         0x00000079u
#define SDLK_Z         0x0000007au
#define SDLK_BACKSPACE 0x00000008u
#define SDLK_COMMA     0x0000002cu
#define SDLK_DOWN      0x40000051u
#define SDLK_ESCAPE    0x0000001bu
#define SDLK_F1        0x4000003au
#define SDLK_F2        0x4000003bu
#define SDLK_F3        0x4000003cu
#define SDLK_F4        0x4000003du
#define SDLK_F5        0x4000003eu
#define SDLK_F6        0x4000003fu
#define SDLK_F8        0x40000041u
#define SDLK_F9        0x40000042u
#define SDLK_F10       0x40000043u
#define SDLK_F11       0x40000044u
#define SDLK_KP_ENTER  0x40000058u
#define SDLK_LALT      0x400000e2u
#define SDLK_LCTRL     0x400000e0u
#define SDLK_LEFT      0x40000050u
#define SDLK_LGUI      0x400000e3u
#define SDLK_LSHIFT    0x400000e1u
#define SDLK_PERIOD    0x0000002eu
#define SDLK_RALT      0x400000e6u
#define SDLK_RCTRL     0x400000e4u
#define SDLK_RETURN    0x0000000du
#define SDLK_RGUI      0x400000e7u
#define SDLK_RIGHT     0x4000004fu
#define SDLK_RSHIFT    0x400000e5u
#define SDLK_SPACE     0x00000020u
#define SDLK_TAB       0x00000009u
#define SDLK_UP        0x40000052u

typedef enum SDL_GamepadButton
{
	SDL_GAMEPAD_BUTTON_INVALID = -1,
	SDL_GAMEPAD_BUTTON_SOUTH,
	SDL_GAMEPAD_BUTTON_EAST,
	SDL_GAMEPAD_BUTTON_WEST,
	SDL_GAMEPAD_BUTTON_NORTH,
	SDL_GAMEPAD_BUTTON_BACK,
	SDL_GAMEPAD_BUTTON_GUIDE,
	SDL_GAMEPAD_BUTTON_START,
	SDL_GAMEPAD_BUTTON_LEFT_STICK,
	SDL_GAMEPAD_BUTTON_RIGHT_STICK,
	SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
	SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
	SDL_GAMEPAD_BUTTON_DPAD_UP,
	SDL_GAMEPAD_BUTTON_DPAD_DOWN,
	SDL_GAMEPAD_BUTTON_DPAD_LEFT,
	SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
	SDL_GAMEPAD_BUTTON_MISC1,
	SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,
	SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,
	SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2,
	SDL_GAMEPAD_BUTTON_LEFT_PADDLE2,
	SDL_GAMEPAD_BUTTON_TOUCHPAD,
	SDL_GAMEPAD_BUTTON_MISC2,
	SDL_GAMEPAD_BUTTON_MISC3,
	SDL_GAMEPAD_BUTTON_MISC4,
	SDL_GAMEPAD_BUTTON_MISC5,
	SDL_GAMEPAD_BUTTON_MISC6,
	SDL_GAMEPAD_BUTTON_COUNT
} SDL_GamepadButton;

typedef enum SDL_GamepadAxis
{
	SDL_GAMEPAD_AXIS_INVALID = -1,
	SDL_GAMEPAD_AXIS_LEFTX,
	SDL_GAMEPAD_AXIS_LEFTY,
	SDL_GAMEPAD_AXIS_RIGHTX,
	SDL_GAMEPAD_AXIS_RIGHTY,
	SDL_GAMEPAD_AXIS_LEFT_TRIGGER,
	SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,
	SDL_GAMEPAD_AXIS_COUNT
} SDL_GamepadAxis;

typedef enum SDL_GamepadType
{
	SDL_GAMEPAD_TYPE_UNKNOWN = 0,
	SDL_GAMEPAD_TYPE_STANDARD,
	SDL_GAMEPAD_TYPE_XBOX360,
	SDL_GAMEPAD_TYPE_XBOXONE,
	SDL_GAMEPAD_TYPE_PS3,
	SDL_GAMEPAD_TYPE_PS4,
	SDL_GAMEPAD_TYPE_PS5,
	SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO,
	SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT,
	SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT,
	SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR,
	SDL_GAMEPAD_TYPE_GAMECUBE,
	SDL_GAMEPAD_TYPE_STEAM,
	SDL_GAMEPAD_TYPE_COUNT
} SDL_GamepadType;

SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad *gamepad);
Uint16 SDL_GetGamepadVendor(SDL_Gamepad *gamepad);
Uint16 SDL_GetGamepadProduct(SDL_Gamepad *gamepad);

const char *SDL_GetError(void);
bool SDL_SetError(const char *fmt, ...) SDL_PRINTF_VARARG_FUNC(1);
bool SDL_ClearError(void);
Uint64 SDL_GetTicks(void);
void SDL_Delay(Uint32 ms);
bool SDL_Init(SDL_InitFlags flags);
void SDL_Quit(void);
bool SDL_GetHintBoolean(const char *name, bool default_value);
bool SDL_SetHintWithPriority(const char *name, const char *value, SDL_HintPriority priority);
bool SDL_ShowSimpleMessageBox(SDL_MessageBoxFlags flags, const char *title, const char *message, SDL_Window *window);
char *SDL_GetClipboardText(void);
bool SDL_SetClipboardText(const char *text);
bool SDL_OpenURL(const char *url);
bool SDL_StartTextInput(SDL_Window *window);
bool SDL_StopTextInput(SDL_Window *window);
bool SDL_TextInputActive(SDL_Window *window);
bool SDL_SetTextInputArea(SDL_Window *window, const SDL_Rect *rect, int cursor);
bool SDL_MinimizeWindow(SDL_Window *window);
bool SDL_ShowWindow(SDL_Window *window);

// Everything below is implemented in playdate/src/pd_gfx.c.

typedef Uint32 SDL_SurfaceFlags;
typedef Uint32 SDL_PropertiesID;
typedef Uint32 SDL_BlendMode;
#define SDL_BLENDMODE_NONE  0x00000000u
#define SDL_BLENDMODE_BLEND 0x00000001u

typedef enum SDL_PixelFormat
{
	SDL_PIXELFORMAT_UNKNOWN = 0,
	SDL_PIXELFORMAT_INDEX8 = 0x13000801u,
	SDL_PIXELFORMAT_RGB24 = 0x17101803u,
	SDL_PIXELFORMAT_ARGB8888 = 0x16362004u,
	SDL_PIXELFORMAT_RGBA8888 = 0x16462004u,
	SDL_PIXELFORMAT_ABGR8888 = 0x16762004u
} SDL_PixelFormat;

typedef enum SDL_ScaleMode
{
	SDL_SCALEMODE_INVALID = -1,
	SDL_SCALEMODE_NEAREST,
	SDL_SCALEMODE_LINEAR,
	SDL_SCALEMODE_PIXELART
} SDL_ScaleMode;

typedef enum SDL_FlipMode
{
	SDL_FLIP_NONE,
	SDL_FLIP_HORIZONTAL,
	SDL_FLIP_VERTICAL,
	SDL_FLIP_HORIZONTAL_AND_VERTICAL = (SDL_FLIP_HORIZONTAL | SDL_FLIP_VERTICAL)
} SDL_FlipMode;

typedef enum SDL_TextureAccess
{
	SDL_TEXTUREACCESS_STATIC,
	SDL_TEXTUREACCESS_STREAMING,
	SDL_TEXTUREACCESS_TARGET
} SDL_TextureAccess;

#define SDL_PROP_TEXTURE_FORMAT_NUMBER "SDL.texture.format"
#define SDL_PROP_TEXTURE_ACCESS_NUMBER "SDL.texture.access"
#define SDL_PROP_TEXTURE_WIDTH_NUMBER  "SDL.texture.width"
#define SDL_PROP_TEXTURE_HEIGHT_NUMBER "SDL.texture.height"

struct SDL_Surface
{
	SDL_SurfaceFlags flags;
	SDL_PixelFormat format;
	int w;
	int h;
	int pitch;
	void *pixels;
	int refcount;
	void *reserved;
};
typedef struct SDL_Surface SDL_Surface;

struct SDL_Texture
{
	SDL_PixelFormat format;
	int w;
	int h;
	int refcount;
};
typedef struct SDL_Texture SDL_Texture;

bool SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, const SDL_Rect *dstrect);
bool SDL_BlitSurfaceScaled(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, const SDL_Rect *dstrect, SDL_ScaleMode scaleMode);
SDL_Surface * SDL_ConvertSurface(SDL_Surface *surface, SDL_PixelFormat format);
SDL_Surface * SDL_CreateSurfaceFrom(int width, int height, SDL_PixelFormat format, void *pixels, int pitch);
SDL_Surface * SDL_CreateSurface(int width, int height, SDL_PixelFormat format);
SDL_Texture * SDL_CreateTextureFromSurface(SDL_Renderer *renderer, SDL_Surface *surface);
SDL_Texture * SDL_CreateTexture(SDL_Renderer *renderer, SDL_PixelFormat format, SDL_TextureAccess access, int w, int h);
void SDL_DestroySurface(SDL_Surface *surface);
void SDL_DestroyTexture(SDL_Texture *texture);
Sint64 SDL_GetNumberProperty(SDL_PropertiesID props, const char *name, Sint64 default_value);
SDL_Texture * SDL_GetRenderTarget(SDL_Renderer *renderer);
bool SDL_GetSurfaceBlendMode(SDL_Surface *surface, SDL_BlendMode *blendMode);
bool SDL_GetTextureAlphaMod(SDL_Texture *texture, Uint8 *alpha);
bool SDL_GetTextureColorMod(SDL_Texture *texture, Uint8 *r, Uint8 *g, Uint8 *b);
SDL_PropertiesID SDL_GetTextureProperties(SDL_Texture *texture);
bool SDL_LockSurface(SDL_Surface *surface);
void SDL_UnlockSurface(SDL_Surface *surface);
bool SDL_ReadSurfacePixel(SDL_Surface *surface, int x, int y, Uint8 *r, Uint8 *g, Uint8 *b, Uint8 *a);
bool SDL_WriteSurfacePixel(SDL_Surface *surface, int x, int y, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
bool SDL_RenderClear(SDL_Renderer *renderer);
bool SDL_RenderPresent(SDL_Renderer *renderer);
bool SDL_SetRenderVSync(SDL_Renderer *renderer, int vsync);
bool SDL_SetDefaultTextureScaleMode(SDL_Renderer *renderer, SDL_ScaleMode scale_mode);
bool SDL_GetTextureBlendMode(SDL_Texture *texture, SDL_BlendMode *blendMode);
bool SDL_RenderFillRect(SDL_Renderer *renderer, const SDL_FRect *rect);
bool SDL_RenderLine(SDL_Renderer *renderer, float x1, float y1, float x2, float y2);
bool SDL_RenderPoint(SDL_Renderer *renderer, float x, float y);
bool SDL_RenderPoints(SDL_Renderer *renderer, const SDL_FPoint *points, int count);
SDL_Surface * SDL_RenderReadPixels(SDL_Renderer *renderer, const SDL_Rect *rect);
bool SDL_RenderRect(SDL_Renderer *renderer, const SDL_FRect *rect);
bool SDL_RenderTexture(SDL_Renderer *renderer, SDL_Texture *texture, const SDL_FRect *srcrect, const SDL_FRect *dstrect);
bool SDL_RenderTextureRotated(SDL_Renderer *renderer, SDL_Texture *texture, const SDL_FRect *srcrect, const SDL_FRect *dstrect, double angle, const SDL_FPoint *center, SDL_FlipMode flip);
bool SDL_SetRenderDrawBlendMode(SDL_Renderer *renderer, SDL_BlendMode blendMode);
bool SDL_SetRenderDrawColor(SDL_Renderer *renderer, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
bool SDL_SetRenderTarget(SDL_Renderer *renderer, SDL_Texture *texture);
bool SDL_SetSurfaceBlendMode(SDL_Surface *surface, SDL_BlendMode blendMode);
bool SDL_SetTextureAlphaMod(SDL_Texture *texture, Uint8 alpha);
bool SDL_SetTextureBlendMode(SDL_Texture *texture, SDL_BlendMode blendMode);
bool SDL_SetTextureColorMod(SDL_Texture *texture, Uint8 r, Uint8 g, Uint8 b);
bool SDL_SetTextureScaleMode(SDL_Texture *texture, SDL_ScaleMode scaleMode);
bool SDL_UpdateTexture(SDL_Texture *texture, const SDL_Rect *rect, const void *pixels, int pitch);

#ifdef __cplusplus
}
#endif

#endif
