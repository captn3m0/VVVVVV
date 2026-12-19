#!/bin/sh
# usage: [B=build] [P=8] [SKIP_MEM=1] qemu/minheap.sh LOW HIGH   (bytes; STEP=65536; SKIP_MEM leaves out the a_new_dimension load)
# Bisects the smallest heap region at which every scenario still exits 0 with frames identical to the default-heap ARM run.
# Needs a finished qemu/all.sh run (reference frames in $W/NAME/shots) and a mem_level1 run in $W/../mem.
here=$(cd "$(dirname "$0")" && pwd)
pd=$(dirname "$here")
B=${B:-build}
case $B in /*) BA=$B ;; *) BA=$pd/$B ;; esac
W=$BA/qemu/run
lo=$1; hi=$2; step=${STEP:-65536}
export here pd B W BA
try() {
    h=$1
    out=$BA/qemu/minheap/$h
    rm -rf "$out"; mkdir -p "$out"
    export H=$h OUT=$out
    { for f in "$pd"/tests/scripts/*.script; do n=$(basename "$f" .script); [ $n = persist2 ] || echo $n; done; [ -n "$SKIP_MEM" ] || echo mem_level1; } |
    xargs -P "${P:-8}" -I{} sh -c '
        n={}
        r=$(HEAP=$H W=$OUT "$here/run.sh" "$n" | cut -d" " -f2)
        ref=$W/$n/shots; [ $n = mem_level1 ] && ref=$BA/qemu/mem/mem_level1/shots
        c=$(python3 -I "$here/tools/compare.py" "$ref" "$OUT/$n/shots" | tail -1)
        bad=$(grep -c "FATAL\|FAILED" "$OUT/$n/log.txt")
        case "$c" in *"differing 0, missing 0"*) ok=1 ;; *) ok=0 ;; esac
        [ "$r" = 0 ] && [ "$bad" = 0 ] && [ $ok = 1 ] || echo "FAIL $n rc=$r bad=$bad $c"' > "$out/fails.txt"
    [ ! -s "$out/fails.txt" ]
}
while [ $((hi - lo)) -gt "$step" ]; do
    mid=$(( (lo + hi) / 2 / step * step ))
    if try $mid; then hi=$mid; echo "heap $mid: all pass"; else lo=$mid; echo "heap $mid: $(wc -l < $BA/qemu/minheap/$mid/fails.txt) fail ($(head -1 $BA/qemu/minheap/$mid/fails.txt))"; fi
done
echo "smallest passing heap (within $step): $hi bytes"
