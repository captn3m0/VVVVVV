#!/bin/bash
# Checks that the simulator binary unloads on dlclose, which a Simulator reset depends on.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
B="${B:-build}"
case $B in /*) bd=$B ;; *) bd="$HERE/../../$B" ;; esac
SO="$bd/VVVVVV.pdx/pdex.so"
[ -f "$SO" ] || { echo "$SO missing: run make pdx-sim"; exit 2; }
mkdir -p "$bd/tests"
gcc -O1 -std=gnu11 -Wall -Wextra -o "$bd/tests/reload" "$HERE/reload.c" -Wl,--no-as-needed -lstdc++ -ldl
"$bd/tests/reload" "$SO"
