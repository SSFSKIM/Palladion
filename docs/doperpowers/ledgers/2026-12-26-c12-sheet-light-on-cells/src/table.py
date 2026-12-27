"""table.py RESULTS.jsonl[.gz] [scene]: the lines of `cells still` as a table: errors, then for each lamp cells split and places."""
import gzip
import json
import sys

for line in (gzip.open if sys.argv[1].endswith("gz") else open)(sys.argv[1], "rt"):
    if line[0] != "{":
        continue
    d = json.loads(line)
    if len(sys.argv) > 2 and d.get("scene") not in sys.argv[2].split(","):
        continue
    if "case" in d or "by" in d:
        print(line.strip())
        continue
    lamps = "  ".join(f"{l['kind']}: {l['split']:.1f}% of {l['cells']/1e3:.0f}k, {l['all']/1e3:.0f}k ({l['pixels']/1e3:.0f}k px)" for l in d["lamps"])
    print(f"{d['scene']:19s} {d['variant']:28s} >2 {d['over2']:7.3f} >4 {d['over4']:7.3f} >8 {d['over8']:7.3f} >16 {d['over16']:7.3f} sq {d['squares4']:6.3f} max {d['most']:5.1f} | ok {d['ok_mean']:.3f} {d['ok_p99']:5.2f} {d['ok_most']:5.1f} >2 {d['ok_over2']:.3f} | {d['cover']/1e3:.0f}k {lamps}")
