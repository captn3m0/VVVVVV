# hostpd

Headless host harness for Playdate simulator builds. It `dlopen()`s `<pdx>/pdex.so`,
calls `eventHandler(kEventInit)`, then runs the update callback once per frame with
scripted input and writes frames as 8-bit grayscale PNG (400x240 times `--scale`).
No Playdate Simulator GUI is involved.

## Build

    make          # builds ./hostpd (needs gcc, the SDK at /opt/playdate-sdk, third_party/lodepng)
    make test     # builds tests/testgame.c as a pdex.so and runs it with tests/testgame.script
    make gen      # regenerates stubs_gen.h from the SDK headers (uv run python gen_stubs.py)

`stubs_gen.h` is checked in. lodepng.cpp is copied to `build/lodepng.c` and built as C;
the submodule is not touched. Override `SDK=` or `LODEPNG=` on the make line if needed.

## Use

    hostpd --pdx DIR [--data DIR] [--frames N] [--script FILE] [--shots DIR]
           [--shot-every K] [--scale S] [--realtime] [--quiet-sound]
           [--heap-stats] [--heap-log K] [--poison] [--heap-limit BYTES] [--frame-times]

- `--pdx DIR`: bundle directory containing `pdex.so` (read-only game files). Build the
  game as a shared object with `-DTARGET_SIMULATOR=1 -DTARGET_EXTENSION=1`, put it in
  the pdx next to the assets (run `pdc` on a folder that contains the `.so`).
- `--data DIR`: read-write data directory, created if missing (default `./hostpd-data`).
- `--frames N`: run exactly N frames. Without it the run lasts until the script ends,
  or 60 frames if there is no script.
- `--shots DIR`: PNG directory (default `./shots`). `--shot-every K` writes
  `frame_NNNNN.png` after every K-th frame. PNGs show the display buffer (what the
  device would show), with `setInverted` applied.
- `--realtime`: real clock, paced to the refresh rate. The default is a virtual clock
  that advances `1000/refreshRate` ms per frame, so runs are fast and deterministic.

Exit status: 0 ok, 2 bad usage or load failure, 3 the game called `system->error`,
4 a script command failed (unknown menu item, PNG write), 128+N on a fatal signal
(a backtrace and the frame number are printed to stderr).

## Heap tools

`heap.c` defines malloc, calloc, realloc, free, memalign, aligned_alloc, posix_memalign,
valloc, pvalloc and reallocarray in the executable (it is linked `-rdynamic`), so the
game's `new`, libstdc++ and libc internals such as strdup all go through it. Counting uses
`malloc_usable_size`. A baseline is taken just before `kEventInit`; everything is reported
relative to it (hostpd's own later allocations are small; PNG writing is excluded).

- `--heap-stats`: at exit, baseline, peak (and its frame), final live bytes/blocks, and a
  histogram of the change in live blocks per power-of-two size class.
- `--heap-log K`: `[heap] frame N live=... blocks=...` every K frames.
- `--poison`: new blocks are filled with 0xAA (calloc stays zero; realloc fills only the
  bytes past the old usable size), freed blocks with 0xDD. Applies to `system->realloc`.
- `--heap-limit N`: allocations that would take live bytes over baseline past N (suffix K
  or M) return NULL; the first refusal prints the request size and frame.
- `--frame-times`: host wall time inside each update: min, median, p95, max, 5 slowest.
  Not a device prediction.

Not tracked: direct mmap/brk, TLS and loader memory, static data, and anything calling
`__libc_malloc` directly. Tracking costs about 2 to 4 times a bare malloc/free pair
(roughly 44 ns versus 10 ns), more with `--poison`.

## Script

One command per line, `#` starts a comment. Buttons: `left right up down a b`.

    wait N            run N frames
    press BTN [N]     hold BTN N frames (default 2), release for 1 frame, continue
    down BTN          hold until `up BTN`
    up BTN
    shot NAME         write the displayed frame to <shots>/NAME.png
    menu "Title" [V]  pause event, toggle/cycle the item (or set it to V), callback, resume event
    sameshot NAME     fail unless the displayed frame equals the game's own capture <data>/shots/NAME.pbm (see `autotest_shots`)
    menuimage NAME    pause event, save the registered system menu image to <shots>/NAME.png and print its offset, resume event
    crank DEG         set the crank angle (undocks); `crankby DEG` is relative; `dock`
    log TEXT          print "[script] TEXT"
    heap LABEL        print current heap figures with LABEL
    lock | unlock | lowpower   deliver kEventLock / kEventUnlock / kEventLowPower
    quit

Commands before a `wait`/`press` take effect on the next frame. `shot` captures the
state after the frames already run.

## What is real

- system: realloc, formatString, vaFormatString, parseString, logToConsole (`[log]`),
  error, language, time (virtual or real), elapsed time, epoch conversion, update
  callback, buttons (current/pushed/released, button callback), crank (docked by
  default), the three menu item kinds (max 3, as on device), battery, delay,
  exitToLauncher/restartGame (clean exit after the frame), getSystemInfo.
- display: sizes (scale-aware), refresh rate (drives the clock), the rest recorded only.
- graphics: getFrame, getDisplayFrame, markUpdatedRows (inclusive), display, clear,
  fillRect, drawRect, setPixel with solid colours and 8x8 patterns, setDrawOffset,
  clip rects, setDrawMode (recorded). Rows written through getFrame but never marked
  produce a warning, since the device would not show them. loadFont/loadBitmap/
  loadBitmapTable fail with NULL and `*outerr` set.
- file: all of it over the host filesystem. `kFileRead` reads the pdx, `kFileReadData`
  the data dir, both ORed: data first. Writes always go to the data dir. `..` components
  and symlinks leaving the roots are refused. Leading `/` means the root. listfiles
  and stat see data then pdx; mkdir/unlink/rename touch the data dir only.
- sound: fileplayer, sampleplayer, sample, channel (partial), getCurrentTime,
  getHeadphoneState, getDefaultChannel, source. State is tracked and each call logs
  `[snd] ...`. Names resolve as given, `.pda`, `.wav`, `.mp3` in the pdx; a missing file
  gives 0/NULL and a `sound->getError()` string. Offsets advance with the clock; loops,
  finish and loop callbacks and `fadeVolume` run. No audio is produced.
- everything else (all other struct members, including sprite, lua, json, network,
  synth, effects) is a stub that prints `hostpd: unimplemented <struct>-><name>` once
  and returns 0.

## Known gaps

Bitmaps are real only as 1-bit pixel buffers (newBitmap, freeBitmap, getBitmapData, clearBitmap, setMenuImage); drawText into a pushed bitmap draws placeholder glyphs (6 px per character), nothing else draws into bitmaps. No font, line, polygon or sprite drawing. No audio synthesis. Display
scale, offset, flip and mosaic are not applied to PNGs. Only `kEventInit`,
`kEventPause`, `kEventResume`, `kEventLock`, `kEventUnlock`, `kEventLowPower` and `kEventTerminate`
are delivered. Single-threaded.
