#!/usr/bin/env bash
# Prints the first SDK root with an executable Simulator and a writable Disk/Data.
for c in "${SIM_SDK:-}" "${PLAYDATE_SDK_PATH:-}" /opt/playdate-sdk "$HOME/.local/share/playdate-sdk"; do
    if [ -n "$c" ] && [ -x "$c/bin/PlaydateSimulator" ] && [ -w "$c/Disk/Data" ]; then
        echo "$c"
        exit 0
    fi
done
echo "no SDK with an executable Simulator and a writable Disk/Data (set SIM_SDK=<sdk copy you own>)" >&2
exit 1
