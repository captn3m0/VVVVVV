#!/bin/bash
# Copies the built bundle with a pdtest.txt: one line per launch, words idle SECONDS, noaudio, lazyaudio, trace
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
B="${B:-build}"
case $B in /*) bd=$B ;; *) bd="$HERE/../$B" ;; esac
[ $# -eq 2 ] || { echo "usage: test_bundle.sh NAME PDTEST_TEXT (one line per launch: idle SECONDS, noaudio, lazyaudio, trace)"; exit 2; }
src="$bd/VVVVVV.pdx"
out="$bd/testbundles/VVVVVV-$1.pdx"
[ -f "$src/pdex.bin" ] || [ -f "$src/pdex.so" ] || { echo "$src has no game binary: run make pdx"; exit 2; }
rm -rf "$out"
mkdir -p "$(dirname "$out")"
cp -r "$src" "$out"
sed -i -e "s/^name=.*/name=VVVVVV $1/" -e "s/^bundleID=.*/bundleID=in.captnemo.vvvvvv.$1/" "$out/pdxinfo"
echo "$2" > "$out/pdtest.txt"
echo "$out"
