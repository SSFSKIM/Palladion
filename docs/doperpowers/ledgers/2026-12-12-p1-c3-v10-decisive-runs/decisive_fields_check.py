"""How complete the decisive record's fields are (C3 V10): per bake line, overwrite outcomes, the reasons an
overwrite was not recorded or not probed, timing classes, probe errors, reference mismatches and notes.
    python3 -I decisive_fields_check.py decisive-part1.jsonl decisive2.jsonl"""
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


provenance(sys.argv[1:])
ow, why, timing, notes = C.Counter(), C.Counter(), C.Counter(), C.Counter()
bakes = perr = mism = 0
units_perr, units_mism = set(), set()
for f in sys.argv[1:]:
    for line in open(f):
        if '"t": "bake"' not in line:
            continue
        d = json.loads(line)
        bakes += 1
        u = (d["video"], d["unit"], d["scene"])
        if d["probe_errors"]:
            perr += 1
            units_perr.add(u)
        if d["ref_mismatch"]:
            mism += 1
            units_mism.add(u)
        for n in d["notes"]:
            notes[n.split(":")[0]] += 1
        for s in d["shared"]:
            timing[s["timing"]] += 1
            o = s.get("overwrite")
            k = o if isinstance(o, str) else "recorded"
            ow[k] += 1
            if isinstance(o, str):
                why[(o, str(s.get("why"))[:90])] += 1
print(f"bake lines {bakes}; with probe_errors {perr} ({len(units_perr)} scenes); with ref_mismatch {mism} "
      f"({len(units_mism)} scenes)")
print("shared entries by timing:", dict(timing))
print("overwrite:", dict(ow))
for (o, w), n in why.most_common(20):
    print(f"  {o}: {w}: {n}")
print("notes:", dict(notes))
