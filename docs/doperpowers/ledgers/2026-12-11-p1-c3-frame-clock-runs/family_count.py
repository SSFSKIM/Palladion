"""Change 1's cost, a shape match over V10's writers record (same population filter as recount.py):
a play is refused when two of its leaves share a family member (the record's `pairs`) and their
windows share time (start < other's end both ways, a top-level leaf's end being the play's; members of one Succession in turn do not),
and, separately, plays whose only sharing pairs are members of one group (not a Succession) in turn,
refused unless the class pair is pinned by a run (none of the record's is). The gap test below is
kept for the record: its shape was withdrawn, so a match there is refused too."""
import json, collections as C
V = "/Users/new/.local/share/palladion-c3/v10/suspension/"
LEFT = {tuple(k) for k in json.load(open(V + "playcount-diff.json"))}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
EPS = 1e-9
video = unit = None
rows = []
for l in open(V + "writers.jsonl"):
    d = json.loads(l)
    if d["t"] == "module":
        video, unit = d.get("video"), d.get("unit")
    if d["t"] == "writers":
        d.setdefault("video", video); d.setdefault("unit", unit)
        if key(d) not in LEFT:
            rows.append(d)
SUCC = {"Succession", "Circumscribe"}  # Circumscribe is a Succession in the release (group_turns.out) and the SDK
place = lambda l: "top" if not l["chain"] else ("succ" if any(c[0] in SUCC for c in l["chain"]) else "group")


def inner(a, b):
    """The innermost group the two leaves share, as (kind, the lag of that level), or None."""
    common = None
    for x, y in zip(a["chain"], b["chain"]):
        if x != y:
            break
        common = x
    return common
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
share_any, refused, gap_ok, pc = set(), set(), set(), C.Counter()
turns, turn_pairs = set(), C.defaultdict(set)
t78 = set()
for d in rows:
    k = key(d) + (d["play"],)
    L, N = d["leaves"], d["duration"]
    if d["pairs"]:
        share_any.add(k)
    for i, j, n in d["pairs"]:
        a, b = L[i], L[j]
        if a["transform"] and b["transform"] and isinstance(a.get("props"), list) and isinstance(b.get("props"), list) \
                and set(a["props"]) != set(b["props"]):
            t78.add(k)
    deg = C.Counter()
    for i, j, n in d["pairs"]:
        deg[i] += 1; deg[j] += 1
    bad = False
    for i, j, n in d["pairs"]:
        a, b = L[i], L[j]
        ea = N if place(a) == "top" else a["end"]  # the release draws a top-level leaf to the play's end
        eb = N if place(b) == "top" else b["end"]
        if not (a["start"] < eb - EPS and b["start"] < ea - EPS):
            g = inner(a, b)
            if g is not None and g[0] not in SUCC:  # members of one group in turn: refused but for a pinned pair
                turns.add(k)
                turn_pairs[(a["cls"], b["cls"], g[0], g[1])].add(k)
            continue  # no shared time: Succession members in turn
        if a["cls"] == "_MethodAnimation" and b["cls"] == "Rotate" and place(a) == "top" and place(b) == "succ" \
                and a["end"] < N - EPS and EPS < b["start"] < N - EPS and abs(b["end"] - N) < EPS \
                and a.get("props") == ["points"] and b.get("props") == ["points"] and deg[i] == deg[j] == 1:
            gap_ok.add(k)
        bad = True
        pc[(a["cls"], b["cls"])] += 1
    if bad:
        refused.add(k)
print("plays with a sharing pair:", fv(share_any))
print("refused under change 1 (family, shared time):", fv(refused))
print("members of one group in turn on one family (refused but for a pinned pair):", fv(turns))
for pk, ks in sorted(turn_pairs.items(), key=lambda x: -len(x[1])):
    print("   ", pk, fv(ks))
print("refused in all, no group pair pinned by the record:", fv(refused | turns))
succ_turns = set()
for d in rows:
    k = key(d) + (d["play"],)
    for i, j, n in d["pairs"]:
        a, b = d["leaves"][i], d["leaves"][j]
        g = inner(a, b)
        if g is not None and g[0] in SUCC and not (a["start"] < b["end"] - EPS and b["start"] < a["end"] - EPS):
            succ_turns.add((k, a["cls"], b["cls"], g[0]))
c = C.Counter((x[1], x[2], x[3]) for x in succ_turns)
print("Succession members in turn on one family (not refused), by pair:", c.most_common(6),
      fv({x[0] for x in succ_turns}))
print("  of V10's 78:", len(refused & t78), "refused;", len(t78 - refused), "not:", sorted(t78 - refused))
print("  gap shapes admitted:", fv(gap_ok - refused))
print("  pairs (earlier, later): plays-pairs, top 12:", pc.most_common(12))
