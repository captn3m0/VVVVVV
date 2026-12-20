SDK        ?= $(PLAYDATE_SDK_PATH)
MP_ZIP     := makeandplay/data.zip
MP_URL     := https://thelettervsixtim.es/makeandplay/data.zip
MP_SHA256  := c767809594f6472da9f56136e76657e38640d584164a46112250ac6293ecc0ea
DATA_ZIP   ?= $(MP_ZIP)
OPT        ?= -O2
OPT_pd_gfx ?= -O3
ARM        ?= arm-none-eabi
JOBS       ?= $(shell nproc)
Q          ?= @

B       ?= build
SRC     := ../desktop_version/src
TP      := ../third_party
PDX     := $(B)/VVVVVV.pdx
STAGE   := $(B)/stage
ASSETS  := $(B)/assets
ASTAMP  := $(ASSETS)/.done
ASSET_ARGS ?=
QEMU ?= qemu-system-arm
SIM_SDK ?= $(if $(filter command line,$(origin SDK)),$(SDK))

GAME_CXX := BinaryBlob BlockV ButtonGlyphs CustomLevels CWrappers Ent Entity Finalclass Font FontBidi Game Graphics GraphicsResources IMERender Input Labclass LevelDebugger Localization LocalizationMaint LocalizationStorage Logic Map Music Otherlevel preloader Render RenderFixed RoomnameTranslator Script Scripts Spacestation2 TerminalScripts Textbox Tower UtilityClass WarpClass XMLUtils main
GAME_C   := DeferCallbacks GlitchrunnerMode Network Textbook ThirdPartyDeps UTF8 VFormat Xoshiro lodepng_wrapper
GAME_SRCS := $(addprefix $(SRC)/,$(addsuffix .cpp,$(GAME_CXX)) $(addsuffix .c,$(GAME_C)))
PORT_SRCS := $(sort $(wildcard src/*.c src/*.cpp))
THIRD_SRCS := $(TP)/tinyxml2/tinyxml2.cpp $(TP)/c-hashmap/map.c
SHEEN_SRC  := $(TP)/SheenBidi/Source/SheenBidi.c
SETUP_SRC  := $(SDK)/C_API/buildsupport/setup.c
LICENSES   := ../LICENSE.md ../License\ exceptions.md $(TP)/tinyxml2/LICENSE.txt $(TP)/lodepng/LICENSE $(TP)/c-hashmap/LICENSE $(TP)/SheenBidi/LICENSE

DEFS := -DVVV_PLAYDATE=1 -DPLAYDATE=1 -DTARGET_EXTENSION=1 -DLODEPNG_NO_COMPILE_ALLOCATORS -DLODEPNG_NO_COMPILE_DISK
INCS := -Ishim -Isrc -I$(SDK)/C_API -I$(SRC) -I$(TP) -I$(TP)/tinyxml2 -I$(TP)/lodepng -I$(TP)/c-hashmap -I$(TP)/SheenBidi/Headers
CXXSTD := -std=gnu++14 -fno-exceptions -fno-rtti
CSTD_GAME := gnu99
CSTD_PORT := gnu11

MFLAGS := -mthumb -mcpu=cortex-m7 -mfloat-abi=hard -mfpu=fpv5-sp-d16 -D__FPU_USED=1
ARCH_sim := -fPIC -fno-gnu-unique -DTARGET_SIMULATOR=1
ARCH_dev := -DTARGET_PLAYDATE=1 $(MFLAGS) -falign-functions=16 -fomit-frame-pointer -gdwarf-2 -mword-relocations -fno-common -ffunction-sections -fdata-sections
CXX_sim := g++
CC_sim  := gcc
CXX_dev := $(ARM)-g++
CC_dev  := $(ARM)-gcc
CHECK_sim := check-sdk
CHECK_dev := check-sdk check-arm
LDFLAGS_sim ?= -Wl,--no-undefined
LDLIBS := -lm

SIM_SO     := $(B)/sim/pdex.so
DEV_LINKED := $(B)/dev/pdex.unstripped.elf
DEV_MAP    := $(B)/dev/pdex.map
DEV_ELF    := $(B)/dev/pdex.elf

optfor = $(or $(OPT_$(basename $(notdir $1))),$(OPT))

# args: target object source cstd extra-flags
define obj_rule
$(2): $(3) $(B)/$(1)/flags | $(patsubst %/,%,$(dir $(2))) $(CHECK_$(1))
	@echo "  $(1) $$(notdir $$<)"
	$(Q)$$(if $$(filter %.cpp,$$<),$$(CXX_$(1)) $$(CXXSTD),$$(CC_$(1)) -std=$(4)) $$(ARCH_$(1)) $$(DEFS) $$(INCS) $$(call optfor,$$<) $(5) -MMD -MP -c -o $$@ $$<
endef

define stamp_rule
FLAGS_$(1) := $$(CXX_$(1)) $$(CXXSTD) $$(ARCH_$(1)) $$(DEFS) $$(INCS) $$(OPT) $$(OPT_pd_gfx) $$(CSTD_GAME) $$(CSTD_PORT) $$(LDFLAGS_$(1))
$(B)/$(1)/flags: FORCE | $(B)/$(1)
	$(Q)echo '$$(FLAGS_$(1))' | cmp -s - $$@ || echo '$$(FLAGS_$(1))' > $$@
endef

define target_objs
$(1)_OBJS := $$(foreach f,$$(GAME_SRCS),$(B)/$(1)/game/$$(notdir $$(f)).o) $$(foreach f,$$(THIRD_SRCS) $$(SHEEN_SRC),$(B)/$(1)/third/$$(notdir $$(f)).o) $$(foreach f,$$(PORT_SRCS),$(B)/$(1)/port/$$(notdir $$(f)).o)
$$(foreach f,$$(GAME_SRCS),$$(eval $$(call obj_rule,$(1),$(B)/$(1)/game/$$(notdir $$(f)).o,$$(f),$$(CSTD_GAME),)))
$$(foreach f,$$(THIRD_SRCS),$$(eval $$(call obj_rule,$(1),$(B)/$(1)/third/$$(notdir $$(f)).o,$$(f),$$(CSTD_GAME),-w)))
$$(eval $$(call obj_rule,$(1),$(B)/$(1)/third/SheenBidi.c.o,$$(SHEEN_SRC),$$(CSTD_GAME),-w -DSB_CONFIG_UNITY))
$$(foreach f,$$(PORT_SRCS),$$(eval $$(call obj_rule,$(1),$(B)/$(1)/port/$$(notdir $$(f)).o,$$(f),$$(CSTD_PORT),)))
endef

$(foreach t,sim dev,$(eval $(call stamp_rule,$(t))))
$(foreach t,sim dev,$(eval $(call target_objs,$(t))))
dev_OBJS += $(B)/dev/sdk/setup.c.o
$(eval $(call obj_rule,dev,$(B)/dev/sdk/setup.c.o,$(SETUP_SRC),$(CSTD_PORT),-w))

DIRS := $(foreach t,sim dev,$(B)/$(t) $(B)/$(t)/game $(B)/$(t)/third $(B)/$(t)/port) $(B)/dev/sdk

.PHONY: all help data sim device assets pdx pdx-sim web release run playghost check test test-arm size clean FORCE check-sdk check-arm check-qemu
.DELETE_ON_ERROR:

all: pdx

help:
	@echo 'targets: pdx (default) pdx-sim sim device data assets web release run playghost check test test-arm size clean'
	@echo 'data: downloads the Make and Play data.zip to $(MP_ZIP) and checks its SHA-256; skipped when DATA_ZIP names your own copy'
	@echo 'release: zips the device bundle, game data included, into $$(B)/release for attaching to a release by hand; nothing is uploaded'
	@echo 'web: writes web/base.zip, the bundle without anything made from data.zip, for the page in web/ that adds a user'"'"'s own data.zip'
	@echo 'check: quick smoke test; test: playghost tests, gfx, images, fs, music, reload, then every scripted scenario (stops at first failure)'
	@echo 'test-arm: device object code under qemu-system-arm; every scenario must pass and match native frames except menus_main and modes_lab'
	@echo 'run: starts the Simulator from the first SDK with a writable Disk/Data (see tools/pick_sdk.sh; SIM_SDK= overrides)'
	@echo 'vars: B=$(B) DATA_ZIP=$(DATA_ZIP) OPT=$(OPT) OPT_pd_gfx=$(OPT_pd_gfx) SDK=$(SDK) ARM=$(ARM) Q=@ (Q= shows commands)'
	@echo 'ASSET_ARGS=... extra tools/build_assets.py options, e.g. ASSET_ARGS="--music-channels 2 --music-rate 44100"; changing it rebuilds assets'
	@echo 'pdx builds both binaries; pdx-sim only the simulator one; output is $(PDX)'

FORCE:

$(DIRS):
	@mkdir -p $@

check-sdk:
	@test -f "$(SDK)/C_API/pd_api.h" -a -x "$(SDK)/bin/pdc" || { echo "Playdate SDK not found: set PLAYDATE_SDK_PATH (or SDK=) to its install directory"; exit 1; }

check-arm:
	@command -v $(CXX_dev) >/dev/null || { echo "$(CXX_dev) not found in PATH; install the ARM toolchain, or build the simulator-only bundle with 'make pdx-sim'"; exit 1; }

sim: $(SIM_SO)
device: $(DEV_ELF)
data: $(DATA_ZIP)
assets: $(ASTAMP)

$(MP_ZIP):
	@mkdir -p $(dir $@)
	@echo "  fetch $(MP_URL)"
	$(Q)curl -fL# --retry 3 -o $@.tmp "$(MP_URL)"
	$(Q)uv run python -I -c 'import hashlib, sys; h = hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest(); sys.exit(None if h == sys.argv[2] else f"{sys.argv[1]}: SHA-256 {h}, expected {sys.argv[2]}")' $@.tmp $(MP_SHA256) || { rm -f $@.tmp; exit 1; }
	$(Q)mv $@.tmp $@

ifneq ($(DATA_ZIP),$(MP_ZIP))
$(DATA_ZIP):
	@echo "data zip not found: $@; leave DATA_ZIP unset to use the Make and Play data.zip"; exit 1
endif

$(SIM_SO): $(sim_OBJS) $(B)/sim/flags | check-sdk
	@echo "  link $@"
	$(Q)$(CXX_sim) -shared $(LDFLAGS_sim) -o $@ $(sim_OBJS) $(LDLIBS)

$(DEV_LINKED): $(dev_OBJS) $(B)/dev/flags | check-sdk check-arm
	@echo "  link $@"
	@printf '%s\n' $(dev_OBJS) > $(B)/dev/objects.list
	$(Q)$(CXX_dev) -nostartfiles $(MFLAGS) -T$(SDK)/C_API/buildsupport/link_map.ld -Wl,--defsym=__exidx_start=0,--defsym=__exidx_end=0 -Wl,-Map=$(DEV_MAP),--cref,--gc-sections,--no-warn-mismatch,--emit-relocs,--no-warn-rwx-segments $(dev_OBJS) $(LDLIBS) -o $@

# strip, then make .bss real file contents: the device loader does not reliably zero it
$(DEV_ELF): $(DEV_LINKED)
	$(Q)$(ARM)-strip --strip-unneeded -R .comment -g $< -o $@.tmp
	$(Q)$(ARM)-objcopy --set-section-flags .bss=alloc,load,contents,data $@.tmp $@
	$(Q)rm -f $@.tmp

$(B)/assets.args: FORCE
	@mkdir -p $(B)
	$(Q)echo '$(ASSET_ARGS)' | cmp -s - $@ || echo '$(ASSET_ARGS)' > $@

$(ASTAMP): $(DATA_ZIP) tools/build_assets.py $(B)/assets.args $(wildcard art/* art/*/*)
	uv run tools/build_assets.py --data-zip "$(DATA_ZIP)" --out $(ASSETS) --jobs $(JOBS) $(ASSET_ARGS)
	@touch $@

# args: binaries to stage, stamp of the other bundle kind to invalidate
define bundle
	$(Q)rm -rf $(STAGE) $(PDX) $(2)
	$(Q)mkdir -p $(STAGE)
	$(Q)cp Source/pdxinfo $(STAGE)/
	$(Q)cp -r $(ASSETS)/pdxsrc/. $(STAGE)/
	$(Q)cp $(1) $(STAGE)/
	$(Q)$(SDK)/bin/pdc -sdkpath $(SDK) $(STAGE) $(PDX)
	$(Q)cp -r $(ASSETS)/raw/. $(PDX)/
	$(Q)mkdir -p $(PDX)/licenses
	$(Q)cp ../LICENSE.md $(PDX)/licenses/VVVVVV-LICENSE.md
	$(Q)cp "../License exceptions.md" $(PDX)/licenses/VVVVVV-License-exceptions.md
	$(Q)cp $(TP)/tinyxml2/LICENSE.txt $(PDX)/licenses/tinyxml2-LICENSE.txt
	$(Q)cp $(TP)/lodepng/LICENSE $(PDX)/licenses/lodepng-LICENSE.txt
	$(Q)cp $(TP)/c-hashmap/LICENSE $(PDX)/licenses/c-hashmap-LICENSE.txt
	$(Q)cp $(TP)/SheenBidi/LICENSE $(PDX)/licenses/SheenBidi-LICENSE.txt
	$(Q)test -f $(PDX)/licenses/VVVVVV-LICENSE.md || { echo "bundle check failed: licenses/VVVVVV-LICENSE.md missing"; rm -f $@; exit 1; }
	$(Q)test -f $(PDX)/graphics/tiles.png && ! test -e $(PDX)/graphics/tiles.pdi && head -c 8 $(PDX)/graphics/tiles.png | od -An -tx1 | grep -q '89 50 4e 47 0d 0a 1a 0a' || { echo "bundle check failed: graphics/tiles.png missing or not a PNG"; rm -f $@; exit 1; }
	$(Q)ls $(PDX)/music/*.pda >/dev/null 2>&1 || { echo "bundle check failed: no music/*.pda in bundle"; rm -f $@; exit 1; }
	@touch $@
	@echo "  bundle $(PDX)"
endef

$(B)/.bundle-full: $(SIM_SO) $(DEV_ELF) $(ASTAMP) $(LICENSES) Source/pdxinfo | check-sdk
	$(call bundle,$(SIM_SO) $(DEV_ELF),$(B)/.bundle-sim)

$(B)/.bundle-sim: $(SIM_SO) $(ASTAMP) $(LICENSES) Source/pdxinfo | check-sdk
	$(call bundle,$(SIM_SO),$(B)/.bundle-full)

pdx: $(B)/.bundle-full
pdx-sim: $(B)/.bundle-sim

web: pdx
	uv run python -I tools/make_web_base.py $(PDX) "$(DATA_ZIP)" web/base.zip

release: pdx
	uv run python -I tools/make_release.py $(PDX) $(B)/release

run: pdx-sim
	@sdk=$$(SIM_SDK='$(SIM_SDK)' tools/pick_sdk.sh) || exit 1; echo "Simulator SDK: $$sdk"; PLAYDATE_SDK_PATH=$$sdk $$sdk/bin/PlaydateSimulator $(PDX)

playghost:
	$(MAKE) -C playghost LODEPNG=$(abspath $(TP)/lodepng)

# keeps an existing full bundle (both binaries) instead of replacing it with a simulator-only one
TESTBUNDLE = $(if $(wildcard $(B)/.bundle-full),$(B)/.bundle-full,$(B)/.bundle-sim)

check: $(TESTBUNDLE) playghost
	rm -rf $(B)/check-data $(B)/check-shots
	playghost/playghost --pdx $(PDX) --data $(B)/check-data --frames 600 --shots $(B)/check-shots --shot-every 100
	@for s in newgame play; do rm -rf $(B)/check-data-$$s; playghost/playghost --pdx $(PDX) --data $(B)/check-data-$$s --poison --script tests/scripts/$$s.script --shots $(B)/check-shots-$$s >$(B)/check-$$s.log 2>&1 || { echo "check: script $$s failed, see $(B)/check-$$s.log"; exit 1; }; echo "check: script $$s ok"; done

test: $(TESTBUNDLE) playghost
	$(MAKE) -C playghost test LODEPNG=$(abspath $(TP)/lodepng) $(if $(SDK),SDK=$(SDK))
	B=$(B) SDK=$(SDK) tests/gfx/run.sh
	B=$(B) SDK=$(SDK) tests/images/run.sh
	B=$(B) SDK=$(SDK) tests/fs/run.sh
	B=$(B) SDK=$(SDK) tests/music/run.sh
	B=$(B) tests/reload/run.sh
	B=$(B) tests/run_all.sh

check-qemu:
	@command -v $(QEMU) >/dev/null || { echo "$(QEMU) not found: install QEMU to run test-arm (no ARM scenario was run)"; exit 1; }

test-arm: check-qemu check-arm
	$(MAKE) $(TESTBUNDLE)
	$(MAKE) -C qemu image B=$(B) SDK=$(SDK)
	B=$(B) qemu/all.sh

size: $(DEV_LINKED)
	$(ARM)-size $<
	@$(ARM)-size -A $< | awk '$$1 ~ /^\.(text|data|bss)/ { s[$$1]+=$$2 } END { n=split(".text .data .bss", k, " "); for (i=1;i<=n;i++) printf "%-6s %d\n", k[i], s[k[i]] }'
	@echo "25 largest symbols:"
	@$(ARM)-nm --size-sort -S -C $< | tail -25 | tac

clean:
	rm -rf $(B)

-include $(foreach t,sim dev,$(patsubst %.o,%.d,$($(t)_OBJS)))
