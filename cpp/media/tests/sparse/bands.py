"""Account for fixed live FFV1 capacity on the three verified Worker pairs."""
from pathlib import Path
import csv
import gzip
import json
import sys


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def masks(ids, nx, ny):
    w, h = 30//nx, 270//ny
    check(nx*w == 30 and ny*h == 270, "grid alignment")
    return {(t//30//h)*nx+t%30//w for t in ids}


def price(sets, nx, ny, cap):
    group = set().union(*(masks(ids, nx, ny) for ids in sets))
    active = len(group)
    count = len(sets)
    cells = count*8100//(nx*ny)
    return active, cells*active, cells*active if active <= cap else count*8100


def controls():
    # Exactly 18 slots, then one new slice on the last position,
    # including the last cell on the screen. A short part bills its real size.
    a = [27*30*y+3*x for y in range(2) for x in range(9)]
    check(price([a, a], 10, 10, 18) == (18, 2916, 2916), "fits")
    check(price([[], []], 10, 10, 18) == (0, 0, 0), "skip")
    check(price([a, [8099]], 10, 10, 18) == (19, 3078, 16200), "charge whole refused part")
    check(price([[1, 2, 8099]], 15, 15, 18) == (3, 108, 108), "alternate grid")


def report(folder, video):
    baseline = {"physics": (1110, 936, 15516), "illustration": (360, 90, 1194),
                "recap": (1439, 767, 16436)}
    print("shot positions affected fine wide prepared visible segments full gathered".replace(" ", "\t"))
    all_parts = []
    for name, (count, affected, histories) in baseline.items():
        with (folder/(name+".csv")).open() as f:
            records = list(csv.DictReader(f))
        with gzip.open(video/(name+".keys.gz"), "rt") as f:
            old, new = json.load(f)
        check(len(records) == count and all(int(r["pos"]) == i for i,r in enumerate(records)), "timeline")
        check([r["old"] for r in records] == old and [r["new"] for r in records] == new, "ordered IR")
        if name == "physics":
            window = [list(map(int, r["cells"].split())) for r in records[612:630]]
            check([len(v) for v in window] ==
                  [565,573,578,581,502,547,547,551,515,523,535,537,553,567,569,574,575,624],
                  "whole-book excerpt footprint changed")
            for nx,ny in ((10,10),(15,15),(30,15)):
                print("window", nx, ny, [price(window[i:i+6],nx,ny,18)[0]
                                         for i in (0,6,12)], file=sys.stderr)
        changed = [r for r in records if int(r["slots"])]
        check(len(changed) == affected and sum(int(r["slots"]) for r in changed) == histories,
              "different population from slice_survey.tsv")
        for i in range(0, count, 6):
            part = records[i:i+6]
            ids = [list(map(int, r["cells"].split())) for r in part]
            check(all(a == sorted(set(a)) and all(0 <= k < 8100 for k in a) for a in ids), "cells")
            active, total, _ = price(ids, 10, 10, 100)
            check(all(int(r["slots"]) == active and int(r["grid"]) == active*81 for r in part),
                  "packed grid")
            if active:
                all_parts.append((ids, total))
        print(name, count, affected, sum(len(r["cells"].split()) for r in changed),
              *(sum(int(r[k]) for r in changed)
                for k in ("grid","prepared","visible","segments","dense","gathered")), sep="\t")
    print("grid cap parts peak fallback_parts fallback_positions cells charged dense parked peak_parked late_slots".replace(" ", "\t"))
    for nx,ny in ((10,10),(15,15),(30,15)):
        for cap in (18,24,32,48,64,96,128):
            peak = fallback = lost = raw = charged = dense = 0
            parked = park_peak = late = 0
            for ids, old in all_parts:
                n, work, cost = price(ids,nx,ny,cap)
                if nx == 10:
                    check(work == old, "base mask")
                if n > cap:
                    fallback += 1
                    lost += len(ids)
                    # Model only: leave the closing input live; store every
                    # excess slot of the earlier positions in this part.
                    extra = (n-cap)*(len(ids)-1)*(8100//(nx*ny))
                    parked += extra
                    park_peak = max(park_peak, extra)
                    if len(ids) < 6:
                        late += n-cap  # short final part: require new contexts
                peak = max(peak,n)
                dense += 8100*len(ids)
                raw += work
                charged += cost
            print(f"{nx}x{ny}",cap,len(all_parts),peak,fallback,lost,raw,charged,dense,
                  parked,park_peak,late,sep="\t")
            if not fallback:
                break


if __name__ == "__main__":
    controls()
    if len(sys.argv) > 1:
        report(Path(sys.argv[1]), Path(sys.argv[2]))
