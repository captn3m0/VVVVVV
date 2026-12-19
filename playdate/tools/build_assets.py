#!/usr/bin/env python3
# /// script
# requires-python = ">=3.9"
# dependencies = ["pillow"]
# ///
"""Build the Playdate asset trees (pdxsrc and raw) from a VVVVVV data.zip."""

import argparse
import filecmp
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path, PurePosixPath

SCRIPT = Path(__file__).resolve()
DESKTOP = SCRIPT.parents[2] / "desktop_version"

HEADER_COUNT = 128
HEADER_FORMAT = "<48siiB3x"
HEADER_SIZE = struct.calcsize(HEADER_FORMAT)
MAX_MEMBER_BYTES = 512 * 1024 * 1024
COPY_CHUNK = 1 << 20

TRACK_NAMES = [
    "0levelcomplete", "1pushingonwards", "2positiveforce",
    "3potentialforanything", "4passionforexploring", "5intermission",
    "6presentingvvvvvv", "7gamecomplete", "8predestinedfate",
    "9positiveforcereversed", "10popularpotpourri", "11pipedream",
    "12pressurecooker", "13pacedenergy", "14piercingthesky",
    "predestinedfatefinallevel",
]

# zip directory -> (allowed extension, destination under raw/ or work dir)
RAW_ZIP_RULES = {"graphics": ".png", "levels": ".vvvvvv"}
SOUND_DIR = "sounds"
BLOBS = {"music": "vvvvvvmusic.vvv", "mmmmmm": "mmmmmm.vvv"}
LOOP_TAGS = ("LOOPSTART", "LOOPLENGTH", "LOOPEND")
SAMPLE_PATTERN = re.compile(r"\d+")
TIME_PATTERN = re.compile(r"(?:(\d+):)?(\d+):(\d+(?:\.\d+)?)")
# name, width, height, source row to start the crop at (None: whole image)
LAUNCHER_IMAGES = (("card.png", 350, 155, 60), ("icon.png", 32, 32, None))
LAUNCHER_LOW = 70
LAUNCHER_HIGH = 150


BODY_MAX = 0x5B
SATURATION_MAX = 24


class BuildError(Exception):
    pass


def fail(message):
    raise BuildError(message)


def require_tool(name):
    if shutil.which(name) is None:
        fail(f"{name} not found in PATH")


def run_tool(args):
    result = subprocess.run(args, capture_output=True, text=True)
    if result.returncode != 0:
        tail = result.stderr.strip().splitlines()[-3:]
        fail(f"{args[0]} failed on {args[-1]}: {' | '.join(tail)}")
    return result.stdout


def is_safe_member_name(name):
    if not name or "\\" in name or "\0" in name:
        return False
    path = PurePosixPath(name)
    return not path.is_absolute() and ".." not in path.parts


def classify_member(name):
    """Return (kind, destination relative path) or None if not wanted."""
    path = PurePosixPath(name)
    if name in BLOBS.values():
        return "blob", name
    if name == "VVVVVV.png":
        return "raw", name
    if len(path.parts) == 2:
        folder, leaf = path.parts
        if folder in RAW_ZIP_RULES and path.suffix == RAW_ZIP_RULES[folder]:
            return "raw", name
        if folder == SOUND_DIR and path.suffix == ".wav":
            return "sound", name
    return None


def extract_member(archive, info, destination):
    if info.file_size > MAX_MEMBER_BYTES:
        fail(f"zip member {info.filename} is too large ({info.file_size} bytes)")
    destination.parent.mkdir(parents=True, exist_ok=True)
    written = 0
    with archive.open(info) as source, open(destination, "wb") as target:
        while chunk := source.read(COPY_CHUNK):
            written += len(chunk)
            if written > info.file_size:
                fail(f"zip member {info.filename} is larger than declared")
            target.write(chunk)


def is_fresh(destination, stamp):
    return destination.exists() and destination.stat().st_mtime_ns > stamp


