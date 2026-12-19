// newlib hides fopencookie without it; g++ only predefines it for glibc targets
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif

#include "FileSystemUtils.h"

#include <stdarg.h>
#include <stdio.h>
#include <tinyxml2.h>

#include "Alloc.h"
#include "Constants.h"
#include "Graphics.h"
#include "VFormat.h"
#include "Vlogging.h"
#include "pd_port.h"

#define PATH_LEN 192
#define IO_CHUNK 16384

static bool isInit = false;

static char saveDir[] = "saves/";
static char levelDir[] = "levels/";
static char mainLangDir[] = "lang/";
static bool doesLangDirExist = false;
static bool doesFontsDirExist = false;

// "levels/<name>/" while a level's asset folder is active, else empty
static char assetDir[128] = {'\0'};

static char levelDirError[6*SCREEN_WIDTH_CHARS + 1] = {'\0'};
static bool levelDirHasError = false;

static SDFile* openRead(const char* name)
{
    PD_Breathe();
    if (pd_test_flags & PD_TEST_TRACE)
    {
        vlog_info("open %s", name);
    }
    return pd->file->open(name, (FileOptions) (kFileRead | kFileReadData));
}

static bool statPath(const char* path, FileStat* st)
{
    return pd->file->stat(path, st) == 0;
}

static bool pathExists(const char* path)
{
    FileStat st;
    return statPath(path, &st);
}

bool PD_AssetExists(const char* path)
{
    return pathExists(path);
}

static bool pathIsDir(const char* path)
{
    FileStat st;
    return statPath(path, &st) && st.isdir;
}

static bool hasSuffix(const char* str, const char* suffix)
{
    const size_t str_len = SDL_strlen(str);
    const size_t suffix_len = SDL_strlen(suffix);
    return str_len >= suffix_len && SDL_strcmp(str + str_len - suffix_len, suffix) == 0;
}

static void ensureDir(const char* path)
{
    if (!pathIsDir(path))
    {
        pd->file->mkdir(path);
    }
}

int FILESYSTEM_init(char* argvZero, char* baseDir, char* assetsPath, char* langDir, char* fontsDir)
{
    (void) argvZero;
    (void) baseDir;
    (void) assetsPath;
    (void) langDir;
    (void) fontsDir;

    ensureDir("saves");
    ensureDir("levels");
    vlog_info("Save directory: %s", saveDir);
    vlog_info("Level directory: %s", levelDir);

    if (!pathIsDir("graphics"))
    {
        vlog_error("Error: the game bundle has no graphics/ directory!");
        vlog_error("The .pdx is incomplete; rebuild it with the asset step.");
        return 0;
    }

    doesLangDirExist = pathIsDir("lang");
    vlog_info("Languages directory: %s", doesLangDirExist ? mainLangDir : "(missing)");

    SDFile* font_meta = pd->file->open("graphics/font.fontmeta", kFileRead);
    doesFontsDirExist = font_meta != NULL;
    if (font_meta != NULL)
    {
        pd->file->close(font_meta);
    }

    isInit = true;
    return 1;
}

bool FILESYSTEM_isInit(void)
{
    return isInit;
}

void FILESYSTEM_deinit(void)
{
    assetDir[0] = '\0';
    isInit = false;
}

char* FILESYSTEM_getUserSaveDirectory(void)
{
    return saveDir;
}

char* FILESYSTEM_getUserLevelDirectory(void)
{
    return levelDir;
}

char* FILESYSTEM_getUserMainLangDirectory(void)
{
    return mainLangDir;
}

bool FILESYSTEM_isMainLangDirFromRepo(void)
{
    return false;
}

bool FILESYSTEM_doesLangDirExist(void)
{
    return doesLangDirExist;
}

bool FILESYSTEM_doesFontsDirExist(void)
{
    return doesFontsDirExist;
}

bool FILESYSTEM_setLangWriteDir(void)
{
    return false;
}

bool FILESYSTEM_restoreWriteDir(void)
{
    return false;
}

