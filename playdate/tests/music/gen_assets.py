import os, sys

out = sys.argv[1]
names = ["jump", "jump2", "hurt", "souleyeminijingle", "coin", "save", "crumble", "vanish", "blip",
         "preteleport", "teleport", "crew1", "crew2", "crew3", "crew4", "crew5", "crew6", "terminal",
         "gamesaved", "crashing", "blip2", "countdown", "go", "crash", "combine", "newrecord", "trophy", "rescue"]


def pda(path, seconds, rate=22050):
    # 4-bit ADPCM mono: two frames per byte
    body = bytes(int(seconds * rate / 2))
    with open(path, "wb") as f:
        f.write(b"Playdate AUD" + rate.to_bytes(3, "little") + bytes([4]) + body)


os.makedirs(f"{out}/music", exist_ok=True)
os.makedirs(f"{out}/sounds", exist_ok=True)
for i in range(16):
    pda(f"{out}/music/{i}.pda", 1.0 if i == 0 else 5.0)
for n in names:
    if n != "rescue":
        pda(f"{out}/sounds/{n}.pda", 1.0)
if len(sys.argv) > 2:
    os.makedirs(f"{out}/mmmmmm", exist_ok=True)
    for i in range(16):
        if i != 3:
            pda(f"{out}/mmmmmm/{i}.pda", 5.0)
with open(f"{out}/music/loops.txt", "w") as f:
    f.write("# index start end\n3 1.5 3.0\n5 0.5\n")
