#!/bin/bash
# Builds and runs the filesystem-layer tests on the host.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
B="${B:-build}"
case $B in /*) bd=$B ;; *) bd="$REPO/playdate/$B" ;; esac
LEVELS="${LEVELS_DIR:-$bd/assets/raw/levels}"
SDK="${SDK:-${PLAYDATE_SDK_PATH:-/opt/playdate-sdk}}"
[ -d "$LEVELS" ] || { echo "$LEVELS missing: run make assets"; exit 2; }
mkdir -p "$bd/tests"
WORK="$(mktemp -d "$bd/tests/fs.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
cd "$REPO"

INC="-Iplaydate/tests/fs/stubs -Iplaydate/tests/fs -Iplaydate/shim -Iplaydate/src -Iplaydate/playghost -I$SDK/C_API -Idesktop_version/src -Ithird_party -Ithird_party/tinyxml2"
DEF="-DVVV_PLAYDATE=1 -DPLAYDATE=1 -DTARGET_SIMULATOR=1 -DTARGET_EXTENSION=1 ${SAN:-}"
python3 -I "$HERE/extract.py" desktop_version/src/CustomLevels.cpp "$WORK/loader.inc"

gcc -c -O1 -g -std=gnu11 -w $INC $DEF playdate/playghost/file.c -o "$WORK/file.o"
gcc -c -O1 -g -std=gnu11 -w $INC $DEF "$HERE/hpdef.c" -o "$WORK/hpdef.o"
gcc -c -O1 -g -std=gnu99 -Wall -Wextra $INC $DEF playdate/src/Vlogging_pd.c -o "$WORK/vlog.o"
gcc -c -O1 -g -std=gnu99 -w $INC $DEF desktop_version/src/UTF8.c -o "$WORK/utf8.o"
g++ -c -O1 -g -std=gnu++14 -w $INC $DEF third_party/tinyxml2/tinyxml2.cpp -o "$WORK/tinyxml2.o"
g++ -c -O1 -g -std=gnu++14 -Wall -Wextra -fno-exceptions -fno-rtti $INC $DEF playdate/src/FileSystemUtils_pd.cpp -o "$WORK/fs.o"
g++ -c -O1 -g -std=gnu++14 -Wall -Wno-unused-parameter $INC $DEF -I"$WORK" -DLOADER_INC="\"$WORK/loader.inc\"" "$HERE/test_fs.cpp" -o "$WORK/test.o"
g++ ${SAN:-} -o "$WORK/test_fs" "$WORK"/*.o

mkdir -p "$WORK/root"
FS_TEST_ROOT="$WORK/root" LEVELS_DIR="$LEVELS" "$WORK/test_fs"
