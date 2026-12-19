#!/bin/bash
# Builds Music.cpp for the host with VVV_PLAYDATE and runs it under playghost, then checks the sound call log.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
B=${B:-build}
case $B in /*) bd=$B ;; *) bd=$ROOT/playdate/$B ;; esac
OUT=${OUT:-$bd/tests/music}
SDK=${SDK:-${PLAYDATE_SDK_PATH:-/opt/playdate-sdk}}
rm -rf "$OUT"
mkdir -p "$OUT"
make -C "$ROOT/playdate/playghost" playghost LODEPNG="$ROOT/third_party/lodepng" >/dev/null
g++ -shared -fPIC -g -Wall -std=gnu++14 -fno-exceptions -fno-rtti -DVVV_PLAYDATE=1 -DPLAYDATE=1 -DTARGET_SIMULATOR=1 -DTARGET_EXTENSION=1 \
    -I"$ROOT/playdate/shim" -I"$ROOT/playdate/src" -I$SDK/C_API -I"$ROOT/desktop_version/src" -I"$ROOT/third_party" \
    -I"$ROOT/third_party/tinyxml2" -I"$ROOT/third_party/lodepng" -I"$ROOT/third_party/c-hashmap" -I"$ROOT/third_party/SheenBidi/Headers" \
    "$HERE/test_music.cpp" "$ROOT/desktop_version/src/Music.cpp" -o "$OUT/pdex.so"
for variant in stock mmmmmm; do
    mkdir -p "$OUT/$variant"
    cp "$OUT/pdex.so" "$OUT/$variant/pdex.so"
    uv run python -I "$HERE/gen_assets.py" "$OUT/$variant" $([ $variant = mmmmmm ] && echo mm)
    "$ROOT/playdate/playghost/playghost" --pdx "$OUT/$variant" --data "$OUT/data" --frames 700 --shots "$OUT/shots" > "$OUT/$variant.log" 2>&1 || { tail -20 "$OUT/$variant.log"; exit 1; }
    echo "== $variant"
    uv run python -I "$HERE/check.py" "$OUT/$variant.log"
done
