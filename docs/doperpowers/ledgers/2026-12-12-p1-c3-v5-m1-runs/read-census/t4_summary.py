"""Tag 4 for V1's T2 and W1 (V10 for C3, 2026-12-14): per bucket-K rule-2 read key of the 47 scenes refused by rule 2
alone, per play: the frames a call writes the aspect read, against the play's frames from the first read of the object
in it, and whether each write is outright; then the key counts by the other tags.

    python3 t4_summary.py t4.jsonl r2-scenes.json > t4-summary.out"""
import collections as C, json, sys
SURV = {"survives: the animation rewrites it after the write", "write on top: carries the animation's step"}
want = json.load(open(sys.argv[2]))
import os
if os.environ.get("KEEP"):  # distinct scenes only: copies.py's union of rules (i) and (ii), the latest copy kept
    keep = {"/".join(k) for k in json.load(open(os.environ["KEEP"]))["kept"]}
    want = {k: w for k, w in want.items() if k in keep}
    print(f"DISTINCT SCENES ({os.environ['KEEP']}): {len(want)} of the rule-2 scenes, "
          f"{sum(1 for w in want.values() if w['alone'])} refused by rule 2 alone")
else:
    print(f"FILES COUNTED WITH THEIR COPIES: {len(want)} rule-2 scenes, {sum(1 for w in want.values() if w['alone'])} "
          "refused by rule 2 alone")
units, recs = [], {}
for line in open(sys.argv[1]):
    d = json.loads(line)
    if d.get("t") == "unit":
        units.append(d)
    if d.get("t") == "reads" and "video" in d:
        k = f"{d['video']}/{d['unit']}/{d['scene']}"
        if k in want:
            recs[k] = d
print(f"units {len(units)}, nonzero exit {sum(1 for u in units if u['code'])}, unit-seconds "
      f"{sum(u['seconds'] for u in units):.0f}; scenes {len(recs)}; raised {sum(1 for d in recs.values() if d['error'])}; "
      f"rider errors {dict(sum((C.Counter(d['errors']) for d in recs.values()), C.Counter()))}")


def tag4(plays):
    """every frame written, every tested write outright / some frame skipped / some write relative / untested"""
    skip = rel = untested = False
    for p in plays:
        span, first = p["span"], p["first_read"]
        if span is None:
            untested = True
            continue
        lo = max(span[0], first if first is not None else span[0])
        frames = set(range(lo, span[1] + 1))
        if frames - set(p["written"]):
            skip = True
        t = p["test"]
        if any(k.startswith("relative") for k in t):
            rel = True
        if not any(k.startswith("outright") for k in t) and not any(k.startswith("relative") for k in t):
            untested = True
    if rel:
        return "some write relative"
    if skip:
        return "some frame of the span has no write"
    if untested:
        return "untested"
    return "every frame written, outright"


tab, tests = C.Counter(), C.Counter()
lines = []
for k, w in sorted(want.items()):
    if not w["alone"] or k not in recs:
        continue
    d = recs[k]
    t4 = {tuple(kk): v for kk, v in d.get("t4", [])}
    keys = C.defaultdict(lambda: [C.Counter(), set(), set(), None])
    for key, v in d.get("r2path", {}).items():
        p = key.split(" | ")
        if p[0] != "K":
            continue
        kk = keys[tuple(p[:9])]
        kk[0][p[9]] += v
        kk[1].add(p[6])
        kk[2].add("copies changed" if p[15] == "copies changed by updaters" else "copies unchanged")

    def ok(paths):
        ps = set(paths)
        return bool(ps & SURV) and not {x for x in ps - SURV if "undecided" not in x and "no step" not in x}
    grp = "survives" if all(ok(v[0]) for v in keys.values()) else "undecided"
    lines.append(f"- {k} [{grp}]")
    for kk, (paths, ph, cc, _x) in sorted(keys.items()):
        plays = t4.get(kk, [])
        for p in plays:
            for tk, n in p["test"].items():
                tests[tk] += n
        tg = tag4(plays) if plays else "no tag-4 record"
        tab[(grp, "/".join(sorted(ph)), "/".join(sorted(cc)), "survives" if ok(paths) else "undecided", tg)] += 1
        pl = "; ".join(f"play {p['play']}: written {len(p['written'])} of span {p['span']} from {p['first_read']}, "
                       f"{p['writers']}, {p['test']}" for p in plays[:4])
        lines.append(f"  - `{kk[1]}` {kk[2]}.{kk[3]} ({kk[4]}) row {kk[5]} {kk[6]} {kk[7]}: {tg}. {pl}")
print("\nwrite tests (all keys): " + json.dumps(dict(tests.most_common())))
print("\nkeys by (group, phase, copies, key verdict, tag 4), a run of each scene:")
for k_, n in tab.most_common():
    print(f"   {n:>4}  " + " | ".join(k_))
print()
print("\n".join(lines))