static bool FILESYSTEM_isFileType(const char* filename, bool want_dir)
{
    FileStat st;

    if (!statPath(filename, &st))
    {
        vlog_error("Could not stat file %s: %s", filename, pd->file->geterr());
        return false;
    }

    return (st.isdir != 0) == want_dir;
}

bool FILESYSTEM_isFile(const char* filename)
{
    return FILESYSTEM_isFileType(filename, false);
}

bool FILESYSTEM_isMounted(const char* filename)
{
    (void) filename;
    return false;
}

bool FILESYSTEM_levelDirHasError(void)
{
    return levelDirHasError;
}

void FILESYSTEM_clearLevelDirError(void)
{
    levelDirHasError = false;
}

const char* FILESYSTEM_getLevelDirError(void)
{
    return levelDirError;
}

void FILESYSTEM_setLevelDirError(const char* text, const char* args_index, ...)
{
    levelDirHasError = true;

    va_list list;
    va_start(list, args_index);
    vformat_buf_valist(levelDirError, sizeof(levelDirError), text, args_index, list);
    va_end(list);

    vlog_error("%s", levelDirError);
}

void FILESYSTEM_loadZip(const char* filename)
{
    (void) filename;
}

bool FILESYSTEM_mountAssets(const char* path)
{
    static const char prefix[] = "levels/";
    static const char suffix[] = ".vvvvvv";
    const size_t path_len = SDL_strlen(path);
    char dir[sizeof(assetDir)];
    char probe[sizeof(assetDir)];

    const size_t name_len = path_len > sizeof(prefix) + sizeof(suffix) - 2 ? path_len - (sizeof(prefix) - 1) - (sizeof(suffix) - 1) : 0;
    const bool is_level = name_len > 0
        && name_len + sizeof(prefix) + 1 < sizeof(dir)
        && SDL_strncmp(path, prefix, sizeof(prefix) - 1) == 0
        && hasSuffix(path, suffix);

    if (is_level)
    {
        SDL_snprintf(dir, sizeof(dir), "levels/%.*s/", (int) name_len, path + sizeof(prefix) - 1);
        SDL_strlcpy(probe, dir, sizeof(probe));
        probe[SDL_strlen(probe) - 1] = '\0';
    }

    if (!is_level || !pathIsDir(probe))
    {
        vlog_debug("Asset directory does not exist");
        return true;
    }

    vlog_info("Asset directory exists at %s", dir);
    SDL_strlcpy(assetDir, dir, sizeof(assetDir));

    if (!graphics.reloadresources())
    {
        FILESYSTEM_unmountAssets();
        return false;
    }

    return true;
}

void FILESYSTEM_unmountAssets(void)
{
    if (assetDir[0] != '\0')
    {
        vlog_info("Unmounting %s", assetDir);
        assetDir[0] = '\0';
        graphics.reloadresources();
    }
    else
    {
        vlog_debug("Cannot unmount when no asset directory is mounted");
    }
}

// Picks the level-asset path when it exists, else the stock path; true if level
static bool getMountedPath(char* buffer, const size_t buffer_size, const char* filename)
{
    if (assetDir[0] != '\0')
    {
        char mounted[PATH_LEN];
        const int n = SDL_snprintf(mounted, sizeof(mounted), "%s%s", assetDir, filename);

        if (n > 0 && (size_t) n < sizeof(mounted) && pathExists(mounted))
        {
            SDL_strlcpy(buffer, mounted, buffer_size);
            return true;
        }
    }

    SDL_strlcpy(buffer, filename, buffer_size);
    return false;
}

bool FILESYSTEM_isAssetMounted(const char* filename)
{
    char path[PATH_LEN];

    if (assetDir[0] == '\0')
    {
        return false;
    }

    return getMountedPath(path, sizeof(path), filename);
}

enum RealDir
{
    REAL_NONE,
    REAL_LEVEL,
    REAL_FONTS,
    REAL_LANG,
    REAL_STOCK
};

