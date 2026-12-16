"""Price one immediately preceding raw input separately from the lag-6 packet ring."""
from collections import Counter
import csv
import gzip
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from grids import check, packets


def report(folder, video):
    total = Counter()
    caps = (46,79,96,113)
    price = Counter()
    for name in ("physics","illustration","recap"):
        with (folder/(name+".csv")).open() as f:
            rows = list(csv.DictReader(f))
        with gzip.open(video/(name+".keys.gz"),"rt") as f:
            original, _ = json.load(f)
        check([r["key"] for r in rows] == original, "ordered original")
        counts = Counter()
        reasons = Counter()
        for i,r in enumerate(rows):
            n = int(r["slots"])
            shape, why = r["shape"], r["reason"]
            cells = int(r["cells"])
            check(i == int(r["pos"]) and r["shape"] == rows[i-i%6]["shape"], "timeline")
            check((i < 6) == (why == "start"), "unseeded")
            check(cells == 36*n and (why=="proved" and 0<=n<=46 or why!="proved" and n==225),
                  "capacity or charge")
            if not i%6:
                reasons[why] += 1
            for cap in caps:
                projected = int(r["attempted_slots"])
                price[cap] += 36*projected if why in ("capacity","proved") and projected <= cap else 8100
            counts.update(positions=1, encoded=cells, normal=8100,
                          calls=1 if n==225 else packets(n), groups=int(r["groups"]),
                          damage_points=int(r["damage_points"]), seed_points=int(r["seed_points"]),
                          gathered=int(r["gathered"]))
            kind = "full" if n==225 else "clean" if n==0 else "sparse"
            counts[kind] += 1
            held = i>0 and rows[i-1]["digest"]==r["digest"]
            if held:
                counts["holds"] += 1
                counts["held_codec_saved"] += 8100-cells
                if not cells or rows[i-1]["shape"]==shape:
                    continue
                counts["recoveries"] += 1
                counts["recovered_cells"] += cells
            else:
                counts["baseline_read"] += 8100
                counts["baseline_segments"] += int(r["normal"])
                counts["nonhold_saved"] += 8100-cells
            counts["read"] += cells
            counts["segments"] += int(r["patch"])
        check(counts["read"] == counts["baseline_read"]-counts["nonhold_saved"]+counts["recovered_cells"],
              "staged charge")
        check(counts["normal"]-counts["encoded"] == counts["nonhold_saved"]+counts["held_codec_saved"],
              "codec charge")
        total.update(counts)
        print(name, dict(counts), dict(reasons), "peak_book", max(int(r["book"]) for r in rows))
    check(total["encoded"] == price[46], "modeled bank")
    print("all", dict(total), "projected_codec_input", dict(price))


if __name__ == "__main__":
    report(Path(sys.argv[1]), Path(sys.argv[2]))
