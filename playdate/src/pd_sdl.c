#include <SDL3/SDL.h>
#include "pd_api.h"

extern PlaydateAPI* pd;

static char pd_sdl_error[256];

const char* SDL_GetError(void)
{
	return pd_sdl_error;
}

bool SDL_SetError(const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(pd_sdl_error, sizeof(pd_sdl_error), fmt, ap);
	va_end(ap);
	return false;
}

bool SDL_ClearError(void)
{
	pd_sdl_error[0] = '\0';
	return true;
}

size_t SDL_strlcpy(char* dst, const char* src, size_t maxlen)
{
	size_t srclen = strlen(src);
	if (maxlen > 0)
	{
		size_t n = srclen < maxlen - 1 ? srclen : maxlen - 1;
		memcpy(dst, src, n);
		dst[n] = '\0';
	}
	return srclen;
}

size_t SDL_strlcat(char* dst, const char* src, size_t maxlen)
{
	size_t dstlen = strnlen(dst, maxlen);
	size_t srclen = strlen(src);
	if (dstlen == maxlen)
	{
		return maxlen + srclen;
	}
	SDL_strlcpy(dst + dstlen, src, maxlen - dstlen);
	return dstlen + srclen;
}

int SDL_strcasecmp(const char* a, const char* b)
{
	for (;;)
	{
		int ca = SDL_tolower((unsigned char) *a++);
		int cb = SDL_tolower((unsigned char) *b++);
		if (ca != cb || ca == 0)
		{
			return ca - cb;
		}
	}
}

Uint64 SDL_GetTicks(void)
{
	return pd->system->getCurrentTimeMilliseconds();
}

void SDL_Delay(Uint32 ms)
{
	(void) ms;
}

bool SDL_Init(SDL_InitFlags flags)
{
	(void) flags;
	return true;
}

void SDL_Quit(void)
{
}

bool SDL_SetHintWithPriority(const char* name, const char* value, SDL_HintPriority priority)
{
	(void) name;
	(void) value;
	(void) priority;
	return true;
}

bool SDL_GetHintBoolean(const char* name, bool default_value)
{
	(void) name;
	return default_value;
}

bool SDL_ShowSimpleMessageBox(SDL_MessageBoxFlags flags, const char* title, const char* message, SDL_Window* window)
{
	(void) flags;
	(void) window;
	pd->system->logToConsole("%s: %s", title ? title : "", message ? message : "");
	return true;
}

char* SDL_GetClipboardText(void)
{
	char* empty = (char*) malloc(1);
	if (empty != NULL)
	{
		empty[0] = '\0';
	}
	return empty;
}

bool SDL_SetClipboardText(const char* text)
{
	(void) text;
	return true;
}

bool SDL_OpenURL(const char* url)
{
	(void) url;
	return SDL_SetError("No URL handler on Playdate");
}

bool SDL_StartTextInput(SDL_Window* window)
{
	(void) window;
	return true;
}

bool SDL_StopTextInput(SDL_Window* window)
{
	(void) window;
	return true;
}

bool SDL_TextInputActive(SDL_Window* window)
{
	(void) window;
	return false;
}

bool SDL_SetTextInputArea(SDL_Window* window, const SDL_Rect* rect, int cursor)
{
	(void) window;
	(void) rect;
	(void) cursor;
	return true;
}

bool SDL_MinimizeWindow(SDL_Window* window)
{
	(void) window;
	return true;
}

bool SDL_ShowWindow(SDL_Window* window)
{
	(void) window;
	return true;
}

SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad* gamepad)
{
	(void) gamepad;
	return SDL_GAMEPAD_TYPE_UNKNOWN;
}

Uint16 SDL_GetGamepadVendor(SDL_Gamepad* gamepad)
{
	(void) gamepad;
	return 0;
}

Uint16 SDL_GetGamepadProduct(SDL_Gamepad* gamepad)
{
	(void) gamepad;
	return 0;
}
