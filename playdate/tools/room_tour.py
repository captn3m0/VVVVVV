#!/usr/bin/env python3
# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow"]
# ///
"""Capture 1-bit and pre-dither gray frames of chosen VVVVVV rooms under playghost, via crafted saves."""
import argparse
import random
import re
import shutil
import subprocess
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT.parent / "desktop_version" / "src"
LOAD_WAIT = 110
START_WAIT = 45
KEY_GAP = 15
SOLID = lambda t: t == 1 or 80 <= t < 680
SPIKE = lambda t: 6 <= t <= 9
SETTINGS = """<?xml version="1.0" encoding="UTF-8"?>
<Settings>
    <Data>
        <fullscreen>1</fullscreen>
        <stretch>2</stretch>
        <useLinearFilter>0</useLinearFilter>
        <window_display>0</window_display>
        <window_width>320</window_width>
        <window_height>240</window_height>
        <noflashingmode>0</noflashingmode>
        <colourblindmode>0</colourblindmode>
        <setflipmode>0</setflipmode>
        <invincibility>0</invincibility>
        <slowdown>30</slowdown>
        <advanced_smoothing>0</advanced_smoothing>
        <usingmmmmmm>0</usingmmmmmm>
        <ghostsenabled>0</ghostsenabled>
        <coords0>0</coords0>
        <skipfakeload>1</skipfakeload>
        <disablepause>0</disablepause>
        <disableaudiopause>0</disableaudiopause>
        <notextoutline>0</notextoutline>
        <translucentroomname>0</translucentroomname>
        <over30mode>0</over30mode>
        <inputdelay>0</inputdelay>
        <glitchrunnermode></glitchrunnermode>
        <showingametimer>0</showingametimer>
        <vsync>1</vsync>
        <musicvolume>256</musicvolume>
        <soundvolume>256</soundvolume>
        <separate_interact>0</separate_interact>
        <controllerSensitivity>2</controllerSensitivity>
        <lang>en</lang>
        <lang_set>2</lang_set>
        <english_sprites>0</english_sprites>
        <new_level_font></new_level_font>
        <roomname_translator>0</roomname_translator>
        <checkpoint_saving>1</checkpoint_saving>
        <flipButton>0</flipButton>
        <enterButton>3</enterButton>
        <escButton>1</escButton>
        <restartButton>10</restartButton>
        <interactButton>2</interactButton>
    </Data>
</Settings>
"""
UNLOCK = SETTINGS.replace("Settings>", "Save>")

QSAVE = """<?xml version="1.0" encoding="UTF-8"?>
<Save>
    <Data>
        <worldmap>{worldmap}</worldmap>
        <flags>{flags}</flags>
        <crewstats>{crewstats}</crewstats>
        <collect>0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,</collect>
        <savex>{savex}</savex>
        <savey>{savey}</savey>
        <saverx>{saverx}</saverx>
        <savery>{savery}</savery>
        <savegc>{savegc}</savegc>
        <savedir>1</savedir>
        <savepoint>0</savepoint>
        <trinkets>{trinkets}</trinkets>
        <currentsong>-1</currentsong>
        <showtargets>0</showtargets>
        <teleportscript></teleportscript>
        <companion>0</companion>
        <lastsaved>0</lastsaved>
        <supercrewmate>0</supercrewmate>
        <scmprogress>0</scmprogress>
        <frames>4</frames>
        <seconds>36</seconds>
        <minutes>0</minutes>
        <hours>0</hours>
        <deathcounts>0</deathcounts>
        <totalflips>4</totalflips>
        <hardestroom>Welcome Aboard</hardestroom>
        <hardestroomdeaths>0</hardestroomdeaths>
        <hardestroom_x>13</hardestroom_x>
        <hardestroom_y>5</hardestroom_y>
        <hardestroom_specialname>0</hardestroom_specialname>
        <hardestroom_finalstretch>0</hardestroom_finalstretch>
        <finalmode>{finalmode}</finalmode>
        <finalstretch>{finalstretch}</finalstretch>
        <summary>Space Station, 0:36</summary>
    </Data>
</Save>
"""
ROOM_FILES = {"SS": "Spacestation2", "Lab": "Labclass", "Warp": "WarpClass", "Final": "Finalclass", "Other": "Otherlevel"}
SPAWN_PRESS = "wait %d\n" % LOAD_WAIT + ("press a 3\nwait %d\n" % KEY_GAP) * 4


