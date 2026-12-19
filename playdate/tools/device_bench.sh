#!/bin/bash
# Times a scripted scene on a connected Playdate in under a minute: [B=build] [WORDS="stats"] [SAVES=dir] tools/device_bench.sh SCRIPT SEED [SECONDS] [FROM_FRAME]
# SCRIPT is a tests/scripts or qemu/scripts file (its input lines run from autotest.txt), SEED a tests/seeds directory with the saves to start from.
set -eu
cd "$(dirname "$0")/.."
B=${B:-build}
MNT=${PLAYDATE_MOUNT:-/run/media/$USER/PLAYDATE}
D=$MNT/Data/in.captnemo.vvvvvv
G=$MNT/Games/VVVVVV.pdx
script=${1:?usage: device_bench.sh SCRIPT SEED [SECONDS] [FROM_FRAME]}
seed=${2:?usage: device_bench.sh SCRIPT SEED [SECONDS] [FROM_FRAME]}
secs=${3:-40}
from=${4:-300}
out=$B/bench-console.txt
[ -f "$B/VVVVVV.pdx/pdex.bin" ] || { echo "$B/VVVVVV.pdx has no device binary: run make pdx B=$B"; exit 2; }
saves=${SAVES:-tests/seeds/$seed/saves}
[ -d "$saves" ] || { echo "$saves missing"; exit 2; }

restore() {
    tools/device.sh disk >/dev/null || { echo "could not remount: saves stay in $D/saves.user, autotest.txt stays in place"; return; }
    cp "$D/vvvvvv.log" "$B/bench-device.log" 2>/dev/null || true
    rm -f "$D/autotest.txt" "$G/pdtest.txt" "$D/pdtest.count"
    if [ -d "$D/saves.user" ]; then
        rm -rf "$D/saves"
        mv "$D/saves.user" "$D/saves"
    fi
    sync
}

tools/device.sh disk >/dev/null
mkdir -p "$G" "$D"
cp "$B/VVVVVV.pdx/pdex.bin" "$B/VVVVVV.pdx/pdxinfo" "$G/"
echo "${WORDS:-stats}" > "$G/pdtest.txt"
rm -f "$D/pdtest.count" "$D/tas.txt"
if [ ! -d "$D/saves.user" ] && [ -d "$D/saves" ]; then
    mv "$D/saves" "$D/saves.user"
fi
rm -rf "$D/saves"
mkdir -p "$D/saves"
cp "$saves"/* "$D/saves/"
grep -v "^shot\|^gray\|^log\|^quit\|^#" "$script" > "$D/autotest.txt"
sync
trap restore EXIT
tools/device.sh eject >/dev/null
sleep 6
rm -f "$out"
tools/device.sh run /Games/VVVVVV.pdx "$secs" "$out" >/dev/null 2>&1 || true
restore
trap - EXIT
python3 -I - "$B/bench-device.log" "$from" <<'EOF'
import re, sys
rows = []
for line in open(sys.argv[1], errors="replace"):
    m = re.search(r"alive, frame (\d+): (\d+) frames took (\d+) ms \(logic (\d+), render (\d+), present (\d+)\)", line)
    if m:
        rows.append(tuple(int(x) for x in m.groups()))
play = [r for r in rows if r[0] >= int(sys.argv[2]) and r[1] > 0]
n = sum(r[1] for r in play) or 1
print(f"{n} frames from frame {sys.argv[2]}: {n / max(len(play), 1):.1f} fps, in-game {sum(r[2] for r in play) / n:.1f} ms a frame "
      f"(logic {sum(r[3] for r in play) / n:.1f}, render {sum(r[4] for r in play) / n:.1f}, present {sum(r[5] for r in play) / n:.1f})")
EOF
