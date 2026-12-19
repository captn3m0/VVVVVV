#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hostpd.h"
#include "lodepng.h"

static uint8_t frame[LCD_ROWS * LCD_ROWSIZE];
static uint8_t shown[LCD_ROWS * LCD_ROWSIZE];
static bool dirty[LCD_ROWS];
static LCDSolidColor background = kColorWhite;
static LCDBitmapDrawMode draw_mode = kDrawModeCopy;
static int off_x, off_y, warned;
static LCDRect clip = { 0, LCD_COLUMNS, 0, LCD_ROWS };
static LCDRect screen_clip = { 0, LCD_COLUMNS, 0, LCD_ROWS };

static uint8_t *g_frame(void) { return frame; }
static uint8_t *g_display_frame(void) { return shown; }

static void g_mark(int start, int end)
{
	if (start < 0) start = 0;
	if (end >= LCD_ROWS) end = LCD_ROWS - 1;
	for (int y = start; y <= end; y++)
		dirty[y] = true;
}

// Shows the rows marked updated; warns once if other rows changed unmarked.
void hp_gfx_flush(void)
{
	int lo = -1, hi = -1;
	for (int y = 0; y < LCD_ROWS; y++) {
		uint8_t *a = frame + y * LCD_ROWSIZE, *b = shown + y * LCD_ROWSIZE;
		if (dirty[y]) {
			memcpy(b, a, LCD_ROWSIZE);
			dirty[y] = false;
		} else if (memcmp(a, b, LCD_COLUMNS / 8)) {
			if (lo < 0) lo = y;
			hi = y;
		}
	}
	if (lo >= 0 && warned++ < 3)
		fprintf(stderr, "hostpd: warning: frame %d: rows %d-%d of getFrame() changed but were not passed to markUpdatedRows(); hardware would not show them\n",
			hp.frame, lo, hi);
}

static void g_display(void) { hp_gfx_flush(); }

static void put(int x, int y, LCDColor c, bool use_clip)
{
	if (x < 0 || y < 0 || x >= LCD_COLUMNS || y >= LCD_ROWS)
		return;
	if (use_clip && (x < clip.left || x >= clip.right || y < clip.top || y >= clip.bottom ||
			x < screen_clip.left || x >= screen_clip.right || y < screen_clip.top || y >= screen_clip.bottom))
		return;
	uint8_t *p = frame + y * LCD_ROWSIZE + (x >> 3);
	uint8_t bit = 0x80 >> (x & 7);
	if (c > kColorXOR) {
		const uint8_t *pat = (const uint8_t *)c;
		if (!((pat[8 + (y & 7)] >> (7 - (x & 7))) & 1))
			return;
		c = (pat[y & 7] >> (7 - (x & 7))) & 1 ? kColorWhite : kColorBlack;
	}
	if (c == kColorWhite) *p |= bit;
	else if (c == kColorBlack) *p &= ~bit;
	else if (c == kColorXOR) *p ^= bit;
}

static void g_clear(LCDColor c)
{
	for (int y = 0; y < LCD_ROWS; y++)
		for (int x = 0; x < LCD_COLUMNS; x++)
			put(x, y, c, false);
	g_mark(0, LCD_ROWS - 1);
}

static void g_set_bg(LCDSolidColor c) { background = c; }

static void g_fill_rect(int x, int y, int w, int h, LCDColor c)
{
	x += off_x;
	y += off_y;
	for (int j = y; j < y + h; j++)
		for (int i = x; i < x + w; i++)
			put(i, j, c, true);
	g_mark(y, y + h - 1);
}

static void g_draw_rect(int x, int y, int w, int h, LCDColor c)
{
	x += off_x;
	y += off_y;
	for (int i = x; i < x + w; i++) {
		put(i, y, c, true);
		put(i, y + h - 1, c, true);
	}
	for (int j = y; j < y + h; j++) {
		put(x, j, c, true);
		put(x + w - 1, j, c, true);
	}
	g_mark(y, y + h - 1);
}

static void g_set_pixel(int x, int y, LCDColor c)
{
	put(x + off_x, y + off_y, c, true);
	g_mark(y + off_y, y + off_y);
}

static void g_set_offset(int dx, int dy) { off_x = dx; off_y = dy; }

static void g_set_clip(int x, int y, int w, int h) { clip = LCDMakeRect(x, y, w, h); }
static void g_clear_clip(void) { clip = LCD_SCREEN_RECT; }
static void g_set_screen_clip(int x, int y, int w, int h) { screen_clip = LCDMakeRect(x, y, w, h); }

static LCDBitmapDrawMode g_set_mode(LCDBitmapDrawMode m)
{
	LCDBitmapDrawMode old = draw_mode;
	draw_mode = m;
	return old;
}

