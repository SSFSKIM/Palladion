"""PROPERTY_CONFLICT by shape (V10 for C3, 2026-12-16), from P2's census at b60c79f4b (a run: each case built by the
SDK and rejected by pld-ir build) and P1's owner-scene mirror (`conflicts`, a run of the pinned release).

Each census rejection's engine message names the node and property and the two overlapping clips by source line.
For oracle cases the lines are lines of `grammar.sdk_text(case, "exact")` (the adapter's spelling), so each clip is
mapped to the play statement or updater it comes from:
  same play     both clips on one play line (two animations of one play, or of one group, writing one property)
  updater-play  one clip from an updater (a line holding `updater`/`add_updater`/`always`) against a play
  two plays     clips on different play lines (an overlap the timeline made, e.g. a pin or a lag)
Other populations carry no spelled text here: their clips are split by same line or not, with the property.

    python3 -I pc.py CENSUS_DIR ORACLE_DIR P1_ADMIT P1_SCENES COPIES OUTDIR
"""
import collections as C
import glob
import json
import os
import re
import sys

CENSUS, ORACLE, P1_ADMIT, P1_SCENES, COPIES, OUTDIR = sys.argv[1:7]
os.makedirs(OUTDIR, exist_ok=True)
sys.path.insert(0, ORACLE)
import grammar  # noqa: E402

MSG = re.compile(r'(?:^|[^\\])"message":"((?:[^"\\]|\\.)*)"')
CLIP = re.compile(r"^(?P<node>.*?)\.(?P<prop>[A-Za-z_]+) \(the node at [^)]*\): the clip at [^:]*:(?P<l1>\d+) \[[^)]*\) "
                  r"overlaps the clip at [^:]*:(?P<l2>\d+) \[")
rows = []
for f in sorted(glob.glob(os.path.join(CENSUS, "*.jsonl"))):
    for line in open(f):
        d = json.loads(line)
        if "PROPERTY_CONFLICT" not in (d.get("codes") or []):
            continue
        msgs = [m for m in MSG.findall(d.get("tail") or "")]
        parsed = [CLIP.match(json.loads('"' + m + '"')) for m in msgs]
        parsed = [p for p in parsed if p]
        rec = {"pop": d["pop"], "case": d["case"], "n_msgs": len(msgs)}
        if not parsed:
            rec.update(shape="message not parsed (tail truncated)")
            rows.append(rec)
            continue
        p = parsed[0]
        node, prop, l1, l2 = p["node"], p["prop"], int(p["l1"]), int(p["l2"])
        rec.update(node=re.sub(r"\[.*\]", "[]", node), key=(re.findall(r"\[(.*)\]", node) or [None])[0], prop=prop)
        if d["pop"] == "oracle" and d["case"].startswith("v1-"):
            try:
                text = grammar.sdk_text(grammar.sample(int(d["case"][3:])), "exact").splitlines()
            except Exception as e:  # noqa: BLE001
                rec.update(shape=f"spelling failed: {type(e).__name__}")
                rows.append(rec)
                continue
            a, b = text[l1 - 1] if 0 < l1 <= len(text) else "", text[l2 - 1] if 0 < l2 <= len(text) else ""
            upd = [("updater" in x or "add_updater" in x or ".always" in x) for x in (a, b)]
            if any(upd) and not all(upd):
                shape = "updater-play"
            elif l1 == l2:
                shape = "same play"
            else:
                shape = "two plays"
            names = re.findall(r"\b([A-Z][A-Za-z]+)\(", a if l1 == l2 else a + " " + b)
            rec.update(shape=shape, anims=sorted(set(n for n in names if n not in ("Parallel", "Sequential", "Wait")))[:8],
                       line_a=a.strip(), line_b=b.strip() if l2 != l1 else "")
        else:
            rec.update(shape="same line" if l1 == l2 else "different lines")
        rows.append(rec)

with open(os.path.join(OUTDIR, "pc.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")

L = ["# PROPERTY_CONFLICT by shape (P2's census at b60c79f4b: a run)", "", f"Rejections: {len(rows)}.", "",
     "| population | shape | cases |", "|---|---|---|"]
for (pop, shape), n in sorted(C.Counter((r["pop"], r["shape"]) for r in rows).items(), key=lambda t: (t[0][0], -t[1])):
    L.append(f"| {pop} | {shape} | {n} |")
L += ["", "| population | property | cases |", "|---|---|---|"]
for (pop, prop), n in sorted(C.Counter((r["pop"], r.get("prop")) for r in rows).items(), key=lambda t: (t[0][0], -t[1])):
    L.append(f"| {pop} | {prop} | {n} |")
o = [r for r in rows if r["pop"] == "oracle" and r.get("anims") is not None]
L += ["", "Oracle, by shape and the animations on the clip lines (top 15):", "", "| shape | animations | cases |",
      "|---|---|---|"]
for (shape, an), n in C.Counter((r["shape"], ", ".join(r["anims"])) for r in o).most_common(15):
    L.append(f"| {shape} | {an} | {n} |")

# P1's owner scenes: the mirror's conflicts (a run of the pinned release) and P1's verdicts
kept = {tuple(x) for x in json.load(open(COPIES))["kept"]}
scenes = json.load(open(P1_SCENES))["default"]
fires = [k for k, v in scenes.items() if "PROPERTY_CONFLICT" in v["fires"]]
first = [k for k, v in scenes.items() if v["first"] == "PROPERTY_CONFLICT"]


def fmt(keys):
    keys = set(keys)
    return f"{len({k for k in keys if tuple(k.split('|')) in kept})} [{len(keys)}]"


det = []
want = {tuple(k.split("|")) for k in fires}
for line in open(P1_ADMIT):
    if '"conflicts"' not in line:
        continue
    d = json.loads(line)
    if d.get("t") != "admit" or (d["video"], d["unit"], d["scene"]) not in want:
        continue
    det.append({"scene": "|".join((d["video"], d["unit"], d["scene"])), "conflicts": d.get("conflicts", [])[:6]})
json.dump(det, open(os.path.join(OUTDIR, "p1_conflicts.json"), "w"), indent=0)
L += ["", "## Owner scenes (P1's mirror at b60c79f4b: a run of the pinned release)", "",
      f"PROPERTY_CONFLICT fires on {fmt(fires)}; it is the first refusal of {fmt(first)}. The conflicts recorded "
      "(frame, aspect, writers) are in `p1_conflicts.json`."]
open(os.path.join(OUTDIR, "pc.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L))
