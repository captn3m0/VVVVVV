# VVVVVV for Playdate

An unofficial port of VVVVVV to the Playdate, built from this repository's
source with no SDL library and the Make and Play edition's `data.zip`. Both
the simulator and device binaries build. The game has been run in the
Playdate Simulator and a headless harness, and the device object code has
been run under QEMU (see "For developers"). On a physical Playdate (OS
3.1.2) it runs, at 24 frames a second in a plain room when last timed.

## What you need

- The Playdate SDK, with `PLAYDATE_SDK_PATH` set to its directory (or pass
  `SDK=` to make). Developed against SDK 3.1.2 (`VERSION.txt` in the SDK).
- For the device build, the ARM toolchain (`arm-none-eabi-g++` in `PATH`).
  Without it, `make pdx-sim` builds a simulator-only bundle.
- `uv` (runs `tools/build_assets.py`), `ffmpeg` and `ffprobe`, `gcc`/`g++`.
- `curl`: make downloads the free Make and Play `data.zip`, the one the Haiku
  port packages, to `makeandplay/data.zip` and checks its SHA-256 (not
  committed); `DATA_ZIP=/path/to/data.zip` uses your own copy. `make release`
  zips the bundle, data included: `License exceptions.md` lets a
  non-commercial port to a platform with no official build do that.

## Building and running

Run from `playdate/`. The output is `build/VVVVVV.pdx`; `B=<dir>` picks
another build directory (every script below follows it).

```sh
make pdx-sim    # simulator binary only
make pdx        # simulator and device binaries (default target)
make run        # pdx-sim, then PlaydateSimulator on the bundle
make test       # every native test below, stopping at the first failure
make test-arm   # the device code under QEMU (needs qemu-system-arm)
```

Other targets: `data` (download it), `assets` (convert `data.zip` into `build/assets`), `sim`,
`device`, `check`, `size`, `clean`, `release`; `make Q=` shows commands. The landing page is on the `gh-pages` branch.

`make run` prints the SDK it chose and starts that Simulator. It takes the
first of `SIM_SDK`, `$PLAYDATE_SDK_PATH`, `/opt/playdate-sdk` and
`~/.local/share/playdate-sdk` with an executable Simulator and a writable
`Disk/Data` (`tools/pick_sdk.sh`); a root-owned one would make saves fail.
Game files go in `Disk/Data/in.captnemo.vvvvvv`.

Music is IMA ADPCM. The default is 22.05 kHz mono: about 27 MB of music
and a 47 MB bundle (`du` on `build/VVVVVV.pdx`). 44.1 kHz stereo measured
106 MB and 125 MB. `ASSET_ARGS` passes options to `tools/build_assets.py`
(`--help` lists them); changing it rebuilds the assets:

```sh
make pdx ASSET_ARGS="--music-channels 2 --music-rate 44100"
```

For a device, the SDK's "Inside Playdate" documentation says: attach the
Playdate by USB, unlock it, run the game in the Simulator, and choose Upload
Game to Device from the Device menu. Sideloaded games need `buildNumber` in
`pdxinfo`; this one has it. No other route is described here, and none has
been tried on hardware.

## Controls

| Input | In play | In menus, map, teleporters |
|---|---|---|
| D-pad | Move left and right | Move through options |
| A | Flip | Confirm |
| B | Map or interact (Enter key) | Back (Esc key) |
| Crank | Angle sets gravity | 45 degrees steps one entry |
| System menu: pause menu | Same as Esc | Same |
| System menu: respawn | Same as R | Same |
| System menu: language | Choose from 25 languages | Same |

- B is decided when pressed: back on the title screen and on the map
  screen's confirmation and pause pages (menu pages 9 to 11 and 30 up),
  else the Enter key.
- Crank in play: the upper half of its circle falls up, the lower half
  down, with 15 degrees of hysteresis. Nothing happens if gravity already
  matches, a cutscene script is running, or the crank is docked. Flip mode
  inverts it.
- Crank elsewhere steps up and down in menus and map tabs, left and right
  in the teleporter list; forward in the credits holds A, speeding them up.
- Language labels are the native name if plain ASCII, else the code.
- The picture beside the system menu is the map centred on your current
  room, with unexplored rooms as fog and the room name below, while
  playing. Where no map applies (title screen, final level, player levels
  without a minimap) it is a card listing these controls.

## How it differs from the desktop game

The game draws at 320x240, centred on the 400x240 screen with 40-pixel
black borders. Colours become 8-bit gray, weighted towards the strongest
channel so saturated sprites stay bright. Tiles and fills then become
black, white or one of three dot patterns (about 12%, 25% and 50% white);
sprites and text snap to black or white. Some distinctions are lost: active
and inactive checkpoints look the same.

Checkpoint saving is on by default, as on Android and iOS. All 25 bundled
languages work; the Japanese, Korean and Chinese fonts load when first
needed, not at start-up. Saves go to `saves/` in the game's data folder;
the game's log is `vvvvvv.log` there, flushed per line.

Left out or inert:

- The level editor, since the port reports no keyboard.
- Level archives: `FILESYSTEM_loadZip` does nothing. The 17 bundled player
  levels are copied in at build time and work; others cannot be added.
  Per `TODO.md`, Ogg music and sounds from custom levels are unsupported.
- Screenshots (they return failure).
- Options has an "fps counter" entry in place of the graphics options.
  Settings with no meaning here are hidden: game pad, toggle fps, interact
  button, both unfocus pauses, the level editor. `art/card.png` is the card.

