#!/usr/bin/env python3
"""cost.py ELF COST.txt [N] [PHASE]: device-time estimate per frame phase and the top-N functions, from the pdcost QEMU plugin's output."""
import bisect, subprocess, sys

elf, path = sys.argv[1], sys.argv[2]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 30
only = int(sys.argv[4]) if len(sys.argv) > 4 else None
PHASE = ["other", "logic", "render", "present"]
syms = []
for l in subprocess.run(["arm-none-eabi-nm", "-S", "-C", "--defined-only", elf], capture_output=True, text=True).stdout.splitlines():
    p = l.split(None, 3)
    if len(p) == 4 and p[2] in "tTwW":
        syms.append((int(p[0], 16) & ~1, int(p[1], 16), p[3]))
syms.sort()
addrs = [s[0] for s in syms]
head = open(path).readline().split()
frames, code, bucket = int(head[2]), int(head[4], 16), int(head[6])
ns_insn, ns_store, ns_seq, ns_rand = (float(x) for x in head[8:12])
rows = []
for l in open(path):
    if not l.startswith("#"):
        f = l.split()
        rows.append((int(f[0]), int(f[1], 16), [int(x) for x in f[2:]]))


def ns(c):
    return c[0] * ns_insn + (c[1] + c[2]) * ns_store + (c[3] + c[5]) * ns_seq + (c[4] + c[6]) * ns_rand


def parts(c):
    return [c[0] * ns_insn, c[1] * ns_store, c[2] * ns_store, c[3] * ns_seq + c[4] * ns_rand, c[5] * ns_seq + c[6] * ns_rand]


phase_sum = [[0] * 7 for _ in PHASE]
func = {}
for p, b, c in rows:
    for i in range(7):
        phase_sum[p][i] += c[i]
    if only is not None and p != only:
        continue
    a = code + b * bucket
    i = bisect.bisect_right(addrs, a + bucket - 1) - 1
    name = "(OS side)" if c[0] == 0 and c[5] + c[6] == 0 else (syms[i][2] if i >= 0 else "?")
    acc = func.setdefault(name, [0] * 7)
    for i in range(7):
        acc[i] += c[i]
n = max(frames, 1)
print(f"{frames} frames; estimated device ms per frame (code {ns_insn} ns an instruction, stores {ns_store} ns a byte, line fills {ns_seq}/{ns_rand} ns)")
print(f"{'phase':8s} {'total':>7s} {'code':>7s} {'stack':>7s} {'stores':>7s} {'d-miss':>7s} {'i-miss':>7s}   stack KB, stored KB, data misses, code misses a frame")
tot = [0] * 7
for name, c in zip(PHASE, phase_sum):
    tot = [x + y for x, y in zip(tot, c)]
    print(f"{name:8s} {ns(c)/n/1e6:7.2f} " + " ".join(f"{x/n/1e6:7.2f}" for x in parts(c))
          + f"   {c[1]/n/1024:6.1f} {c[2]/n/1024:6.1f} {(c[3]+c[4])/n:7.0f} {(c[5]+c[6])/n:7.0f}")
print(f"{'all':8s} {ns(tot)/n/1e6:7.2f} " + " ".join(f"{x/n/1e6:7.2f}" for x in parts(tot)))
whole = sum(ns(c) for c in func.values()) or 1
print(f"\ntop functions{'' if only is None else ' in ' + PHASE[only]}: share, ms a frame (code stack stores d-miss i-miss)")
for name, c in sorted(func.items(), key=lambda kv: -ns(kv[1]))[:top]:
    print(f"{100*ns(c)/whole:5.1f}% {ns(c)/n/1e6:6.3f} (" + " ".join(f"{x/n/1e6:5.2f}" for x in parts(c)) + f")  {name[:90]}")
