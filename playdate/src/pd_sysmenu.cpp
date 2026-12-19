#include "pd_port.h"
#include "pd_gfx_internal.h"

#include <string.h>
#include <string>
#include <vector>

#include "Enums.h"
#include "Font.h"
#include "Game.h"
#include "Graphics.h"
#include "Localization.h"
#include "LocalizationStorage.h"
#include "Map.h"
#include "Screen.h"
#include "Vlogging.h"

void recomputetextboxes(void);

static const int image_w = 400;
static const int image_h = 240;
static const int map_left = 40;
static const int name_top = 208;
static const int name_wrap = 190;
static const int max_label = 12;
static const int fog_value = 40;

static PDMenuItem* lang_item = NULL;
static bool lang_built = false;
static int pending_lang = -1;
static std::vector<std::string> lang_labels;
static const char* lang_label_ptrs[32];
static LCDBitmap* menu_bitmap = NULL;

static bool plain_ascii(const std::string& text)
{
    for (size_t i = 0; i < text.size(); ++i)
    {
        const unsigned char c = (unsigned char) text[i];
        if (c < 0x20 || c > 0x7e)
        {
            return false;
        }
    }
    return !text.empty();
}

static int current_language_index(void)
{
    for (size_t i = 0; i < loc::languagelist.size() && i < lang_labels.size(); ++i)
    {
        if (loc::languagelist[i].code == loc::lang)
        {
            return (int) i;
        }
    }
    return -1;
}

// The game's own language screen and the translator tools own the language while they are up
static bool language_switch_safe(void)
{
    if (game.translator_cutscene_test || game.translator_exploring)
    {
        return false;
    }
    switch (game.gamestate)
    {
    case GAMEMODE:
    case MAPMODE:
    case TELEPORTERMODE:
    case GAMECOMPLETE:
    case GAMECOMPLETE2:
        return true;
    case TITLEMODE:
        return game.currentmenuname != Menu::language && !loc::pre_title_lang_menu && !loc::show_translator_menu;
    default:
        return false;
    }
}

static void apply_language(const int index)
{
    if (index < 0 || (size_t) index >= loc::languagelist.size())
    {
        return;
    }
    const std::string previous = loc::lang;
    loc::languagelist_curlang = index;
    loc::lang = loc::languagelist[index].code;
    loc::loadtext(false);
    loc::lang_set = loc::lang_set_current;
    graphics.grphx.init_translations();
    if (previous == loc::lang)
    {
        return;
    }
    recomputetextboxes();
    if (game.gamestate == TITLEMODE)
    {
        game.createmenu(game.currentmenuname, true);
    }
    game.savestatsandsettings();
}

static void language_changed(void* userdata)
{
    (void) userdata;
    const int chosen = pd->system->getMenuItemValue(lang_item);
    pending_lang = chosen == current_language_index() ? -1 : chosen;
}

static void build_language_item(void)
{
    lang_built = true;
    if (loc::languagelist.empty())
    {
        loc::loadlanguagelist();
    }
    const size_t count = loc::languagelist.size() < 32 ? loc::languagelist.size() : 32;
    if (count < 2)
    {
        return;
    }
    for (size_t i = 0; i < count; ++i)
    {
        const loc::LangMeta& meta = loc::languagelist[i];
        const bool use_name = plain_ascii(meta.nativename) && meta.nativename.size() <= (size_t) max_label;
        lang_labels.push_back(use_name ? meta.nativename : meta.code);
    }
    for (size_t i = 0; i < count; ++i)
    {
        lang_label_ptrs[i] = lang_labels[i].c_str();
    }
    vlog_info("Playdate: adding the language menu item, %d options...", (int) count);
    lang_item = pd->system->addOptionsMenuItem("language", lang_label_ptrs, (int) count, language_changed, NULL);
    vlog_info("Playdate: language menu item %s", lang_item != NULL ? "added" : "refused");
    const int index = current_language_index();
    if (lang_item != NULL && index >= 0)
    {
        pd->system->setMenuItemValue(lang_item, index);
    }
}

static void sync_language_item(void)
{
    if (lang_item == NULL || pending_lang >= 0)
    {
        return;
    }
    const int index = current_language_index();
    if (index >= 0 && pd->system->getMenuItemValue(lang_item) != index)
    {
        pd->system->setMenuItemValue(lang_item, index);
    }
}

