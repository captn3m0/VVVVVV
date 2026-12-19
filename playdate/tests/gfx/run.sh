#!/bin/sh
# Builds and runs the gfx differential test, the pd-only tests and the benchmark.
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
B=${B:-build}
case $B in /*) bd=$B ;; *) bd=$root/$B ;; esac
out=${GFX_OUT:-$bd/tests/gfx}
sdk=${SDK:-${PLAYDATE_SDK_PATH:-/opt/playdate-sdk}}
mkdir -p "$out"
cflags="-O2 -std=gnu11 -Wall -Wextra -Wno-unused-parameter"
pdinc="-DTARGET_SIMULATOR=1 -DTARGET_EXTENSION=1 -I$root/shim -I$root/src -I$here -I$sdk/C_API"
cc=${CC:-gcc}
$cc $cflags -DGFX_REAL_SDL -I$here "$here/cases.c" "$here/sdl_glue.c" -o "$out/sdl_run" $(pkg-config --cflags --libs sdl3) -lm
$cc $cflags $pdinc "$here/cases.c" "$here/pd_glue.c" "$here/fake_pd.c" "$here/pd_only.c" "$here/bench.c" "$root/src/pd_gfx.c" -o "$out/pd_run" -lm
$cc $cflags -I"$root/src" "$here/cmp.c" -o "$out/cmp"
SDL_VIDEODRIVER=dummy "$out/sdl_run" "$out/sdl.dump"
"$out/pd_run" diff "$out/pd.dump"
status=0
echo "== differential (SDL3 software renderer vs pd_gfx.c) =="
"$out/cmp" "$out/sdl.dump" "$out/pd.dump" ${GFX_VERBOSE:+v} || status=1
echo "== pd-only assertions =="
(cd "$out" && "$out/pd_run" only x) || status=1
echo "== benchmark (host CPU, not Cortex-M7) =="
(cd "$out" && "$out/pd_run" bench x)
if [ "${GFX_DEVICE:-1}" = 1 ]; then
    echo "== device compile =="
    arm-none-eabi-gcc -c -O3 -std=gnu11 -mthumb -mcpu=cortex-m7 -mfloat-abi=hard -mfpu=fpv5-sp-d16 -D__FPU_USED=1 -falign-functions=16 -fomit-frame-pointer -fno-common -ffunction-sections -fdata-sections -mword-relocations -DVVV_PLAYDATE=1 -DPLAYDATE=1 -DTARGET_PLAYDATE=1 -DTARGET_EXTENSION=1 -Wall -Wextra -Wno-unused-parameter -I"$root/shim" -I"$root/src" -I$sdk/C_API "$root/src/pd_gfx.c" -o "$out/pd_gfx_arm.o" && echo "pd_gfx.c builds for cortex-m7"
    arm-none-eabi-size "$out/pd_gfx_arm.o" || true
fi
if [ $status = 0 ]; then echo "SUMMARY: all gfx checks passed"; else echo "SUMMARY: gfx checks FAILED"; fi
exit $status
