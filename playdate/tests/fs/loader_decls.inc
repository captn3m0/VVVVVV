struct LevelMetaData
{
    std::string title, creator, Desc1, Desc2, Desc3, website, filename;
    bool title_is_gettext, creator_is_gettext, rtl;
    uint8_t level_main_font_idx;
};

struct CliPlaytestArgs
{
    int x, y, rx, ry, gc, music;
    bool valid;
};

struct customlevelclass
{
    bool getLevelMetaDataAndPlaytestArgs(const std::string& _path, LevelMetaData& _data, CliPlaytestArgs* pt_args);
    bool getLevelMetaData(const std::string& _path, LevelMetaData& _data);
};
