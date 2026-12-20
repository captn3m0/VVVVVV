# VVVVVV for Playdate: landing page

This is the `gh-pages` branch: a static landing page for the Playdate port,
whose source is in `playdate/` on the `playdate` branch of
github.com/captn3m0/VVVVVV. `index.html` holds
its CSS and script inline; the screenshots are in `shots/`, and `.nojekyll`
makes GitHub Pages serve the files as they are.

It uses [Blades CSS](https://blades.dev) 3.1.4 from jsDelivr, pinned with an
`integrity` hash; jsDelivr's copy is byte for byte the `css/blades.min.css`
of the `v3.1.4` tag in github.com/open-sveti/blades. Nothing to build:

```sh
python3 -m http.server -d .pages     # then open http://localhost:8000/
```

It also works opened straight from disk. Without network it loses only the
styling.

The carousel is a scroll-snap strip, so swiping and trackpads work without
the script. The script adds the arrow buttons, the dots, and the arrow,
Home and End keys once the strip has focus. It does not autoplay. The
screen is capped at 800 pixels, twice the Playdate's width.

## Screenshots

`shots/*.png` are frames captured on a Playdate (OS 3.1.2) by the game's own
`autotest.txt` runner while it replayed the TASVideos movie 4881M (Elomavi,
20 trinkets). `playdate/tools/shots.script` lists them: each `wait` counts
frames from start-up and each `shot` writes the 1-bit frame buffer as a
`.pbm`. From `playdate/` on the `playdate` branch, with this worktree at
`.pages` and the movie downloaded from TASVideos to `build/tas/download/`:

```sh
FRAMES=22850 AUTOTEST=tools/shots.script \
    tools/tas_device.sh build/tas/download/m4881/elomavi-vvvvvv-pc-20trinkets.ltm 25
uv run tools/shots_png.py build/tas-device-shots ../.pages/shots
```

The device run takes about 14 minutes. `tools/tas_device.sh` puts the
script beside `tas.txt`, and afterwards copies `shots/` back and removes
both files from the device. `tools/shots_png.py` keeps the frames 1-bit at
400x240 and colours them dark `#312f28` and light `#b1afa8`, close to the
Playdate's screen; the page scales them up with `image-rendering: pixelated`.
It also blanks the port's fps counter, drawn in the black border at the top
left. Against the same frames under playghost, after that blanking, `09` to
`12` are identical and `01` to `08` differ by 4 to 28,468 pixels inside the
game's picture: `01` is shifted by screen shake and `05` shows another
teleporter animation frame. The game state stays in sync throughout.

To choose other frames, replay the movie under playghost with `--shot-every`
(`tools/tas_run.sh MOVIE --shot-every 10` writes `build/tas-run/shots`). A
`wait` total of N - 2 captures playghost frame N. The same `autotest.txt` in
the playghost data folder gives the same `.pbm` files, so a script can be
checked in seconds before it goes to the device.
