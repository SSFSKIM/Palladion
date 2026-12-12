"""Callouts per bake scene under Y, bounded above by the baked calls the release made (each due order group is one
callout per frame; one baked handle per group at most counts every call). Read-only over V10 decisive record.
python3 -I callouts.py decisive-scenes.json decisive.jsonl decisive2.jsonl"""
import json, sys, collections, statistics
POP = json.load(open(sys.argv[1]))["groups"]
grp = {(r["video"], r["unit"], r["scene"]): g for g, rows in POP.items() for r in rows}
calls = collections.Counter(); frames = collections.defaultdict(set)
for p in sys.argv[2:]:
    for l in open(p):
        if "\"t\": \"bake\"" not in l[:40]: continue
        d = json.loads(l); sk = (d["video"], d["unit"], d["scene"])
        if sk not in grp: continue
        cl = d.get("calls") or []
        calls[sk] += d.get("calls_n") or len(cl)
        for c in cl: frames[sk].add(c[2])
for g in ("core", "sample"):
    v = sorted(calls[k] for k in grp if grp[k] == g); f = sorted(len(frames[k]) for k in grp if grp[k] == g)
    q = lambda a, x: a[min(len(a) - 1, int(len(a) * x))]
    print(f"{g}: scenes {len(v)}; baked calls per scene median {q(v,.5)}, p90 {q(v,.9)}, max {v[-1]}; "
          f"frames with a baked call median {q(f,.5)}, p90 {q(f,.9)}, max {f[-1]}")