def extract_zip(zip_path, raw_dir, work_dir, stamp, force):
    sounds, blobs, raw_count = [], {}, 0
    try:
        archive = zipfile.ZipFile(zip_path)
    except zipfile.BadZipFile as error:
        fail(f"{zip_path} is not a valid zip: {error}")
    with archive:
        for info in archive.infolist():
            if info.is_dir():
                continue
            if not is_safe_member_name(info.filename):
                fail(f"unsafe member name in zip: {info.filename!r}")
            wanted = classify_member(info.filename)
            if wanted is None:
                continue
            kind, relative = wanted
            if kind == "raw":
                raw_count += 1
                target = raw_dir / relative
                if force or not is_fresh(target, stamp):
                    extract_member(archive, info, target)
            elif kind == "sound":
                target = work_dir / relative
                extract_member(archive, info, target)
                sounds.append(target)
            else:
                target = work_dir / relative
                extract_member(archive, info, target)
                blobs[relative] = target
    return sorted(sounds), blobs, raw_count


def copy_tree_if_newer(source, destination, stamp, force):
    if not source.is_dir():
        fail(f"repo directory missing: {source}")
    for path in sorted(source.rglob("*")):
        if not path.is_file():
            continue
        target = destination / path.relative_to(source)
        newer = target.exists() and target.stat().st_mtime_ns > path.stat().st_mtime_ns
        if force or not (is_fresh(target, stamp) and newer):
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)


def font_ranges(element):
    return [(int(r.get("start"), 0), int(r.get("end"), 0), r) for r in (element.findall("range") if element is not None else [])]


def make_mini_fonts(raw_dir, min_png_bytes=32768):
    """For each big font, write NAME.mini.png and .fontmeta with ASCII and the language screen's glyphs: the game loads the whole font only when another glyph is asked for."""
    import xml.etree.ElementTree as ET
    from PIL import Image
    graphics = raw_dir / "graphics"
    for stale in graphics.glob("*.mini.*"):
        stale.unlink()
    needed = {}
    patterns = set()
    for meta in sorted((raw_dir / "lang").glob("*/meta.xml")):
        root = ET.parse(meta).getroot()
        patterns.update((root.findtext("menu_select") or "") + (root.findtext("menu_select_tight") or ""))
        needed.setdefault(root.findtext("font") or "font", set()).update(root.findtext("nativename") or "")
    for meta in sorted(graphics.glob("*.fontmeta")):
        name = meta.name[:-len(".fontmeta")]
        png = graphics / (name + ".png")
        if not png.is_file() or png.stat().st_size < min_png_bytes:
            continue
        root = ET.parse(meta).getroot()
        width, height = int(root.findtext("width") or 8), int(root.findtext("height") or 8)
        index = {}
        position = 0
        for start, end, _ in font_ranges(root.find("chars")):
            for codepoint in range(start, end + 1):
                index[codepoint] = position
                position += 1
        fallback = graphics / ((root.findtext("fallback") or "") + ".fontmeta")
        shared = set()
        if fallback.is_file():
            for start, end, _ in font_ranges(ET.parse(fallback).getroot().find("chars")):
                shared.update(range(start, end + 1))
        wanted = set(range(0x20, 0x7F)) | {ord(c) for c in needed.get(name, set())} | {ord(c) for c in patterns} | shared | {0xFFFD}
        chosen = sorted(c for c in wanted if c in index)
        with Image.open(png) as sheet:
            columns = sheet.width // width
            mini = Image.new(sheet.mode, (len(chosen) * width, height))
            if sheet.mode == "P":
                mini.putpalette(sheet.getpalette())
            for slot, codepoint in enumerate(chosen):
                x, y = (index[codepoint] % columns) * width, (index[codepoint] // columns) * height
                mini.paste(sheet.crop((x, y, x + width, y + height)), (slot * width, 0))
            options = {"transparency": sheet.info["transparency"]} if "transparency" in sheet.info else {}
            mini.save(graphics / (name + ".mini.png"), "PNG", **options)
        out = ET.Element("font_metadata")
        for key in ("display_name", "type", "width", "height", "white_teeth"):
            if root.find(key) is not None:
                ET.SubElement(out, key).text = root.findtext(key)
        chars = ET.SubElement(out, "chars")
        for codepoint in chosen:
            ET.SubElement(chars, "range", start=hex(codepoint), end=hex(codepoint))
        special = ET.SubElement(out, "special")
        for start, end, element in font_ranges(root.find("special")):
            for codepoint in chosen:
                if start <= codepoint <= end:
                    extra = {k: v for k, v in element.attrib.items() if k not in ("start", "end")}
                    ET.SubElement(special, "range", start=hex(codepoint), end=hex(codepoint), **extra)
        if root.find("fallback") is not None:
            ET.SubElement(out, "fallback").text = root.findtext("fallback")
        ET.ElementTree(out).write(graphics / (name + ".mini.fontmeta"), encoding="UTF-8", xml_declaration=True)
        print(f"mini font {name}: {len(chosen)} of {len(index)} glyphs")


def unfilter_rows(raw, height, stride, bpp):
    out = bytearray()
    prev = bytearray(stride)
    for y in range(height):
        kind = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride if kind else 0):
            left = line[i - bpp] if i >= bpp else 0
            up = prev[i]
            corner = prev[i - bpp] if i >= bpp else 0
            if kind == 1:
                add = left
            elif kind == 2:
                add = up
            elif kind == 3:
                add = (left + up) >> 1
            else:
                base = left + up - corner
                near = min((abs(base - left), 0, left), (abs(base - up), 1, up), (abs(base - corner), 2, corner))
                add = near[2]
            line[i] = (line[i] + add) & 255
        out.append(0)
        out += line
        prev = line
    return bytes(out)


