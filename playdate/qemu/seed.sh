#!/bin/sh
# prints the seed directory name tests/run_all.sh uses for scenario $1
n=$1
case $n in
modes_flip) s=flip ;; modes_gravitron) s=grav ;; modes_*) s=menus ;;
menus_*|ending|device_music) s=$n; [ -d "$(dirname "$0")/../tests/seeds/$s" ] || s=menus ;;
sound_trinket) s=trinket ;; device) s=fresh ;; levels) s=levels ;; slowdown) s=slow30 ;;
crank_gravity|crank_hysteresis|crank_docked|crank_maptabs|crank_lang_play|crank_menuimage_a) s=crank_conundrum ;;
crank_flipmode) s=crank_conundrum_flip ;; crank_menus|crank_lang_title) s=menus ;;
crank_teleporter) s=crank_tele ;; crank_credits) s=ending ;; crank_lang_textbox) s=flip ;;
crank_menuimage_b) s=crank_far ;; crank_menuimage_c) s=crank_explored ;;
crank_menuimage_d) s=crank_tower ;; crank_menuimage_custom) s=levels ;;
mem_level*|spd_text) s=levels ;; spd_title) s=menus ;; spd_room) s=crank_conundrum ;; spd_tower) s=crank_tower ;;
spd_map) s=map ;; spd_roomchange) s=roomchange ;;
*) s=$n ;;
esac
[ "$n" = langs ] && s=lang
[ "$n" = device_music ] && s=lang
echo "$s"
