#!/usr/bin/env python3
"""prof.py ELF PROF.txt [N]: top-N functions by PC samples ('addr count' lines written by the harness with PROF=period)."""
import bisect, subprocess, sys

elf, prof = sys.argv[1], sys.argv[2]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 25
syms = []
for l in subprocess.run(["arm-none-eabi-nm", "-S", "-C", "--defined-only", elf], capture_output=True, text=True).stdout.splitlines():
    p = l.split(None, 3)
    if len(p) == 4 and p[2] in "tTwW":
        syms.append((int(p[0], 16) & ~1, int(p[1], 16), p[3]))
syms.sort()
addrs = [s[0] for s in syms]
acc, total = {}, 0
for l in open(prof):
    a, n = l.split()
    a, n = int(a, 16), int(n)
    i = bisect.bisect_right(addrs, a) - 1
    name = syms[i][2] if i >= 0 and a < syms[i][0] + max(syms[i][1], 1) else "?"
    acc[name] = acc.get(name, 0) + n
    total += n
print(f"{total} samples")
for name, n in sorted(acc.items(), key=lambda x: -x[1])[:top]:
    print(f"{100.0 * n / total:6.2f}%  {name[:110]}")
