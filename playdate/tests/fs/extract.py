import sys

src = open(sys.argv[1]).read()
out = sys.argv[2]


def cut(start, end, include_end=False):
    a = src.index(start)
    b = src.index(end, a)
    return src[a : b + (len(end) if include_end else 0)]


tags = cut("static void replace_all", "#undef TAG_FINDER", True)
loader = cut("bool customlevelclass::getLevelMetaDataAndPlaytestArgs", "void customlevelclass::reset")
open(out, "w").write(tags + "\n" + loader)
