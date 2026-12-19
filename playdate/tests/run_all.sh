#!/bin/sh
# runs every script under tests/scripts with --poison on a fresh data dir (seed from tests/seeds when present)
cd "$(dirname "$0")/.." || exit 2
pass=0; fail=0
for f in tests/scripts/*.script; do
    n=$(basename "$f" .script)
    case $n in
    persist2) continue ;;
    modes_flip) s=flip ;; modes_gravitron) s=grav ;; modes_*) s=menus ;;
    menus_*|ending|device_music) s=${SEED_OVERRIDE:-$n}; [ -d tests/seeds/$s ] || s=menus ;;
    sound_trinket) s=trinket ;; device) s=fresh ;; levels) s=levels ;; slowdown) s=slow30 ;;
    crank_gravity|crank_hysteresis|crank_docked|crank_maptabs|crank_lang_play|crank_menuimage_a) s=crank_conundrum ;;
    crank_flipmode) s=crank_conundrum_flip ;; crank_menus|crank_lang_title) s=menus ;;
    crank_teleporter) s=crank_tele ;; crank_credits) s=ending ;; crank_lang_textbox) s=flip ;;
    crank_menuimage_b) s=crank_far ;; crank_menuimage_c) s=crank_explored ;;
    crank_menuimage_d) s=crank_tower ;; crank_menuimage_custom) s=levels ;;
    langs|term|tele|map|mixed|access) s=$n ;; *) s=$n ;;
    esac
    [ $n = langs ] && s=lang
    [ $n = term ] && s=term
    [ $n = device_music ] && s=lang
    if out=$(SEED=$s tests/run.sh "$n" --poison --heap-stats); then pass=$((pass + 1)); else fail=$((fail + 1)); fi
    echo "$out $n" | tr '\n' ' '
    echo
done
echo "scenarios: $pass passed, $fail failed"
sed -n 's/^\[heap\] peak (relative to baseline): \([0-9]*\) B.*/\1/p' "${W:-${B:-build}/tests/run}"/*.log | sort -n | tail -1 | xargs -r -I{} echo "heap peak, largest of all scenarios: {} B"
[ $fail = 0 ]