// The desktop game mounts fonts/ and lang/ as separate real dirs next to data.zip
static RealDir realDirOf(const char* path, const bool from_level)
{
    if (from_level)
    {
        return REAL_LEVEL;
    }
    if (!pathExists(path))
    {
        return REAL_NONE;
    }
    if (SDL_strncmp(path, "lang/", 5) == 0)
    {
        return REAL_LANG;
    }
    if (SDL_strncmp(path, "graphics/", 9) == 0)
    {
        const char* name = path + 9;
        if (hasSuffix(name, ".fontmeta")
        || SDL_strcmp(name, "font.png") == 0
        || (SDL_strncmp(name, "font_", 5) == 0 && hasSuffix(name, ".png"))
        || (SDL_strncmp(name, "buttons_", 8) == 0 && hasSuffix(name, ".png")))
        {
            return REAL_FONTS;
        }
    }
    return REAL_STOCK;
}

bool FILESYSTEM_areAssetsInSameRealDir(const char* filenameA, const char* filenameB)
{
    char pathA[PATH_LEN];
    char pathB[PATH_LEN];

    const bool level_a = getMountedPath(pathA, sizeof(pathA), filenameA);
    const bool level_b = getMountedPath(pathB, sizeof(pathB), filenameB);

    return realDirOf(pathA, level_a) == realDirOf(pathB, level_b);
}

static bool readFully(SDFile* handle, unsigned char* buffer, const size_t length, size_t* got)
{
    size_t total = 0;

    while (total < length)
    {
        const size_t want = length - total < IO_CHUNK ? length - total : IO_CHUNK;
        PD_Breathe();
        const int n = pd->file->read(handle, buffer + total, (unsigned int) want);
        if (n < 0)
        {
            *got = total;
            return false;
        }
        if (n == 0)
        {
            break;
        }
        total += (size_t) n;
    }

    *got = total;
    return true;
}

static void failLoad(unsigned char** mem, size_t* len)
{
    if (mem != NULL)
    {
        *mem = NULL;
    }
    if (len != NULL)
    {
        *len = 0;
    }
}

void FILESYSTEM_loadFileToMemory(const char* name, unsigned char** mem, size_t* len)
{
    if (name == NULL || mem == NULL)
    {
        failLoad(mem, len);
        return;
    }

    SDFile* handle = openRead(name);
    if (handle == NULL)
    {
        vlog_debug("Could not read file %s: %s", name, pd->file->geterr());
        failLoad(mem, len);
        return;
    }

    int end = -1;
    if (pd->file->seek(handle, 0, SEEK_END) == 0)
    {
        end = pd->file->tell(handle);
    }
    const size_t length = end < 0 ? 0 : (size_t) end;
    pd->file->seek(handle, 0, SEEK_SET);

    *mem = (unsigned char*) SDL_calloc(length + 1, 1);
    if (*mem == NULL)
    {
        vlog_error("Out of memory reading %s (%u bytes)", name, (unsigned) length);
        pd->file->close(handle);
        failLoad(mem, len);
        return;
    }
    if (len != NULL)
    {
        *len = length;
    }

    size_t got = 0;
    if (!readFully(handle, *mem, length, &got))
    {
        vlog_error("Could not read bytes from file %s: %s", name, pd->file->geterr());
        VVV_free(*mem);
        failLoad(mem, len);
    }
    else if (got != length)
    {
        vlog_warn("Partially read file %s: Expected %u bytes, got %u", name, (unsigned) length, (unsigned) got);
    }
    pd->file->close(handle);
}

void FILESYSTEM_loadFilePrefixToMemory(const char* name, unsigned char** mem, size_t* len, const size_t max_len)
{
    SDFile* handle = name != NULL && mem != NULL ? openRead(name) : NULL;
    if (handle == NULL)
    {
        failLoad(mem, len);
        return;
    }

    *mem = (unsigned char*) SDL_calloc(max_len + 1, 1);
    size_t got = 0;
    if (*mem == NULL || !readFully(handle, *mem, max_len, &got))
    {
        VVV_free(*mem);
        failLoad(mem, len);
    }
    else if (len != NULL)
    {
        *len = got;
    }
    pd->file->close(handle);
}

SDL_IOStream* FILESYSTEM_loadAssetRWops(const char* name)
{
    (void) name;
    return NULL;
}

