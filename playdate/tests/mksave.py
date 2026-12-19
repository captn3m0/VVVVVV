#!/usr/bin/env python3
"""Craft VVVVVV save files: mksave.py DIR [--room X Y] [--pos X Y] [--kind q|t] ..."""
import argparse, os

ap = argparse.ArgumentParser()
ap.add_argument("dir")
ap.add_argument("--room", type=int, nargs=2, default=[104, 105], help="saverx savery (100-based)")
ap.add_argument("--pos", type=int, nargs=2, default=[148, 161])
ap.add_argument("--gc", type=int, default=0)
ap.add_argument("--dir-facing", type=int, default=1, dest="facing")
ap.add_argument("--kind", default="q", help="q for qsave, t for tsave, qt for both")
ap.add_argument("--flags", default="", help="comma list of flag indexes to set")
ap.add_argument("--crew", default="1,1,1,1,1,1")
ap.add_argument("--explore", action="store_true", help="mark the whole map explored")
ap.add_argument("--trinkets", type=int, default=0)
ap.add_argument("--song", type=int, default=1)
ap.add_argument("--finalmode", type=int, default=0)
ap.add_argument("--teleportscript", default="")
ap.add_argument("--unlock", default="", help="comma list of unlock indexes, or all")
ap.add_argument("--lang", default="en")
ap.add_argument("--set", action="append", default=[], help="settings tag=value")
ap.add_argument("--no-settings", action="store_true")
a = ap.parse_args()

def lst(vals):
    return "".join("%d," % v for v in vals)

flags = [0] * 100
for f in filter(None, a.flags.split(",")):
    flags[int(f)] = 1
world = [1 if a.explore else 0] * 400
crew = [int(v) for v in a.crew.split(",")]
save = """<?xml version="1.0" encoding="UTF-8"?>
<Save>
    <!-- Save file -->
    <Data>
        <worldmap>%s</worldmap>
        <flags>%s</flags>
        <crewstats>%s</crewstats>
        <collect>%s</collect>
        <savex>%d</savex>
        <savey>%d</savey>
        <saverx>%d</saverx>
        <savery>%d</savery>
        <savegc>%d</savegc>
        <savedir>%d</savedir>
        <savepoint>0</savepoint>
        <trinkets>%d</trinkets>
        <currentsong>%d</currentsong>
        <showtargets>0</showtargets>
        <teleportscript>%s</teleportscript>
        <companion>0</companion>
        <lastsaved>0</lastsaved>
        <supercrewmate>0</supercrewmate>
        <scmprogress>0</scmprogress>
        <frames>0</frames>
        <seconds>30</seconds>
        <minutes>5</minutes>
        <hours>0</hours>
        <deathcounts>3</deathcounts>
        <totalflips>10</totalflips>
        <hardestroom>Welcome Aboard</hardestroom>
        <hardestroomdeaths>0</hardestroomdeaths>
        <hardestroom_x>13</hardestroom_x>
        <hardestroom_y>5</hardestroom_y>
        <hardestroom_specialname>0</hardestroom_specialname>
        <hardestroom_finalstretch>0</hardestroom_finalstretch>
        <finalmode>%d</finalmode>
        <finalstretch>0</finalstretch>
        <summary>Crafted, 5:30</summary>
    </Data>
</Save>
""" % (lst(world), lst(flags), lst(crew), lst([1 if i < a.trinkets else 0 for i in range(100)]),
       a.pos[0], a.pos[1], a.room[0], a.room[1], a.gc, a.facing, a.trinkets, a.song,
       a.teleportscript, a.finalmode)
sv = os.path.join(a.dir, "saves")
os.makedirs(sv, exist_ok=True)
if "q" in a.kind:
    open(os.path.join(sv, "qsave.vvv"), "w").write(save)
if "t" in a.kind:
    open(os.path.join(sv, "tsave.vvv"), "w").write(save)

unlock = [0] * 25
if a.unlock == "all":
    unlock = [1] * 25
else:
    for u in filter(None, a.unlock.split(",")):
        unlock[int(u)] = 1
opts = dict(fullscreen=1, stretch=2, useLinearFilter=0, window_display=0, window_width=320, window_height=240,
            noflashingmode=0, colourblindmode=0, setflipmode=0, invincibility=0, slowdown=30,
            advanced_smoothing=0, usingmmmmmm=0, ghostsenabled=0, coords0=0, skipfakeload=0, disablepause=0,
            disableaudiopause=0, notextoutline=0, translucentroomname=0, over30mode=0, inputdelay=0,
            glitchrunnermode="", showingametimer=0, vsync=1, musicvolume=256, soundvolume=256,
            separate_interact=0, controllerSensitivity=2, lang=a.lang, lang_set=2, english_sprites=0,
            new_level_font="", roomname_translator=0, checkpoint_saving=1, flipButton=0, enterButton=3,
            escButton=1, restartButton=10, interactButton=2)
for kv in a.set:
    k, v = kv.split("=", 1)
    opts[k] = v
body = "".join("        <%s>%s</%s>\n" % (k, v, k) for k, v in opts.items())
if not a.no_settings:
    open(os.path.join(sv, "settings.vvv"), "w").write(
        '<?xml version="1.0" encoding="UTF-8"?>\n<Settings>\n    <Data>\n%s    </Data>\n</Settings>\n' % body)
stats = ("        <unlock>%s</unlock>\n        <unlocknotify>%s</unlocknotify>\n"
         "        <besttimes>-1,-1,-1,-1,-1,-1,</besttimes>\n        <bestframes>-1,-1,-1,-1,-1,-1,</bestframes>\n"
         "        <besttrinkets>-1,-1,-1,-1,-1,-1,</besttrinkets>\n        <bestlives>-1,-1,-1,-1,-1,-1,</bestlives>\n"
         "        <bestrank>-1,-1,-1,-1,-1,-1,</bestrank>\n        <bestgamedeaths>-1</bestgamedeaths>\n"
         "        <stat_trinkets>0</stat_trinkets>\n        <swnbestrank>0</swnbestrank>\n        <swnrecord>0</swnrecord>\n"
         % (lst(unlock), lst(unlock)))
open(os.path.join(sv, "unlock.vvv"), "w").write(
    '<?xml version="1.0" encoding="UTF-8"?>\n<Save>\n    <Data>\n%s%s    </Data>\n</Save>\n' % (stats, body))
