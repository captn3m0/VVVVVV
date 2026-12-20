# VVVVVV on Playdate: TODO

Checked means implemented and passing its own tests; Integration and
Verification items are checked only when seen working under `playghost`.

## Surveys and groundwork

- [x] Survey the graphics seam (all drawing goes through ~20 wrappers in `Graphics.cpp`)
- [x] Survey input and the main loop (emscripten path is the model for a callback loop)
- [x] Survey audio (`Music.cpp` logic vs FAudio/stb_vorbis backend)
- [x] Survey the filesystem layer (PhysFS usage, save paths, asset readers)
- [x] Prove a C++ build for simulator and device (probe game, required link stubs)
- [x] Measure the desktop memory baseline (171 MB heap, 127 MB of it music; game logic ~1.5 MB)

## Foundations

- [x] Thin SDL3-name header in `shim/` (no SDL library; 47 game files pass syntax checks on both compilers)
- [x] Shared contract header `src/pd_port.h`
- [x] Headless harness `playghost/` (scripted input, PNG frame dumps, host file and sound APIs)
- [x] Harness heap tools: process-wide tracking, 0xAA poisoning, heap cap, lock/unlock events, frame timing
- [x] Asset tool `tools/build_assets.py`: music and effects to ADPCM, graphics, levels, lang
- [x] Asset tool: fonts merged into `graphics/`, loop-point file, launcher card and icon
- [x] `Makefile` (sim, device, assets, pdx, pdx-sim, run, check, test, test-arm, size; `ASSET_ARGS`, `B`) and `Source/pdxinfo`

## Platform modules

- [x] Audio backend on FilePlayer and SamplePlayer (`src/pd_music.h`, guards in `Music.cpp`)
- [x] Filesystem layer on `pd->file` with atomic saves (`src/FileSystemUtils_pd.cpp`)
- [x] Logging (`src/Vlogging_pd.c`; also writes `vvvvvv.log` in the data folder, flushed per line, on the device too)
- [x] Level list reads a 4 KB prefix per file instead of whole files (guard in `CustomLevels.cpp`)
- [x] Image loading to indexed and 1-bit textures, compact sprite surfaces (`src/pd_images.cpp`, guards in `GraphicsResources.cpp`)
- [x] Graphics core: 8-bit renderer, tone map and dither at present (`src/pd_gfx.c`); 8,914 cases match real SDL3 exactly, 0 failures
- [x] Entry point, frame driver, input mapping, `Screen` class, system menu items (written and syntax-checked on both compilers only; its first run is at integration)

## Integration

- [x] Add names the modules needed to the shim header (INDEX8 pixel format, texture blend-mode getter, present and vsync)
- [x] Reconcile buffer ownership between the image loader and the graphics core
- [x] Link the simulator binary
- [x] Link the device binary and record its size (text, data, bss)
- [x] Boot to the title screen under `playghost` (`make check`)

## Verification

