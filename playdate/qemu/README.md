# qemu: the Playdate device code under QEMU's Cortex-M7

Links the game's normal device object files (`make -C .. device`, same flags, the SDK's
`setup.c` object included) with a bare-metal stand-in for the Playdate OS and runs them in
`qemu-system-arm -machine mps2-an500` with no display. There is no Playdate hardware or
working Playdate emulator for this game, so this is the only way the ARM code runs.

## Run

    make -C qemu image             # device objects (via ../Makefile) + harness -> build/qemu/vvv.elf
    make pdx-sim                      # once: assets (bundle) and the native build for comparison
    qemu/run.sh newgame                   # one scenario: build/qemu/run/newgame/{log.txt,shots/,data/}
    qemu/all.sh                           # every tests/scripts scenario on ARM and native, pixel-compared
    qemu/minheap.sh 6291456 8388608       # smallest heap size at which everything still passes
    ICOUNT=1 PERF=1 qemu/run.sh spd_tower # instructions per frame ([perf] lines), see tools/perf.py
    PROF=25 qemu/run.sh spd_tower --prof-from 283 --prof-to 430   # PC samples, see tools/prof.py

`run.sh` env: `B`, `W` (output), `SEED`, `HEAP` (bytes, default 12 MiB), `SCRIPT`, `FROM`
(reuse another run's data dir), `ICOUNT=1` (`-icount shift=0`: 1 instruction = 1 ns of
virtual time), `PERF`, `PROF`. Extra arguments go to the harness: `--shot-every K`,
`--frames N`, `--trace-time`, `--heapcheck` (walk both heaps on every call),
`--selftest stack|foreign-free|double-free|write-after-free`. Tick counts are exact and
repeatable only with `ICOUNT=1`; everything else is repeatable either way.
`scripts/` and `seeds/` hold scenarios of ours (`mem_*`, `spd_*`); the others are `../tests`.

## What the harness provides

- Memory: code and constants in SSRAM1 (0, 4 MiB), statics, stack and guard in SSRAM23
  (0x20000000, 4 MiB), heap in the 16 MiB RAM at 0x60000000. `harness/qemu.ld`.
- Start-up as the device loader does: zero statics, enable the FPU, call `eventHandlerShim`
  with the init event, then the update callback once per frame. The game runs its own
  C++ constructors.
- API: `../playghost` api.c, sys.c, gfx.c, sound.c and script.c compiled for ARM with
  `harness/compat.h` (printf, files and allocation redirected). New here: the heap
  (`heap.c`), the file layer (`files.c`: semihosting, bundle-then-data rules, directory
  listing from `listing.txt` made by `tools/mklist.py` plus what the run creates) and the loop.
- Heap: own allocator, 16-byte header with a guard word right before each block (a foreign
  header assumption, double free, or a write to freed memory stops the run), 0xAA on new
  blocks, 0xDD on freed ones, live/peak bytes, peak frame. Harness-side allocations (PNG
  output, sound sample stand-ins, script) use a separate 3 MiB arena, not counted.
- Stack: 61800 bytes painted with a pattern, 8 KiB MPU no-access guard below it, high-water
  mark at exit. Harness stdio and PNG writing run on a separate stack so they are not counted.
- Virtual clock as in playghost; semihosting for logs, files and frames (PNG via lodepng).

## What it proves and does not

It proves the ARM code (32-bit, newlib, Cortex-M7 instruction set with the FPU) decodes,
runs and draws what the native build does, and gives exact instruction counts, heap and
stack figures. It does not model the real OS, its allocator or fragmentation, caches,
flash/RAM wait states, the LCD, audio, the crank, unaligned-access faults, or timing:
cycle figures are instruction counts times an assumed cycles per instruction.
Native comparison needs `LD_PRELOAD=build/qemu/newlib_rand.so` (newlib's `rand`).