def world_coords(src, x, y):
    if src == "SS":
        return x - 38, y - 36
    if src == "Lab":
        return x - 48, (y - 54 if y >= 54 else y - 34)
    if src == "Warp":
        return x - 36, y - 49
    return x, y


def load_rooms():
    rooms = {}
    for src, stem in ROOM_FILES.items():
        text = (SRC / (stem + ".cpp")).read_text()
        parts = re.split(r"\n\s*case rn\((\d+),(\d+)\):", text)
        for i in range(1, len(parts), 3):
            body = parts[i + 2]
            m = re.search(r"contents\[\] = \{([^}]*)\}", body)
            if not m:
                continue
            ents = []
            for e in re.findall(r"createentity\(([^)]*)\)", body):
                try:
                    ents.append([int(v) for v in e.split(",")])
                except ValueError:
                    pass
            names = re.findall(r'roomname = "([^"]*)"', body)
            key = (src,) + world_coords(src, int(parts[i]), int(parts[i + 1]))
            rooms[key] = {"tiles": [int(v) for v in re.findall(r"\d+", m.group(1))], "ents": ents, "name": names[-1] if names else ""}
    return rooms


def stand_spots(tiles):
    spots = []
    for r in range(4, 30):
        for c in range(1, 38):
            floor = all(SOLID(tiles[r * 40 + c + k]) for k in (0, 1))
            clear = all(not SOLID(tiles[(r - j) * 40 + c + k]) and not SPIKE(tiles[(r - j) * 40 + c + k]) for j in (1, 2, 3) for k in (0, 1))
            if floor and clear:
                spots.append((c * 8 - 4, r * 8 - 24))
    return spots


def pick_spawn(room, target, stand=False):
    tx, ty = target if target else (160, 120)
    checks = [e for e in room["ents"] if len(e) >= 3 and e[2] == 10]
    if target is None and checks and not stand:
        e = min(checks, key=lambda e: (e[0] - tx) ** 2 + (e[1] - ty) ** 2)
        return (e[0] - 4, e[1] - 2, 1) if (e[3] if len(e) > 3 else 0) == 1 else (e[0] - 4, e[1] - 7, 0)
    spots = stand_spots(room["tiles"])
    if not spots:
        return 160, 100, 0
    x, y = min(spots, key=lambda s: (s[0] + 4 - tx) ** 2 + (s[1] + 24 - ty) ** 2)
    return x, y, 0


def save_xml(spawn, rx, ry, explored, flags, crew, finalmode, finalstretch):
    return QSAVE.format(
        worldmap="".join(f"{v}," for v in explored),
        flags="".join(f"{flags.get(i, 0)}," for i in range(100)),
        crewstats="".join(f"{v}," for v in crew),
        savex=spawn[0], savey=spawn[1], saverx=rx, savery=ry, savegc=spawn[2], trinkets=0,
        finalmode=int(finalmode), finalstretch=int(finalstretch),
    )


def explored_part(rooms):
    rng = random.Random(7)
    grid = [0] * 400
    for (src, x, y) in rooms:
        if src != "Final" and 0 <= x < 20 and 0 <= y < 20 and rng.random() < 0.7:
            grid[y * 20 + x] = 1
    return grid


