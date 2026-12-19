#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <string>
#include <vector>

#include <tinyxml2.h>

#include "FileSystemUtils.h"
#include "Alloc.h"
#include "Graphics.h"
#include "Vlogging.h"
#include "UTF8.h"
extern "C"
{
#include "playghost.h"
}
#include "pd_port.h"

void FILESYSTEM_loadFilePrefixToMemory(const char* name, unsigned char** mem, size_t* len, size_t max_len);

GraphicsStub graphics = {0, true};

size_t vformat_buf_valist(char* buffer, size_t buffer_len, const char* format_string, const char* args_index, va_list args)
{
    (void) args_index;
    return (size_t) vsnprintf(buffer, buffer_len, format_string, args);
}

bool is_positive_num(const char* str, const bool hex)
{
    (void) hex;
    return *str != '\0';
}

PlaydateAPI* pd;

static int failures = 0;
static int checks = 0;

#define CHECK(cond) \
    do \
    { \
        checks++; \
        if (!(cond)) \
        { \
            failures++; \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

static std::string root;
static std::string bundleDir;
static std::string dataDir;

static PlaydateAPI api;
static playdate_file realFile;
static playdate_file wrapFile;
static playdate_sys sysApi;

static int listTwice = 0;
static long failWriteAfter = -1;
static long written = 0;
static int noReplaceRename = 0;
static int unlinkCalls = 0;
static std::string lastUnlinked;
static long bytesRead = 0;
static long failReadAfter = -1;

unsigned pd_test_flags = 0;
void PD_Breathe(void) {}

static unsigned w_ms(void)
{
    return 5;
}

static int w_listfiles(const char* path, void (*cb)(const char*, void*), void* ud, int hidden)
{
    int r = realFile.listfiles(path, cb, ud, hidden);
    if (listTwice)
    {
        realFile.listfiles(path, cb, ud, hidden);
    }
    return r;
}

static int w_write(SDFile* f, const void* buf, unsigned int len)
{
    if (failWriteAfter >= 0)
    {
        long room = failWriteAfter - written;
        if (room < (long) len)
        {
            unsigned int part = room > 0 ? (unsigned int) room : 0;
            written += part;
            return part == 0 ? -1 : realFile.write(f, buf, part);
        }
    }
    written += len;
    return realFile.write(f, buf, len);
}

static int w_read(SDFile* f, void* buf, unsigned int len)
{
    if (failReadAfter >= 0 && bytesRead >= failReadAfter)
    {
        return -1;
    }
    int n = realFile.read(f, buf, len);
    if (n > 0)
    {
        bytesRead += n;
    }
    return n;
}

static int w_rename(const char* from, const char* to)
{
    FileStat st;
    if (noReplaceRename && realFile.stat(to, &st) == 0)
    {
        return -1;
    }
    return realFile.rename(from, to);
}

static int w_unlink(const char* path, int recursive)
{
    unlinkCalls++;
    lastUnlinked = path;
    return realFile.unlink(path, recursive);
}

static void w_log(const char* fmt, ...)
{
    (void) fmt;
}

static void sh(const std::string& cmd)
{
    if (system(cmd.c_str()) != 0)
    {
        printf("command failed: %s\n", cmd.c_str());
        exit(2);
    }
}

static void put(const std::string& base, const std::string& rel, const std::string& content)
{
    std::string full = base + "/" + rel;
    sh("mkdir -p \"$(dirname '" + full + "')\"");
    FILE* f = fopen(full.c_str(), "wb");
    fwrite(content.data(), 1, content.size(), f);
    fclose(f);
}

static std::string slurp(const std::string& path)
{
    std::string out;
    FILE* f = fopen(path.c_str(), "rb");
    if (f == NULL)
    {
        return "<missing>";
    }
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
    {
        out.append(buf, n);
    }
    fclose(f);
    return out;
}

static std::vector<std::string> names(const std::string& dir)
{
    std::vector<std::string> v;
    DIR* d = opendir(dir.c_str());
    for (struct dirent* e; d != NULL && (e = readdir(d));)
    {
        if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0)
        {
            v.push_back(e->d_name);
        }
    }
    if (d != NULL)
    {
        closedir(d);
    }
    return v;
}

static void freshDirs(void)
{
    FILESYSTEM_deinit();
    sh("rm -rf '" + root + "'/bundle '" + root + "'/data");
    sh("mkdir -p '" + root + "'/bundle '" + root + "'/data");
    listTwice = 0;
    failWriteAfter = -1;
    written = 0;
    noReplaceRename = 0;
    graphics.reloads = 0;
    graphics.ok = true;
}

static bool initFs(void)
{
    return FILESYSTEM_init(NULL, NULL, NULL, NULL, NULL) == 1;
}

static std::string load(const char* name, bool asset = false)
{
    unsigned char* mem = NULL;
    size_t len = 123;
    if (asset)
    {
        FILESYSTEM_loadAssetToMemory(name, &mem, &len);
    }
    else
    {
        FILESYSTEM_loadFileToMemory(name, &mem, &len);
    }
    if (mem == NULL)
    {
        return len == 0 ? "<null>" : "<null,len!=0>";
    }
    CHECK(mem[len] == '\0');
    std::string s((const char*) mem, len);
    VVV_free(mem);
    return s;
}

static std::vector<std::string> listAll(const char* folder, int mode)
{
    std::vector<std::string> v;
    EnumHandle h = {};
    const char* item;
    while (true)
    {
        if (mode == 0)
        {
            item = FILESYSTEM_enumerate(folder, &h);
        }
        else if (mode == 1)
        {
            item = FILESYSTEM_enumerateAssets(folder, &h);
        }
        else
        {
            item = FILESYSTEM_enumerateLanguageCodes(&h);
        }
        if (item == NULL)
        {
            break;
        }
        v.push_back(item);
    }
    FILESYSTEM_freeEnumerate(&h);
    return v;
}

static bool has(const std::vector<std::string>& v, const char* s)
{
    int n = 0;
    for (size_t i = 0; i < v.size(); ++i)
    {
        n += v[i] == s;
    }
    return n == 1;
}

static void testReadPrecedence(void)
{
    freshDirs();
    put(bundleDir, "graphics/tiles.png", "bundle-tiles");
    put(bundleDir, "graphics/only_bundle.bin", std::string("a\0b", 3));
    put(dataDir, "graphics/tiles.png", "data-tiles");
    put(bundleDir, "graphics/font.fontmeta", "x");
    put(bundleDir, "lang/en/strings.xml", "x");

    CHECK(!FILESYSTEM_isInit());
    CHECK(initFs());
    CHECK(FILESYSTEM_isInit());
    CHECK(load("graphics/tiles.png") == "data-tiles");
    CHECK(load("graphics/only_bundle.bin") == std::string("a\0b", 3));
    CHECK(load("graphics/nothing.png") == "<null>");
    put(bundleDir, "graphics/empty", "");
    CHECK(load("graphics/empty") == "");

    unsigned char* mem = (unsigned char*) 1;
    FILESYSTEM_loadFileToMemory(NULL, &mem, NULL);
    CHECK(mem == NULL);

    CHECK(FILESYSTEM_doesLangDirExist());
    CHECK(FILESYSTEM_doesFontsDirExist());
    CHECK(!FILESYSTEM_isMounted("levels/x.vvvvvv"));
    CHECK(FILESYSTEM_isFile("graphics/tiles.png"));
    CHECK(!FILESYSTEM_isFile("graphics"));

    CHECK(FILESYSTEM_loadAssetRWops("music/x.ogg") == NULL);
    CHECK(!FILESYSTEM_loadBinaryBlob(NULL, "vvvvvvmusic.vvv"));
    CHECK(!FILESYSTEM_openDirectoryEnabled());
    CHECK(!FILESYSTEM_openDirectory("saves"));
    CHECK(!FILESYSTEM_setLangWriteDir());
    CHECK(!FILESYSTEM_restoreWriteDir());
    CHECK(names(dataDir).size() == 3);
    CHECK(names(dataDir + "/saves").empty() && names(dataDir + "/levels").empty());
}

static void testInitFailure(void)
{
    freshDirs();
    put(bundleDir, "lang/en/strings.xml", "x");
    CHECK(!initFs());
    CHECK(!FILESYSTEM_isInit());
    CHECK(!FILESYSTEM_saveFile("saves/a", (const unsigned char*) "x", 1));
    put(bundleDir, "graphics/tiles.png", "x");
    CHECK(initFs());
    CHECK(FILESYSTEM_doesLangDirExist());
    CHECK(!FILESYSTEM_doesFontsDirExist());
}

static void testWrite(void)
{
    freshDirs();
    put(bundleDir, "graphics/tiles.png", "x");
    CHECK(initFs());

    const unsigned char hello[] = {'h', 'i', 0, 'x'};
    CHECK(FILESYSTEM_saveFile("saves/unlock.vvv", hello, sizeof(hello)));
    CHECK(load("saves/unlock.vvv") == std::string("hi\0x", 4));
    CHECK(slurp(dataDir + "/saves/unlock.vvv") == std::string("hi\0x", 4));

    CHECK(FILESYSTEM_saveFile("saves/a/b/deep.vvv", hello, 2));
    CHECK(load("saves/a/b/deep.vvv") == "hi");

    std::string big(100000, 'z');
    for (size_t i = 0; i < big.size(); i += 7)
    {
        big[i] = (char) i;
    }
    CHECK(FILESYSTEM_saveFile("saves/big.vvv", (const unsigned char*) big.data(), big.size()));
    CHECK(load("saves/big.vvv") == big);

    CHECK(FILESYSTEM_saveFile("saves/zero.vvv", hello, 0));
    CHECK(load("saves/zero.vvv") == "");

    tinyxml2::XMLDocument doc;
    tinyxml2::XMLElement* e = doc.NewElement("Data");
    e->SetText("v\xc3\xa9");
    doc.InsertEndChild(e);
    CHECK(FILESYSTEM_saveTiXml2Document("saves/settings.vvv", doc));
    tinyxml2::XMLDocument back;
    CHECK(FILESYSTEM_loadTiXml2Document("saves/settings.vvv", back));
    CHECK(strcmp(back.FirstChildElement("Data")->GetText(), "v\xc3\xa9") == 0);
    CHECK(!FILESYSTEM_loadTiXml2Document("saves/nope.vvv", back));
    CHECK(!FILESYSTEM_loadAssetTiXml2Document("saves/nope.vvv", back));
    CHECK(FILESYSTEM_loadAssetTiXml2Document("saves/settings.vvv", back));

    CHECK(FILESYSTEM_delete("saves/zero.vvv"));
    CHECK(!FILESYSTEM_delete("saves/zero.vvv"));
}

static void testXmlLoad(void)
{
    freshDirs();
    put(bundleDir, "graphics/info.xml", "<R><V>bundle</V></R>");
    put(bundleDir, "both.xml", "<R><V>from-bundle</V></R>");
    put(dataDir, "both.xml", "<R><V>from-data</V></R>");
    put(dataDir, "empty.xml", "");
    put(dataDir, "broken.xml", "<R><V>unclosed</R>");
    put(dataDir, "levels/foo.vvvvvv", "lvl");
    put(dataDir, "levels/foo/graphics/info.xml", "<R><V>level</V></R>");
    CHECK(initFs());

    tinyxml2::XMLDocument doc;
    doc.Parse("<Keep/>");
    CHECK(!FILESYSTEM_loadTiXml2Document("nope.xml", doc));
    CHECK(!FILESYSTEM_loadAssetTiXml2Document("nope.xml", doc));
    CHECK(!doc.Error() && doc.FirstChildElement("Keep") != NULL);

    CHECK(FILESYSTEM_loadTiXml2Document("empty.xml", doc));
    CHECK(doc.ErrorID() == tinyxml2::XML_ERROR_EMPTY_DOCUMENT && doc.NoChildren());
    CHECK(FILESYSTEM_loadAssetTiXml2Document("empty.xml", doc));
    CHECK(doc.ErrorID() == tinyxml2::XML_ERROR_EMPTY_DOCUMENT);

    CHECK(FILESYSTEM_loadTiXml2Document("broken.xml", doc));
    CHECK(doc.Error() && doc.ErrorID() != tinyxml2::XML_ERROR_EMPTY_DOCUMENT);
    CHECK(FILESYSTEM_loadAssetTiXml2Document("broken.xml", doc));
    CHECK(doc.Error());

    CHECK(FILESYSTEM_loadTiXml2Document("both.xml", doc));
    CHECK(!doc.Error() && strcmp(doc.FirstChildElement("R")->FirstChildElement("V")->GetText(), "from-data") == 0);
    CHECK(FILESYSTEM_loadAssetTiXml2Document("graphics/info.xml", doc));
    CHECK(strcmp(doc.FirstChildElement("R")->FirstChildElement("V")->GetText(), "bundle") == 0);
    CHECK(FILESYSTEM_mountAssets("levels/foo.vvvvvv"));
    CHECK(FILESYSTEM_loadAssetTiXml2Document("graphics/info.xml", doc));
    CHECK(strcmp(doc.FirstChildElement("R")->FirstChildElement("V")->GetText(), "level") == 0);
    CHECK(FILESYSTEM_loadTiXml2Document("graphics/info.xml", doc));
    CHECK(strcmp(doc.FirstChildElement("R")->FirstChildElement("V")->GetText(), "bundle") == 0);
    FILESYSTEM_unmountAssets();

    const int count = 60000;
    std::string big = "<?xml version=\"1.0\"?>\n<R>\n";
    for (int i = 0; i < count; i++)
    {
        big += "  <E a=\"" + std::to_string(i) + "\">t&amp;" + std::to_string(i) + "</E>\n";
    }
    big += "</R>\n";
    put(dataDir, "big.xml", big);
    bytesRead = 0;
    CHECK(FILESYSTEM_loadTiXml2Document("big.xml", doc));
    CHECK(!doc.Error());
    int seen = 0;
    long sum = 0;
    for (tinyxml2::XMLElement* e = doc.FirstChildElement("R")->FirstChildElement("E"); e != NULL; e = e->NextSiblingElement("E"))
    {
        seen++;
        sum += e->IntAttribute("a");
    }
    CHECK(seen == count && sum == (long) count * (count - 1) / 2);
    CHECK(strcmp(doc.FirstChildElement("R")->LastChildElement("E")->GetText(), "t&59999") == 0);
    CHECK(bytesRead >= (long) big.size() && bytesRead <= (long) big.size() + 40000);
    tinyxml2::XMLDocument again;
    CHECK(FILESYSTEM_loadAssetTiXml2Document("big.xml", again) && !again.Error());

    failReadAfter = (long) big.size() / 2;
    bytesRead = 0;
    tinyxml2::XMLDocument failed;
    CHECK(!FILESYSTEM_loadTiXml2Document("big.xml", failed));
    failReadAfter = -1;
}

static void testAtomic(void)
{
    freshDirs();
    put(bundleDir, "graphics/tiles.png", "x");
    CHECK(initFs());

    std::string v1(5000, '1');
    std::string v2(70000, '2');
    CHECK(FILESYSTEM_saveFile("saves/q.vvv", (const unsigned char*) v1.data(), v1.size()));

    unlinkCalls = 0;
    CHECK(FILESYSTEM_saveFile("saves/q.vvv", (const unsigned char*) v2.data(), v2.size()));
    CHECK(load("saves/q.vvv") == v2);
    CHECK(unlinkCalls == 0);

    failWriteAfter = 40000;
    written = 0;
    CHECK(!FILESYSTEM_saveFile("saves/q.vvv", (const unsigned char*) v2.data(), 50000));
    failWriteAfter = -1;
    CHECK(load("saves/q.vvv") == v2);
    CHECK(names(dataDir + "/saves").size() == 1);

    failWriteAfter = 0;
    written = 0;
    CHECK(!FILESYSTEM_saveFile("saves/new.vvv", (const unsigned char*) v1.data(), 10));
    failWriteAfter = -1;
    CHECK(names(dataDir + "/saves").size() == 1);

    noReplaceRename = 1;
    unlinkCalls = 0;
    CHECK(FILESYSTEM_saveFile("saves/q.vvv", (const unsigned char*) v1.data(), v1.size()));
    noReplaceRename = 0;
    CHECK(load("saves/q.vvv") == v1);
    CHECK(unlinkCalls == 1 && lastUnlinked == "saves/q.vvv");
    CHECK(names(dataDir + "/saves").size() == 1);
}

static void testEnumerate(void)
{
    freshDirs();
    put(bundleDir, "graphics/tiles.png", "b");
    put(bundleDir, "graphics/font.png", "b");
    put(bundleDir, "graphics/.hidden", "b");
    put(bundleDir, "graphics/sub/inner.png", "b");
    put(dataDir, "graphics/tiles.png", "d");
    put(dataDir, "graphics/extra.png", "d");
    put(bundleDir, "lang/en/strings.xml", "b");
    put(bundleDir, "lang/fr/strings.xml", "b");
    put(bundleDir, "lang/.git/config", "b");
    put(bundleDir, "lang/readme.txt", "b");
    put(dataDir, "lang/fr/extra.xml", "d");
    put(dataDir, "lang/de/strings.xml", "d");
    put(bundleDir, "levels/one.vvvvvv", "1");
    put(bundleDir, "levels/two.vvvvvv", "2");
    put(bundleDir, "levels/two/graphics/a.png", "2");
    put(dataDir, "levels/two.vvvvvv", "2d");
    put(dataDir, "levels/mine.vvvvvv", "m");
    put(dataDir, "levels/old.zip", "z");
    CHECK(initFs());

    for (int pass = 0; pass < 2; ++pass)
    {
        listTwice = pass;
        std::vector<std::string> g = listAll("graphics", 0);
        CHECK(g.size() == 5);
        CHECK(has(g, "tiles.png") && has(g, "font.png") && has(g, ".hidden") && has(g, "sub") && has(g, "extra.png"));

        std::vector<std::string> codes = listAll("lang", 2);
        CHECK(codes.size() == 3);
        CHECK(has(codes, "en") && has(codes, "fr") && has(codes, "de"));

        std::vector<std::string> none = listAll("nonexistent", 0);
        CHECK(none.empty());
    }

    listTwice = 1;
    static std::vector<std::string> seen;
    seen.clear();
    FILESYSTEM_enumerateLevelDirFileNames([](const char* f) { seen.push_back(f); });
    CHECK(seen.size() == 5);
    CHECK(has(seen, "levels/one.vvvvvv") && has(seen, "levels/two.vvvvvv") && has(seen, "levels/mine.vvvvvv"));
    CHECK(has(seen, "levels/two") && has(seen, "levels/old.zip"));
    listTwice = 0;

    EnumHandle h = {};
    while (FILESYSTEM_enumerate("graphics", &h) != NULL) {}
    CHECK(FILESYSTEM_enumerate("graphics", &h) == NULL);
    FILESYSTEM_freeEnumerate(&h);
    FILESYSTEM_freeEnumerate(&h);
    FILESYSTEM_freeEnumerate(NULL);
}

static void testLevelAssets(void)
{
    freshDirs();
    put(bundleDir, "graphics/tiles.png", "stock-tiles");
    put(bundleDir, "graphics/tiles2.png", "stock-tiles2");
    put(bundleDir, "graphics/font.png", "stock-font");
    put(bundleDir, "graphics/font.fontmeta", "stock-meta");
    put(bundleDir, "lang/en/strings.xml", "x");
    put(bundleDir, "lang/en/sprites.xml", "x");
    put(bundleDir, "lang/en/sprites.png", "x");
    put(dataDir, "levels/foo.vvvvvv", "lvl");
    put(dataDir, "levels/foo/graphics/tiles.png", "level-tiles");
    put(dataDir, "levels/foo/graphics/.dot.png", "level-dot");
    put(dataDir, "levels/foo/graphics/sub/x.png", "level-sub");
    put(dataDir, "levels/bar.vvvvvv", "lvl");
    CHECK(initFs());

    CHECK(!FILESYSTEM_isAssetMounted("graphics/tiles.png"));
    CHECK(listAll("graphics", 1).empty());
    CHECK(FILESYSTEM_areAssetsInSameRealDir("graphics/tiles.png", "graphics/tiles2.png"));
    CHECK(FILESYSTEM_areAssetsInSameRealDir("graphics/font.png", "graphics/font.fontmeta"));
    CHECK(!FILESYSTEM_areAssetsInSameRealDir("graphics/font.png", "graphics/tiles.png"));
    CHECK(FILESYSTEM_areAssetsInSameRealDir("graphics/font.png", "graphics/font.txt") == false);
    CHECK(FILESYSTEM_areAssetsInSameRealDir("graphics/a.txt", "graphics/b.txt"));
    CHECK(FILESYSTEM_areAssetsInSameRealDir("lang/en/sprites.xml", "lang/en/sprites.png"));
    CHECK(!FILESYSTEM_areAssetsInSameRealDir("lang/en/sprites.xml", "graphics/flipsprites.png"));
    FILESYSTEM_unmountAssets();
    CHECK(graphics.reloads == 0);

    CHECK(FILESYSTEM_mountAssets("levels/bar.vvvvvv"));
    CHECK(graphics.reloads == 0);
    CHECK(!FILESYSTEM_isAssetMounted("graphics/tiles.png"));
    CHECK(FILESYSTEM_mountAssets("levels/special/stdin.vvvvvv"));
    CHECK(FILESYSTEM_mountAssets("elsewhere.vvvvvv"));
    CHECK(graphics.reloads == 0);

    CHECK(FILESYSTEM_mountAssets("levels/foo.vvvvvv"));
    CHECK(graphics.reloads == 1);
    CHECK(FILESYSTEM_isAssetMounted("graphics/tiles.png"));
    CHECK(!FILESYSTEM_isAssetMounted("graphics/tiles2.png"));
    CHECK(FILESYSTEM_isAssetMounted("graphics"));
    CHECK(load("graphics/tiles.png", true) == "level-tiles");
    CHECK(load("graphics/tiles2.png", true) == "stock-tiles2");
    CHECK(load("graphics/tiles.png") == "stock-tiles");
    CHECK(!FILESYSTEM_areAssetsInSameRealDir("graphics/tiles.png", "graphics/tiles2.png"));
    CHECK(FILESYSTEM_areAssetsInSameRealDir("graphics/tiles2.png", "graphics/font.png") == false);
    CHECK(FILESYSTEM_areAssetsInSameRealDir("graphics/font.png", "graphics/font.fontmeta"));

    std::vector<std::string> a = listAll("graphics", 1);
    CHECK(a.size() == 1 && a[0] == "tiles.png");
    CHECK(listAll("sounds", 1).empty());

    FILESYSTEM_unmountAssets();
    CHECK(graphics.reloads == 2);
    CHECK(!FILESYSTEM_isAssetMounted("graphics/tiles.png"));
    CHECK(load("graphics/tiles.png", true) == "stock-tiles");
    FILESYSTEM_unmountAssets();
    CHECK(graphics.reloads == 2);

    graphics.ok = false;
    CHECK(!FILESYSTEM_mountAssets("levels/foo.vvvvvv"));
    CHECK(!FILESYSTEM_isAssetMounted("graphics/tiles.png"));
    CHECK(graphics.reloads == 4);
    graphics.ok = true;
}

static void testDeleteLevelSaves(void)
{
    freshDirs();
    put(bundleDir, "graphics/tiles.png", "x");
    put(dataDir, "saves/a.vvvvvv.vvv", "1");
    put(dataDir, "saves/b.vvvvvv.vvv", "1");
    put(dataDir, "saves/qsave.vvv", "1");
    put(dataDir, "saves/unlock.vvv", "1");
    put(dataDir, "saves/c.vvvvvv.vvv.bak", "1");
    CHECK(initFs());
    listTwice = 1;
    FILESYSTEM_deleteLevelSaves();
    listTwice = 0;
    std::vector<std::string> left = names(dataDir + "/saves");
    CHECK(left.size() == 3);
    CHECK(has(left, "qsave.vvv") && has(left, "unlock.vvv") && has(left, "c.vvvvvv.vvv.bak"));
}

static void testLogging(void)
{
    freshDirs();
    vlog_init();
    vlog_info("hello %d", 42);
    vlog_debug("hidden");
    vlog_toggle_debug(1);
    vlog_debug("shown");
    vlog_toggle_debug(0);
    vlog_toggle_info(0);
    vlog_info("off");
    vlog_toggle_info(1);
    vlog_warn("w %s", "100%s");
    vlog_error("e");
    vlog_toggle_output(0);
    vlog_error("silent");
    vlog_toggle_output(1);
    vlog_toggle_color(0);
    std::string long_line(1000, 'q');
    vlog_error("%s", long_line.c_str());
    std::string log = slurp(dataDir + "/vvvvvv.log");
    CHECK(log.find("      0 [INFO] hello 42\n") == 0);
    CHECK(log.find("[DEBUG] shown\n") != std::string::npos);
    CHECK(log.find("hidden") == std::string::npos && log.find("off") == std::string::npos);
    CHECK(log.find("[WARN] w 100%s\n") != std::string::npos);
    CHECK(log.find("[ERROR] e\n") != std::string::npos);
    CHECK(log.find("silent") == std::string::npos);
    CHECK(log.size() < 700 && log[log.size() - 1] == '\n');
}

#ifdef LOADER_INC

static std::string g_font_name;

namespace font
{
bool find_main_font_by_name(const char* name, uint8_t* idx)
{
    g_font_name = name;
    *idx = 7;
    return name[0] != '\0';
}
uint8_t get_font_idx_8x8(void)
{
    return 0;
}
}

struct HelpStub
{
    int Int(const char* s) { return atoi(s); }
};
static HelpStub help;

static bool translate_title(const std::string& title)
{
    return title == "Untitled Level";
}

static bool translate_creator(const std::string& creator)
{
    return creator == "Unknown";
}

namespace Prefix
{
#include "loader_decls.inc"
// the loader declares this at block scope, which binds to the enclosing namespace
void FILESYSTEM_loadFilePrefixToMemory(const char* name, unsigned char** mem, size_t* len, size_t max_len)
{
    ::FILESYSTEM_loadFilePrefixToMemory(name, mem, len, max_len);
}
#define VVV_PLAYDATE 1
#include LOADER_INC
#undef VVV_PLAYDATE
}

namespace Full
{
#include "loader_decls.inc"
#include LOADER_INC
}

struct Meta
{
    bool ok;
    std::string title, creator, d1, d2, d3, website, filename, font;
    bool title_g, creator_g, rtl;
    int font_idx;
};

#define METAOF(NAME, NS) \
static Meta NAME(const std::string& path) \
{ \
    Meta r; \
    NS::LevelMetaData m; \
    NS::customlevelclass cl; \
    return fill(cl.getLevelMetaData(path, m), m); \
}

template <class M>
static Meta fill(bool ok, const M& m)
{
    Meta r;
    r.ok = ok;
    r.title = m.title;
    r.creator = m.creator;
    r.d1 = m.Desc1;
    r.d2 = m.Desc2;
    r.d3 = m.Desc3;
    r.website = m.website;
    r.filename = m.filename;
    r.title_g = m.title_is_gettext;
    r.creator_g = m.creator_is_gettext;
    r.rtl = m.rtl;
    r.font_idx = m.level_main_font_idx;
    r.font = g_font_name;
    return r;
}

METAOF(prefixMeta, Prefix)
METAOF(fullMeta, Full)

static bool sameMeta(const Meta& a, const Meta& b)
{
    return a.ok == b.ok && a.title == b.title && a.creator == b.creator && a.d1 == b.d1 && a.d2 == b.d2
        && a.d3 == b.d3 && a.website == b.website && a.filename == b.filename && a.title_g == b.title_g
        && a.creator_g == b.creator_g && a.rtl == b.rtl && a.font_idx == b.font_idx && a.font == b.font;
}

static void testLevelMetadata(const char* levels_dir)
{
    freshDirs();
    put(bundleDir, "graphics/tiles.png", "x");
    int copied = 0;
    if (levels_dir != NULL)
    {
        sh(std::string("mkdir -p '") + bundleDir + "/levels' && cp '" + levels_dir + "'/*.vvvvvv '" + bundleDir + "/levels/'");
        copied = (int) names(bundleDir + "/levels").size();
    }
    printf("bundled levels found: %d\n", copied);
    CHECK(copied == 17);

    std::string meta_end = "</MetaData>";
    std::string head = "<?xml version=\"1.0\"?>\n<Data><MetaData><Creator>&quot;Pad&quot; &#x263a;</Creator><Title>Long";
    std::string tail = "</Title><Desc1>d1</Desc1><font>font_ja</font><rtl>1</rtl></MetaData><x>";
    put(bundleDir, "levels/slow.vvvvvv", head + std::string(6000, 'T') + tail + std::string(50000, '7') + "</x></Data>");
    put(bundleDir, "levels/nometa.vvvvvv", "<Data>" + std::string(9000, 'x') + "</Data>");
    put(bundleDir, "levels/small.vvvvvv", head + tail + "</x></Data>");
    put(bundleDir, "levels/late.vvvvvv", "<Data>" + std::string(5000, ' ') + "<MetaData><Title>Late</Title></MetaData></Data>");
    CHECK(initFs());

    std::vector<std::string> files = names(bundleDir + "/levels");
    long fullBytes = 0, prefixBytes = 0;
    int compared = 0;
    for (size_t i = 0; i < files.size(); ++i)
    {
        std::string path = "levels/" + files[i];
        bytesRead = 0;
        Meta a = (g_font_name.clear(), prefixMeta(path));
        const bool synthetic = files[i] == "slow.vvvvvv" || files[i] == "nometa.vvvvvv" || files[i] == "small.vvvvvv" || files[i] == "late.vvvvvv";
        prefixBytes += synthetic ? 0 : bytesRead;
        bytesRead = 0;
        Meta b = (g_font_name.clear(), fullMeta(path));
        fullBytes += synthetic ? 0 : bytesRead;
        CHECK(sameMeta(a, b));
        compared++;
        if (files[i] == "slow.vvvvvv")
        {
            CHECK(a.ok && a.title.size() == 4 + 6000 && a.d1 == "d1" && a.font == "font_ja" && a.rtl);
            CHECK(a.creator.find("\"Pad\" ") == 0);
        }
        else if (files[i] == "nometa.vvvvvv")
        {
            CHECK(!a.ok);
        }
        else if (files[i] == "late.vvvvvv")
        {
            CHECK(a.ok && a.title == "Late");
        }
        else if (files[i] != "small.vvvvvv")
        {
            CHECK(a.ok && !a.title.empty());
        }
    }
    printf("metadata compared on %d files (17 bundled + 4 synthetic); bytes read over the 17 bundled: prefix path %ld, full path %ld\n", compared, prefixBytes, fullBytes);
    CHECK(prefixBytes * 20 < fullBytes);

    unsigned char* mem = NULL;
    size_t len = 0;
    FILESYSTEM_loadFilePrefixToMemory("levels/slow.vvvvvv", &mem, &len, 4096);
    CHECK(mem != NULL && len == 4096 && mem[4096] == 0);
    VVV_free(mem);
    FILESYSTEM_loadFilePrefixToMemory("levels/small.vvvvvv", &mem, &len, 4096);
    CHECK(mem != NULL && len == slurp(bundleDir + "/levels/small.vvvvvv").size());
    VVV_free(mem);
    FILESYSTEM_loadFilePrefixToMemory("levels/missing.vvvvvv", &mem, &len, 4096);
    CHECK(mem == NULL && len == 0);
    (void) meta_end;
}

#endif

int main(void)
{
    const char* r = getenv("FS_TEST_ROOT");
    if (r == NULL)
    {
        printf("FS_TEST_ROOT not set\n");
        return 2;
    }
    root = r;
    bundleDir = root + "/bundle";
    dataDir = root + "/data";
    freshDirs();

    hp.pdx = bundleDir.c_str();
    hp.data = dataDir.c_str();
    hp_file_setup(&realFile);
    wrapFile = realFile;
    wrapFile.listfiles = w_listfiles;
    wrapFile.write = w_write;
    wrapFile.read = w_read;
    wrapFile.rename = w_rename;
    wrapFile.unlink = w_unlink;
    sysApi.logToConsole = (void (*)(const char*, ...)) w_log;
    sysApi.getCurrentTimeMilliseconds = w_ms;
    api.file = &wrapFile;
    api.system = &sysApi;
    pd = &api;

    testReadPrecedence();
    testInitFailure();
    testWrite();
    testAtomic();
    testEnumerate();
    testLevelAssets();
    testXmlLoad();
    testDeleteLevelSaves();
    testLogging();
#ifdef LOADER_INC
    const char* levels = getenv("LEVELS_DIR");
    testLevelMetadata(levels != NULL && names(levels).size() > 0 ? levels : NULL);
#endif

    printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
