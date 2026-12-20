#!/bin/bash
# Plays a libTAS movie on a connected Playdate and prints how long the device took: [FRAMES=n] [PDTEST=words] [NOINSTALL=1 (keep the installed build)] [TAS_SAVES=dir] [AUTOTEST=script (its shots go to $B/tas-device-shots)] tools/tas_device.sh MOVIE [MINUTES]
set -eu
cd "$(dirname "$0")/.."
B=${B:-build}
MNT=${PLAYDATE_MOUNT:-/run/media/$USER/PLAYDATE}
D=$MNT/Data/in.captnemo.vvvvvv
G=$MNT/Games/VVVVVV.pdx
movie=${1:?usage: tas_device.sh MOVIE.ltm [MINUTES]}
minutes=${2:-30}
out=$B/tas-device-console.txt
[ -f "$B/VVVVVV.pdx/pdex.bin" ] || { echo "$B/VVVVVV.pdx has no device binary: run make pdx"; exit 2; }

restore() {
    tools/device.sh disk >/dev/null || { echo "could not remount: saves stay in $D/saves.user, tas.txt and autotest.txt stay in place"; return; }
    cp "$D/vvvvvv.log" "$B/tas-device.log" 2>/dev/null || true
    rm -f "$D/tas.txt" "$G/pdtest.txt" "$D/autotest.txt"
    if [ -d "$D/shots" ]; then
        rm -rf "$B/tas-device-shots"
        cp -r "$D/shots" "$B/tas-device-shots" && rm -rf "$D/shots"
    fi
    if [ -d "$D/saves.user" ]; then
        rm -rf "$D/saves"
        mv "$D/saves.user" "$D/saves"
    fi
    sync
}

tools/device.sh disk
mkdir -p "$G" "$D"
if [ -z "${NOINSTALL:-}" ]; then
    cp "$B/VVVVVV.pdx/pdex.bin" "$B/VVVVVV.pdx/pdex.so" "$B/VVVVVV.pdx/pdxinfo" "$G/"
    cp -r "$B/VVVVVV.pdx/graphics/." "$G/graphics/"
fi
rm -f "$G/pdtest.txt" "$D/autotest.txt" "$D/pdtest.count"
rm -rf "$D/shots"
[ -z "${PDTEST:-}" ] || echo "$PDTEST" > "$G/pdtest.txt"
[ -z "${AUTOTEST:-}" ] || cp "$AUTOTEST" "$D/autotest.txt"
if [ ! -d "$D/saves.user" ] && [ -d "$D/saves" ]; then
    mv "$D/saves" "$D/saves.user"
fi
rm -rf "$D/saves"
mkdir -p "$D/saves"
cp "${TAS_SAVES:-tests/seeds/tas/saves}"/*.vvv "$D/saves/"
uv run python -I tools/tas_convert.py "$movie" --quiet ${FRAMES:+--frames "$FRAMES"} -o "$D/tas.txt"
sync
trap restore EXIT
tools/device.sh eject >/dev/null
sleep 6
rm -f "$out"
tools/device.sh run /Games/VVVVVV.pdx $((minutes * 60)) "$out" &
runner=$!
while kill -0 "$runner" 2>/dev/null; do
    sleep 5
    if grep -q "game complete\|movie ended\|serial port gone" "$out" 2>/dev/null; then
        sleep 3
        pkill -P "$runner" 2>/dev/null || true
        kill "$runner" 2>/dev/null || true
        break
    fi
done
wait "$runner" 2>/dev/null || true
grep -a "TAS: \|movie end\|game complete\|start-up took\|serial port gone" "$out" | cut -c1-160 || true
echo "console: $out; the game's own log is copied to $B/tas-device.log"
