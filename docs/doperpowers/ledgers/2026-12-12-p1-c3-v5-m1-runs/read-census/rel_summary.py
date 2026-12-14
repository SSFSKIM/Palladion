"""Runs 5a and 5b (V10 for C3 and V5, 2026-12-13): reads5.py with REL=1.
5a, row 3 at O and C by when its finish ran, over the picked units whose scripts can finish a clip before a play's
end (pick-rel.json); 5b, the lagged ended member (row 2b, "interpolate older than k-1") over its six scenes at a
watch set of 2,000 (pick-older.json).

    python3 rel_summary.py rel.jsonl older.jsonl reads5.jsonl > rel-summary.out"""
import collections as C, json, sys

RD = "aspect, rule 4 narrow"


def load(f):
    sc, un = {}, []
    for line in open(f):
        d = json.loads(line)
        if d.get("t") == "reads" and "video" in d:
            sc[(d["video"], d["unit"], d["scene"])] = d
        elif d.get("t") == "unit":
            un.append(d)
    return sc, un


R, RU = load(sys.argv[1])
O, OU = load(sys.argv[2])
P, _ = load(sys.argv[3])
for lab, sc, un in (("5a (relation)", R, RU), ("5b (lagged member)", O, OU)):
    same = sum(1 for k, d in sc.items() if k in P and d["refused_n"] == P[k]["refused_n"])
    print(f"{lab}: units {len(un)}, late {sum(1 for u in un if u['late'])}, nonzero exit "
          f"{sum(1 for u in un if u['code'])}, unit-seconds {sum(u['seconds'] for u in un):.0f}; scenes {len(sc)}, "
          f"raised {sum(1 for d in sc.values() if d['error'])}; rider errors "
          f"{dict(sum((C.Counter(d['errors']) for d in sc.values()), C.Counter()))}; refused counts as run 3's in "
          f"{same} of {len(sc)}")


def table(sc, fam):
    c = C.Counter()
    for d in sc.values():
        for key, v in d["counts"].items():
            p = key.split(" | ")
            if p[0] == fam and p[1] == RD:
                c[tuple(p[2:])] += v
    return c


print("\n==== 5a: row 3 at O and C (narrow reading), per phase and class, by when the finish ran;"
      " the read against left (members still hold the finish's state), shown(k), shown(k-1)")
r3 = table(R, "rel3")
by = C.defaultdict(C.Counter)
for k, v in r3.items():
    by[(k[0], k[1], k[2])][k[3:]] += v
for key in sorted(by, key=lambda t: (t[2] != "clip ended at an earlier boundary", t[0], -sum(by[t].values()))):
    tot = sum(by[key].values())
    print(f"   {tot:9d}  {key[0]} | {key[1]:24s} | {key[2]}")
    if key[2] != "clip ended at an earlier boundary" or tot < 0:
        for k2, v in by[key].most_common():
            print(f"               {v:7d}  {' | '.join(k2)}")
whens = C.Counter()
for k, v in r3.items():
    whens[k[2]] += v
print("   by when: " + "; ".join(f"{k} {v}" for k, v in whens.most_common()))
ended_states = C.Counter()
for k, v in r3.items():
    if k[2] == "clip ended at an earlier boundary":
        ended_states[k[3:]] += v
print("   ended at an earlier boundary, all classes, by state: " + "; ".join(f"{' / '.join(k)} {v}"
                                                                          for k, v in ended_states.most_common()))
sites = [s for d in R.values() for s in d.get("rel3_sites", []) if s["reading"] == RD]
print(f"   sites of the reads not ended at an earlier boundary ({len(sites)} kept, 60 a scene at most):")
for s in sites[:40]:
    print("      " + json.dumps(s))
scn = C.defaultdict(set)
for k, d in R.items():
    for key, v in d["counts"].items():
        p = key.split(" | ")
        if p[0] == "rel3" and p[1] == RD and p[4] != "clip ended at an earlier boundary":
            scn[p[4]].add(k)
for w, s in scn.items():
    print(f"   scenes with '{w}': {len(s)}: " + ", ".join(f"{k[0]}/{k[1]}/{k[2]}" for k in sorted(s)))

print("\n==== 5b: the lagged ended member (narrow reading): left (members still hold their last interpolate's state),"
      " shown(k), shown(k-1), by rate function")
o5 = table(O, "older5")
for k, v in sorted(o5.items(), key=lambda t: -t[1]):
    print(f"   {v:9d}  {' | '.join(k)}")
tot = sum(o5.values())
rf = C.Counter()
for k, v in o5.items():
    rf[(k[2], k[3], k[4], k[5])] += v
print(f"   total {tot} (run 3 counted 8,700 on this row in these six scenes); by rate function and state:")
for k, v in rf.most_common():
    print(f"   {v:9d}  {' | '.join(k)}")
