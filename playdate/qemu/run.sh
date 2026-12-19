#!/bin/sh
# usage: [FROM=scenario (start from that run's data dir)] [B=build] [W=outdir] [SEED=dir] [HEAP=bytes] [SCRIPT=file] [ICOUNT=1] [PERF=1] [PROF=period] [KEEP=1] qemu/run.sh NAME [harness args]
# Runs tests/scripts/NAME.script (or $SCRIPT) in QEMU; leaves $W/NAME/{log.txt,shots/,data/} and prints "exit N seconds S".
here=$(cd "$(dirname "$0")" && pwd)
pd=$(dirname "$here")
B=${B:-build}
case $B in /*) BA=$B ;; *) BA=$pd/$B ;; esac
W=${W:-$BA/qemu/run}
case $W in /*) ;; *) W=$pd/$W ;; esac
N=$1; shift
S=${SEED:-$("$here/seed.sh" "$N")}
SC=${SCRIPT:-$pd/tests/scripts/$N.script}
[ -f "$SC" ] || SC=$here/scripts/$N.script
R=$W/$N
IMG=$BA/qemu/vvv.elf
PDX=${PDX:-$pd/$B/VVVVVV.pdx}
[ -f "$IMG" ] || { echo "$IMG missing: run make -C qemu image B=$B"; exit 2; }
[ -d "$PDX" ] || { echo "$PDX missing: run make pdx-sim B=$B (assets)"; exit 2; }
rm -rf "$R"
mkdir -p "$R/shots" "$R/data/saves" "$R/data/levels"
if [ -n "$FROM" ]; then cp -r "$W/$FROM/data/." "$R/data"/; elif [ -d "$here/seeds/$S" ]; then cp -r "$here/seeds/$S/." "$R/data"/; elif [ -d "$pd/tests/seeds/$S" ]; then cp -r "$pd/tests/seeds/$S/." "$R/data"/; fi
python3 -I "$here/tools/mklist.py" "$PDX" "$R/data" > "$R/listing.txt" || exit 2
args="--pdx $PDX --data $R/data --list $R/listing.txt --script $SC --shots $R/shots --heap ${HEAP:-12582912} --epoch $(date +%s)"
[ -n "$PERF" ] && args="$args --perf"
[ -n "$PROF" ] && args="$args --prof $PROF --profout $R/prof.txt"
ic=
[ -n "$ICOUNT" ] && ic="-icount shift=0"
if [ -n "$COST" ]; then
    sym() { arm-none-eabi-nm "$IMG" | awk -v n="$1" '$3 == n { print $1 }'; }
    gt=$(sym __game_text_start)-$(sym __etext)
    ic="$ic -plugin $BA/qemu/pdcost.so,code=$gt,data=$gt,data=$(sym __game_data_start)-$(sym __data_end__),data=$(sym __game_bss_start)-$(sym __bss_end__),data=60000000-61000000,mark=$(sym pd_prof_mark),stack=$(sym pd_prof_stack),frames=$(sym pd_prof_frames),out=$R/cost.txt,perframe=$R/cost-frames.txt${COSTWIN:+,$COSTWIN}"
fi
start=$(date +%s)
set -- $args "$@"
semi="enable=on,target=native,arg=VVVVVV"
for a in "$@"; do semi="$semi,arg=$a"; done
timeout ${TMO:-1200} ${QEMU:-qemu-system-arm} -machine mps2-an500 -display none -monitor none -serial none -nodefaults $ic \
    -kernel "$IMG" -semihosting-config "$semi" > "$R/log.txt" 2>&1
rc=$?
echo "exit $rc seconds $(( $(date +%s) - start ))"
exit $rc
