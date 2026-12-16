"""Ask whether any closed part is recoverable at the authored period."""
import csv
import gzip
import json
from collections import Counter
from pathlib import Path
import sys

with gzip.open(Path(sys.argv[1])/"physics.keys.gz","rt") as f:
    original, _ = json.load(f)
rows = list(csv.DictReader(sys.stdin))
if [r["key"] for r in rows] != original:
    raise ValueError("original key order")
for i,r in enumerate(rows):
    if int(r["pos"])!=i or (r["reason"]=="start") != (i<24) or r["shape"]!=rows[i-i%6]["shape"]:
        raise ValueError("timeline")
read = segments = full = recovered = 0
for i,r in enumerate(rows):
    held = i>0 and r["digest"]==rows[i-1]["digest"]
    if not held:
        full += 8100
    if held and r["shape"] == rows[i-1]["shape"]:
        continue
    read += int(r["cells"])
    segments += int(r["patch"])
    if held:
        recovered += int(r["cells"])
print("reasons", dict(Counter(r["reason"] for r in rows[::6])),
      "widths", sorted(Counter(int(r["slots"]) for r in rows[::6]).items()),
      "encoded", sum(int(r["cells"]) for r in rows), "read", read, "baseline", full,
      "recovered", recovered, "segments", segments,
      "groups", sum(int(r["groups"]) for r in rows), "gathered", sum(int(r["gathered"]) for r in rows))
if read >= full:
    raise ValueError("period did not beat staged full rendering")
