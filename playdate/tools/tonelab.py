# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow"]
# ///
"""Tune the 8-bit gray to 1-bit Playdate conversion of pd_gfx.c on saved PGM frames."""
import argparse
import re
import sys
from collections import Counter
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SRC = Path(__file__).resolve().parent.parent / "src"
W, H = 320, 240
LCD_W = 400
BORDER = (LCD_W - W) // 2


def parse_source_matrix():
    text = (SRC / "pd_gfx.c").read_text()
    m = re.search(r"bayer\[16\]\s*=\s*\{([^}]*)\}", text)
    if not m:
        sys.exit("tonelab: cannot find the bayer[16] table in pd_gfx.c")
    vals = [int(v) for v in m.group(1).split(",")]
    if len(vals) != 16:
        sys.exit("tonelab: bayer table in pd_gfx.c does not have 16 entries")
    return [vals[i * 4:(i + 1) * 4] for i in range(4)]


def bayer(n):
    if n == 2:
        return [[0, 2], [3, 1]]
    h = bayer(n // 2)
    top = [[4 * v for v in r] + [4 * v + 2 for v in r] for r in h]
    bot = [[4 * v + 3 for v in r] + [4 * v + 1 for v in r] for r in h]
    return top + bot


def matrix_choices():
    # Thresholds are rescaled to the 0..15 range the 0..16 tone levels are compared against.
    return {
        "src": parse_source_matrix(),
        "bayer2": [[v * 4 for v in r] for r in bayer(2)],
        "bayer4": bayer(4),
        "bayer8": [[v * 16 // 64 for v in r] for r in bayer(8)],
    }


def parse_bands(text):
    nums = [int(v) for v in re.findall(r"\d+", text)]
    if len(nums) < 2 or len(nums) % 2:
        sys.exit("tonelab: bands need EDGE/LEVEL pairs")
    return tuple((nums[i], nums[i + 1]) for i in range(0, len(nums), 2))


def source_defaults():
    text = (SRC / "pd_tone.h").read_text()
    m = re.search(r"^\s*#\s*define\s+PD_TONE_BANDS\s+([\d,\s]+)$", text, re.M)
    if not m:
        sys.exit("tonelab: cannot find #define PD_TONE_BANDS in pd_tone.h")
    return {"bands": parse_bands(m.group(1)), "matrix": "src"}


def tone_level(gray, p):
    for edge, level in p["bands"]:
        if gray <= edge:
            return level
    return p["bands"][-1][1]


def check_params(p):
    edges = [e for e, _ in p["bands"]]
    if edges != sorted(set(edges)) or edges[-1] != 255:
        sys.exit("tonelab: band edges must ascend and end at 255")
    if any(not 0 <= lv <= 16 for _, lv in p["bands"]):
        sys.exit("tonelab: band levels must be 0..16")
    if p["matrix"] not in MATRICES:
        sys.exit(f"tonelab: unknown matrix {p['matrix']!r}, choose from {', '.join(MATRICES)}")


def dither_window(gray, p):
    lut = [tone_level(g, p) for g in range(256)]
    mat = MATRICES[p["matrix"]]
    n = len(mat)
    out = bytearray(W * H)
    for y in range(H):
        row = mat[y % n]
        thr = [row[x % n] for x in range(W)]
        base = y * W
        out[base:base + W] = bytes(255 if lut[gray[base + x]] > thr[x] else 0 for x in range(W))
    return out


def to_lcd(window):
    img = Image.new("L", (LCD_W, H), 0)
    img.paste(Image.frombytes("L", (W, H), bytes(window)), (BORDER, 0))
    return img


def read_pgm(path):
    data = Path(path).read_bytes()
    m = re.match(rb"P5(?:\s+|#[^\n]*\n)+(\d+)(?:\s+|#[^\n]*\n)+(\d+)(?:\s+|#[^\n]*\n)+(\d+)\s", data)
    if not m:
        sys.exit(f"tonelab: {path}: not a binary P5 PGM")
    w, h, mx = (int(v) for v in m.groups())
    if mx != 255:
        sys.exit(f"tonelab: {path}: maxval {mx} is not 255")
    pix = data[m.end():]
    if len(pix) < w * h:
        sys.exit(f"tonelab: {path}: truncated pixel data")
    return w, h, pix[:w * h]


def load_frame(path):
    if str(path).lower().endswith(".png"):
        img = Image.open(path)
        if img.mode != "L":
            sys.exit(f"tonelab: {path}: PNG must be 8-bit grayscale, got mode {img.mode}")
        w, h, pix = img.width, img.height, img.tobytes()
    else:
        w, h, pix = read_pgm(path)
    if w > W or h > H:
        sys.exit(f"tonelab: {path}: {w}x{h} exceeds {W}x{H}")
    gray = bytearray(W * H)
    for y in range(h):
        gray[y * W:y * W + w] = pix[y * w:(y + 1) * w]
    return gray, (w, h)


def parse_set(text, defaults):
    name, _, rest = text.partition(":")
    p = dict(defaults)
    for item in filter(None, rest.split(",")):
        key, eq, val = item.partition("=")
        key = key.strip()
        if not eq or key not in defaults:
            sys.exit(f"tonelab: bad key in --set {text!r}: {item!r}")
        p[key] = val.strip() if key == "matrix" else parse_bands(val.replace("/", ",").replace(";", ","))
    check_params(p)
    return name, p


def describe(p):
    return "bands " + " ".join(f"{e}:{lv}" for e, lv in p["bands"]) + f" m={p['matrix']}"


def histogram(name, gray_bytes):
    total = len(gray_bytes)
    counts = Counter(gray_bytes)
    print(f"== {name} ({total} pixels)")
    for lo in range(0, 256, 16):
        n = sum(counts[v] for v in range(lo, lo + 16))
        print(f"  {lo:3d}-{lo + 15:3d}  {100.0 * n / total:6.2f}%")
    print("  most common values:")
    for v, n in counts.most_common(12):
        print(f"    {v:3d}  {n:6d}  {100.0 * n / total:6.2f}%")


def emit_header(p, defaults):
    check_params(p)
    if MATRICES[p["matrix"]] != MATRICES["src"]:
        sys.exit("tonelab: refusing --emit-header: pd_tone.h/pd_gfx.c cannot express a non-default dither matrix")
    print("#define PD_TONE_BANDS " + ", ".join(f"{e},{lv}" for e, lv in p["bands"]))


def load_font(size):
    try:
        return ImageFont.load_default(size=size)
    except TypeError:
        return ImageFont.load_default()


def build_cells(frames, sets, with_gray, with_borders):
    cells = []
    for path, gray in frames:
        row = []
        if with_gray:
            img = Image.frombytes("L", (W, H), bytes(gray))
            row.append(("input", "gray", img))
        for name, p in sets:
            window = Image.frombytes("L", (W, H), bytes(dither_window(gray, p)))
            row.append((name, describe(p), window))
        cells.append((path, row))
    return cells


def render_sheet(cells, with_borders, labels=None):
    scale = 2
    cw = (LCD_W if with_borders else W) * scale
    ch = H * scale
    font = load_font(18)
    row_h, lab_h, pad = 28, 50, 8
    ncols = len(cells[0][1])
    sheet = Image.new("RGB", (pad + ncols * (cw + pad), pad + len(cells) * (row_h + lab_h + ch + pad)), (40, 40, 40))
    d = ImageDraw.Draw(sheet)
    y = pad
    for path, row in cells:
        d.text((pad, y + 4), (labels or {}).get(Path(path).stem, Path(path).name), fill=(255, 220, 90), font=font)
        y += row_h
        for i, (name, desc, img) in enumerate(row):
            x = pad + i * (cw + pad)
            d.text((x, y), name, fill=(255, 255, 255), font=font)
            d.text((x, y + 24), desc, fill=(190, 190, 190), font=font)
            if with_borders:
                full = Image.new("L", (LCD_W, H), 0)
                full.paste(img, (BORDER, 0))
                img = full
            sheet.paste(img.convert("RGB").resize((cw, ch), Image.NEAREST), (x, y + lab_h))
        y += lab_h + ch + pad
    return sheet


def main():
    global MATRICES
    MATRICES = matrix_choices()
    defaults = source_defaults()
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("inputs", nargs="*", help="PGM (P5) or 8-bit grayscale PNG frames, up to 320x240")
    ap.add_argument("--bands", default=None, help="EDGE:LEVEL pairs, e.g. 44:0,80:2,140:4,192:8,255:16")
    ap.add_argument("--matrix", default=defaults["matrix"], help="src, bayer2, bayer4 or bayer8")
    ap.add_argument("--set", action="append", default=[], metavar="NAME:bands=44/0/80/2/..,matrix=..")
    ap.add_argument("--out-dir", default=".", help="where per-frame 400x240 PNGs are written")
    ap.add_argument("--sheet", metavar="FILE.png", help="write a contact sheet instead of per-frame PNGs")
    ap.add_argument("--gray-column", action="store_true", help="add the gray input as the first sheet column")
    ap.add_argument("--borders", action="store_true", help="show the 40 px borders in sheet cells")
    ap.add_argument("--labels", metavar="FILE.tsv", help="NAME<TAB>label lines used as sheet row titles")
    ap.add_argument("--histogram", action="store_true")
    ap.add_argument("--emit-header", action="store_true")
    a = ap.parse_args()
    base = {"bands": parse_bands(a.bands) if a.bands else defaults["bands"], "matrix": a.matrix}
    check_params(base)
    if a.emit_header:
        emit_header(base, defaults)
        return
    if not a.inputs:
        ap.error("no input frames")
    loaded = [(p, *load_frame(p)) for p in a.inputs]
    frames = [(p, g) for p, g, _ in loaded]
    if a.histogram:
        for path, gray, (w, h) in loaded:
            histogram(Path(path).name, bytes(gray[y * W + x] for y in range(h) for x in range(w)))
        return
    labels = dict(l.split("\t", 1) for l in Path(a.labels).read_text().splitlines() if "\t" in l) if a.labels else None
    sets = [parse_set(s, base) for s in a.set]
    if a.sheet:
        sets = sets or [("default", base)]
        render_sheet(build_cells(frames, sets, a.gray_column, a.borders), a.borders, labels).save(a.sheet)
        print(f"wrote {a.sheet}")
        return
    out = Path(a.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    for path, gray in frames:
        for name, p in (sets or [(None, base)]):
            suffix = f"_{name}" if name else ""
            dest = out / f"{Path(path).stem}{suffix}.png"
            to_lcd(dither_window(gray, p)).save(dest)
            print(f"wrote {dest}")


if __name__ == "__main__":
    main()
