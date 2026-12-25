#!/usr/bin/env python3
"""The list of the cuts (a throwaway branch): the overlay's chunks beside what the pass would take at its L4 row's rates, by scene.
python3 cuts_share.py RAW"""
import collections, concurrent.futures as cf, gzip, json, pathlib, sys

# picoseconds: node_cost.cpp's row of vulkan_core
L4 = dict(edged_tiles=56000, edged_entries=2000, edged_payload=100, edged_depth=0, complex_tiles=16000, complex_entries=5000, complex_masks=100, complex_depth=0, level_entries=8000)


def read(f):
    out = {}
    for line in gzip.open(f, "rt"):
        r = json.loads(line)
        if r["arm"] != "mac" or r.get("error") or "tier0" in r["how"]: continue
        chunks = l4 = whole = 0
        for p in r["passes"]:
            if p["pass"] != "coverage2d.compose": continue
            chunks += p["sites"] - p["works"]
            l4 += p["works"] * (8e6 + 1000 * p["extent"] + sum(L4[n] * t for n, _, t, _, _ in p["terms"]))
            whole += p["sum_ps"]
        k = (r["scene"], r["h"], r["steps"])
        o = out.setdefault(k, [0, 0, 0, 0, None])
        if whole:
            o[0] += 1
            o[1] += chunks > 0
            o[2] += chunks * 3.8e6 > 0.01 * l4
            if chunks > o[3]: o[3], o[4] = chunks, (r["frame"], round(whole / 1e9, 1), round(l4 / 1e9, 2), round(chunks * 3.8e-3, 2), round(chunks * 6.5e-3, 2))
    return out


with cf.ProcessPoolExecutor(24) as pool:
    print("scene | h | steps | frames with the pass | cut | cut for over 1% of the pass at L4 rates | most extra chunks | (frame, estimate ms, at the L4's rates ms, chunks at 3.8 us, at 6.5 us, ms)")
    for o in pool.map(read, sorted(pathlib.Path(sys.argv[1]).glob("*.main.jsonl.gz"))):
        for k, v in sorted(o.items()):
            if v[1]: print(*k, *v, sep=" | ")
