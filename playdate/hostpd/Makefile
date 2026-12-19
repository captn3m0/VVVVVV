SDK ?= /opt/playdate-sdk
LODEPNG ?= ../../third_party/lodepng
CC ?= gcc
CFLAGS ?= -O2 -g
CFLAGS += -std=gnu11 -Wall -Wextra -Wno-unused-parameter -DTARGET_EXTENSION=1 -I$(SDK)/C_API -I$(LODEPNG) -I.
LDFLAGS += -rdynamic
LDLIBS += -ldl -lm

SRC = main.c script.c sys.c file.c gfx.c sound.c api.c heap.c
OBJ = $(SRC:%.c=build/%.o) build/lodepng.o

all: hostpd

hostpd: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

build/%.o: %.c hostpd.h stubs_gen.h | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/heap.o: CFLAGS += -fno-builtin

# lodepng.cpp is plain C-compatible code; compile a copy named .c
build/lodepng.c: $(LODEPNG)/lodepng.cpp | build
	cp $< $@

build/lodepng.o: build/lodepng.c
	$(CC) -O2 -std=gnu11 -w -I$(LODEPNG) -c -o $@ $<

build:
	mkdir -p build

# regenerates stubs_gen.h from the SDK headers; the result is checked in
gen:
	uv run python gen_stubs.py $(SDK) stubs_gen.h

# builds tests/testgame.c as a simulator pdex.so and runs it under hostpd
test: hostpd
	mkdir -p build/testgame/assets build/testgame/music
	cp tests/hello.txt build/testgame/
	uv run python tests/mkwav.py build/testgame
	$(CC) -shared -fPIC -g -DTARGET_SIMULATOR=1 -DTARGET_EXTENSION=1 -I$(SDK)/C_API tests/testgame.c -o build/testgame/pdex.so -lm
	rm -rf build/testdata
	./hostpd --pdx build/testgame --data build/testdata --script tests/testgame.script --shots build/shots
	mkdir -p build/heapgame
	g++ -shared -fPIC -g -DTARGET_SIMULATOR=1 -DTARGET_EXTENSION=1 -I$(SDK)/C_API tests/heapgame.cpp -o build/heapgame/pdex.so
	./hostpd --pdx build/heapgame --data build/testdata --script tests/heapgame.script --poison --heap-stats --heap-log 10 --frame-times --heap-limit 2M > build/heap.out 2>&1; test $$? -eq 0
	cat build/heap.out
	grep -q 'malloc byte.*byte\[63\]=0xaa' build/heap.out && grep -q 'new byte.*byte\[63\]=0xaa' build/heap.out && grep -q 'big alloc: NULL' build/heap.out

clean:
	rm -rf build hostpd

.PHONY: all gen clean test