- [x] Scripted playthrough under `playghost`: new game, first rooms, death and checkpoint, map, pause menu, quit to title (`tests/scripts/`; terminal not covered)
- [x] ASan and UBSan runs of the simulator build through `play.script`: no errors
- [x] Save, quit, relaunch, continue; also continue from the checkpoint save alone after an abrupt end
- [x] Terminals, teleporters, all four map tabs, saving from the SAVE tab
- [x] Every menu and option entered and toggled once (26 scripts in `tests/scripts/`, all clean under 0xAA poisoning)
- [x] The graphics options entry is blocked like the gamepad one (everything behind it is inert on this device)
- [x] Blocked menu entries are drawn in parentheses (grey is white on the 1-bit screen): one `VVV_PLAYDATE` guard in `Graphics::drawmenu`; desktop translation unit preprocesses byte-identical before and after; seen in `menus_pause` frames `p_graphics_blocked` and `p_gamepad_blocked`
- [x] "Text outline" sample line in accessibility options is readable in both states
- [x] Scripts `menus_main`, `menus_pause` and `access` rewritten: each shows the refused graphics entry (`graphics_blocked`, `p_graphics_blocked`) and the other frames match their names (frames read)
- [x] Banded tone table applied after capturing 47 scenes from every area (`tools/room_tour.py`, sheets under `build/review/tone/`): text backgrounds black, wall outlines solid, walls 25% and 50% patterns, sprites solid
- [x] Button-hint glyphs redrawn as white key caps with the letter cut out; legible at 8x8
- [x] Spikes and Laboratory walls are solid: 8x8 tiles that are only bright strokes on dark are classified as line art and drawn solid (three constants in `src/pd_tone.h`; debug pictures under `build/review/tone/lineart/`)
- [x] Side effect accepted: the ship's hull tiles classify as line art and draw as white with black stripes instead of a hatch
- [ ] Warp-zone scrolling background stripes do not show (cosmetic). Their two tones are gray 15 and about 30, the same range as text-box interiors, so no tone level can show them without dotting text backgrounds; it would need a separate rule for background draws
- [ ] Active and inactive checkpoints look the same (both solid white); no good 1-bit distinction found yet
- [x] Switch language: Japanese, Korean, Chinese, Arabic (right-to-left), Russian all render in menus and text boxes
- [x] Bundled player levels: all 17 listed, two played back to back, heap flat afterwards
- [x] Flip mode, time trial, intermission, no-death mode, secret lab, Super Gravitron
- [x] Slowdown options change the display refresh rate (29.4, 24.4, 18.2, 12.0 Hz); other accessibility options toggle
- [x] End of game: final sequence, credits, return to menu
- [x] Lock, unlock and low-power pause and resume audio in play, text boxes and menus; "respawn" menu item works
- [x] Sound: each area's music starts on entry and stops on exit; effects fire; samples load once
- [x] Fixed: a sprite sheet failing to load crashed instead of exiting with an error
- [x] Heap, before the later reductions below: steady 5.5 MB under `playghost` (3.66 MB of it textures); identical frames with 0xAA poisoning
- [x] Heap: no growth over a 6,800-frame mixed session; smallest cap with no refused allocation is 5.44 MB
- [x] Language-switch heap peak cut from 8.1 MB to 6.6 MB: the asset tool now stores the translated sprite sheets as palette PNGs (pixel-identical; 555 frames from all scripts unchanged)
- [x] Custom-level tile storage narrowed to 16 bits under a guard: zero-initialised statics down from 2.15 MB to 1.19 MB; all 17 bundled levels render identically
- [x] Per-level heap peaks measured for all 17 bundled levels: the peak scales with the level file (about 3.5 to 4.8 times its size above steady state). The largest, `a_new_dimension` (1.6 MB), peaked at 11.3 MB; the earlier 6.7 MB figure came from one of the smallest. The menu picture is not a cause (about 166 KB, briefly)
- [x] XML files are read straight into the XML library's buffer instead of being held twice (`fopencookie` over the Playdate file API, both C libraries; +4.7 KB of device code)
- [x] Render targets allocate planes on first write, and an alpha plane only once a non-opaque pixel is drawn: texture memory 3.64 MB down to 1.85 MB. Differential test against SDL3 still passes (13,107 cases); all 551 scenario frames byte-identical
- [x] Heap after both, 64-bit host: steady 3.8 MB at the title and 4.3 MB in play (was 5.5 MB); worst level peak 8.65 MB (was 11.3 MB)
- [x] Heap on a 32-bit host build, the closest available prediction for the device: steady 3.8 MB, worst level peak 7.27 MB (was 9.99 MB)
- [ ] Still possible: allocating custom-level tiles only when a player level loads would take another 1 MB off the statics (about 15 guarded lines)
- [ ] Running out of memory mid-game aborts rather than exiting cleanly (an allocation failure inside the XML library)
- [ ] Room coverage is thin: about 8 distinct rooms played; other areas are being captured by the tone work
- [x] Real Playdate Simulator run of `newgame.script` via `autotest.txt`: boots, reaches the second room, 10 frames captured, log has no warnings or errors
- [x] Simulator: static screens (language menu, title, main menu, preloader) are pixel-identical to the headless harness
- [x] Simulator: directory listing covers the bundle (all nine fonts and every language were found there)
- [x] Simulator: saves are written through the temp-file-and-rename path (`qsave.vvv`, `settings.vvv`, `unlock.vvv` present and well-formed)
- [x] Simulator: music plays correctly, confirmed by ear by the owner (that bundle was the 44.1 kHz stereo encoding)
- [x] Simulator reset hung after "Loading C API Library" (reported by the owner): two statics in `pd_music.h` were GNU unique symbols, so glibc kept `pdex.so` loaded across the Simulator's `dlclose` and `dlopen` and the game came back already exited. Built with `-fno-gnu-unique`; `tests/reload/run.sh` fails on a library built the old way and passes now. Not yet re-checked in the real Simulator
- [ ] Simulator: listen again once the 22.05 kHz mono default is in, since that is a different encoding
- [ ] Simulator: confirm file-player pause/resume keeps position and loop ranges behave (needs a logged check)
- [x] Simulator runner leaves the data folder's saves exactly as found; the test's own saves go to the run's output directory
- [x] Final bundle run in the real Simulator with a silent audio driver (`SDL_AUDIODRIVER=dummy`): boots, all fonts load, saves written, no warnings or errors, final look confirmed in the frames
- [x] The in-game test hook no longer drifts when frames arrive late: frame skipping is off while a script runs; the game logs `Playdate: N frames, M ran two steps` at pause and terminate
- [x] The first-run language menu "closing by itself" in the Simulator was the in-game runner, not the OS: it ran script commands before the frame, so a `shot` captured the frame after the `press` that follows it (and two `shot`s in a row lost the first). The runner now works between frames like playghost, a wait of N costs N frames, and `autotest_shots` plays a seeded `autotest.txt` under playghost and compares each capture with playghost's frame (`sameshot`)
- [ ] Test on real hardware (needs a Playdate; cannot be done in this session)

