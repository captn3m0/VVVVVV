#!/bin/sh
# usage: [B=build] [P=4] [HEAP=bytes] [ICOUNT=1] [NEXTRA="--shot-every 10"] [AEXTRA="--heapcheck"] qemu/all.sh [scenario ...]
# Exit 1 unless every scenario passes natively and on ARM and every frame matches, except KNOWN_DIFF (below).
# Runs scenarios natively (playghost) and on ARM (QEMU), then pixel-compares the frames. Output: $W/summary.txt
here=$(cd "$(dirname "$0")" && pwd)
pd=$(dirname "$here")
B=${B:-build}
case $B in /*) BA=$B ;; *) BA=$pd/$B ;; esac
W=${W:-$BA/qemu/run}
command -v "${QEMU:-qemu-system-arm}" >/dev/null || { echo "qemu-system-arm not found: install QEMU to run the ARM scenarios (nothing was run)"; exit 3; }
mkdir -p "$W"
export B W
cd "$pd" || exit 2
names=$*
[ -n "$names" ] || # autotest_shots exercises the simulator-only autotest.txt runner, which the device build lacks
names=$(for f in tests/scripts/*.script; do n=$(basename "$f" .script); [ "$n" = persist2 ] || [ "$n" = autotest_shots ] || echo "$n"; done)
[ -f "$BA/qemu/newlib_rand.so" ] || make -s -C "$here" rand B="$B"
export here pd BA NEXTRA AEXTRA
for n in $names; do echo "$n"; done | xargs -P "${P:-4}" -I{} sh -c '
    n={}
    s=$("$here/seed.sh" "$n")
    SEED=$s W="$W/native" LD_PRELOAD="$BA/qemu/newlib_rand.so" "$pd/tests/run.sh" "$n" --poison --heap-stats $NEXTRA >/dev/null 2>&1; nrc=$?
    arm=$("$here/run.sh" "$n" $NEXTRA $AEXTRA)
    cmp=$(python3 -I "$here/tools/compare.py" "$W/native/shots-$n" "$W/$n/shots" | tail -1)
    echo "$n native_rc=$nrc arm: $arm; $cmp"' | sort | tee "$W/summary.txt"
if [ -z "$*" ]; then
    n=persist2
    SEED=persist1 W="$W/native" DATA=persist1 KEEP=1 LD_PRELOAD="$BA/qemu/newlib_rand.so" "$pd/tests/run.sh" $n --poison --heap-stats $NEXTRA >/dev/null 2>&1; nrc=$?
    arm=$(FROM=persist1 "$here/run.sh" $n $NEXTRA $AEXTRA)
    cmp=$(python3 -I "$here/tools/compare.py" "$W/native/shots-$n" "$W/$n/shots" | tail -1)
    echo "$n native_rc=$nrc arm: $arm; $cmp" | tee -a "$W/summary.txt"
fi


# these two draw the Laboratory background from two random-number calls whose evaluation order upstream leaves unspecified, so ARM and native pick different shapes
KNOWN_DIFF=${KNOWN_DIFF:-"menus_main modes_lab"}
awk -v known="$KNOWN_DIFF" '
BEGIN { n = split(known, k, " "); for (i = 1; i <= n; i++) kd[k[i]] = 1 }
{
    total++; bad = ""
    if ($2 != "native_rc=0") bad = "native run failed"
    else if ($0 !~ /arm: exit 0 /) bad = "ARM run failed"
    else if (match($0, /differing [0-9]+, missing [0-9]+/)) {
        split(substr($0, RSTART, RLENGTH), f, /[ ,]+/)
        if (f[2] > 0 && !($1 in kd)) bad = f[2] " frames differ"
        else if (f[2] > 0) known_seen++
        if (f[4] > 0) bad = f[4] " frames missing"
    } else bad = "no frame comparison"
    if (bad != "") { fails++; print "FAIL " $1 ": " bad } else pass++
    if (match($0, /compared [0-9]+ frames, identical [0-9]+/)) { split(substr($0, RSTART, RLENGTH), g, /[ ,]+/); cmp += g[2]; same += g[5] }
}
END {
    printf "arm: %d of %d scenarios pass; frames compared %d, identical %d\n", pass, total, cmp, same
    printf "arm: expected differences in %s (unspecified evaluation order of two random calls); seen in %d of them\n", known, known_seen
    exit fails > 0
}' "$W/summary.txt"
