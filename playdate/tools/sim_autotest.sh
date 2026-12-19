#!/usr/bin/env bash
# Run an autotest script in the real Playdate Simulator and collect results.

usage() {
    cat <<'EOF'
Usage: sim_autotest.sh [--pdx DIR] [--bundle-id ID] [--timeout SECONDS]
                       [--out DIR] SCRIPT

Runs the game bundle in the real Playdate Simulator with SCRIPT installed as
autotest.txt in the game's data folder, then collects the log and shots.

  --pdx DIR        bundle (default: playdate/build/VVVVVV.pdx)
  --bundle-id ID   default: bundleID from DIR/pdxinfo
  --timeout N      seconds to wait for the run (default: 120)
  --out DIR        results (default: playdate/build/simtest/<timestamp>)

Side effects, all undone on exit (also on error, timeout and Ctrl-C):
  - deletes <data>/shots/ and <data>/vvvvvv.log from earlier runs
  - installs SCRIPT as <data>/autotest.txt (a "shot zz_sim_done" is added
    before the first "quit", or at the end, as the finish signal)
  - moves a real <data>/saves/ aside and puts it back afterwards; the saves/
    the run created go to <out>/saves/, so <data>/saves/ ends as it began
  - removes <data>/shots/ at the end (vvvvvv.log stays)
  - restores the PDXDirectory= line of the Simulator's ini file
Nothing else in the data folder is touched. The Simulator is stopped by PID.
The SDK used is the first of $SIM_SDK, $PLAYDATE_SDK_PATH, /opt/playdate-sdk,
~/.local/share/playdate-sdk whose Disk/Data is writable (the Simulator keeps
game data in <sdk>/Disk/Data/<bundle id>).
A Simulator window opens on the desktop; a Simulator that is already
running is not touched and makes this script refuse to start.

Exit 0 only if the run finished and the log has no [ERROR] lines.
EOF
}

INI=${XDG_CONFIG_HOME:-$HOME/.config}/Playdate\ Simulator/Playdate\ Simulator.ini
DONE_SHOT=zz_sim_done
PBM_SIZE=$((11 + 240 * 50))

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
PD_DIR=$(dirname "$HERE")
pdx=$PD_DIR/build/VVVVVV.pdx
bundle_id=
timeout_s=120
out=
script=

die() { echo "sim_autotest: $*" >&2; rc=2; exit 2; }

while [ $# -gt 0 ]; do
    case $1 in
        --pdx) [ $# -ge 2 ] || die "--pdx needs a value"; pdx=$2; shift 2 ;;
        --bundle-id) [ $# -ge 2 ] || die "--bundle-id needs a value"; bundle_id=$2; shift 2 ;;
        --timeout) [ $# -ge 2 ] || die "--timeout needs a value"; timeout_s=$2; shift 2 ;;
        --out) [ $# -ge 2 ] || die "--out needs a value"; out=$2; shift 2 ;;
        -h|--help) usage; exit 0 ;;
        -*) usage >&2; die "unknown option $1" ;;
        *) [ -z "$script" ] || die "only one SCRIPT allowed"; script=$1; shift ;;
    esac
done

[ -n "$script" ] || { usage >&2; exit 2; }
[ -f "$script" ] || die "script not found: $script"
case $timeout_s in ''|*[!0-9]*) die "bad --timeout" ;; esac
[ -d "$pdx" ] || die "bundle not found: $pdx (build it first)"
sdk=$("$HERE/pick_sdk.sh") || die "no SDK with a writable Disk/Data found (set SIM_SDK)"
SIM=$sdk/bin/PlaydateSimulator
DATA_ROOT=$sdk/Disk/Data
[ -f "$INI" ] || die "simulator ini not found: $INI"
pdx=$(cd "$pdx" && pwd)
script=$(cd "$(dirname "$script")" && pwd)/$(basename "$script")

if [ -z "$bundle_id" ]; then
    bundle_id=$(sed -n 's/^bundleID=\(.*[^[:space:]]\)[[:space:]]*$/\1/p' "$pdx/pdxinfo" | head -n 1)
