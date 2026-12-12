"""V5's count (2026-12-12, for M1): at the start of a baked window, does the value U's first call leaves differ
from the value it finds there, and could a body item have left the found value? Over the decisive record.

RUN (observed): per window of a baked updater U (its `windows`), the first call at the window's first frame and
whether that call changed any object (its `writes`, the steps pass's own test: the object's data after the call
differs from before it). SHAPE MATCH (attribution): the found value was not left by an animation when no shared
entry on that object interpolates at the window's first frame or ends on the frame before it; what is left then is
a body item, the construction, another updater, or U's own earlier window (the record does not separate these).
    python3 -I window_start.py decisive-part1.jsonl decisive2.jsonl decisive-scenes.json m1_counts_detail.json"""
import collections as C
import json
import sys

def provenance(paths):
    """The record's provenance line: each input file's sha256 and line count, and the release it was recorded under."""
    import hashlib
    out = []
    for p in paths:
        h, n = hashlib.sha256(), 0
        with open(p, "rb") as f:
            for chunk in iter(lambda: f.read(1 << 20), b""):
                h.update(chunk)
                n += chunk.count(b"\n")
        out.append(f"{p.rsplit('/', 1)[-1]} {n} lines sha256 {h.hexdigest()}")
    print("records made under the pinned Manim CE 0.20.1:", "; ".join(out))


*recs, popf, detf = sys.argv[1:]
provenance(recs)
pop = {(r["video"], r["unit"], r["scene"]): g for g, rows in json.load(open(popf))["groups"].items() for r in rows}
buildable = {tuple(r["scene"]) for r in json.load(open(detf))
             if not (set(r["fails"]) - {"T1 strict"}) and not r["t1_unknown"]}


def expand(ranges_):
    return {i for a, z in ranges_ for i in range(a, z + 1)}


hits = C.defaultdict(lambda: C.defaultdict(set))  # (group, kind) -> {"scenes": set, "handles": set}
windows_total = C.Counter()
for f in recs:
    for line in open(f):
        if '"t": "bake"' not in line:
            continue
        d = json.loads(line)
        key = (d["video"], d["unit"], d["scene"])
        grp = pop.get(key, "?")
        frame_of = {}
        for i, j, f0, dt in d["calls"]:
            for k in range(i, j + 1):
                frame_of[k] = (f0 + (k - i), dt)
        firsts = {}
        for k in sorted(frame_of):
            firsts.setdefault(frame_of[k][0], k)
        writes = {o: expand(r) for o, r in d["writes"].items()}
        for wi, (a, z) in enumerate(d["windows"]):
            windows_total[grp] += 1
            k = firsts.get(a)
            if k is None:
                continue
            changed = [o for o, ks in writes.items() if k in ks]
            if not changed:
                continue
            anim = any(s["O"] in changed and s["frames"][0] <= a and s["frames"][1] >= a - 1 for s in d["shared"])
            dt0 = frame_of[k][1] == 0
            kinds = ["first call changes what it finds"]
            kinds.append(("at dt 0" if dt0 else "at dt > 0"))
            kinds.append("an animation of the object ends at f0 - 1 or runs at f0" if anim
                         else "not left by an animation (body, construction, another updater, or U's earlier window)")
            kinds.append("U's first window" if wi == 0 else "a later window")
            for depth in range(1, len(kinds) + 1):
                kk = " / ".join(kinds[:depth])
                hits[(grp, kk)]["scenes"].add(key)
                hits[(grp, kk)]["handles"].add(key + (d["key"],))
                if key in buildable:
                    hits[(grp, kk)]["buildable"].add(key)
K = ("first call changes what it finds / at dt 0 / not left by an animation (body, construction, another updater, "
     "or U's earlier window)")
for grp in ("core", "sample"):
    print(f"{grp}, lenient-buildable scenes in: {K}")
    for x in sorted(hits[(grp, K)]["buildable"]):
        print("   ", *x, sorted(h[3] for h in hits[(grp, K)]["handles"] if h[:3] == x))
for grp in ("core", "sample", "control"):
    print(f"## {grp}: {windows_total[grp]} windows")
    for (g, kk), v in sorted(hits.items()):
        if g != grp:
            continue
        s = v["scenes"]
        print(f"  {kk}: {len(s)} scenes, {len({x[:2] for x in s})} files, {len({x[0] for x in s})} videos, "
              f"{len(v['handles'])} baked handles; among M1's lenient-buildable: {len(v['buildable'])} scenes")
