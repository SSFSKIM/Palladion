"""The cost of part 1's co-write rule under Scene(frame_clock="manim") (the frame-clock plan's section 10,
page v3), a shape match over V10's writers record: per play of the owner's set, the leaves that share a
family member with another (the record's `pairs`, Manim's families), their classes, the groups above each
(`chain`: kind, lag_ratio, rate), windows and rates. A play is refused when any sharing pair is not admitted.
A pair is admitted only as a row of compile.py's `_SUCCESSION_TURNS` under its conditions, as far as the
record shows them: the two in turn (the earlier one ends before the later begins) under one Succession (or
Circumscribe) that is an item of the play itself (the whole chain of both), its lag_ratio 1 and its rate
linear, the pair's classes and rates a row's, both of positive length, and a FadeOut among them ending at the
play's end. The record does not tell two
Successions with equal chains apart, nor show wrappers other than as chain kinds, so this is a shape match.
Usage: python3 family_count.py <V10's suspension directory> (it holds writers.jsonl and playcount-diff.json,
the population filter V10's writers-summary.out uses); not in the repository."""
import collections as C
import json
import sys
from pathlib import Path

V = Path(sys.argv[1])
LEFT = {tuple(k) for k in json.load(open(V / "playcount-diff.json"))}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
EPS = 1e-9
ROWS = {  # compile.py's _SUCCESSION_TURNS, by the record's class names: (earlier rates, later rates)
    ("Create", "FadeOut", "Circumscribe"): ({"smooth"}, {"smooth"}),
    ("FadeIn", "FadeOut", "Succession"): ({"smooth"}, {"smooth"}),
    ("MoveAlongPath", "FadeOut", "Succession"): ({"linear"}, {"smooth"}),
    ("FadeIn", "MoveAlongPath", "Succession"): ({"smooth"}, {"linear"}),
    ("_MethodAnimation", "FadeOut", "Succession"): ({"ease_in_quad", "smooth"}, {"smooth"}),
}
SUCC = {"Succession", "Circumscribe"}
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


def admitted(a, b, N):
    """The row a sharing pair is admitted as, or None."""
    if len(a["chain"]) != 1 or a["chain"] != b["chain"] or a["chain"][-1][0] not in SUCC:
        return None
    if any(v["cls"] == "FadeOut" and abs(v["end"] - N) > 1e-6 for v in (a, b)):
        return None
    kind, lag, _ = a["chain"][-1]
    if lag != 1.0 or any(r != "linear" for _, _, r in a["chain"]):
        return None
    if not (a["end"] <= b["start"] + EPS and a["end"] - a["start"] > EPS and b["end"] - b["start"] > EPS):
        return None
    row = (a["cls"], b["cls"], kind)
    rates = ROWS.get(row)
    if rates is None or a["rate"]["name"] not in rates[0] or b["rate"]["name"] not in rates[1]:
        return None
    return row


sharing, refused, refused_pairs, turns = set(), set(), C.Counter(), C.defaultdict(set)
unpinned = C.defaultdict(set)  # a row's pair refused by its conditions: (row, why) -> plays


def why_not(a, b, N):
    """For a pair of a row's classes in one Succession-kind group: why the conditions fail."""
    if a["chain"] != b["chain"] or not a["chain"] or a["chain"][-1][0] not in SUCC:
        return "not direct members of one Succession"
    if len(a["chain"]) != 1:
        return f"inside {'/'.join(c[0] for c in a['chain'][:-1])}"
    if a["chain"][-1][1] != 1.0 or a["chain"][-1][2] != "linear":
        return "the Succession's lag or rate"
    if any(v["cls"] == "FadeOut" and abs(v["end"] - N) > 1e-6 for v in (a, b)):
        return "FadeOut ends before the play"
    return "rates or lengths"
t78 = set()
for d in rows:
    k = key(d) + (d["play"],)
    L = d["leaves"]
    if not d["pairs"]:
        continue
    sharing.add(k)
    for i, j, n in d["pairs"]:
        a, b = L[i], L[j]
        if a["transform"] and b["transform"] and isinstance(a.get("props"), list) and isinstance(b.get("props"), list) \
                and set(a["props"]) != set(b["props"]):
            t78.add(k)
        row = admitted(a, b, d["duration"])
        if row is None:
            refused.add(k)
            refused_pairs[(a["cls"], b["cls"])] += 1
            kinds = {r[2] for r in ROWS if r[:2] == (a["cls"], b["cls"])}
            if kinds and a["chain"] and a["chain"][-1][0] in kinds:
                unpinned[((a["cls"], b["cls"], a["chain"][-1][0]), why_not(a, b, d["duration"]))].add(k)
        else:
            turns[row].add(k)
print("plays with a sharing pair:", fv(sharing))
print("refused under the option (any sharing pair not admitted):", fv(refused))
print("  of V10's 78:", len(refused & t78), "refused;", len(t78 - refused), "not")
print("built (every sharing pair a row's turn):", fv(sharing - refused))
print("turns admitted per row (plays with at least one; a play may be refused for another pair):")
for row in ROWS:
    print(f"    {row}: {fv(turns[row])}, of them built {len(turns[row] - refused)}")
print("refused pairs (earlier, later): pairs, top 12:", refused_pairs.most_common(12))
print("a row's pair refused by its conditions (no clean pin for that schedule):")
for (row, why), ks in sorted(unpinned.items(), key=lambda x: -len(x[1])):
    print(f"    {row}, {why}: {fv(ks)}")
