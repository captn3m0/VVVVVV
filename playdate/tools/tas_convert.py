#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# ///
"""Convert a libTAS movie (.ltm, or a zip holding one) into tas.txt: keys, ticks, quiet and dump lines, then FRAMES HEXMASK runs."""
import argparse
import configparser
import io
import sys
import tarfile
import zipfile
from pathlib import Path

KEYSYM_TO_SDL = {
    0xFF0D: 0x0D, 0xFF1B: 0x1B, 0xFF08: 0x08, 0xFF09: 0x09,
    0xFF51: 0x40000050, 0xFF52: 0x40000052, 0xFF53: 0x4000004F, 0xFF54: 0x40000051,
}
for c in range(0x20, 0x7F):
    KEYSYM_TO_SDL[c] = ord(chr(c).lower())


def read_movie(path):
    data = Path(path).read_bytes()
    if zipfile.is_zipfile(io.BytesIO(data)):
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            names = [n for n in z.namelist() if n.endswith(".ltm")]
            if len(names) != 1:
                sys.exit(f"{path}: expected one .ltm in the zip, found {names}")
            data = z.read(names[0])
    files = {}
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:*") as t:
        for m in t.getmembers():
            if m.isfile() and m.name in ("inputs", "config.ini"):
                files[m.name] = t.extractfile(m).read().decode("ascii", "replace")
    if "inputs" not in files:
        sys.exit(f"{path}: no inputs member")
    return files["inputs"], files.get("config.ini", "")


def parse_frames(text):
    frames = []
    for n, line in enumerate(text.splitlines()):
        if not line.startswith("|"):
            continue
        keys = []
        for field in line.strip("|").split("|"):
            if field.startswith("K"):
                keys = [int(k, 16) for k in field[1:].split(":") if k]
            elif field and not field.startswith("M"):
                print(f"warning: line {n}: ignoring field {field!r}", file=sys.stderr)
        frames.append(keys)
    return frames


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("movie")
    ap.add_argument("-o", "--out", required=True)
    ap.add_argument("--frames", type=int, help="keep only the first N movie frames")
    ap.add_argument("--lead", type=int, default=0, help="prepend N frames with no keys")
    ap.add_argument("--ticks", type=int, help="BASE of the seed clock; default: the movie's power-on time in ms, minus 1")
    ap.add_argument("--quiet", action="store_true", help="fewer log lines while playing")
    a = ap.parse_args()

    inputs, config = read_movie(a.movie)
    cfg = configparser.ConfigParser()
    cfg.read_string(config or "[General]\n")
    g = cfg["General"] if cfg.has_section("General") else {}
    num, den = int(g.get("framerate_num", 30)), int(g.get("framerate_den", 1))
    if (1000 * den) % num:
        print(f"warning: frame period {1000 * den / num} ms is not whole", file=sys.stderr)
    step = round(1000 * den / num)
    # 2.3 seeds with libTAS's SDL_GetTicks, power-on time + step * frame; 2.4+ reads framecounter after one increment
    power_on = int(g.get("initial_time_sec", 0)) * 1000 + int(g.get("initial_time_nsec", 0)) // 1000000
    ticks = a.ticks if a.ticks is not None else power_on - 1 - step * a.lead

    frames = [[]] * a.lead + parse_frames(inputs)[: a.frames]
    order = []
    for keys in frames:
        for k in keys:
            if k not in KEYSYM_TO_SDL:
                sys.exit(f"unknown keysym {k:#x}")
            if KEYSYM_TO_SDL[k] not in order:
                order.append(KEYSYM_TO_SDL[k])
    if len(order) > 16:
        sys.exit("more than 16 distinct keys")

    runs = []
    for keys in frames:
        mask = 0
        for k in keys:
            mask |= 1 << order.index(KEYSYM_TO_SDL[k])
        if runs and runs[-1][1] == mask:
            runs[-1][0] += 1
        else:
            runs.append([1, mask])

    out = [f"# {Path(a.movie).name}: {len(frames)} frames, {step} ms each, {g.get('rerecord_count', '?')} rerecords",
           "keys " + " ".join(f"{k:x}" for k in order),
           f"ticks {ticks} {step}"] + (["quiet"] if a.quiet else [])
    out += [f"{n} {m:x}" for n, m in runs]
    Path(a.out).write_text("\n".join(out) + "\n")
    print(f"{a.out}: {len(frames)} frames in {len(runs)} runs, keys {[hex(k) for k in order]}, {step} ms per frame")


if __name__ == "__main__":
    main()
