#ifndef PD_TONE_H
#define PD_TONE_H

#include <stdint.h>

// Tone and ink tuning for the 8-bit to 1-bit pipeline; everything is adjustable here.

#define PD_INK_THRESHOLD 40
// Pairs of (gray upper bound inclusive, dither level 0..16); the last bound must be 255.
#define PD_TONE_BANDS 44,0, 80,2, 140,4, 192,8, 255,16

// Line-art cells: 8x8 cells with a pixel at or above BRIGHT, all other opaque pixels at or below DARK, and at least MIN_DARK dark or transparent; their bright pixels are drawn white.
#define PD_LINEART_BRIGHT 141
#define PD_LINEART_DARK 80
#define PD_LINEART_MIN_DARK 16

static inline uint8_t PD_GrayFormula(uint8_t r, uint8_t g, uint8_t b)
{
    unsigned mx = r > g ? r : g;
    if (b > mx)
    {
        mx = b;
    }
    unsigned luma = ((unsigned) r * 77u + (unsigned) g * 150u + (unsigned) b * 29u) >> 8;
    return (uint8_t) ((2u * mx + luma) / 3u);
}

static inline uint8_t PD_ToneLevel(unsigned gray)
{
    static const uint8_t bands[] = {PD_TONE_BANDS};
    unsigned i = 0;
    while (bands[i] < 255u && gray > bands[i])
    {
        i += 2;
    }
    return bands[i + 1];
}

#endif
