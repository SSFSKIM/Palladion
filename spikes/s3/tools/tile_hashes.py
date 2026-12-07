#!/usr/bin/env python3
"""Exactness over a timed matrix: tile_hashes.py <stats.jsonl written by tile_timing.sh>.
For every (size, shutter steps, frame) in the file, the image and entity hashes of every tile configuration and of the
guarded per-pixel A-buffer must equal the A-buffer's. Prints one line per frame and the number of frames that fail."""
import collections, json, sys

groups = collections.defaultdict(lambda: collections.defaultdict(set))
depth = collections.defaultdict(int)
for line in open(sys.argv[1]):
    if not line.startswith("{"): continue
    r = json.loads(line)
    key = (r["w"], r["h"], r["steps"], r["frame"])
    groups[key][(r["imageHash"], r["entityHash"])].add(r["tag"].split("-", 1)[-1])
    depth[key] = max(depth[key], r["maxDepthComplexity"])
bad = 0
for key in sorted(groups):
    reference = [h for h, tags in groups[key].items() if "abuf" in tags]
    agree = sorted(set().union(*[tags for h, tags in groups[key].items() if h in reference]))
    differ = sorted(set().union(*[tags for h, tags in groups[key].items() if h not in reference] or [set()]))
    failed = not reference or any(t.startswith("tile") or t.startswith("abufpix") for t in differ)
    bad += failed
    print("%dx%d steps %d frame %3d depth %2d | equal to abuf: %d configurations | other hash: %s%s" % (*key, depth[key], len(agree) - 1, ", ".join(differ) or "none", "  FAIL" if failed else ""))
print("frames: %d, failing: %d, deepest sample: %d fragments" % (len(groups), bad, max(depth.values())))
sys.exit(1 if bad else 0)