void FILESYSTEM_loadAssetToMemory(const char* name, unsigned char** mem, size_t* len)
{
    char path[PATH_LEN];

    getMountedPath(path, sizeof(path), name);

    FILESYSTEM_loadFileToMemory(path, mem, len);
}

bool FILESYSTEM_loadBinaryBlob(binaryBlob* blob, const char* filename)
{
    (void) blob;
    (void) filename;
    return false;
}

static void makeParents(const char* name)
{
    char dir[PATH_LEN];
    SDL_strlcpy(dir, name, sizeof(dir));

    for (char* slash = SDL_strchr(dir + 1, '/'); slash != NULL; slash = SDL_strchr(slash + 1, '/'))
    {
        *slash = '\0';
        pd->file->mkdir(dir);
        *slash = '/';
    }
}

static bool writeBytes(const char* name, const void* data, const size_t len)
{
    char temp[PATH_LEN];
    const char* base = SDL_strrchr(name, '/');
    base = base != NULL ? base + 1 : name;
    const int n = SDL_snprintf(temp, sizeof(temp), "%.*s.%s.tmp", (int) (base - name), name, base);
    if (n < 0 || (size_t) n >= sizeof(temp))
    {
        vlog_error("Path too long to save: %s", name);
        return false;
    }

    SDFile* handle = pd->file->open(temp, kFileWrite);
    if (handle == NULL)
    {
        makeParents(name);
        handle = pd->file->open(temp, kFileWrite);
    }
    if (handle == NULL)
    {
        vlog_error("Could not open %s for writing: %s", temp, pd->file->geterr());
        return false;
    }

    const unsigned char* bytes = (const unsigned char*) data;
    size_t done = 0;
    while (done < len)
    {
        const size_t want = len - done < IO_CHUNK ? len - done : IO_CHUNK;
        const int wrote = pd->file->write(handle, bytes + done, (unsigned int) want);
        if (wrote <= 0)
        {
            break;
        }
        done += (size_t) wrote;
    }

    const bool ok = done == len && pd->file->flush(handle) >= 0;
    const bool closed = pd->file->close(handle) == 0;
    if (!ok || !closed)
    {
        vlog_error("%s: Number of bytes written is not as expected (%u of %u)", name, (unsigned) done, (unsigned) len);
        pd->file->unlink(temp, 0);
        return false;
    }

    if (pd->file->rename(temp, name) != 0)
    {
        vlog_warn("Rename over %s failed (%s), retrying after unlink", name, pd->file->geterr());
        pd->file->unlink(name, 0);
        if (pd->file->rename(temp, name) != 0)
        {
            vlog_error("Could not replace %s, data kept in %s", name, temp);
            return false;
        }
    }

    return true;
}

bool FILESYSTEM_saveFile(const char* name, const unsigned char* data, const size_t len)
{
    if (!isInit)
    {
        vlog_warn("Filesystem not initialized! Not writing just to be safe.");
        return false;
    }

    return writeBytes(name, data, len);
}

bool FILESYSTEM_saveTiXml2Document(const char* name, tinyxml2::XMLDocument& doc, bool sync)
{
    (void) sync;

    if (!isInit)
    {
        vlog_warn("Filesystem not initialized! Not writing just to be safe.");
        return false;
    }

    tinyxml2::XMLPrinter printer;
    doc.Print(&printer);

    return writeBytes(name, printer.CStr(), printer.CStrSize() - 1);
}

#if defined(__GLIBC__) || defined(__NEWLIB__)
#define XML_STREAM 1

struct XmlStream
{
    SDFile* handle;
    bool failed;
};

template <class R, class A, class P, class I>
static P cookieOffset(R (*)(A, P*, I));

typedef decltype(cookieOffset((cookie_seek_function_t*) 0)) XmlOff;

static ssize_t xmlRead(void* cookie, char* buf, size_t n)
{
    XmlStream* st = (XmlStream*) cookie;
    size_t total = 0;

    while (total < n)
    {
        const size_t want = n - total < IO_CHUNK ? n - total : IO_CHUNK;
        PD_Breathe();
        const int got = pd->file->read(st->handle, buf + total, (unsigned int) want);
        if (got < 0)
        {
            st->failed = true;
            return total > 0 ? (ssize_t) total : -1;
        }
        if (got == 0)
        {
            break;
        }
        total += (size_t) got;
    }
    return (ssize_t) total;
}

