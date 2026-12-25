#!/usr/bin/env python3
"""The list of the cuts (a throwaway branch): a line a workload, size, steps and overlay. python3 cuts_workloads.py RAW"""
import concurrent.futures as cf, gzip, json, pathlib, sys


def read(f):
    out, base = {}, {}
    for line in gzip.open(f, "rt"):
        r = json.loads(line)
        if r.get("error"): continue
        how = "tier0" if "tier0" in r["how"] else "coverage2d"
        if r["arm"] != "mac": continue
        o = out.setdefault((r["scene"], r["h"], r["steps"], how), dict(n=0, frames=set(), chunks=(0, 0, 0), other=0, pages=0, over=0, uncut=(0, ""), finest=(0, ""), ms=[1e30, 0]))
        o["n"] += 1
        o["frames"].add(r["frame"])
        c = 0
        for p in r["passes"]:
            once = p["works"] * (p["repeat"] or 1)
            if p["pass"] == "tail": o["pages"] = max(o["pages"], p["sites"])
            elif p["pass"] in ("coverage2d.compose", "overlay2d.resolve"): o["chunks"] = max(o["chunks"], (p["sites"] - p["works"], r["frame"], round(p["sum_ps"] / 1e9, 1)))
            elif p["sites"] > once: c += p["sites"] - once
            if p["sites"] == once and not p["over"]: o["uncut"] = max(o["uncut"], (p["whole_ps"], p["pass"]))
            if p["compute"]: o["finest"] = max(o["finest"], (p["finest_ps"], p["pass"]))
        o["other"], o["over"] = max(o["other"], c), max(o["over"], r["over_bound_chunks"])
        t = sum(p["sum_ps"] for p in r["passes"]) / 1e9
        o["ms"] = [min(o["ms"][0], t), max(o["ms"][1], t)]
    return out


print("scene | h | steps | overlay | frames | overlay's extra chunks (most, frame, its estimate ms) | other extra chunks | chunks at 3.8-6.5 us | tail pages at the start | over-bound chunks | largest uncut ms | dearest finest compute chunk ms | frame estimate ms")
with cf.ProcessPoolExecutor(24) as pool:
    for o in pool.map(read, sorted(pathlib.Path(sys.argv[1]).glob("*.main.jsonl.gz"))):
        for k, x in sorted(o.items()):
            e = x["chunks"][0] + x["other"]
            print(*k, len(x["frames"]), x["chunks"], x["other"], f"{e*3.8e-3:.2f}-{e*6.5e-3:.2f} ms", x["pages"], x["over"], f"{x['uncut'][0]/1e9:.2f} {x['uncut'][1]}", f"{x['finest'][0]/1e9:.2f} {x['finest'][1]}", f"{x['ms'][0]:.3g}-{x['ms'][1]:.3g}", sep=" | ")
