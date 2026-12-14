"""The pins proposal (V10 for C3, 2026-12-13): the cells the census supplies on the release's side, in the order of
the scenes each admission opens, from run 6's per-scene counts, with a pin scene for each and the cost of recording it.

    python3 pins_order.py run6.jsonl reads5.jsonl page-admissions.json > pins-order.out

The pool is every cell that run6_summary's 'matched' mode admits and the page's pins do not (its matched reads and no
unexplained mismatch), tagged by where its admission stands: on the page's 'What the census supplies' list, row 7 at
O, C, A or F (checked by run 6 against the play-entry capture), or matched by run 6 and on no list yet. Order: greedy
over bundles, a bundle being one cell or the remaining refused cells of a scene; at each step the bundle that opens
the most K-only scenes per cell it adds (ties: more scenes, then more reads), its cells then admitted. A pin scene for
a cell is the scene with the most matched reads of it in the cheapest unit (run 6's unit-seconds: a full rider run of
the unit, the upper bound of a recording run of one scene)."""
import collections as C, contextlib, io, json, runpy, sys

with contextlib.redirect_stdout(io.StringIO()):
    G = runpy.run_path("run6_summary.py", run_name="run6_summary")
R6, cellb, admitted, matched, LIST, PINS, RD = (G[k] for k in ("R6", "cellb", "admitted", "matched", "LIST", "PINS", "RD"))

units = {}
for x in open(sys.argv[1]):
    if '"t": "unit"' in x:
        u = json.loads(x)
        units[(u.get("video"), u.get("unit"))] = u["seconds"]

allcells = {(r, p, c) for cb in cellb.values() for (r, p, c, b) in cb}
pool = {c for c in allcells if not admitted(c, "pins today") and admitted(c, "matched")}


def tag(c):
    if c in LIST:
        return "page list"
    if c[0] == "7":
        return "row 7, run 6"
    return "run 6 only"


def kref(k, extra):
    return {(r, p, c) for (r, p, c, b), v in cellb[k].items() if v and b == "K"
            and not admitted((r, p, c), "pins today") and (r, p, c) not in extra}


reads = C.Counter()
for cb in cellb.values():
    for (r, p, c, b), v in cb.items():
        reads[(r, p, c)] += v

# per-scene matched reads per pool cell
per = C.defaultdict(C.Counter)
for k, d in R6.items():
    for key, v in d["counts"].items():
        q = key.split(" | ")
        if q[1:2] != [RD]:
            continue
        if q[0] == "chk6" and q[5].startswith("match"):
            r = G["norm_tag"](q[2], q[3])[0]
            per[(r, q[3], q[4])][k] += v
        elif q[0] == "row7chk" and q[3].startswith("entry equal"):
            per[("7", q[2], "-")][k] += v
        elif q[0] == "older5" and q[5] == "left equal":
            per[("interpolate older than k-1", q[2], q[3])][k] += v

adm = set()
start = {k for k in R6 if kref(k, adm)}
floor = {k for k in start if kref(k, adm) - pool}
print(f"K only under the page's pins: {len(start)} scenes; floor with every pool cell admitted: {len(floor)} "
      f"(refused by a cell no run supplies); pool: {len(pool)} cells")
print("\nstep  opens  line  reads      where           cell(s); pin scene (unit-seconds)")
step, line, cost, picked_units = 0, len(start), 0.0, set()
while True:
    open_ = {k: kref(k, adm) for k in R6 if kref(k, adm)}
    cands = {frozenset([c]) for c in pool - adm} | {frozenset(v) for v in open_.values() if v <= pool}
    best = None
    for b in cands:
        n = sum(1 for v in open_.values() if v <= b)
        if not n:
            continue
        key = (n / len(b), n, sum(reads[c] for c in b))
        if best is None or key > best[0]:
            best = (key, b, n)
    if best is None:
        break
    _, b, n = best
    step += 1
    line -= n
    for c in sorted(b):
        adm.add(c)
        sc = per.get(c, {})
        pick = min(sc, key=lambda k: (units.get((k[0], k[1]), 1e9), -sc[k])) if sc else None
        sec = units.get((pick[0], pick[1])) if pick else None
        if pick and (pick[0], pick[1]) not in picked_units:
            picked_units.add((pick[0], pick[1]))
            cost += sec or 0
        where = f"{pick[0]}/{pick[1]}/{pick[2]} ({sec:.0f} s)" if pick else "no matched read"
        print(f"{step:4d}  {n if c == sorted(b)[0] else '':>5}  {line if c == sorted(b)[0] else '':>4}  "
              f"{reads[c]:9d}  {tag(c):14s}  {c}; {where}")
rest = sorted(pool - adm, key=lambda c: -reads[c])
print(f"\nafter the ordered pins: K only {line}; recording cost (distinct units, run 6's unit-seconds): {cost:.0f} s "
      f"over {len(picked_units)} units")
print(f"pool cells that open no scene (admitted already by the line's other cells or refused elsewhere): {len(rest)}")
for c in rest:
    print(f"      {reads[c]:9d}  {tag(c):14s}  {c}")
