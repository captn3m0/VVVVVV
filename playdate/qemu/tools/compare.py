#!/usr/bin/env python3
"""compare.py NATIVE_SHOTS ARM_SHOTS: pixel-compares same-named PNGs; prints 'compared N differing M' and the differences."""
import os, sys
from PIL import Image

a, b = sys.argv[1], sys.argv[2]
na = {f for f in os.listdir(a) if f.endswith(".png")} if os.path.isdir(a) else set()
nb = {f for f in os.listdir(b) if f.endswith(".png")} if os.path.isdir(b) else set()
same = diff = 0
for f in sorted(na & nb):
    ia, ib = Image.open(os.path.join(a, f)), Image.open(os.path.join(b, f))
    if ia.size != ib.size or ia.tobytes() != ib.tobytes():
        diff += 1
        n = sum(x != y for x, y in zip(ia.tobytes(), ib.tobytes())) if ia.size == ib.size else -1
        print(f"  DIFF {f}: {n} pixels")
    else:
        same += 1
for f in sorted(na - nb):
    print(f"  only native: {f}")
for f in sorted(nb - na):
    print(f"  only arm: {f}")
print(f"compared {same + diff} frames, identical {same}, differing {diff}, missing {len(na - nb) + len(nb - na)}")