// True when the next frame will build the language list or switch language, which loads and parses files
bool PD_SysMenuDeep(void)
{
    return !lang_built || pending_lang >= 0;
}

void PD_SysMenuFrame(void)
{
    if (!lang_built)
    {
        build_language_item();
    }
    if (pending_lang >= 0 && language_switch_safe())
    {
        apply_language(pending_lang);
        pending_lang = -1;
    }
    sync_language_item();
}

static bool map_available(void)
{
    if (game.gamestate != GAMEMODE && game.gamestate != MAPMODE && game.gamestate != TELEPORTERMODE)
    {
        return false;
    }
    return !map.finalmode && !(map.custommode && !map.customshowmm);
}

static void draw_minimap(const MapRenderData& data)
{
    if (map.custommode && map.customshowmm)
    {
        graphics.drawpixeltextbox(35 + data.xoff, 16 + data.yoff, data.pixelsx + 10, data.pixelsy + 10, 65, 185, 207);
        if (graphics.customminimaps[map.currentregion] != NULL)
        {
            graphics.draw_region_image(map.currentregion, 40 + data.xoff, 21 + data.yoff, data.pixelsx, data.pixelsy);
        }
        else if (map.currentregion == 0 && graphics.minimap_mounted)
        {
            graphics.drawpartimage(IMAGE_MINIMAP, 40 + data.xoff, 21 + data.yoff, data.pixelsx, data.pixelsy);
        }
        else
        {
            graphics.drawpartimage(IMAGE_CUSTOMMINIMAP, 40 + data.xoff, 21 + data.yoff, data.pixelsx, data.pixelsy);
        }
        return;
    }
    graphics.drawpixeltextbox(35, 16, 250, 190, 65, 185, 207);
    graphics.drawimage(IMAGE_MINIMAP, 40, 21, false);
}

static void draw_fog(const MapRenderData& data)
{
    for (int j = data.starty; j < data.starty + data.height; j++)
    {
        for (int i = data.startx; i < data.startx + data.width; i++)
        {
            if (map.isexplored(i, j))
            {
                continue;
            }
            const int cell_x = data.xoff + 40 + ((i - data.startx) * (12 * data.zoom));
            const int cell_y = data.yoff + 21 + ((j - data.starty) * (9 * data.zoom));
            graphics.fill_rect(cell_x, cell_y, 12 * data.zoom, 9 * data.zoom, fog_value, fog_value, fog_value);
        }
    }
}

// Returns the marker's centre x in map space, or -1 when the room is outside the drawn map
static int draw_marker(const MapRenderData& data)
{
    const int room_x = game.roomx - data.startx - 100;
    const int room_y = game.roomy - data.starty - 100;
    const int pixels_x = room_x * 12;
    const int pixels_y = room_y * 9;

    if (!map.custommode && game.roomx == 109)
    {
        graphics.draw_rect(40 + pixels_x, 21, 12, 180, 0, 0, 0);
        graphics.draw_rect(40 + pixels_x + 2, 21 + 2, 12 - 4, 180 - 4, 255, 255, 255);
        return 40 + pixels_x + 6;
    }
    if (room_x < 0 || room_y < 0 || room_x >= data.width || room_y >= data.height)
    {
        return -1;
    }
    const int x = 40 + (pixels_x * data.zoom) + data.xoff;
    const int y = 21 + (pixels_y * data.zoom) + data.yoff;
    graphics.draw_rect(x, y, 12 * data.zoom, 9 * data.zoom, 0, 0, 0);
    graphics.draw_rect(x + 1, y + 1, 12 * data.zoom - 2, 9 * data.zoom - 2, 255, 255, 255);
    graphics.draw_rect(x + 2, y + 2, 12 * data.zoom - 4, 9 * data.zoom - 4, 255, 255, 255);
    return x + 6 * data.zoom;
}

static void draw_room_name(void)
{
    const char* name;
    if (map.hiddenname[0] != '\0')
    {
        name = loc::gettext_roomname_special(map.hiddenname);
    }
    else
    {
        name = loc::gettext_roomname(map.custommode, game.roomx, game.roomy, map.roomname, map.roomname_special);
    }
    font::print_wrap(PR_FONT_LEVEL | PR_CEN, -1, name_top + 2, name, 255, 255, 255, SDL_max(10, font::height(PR_FONT_LEVEL)), name_wrap);
}