// Loaders fail like the real API (NULL plus *outerr) after naming the stub once.
static const char *load_fail(const char *name, int *once, const char **outerr)
{
	if (!*once) {
		*once = 1;
		hp_unimpl("graphics", name);
	}
	if (outerr)
		*outerr = "hostpd: image and font loading is not implemented";
	return NULL;
}

static LCDFont *g_load_font(const char *path, const char **err)
{
	static int once;
	load_fail("loadFont", &once, err);
	return NULL;
}

static LCDBitmap *g_load_bitmap(const char *path, const char **err)
{
	static int once;
	load_fail("loadBitmap", &once, err);
	return NULL;
}

static LCDBitmapTable *g_load_table(const char *path, const char **err)
{
	static int once;
	load_fail("loadBitmapTable", &once, err);
	return NULL;
}

static void g_load_into_bitmap(const char *path, LCDBitmap *b, const char **err)
{
	static int once;
	load_fail("loadIntoBitmap", &once, err);
}

static void g_load_into_table(const char *path, LCDBitmapTable *t, const char **err)
{
	static int once;
	load_fail("loadIntoBitmapTable", &once, err);
}

int hp_gfx_write_png(const char *path, int scale)
{
	int w = LCD_COLUMNS * scale, h = LCD_ROWS * scale;
	hp_heap_pause(1);
	uint8_t *img = malloc((size_t)w * h);
	if (!img) {
		hp_heap_pause(0);
		return -1;
	}
	for (int y = 0; y < h; y++) {
		const uint8_t *row = shown + (y / scale) * LCD_ROWSIZE;
		for (int x = 0; x < w; x++) {
			int sx = x / scale;
			int white = (row[sx >> 3] >> (7 - (sx & 7))) & 1;
			img[(size_t)y * w + x] = (white ^ hp.display_inverted) ? 255 : 0;
		}
	}
	LodePNGState st;
	unsigned char *png = NULL;
	size_t pngsize = 0;
	lodepng_state_init(&st);
	st.encoder.auto_convert = 0;
	st.info_raw.colortype = st.info_png.color.colortype = LCT_GREY;
	st.info_raw.bitdepth = st.info_png.color.bitdepth = 8;
	unsigned err = lodepng_encode(&png, &pngsize, img, w, h, &st);
	if (!err)
		err = lodepng_save_file(png, pngsize, path);
	free(png);
	lodepng_state_cleanup(&st);
	free(img);
	hp_heap_pause(0);
	if (err)
		fprintf(stderr, "hostpd: png %s: %s\n", path, lodepng_error_text(err));
	return err ? -1 : 0;
}

// Pixels of the displayed frame that differ from a 400x240 binary PBM (set bit = black); -1 if unreadable
int hp_gfx_diff_pbm(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return -1;
	int w = 0, h = 0, diff = 0;
	if (fscanf(f, "P4 %d %d", &w, &h) != 2 || w != LCD_COLUMNS || h != LCD_ROWS || fgetc(f) == EOF) {
		fclose(f);
		return -1;
	}
	for (int y = 0; y < h; y++) {
		uint8_t row[LCD_COLUMNS / 8];
		if (fread(row, 1, sizeof row, f) != sizeof row) {
			fclose(f);
			return -1;
		}
		for (int x = 0; x < w; x++) {
			int black = (row[x >> 3] >> (7 - (x & 7))) & 1;
			int white = (shown[y * LCD_ROWSIZE + (x >> 3)] >> (7 - (x & 7))) & 1;
			diff += black == white;
		}
	}
	fclose(f);
	return diff;
}

struct LCDBitmap {
	int w, h, rowbytes;
	uint8_t *data;
};

static LCDBitmap *ctx_stack[8];
static int ctx_depth;

static void bm_put(LCDBitmap *b, int x, int y, int white)
{
	if (x < 0 || y < 0 || x >= b->w || y >= b->h)
		return;
	uint8_t *p = b->data + y * b->rowbytes + (x >> 3);
	if (white)
		*p |= 0x80 >> (x & 7);
	else
		*p &= ~(0x80 >> (x & 7));
}

static void bm_fill(LCDBitmap *b, LCDColor c)
{
	memset(b->data, c == kColorBlack ? 0 : 0xff, (size_t)b->rowbytes * b->h);
}

static LCDBitmap *g_new_bitmap(int w, int h, LCDColor bg)
{
	LCDBitmap *b = calloc(1, sizeof *b);
	if (!b)
		return NULL;
	b->w = w;
	b->h = h;
	b->rowbytes = (w + 31) / 32 * 4;
	b->data = malloc((size_t)b->rowbytes * h);
	if (!b->data) {
		free(b);
		return NULL;
	}
	bm_fill(b, bg);
	return b;
}