def scenes():
    pause = "menu pause\nwait 25\n"
    return [
        dict(name="ss1_welcome_aboard", room=("SS", 13, 5)),
        dict(name="ss1_solitude", room=("SS", 15, 5)),
        dict(name="ss1_frown_upside_down", room=("SS", 11, 5)),
        dict(name="ss1_boldly_to_go", room=("SS", 11, 13)),
        dict(name="ss1_linear_collider", room=("SS", 13, 3)),
        dict(name="ss1_solution_dilution", room=("SS", 13, 10)),
        dict(name="ss2_conveyor", room=("SS", 11, 11)),
        dict(name="ss2_platforms", room=("SS", 12, 4)),
        dict(name="ss2_disappearing", room=("SS", 14, 13)),
        dict(name="ss2_trench_trinket", room=("SS", 13, 6)),
        dict(name="lab_foosball", room=("Lab", 2, 1)),
        dict(name="lab_merge", room=("Lab", 3, 0)),
        dict(name="lab_forgive_me", room=("Lab", 1, 1)),
        dict(name="lab_worth_the_challenge", room=("Lab", 2, 18)),
        dict(name="warp_twinmaker", room=("Warp", 15, 0)),
        dict(name="warp_green_dudes", room=("Warp", 14, 0)),
        dict(name="warp_time_to_get_serious", room=("Warp", 18, 0)),
        dict(name="warp_red_pill", room=("Warp", 15, 2)),
        dict(name="final_vwitched", room=("Final", 46, 51)),
        dict(name="final_diy_repair", room=("Final", 41, 52)),
        dict(name="final_cosmic_creepers", room=("Final", 47, 52)),
        dict(name="final_colours_a", room=("Final", 48, 56), stretch=True, stand=True),
        dict(name="final_colours_b", room=("Final", 48, 56), stretch=True, stand=True, wait=330),
        dict(name="final_colours_c", room=("Final", 44, 56), stretch=True, stand=True, wait=165),
        dict(name="over_a", room=("Other", 12, 1)),
        dict(name="over_b", room=("Other", 11, 9)),
        dict(name="over_e", room=("Other", 13, 14)),
        dict(name="warp_outer_space", room=("Warp", 13, 0), target_ent=15),
        dict(name="lab_why_so_blue", room=("Lab", 3, 4), target_ent=18),
        dict(name="over_c", room=("Other", 11, 17)),
        dict(name="over_d", room=("Other", 5, 8)),
        dict(name="ship_green_violet", room=("Other", 3, 10), target=(20, 170), crew=[1, 1, 1, 1, 1, 1]),
        dict(name="ship_yellow", room=("Other", 3, 11), target=(20, 170), crew=[1, 1, 1, 1, 1, 1]),
        dict(name="ship_red", room=("Other", 4, 11), target=(280, 170), crew=[1, 1, 1, 1, 1, 1]),
        dict(name="cutscene_red", room=("Other", 4, 11), target=(120, 170), crew=[1, 1, 1, 1, 1, 1], act="press b 3\nwait 45\n"),
        dict(name="cutscene_yellow", room=("Other", 3, 11), target=(190, 130), crew=[1, 1, 1, 1, 1, 1], act="press b 3\nwait 45\n"),
        dict(name="terminal_open", room=("Other", 0, 0), target_ent=20, act="press b 3\nwait 45\n"),
        dict(name="teleporter", room=("Other", 13, 2), target_ent=14),
        dict(name="trinket_ss", room=("SS", 14, 4), target_ent=9),
        dict(name="trinket_overworld", room=("Other", 3, 2)),
        dict(name="tower_a", tower=(152, 3552 - 7, 0), wait=20),
        dict(name="tower_b", tower=(152, 3552 - 7, 0), wait=20, act="press a 3\nwait 14\n"),
        dict(name="tower_c", tower=(24, 4216 - 7, 0), wait=20, act="press a 3\nwait 20\n"),
        dict(name="map_screen", room=("SS", 13, 5), map_part=True, act="press b 3\nwait 40\n", wait=30),
        dict(name="map_crew", room=("SS", 13, 5), map_part=True, crew=[1, 1, 1, 1, 1, 1], act="press b 3\nwait 40\npress right 3\nwait 30\n", wait=30),
        dict(name="map_stats", room=("SS", 13, 5), map_part=True, act="press b 3\nwait 40\npress right 3\nwait 30\npress right 3\nwait 30\n", wait=30),
        dict(name="pause_menu", room=("SS", 13, 5), act=pause),
    ]


