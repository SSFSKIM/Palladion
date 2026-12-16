"""Audit packed-program replays and forecast the 16/4/1 packet bank from actual masks."""
from collections import Counter
import csv
import gzip
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bands import check, masks


def packets(active):
    big, tail = divmod(active, 16)
    medium, small = divmod(tail, 4)
    return big + medium + small


def report(folder, video):
    profiles = [(10, 10, 28), (15, 15, 46), (30, 15, 79)]
    excerpt = {100: [17,18,17], 225: [32,30,32], 450: [52,46,52]}
    totals = {nx*ny: Counter() for nx,ny,_ in profiles}
    hist = {key: Counter() for key in totals}
    for name in ("physics", "illustration", "recap"):
        with (folder / (name+".csv")).open() as f:
            rows = list(csv.DictReader(f))
        with gzip.open(video/(name+".keys.gz"), "rt") as f:
            old, new = json.load(f)
        check([r["old"] for r in rows] == old and [r["new"] for r in rows] == new, "ordered IR")
        check("slots225" in rows[0] and "slots450" in rows[0], "missing finer-grid packed replays")
        for nx, ny, cap in profiles:
            grid = nx*ny
            check(f"slots{grid}" in rows[0], f"no {grid}-slice replay")
            work = Counter()
            for base in range(0, len(rows), 6):
                part = rows[base:base+6]
                ids = set()
                for i, row in enumerate(part, base):
                    cells = list(map(int, row["cells"].split()))
                    check(int(row["pos"]) == i and cells == sorted(set(cells)) and
                          all(0 <= v < 8100 for v in cells), "position or dirty cells")
                    ids.update(masks(cells, nx, ny))
                n = len(ids)
                check(n <= cap, "would exceed encoder bank")
                if name == "physics" and 612 <= base < 630:
                    check(n == excerpt[grid][(base-612)//6], "changed excerpt")
                for row in part:
                    check(int(row[f"slots{grid}"]) == n and
                          int(row[f"wide{grid}"]) == n*8100//grid, "wrong complete histories")
                    if n:
                        for key in ("wide","prepared","segments","strips","sweeps","emitted","gathered"):
                            work[key] += int(row[f"{key}{grid}"])
                if n:
                    work.update(parts=1, positions=len(part), slices=n*len(part),
                                packets=packets(n)*len(part))
                    hist[grid][packets(n)] += len(part)
            totals[grid].update(work)
            print(name, grid, dict(work))
    for grid, expected in zip(totals, (2684826, 2008224, 1680030), strict=True):
        work = totals[grid]
        check((work["parts"], work["positions"], work["wide"]) == (299,1793,expected),
              "different workload from BANDS.md")
        print("total", grid, dict(work), "packet_histogram", sorted(hist[grid].items()))
    check(totals[100]["segments"] == 26533840 and totals[100]["prepared"] == 149298,
          "baseline expansion")


if __name__ == "__main__":
    check([packets(n) for n in (0,15,16,27,28,46,79)] == [0,6,1,6,4,7,10], "greedy regroup")
    report(Path(sys.argv[1]), Path(sys.argv[2]))