static uint8_t shade(const PD_Tex* tex, const int x, const int y)
{
    if (x < 0 || y < 0 || x >= tex->w || y >= tex->h)
    {
        return 0;
    }
    const size_t at = (size_t) y * (size_t) tex->w + (size_t) x;
    return (uint8_t) ((unsigned) PD_TexGray(tex, at) * (unsigned) PD_TexAlpha(tex, at) / 255u);
}

// At or above mid-gray white, the band below it a checkerboard, the rest black
static bool dither(const uint8_t gray, const int x, const int y)
{
    if (gray >= 128)
    {
        return true;
    }
    if (gray == PD_Gray(fog_value, fog_value, fog_value))
    {
        return (x & 1) == 0 && (y & 1) == 0;
    }
    return gray >= 64 && ((x + y) & 1) == 0;
}

static void convert_map(const PD_Tex* tex, const int offset)
{
    int width = 0, height = 0, rowbytes = 0;
    uint8_t* data = NULL;
    pd->graphics->getBitmapData(menu_bitmap, &width, &height, &rowbytes, NULL, &data);
    for (int y = 0; y < image_h; ++y)
    {
        uint8_t* row = data + (size_t) y * (size_t) rowbytes;
        for (int x = 0; x < image_w; ++x)
        {
            int source = x - map_left;
            if (y >= name_top)
            {
                source = (x >= offset && x < offset + image_w / 2) ? x - offset + 60 : -1;
            }
            const bool white = dither(shade(tex, source, y), x, y);
            if (white)
            {
                row[x >> 3] |= (uint8_t) (0x80 >> (x & 7));
            }
            else
            {
                row[x >> 3] &= (uint8_t) ~(0x80 >> (x & 7));
            }
        }
    }
}

static bool build_map_image(int* offset)
{
    SDL_Texture* previous = SDL_GetRenderTarget(gameScreen.m_renderer);
    SDL_Texture* target = SDL_CreateTexture(gameScreen.m_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, PD_SCREEN_W, PD_SCREEN_H);
    if (target == NULL)
    {
        return false;
    }
    const MapRenderData data = map.get_render_data();
    graphics.set_render_target(target);
    graphics.clear();
    draw_minimap(data);
    draw_fog(data);
    const int centre = draw_marker(data);
    int shift = centre < 0 ? 0 : map_left + centre - image_w / 4;
    shift = shift < 0 ? 0 : (shift > image_w / 2 ? image_w / 2 : shift);
    draw_room_name();
    graphics.set_render_target(previous);
    PD_GfxSettle((PD_Tex*) target);
    convert_map((const PD_Tex*) target, shift);
    SDL_DestroyTexture(target);
    *offset = shift;
    return true;
}

static void build_card_image(void)
{
    static const char* lines[] = {
        "VVVVVV controls",
        "",
        "A: flip, confirm",
        "B: map, interact",
        "   (back in menus)",
        "Crank up or down:",
        "   set gravity",
        "Crank in menus:",
        "   step through",
        "Menu: pause menu,",
        "   respawn, language",
    };
    pd->graphics->clearBitmap(menu_bitmap, kColorBlack);
    pd->graphics->pushContext(menu_bitmap);
    pd->graphics->setDrawMode(kDrawModeFillWhite);
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i)
    {
        pd->graphics->drawText(lines[i], strlen(lines[i]), kASCIIEncoding, 12, 8 + (int) i * 20);
    }
    pd->graphics->popContext();
}

void PD_SysMenuPause(void)
{
    if (!lang_built)
    {
        return;
    }
    sync_language_item();
    if (menu_bitmap == NULL)
    {
        menu_bitmap = pd->graphics->newBitmap(image_w, image_h, kColorBlack);
        if (menu_bitmap == NULL)
        {
            return;
        }
    }
    int offset = 0;
    if (!map_available() || !build_map_image(&offset))
    {
        offset = 0;
        build_card_image();
    }
    pd->system->setMenuImage(menu_bitmap, offset);
}
