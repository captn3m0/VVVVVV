#!/bin/bash
# Builds and runs the image loader tests on the host.
set -e
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
B="${B:-build}"
case $B in /*) bd=$B ;; *) bd="$root/playdate/$B" ;; esac
out="${OUT:-$bd/tests/images}"
gfx="${GFX_DIR:-$bd/assets/raw/graphics}"
sdk="${SDK:-${PLAYDATE_SDK_PATH:-/opt/playdate-sdk}}"
[ -d "$gfx" ] || { echo "$gfx missing: run make assets"; exit 2; }
mkdir -p "$out"
cd "$root"
inc="-Iplaydate/shim -Iplaydate/src -I$sdk/C_API -Idesktop_version/src -Ithird_party -Ithird_party/tinyxml2 -Ithird_party/lodepng"
defs="-DVVV_PLAYDATE=1 -DLODEPNG_NO_COMPILE_ALLOCATORS -DLODEPNG_NO_COMPILE_DISK -DTARGET_EXTENSION=1"
printf '#include "%s/third_party/lodepng/lodepng.cpp"\n' "$root" > "$out/lodepng_c.c"
gcc -std=gnu99 -O1 -w $defs $inc -c "$out/lodepng_c.c" -o "$out/lodepng.o"
g++ -std=gnu++14 -O1 -g -Wall -fno-exceptions -fno-rtti -fsanitize=address,undefined $defs $inc \
    playdate/tests/images/test_images.cpp playdate/src/pd_images.cpp playdate/src/GraphicsUtil_pd.cpp \
    playdate/tests/images/stubs.cpp "$out/lodepng.o" -o "$out/test_images"
"$out/test_images" "$gfx" "$root/desktop_version/fonts"