## Known limitations

- Memory, estimated from 32-bit ARM code under QEMU, not measured on a
  device: about 3.9 MB live heap in play and a 6.9 MB peak while loading the
  largest bundled level, plus about 0.4 MB of sound samples and the 3.0 MB
  binary (`make size`: 1.82 MB code, 30 KB `.data`, 1.19 MB `.bss`). That
  is roughly 7.3 MB in play and 10.3 MB worst case of the device's 16 MB.
  The OS allocator's overhead and fragmentation are unknown. Running out
  of memory aborts rather than exiting cleanly.
- Speed, timed on a Playdate (`tools/device_bench.sh`): start-up 4 s; a
  plain room 8 ms a frame and the title screen 20 ms, both at the 29.4 fps
  cap; the Tower 40 ms, about 24 fps; screen shake is slow too. Writes to
  the game's external RAM are what costs (`TODO.md`).
- Warp Zone background stripes do not show.
- Not checked in the real Simulator or on a device: how the system draws 25
  language labels, the controls card font, real crank input, music pause
  and resume, and the default 22.05 kHz mono music by ear. The TAS (see
  `TODO.md`) replays on a device in sync up to Game Complete.

## For developers

`shim/SDL3/` (six headers) and `shim/physfs.h` provide the names the game
uses, implemented in `src/` on the Playdate API. Game logic is built
unchanged except behind `VVV_PLAYDATE`. Six upstream files are replaced
(`FileSystemUtils`, `GraphicsUtil`, `KeyPoll`, `Screen`, `Vlogging`, and
`Editor` by a stub: the level editor is left out) and 14 carry guards
(`ButtonGlyphs`, `CustomLevels` and its header, `Font`, `FontBidi`, `Game`
and its header, `Graphics`, `GraphicsResources`, `Input`, `Music`, `Render`,
`UtilityClass`, `main`): 539 insertions, 3 deletions. `main()` becomes `PD_GameInit()`. The
game has its own stack so a long load can hand an update back to the OS;
gameplay frames run on the OS stack, which is faster memory.

| Module in `src/` | Role |
|---|---|
| `pd_main.cpp`, `pd_music.h` | Events, frame driver, menu items, simulator-only `autotest.txt`; music on the sound API |
| `pd_gfx.c`, `pd_images.cpp`, `pd_tone.h` | Renderer, dither, image loading, tone constants |
| `KeyPoll_pd.cpp`, `pd_crank.cpp`, `pd_sysmenu.cpp` | Buttons, crank, language item and menu picture |
| `FileSystemUtils_pd.cpp` | Files on `pd->file`, atomic saves |
| `pd_sdl.c`, `pd_syscalls.c`, `Vlogging_pd.c` | SDL stubs, libc hooks (`calloc` included), logging |

`playghost/` is a headless harness that loads the simulator `pdex.so`, feeds
scripted input and writes PNG frames (see `playghost/README.md`). From `playdate/`:

```sh
make check                      # builds playghost, smoke test
make test                       # playghost, gfx, images, fs, music, reload, all scenarios
tests/run.sh newgame --poison   # one scenario, output in build/tests/run
tests/run_all.sh                # all of tests/scripts, with heap peaks
tests/gfx/run.sh                # needs SDL3 (pkg-config); images, fs, music likewise
uv run tools/room_tour.py --pdx build/VVVVVV.pdx --list
tools/sim_autotest.sh tests/scripts/newgame.script
qemu/run.sh newgame             # one scenario on ARM, after make test-arm
tools/tas_run.sh MOVIE.ltm      # replay a libTAS movie (tas_device.sh: on a Playdate)
```

The test scripts read the bundle and `build/assets` from `B` (default
`build`), write under `build/tests/`, and name the make target to run when
an input is missing. `tools/sim_autotest.sh` opens a Simulator window and
restores saves it moves; its scripts (`wait`, `press`, `shot`, `gray`,
`menu`, `quit`) also run on a device from `autotest.txt` in the data folder.
A `tas.txt` there (`tools/tas_convert.py`) replays a movie key by key: the
TASVideos "20 trinkets" run (13:25, 23,682 frames) stays in sync to the end.
The simulator binary needs `-fno-gnu-unique`: glibc never unloads a library
with unique symbols, and a Simulator reset then hangs (`tests/reload`).

`qemu/` links the normal device object files with a bare-metal stand-in for
the Playdate OS and runs them in QEMU's Cortex-M7, with no display
(`qemu/README.md`). `make test-arm` runs every scenario on ARM and native
and compares the frames: 42 of 42 pass, and 546 of 557 frames are identical;
the rest are in `menus_main` and `modes_lab` (unspecified order of two
random calls upstream). It does not model the real OS, LCD, audio or crank.
`COST=1 qemu/run.sh` with `qemu/tools/cost.py` estimates device time.

## Licensing

`LICENSE.md` allows compiling for personal use, forbids distributing altered
or unaltered versions mainly for commercial advantage, and says you must
not distribute game materials not in this repository unless approved in
writing. The repository has no game art, graphics or music. `License
exceptions.md` lists exceptions, including non-commercial ports to
platforms it says have no official build. Read both before sharing a
bundle, which contains converted game assets; those files, not this one,
decide what is allowed.

`make pdx` copies the game's two licence files and those of tinyxml2,
lodepng, c-hashmap and SheenBidi into the bundle's `licenses/`; the asset
tool adds the fonts' licences. The build fails without
`licenses/VVVVVV-LICENSE.md`.
