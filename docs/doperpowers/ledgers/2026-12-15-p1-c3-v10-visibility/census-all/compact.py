"""The committed verdict table (M1, 2026-12-16): census_summary.py's verdicts.jsonl, one compact line per distinct scene.
Per clock (exact, manim, a2): [verdict, first class, updater path]; `fires` is the exact clock's classes, and
`fires_manim` only where the manim clock's differ.    python3 compact.py verdicts.jsonl OUT.jsonl"""
import json
import sys

with open(sys.argv[2], "w") as o:
    for line in open(sys.argv[1]):
        d = json.loads(line)
        r = {k: d[k] for k in ("scene", "kept", "files", "in_p1", "verdict")}
        for k in ("why", "error", "plain_error", "pc_only"):
            if d.get(k) is not None:
                r[k] = d[k]
        if d["verdict"] == "ran":
            c = d["clocks"]
            for k in ("default", "manim", "a2"):
                r[{"default": "exact"}.get(k, k)] = [c[k]["verdict"], c[k]["first"], c[k]["path"]]
            r["fires"] = c["default"]["fires"]
            if c["manim"]["fires"] != c["default"]["fires"]:
                r["fires_manim"] = c["manim"]["fires"]
        o.write(json.dumps(r, separators=(",", ":")) + "\n")