static int xmlSeek(void* cookie, XmlOff* pos, int whence)
{
    XmlStream* st = (XmlStream*) cookie;

    if (pd->file->seek(st->handle, (int) *pos, whence) != 0)
    {
        return -1;
    }
    const int at = pd->file->tell(st->handle);
    if (at < 0)
    {
        return -1;
    }
    *pos = (XmlOff) at;
    return 0;
}

static int xmlClose(void* cookie)
{
    return pd->file->close(((XmlStream*) cookie)->handle);
}
#endif

// Hands tinyxml2 a stream over the Playdate file API so it reads straight into its own buffer
static bool loadXmlDocument(const char* path, tinyxml2::XMLDocument& doc)
{
#ifdef XML_STREAM
    if (path == NULL)
    {
        return false;
    }

    SDFile* handle = openRead(path);
    if (handle == NULL)
    {
        vlog_debug("Could not read file %s: %s", path, pd->file->geterr());
        return false;
    }

    XmlStream stream = {handle, false};
    cookie_io_functions_t funcs = {xmlRead, NULL, xmlSeek, xmlClose};
    FILE* fp = fopencookie(&stream, "r", funcs);
    if (fp == NULL)
    {
        vlog_error("Out of memory opening %s", path);
        pd->file->close(handle);
        return false;
    }
    setvbuf(fp, NULL, _IOFBF, IO_CHUNK);
    doc.LoadFile(fp);
    fclose(fp);
    if (stream.failed)
    {
        vlog_error("Could not read bytes from file %s: %s", path, pd->file->geterr());
        return false;
    }
    return true;
#else
    unsigned char* mem;
    FILESYSTEM_loadFileToMemory(path, &mem, NULL);
    if (mem == NULL)
    {
        return false;
    }
    doc.Parse((const char*) mem);
    VVV_free(mem);
    return true;
#endif
}

bool FILESYSTEM_loadTiXml2Document(const char* name, tinyxml2::XMLDocument& doc)
{
    return loadXmlDocument(name, doc);
}

bool FILESYSTEM_loadAssetTiXml2Document(const char* name, tinyxml2::XMLDocument& doc)
{
    char path[PATH_LEN];

    getMountedPath(path, sizeof(path), name);

    return loadXmlDocument(path, doc);
}

struct NameList
{
    char* text;
    size_t len;
    size_t cap;
    int count;
    bool failed;
};

static bool nameListHas(const NameList* list, const char* name, const size_t name_len)
{
    for (size_t pos = 0; pos < list->len;)
    {
        const size_t entry_len = SDL_strlen(list->text + pos);
        if (entry_len == name_len && SDL_memcmp(list->text + pos, name, name_len) == 0)
        {
            return true;
        }
        pos += entry_len + 2;
    }
    return false;
}

// Never calls back into pd->file; entries are stored as name, NUL, 'd' or 'f'
static void collectCallback(const char* filename, void* userdata)
{
    NameList* list = (NameList*) userdata;
    size_t name_len = SDL_strlen(filename);
    const bool is_dir = name_len > 0 && filename[name_len - 1] == '/';
    name_len -= is_dir ? 1 : 0;

    if (list->failed || nameListHas(list, filename, name_len))
    {
        return;
    }

    if (list->len + name_len + 2 > list->cap)
    {
        size_t new_cap = list->cap == 0 ? 2048 : list->cap * 2;
        while (new_cap < list->len + name_len + 2)
        {
            new_cap *= 2;
        }
        char* grown = (char*) SDL_realloc(list->text, new_cap);
        if (grown == NULL)
        {
            list->failed = true;
            return;
        }
        list->text = grown;
        list->cap = new_cap;
    }

    SDL_memcpy(list->text + list->len, filename, name_len);
    list->text[list->len + name_len] = '\0';
    list->text[list->len + name_len + 1] = is_dir ? 'd' : 'f';
    list->len += name_len + 2;
    list->count++;
}

