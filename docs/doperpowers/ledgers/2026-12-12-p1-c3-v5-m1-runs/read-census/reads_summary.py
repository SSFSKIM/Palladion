"""Summary of the read-version census (reads.py over the 557 core bake scenes; V10, 2026-12-12).

    python3 reads_summary.py READS.jsonl PICK.json

Per scene: the reads per row and rule of V5's closed table and whether any read is refused; over the scenes: the share
with at least one refused read and the rows and rules carrying it, the rule-4 line on its own, own-key reads, the 5b
tags, and the scenes that did not finish."""
import collections as C, json, sys

recs = [json.loads(x) for x in open(sys.argv[1])]
pick = json.load(open(sys.argv[2]))
want = {(v, u, s) for v, u, ss in pick for s in ss}
REFUSED = {"4", "6", "rule 2", "rule 3", "rule 4", "interpolate older than k-1", "other"}
scenes = {}
for d in recs:
    if d.get("t") == "reads" and (d["video"], d["unit"], d["scene"]) in want:
        scenes[(d["video"], d["unit"], d["scene"])] = d
units = [d for d in recs if d.get("t") == "unit"]
print(f"scenes in the pick {len(want)}; with a reads line {len(scenes)}; units run {len(units)}, "
      f"late {sum(1 for u in units if u['late'])}, nonzero exit {sum(1 for u in units if u['code'])}")
missing = sorted(want - set(scenes))
raised = {k: d["error"] for k, d in scenes.items() if d["error"]}
print(f"missing (no reads line: the unit timed out or crashed) {len(missing)}; raised inside the scene {len(raised)}")
for k in missing:
    print("   missing", " / ".join(k))
for k, e in sorted(raised.items()):
    print("   raised", " / ".join(k), "--", e[:120])

tot = C.Counter()
byrow = C.Counter()
scenes_with = C.Counter()
refused_scenes = []
for k, d in sorted(scenes.items()):
    rows = C.Counter()
    for key, v in d["counts"].items():
        p = key.split(" | ")
        tot[tuple(p)] += v
        if p[0] == "row":
            rows[p[1]] += v
            byrow[(p[1], p[2], p[3], p[4])] += v
        elif p[0] == "rule 2":
            rows["rule 2"] += v
    for r in rows:
        scenes_with[r] += 1
    if d["refused"]:
        refused_scenes.append((k, d["refused"], d["reads"], rows))
n = len(scenes)
print(f"\nscenes with a reads line {n}: with at least one refused read {len(refused_scenes)} "
      f"({100 * len(refused_scenes) / max(n, 1):.1f}%); reads {sum(d['reads'] for d in scenes.values())}, "
      f"refused {sum(d['refused'] for d in scenes.values())}; updater calls {sum(d['calls'] for d in scenes.values())}")
print("\nscenes carrying each row or rule (a scene counts once per row):")
for r, c in sorted(scenes_with.items(), key=lambda x: -x[1]):
    print(f"   {r:32s} {c:5d} scenes{'   REFUSED' if r in REFUSED else ''}")
only = C.Counter()
for k, nref, nr, rows in refused_scenes:
    refrows = tuple(sorted(r for r in rows if r in REFUSED))
    only[refrows] += 1
print("\nrefused scenes by the set of refused rows and rules they carry:")
for s, c in only.most_common():
    print(f"   {c:5d}  {', '.join(s)}")
print("\nthe rule-4 line (reads of an object whose animation's copies an updater advances), on its own:")
r4 = [(k, rows["rule 4"]) for k, _, _, rows in refused_scenes if rows["rule 4"]]
print(f"   scenes {len(r4)}; reads {sum(c for _, c in r4)}; of which the only refusal in the scene: "
      f"{sum(1 for k, _, _, rows in refused_scenes if rows['rule 4'] and not [r for r in rows if r in REFUSED and r != 'rule 4'])}")
for (rw, ph, rel, own), v in sorted(byrow.items()):
    if rw == "rule 4":
        print(f"   phase {ph} relation {rel:8s} {own:9s} {v}")
print("\nreads by row, phase, relation and key (all scenes):")
for (rw, ph, rel, own), v in sorted(byrow.items()):
    print(f"   {rw:40s} {ph:3s} {rel:8s} {own:9s} {v:8d}")
print("\nown-key reads (the reading updater's own object family) by row:")
ok = C.Counter()
for (rw, ph, rel, own), v in byrow.items():
    if own == "own key":
        ok[rw] += v
for rw, v in sorted(ok.items()):
    print(f"   {rw:40s} {v:8d}")
print("\nreads tagged 5b (an object read after its last frame and before the begin that starts it), by row:")
for key, v in sorted(tot.items()):
    if key[0] == "5b tag":
        print(f"   phase {key[1]} row {key[2]}: {v}")
print("\nrule 2 by phase:", {key[1]: v for key, v in tot.items() if key[0] == "rule 2"})
print("static reads (objects with no event yet):", sum(v for key, v in tot.items() if key[0] == "static read"))
errs = C.Counter()
for d in scenes.values():
    errs.update(d["errors"])
print("instrument errors:", dict(errs))
print("\nper scene: reads, refused, then the reads per row and rule")
for k, d in sorted(scenes.items()):
    rows = C.Counter()
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "row":
            rows[p[1]] += v
        elif p[0] == "rule 2":
            rows["rule 2"] += v
    print(f"   {' / '.join(k)}: {d['reads']} {d['refused']} " + ", ".join(f"{r} {c}" for r, c in sorted(rows.items())))
