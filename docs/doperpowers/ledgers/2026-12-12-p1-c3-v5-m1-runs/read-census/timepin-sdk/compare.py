"""Sets each admitted SDK phase scene's calls (timepin_sdk.jsonl, write "sink") against the release's calls of the
same scene (rel_phases.jsonl): per call, frame and dt, in order. The release's clock read at a call is k/fps
(timepin.jsonl, and scene_time here), so a call made at the same frame k is a call whose time() would be k/fps.
    python3 compare.py timepin_sdk.jsonl rel_phases.jsonl"""
import json
import sys
from collections import defaultdict

sdk = [json.loads(l) for l in open(sys.argv[1])]
rel = defaultdict(list)
for l in open(sys.argv[2]):
    r = json.loads(l)
    rel[(r["scene"], r["fps"])].append(r)
for r in rel.values():
    assert all(abs(c["scene_time"] - c["k"] / c["fps"]) < 1e-6 and c["scene_time"] == c["renderer_time"] for c in r)
print("release: every call's Scene.time and renderer.time is k/fps")
for s in sdk:
    if s["write"] != "sink" or "calls" not in s or not s["forced"]:
        continue
    R = rel[(s["scene"], s["fps"])]
    want = [(c["k"], c["dt"], c["caller"]) for c in R]
    got = [(f, None if d is None else round(d, 9)) for f, _, d in s["calls"]]
    same = [w[:2] for w in want] == got
    line = f'{s["scene"]:28} {s["clock"]:5} {s["fps"]:2}: release {len(want)} calls ({sum(w[2] == "copy" for w in want)} by copies), sdk {len(got)}: '
    if same:
        print(line + "same frames and dts")
        continue
    i = next((i for i, (w, g) in enumerate(zip(want, got)) if w[:2] != g), min(len(want), len(got)))
    fk = lambda xs: sorted({x[0] for x in xs})
    only_r = [w for w in want if (w[0], w[1]) not in set(got)]
    only_s = [g for g in got if g not in {(w[0], w[1]) for w in want}]
    print(line + f"first difference at call {i}: release {want[i:i+3]} sdk {got[i:i+3]}; "
          f"release-only {len(only_r)} {only_r[:6]}; sdk-only {len(only_s)} {only_s[:6]}")