## Device readiness

- [x] Owner's Playdate, OS 3.1.2, 2026-12-19, start-up crash: the OS kills a game whose single update call lasts about 6 seconds (undefined-instruction trap in the OS kernel, pc 0x240210a6, at 6.0 s on the log clock in every run, wherever the game was). Start-up took 6.4 s in one call (fonts 3.9 s, images 1.35 s, 28 sounds 0.47 s, language list 0.4 s). Ruled out on the way: audio, memory limits, heap overruns, `pd->system->delay` as a way to buy time. Fix: the game runs as a coroutine (`pd_main.cpp`) and `PD_Breathe()` in the file and sound loaders hands the update back after 200 ms; on the device start-up then spans 22 to 26 updates and the game reaches the language menu and keeps running
- [x] Device facts measured 2026-12-19 (`bench` and `probe` test words): the OS stack has about 9 KB left below the update callback (0xA5 fill ends there; other task stacks follow), so the game needs its own stack (17.9 KB peak in start-up, 10.3 KB in play); an attempt to run on the OS stack overran it at the first frame. Heap memory is external RAM: 38 MB/s fill, 36 MB/s cold read, 11.5 MB/s copy, whatever the store width; the OS stack is internal RAM at about 500 MB/s. Call-heavy code is 8.5 times slower on the game stack than on the OS stack
- [x] Renderer savings driven by those numbers, all frame-exact against 557 reference frames and the SDL3 differential test: the window is never cleared or copied into (it shows the final layer; present keeps a hash per row instead of the previous frame); full-cover opaque fills and copies make a layer opaque again; an opaque clear is deferred and only the part a following copy does not cover is written; a full copy between equal-sized layers swaps buffers and copies back only rows that are then overwritten. Bytes written per plain-room frame went from about 550 KB to about 100 KB
- [ ] Device timing: first room 13 frames a second before the window and present changes, 24 after (40 ms: render 33, present 3.5, logic 3). Not yet timed on the device: opaque tracking, the buffer swap, deferred clears; cutscenes (55 to 70 ms render before opaque tracking), menus (logic 25 ms a step from the scrolling background before the swap), the Tower
- [x] Deferred fonts: the asset tool writes `NAME.mini.png` and `.fontmeta` for each font over 32 KB (ASCII, the language names and menu brackets: about 100 of 7,000 to 20,000 glyphs); `Font.cpp` loads that stand-in and swaps in the whole font on the first glyph it lacks. Start-up work on ARM under QEMU fell from 9.1 to 2.5 million ticks; on the device the four fonts took 8 of 12 seconds. Frame-exact against the 557 reference frames, including the language scenarios. Not yet timed on the device
- [x] Asset tool also stores PNG data uncompressed where a file grows at most threefold (the big fonts), since inflating is slow on the device
- [x] Second device pass, 2026-12-19. Facts: the game runs unprivileged, so the caches and MPU cannot be changed; reads of external RAM are cached (a hot 4 KB reads as fast as the stack) but every write goes out at 26 ns a byte, so the game's own stack costs 0.5 us a call; the OS stack has 10,084 bytes below the update callback. Changes, each frame-exact (25,698 TAS frames hashed against the previous renderer, 557 scenario frames, a `PD_GFX_VERIFY` self-check): gameplay frames run on the OS stack (frames that start in a menu or with a language change pending do not; `Game::createmenu` and `font::bidi_transform`, 8 KB of stack each by `-fstack-usage`, and deferred font loads hop to the game stack; a frame over 6 KB sends later frames back; under QEMU every scenario stays below 3.7 KB); the tile layer drawn over a cleared layer is kept, and only rectangles drawn on are restored and recomposited; present reads only the span of a row that was drawn on, and dithers with `usub8`/`sel`; two buffer swaps may be pending at once and a cleared borrower hands its buffer back; fully opaque tiles skip the destination read. First 2,000 TAS frames: 25.2 -> 12.8 ms a frame (19.2 with the `slowframe` test word); plain room 8.4 ms; title 19.7 ms; Tower 53 -> 40 ms. Options has an fps counter entry (`fps.off` in the data folder)
- [x] TAS playback (`src/pd_tas.cpp`, `tools/tas_convert.py`, `tools/tas_run.sh`): TASVideos movie 4881M (Elomavi, 20 trinkets, libTAS, VVVVVV 2.3.6) replays in sync for all 23,682 frames on native and on ARM under QEMU, checked against the publication video frame by frame at 15 points and on 592 room changes. Needed: a settings seed without the first-boot language menu, the Gravitron seed clock of 2.3.6 (999 + 34 a frame), and a port bug fix: sprite hit-testing counted transparent pixels with a red value as solid (7,481 in `sprites.png`), unlike desktop. Local playback takes 3.5 s. `tools/tas_device.sh` runs it on a Playdate and reports the time: on 2026-12-20 the first 22,850 frames took 871 s and stayed in sync, reaching the same Game Complete screen (12:33.63, 950 flips) pixel for pixel
- [x] 2026-12-19, asked by the owner: settings that mean nothing on a Playdate are hidden (game pad, toggle fps, interact button, unfocus pause, unfocus audio pause, level editor); they keep their index in the menu and are skipped when drawing and moving the cursor, so no handler changed. The scrolling menu and Tower background was two shades below the first dither step and invisible: its lighter shade is raised at asset build (`brighten_tower_background`, 2 of 16 dots). The launcher card is `art/card.png` (`tools/make_card.py`, credits in `art/CREDITS.txt`). The title's Vs keep the game's own shape: measured against the official Linux build, logo and prompt have the same proportions (3.43)
- [x] Launcher art from `tools/make_card.py` into `art/`: the card, a highlighted-card animation (`card-highlighted/`, 18 frames: the name goes letter by letter, then the Captain flips to the bottom edge and back) and a one-V `icon.png`. Not seen in the launcher yet; its frame rate there is assumed to be 20 a second. There is no `launchImage.png`
- [x] Landing page on the `gh-pages` branch (a worktree at `.pages`): Blades CSS and a carousel of frames captured on a Playdate during the 20-trinket TAS (`tools/shots.script`, `tools/shots_png.py`; its `README.md` says how). It replaced the in-browser bundle builder in `web/`: the build now fetches the Make and Play `data.zip`, and `License exceptions.md` lets this port distribute it
- [x] Smaller binary, 2026-12-19: code 2.09 -> 1.82 MB, `pdex.bin` 683 -> 526 KB. The level editor is a stub (`src/Editor_pd.cpp`, 66 KB saved); the one `std::ostringstream` in `UtilityClass::String` linked 124 KB of locale code and is `SDL_snprintf` here; our own terminate handler drops the library's 18 KB demangler. What is left is 62% built-in level tables. `make release` writes the bundle with game data as a zip under `$(B)/release` for a hand-made release; generated files that carry the binary or game-derived art are in `.gitignore`. Not done: allocating the 0.99 MB custom-level store only when a player level is loaded
- [ ] Speed, next (all measured with `tools/device_bench.sh`, guided by `COST=1 qemu/run.sh`): the Tower takes 40 ms a frame (24 fps): 1,221 tile blits cost about 20 ms because each tile row is its own write to external RAM (0.56 us against 0.21 back to back), so compose a band of tiles in a stack buffer and write whole rows; its background still copies 77 KB a frame and 113 KB more while scrolling (a ring-buffer scroll would remove the second). Screen shake clears a layer to transparent and copies the screen twice, 45-60 ms a frame. A room change is one frame of about 40 ms. The cost model is within 15% on ordinary frames but low on tile-heavy ones (Tower: 26 ms modelled); placing hot functions together showed no gain on the device
- [x] Device tooling: `tools/device.sh` (eject, run over serial with a stamped console capture, back to disk mode), `tools/test_bundle.sh` and `pdtest.txt` (one line per launch: `idle N`, `noaudio`, `lazyaudio`, `trace`, `yieldall`, `nocoro`, `nativestack`, `probe`), per-launch logs with millisecond stamps. After a crash or hang the device needs a button press or reset
- [x] Device binary links: 2.05 MB code and read-only data, 30 KB `.data` and 1.19 MB zero-initialised `.bss` (`make size`)
- [x] Estimated worst-case device footprint about 10.6 MB of 16 MB: 2.07 MB code and constants, 1.22 MB statics, and the 7.27 MB heap peak of the largest bundled level on a 32-bit host build. In ordinary play it is about 7.6 MB. Estimates, not measured on a device; allocator overhead and fragmentation there are unknown
- [x] Audit for device-only hazards (static analysis of the ARM build): no dynamic stack use; play peaks near 11 KB of stack and menus near 17 KB (26 KB with right-to-left text) against the SDK's 61.8 KB figure; double-precision math is a few calls per entity per step, negligible
- [x] Audit: the only path that could overflow the stack is the level editor's flood fill, and the editor is unreachable on this platform
- [x] Renderer start-up allocations are checked and fail with a clear error
- [ ] Audit follow-up, low risk: the Makefile omits `-fno-strict-aliasing` (desktop builds without it too)
- [x] The Cranked emulator was tried and dropped: it runs the ARM C++ start-up but cannot decode the game's PNGs (different failures on each run, while the same object code decodes correctly under QEMU), so it is not used; QEMU (below) replaces it
- [x] Device-only bug fixed: newlib's `calloc` assumes its own allocator's block header, but malloc is routed to the Playdate OS allocator. Reproduced under QEMU as a bus fault in the first allocation of the renderer, and again through float formatting in `snprintf`. `calloc` is now defined in `src/pd_syscalls.c` (device builds only); the linker map shows newlib's version is gone. Two related entry points nothing uses now stop with an error instead of corrupting the heap
- [x] The device object code runs the whole game under QEMU's Cortex-M7 (`qemu/`: the normal device objects linked with a bare-metal harness, device-style 0xAA heap, 61.8 KB guarded stack). All 42 scenario scripts pass
- [x] ARM versus native frames: 546 of 557 identical in the standard run, 6,877 of 6,917 with a frame every 10. The differences are all in two scenarios showing the Laboratory background, whose random shapes depend on argument evaluation order that the two compilers choose differently in upstream code; with that order pinned in a scratch copy, both match
- [x] Memory on real 32-bit ARM code: 3.55 MB live at the title, 3.86 MB in play, 6.86 MB peak loading the largest bundled level; about 0.4 MB of sound samples is on top of these on a device
- [x] Stack high-water mark: 9 to 18 KB of 61.8 KB across all scenarios
- [x] Speed, from instruction counts (a frame budget of 34 ms is 6.1 million cycles at 180 MHz): plain room 1.32 million instructions, title 1.03, map 1.89, text-heavy list 1.93, Tower 2.81 median and 4.30 at the 95th percentile. Only the Tower can exceed the budget, and only if the device averages more than about 1.4 cycles per instruction. Start-up is about 2 to 5 seconds behind the loading screen
- [x] Per-frame cost reduced in `src/pd_gfx.c`: texture property names are matched by pointer before any string comparison, and only rows that changed since the last frame are converted to 1 bit. Instructions per frame, before to after (millions): title 1.03 to 0.58, plain room 1.32 to 0.89, map 1.89 to 1.41, Tower 2.81 to 2.16 typical and 4.30 to 3.93 in its heaviest frames; the text-heavy list is unchanged at 1.93. All ARM and native frames byte-identical to before
- [ ] The Tower's heaviest frames (3.93 million instructions) fit in 34 ms only if the device averages about 1.5 cycles per instruction or better; above that the frame-skip logic drops a render to keep game speed. Half of a Tower frame is the per-pixel tile loop; no cheap gain left there was found
- [x] Cranked-only build option removed (`EMU`, `NOCJK`, `HEAPLOG`, the manifest code in `FileSystemUtils_pd.cpp`, `tests/emu_*`, `tools/cranked_smoke.sh`); no reference to them is left under `playdate/` outside `build/`, and `make -n pdx` shows none
- [x] `make test-arm` builds the QEMU image and runs `qemu/all.sh` for the build directory: fails on any ARM or native failure, on missing frames, and on any differing frame outside `menus_main` and `modes_lab` (stated in its output); says so and exits without running if `qemu-system-arm` is missing. `B=build/final`: 42 of 42 scenarios pass, 557 frames compared, 546 identical, 11 differing, all in those two
- [x] From-scratch check: `make pdx B=build/final` (47 s with -j8), then `make test`, `make test-arm` and `make size` on that directory all pass; the default build directory brought up to date has the 22.05 kHz mono music (27 MB) and the full bundle
- [x] Real-Simulator runner `tools/sim_autotest.sh` (verified against a stand-in game; restores saves and Simulator settings)
- [x] `make run` picks the first SDK with a writable `Disk/Data` (`tools/pick_sdk.sh`, shared with the runner) and prints it; selection checked by printing, the Simulator was not launched
- [x] Memory reductions costed but not applied: narrowing custom-level tiles to 16 bits saves 0.96 MB (one guarded line); allocating them only when a player level loads saves 1.95 MB (about 15 lines)

