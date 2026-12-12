"""C3's Succession rule over the follow-up's `succx` lines (playlist.py with SUCC_EXACT=1).
python3 -I succx_summary.py SUCCX.jsonl DIFF.json [POPULATION_SCENES_FROM.jsonl]"""
import json, sys, collections as C
LEFT = {tuple(k) for k in json.load(open(sys.argv[2]))}
DEAD = {"ReplacementTransform", "TransformFromCopy", "ClockwiseTransform", "CounterclockwiseTransform", "FadeTransform",
        "FadeTransformPieces", "TransformMatchingShapes", "TransformMatchingTex"}
key = lambda d: (d.get("video"), d.get("unit"), d["scene"])
rows, errs = [], []
for l in open(sys.argv[1]):
    d = json.loads(l)
    if d["t"] == "succx" and key(d) not in LEFT:
        rows.append((key(d) + (d["play"],), d))
    elif d["t"] == "succx_error":
        errs.append(d)
fv = lambda ks: f"{len(ks)} plays; {len({k[:3] for k in ks})} scenes, {len({k[:2] for k in ks})} files, {len({k[0] for k in ks})} videos"
P = print
P(f"Succession plays (any depth): {fv({k for k, _ in rows})}; Successions {len(rows)}, at depth 0 {sum(1 for _, d in rows if not d['depth'])}, "
  f"deeper {sum(1 for _, d in rows if d['depth'])}; errors {len(errs)}")
short = {k for k, d in rows if not d["depth"] and d["run_time"] < d["duration"]}
P(f"  top level shorter than its play (its alpha runs past 1, unclipped, as the release does): {fv(short)}")
P(f"  with a zero-length member: {fv({k for k, d in rows if any(r == 0 for r in d['run_times'])})}")
nl = [(k, d) for k, d in rows if not d["linear"]]
P(f"  own rate function not linear: {fv({k for k, _ in nl})} {dict(C.Counter(d['rate'] for _, d in nl))}")
P(f"  an enclosing group's rate not linear: {fv({k for k, d in rows if any(r != 'linear' for r in d['chain_rates'])})}")
for fps in ("30", "15", "60"):
    dead, notown, deadcls = set(), C.Counter(), C.Counter()
    for k, d in rows:
        for m, w in zip(d["members"], d["windows"][fps]):
            if not w[4]:
                notown[m[0] + (" (group with members)" if m[2] else "")] += 1
                if m[2] or m[0] in DEAD:
                    dead.add(k)
                    deadcls[m[0]] += 1
    P(f"\nat {fps} fps: a dead end in {fv(dead)}")
    P(f"  dead-end members by class: {dict(deadcls.most_common())}")
    P(f"  every member whose window is not its own, by class: {notown.most_common()}")
P("\nThe dead-end class list is provisional (C3, 2026-12-12): ReplacementTransform's kind; the table above is unpruned.")
P("\nSuccessions by their chain of enclosing groups (outermost first):")
ch = C.defaultdict(set)
for k, d in rows:
    ch[" > ".join(d["chain"] + ["Succession"])].add(k)
for c, ks in sorted(ch.items(), key=lambda x: -len(x[1])):
    P(f"  {c}: {fv(ks)}")
deep = {k for k, d in rows if len(d["chain"]) >= 2 and any(g in ("LaggedStart",) for g in d["chain"])}
P(f"two or more levels deep with a LaggedStart among the enclosing groups: {fv(deep)}")
deep2 = {k for k, d in rows if len(d["chain"]) >= 2}
P(f"two or more levels deep, any enclosing groups: {fv(deep2)}")
