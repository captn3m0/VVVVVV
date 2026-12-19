#!/usr/bin/env python3
"""perf.py LOG...: per-phase instruction counts per frame from a run made with ICOUNT=1 PERF=1 ('log phase NAME' marks phases)."""
import re, statistics, sys

IPT = 40.0  # instructions per SysTick tick: 25 MHz tick, 1 ns per instruction under -icount shift=0 (see [calib])

def pct(v, p):
    s = sorted(v)
    return s[min(len(s) - 1, int(len(s) * p))]

def phases(path):
    ph, out = "start", {}
    for l in open(path, errors="replace"):
        m = re.match(r"\[script\] phase (\S+)", l)
        if m:
            ph = m[1]
            continue
        m = re.match(r"\[perf\] f=(\d+) upd=(\d+) conv=(\d+) alloc=(\d+)", l)
        if m:
            out.setdefault(ph, []).append((int(m[1]), int(m[2]) * IPT, int(m[3]) * IPT, int(m[4]) * IPT))
    return out

if __name__ == "__main__":
    print(f"{'phase':<18}{'n':>5} | update Minstr: {'median':>7}{'p95':>7}{'max':>7} | conv Minstr: {'median':>7}{'max':>7} | alloc kinstr med")
    for p in sys.argv[1:]:
        for ph, rows in phases(p).items():
            if ph == "start":
                continue
            u = [r[1] for r in rows]; c = [r[2] for r in rows]; a = [r[3] for r in rows]
            if ph.startswith("walk"):
                cut = 1.25 * statistics.median(u)
                for tag, sel in (("walk/still", lambda r: r[1] <= cut), ("walk/room change", lambda r: r[1] > cut)):
                    sub = [r for r in rows if sel(r)]
                    su = [r[1] for r in sub]; sc = [r[2] for r in sub]; sa = [r[3] for r in sub]
                    print(f"{tag:<18}{len(sub):>5} | {statistics.median(su)/1e6:>20.3f}{pct(su,.95)/1e6:>7.3f}{max(su)/1e6:>7.3f} | {statistics.median(sc)/1e6:>18.3f}{max(sc)/1e6:>7.3f} | {statistics.median(sa)/1e3:>8.1f}")
                continue
            print(f"{ph:<18}{len(rows):>5} | {statistics.median(u)/1e6:>20.3f}{pct(u,.95)/1e6:>7.3f}{max(u)/1e6:>7.3f} | {statistics.median(c)/1e6:>18.3f}{max(c)/1e6:>7.3f} | {statistics.median(a)/1e3:>8.1f}")