## Crank and system menu (decided by the owner)

Checked items were seen working under `playghost` (`src/pd_crank.cpp`, `src/pd_sysmenu.cpp`, 15 `crank_*` scripts).

- [x] Crank position sets gravity in play: crossing into the upper half falls up, the lower half falls down, with 15 degrees of hysteresis; no flip if gravity already matches; inverted in flip mode; A and crank do not fight
- [x] Crank steps through menus, map tabs and the teleporter list (45 degrees per step); cranking forward speeds up the credits
- [x] Docked crank does nothing; undocking never causes a flip
- [x] System menu third item: "language", cycling all 25; applied on the frame after the menu closes; open text boxes are re-translated in place
- [x] Language labels use the native name when it is plain ASCII, otherwise the language code
- [x] System menu picture: the map centred on the current room during play (fog for unexplored rooms, translated room name), a controls card elsewhere
- [x] Menu picture: stray marks beside tall-font room names fixed; fog drawn as a sparse pattern so the marker and explored rooms stand out
- [x] The two new files build for the device (3.9 KB of code); all 42 scripts in `tests/run_all.sh` pass under 0xAA poisoning (`make test`)
- [ ] Needs the real Simulator or device: how the OS draws 25 option labels; the controls card in the real system font; real crank noise

## Wrap-up

- [x] Licence texts for the game, fonts and bundled libraries inside the bundle (`licenses/`, checked at build time)
- [x] Launcher metadata marks the build as an unofficial port
- [x] `README.md`: build steps, controls, what differs from desktop, tests, memory and speed estimates
- [x] Left out: level editor, level zips, Ogg music and sounds from custom levels, screenshots, CRT filter (`README.md`, "Left out or inert")

## Decisions made so far

- No SDL. Game logic compiles unmodified; platform files are replaced or carry small `VVV_PLAYDATE` guards.
- Render at 320x240 into 8-bit gray, centred on the 400x240 LCD with black borders, dithered at present.
- Brightness comes mostly from the strongest colour channel, so saturated sprites stay solid.
- Sprites and text are snapped to black or white; only tiles and fills are dithered.
- A is flip and confirm. B is map/interact in play and back in menus. The system menu has "pause menu" and "respawn".
- Music default is 22.05 kHz mono ADPCM, 27 MB, as requested in this file (was 44.1 kHz stereo, 105 MB). The whole bundle is now 47 MB.
- Checkpoint saving is on by default, as on the mobile builds.
