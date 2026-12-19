#!/usr/bin/env python3
"""Prints the listing the harness loads: '<B|D> <F|D> <size> <path>' for the bundle and the data folder."""
import os, sys

def walk(layer, root):
    for d, dirs, files in os.walk(root):
        dirs.sort()
        rel = os.path.relpath(d, root)
        if rel != ".":
            print(layer, "D", 0, rel)
        for f in sorted(files):
            p = os.path.join(d, f)
            print(layer, "F", os.path.getsize(p), os.path.relpath(p, root))

walk("B", sys.argv[1])
walk("D", sys.argv[2])
