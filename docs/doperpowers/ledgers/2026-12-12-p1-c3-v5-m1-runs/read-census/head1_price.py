"""Head 1, narrowed (V5's fallback, 368147199), priced on the release's own play trees (V10 for C3, 2026-12-13).

    python3 head1_price.py shapes5.jsonl run6.jsonl > head1-price.out
    FLAG=ndu python3 head1_price.py shapes5.jsonl run6.jsonl > head1-price-ndu.out   # a non-dt updater instead

shapes5.jsonl is the WRITERS=5 run of every bake scene (playlist-shapes5.py; price.record): per play with two or more
leaves or a group, its tree with each item's interval in the play (s, e), each group's kind, and per leaf whether its
receiver's family carries a dt updater before the play's begin (`dtu`). A holder is a leaf with `dtu`; the head's
stateful updater is that dt updater. A single-leaf play is not recorded: it is a play of its own and builds.

Per holder: whether its interval spans the play (s = 0 and e = duration, 1e-6); whether it sits under a Succession and
where (first, last, middle member at each Succession on its path; inside an AnimationGroup member of one); whether the
release begins it at the play's begin (not under a Succession, or in the first slot of every Succession on its path)
and finishes it at the play's end (not under a Succession, or every Succession on its path ends at the play's end and
has it in its last slot; V5's reading of `_release_finish`, 2026-12-13: AnimationGroup and LaggedStart begin and
finish every member with themselves, a Succession each member in its slot).

The holder set is every leaf, of any class, live or frozen, whose receiver's family carries the updater: a group's
own suspension (an AnimationGroup suspends the group of its members' objects from its begin to its finish) covers no
object outside its leaves' receiver families, so a group suspender always has such a leaf under it, except a group
given an explicit `group=` holding an object no leaf of it animates, which this record cannot see. Plays are classed by their holders; scenes by their worst play."""
import collections as C, json, sys

EPS = 1e-6
import os
FLAG = os.environ.get("FLAG", "dtu")
core = set()
for line in open(sys.argv[2]):
    d = json.loads(line)
    if d.get("t") == "reads" and "video" in d:
        core.add((d["video"], d["unit"], d["scene"]))


def holders(play):
    out = []

    def walk(n, path):
        if "m" not in n:
            if n.get(FLAG):
                out.append((n, path))
            return
        k = len(n["m"])
        for j, c in enumerate(n["m"]):
            pos = "only" if k == 1 else "first" if j == 0 else "last" if j == k - 1 else "middle"
            walk(c, path + [(n["k"], pos, n["c"], n["e"])])
    for t in play["top"]:
        walk(t, [])
    return out


def classify(play):
    D = play["duration"]
    hs = holders(play)
    if not hs:
        return None, []
    rows = []
    for n, path in hs:
        span = abs(n["s"]) < EPS and abs(n["e"] - D) < EPS
        succ = [p for p in path if p[0] == "Succession"]
        rbeg = all(p[1] in ("first", "only") for p in succ)
        rfin = all(p[1] in ("last", "only") and abs(p[3] - D) < EPS for p in succ)
        if succ:
            i = max(i for i, p in enumerate(path) if p[0] == "Succession")
            inner = path[i + 1:]
            where = "Succession " + path[i][1] + (" member, inside an AnimationGroup member" if inner else " member")
        else:
            where = "no Succession"
        rows.append({"span": span, "where": where, "rbeg": rbeg, "rfin": rfin, "c": n["c"],
                     "top_single": len(play["top"]) == 1})
    if all(r["span"] for r in rows):
        cls = "every holder spans its play"
    elif any(r["where"] != "no Succession" and not r["span"] for r in rows):
        cls = "a holder under a Succession, not spanning"
    elif all(r["rfin"] for r in rows) and any(r["span"] for r in rows):
        cls = "a non-spanning holder beside a spanning one, every holder finished by the release at the play's end"
    elif all(r["rfin"] for r in rows):
        cls = "non-spanning holders only, every one finished by the release at the play's end"
    else:
        cls = "other"
    return cls, rows


plays = C.Counter(); scenes = C.defaultdict(set); scenes_core = C.defaultdict(set); detail = C.Counter()
allsc, allsc_core = set(), set()
held_sc, held_core = set(), set()
examples = C.defaultdict(list)
for line in open(sys.argv[1]):
    d = json.loads(line)
    if d.get("t") != "shape":
        continue
    k = (d["video"], d["unit"], d["scene"])
    allsc.add(k)
    if k in core:
        allsc_core.add(k)
    cls, rows = classify(d)
    if cls is None:
        continue
    held_sc.add(k)
    if k in core:
        held_core.add(k)
    plays[cls] += 1
    scenes[cls].add(k)
    if k in core:
        scenes_core[cls].add(k)
    for r in rows:
        detail[(cls, r["where"], "spans" if r["span"] else "does not span", f"release begins at play's begin {r['rbeg']}",
                f"finishes at its end {r['rfin']}", r["c"])] += 1
    if len(examples[cls]) < 12:
        examples[cls].append(f"{d['video']}/{d['unit']}/{d['scene']} play {d['play']} ({d['line']}), duration {d['duration']}")

print(f"plays recorded (two or more leaves, or a group): scenes {len(allsc)}, of them core {len(allsc_core)}")
print(f"scenes with a holder (a leaf whose receiver's family carries a {'dt' if FLAG == 'dtu' else 'non-dt'} updater) in such a play: {len(held_sc)}, core {len(held_core)}")
print("\nplays and scenes by class (all bake scenes; core 557 in the last column):")
for cls, n in plays.most_common():
    print(f"   {n:5d} plays  {len(scenes[cls]):4d} scenes  {len(scenes_core[cls]):4d} core   {cls}")
print("\nholders by class, place, span, the release's begin and finish, and leaf class:")
for k, n in sorted(detail.items(), key=lambda t: (t[0][0], -t[1])):
    print(f"   {n:5d}  " + " | ".join(str(x) for x in k))
print("\nplays, by class (first 12):")
for cls, ex in examples.items():
    print(f"   {cls}:")
    for e in ex:
        print(f"      {e}")
