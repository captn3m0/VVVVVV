import re, sys

lines = [l.rstrip("\n") for l in open(sys.argv[1])]
segs, cur, order = {}, None, []
for l in lines:
    m = re.match(r"\[log\] \[test\] STEP (\w+)", l) or re.match(r"\[test\] STEP (\w+)", l)
    if m:
        cur = m.group(1)
        segs[cur] = []
        order.append(cur)
    elif cur is not None and l.startswith("[snd]"):
        segs[cur].append(l[6:])

bad = 0


def check(cond, msg):
    global bad
    if not cond:
        bad += 1
        print("FAIL:", msg)


def subseq(seg, pats):
    i = 0
    for l in seg:
        if i < len(pats) and re.search(pats[i], l):
            i += 1
    return i == len(pats)


def count(seg, pat):
    return sum(1 for l in seg if re.search(pat, l))


check(not any("FAIL" in l for l in lines), "driver reported FAIL")
check(any("DONE failed=0" in l for l in lines), "driver did not finish cleanly")
check(order == ["init", "play4", "fadedone4", "nicechanged", "pause", "resumefade", "resumed", "play0", "ended0",
                "effects9", "pauseef", "resumeef", "effectspaused", "resumeef2", "loops", "loop5", "loop2",
                "destroy", "reinit", "destroy2"], f"steps seen {order}")

s = segs.get("init", [])
check(count(s, r"^sample load sounds/\w+ -> ok") == 27 and count(s, r"^sample load sounds/rescue -> missing") == 1, "init loads 28 sounds, missing one kept")
check(count(s, r"^sampleplayer new") == 8 and count(s, r"^fileplayer new") == 1, "init creates 8 voices and 1 fileplayer")
check(count(s, r"fileplayer play|fileplayer load") == 0, "init does not touch music files")

s = segs.get("play4", [])
check(subseq(s, [r"fileplayer load music/4 -> ok", r"setBufferLength music/4 2\.00", r"setOffset music/4 0\.000",
                 r"setVolume music/4 0\.00 0\.00", r"fileplayer play music/4 repeat=0 -> 1"]), "play4 order: load, buffer, volume 0 before play, loop")

s = segs.get("fadedone4", []) + segs.get("nicechanged", [])
vols = [float(m.group(1)) for l in segs.get("play4", []) + s for m in [re.search(r"setVolume music/4 ([\d.]+)", l)] if m]
for i, a in enumerate(lines):
    if re.search(r"fileplayer setOffset \S+ 0\.000", a):
        window = []
        for b in lines[i + 1:]:
            if "fileplayer play" in b:
                break
            window.append(b)
        check(any(re.search(r"fileplayer setVolume \S+ 0\.00 0\.00", b) for b in window), "loaded track silent before play: " + a)
check(subseq(s, [r"fileplayer pause music/4", r"fileplayer stop music/4",
                 r"fileplayer load music/1 -> ok", r"fileplayer play music/1 repeat=0"]), "niceplay: fade to 0, pause, stop, load next, play looping")
fade = [float(m.group(1)) for l in s for m in [re.search(r"setVolume music/4 ([\d.]+)", l)] if m]
check(fade and fade == sorted(fade, reverse=True), "fade-out volume monotonically falls")
check(count(s, r"setVolume music/1") >= 1 and [float(re.search(r"music/1 ([\d.]+)", l).group(1)) for l in s if "setVolume music/1" in l][0] == 0.0, "next track starts at volume 0")

s = segs.get("pause", [])
check(subseq(s, [r"fileplayer pause music/1"]) and count(s, r"load|stop") == 0, "pause only pauses")
s = segs.get("resumefade", [])
check(count(s, r"fileplayer play music/1 repeat=0") == 1 and count(s, r"load|setOffset") == 0, "resume plays without reload or seek")
s = segs.get("resumed", [])
check(subseq(s, [r"fileplayer pause music/1", r"fileplayer play music/1 repeat=0"]) and count(s, "load") == 0, "haltdasmusik+resume pause then play")

s = segs.get("play0", [])
check(subseq(s, [r"fileplayer stop music/1", r"fileplayer load music/0 -> ok", r"fileplayer setVolume music/0 0\.00 0\.00", r"fileplayer play music/0 repeat=1 -> 1", r"fileplayer setVolume music/0 1\.00"]), "track 0 plays once at full volume")
s = segs.get("ended0", [])
check(count(s, r"fileplayer music/0 finished") == 0, "end happens before ended0 marker")
check(count(segs.get("play0", []), r"fileplayer music/0 finished") == 1, "track 0 finished once")
check(count(s, r"fileplayer pause music/0") == 1 and count(s, r"fileplayer play") == 0, "pause/resume after natural end does not restart")

s = segs.get("effects9", [])
check(count(s, r"^sampleplayer play sounds/jump repeat=1") == 8 and count(s, r"^sampleplayer play sounds/coin") == 0, "nine overlapping effects: 8 voices, ninth and coin dropped")
check(count(s, r"sampleplayer setSample") == 8, "setSample per started voice")
s = segs.get("pauseef", [])
check(count(s, r"sampleplayer setPaused sounds/jump 1") == 8 and count(s, r"finished") == 0, "pauseef pauses 8 voices; nothing finishes")
s = segs.get("resumeef", [])
check(count(s, r"sampleplayer setPaused sounds/jump 0") == 8, "resumeef resumes the same 8")
check(count(s, r"sampleplayer sounds/jump finished") == 8, "all 8 finish after resume")
s = segs.get("effectspaused", [])
check(count(s, r"^sampleplayer play") == 3 and count(s, r"setPaused \S+ 1") == 2, "idle voice plays during pause; only the two busy were paused")
s = segs.get("resumeef2", [])
check(count(s, r"setPaused \S+ 0") == 2, "resume only those two")

check(subseq(segs.get("loops", []), [r"fileplayer load music/3", r"setLoopRange music/3 1\.500 3\.000", r"fileplayer play music/3 repeat=0"]), "loop range from loops.txt applied before play")
check(subseq(segs.get("loop5", []), [r"fileplayer load music/5", r"setLoopRange music/5 0\.500 5\.000", r"fileplayer play music/5 repeat=0"]), "loop end defaults to file length")
check(subseq(segs.get("loop2", []), [r"fileplayer load music/2", r"setLoopRange music/2 0\.000 5\.000", r"fileplayer play music/2 repeat=0"]), "range cleared for tracks without one")

s = segs.get("destroy", [])
check(count(s, r"^sampleplayer free") == 8 and count(s, r"^sample free") == 27 and count(s, r"^fileplayer free") == 1, "destroy frees 8 voices, 27 samples, the fileplayer")
check(subseq(s, [r"fileplayer stop"]), "destroy stops music")
s = segs.get("reinit", [])
check(count(s, r"^sampleplayer new") == 8 and count(s, r"^sample load .* -> ok") == 27 and count(s, r"^fileplayer new") == 1, "second init rebuilds everything")
check(subseq(s, [r"fileplayer load music/6 -> ok", r"fileplayer play music/6 repeat=0", r"sampleplayer play sounds/jump repeat=1"]), "playable after re-init")
s = segs.get("destroy2", [])
check(count(s, r"^sampleplayer free") == 8 and count(s, r"^sample free") == 27 and count(s, r"^fileplayer free") == 1, "second destroy balances")

print("check.py:", "FAILED" if bad else "OK", f"({bad} failures)")
sys.exit(1 if bad else 0)