static char* emptyList[1] = {NULL};

// Lists data folder plus bundle, merged, hidden files included, as a NULL-terminated array
static char** buildList(const char* folder)
{
    NameList list = {NULL, 0, 0, 0, false};

    if (pd->file->listfiles(folder, collectCallback, &list, 1) != 0 || list.failed)
    {
        vlog_debug("Could not list %s: %s", folder, pd->file->geterr());
    }

    if (list.count == 0)
    {
        SDL_free(list.text);
        return emptyList;
    }

    char** array = (char**) SDL_malloc((list.count + 1) * sizeof(char*) + list.len);
    if (array == NULL)
    {
        SDL_free(list.text);
        return emptyList;
    }

    char* strings = (char*) (array + list.count + 1);
    SDL_memcpy(strings, list.text, list.len);
    SDL_free(list.text);

    size_t pos = 0;
    for (int i = 0; i < list.count; ++i)
    {
        array[i] = strings + pos;
        pos += SDL_strlen(strings + pos) + 2;
    }
    array[list.count] = NULL;
    return array;
}

static bool itemIsDir(const char* item)
{
    return item[SDL_strlen(item) + 1] == 'd';
}

static void forEachInFolder(const char* folder, void (*callback)(const char* filename))
{
    char** list = buildList(folder);
    char built[PATH_LEN];

    for (char** item = list; *item != NULL; ++item)
    {
        if (SDL_snprintf(built, sizeof(built), "%s/%s", folder, *item) < (int) sizeof(built))
        {
            callback(built);
        }
    }

    if (list != emptyList)
    {
        SDL_free(list);
    }
}

void FILESYSTEM_enumerateLevelDirFileNames(void (*callback)(const char* filename))
{
    forEachInFolder("levels", callback);
}

const char* FILESYSTEM_enumerate(const char* folder, EnumHandle* handle)
{
    if (handle->physfs_list == NULL)
    {
        handle->physfs_list = buildList(folder);
        handle->_item = handle->physfs_list;
    }

    if (*handle->_item == NULL)
    {
        return NULL;
    }
    return *(handle->_item++);
}

const char* FILESYSTEM_enumerateAssets(const char* folder, EnumHandle* handle)
{
    if (!FILESYSTEM_isAssetMounted(folder))
    {
        return NULL;
    }

    char mounted_path[PATH_LEN];
    getMountedPath(mounted_path, sizeof(mounted_path), folder);

    const char* item;
    while ((item = FILESYSTEM_enumerate(mounted_path, handle)) != NULL)
    {
        if (!itemIsDir(item) && item[0] != '.')
        {
            return item;
        }
    }

    return NULL;
}

const char* FILESYSTEM_enumerateLanguageCodes(EnumHandle* handle)
{
    const char* item;
    while ((item = FILESYSTEM_enumerate("lang", handle)) != NULL)
    {
        if (itemIsDir(item) && item[0] != '.')
        {
            return item;
        }
    }

    return NULL;
}

void FILESYSTEM_freeEnumerate(EnumHandle* handle)
{
    if (handle == NULL)
    {
        return;
    }

    if (handle->physfs_list != emptyList)
    {
        SDL_free(handle->physfs_list);
    }
    handle->physfs_list = NULL;
    handle->_item = NULL;
}

bool FILESYSTEM_openDirectoryEnabled(void)
{
    return false;
}

bool FILESYSTEM_openDirectory(const char* dname)
{
    (void) dname;
    return false;
}

bool FILESYSTEM_delete(const char* name)
{
    return pd->file->unlink(name, 0) == 0;
}

static void levelSaveCallback(const char* filename)
{
    if (hasSuffix(filename, ".vvvvvv.vvv"))
    {
        if (!FILESYSTEM_delete(filename))
        {
            vlog_error("Error deleting %s", filename);
        }
    }
}

void FILESYSTEM_deleteLevelSaves(void)
{
    forEachInFolder("saves", levelSaveCallback);
}
