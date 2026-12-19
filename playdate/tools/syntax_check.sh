#!/bin/bash
# Syntax-checks the game sources against the SDL shim with host g++ and arm-none-eabi-g++.
cd "$(dirname "$0")/../.." || exit 1
CXXF="BinaryBlob BlockV ButtonGlyphs CustomLevels CWrappers Editor Ent Entity Finalclass Font FontBidi Game Graphics GraphicsResources IMERender Input Labclass LevelDebugger Localization LocalizationMaint LocalizationStorage Logic Map Otherlevel preloader Render RenderFixed RoomnameTranslator Script Scripts Spacestation2 TerminalScripts Textbox Tower UtilityClass WarpClass XMLUtils main"
CF="DeferCallbacks GlitchrunnerMode Network Textbook ThirdPartyDeps UTF8 VFormat Xoshiro lodepng_wrapper"
INC="-Iplaydate/shim -Iplaydate/src -I/opt/playdate-sdk/C_API -Idesktop_version/src -Ithird_party -Ithird_party/tinyxml2 -Ithird_party/lodepng -Ithird_party/c-hashmap -Ithird_party/SheenBidi/Headers"
DEF="-DVVV_PLAYDATE=1 -DPLAYDATE=1 -DTARGET_EXTENSION=1 -DLODEPNG_NO_COMPILE_ALLOCATORS -DLODEPNG_NO_COMPILE_DISK"
ARM="-mthumb -mcpu=cortex-m7 -mfloat-abi=hard -mfpu=fpv5-sp-d16 -D__FPU_USED=1"
fail=0
LOG=$(mktemp)
run() {
	local label=$1 cc=$2 file=$3; shift 3
	if "$cc" -fsyntax-only "$@" "desktop_version/src/$file" 2>"$LOG"; then
		echo "PASS $label $file"
	else
		echo "FAIL $label $file"; head -${LINES_ON_FAIL:-8} "$LOG"; fail=1
	fi
}
for f in $CXXF; do
	run sim g++ $f.cpp -std=gnu++14 -fno-exceptions -fno-rtti $DEF -DTARGET_SIMULATOR=1 $INC
	run dev arm-none-eabi-g++ $f.cpp -std=gnu++14 -fno-exceptions -fno-rtti $DEF -DTARGET_PLAYDATE=1 $ARM $INC
done
for f in $CF; do
	run sim gcc $f.c -std=gnu99 $DEF -DTARGET_SIMULATOR=1 $INC
	run dev arm-none-eabi-gcc $f.c -std=gnu99 $DEF -DTARGET_PLAYDATE=1 $ARM $INC
done
rm -f "$LOG"
exit $fail
