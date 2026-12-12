"""The cost of part 1's co-write rule under Scene(frame_clock="manim") at the floor (the frame-clock plan's
section 10, page v4), a shape match over V10's writers record. Every play of the owner's set in which two
leaves share a family member (the record's `pairs`, by Manim's `mobject` families: TransformFromCopy's target,
not its source) is refused, however the two are scheduled. Per reason, by the groups above the two leaves (the
record's `chain`: kind, lag_ratio, rate): both at the play's level (one frame), members of one Succession or
Circumscribe (in turn or not), members of another group, or on two branches. The record does not tell two
groups with equal chains apart, so this is a shape match. Also counted: the plays a Circumscribe admitted as
one writer would bring back (every sharing pair its own Create then FadeOut, the Circumscribe an item of the
play itself ending on the play's last frame), and the plays the build's wider footprint may add (a morph's or
fade-transform's target, which the build puts on at the end, is no family of the record's: a leaf of those
classes beside another leaf other than a Wait, in a play not already refused). The record holds only plays
with a sharing pair, so it cannot show plays the wider footprint adds outside them.
Usage: python3 family_count.py <V10's suspension directory> (it holds writers.jsonl and playcount-diff.json,
the population filter V10's writers-summary.out uses); not in the repository."""
import collections as C
import json
import sys
from pathlib import Path

V = Path(sys.argv[1])
LEFT = {tuple(k) for k in json.load(open(V / "playcount-diff.json"))}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
SUCC = {"Succession", "Circumscribe"}
TARGETS = {"ReplacementTransform", "ClockwiseTransform", "CounterclockwiseTransform", "FadeTransform",
           "FadeTransformPieces", "TransformMatchingShapes"}
video = unit = None
rows = []
for line in open(V / "writers.jsonl"):
    d = json.loads(line)
    if d["t"] == "module":
        video, unit = d.get("video"), d.get("unit")
    if d["t"] == "writers":
        d.setdefault("video", video); d.setdefault("unit", unit)
        if key(d) not in LEFT:
            rows.append(d)
fv = lambda ks: (f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, "
                 f"{len({k[0] for k in ks})} videos")


def reason(a, b) -> str:
    if not a["chain"] or not b["chain"]:
        return "at the play's level (one frame)" if not a["chain"] and not b["chain"] else "on two branches"
    common = None
    for g, h in zip(a["chain"], b["chain"]):
        if g != h:
            break
        common = g
    if common is None:
        return "on two branches"
    return "members of one Succession or Circumscribe" if common[0] in SUCC else "members of another group"


def circumscribe_unit(a, b, N) -> bool:
    return ((a["cls"], b["cls"]) == ("Create", "FadeOut") and a["chain"] == b["chain"]
            and [c[0] for c in a["chain"]] == ["Circumscribe"] and abs(b["end"] - N) <= 1e-6)


sharing, by_reason, pairs_by_cls, circ_only, t78 = set(), C.defaultdict(set), C.Counter(), set(), set()
target_plays = set()
for d in rows:
    k = key(d) + (d["play"],)
    L = d["leaves"]
    if any(x["cls"] in TARGETS or any(c[0] in TARGETS for c in x["chain"]) for x in L) and \
            sum(1 for x in L if x["cls"] != "Wait") > 1:
        target_plays.add(k)
    if not d["pairs"]:
        continue
    sharing.add(k)
    unit_only = True
    for i, j, n in d["pairs"]:
        a, b = L[i], L[j]
        if a["transform"] and b["transform"] and isinstance(a.get("props"), list) and isinstance(b.get("props"), list) \
                and set(a["props"]) != set(b["props"]):
            t78.add(k)
        by_reason[reason(a, b)].add(k)
        pairs_by_cls[(a["cls"], b["cls"])] += 1
        unit_only = unit_only and circumscribe_unit(a, b, d["duration"])
    if unit_only:
        circ_only.add(k)
print("plays the record holds (it holds only plays with a sharing pair): " + fv({key(d) + (d["play"],) for d in rows}))
print("leaves of a target-taking class (or under one):",
      sum(1 for d in rows for x in d["leaves"] if x["cls"] in TARGETS or any(c[0] in TARGETS for c in x["chain"])),
      "in", fv({key(d) + (d["play"],) for d in rows if any(x["cls"] in TARGETS or any(c[0] in TARGETS
                                                                                       for c in x["chain"])
                                                             for x in d["leaves"])}))
print("refused under the option at the floor (a sharing pair): " + fv(sharing))
print("  of V10's 78:", len(sharing & t78), "refused;", len(t78 - sharing), "not")
print("per reason (plays with at least one such pair; a play may count under several):")
for r, ks in sorted(by_reason.items(), key=lambda x: -len(x[1])):
    print(f"    {r}: {fv(ks)}")
print("sharing pairs (earlier, later) by class, top 12:", pairs_by_cls.most_common(12))
print("brought back by a Circumscribe admitted as one writer ending on the play's last frame: " + fv(circ_only))
print("the wider footprint's additions among them (a target-taking leaf beside another, not already refused): "
      + fv(target_plays - sharing) + "; plays without a sharing pair are not in the record, so the additions there "
      "are not counted")
