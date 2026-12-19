#!/usr/bin/env python3
"""make_card.py HERO.png SPRITES.png OUT_DIR [X0]: one-bit launcher art from SteamGridDB hero 113739: card.png, icon.png, card-highlighted/."""
import pathlib
import sys
from collections import Counter

from PIL import Image

CARD_W, CARD_H, BLOCK = 350, 155, 8
# palette index of the hero image -> dither steps lit out of 16: backdrop (0-2) black, rock (3, 4) dithered, spikes (5) and the Captain (6) white
LEVEL = {0: 0, 1: 0, 2: 0, 3: 6, 4: 10, 5: 16, 6: 16}
CAPTAIN = 6
BAYER = (0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5)
NAME_LEFT, NAME_PITCH = 14, 32
FALL = (0.05, 0.16, 0.32, 0.53, 0.77)


def logo_v(sprites_path):
    """The V of the game's own title (sprite 23 of sprites.png) as rows of True where it is drawn."""
    sheet = Image.open(sprites_path).convert("RGBA")
    col, row = 23 % (sheet.width // 32), 23 // (sheet.width // 32)
    cell = sheet.crop((col * 32, row * 32, col * 32 + 32, row * 32 + 32)).load()
    return [[cell[x, y][3] > 127 for x in range(32)] for y in range(32)]


def save(image, path):
    image.convert("1", dither=Image.Dither.NONE).save(path, optimize=True)


def main():
    hero = Image.open(sys.argv[1])
    out_dir = pathlib.Path(sys.argv[3])
    x0 = int(sys.argv[4]) if len(sys.argv) > 4 else 1040
    src = hero.load()
    colour = [[Counter(src[x0 + cx * BLOCK + i, cy * BLOCK + j] for j in range(0, BLOCK, 2) for i in range(0, BLOCK, 2)).most_common(1)[0][0]
               for cx in range(CARD_W)] for cy in range(CARD_H)]
    stage = Image.new("L", (CARD_W, CARD_H), 0)
    pixels = stage.load()
    body = [(cx, cy) for cy in range(CARD_H) for cx in range(CARD_W) if colour[cy][cx] == CAPTAIN]
    for cy in range(CARD_H):
        for cx in range(CARD_W):
            level = 0 if colour[cy][cx] == CAPTAIN else LEVEL[colour[cy][cx]]
            pixels[cx, cy] = 255 if level > BAYER[(cy & 3) * 4 + (cx & 3)] else 0
    left, top = min(x for x, y in body), min(y for x, y in body)
    height = max(y for x, y in body) + 1 - top
    hanging = {(x - left, y - top) for x, y in body}
    upright = {(x, height - 1 - y) for x, y in hanging}
    glyph = logo_v(sys.argv[2])
    rows = [y for y, row in enumerate(glyph) if any(row)]
    name_top = CARD_H - 16 - (rows[-1] + 1)

    def frame(letters, sprite, sprite_top):
        image = stage.copy()
        px = image.load()
        for n in range(6 - letters, 6):
            for y, row in enumerate(glyph):
                for x, lit in enumerate(row):
                    if lit:
                        px[NAME_LEFT + n * NAME_PITCH + x, name_top + y] = 255
        for x, y in sprite:
            if 0 <= sprite_top + y < CARD_H:
                px[left + x, sprite_top + y] = 255
        return image

    out_dir.mkdir(parents=True, exist_ok=True)
    save(frame(6, hanging, top), out_dir / "card.png")
    floor = CARD_H - height
    drop = floor - top
    # the name goes letter by letter from the left, towards the Captain; then gravity flips and he falls to the bottom edge and back
    frames = [frame(letters, hanging, top) for letters in range(6, -1, -1)]
    frames += [frame(0, upright, top + round(drop * share)) for share in FALL]
    frames += [frame(0, upright, floor)]
    frames += [frame(0, hanging, floor - round(drop * share)) for share in FALL]
    lit_dir = out_dir / "card-highlighted"
    lit_dir.mkdir(exist_ok=True)
    for old in lit_dir.glob("*.png"):
        old.unlink()
    for n, image in enumerate(frames, 1):
        save(image, lit_dir / f"{n}.png")
    fall = ", ".join(str(n) for n in range(8, 8 + len(FALL)))
    rise = ", ".join(str(n) for n in range(9 + len(FALL), 9 + 2 * len(FALL)))
    (lit_dir / "animation.txt").write_text(
        "introFrames = 1x16, 2x2, 3x2, 4x2, 5x2, 6x2\n"
        f"frames = 7x18, {fall}, {8 + len(FALL)}x22, {rise}\n")
    cols = [x for x in range(32) if any(row[x] for row in glyph)]
    dx, dy = (32 - (cols[-1] + 1 - cols[0])) // 2 - cols[0], (32 - (rows[-1] + 1 - rows[0])) // 2 - rows[0]
    icon = Image.new("L", (32, 32), 0)
    ipx = icon.load()
    for y, row in enumerate(glyph):
        for x, lit in enumerate(row):
            if lit and 0 <= x + dx < 32 and 0 <= y + dy < 32:
                ipx[x + dx, y + dy] = 255
    save(icon, out_dir / "icon.png")
    print(f"captain {max(x for x, y in hanging) + 1}x{height} at {left},{top}; drop {drop} px; {len(frames)} frames")


if __name__ == "__main__":
    main()