def build_scene(sc, rooms, data_dir):
    explored = [0] * 400
    flags = dict(sc.get("flags", {}))
    final = False
    rx = ry = None
    if "tower" in sc:
        spawn = sc["tower"]
        rx, ry = 109, 105
        explored[105 * 0 + 9] = 1
    else:
        src, x, y = sc["room"]
        room = rooms[sc["room"]]
        target = sc.get("target")
        if sc.get("target_ent"):
            target = next((e[0], e[1]) for e in room["ents"] if len(e) >= 3 and e[2] == sc["target_ent"])
        spawn = pick_spawn(room, target, sc.get("stand", False) or "target_ent" in sc)
        final = src == "Final"
        rx, ry = (x, y) if final else (100 + x, 100 + y)
        if not final:
            explored[y * 20 + x] = 1
    if sc.get("map_part"):
        explored = explored_part(rooms)
        flags[42] = 1
    saves = data_dir / "saves"
    saves.mkdir(parents=True, exist_ok=True)
    crew = sc.get("crew", [1, 0, 0, 0, 0, 0])
    xml = save_xml(spawn, rx, ry, explored, flags, crew, final, sc.get("stretch", False))
    (saves / "qsave.vvv").write_text(xml)
    (saves / "settings.vvv").write_text(SETTINGS)
    (saves / "unlock.vvv").write_text(UNLOCK)
    wait = START_WAIT + sc.get("wait", 15)
    shots = f"wait {wait}\nshot {sc['name']}\ngray {sc['name']}\n"
    act = sc.get("act", "")
    if act and not sc.get("act_first"):
        shots = f"wait {wait}\n" + act + f"shot {sc['name']}\ngray {sc['name']}\n"
    (data_dir / "autotest.txt").write_text(SPAWN_PRESS + shots + "quit\n")
    return spawn


def run_scene(args, sc, rooms):
    data_dir = args.work / sc["name"]
    shutil.rmtree(data_dir, ignore_errors=True)
    data_dir.mkdir(parents=True)
    spawn = build_scene(sc, rooms, data_dir)
    cmd = [str(args.playghost), "--pdx", str(args.pdx), "--data", str(data_dir), "--frames", "3000", "--shots", str(data_dir / "png"), "--quiet-sound"]
    done = subprocess.run(cmd, capture_output=True, text=True)
    if done.returncode != 0:
        return sc["name"], spawn, f"playghost exit {done.returncode}: {done.stderr[-300:]}"
    shots = data_dir / "shots"
    (args.out / "gray").mkdir(parents=True, exist_ok=True)
    (args.out / "lcd").mkdir(parents=True, exist_ok=True)
    pbm = shots / (sc["name"] + ".pbm")
    pgm = shots / (sc["name"] + ".pgm")
    if not pbm.exists() or not pgm.exists():
        return sc["name"], spawn, "no frames written"
    img = Image.frombytes("1", (400, 240), pbm.read_bytes()[11:])
    ImageOps.invert(img.convert("L")).save(args.out / "lcd" / (sc["name"] + ".png"))
    shutil.copyfile(pgm, args.out / "gray" / (sc["name"] + ".pgm"))
    return sc["name"], spawn, "ok"


def histogram_line(path):
    data = path.read_bytes()[15:]
    counts = Counter(data)
    total = len(data)
    top = ", ".join(f"{v}:{100.0 * n / total:.0f}%" for v, n in counts.most_common(5))
    return top


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--pdx", type=Path, default=ROOT / "build/VVVVVV.pdx")
    ap.add_argument("--playghost", type=Path, default=ROOT / "playghost/playghost")
    ap.add_argument("--out", type=Path, default=ROOT / "build/review/tone")
    ap.add_argument("--work", type=Path, default=ROOT / "build/tour")
    ap.add_argument("--only", default="", help="comma separated scene names")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--histogram", action="store_true", help="print the five most common gray values per scene")
    args = ap.parse_args()
    rooms = load_rooms()
    chosen = [s for s in scenes() if not args.only or s["name"] in args.only.split(",")]
    if args.list:
        for s in chosen:
            print(s["name"], s.get("room") or "tower", rooms[s["room"]]["name"] if "room" in s else "")
        return
    args.work.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = list(pool.map(lambda s: run_scene(args, s, rooms), chosen))
    labels = {s["name"]: "{} {}{}".format(s["room"][0] if "room" in s else "Tower", rooms[s["room"]]["name"] if "room" in s else "", " %s,%s" % s["room"][1:] if "room" in s else "") for s in chosen}
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "labels.tsv").write_text("".join(f"{n}\t{t.strip()}\n" for n, t in labels.items()))
    bad = 0
    for name, spawn, status in results:
        print(f"{name:28s} spawn={spawn} {status}")
        bad += status != "ok"
        if args.histogram and status == "ok":
            print("   ", histogram_line(args.out / "gray" / (name + ".pgm")))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
