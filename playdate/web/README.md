# Web page that completes the bundle

`index.html` and `inject.js` build a full `VVVVVV.pdx` in the browser from two
inputs: `base.zip`, this port without any of the game's data, and a player's
own copy of VVVVVV: its `data.zip`, or the whole Windows, macOS or Linux zip
with `data.zip` inside. Nothing is uploaded; no dependencies, no build step.

```sh
make web B=build                  # writes web/base.zip and web/vvvvvv-playdate.html
python3 -m http.server -d web     # then open http://localhost:8000/
```

`vvvvvv-playdate.html` is the whole thing in one file (script inlined,
`base.zip` embedded): it also works opened straight from disk, where a
browser refuses to load `inject.js` or `base.zip` for `index.html`.

`base.zip` holds the binary, `pdxinfo`, languages, fonts, licences and launcher
art. From `data.zip` the page makes the rest, as `tools/build_assets.py` does:

- `graphics/*.png`: palette images where that loses nothing, with the menu
  background's lighter shade raised; interlaced files are rewritten.
- `levels/*`, `VVVVVV.png`: copied.
- `sounds/*.wav` and the tracks inside `vvvvvvmusic.vvv`: decoded by the
  browser, resampled (44.1 kHz for sounds, 22.05 kHz for music), encoded as
  4-bit IMA ADPCM and written as `.pda`; loop points go to `music/loops.txt`.

The `.pda` layout follows the community notes at
github.com/cranksters/playdate-reverse-engineering (`formats/pda.md`): a
16-byte header, the block size, then IMA blocks. One detail is not in those
notes and was read off files `pdc` produced: for one channel the first sample
of each byte sits in the high four bits.

## Checks

```sh
node web/test.mjs data.zip web/base.zip build/VVVVVV.pdx /tmp/out.zip
```

runs the same code under Node with ffmpeg as the decoder and compares the
result with a bundle from `make pdx`: same file list, 331 files byte for byte,
14 images pixel for pixel, 45 audio files with the same header and length.
`web/browser_test.mjs` drives a headless Chromium through the page; that
bundle passes the same comparison and runs the `newgame` and `play` scenarios
frame for frame. The audio it encodes has not been played on a Playdate yet.

## Browsers

The music is Ogg Vorbis and the browser decodes it. Per caniuse (which tracks
the `audio` element): Chrome, Edge, Firefox and Opera all do; Safari and iOS
Safari only from 18.4. Older Safari gets an error message that says so;
`NOVORBIS=1 node web/browser_test.mjs` shows it.