fi
[ -n "$bundle_id" ] || die "no bundle id (pass --bundle-id)"
case $bundle_id in */*|.*) die "bad bundle id: $bundle_id" ;; esac

[ -n "$out" ] || out=$PD_DIR/build/simtest/$(date +%Y%m%d-%H%M%S)
mkdir -p "$out" || die "cannot create $out"
out=$(cd "$out" && pwd)

if pgrep -x PlaydateSimulator >/dev/null 2>&1; then
    die "a Playdate Simulator is already running; close it first"
fi

data=$DATA_ROOT/$bundle_id
aside=$data/saves.simtest-aside
mkdir -p "$data"
if [ -e "$aside" ]; then
    if [ -e "$data/saves" ]; then
        die "both $data/saves and $aside exist; resolve by hand"
    fi
    mv "$aside" "$data/saves" || die "cannot recover $aside"
fi

ini_line=$(grep -m1 '^PDXDirectory=' "$INI")
ini_had_line=$?
sim_pid=
saves_moved=0
prepared=0
installed=0

ini_restore() {
    local cur tmp
    cur=$(grep -m1 '^PDXDirectory=' "$INI")
    [ "$cur" = "$ini_line" ] && return 0
    tmp=$(mktemp "${TMPDIR:-/tmp}/simini.XXXXXX") || return 1
    if [ "$ini_had_line" -eq 0 ]; then
        awk -v l="$ini_line" '/^PDXDirectory=/ && !d { print l; d=1; next } { print }' "$INI" >"$tmp"
    else
        grep -v '^PDXDirectory=' "$INI" >"$tmp"
    fi
    cat "$tmp" >"$INI"
    rm -f "$tmp"
}

stop_sim() {
    [ -n "$sim_pid" ] || return 0
    if kill -0 "$sim_pid" 2>/dev/null; then
        kill -TERM "$sim_pid" 2>/dev/null
        local i
        for i in 1 2 3 4 5 6; do
            kill -0 "$sim_pid" 2>/dev/null || break
            sleep 0.5
        done
        kill -0 "$sim_pid" 2>/dev/null && kill -KILL "$sim_pid" 2>/dev/null
    fi
    wait "$sim_pid" 2>/dev/null
    sim_pid=
}

cleanup() {
    trap '' INT TERM HUP
    stop_sim
    [ "$installed" -eq 1 ] && rm -f "$data/autotest.txt"
    if [ "$prepared" -eq 1 ]; then
        if [ -d "$data/saves" ]; then
            rm -rf "$out/saves"
            mv "$data/saves" "$out/saves"
        fi
        [ "$saves_moved" -eq 1 ] && mv "$aside" "$data/saves"
        rm -rf "$data/shots"
    fi
    ini_restore
    if [ "$(grep -m1 '^PDXDirectory=' "$INI")" != "$ini_line" ]; then
        echo "sim_autotest: WARNING: ini PDXDirectory not restored" >&2
        [ "${rc:-0}" -eq 0 ] && rc=3
    fi
    exit "${rc:-0}"
}
rc=0
trap cleanup EXIT
trap 'rc=130; exit 130' INT
trap 'rc=143; exit 143' TERM HUP

rm -rf "$data/shots"
rm -f "$data/vvvvvv.log" "$data/autotest.txt"
if [ -d "$data/saves" ]; then
    mv "$data/saves" "$aside" || die "cannot move saves aside"
    saves_moved=1
fi
prepared=1

# insert the finish shot before the first quit, else append it
awk -v s="shot $DONE_SHOT" '
    !d && $1 == "quit" { print s; d=1 }
    { print }
    END { if (!d) print s }
' "$script" >"$data/autotest.txt" || die "cannot install script"
installed=1

echo "launching $pdx ($bundle_id) in $sdk, timeout ${timeout_s}s"
PLAYDATE_SDK_PATH=$sdk "$SIM" "$pdx" </dev/null >/dev/null 2>&1 &
sim_pid=$!

finished=0
died=0
while [ "$SECONDS" -lt "$timeout_s" ]; do
    f=$data/shots/$DONE_SHOT.pbm
    if [ -f "$f" ] && [ "$(stat -c %s "$f" 2>/dev/null)" = "$PBM_SIZE" ]; then
        finished=1
        break
    fi
    if ! kill -0 "$sim_pid" 2>/dev/null; then
        died=1
        break
    fi
    sleep 0.5
done
# let the writer finish closing the file
[ "$finished" -eq 1 ] && sleep 0.5

stop_sim

[ -f "$data/vvvvvv.log" ] && cp "$data/vvvvvv.log" "$out/vvvvvv.log"
nshots=0
if [ -d "$data/shots" ]; then
    mkdir -p "$out/shots"
    for p in "$data/shots"/*.pbm; do
        [ -f "$p" ] || continue
        n=$(basename "$p" .pbm)
        [ "$n" = "$DONE_SHOT" ] && continue
        if command -v ffmpeg >/dev/null 2>&1 &&
            ffmpeg -v error -y -i "$p" "$out/shots/$n.png" </dev/null; then
            :
        else
            cp "$p" "$out/shots/$n.pbm"
            echo "sim_autotest: no PNG for $n (kept .pbm)" >&2
        fi
        nshots=$((nshots + 1))
    done
fi

errors=0
if [ -f "$out/vvvvvv.log" ]; then
    errors=$(grep -c '\[ERROR\]' "$out/vvvvvv.log")
    warns=$(grep -c '\[WARN\]' "$out/vvvvvv.log")
else
    warns=0
    echo "sim_autotest: no vvvvvv.log was written" >&2
fi

if [ "$finished" -eq 1 ]; then
    status=finished
elif [ "$died" -eq 1 ]; then
    status="simulator exited early"
else
    status="timed out"
fi
echo "result: $status; shots: $nshots; warnings: $warns; errors: $errors"
if [ -f "$out/vvvvvv.log" ]; then
    grep -E '\[(WARN|ERROR)\]' "$out/vvvvvv.log" | head -n 40
fi
echo "out: $out"

if [ "$finished" -eq 1 ] && [ "$errors" -eq 0 ] && [ -f "$out/vvvvvv.log" ]; then
    rc=0
else
    rc=1
fi
exit "$rc"