def store_pngs(raw_dir, max_growth=3):
    """Rewrite PNG pixel data unfiltered in stored deflate blocks where that costs little space: the device inflates slowly."""
    import zlib
    from PIL import Image
    before = after = 0
    for path in sorted(raw_dir.rglob("*.png")):
        data = path.read_bytes()
        if data[:8] != b"\x89PNG\r\n\x1a\n":
            continue
        chunks = []
        pos = 8
        while pos + 12 <= len(data):
            length, kind = struct.unpack(">I4s", data[pos:pos + 8])
            chunks.append((kind, data[pos + 8:pos + 8 + length]))
            pos += 12 + length
        width, height, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", chunks[0][1])
        if interlace or ctype not in (0, 2, 3, 4, 6):
            continue
        channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
        stride = (width * channels * depth + 7) // 8
        packed = zlib.decompress(b"".join(body for kind, body in chunks if kind == b"IDAT"))
        rows = unfilter_rows(packed, height, stride, max(1, channels * depth // 8))
        rebuilt = bytearray(data[:8])
        done = False
        for kind, body in chunks:
            if kind == b"IDAT":
                if done:
                    continue
                body = zlib.compress(rows, 0)
                done = True
            rebuilt += struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
        if len(rebuilt) > max_growth * len(data):
            continue
        with Image.open(path) as old, Image.open(io.BytesIO(bytes(rebuilt))) as new:
            if old.mode != new.mode or old.convert("RGBA").tobytes() != new.convert("RGBA").tobytes():
                fail(f"{path.name}: stored rewrite changed the pixels")
        before += len(data)
        after += len(rebuilt)
        if bytes(rebuilt) != data:
            path.write_bytes(rebuilt)
    print(f"stored PNGs: {before} -> {after} bytes")


TOWER_BG_GRAY = 62


def brighten_tower_background(raw_dir):
    """Raise the lighter of the two shades of the menu and Tower background (tiles 0-5 of each 30-tile block of tiles3.png): both fall below the first dither step."""
    from PIL import Image
    path = raw_dir / "graphics" / "tiles3.png"
    if not path.is_file():
        return
    with Image.open(path) as opened:
        sheet = opened.convert("RGBA")
    pixels = sheet.load()
    per_row = sheet.width // 8
    changed = False
    for tile in range(per_row * (sheet.height // 8)):
        if tile % 30 > 5:
            continue
        x0, y0 = (tile % per_row) * 8, (tile // per_row) * 8
        for y in range(y0, y0 + 8):
            for x in range(x0, x0 + 8):
                r, g, b, a = pixels[x, y]
                gray = (2 * max(r, g, b) + ((r * 77 + g * 150 + b * 29) >> 8)) // 3
                if a and 15 <= gray <= 44:
                    k = TOWER_BG_GRAY / gray
                    pixels[x, y] = (min(255, round(r * k)), min(255, round(g * k)), min(255, round(b * k)), a)
                    changed = True
    if changed:
        sheet.save(path)


def shrink_rgba_pngs(raw_dir, min_pixels=1024):
    """Lossless truecolour to palette PNG: the device decodes a palette image with no RGBA copy and no colour search."""
    from PIL import Image
    for path in sorted(raw_dir.rglob("*.png")):
        with Image.open(path) as source:
            if source.mode not in ("RGBA", "RGB") or source.width * source.height < min_pixels:
                continue
            image = source.convert("RGBA")
        colors = image.getcolors(256)
        if colors is None:
            continue
        order = [color for _, color in sorted(colors, key=lambda item: item[1])]
        index = {color: i for i, color in enumerate(order)}
        small = Image.new("P", image.size)
        small.putpalette([channel for color in order for channel in color[:3]])
        small.putdata([index[pixel] for pixel in image.getdata()])
        alphas = bytes(color[3] for color in order)
        if any(a != 255 for a in alphas):
            small.info["transparency"] = alphas
        out = io.BytesIO()
        small.save(out, "PNG", optimize=True)
        out.seek(0)
        if list(Image.open(out).convert("RGBA").getdata()) != list(image.getdata()):
            continue
        path.write_bytes(out.getvalue())


def repo_files(folder, suffixes):
    if not folder.is_dir():
        fail(f"repo directory missing: {folder}")
    return sorted(path for path in folder.iterdir()
                  if path.is_file() and path.suffix in suffixes)


def key_cap_sheet(path, letters):
    """Two-tone button glyphs: opaque white cap, letter cut out; or white letters only."""
    from PIL import Image
    image = Image.open(path).convert("RGBA")
    pixels = image.load()
    for y in range(image.height):
        for x in range(image.width):
            r, g, b, a = pixels[x, y]
            neutral = max(r, g, b) - min(r, g, b) <= SATURATION_MAX
            letter = a == 255 and not (neutral and max(r, g, b) <= BODY_MAX)
            body = a == 255 and not letter
            if letters:
                pixels[x, y] = (255, 255, 255, 255) if letter else (0, 0, 0, 0)
            else:
                pixels[x, y] = (255, 255, 255, 255) if body else (0, 0, 0, 0)
    out = io.BytesIO()
    image.save(out, "PNG", optimize=True)
    return out.getvalue()


def copy_files_if_changed(sources, destination_dir, force, args=None):
    destination_dir.mkdir(parents=True, exist_ok=True)
    targets = []
    for path in sources:
        target = destination_dir / path.name
        if path.name.startswith("buttons_") and path.suffix == ".png":
            data = key_cap_sheet(path, args is not None and args.glyph_letters)
            if force or not (target.is_file() and target.read_bytes() == data):
                target.write_bytes(data)
        elif force or not (target.is_file() and filecmp.cmp(path, target, shallow=False)):
            shutil.copyfile(path, target)
        targets.append(target)
    return targets


def read_blob_entries(blob_path):
    size = blob_path.stat().st_size
    with open(blob_path, "rb") as blob:
        header = blob.read(HEADER_COUNT * HEADER_SIZE)
    if len(header) < HEADER_COUNT * HEADER_SIZE:
        fail(f"{blob_path.name}: file is smaller than its header table")
    entries, offset = [], HEADER_COUNT * HEADER_SIZE
    for slot in range(HEADER_COUNT):
        raw_name, _, length, valid = struct.unpack_from(
            HEADER_FORMAT, header, slot * HEADER_SIZE)
        if valid != 1 or length < 1:
            continue
        name = raw_name.split(b"\0", 1)[0].decode("utf-8", "replace")
        truncated = offset + length > size
        available = max(0, min(length, size - offset))
        entries.append({"slot": slot, "name": name, "offset": offset,
                        "length": available, "declared": length,
                        "truncated": truncated})
        offset += length
    if not entries:
        fail(f"{blob_path.name}: no valid entries")
    return entries


def assign_track_indexes(entries):
    by_name = {}
    for entry in entries:
        by_name.setdefault(entry["name"].removeprefix("data/"), entry)
    ordered = []
    for index, stem in enumerate(TRACK_NAMES):
        entry = by_name.pop(f"music/{stem}.ogg", None)
        if entry is not None:
            ordered.append((index, entry))
    next_index = len(TRACK_NAMES)
    for entry in entries:
        if entry in by_name.values():
            ordered.append((next_index, entry))
            next_index += 1
    return ordered


def slice_blob_entry(blob_path, entry, destination):
    remaining = entry["length"]
    with open(blob_path, "rb") as blob, open(destination, "wb") as target:
        blob.seek(entry["offset"])
        while remaining > 0:
            chunk = blob.read(min(COPY_CHUNK, remaining))
            if not chunk:
                fail(f"{blob_path.name}: unexpected end of file in {entry['name']}")
            target.write(chunk)
            remaining -= len(chunk)


def probe(path):
    out = run_tool(["ffprobe", "-v", "error", "-show_format", "-show_streams",
                    "-of", "json", str(path)])
    data = json.loads(out)
    audio = [s for s in data.get("streams", []) if s.get("codec_type") == "audio"]
    if not audio:
        fail(f"no audio stream in {path.name}")
    stream = audio[0]
    tags = {}
    for source in (data.get("format", {}).get("tags", {}),
                   stream.get("tags", {})):
        tags.update({key.upper(): value for key, value in source.items()})
    duration = float(stream.get("duration") or data["format"].get("duration") or 0)
    return {"codec": stream.get("codec_name"),
            "sample_rate": int(stream.get("sample_rate", 0)),
            "channels": int(stream.get("channels", 0)),
            "duration": duration, "tags": tags}


def encode_ima_adpcm(source, destination, channels, rate):
    destination.parent.mkdir(parents=True, exist_ok=True)
    partial = destination.with_name(destination.name + ".part")
    run_tool(["ffmpeg", "-v", "error", "-y", "-i", str(source), "-vn",
              "-ac", str(channels), "-ar", str(rate), "-acodec", "adpcm_ima_wav",
              "-f", "wav", str(partial)])
    verified = probe(partial)
    if verified["codec"] != "adpcm_ima_wav":
        fail(f"{destination.name}: output codec is {verified['codec']}")
    os.replace(partial, destination)
    return verified


def load_previous_manifest(path):
    try:
        return json.loads(path.read_text())
    except (OSError, ValueError):
        return {}


def convert_track(job):
    blob_path, entry, index, group, pdx_dir, work_dir, settings, stamp, previous, force = job
    relative = f"{group}/{index}.wav"
    destination = pdx_dir / relative
    cached = previous.get(relative)
    if (not force and cached and cached.get("settings") == settings
            and is_fresh(destination, stamp)):
        return cached["record"]
    ogg = work_dir / f"{group}_{index}.ogg"
    slice_blob_entry(blob_path, entry, ogg)
    try:
        info = probe(ogg)
        if info["codec"] != "vorbis":
            fail(f"{entry['name']}: not Ogg Vorbis (codec {info['codec']})")
        result = encode_ima_adpcm(ogg, destination, settings["channels"], settings["rate"])
    except BuildError as error:
        fail(f"track {entry['name']} (index {index}) failed to decode: {error}")
    finally:
        ogg.unlink(missing_ok=True)
    return {"index": index, "name": entry["name"].removeprefix("data/"),
            "source_size": entry["length"], "source_truncated": entry["truncated"],
            "duration": round(info["duration"], 3),
            "sample_rate": settings["rate"], "channels": settings["channels"],
            "source_sample_rate": info["sample_rate"],
            "source_channels": info["channels"], "tags": info["tags"],
            "output_duration": round(result["duration"], 3),
            "output": relative}


def convert_sound(job):
    source, pdx_dir, settings, stamp, previous, force = job
    relative = f"sounds/{source.stem}.wav"
    destination = pdx_dir / relative
    cached = previous.get(relative)
    if (not force and cached and cached.get("settings") == settings
            and is_fresh(destination, stamp)):
        return cached["record"]
    info = probe(source)
    result = encode_ima_adpcm(source, destination, settings["channels"], settings["rate"])
    return {"name": source.stem, "duration": round(info["duration"], 3),
            "source_sample_rate": info["sample_rate"],
            "source_channels": info["channels"],
            "sample_rate": settings["rate"], "channels": settings["channels"],
            "output_duration": round(result["duration"], 3), "output": relative}


def parse_position(text, rate):
    if SAMPLE_PATTERN.fullmatch(text):
        return int(text) / rate
    match = TIME_PATTERN.fullmatch(text)
    if match is None:
        return None
    hours, minutes, seconds = match.groups()
    if (hours is not None and int(minutes) >= 60) or float(seconds) >= 60:
        return None
    return int(hours or 0) * 3600 + int(minutes) * 60 + float(seconds)


def parse_samples(text):
    return int(text) if SAMPLE_PATTERN.fullmatch(text) else None


def parse_loop(tags, rate, duration):
    values = {}
    for key, value in tags.items():
        name = key.upper().replace("-", "").replace("_", "")
        if name in LOOP_TAGS:
            values[name] = value.strip()
    if "LOOPSTART" not in values or rate <= 0:
        return None
    start = parse_position(values["LOOPSTART"], rate)
    if start is None:
        return None
    length = 0
    if "LOOPLENGTH" in values:
        length = parse_samples(values["LOOPLENGTH"])
        if length is None:
            return None
    if "LOOPEND" in values:
        end = parse_position(values["LOOPEND"], rate)
        if end is None:
            return None
    elif "LOOPLENGTH" in values:
        end = start + length / rate
    else:
        end = duration
    if end <= start:
        return None
    return {"start": start, "end": end}


def attach_loops(tracks):
    for track in tracks:
        track["loop"] = parse_loop(track["tags"], track["source_sample_rate"], track["duration"])


def write_loop_files(pdx_dir, tracks):
    written = []
    for group in BLOBS:
        lines = [f"{t['index']} {t['loop']['start']:.6f} {t['loop']['end']:.6f}"
                 for t in tracks if t["loop"] and t["output"].startswith(f"{group}/")]
        path = pdx_dir / group / "loops.txt"
        if lines:
            path.write_text("\n".join(lines) + "\n")
            written.append(path)
        else:
            path.unlink(missing_ok=True)
    return written


def build_launcher(source, pdx_dir, stamp, force):
    if not source.is_file():
        print(f"warning: {source.name} not in data.zip, skipping launcher art", file=sys.stderr)
        return []
    launcher_dir = pdx_dir / "launcher"
    launcher_dir.mkdir(parents=True, exist_ok=True)
    outputs = []
    for name, width, height, top in LAUNCHER_IMAGES:
        destination = launcher_dir / name
        outputs.append(destination)
        # art/ holds launcher images drawn for this port (tools/make_card.py); they replace the ones derived from the game's icon
        art = Path(__file__).resolve().parent.parent / "art" / name
        if art.is_file():
            if force or not destination.is_file() or destination.stat().st_mtime < art.stat().st_mtime:
                shutil.copyfile(art, destination)
            continue
        if not force and is_fresh(destination, stamp):
            continue
        steps = []
        if top is not None:
            steps.append(f"crop=iw:iw*{height}/{width}:0:{top}")
        lum = "lum(X,Y)"
        tone = (f"if(gte({lum},{LAUNCHER_HIGH}),255,"
                f"if(gte({lum},{LAUNCHER_LOW}),255*eq(mod(X+Y,2),0),0))")
        steps += [f"scale={width}:{height}:flags=area", "format=gray",
                  f"geq=lum='{tone}'"]
        partial = destination.with_name(destination.name + ".part")
        run_tool(["ffmpeg", "-v", "error", "-y", "-i", str(source), "-vf", ",".join(steps),
                  "-frames:v", "1", "-pix_fmt", "monob", "-f", "image2", "-c:v", "png",
                  str(partial)])
        os.replace(partial, destination)
    # the animation the launcher plays while the card is selected
    lit = Path(__file__).resolve().parent.parent / "art" / "card-highlighted"
    if lit.is_dir():
        target = launcher_dir / "card-highlighted"
        shutil.rmtree(target, ignore_errors=True)
        shutil.copytree(lit, target)
        outputs += sorted(target.iterdir())
    return outputs


SELF_TEST_CASES = (
    ({"LOOPSTART": "44100", "LOOPLENGTH": "88200"}, 44100, 10.0, {"start": 1.0, "end": 3.0}),
    ({"LOOP-START": "0:01.5", "LOOP_END": "0:03.25"}, 44100, 10.0, {"start": 1.5, "end": 3.25}),
    ({"LOOP_START": "1:00.0"}, 48000, 90.0, {"start": 60.0, "end": 90.0}),
    ({"LOOPSTART": "96000", "LOOPEND": "144000"}, 48000, 10.0, {"start": 2.0, "end": 3.0}),
    ({"LOOPSTART": "-5"}, 44100, 10.0, None),
    ({"LOOPSTART": "12:x"}, 44100, 10.0, None),
    ({"LOOPSTART": "10", "LOOPEND": "5"}, 44100, 10.0, None),
    ({"LOOPSTART": "0", "LOOPLENGTH": "-1"}, 44100, 10.0, None),
    ({"TITLE": "Intermission"}, 44100, 10.0, None),
)


def run_self_test():
    failures = 0
    for tags, rate, duration, expected in SELF_TEST_CASES:
        result = parse_loop(tags, rate, duration)
        passed = result == expected
        failures += not passed
        print(f"{'ok  ' if passed else 'FAIL'} {tags} rate={rate} duration={duration} -> {result}")
    print(f"{len(SELF_TEST_CASES) - failures}/{len(SELF_TEST_CASES)} passed")
    return 1 if failures else 0


def directory_size(path):
    return sum(p.stat().st_size for p in path.rglob("*") if p.is_file())


def human_size(count):
    return f"{count / (1024 * 1024):.1f} MiB"


def parse_arguments(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data-zip", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--self-test", action="store_true",
                        help="check the loop tag parser and exit")
    parser.add_argument("--music-channels", type=int, choices=(1, 2), default=1)
    parser.add_argument("--music-rate", type=int, default=22050)
    parser.add_argument("--sfx-rate", type=int, default=44100)
    parser.add_argument("--glyph-letters", action="store_true",
                        help="button glyphs as plain white letters instead of key caps")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args(argv)
    if not args.self_test and (args.data_zip is None or args.out is None):
        parser.error("--data-zip and --out are required")
    return args


def build(args):
    if not args.data_zip.is_file():
        fail(f"data.zip not found: {args.data_zip}")
    require_tool("ffmpeg")
    require_tool("ffprobe")
    out = args.out.resolve()
    pdx_dir, raw_dir, work_dir = out / "pdxsrc", out / "raw", out / ".work"
    manifest_path = out / "manifest.json"
    shutil.rmtree(work_dir, ignore_errors=True)
    work_dir.mkdir(parents=True)
    stamp = max(args.data_zip.stat().st_mtime_ns, SCRIPT.stat().st_mtime_ns)
    previous = load_previous_manifest(manifest_path).get("cache", {})
    music_settings = {"channels": args.music_channels, "rate": args.music_rate}
    sfx_settings = {"channels": 1, "rate": args.sfx_rate}

    try:
        sounds, blobs, raw_count = extract_zip(
            args.data_zip, raw_dir, work_dir, stamp, args.force)
        if BLOBS["music"] not in blobs:
            fail(f"{BLOBS['music']} missing from {args.data_zip}")
        if not sounds:
            fail(f"no sounds/*.wav found in {args.data_zip}")
        shutil.rmtree(raw_dir / "fonts", ignore_errors=True)
        font_graphics = repo_files(DESKTOP / "fonts", {".png", ".fontmeta"})
        font_licenses = repo_files(DESKTOP / "fonts", {".txt"})
        copy_files_if_changed(font_graphics, raw_dir / "graphics", args.force, args)
        licenses = copy_files_if_changed(font_licenses, raw_dir / "licenses", args.force)
        copy_tree_if_newer(DESKTOP / "lang", raw_dir / "lang", stamp, args.force)
        brighten_tower_background(raw_dir)
        shrink_rgba_pngs(raw_dir)
        make_mini_fonts(raw_dir)
        store_pngs(raw_dir)

        track_jobs = []
        for group, blob_name in BLOBS.items():
            if blob_name not in blobs:
                continue
            entries = read_blob_entries(blobs[blob_name])
            for index, entry in assign_track_indexes(entries):
                track_jobs.append((blobs[blob_name], entry, index, group, pdx_dir,
                                   work_dir, music_settings, stamp, previous, args.force))
        sound_jobs = [(path, pdx_dir, sfx_settings, stamp, previous, args.force)
                      for path in sounds]

        with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
            track_futures = [pool.submit(convert_track, job) for job in track_jobs]
            sound_futures = [pool.submit(convert_sound, job) for job in sound_jobs]
            tracks = [future.result() for future in track_futures]
            sound_records = [future.result() for future in sound_futures]
    finally:
        shutil.rmtree(work_dir, ignore_errors=True)

    attach_loops(tracks)
    outputs = {
        "launcher": relative_names(build_launcher(raw_dir / "VVVVVV.png", pdx_dir, stamp,
                                                  args.force), out),
        "licenses": relative_names(licenses, out),
        "loop_files": relative_names(write_loop_files(pdx_dir, tracks), out),
    }
    write_manifest(manifest_path, pdx_dir, raw_dir, tracks, sound_records,
                   music_settings, sfx_settings, track_jobs, sound_jobs, outputs)
    print_summary(tracks, sound_records, pdx_dir, raw_dir, raw_count, outputs)


def relative_names(paths, root):
    return [path.relative_to(root).as_posix() for path in paths]


def write_manifest(path, pdx_dir, raw_dir, tracks, sounds, music_settings,
                   sfx_settings, track_jobs, sound_jobs, outputs):
    cache = {}
    for job, record in zip(track_jobs, tracks):
        cache[record["output"]] = {"settings": music_settings, "record": record}
    for job, record in zip(sound_jobs, sounds):
        cache[record["output"]] = {"settings": sfx_settings, "record": record}
    music = [t for t in tracks if t["output"].startswith("music/")]
    manifest = {
        "music": music,
        "mmmmmm": [t for t in tracks if t["output"].startswith("mmmmmm/")],
        "sounds": sounds,
        "loops": [{"output": t["output"], **t["loop"]} for t in tracks if t["loop"]],
        **outputs,
        "totals": {
            "music_tracks": len(music),
            "mmmmmm_tracks": len(tracks) - len(music),
            "sounds": len(sounds),
            "music_duration": round(sum(t["duration"] for t in tracks), 3),
            "sound_duration": round(sum(s["duration"] for s in sounds), 3),
            "pdxsrc_bytes": directory_size(pdx_dir),
            "raw_bytes": directory_size(raw_dir),
        },
        "cache": cache,
    }
    path.write_text(json.dumps(manifest, indent=1))


def print_summary(tracks, sounds, pdx_dir, raw_dir, raw_count, outputs):
    seconds = sum(t["duration"] for t in tracks)
    print(f"tracks: {len(tracks)}, total music duration {int(seconds // 60)}m{seconds % 60:04.1f}s")
    print(f"sounds: {len(sounds)}, raw files from zip: {raw_count}")
    looped = len([t for t in tracks if t["loop"]])
    print(f"loops: {looped} tracks, files: {', '.join(outputs['loop_files']) or 'none'}")
    print(f"launcher: {', '.join(outputs['launcher']) or 'skipped'}")
    print(f"licenses: {', '.join(outputs['licenses']) or 'none'}")
    print(f"pdxsrc: {human_size(directory_size(pdx_dir))}")
    print(f"raw:    {human_size(directory_size(raw_dir))}")


def main(argv=None):
    args = parse_arguments(argv)
    if args.self_test:
        return run_self_test()
    try:
        build(args)
    except BuildError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