static void g_free_bitmap(LCDBitmap *b)
{
	if (b) {
		free(b->data);
		free(b);
	}
}

static void g_bitmap_data(LCDBitmap *b, int *w, int *h, int *rowbytes, uint8_t **mask, uint8_t **data)
{
	if (w) *w = b->w;
	if (h) *h = b->h;
	if (rowbytes) *rowbytes = b->rowbytes;
	if (mask) *mask = NULL;
	if (data) *data = b->data;
}

static void g_clear_bitmap(LCDBitmap *b, LCDColor bg) { bm_fill(b, bg); }

static void g_push(LCDBitmap *b)
{
	if (ctx_depth < 8)
		ctx_stack[ctx_depth++] = b;
}

static void g_pop(void)
{
	if (ctx_depth > 0)
		ctx_depth--;
}

// Stand-in glyphs: a 6x10 cell per character with a code-dependent pattern, enough to see layout.
static int g_draw_text(const void *text, size_t len, PDStringEncoding enc, int x, int y)
{
	static int once;
	const char *t = text;
	LCDBitmap *b = ctx_depth ? ctx_stack[ctx_depth - 1] : NULL;
	if (!b) {
		if (!once++)
			hp_unimpl("graphics", "drawText (to the screen)");
		return 0;
	}
	int white = draw_mode == kDrawModeFillWhite;
	for (size_t i = 0; i < len && t[i]; i++) {
		unsigned c = (unsigned char)t[i];
		if (c == ' ')
			continue;
		for (int j = 0; j < 9; j++)
			for (int k = 0; k < 5; k++)
				if (j == 0 || j == 8 || k == 0 || k == 4 ? ((c >> ((j + k) & 7)) & 1) : ((c * 7 + j * 3 + k) % 5 < 2))
					bm_put(b, x + (int)i * 6 + k, y + 2 + j, white);
	}
	return 0;
}

static int g_text_width(LCDFont *f, const void *text, size_t len, PDStringEncoding enc, int tracking)
{
	const char *t = text;
	size_t n = 0;
	while (n < len && t[n])
		n++;
	return (int)n * 6;
}

int hp_bitmap_write_png(LCDBitmap *b, const char *path)
{
	hp_heap_pause(1);
	uint8_t *img = malloc((size_t)b->w * b->h);
	if (!img) {
		hp_heap_pause(0);
		return -1;
	}
	for (int y = 0; y < b->h; y++)
		for (int x = 0; x < b->w; x++)
			img[(size_t)y * b->w + x] = (b->data[y * b->rowbytes + (x >> 3)] >> (7 - (x & 7))) & 1 ? 255 : 0;
	LodePNGState st;
	unsigned char *png = NULL;
	size_t pngsize = 0;
	lodepng_state_init(&st);
	st.encoder.auto_convert = 0;
	st.info_raw.colortype = st.info_png.color.colortype = LCT_GREY;
	st.info_raw.bitdepth = st.info_png.color.bitdepth = 8;
	unsigned err = lodepng_encode(&png, &pngsize, img, b->w, b->h, &st);
	if (!err)
		err = lodepng_save_file(png, pngsize, path);
	free(png);
	lodepng_state_cleanup(&st);
	free(img);
	hp_heap_pause(0);
	if (err)
		fprintf(stderr, "hostpd: png %s: %s\n", path, lodepng_error_text(err));
	return err ? -1 : 0;
}

void hp_gfx_setup(struct playdate_graphics *g)
{
	memset(frame, 0xff, sizeof frame);
	memset(shown, 0xff, sizeof shown);
	*g = (struct playdate_graphics){
		.clear = g_clear, .setBackgroundColor = g_set_bg, .setDrawMode = g_set_mode,
		.setDrawOffset = g_set_offset, .setClipRect = g_set_clip, .clearClipRect = g_clear_clip,
		.fillRect = g_fill_rect, .drawRect = g_draw_rect, .getFrame = g_frame,
		.getDisplayFrame = g_display_frame, .markUpdatedRows = g_mark, .display = g_display,
		.setScreenClipRect = g_set_screen_clip, .loadFont = g_load_font, .loadBitmap = g_load_bitmap,
		.loadBitmapTable = g_load_table, .loadIntoBitmap = g_load_into_bitmap, .loadIntoBitmapTable = g_load_into_table, .setPixel = g_set_pixel,
		.newBitmap = g_new_bitmap, .freeBitmap = g_free_bitmap, .getBitmapData = g_bitmap_data, .clearBitmap = g_clear_bitmap,
		.pushContext = g_push, .popContext = g_pop, .drawText = g_draw_text, .getTextWidth = g_text_width,
	};
}
