#!/bin/sh
# usage: [B=build] [CONV="--quiet"] [FRAMES=25700] tools/tas_run.sh MOVIE [playghost args]: plays a libTAS movie under playghost
cd "$(dirname "$0")/.." || exit 2
B=${B:-build}
M=$1
[ -n "$M" ] && shift
[ -f "$M" ] || { echo "usage: tools/tas_run.sh MOVIE.ltm|MOVIE.zip [playghost args]"; exit 2; }
[ -x playghost/playghost ] || { echo "playghost/playghost missing: run make playghost"; exit 2; }
[ -f "$B/VVVVVV.pdx/pdex.so" ] || { echo "$B/VVVVVV.pdx missing: run make pdx-sim B=$B"; exit 2; }
W=$B/tas-run
rm -rf "$W"
mkdir -p "$W/data"
cp -r tests/seeds/tas/. "$W/data/"
uv run python -I tools/tas_convert.py "$M" $CONV -o "$W/data/tas.txt" || exit 2
printf 'wait %d\nquit\n' "${FRAMES:-25700}" > "$W/run.script"
start=$(date +%s%N)
playghost/playghost --pdx "$B/VVVVVV.pdx" --data "$W/data" --script "$W/run.script" --shots "$W/shots" --quiet-sound "$@" > "$W/playghost.log" 2>&1
rc=$?
end=$(date +%s%N)
grep "TAS" "$W/data/vvvvvv.log" | grep -v " room: \| beat:"
echo "playghost exit $rc in $(( (end - start) / 1000000 )) ms wall; game log $W/data/vvvvvv.log"
exit $rc
