#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow"]
# ///
"""shots_png.py SHOTS_DIR OUT_DIR: the game's 1-bit .pbm captures as 1-bit PNGs in colours close to the Playdate's screen, fps counter blanked."""
import sys
from pathlib import Path

from PIL import Image

DARK, LIGHT = (0x31, 0x2F, 0x28), (0xB1, 0xAF, 0xA8)
# drawFPS(0, 0) draws here, in the black border, unless the data folder has fps.off
FPS_BOX = (0, 0, 16, 13)

src, out = Path(sys.argv[1]), Path(sys.argv[2])
pbms = sorted(src.glob("*.pbm"))
if not pbms:
    sys.exit(f"no .pbm files in {src}")
out.mkdir(parents=True, exist_ok=True)
for pbm in pbms:
    frame = Image.open(pbm).convert("L").point(lambda v: 1 if v else 0)
    frame.paste(0, FPS_BOX)
    png = Image.new("P", frame.size)
    png.putpalette([*DARK, *LIGHT])
    png.frombytes(frame.tobytes())
    png.save(out / f"{pbm.stem}.png", optimize=True, bits=1)
    print(out / f"{pbm.stem}.png", (out / f"{pbm.stem}.png").stat().st_size, "bytes")
