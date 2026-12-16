"""Reduce only complete, successful replays. Optional C11 keys never reach the decision."""
import argparse
import csv
import gzip
import json
from collections import Counter, defaultdict

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("log")
p.add_argument("start", type=int)
p.add_argument("count", type=int)
p.add_argument("--pairs", action="store_true")
p.add_argument("--keys")
args = p.parse_args()
keys = {}
if args.keys:
    with gzip.open(args.keys, "rt") as f:
        for i, key, _ in map(json.loads, f):
            keys[i] = key
arms = ["seed", "edit"] if args.pairs else ["sequence"]
expected = [(i, arm) for i in range(args.start, args.start+args.count) for arm in arms]
totals = defaultdict(Counter)
with open(args.log) as f:
    for (i, arm), row in zip(expected, csv.DictReader(f), strict=True):
        if int(row["pos"]) != i or row["arm"] != arm or (
                args.keys and arm != "edit" and keys[i] != row["key"]):
            raise ValueError(f"wrong input at {i} {arm}")
        r = row["route"]
        t = totals[arm]
        t[r] += 1
        if r == "rebase":
            t["miss_"+row["reason"]] += 1
        if row["reason"] == "full_prep":
            t["full_prep"] += 1
        t["frames"] += 1
        v = {k: int(val) for k, val in row.items() if k not in ("key", "route", "arm", "reason")}
        for k in ("recipe", "retained", "temp", "age", "input"):
            t["max_"+k] = max(t["max_"+k], v[k])
        t["max_host_pinned"] = max(t["max_host_pinned"], v["recipe"]+v["retained"])
        t["eval_ns"] += v["eval_ns"]
        t["all_tiles"] += v["dtiles"]
        t["outline"] += v.get("outline", 0)
        t["probes"] += v.get("probes", 0)
        for k in ("strips", "sweeps", "total_sweeps", "emitted"):
            t[k] += v.get(k, 0)
        t["max_workspace"] = max(t["max_workspace"], v.get("workspace", 0))
        if r == "local":
            t["full_rows"] += v["dtiles"]//(30 if v["dtiles"] == 8100 else 60)
            t["kept_cmd"] += v["cmd"]
        if r == "hold":
            continue
        t["nonhold"] += 1
        for k in ("draws", "reused", "strokes", "strokes_reused", "copied", "gathered",
                  "checks", "snapshot", "dense_expand_ns"):
            t[k] += v.get(k, 0)
        t["max_snapshot"] = max(t["max_snapshot"], v.get("snapshot", 0))
        t["max_gathered"] = max(t["max_gathered"], v.get("gathered", 0))
        for k in ("seg", "grid", "tiles", "occ", "cmd", "wire", "complex"):
            t[k] += v[k]
            t["d"+k] += v["d"+k]
        for k in ("expand_ns", "proof_ns", "plan_ns", "dense_ns", "clear"):
            t[k] += v[k]
        if r in ("local", "repaint"):
            t["max_patch"] = max(t["max_patch"], v["tiles"])
        t["base_read_tiles"] += v["dtiles"]-v["tiles"]
for arm in arms:
    print(json.dumps(dict(arm=arm, **totals[arm]), sort_keys=True, separators=(",", ":")))
