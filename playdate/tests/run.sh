#!/bin/sh
# usage: [B=builddir] [W=outdir] [SEED=dir] [DATA=dir] [KEEP=1] run.sh NAME [playghost args]; B defaults to build, W to $B/tests/run
cd "$(dirname "$0")/.." || exit 2
B=${B:-build}
N=$1; shift
W=${W:-$B/tests/run}
[ -x playghost/playghost ] || { echo "playghost/playghost missing: run make playghost"; exit 2; }
[ -f "$B/VVVVVV.pdx/pdex.so" ] || { echo "$B/VVVVVV.pdx missing: run make pdx-sim"; exit 2; }
mkdir -p "$W"
D=$W/data-${DATA:-$N}
[ -n "$KEEP" ] || rm -rf "$D"
rm -rf "$W/shots-$N"
S=${SEED:-$N}
[ -d "tests/seeds/$S" ] && mkdir -p "$D" && cp -r tests/seeds/$S/. "$D"/
playghost/playghost --pdx $B/VVVVVV.pdx --data "$D" --script tests/scripts/$N.script --shots "$W/shots-$N" "$@" >"$W/$N.log" 2>&1
rc=$?
echo "exit $rc"
exit $rc
