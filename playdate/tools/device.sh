#!/bin/bash
# Drives a Playdate over USB: device.sh state | eject | run /Games/X.pdx [SECONDS] [OUT] | disk
PDUTIL="${PLAYDATE_SDK_PATH:-/opt/playdate-sdk}/bin/pdutil"
MNT="${PLAYDATE_MOUNT:-/run/media/$USER/PLAYDATE}"

# A USB controller that sleeps once the Playdate drops off can miss its return; open root hubs keep it awake
for hub in /dev/bus/usb/*/001; do
    [ -r "$hub" ] && exec {keep}<"$hub"
done 2>/dev/null

serial() {
    local d
    for d in /dev/ttyACM*; do
        [ -e "$d" ] || continue
        udevadm info -q property -n "$d" 2>/dev/null | grep -q '^ID_USB_VENDOR_ID=1331$' && { echo "$d"; return 0; }
    done
    return 1
}

disk() {
    lsblk -rno NAME,VENDOR,TYPE 2>/dev/null | awk '$2 ~ /^Panic/ && $3 == "disk" { print "/dev/" $1 "1"; exit }'
}

wait_for() {
    local i out
    for i in $(seq 1 "$2"); do
        out=$($1) && [ -n "$out" ] && [ -e "$out" ] && { echo "$out"; return 0; }
        sleep 1
    done
    return 1
}

console() {
    local dev=$1 secs=$2 out=$3 start=${EPOCHREALTIME/[.,]/} line part=""
    stty -F "$dev" raw -echo 115200 2>/dev/null
    exec 3<"$dev" || return 1
    while (( (${EPOCHREALTIME/[.,]/} - start) / 1000000 < secs )); do
        if IFS= read -r -t 1 -u 3 line; then
            line=$part$line
            part=""
            printf '%7d %s\n' $(( (${EPOCHREALTIME/[.,]/} - start) / 1000 )) "${line%$'\r'}" >> "$out"
        elif [ -n "$line" ]; then
            part=$part$line
        elif [ ! -e "$dev" ]; then
            printf '%7d # serial port gone\n' $(( (${EPOCHREALTIME/[.,]/} - start) / 1000 )) >> "$out"
            break
        fi
    done
    exec 3<&-
}

case "${1:-}" in
state)
    echo "serial: $(serial || echo none); disk: $(disk); mounted: $(mountpoint -q "$MNT" && echo yes || echo no)" ;;
eject)
    mountpoint -q "$MNT" || { echo "$MNT is not mounted"; exit 1; }
    sync
    udiskie-umount --eject "$(findmnt -no SOURCE "$MNT")" 2>&1 | tail -n 1
    wait_for serial 90 || { echo "no serial port appeared"; exit 1; } ;;
run)
    dev=$(wait_for serial 30) || { echo "no Playdate serial port"; exit 1; }
    out=${4:-/dev/stdout}
    console "$dev" "${3:-40}" "$out" &
    sleep 0.7
    "$PDUTIL" "$dev" run "$2" 2>&1 | tail -n 1
    wait ;;
disk)
    if ! mountpoint -q "$MNT"; then
        if [ -z "$(disk)" ]; then
            dev=$(wait_for serial 30) || { echo "no Playdate serial port"; exit 1; }
            "$PDUTIL" "$dev" datadisk 2>&1 | tail -n 1
        fi
        part=$(wait_for disk 60) || { echo "no Playdate disk appeared"; exit 1; }
        for _ in 1 2 3 4 5; do
            sleep 2
            udiskie-mount "$part" >/dev/null 2>&1 && break
        done
    fi
    mountpoint -q "$MNT" && echo "mounted at $MNT" ;;
*)
    echo "usage: device.sh state | eject | run /Games/X.pdx [SECONDS] [OUT] | disk"; exit 2 ;;
esac
