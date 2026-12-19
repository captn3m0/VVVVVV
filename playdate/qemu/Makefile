# Links the game's device objects with a bare-metal Playdate-OS stand-in and runs it under QEMU
PD    := ..
B     ?= build
SDK   ?= $(PLAYDATE_SDK_PATH)
ARM   ?= arm-none-eabi
QEMU  ?= qemu-system-arm
OUT   := $(PD)/$(B)/qemu
HP    := $(PD)/playghost
LP    := $(PD)/../third_party/lodepng

MFLAGS := -mthumb -mcpu=cortex-m7 -mfloat-abi=hard -mfpu=fpv5-sp-d16
CFLAGS := $(MFLAGS) -O2 -g -std=gnu11 -Wall -Wno-unused-parameter -Wno-array-bounds -ffunction-sections -fdata-sections \
	-D_GNU_SOURCE -DTARGET_PLAYDATE=1 -DTARGET_EXTENSION=1 -DLODEPNG_NO_COMPILE_ALLOCATORS -DLODEPNG_NO_COMPILE_DISK \
	-I$(SDK)/C_API -I$(HP) -I$(LP) -Iharness
COMPAT := -include harness/compat.h -Wno-incompatible-pointer-types -Wno-unused-value -Wno-array-bounds

HARNESS_OBJS := $(addprefix $(OUT)/h_,start.o heap.o files.o os.o)
PLAYGHOST_OBJS := $(addprefix $(OUT)/p_,api.o sys.o gfx.o sound.o script.o)
# exactly the objects of the device link: a wildcard would also pick up objects left over from sources no longer built
GAME_OBJS    = $(addprefix $(PD)/,$(shell cat $(PD)/$(B)/dev/objects.list))
IMAGE  := $(OUT)/vvv.elf
MAP    := $(OUT)/vvv.map

.PHONY: all device image rand cost clean
all: image

cost: | $(OUT)
	gcc -shared -fPIC -O2 -Wall $$(pkg-config --cflags glib-2.0) -o $(OUT)/pdcost.so tools/pdcost.c

device:
	$(MAKE) -C $(PD) device B=$(B)

$(OUT):
	mkdir -p $@

$(OUT)/h_%.o: harness/%.c harness/semi.h harness/compat.h | $(OUT)
	$(ARM)-gcc $(CFLAGS) -c -o $@ $<

$(OUT)/p_%.o: $(HP)/%.c $(HP)/playghost.h harness/compat.h | $(OUT)
	$(ARM)-gcc $(CFLAGS) $(COMPAT) $(EXTRA_$*) -c -o $@ $<

EXTRA_script := -Dhp_gfx_write_png=hq_png_alt
EXTRA_sys    := -Dhp_bitmap_write_png=hq_bmp_png_alt

image: device $(HARNESS_OBJS) $(PLAYGHOST_OBJS)
	$(ARM)-g++ -nostartfiles $(MFLAGS) -Tharness/qemu.ld -Wl,--defsym=__exidx_start=0,--defsym=__exidx_end=0 \
		-Wl,-Map=$(MAP),--cref,--gc-sections,--no-warn-mismatch,--no-warn-rwx-segments \
		$(HARNESS_OBJS) $(PLAYGHOST_OBJS) $(GAME_OBJS) -lm -o $(IMAGE)
	@$(ARM)-size $(IMAGE)

clean:
	rm -rf $(OUT)

rand: | $(OUT)
	gcc -shared -fPIC -O2 -o $(OUT)/newlib_rand.so tools/newlib_rand.c
