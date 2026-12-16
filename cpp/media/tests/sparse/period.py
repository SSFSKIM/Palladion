"""Ask whether any closed part is recoverable at the authored period."""
from bisect import bisect_right
import csv
import gzip
import json
from collections import Counter
from pathlib import Path
import sys

with gzip.open(Path(sys.argv[1])/"physics.keys.gz","rt") as f:
    original, _ = json.load(f)
lag = 6 if sys.argv[2:]==["6"] else 24
rows = list(csv.DictReader(sys.stdin))
if [r["key"] for r in rows] != original:
    raise ValueError("original key order")
for i,r in enumerate(rows):
    if int(r["pos"])!=i or (r["reason"]=="start") != (i<lag) or r["shape"]!=rows[i-i%6]["shape"]:
        raise ValueError("timeline")
    if int(r["cells"])!=int(r["slots"])*36 or (r["reason"]=="proved" and int(r["slots"])>46):
        raise ValueError("grid")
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
if lag==6:
    print("six-frame colour-only control, including dense refusals")
    sys.exit(0)
# Author's clock in perf/c11/library/physics/scene.py, not an admission rule.
events = [30,76,100,422,443,549,570,600,618,792,813,834,855,875,896]
def ticks(i):
    return i-bisect_right(events,i)
def advance(i):
    return ticks(i)-ticks(i-24)
def phases(base):
    return sum(advance(i)==24 for i in range(base,base+6))
print("ticks",dict(Counter(advance(i) for i in range(24,len(rows)))))
for label, ks in (("all",[6]), ("mixed",range(1,6)), ("none",[0])):
    parts=[rows[i:i+6] for i in range(24,len(rows),6) if phases(i) in ks]
    print(label,len(parts),dict(Counter(p[0]["reason"] for p in parts)),
          "cells",sum(int(r["cells"]) for p in parts for r in p))
for base in (300,612):
    print(base,[(phases(i),rows[i]["reason"],rows[i]["slots"]) for i in range(base,base+18,6)])
if read >= full:
    raise ValueError("period did not beat staged full rendering")
