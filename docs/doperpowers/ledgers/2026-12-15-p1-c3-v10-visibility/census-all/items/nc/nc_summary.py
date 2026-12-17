"""The nested co-write run's summary (M1 for V10, C3, 2026-12-17): V3's census-mirror predicate (nested-cowrite-mirror-
spec.md), CE side only, on the 793 [1,032] exact-pass scenes (ratio-pick.json, as C3 narrowed it) rerun under
admit-nc.py (census + nc_hooks.py, record-only). Measured (census mirror): a run of the mirror, not an SDK build; main
is untranslated, so every flag is unsplit.

At each play's begin, every leaf with its real interval in play time; a pair of whole-style writers is flagged when
their families intersect, their intervals overlap by more than 1e-9 and one of them is nested in a group below the play.
Pairs of two top-level writers (the flat form, P1's co-write rule) and pairs with a points-only writer are counted apart.
A flagged play is dominated when, in every pair, the later writer's interval covers the earlier one's.

No pre-filter: helper-built groups are visible only at run time. Census admit lines keep no per-play leaf or group
classes, P1's `conflicts` is the flat form and cannot bound nested pairs, and item 6 records redraws, not leaves, so no
earlier record can be shown not to drop a true flag; all 793 are rerun.

Splits: the 605 [801] that pass lowering in item 5's ratio run, and the 589 [783] of those the lag PR also builds
(ratio_summary.py's DECIDED and lag_refused by AST, P1's outcome() on that run's admit lines).

    python3 nc_summary.py nc.jsonl census-verdicts.jsonl ADMIT_SUMMARY.py RATIO_SUMMARY.py ratio.jsonl OUT.md FLAGS.jsonl"""
import ast
import collections as C
import json
import os
import sys

RUN, VERD, ADS, RS, RAT, OUT, FLAGS = sys.argv[1:8]
ns = {"__file__": os.path.abspath(ADS), "__name__": "admit_summary"}
SKIP = ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR", "cp[", "core_set")
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in SKIP):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome = ns["outcome"]
rns = {}
for n in ast.parse(open(RS).read()).body:
    if (isinstance(n, ast.Assign) and any(getattr(t, "id", None) == "DECIDED" for t in n.targets)) or \
            (isinstance(n, ast.FunctionDef) and n.name == "lag_refused"):
        exec(compile(ast.Module([n], []), RS, "exec"), rns)
DECIDED, lag_refused = rns["DECIDED"], rns["lag_refused"]

files, builds = {}, set()
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
    if d.get("exact", [None])[0] == "builds":
        builds.add(d["kept"])


def units(path):
    out, buf = {}, []
    for line in open(path):
        try:
            d = json.loads(line)
        except ValueError:
            buf = []
            continue
        if d.get("t") != "unit":
            buf.append(d)
            continue
        out["|".join((d["video"], d["unit"], d["only"][0]))] = (d, buf)
        buf = []
    return out


def sf(s):
    return f"{len(s)} [{sum(files[x] for x in s)}]"


still, today = set(), set()
for k, (ud, lines) in units(RAT).items():
    adm = [x for x in lines if x.get("t") == "admit"]
    rat = [x for x in lines if x.get("t") == "ratio"]
    if k in builds and adm and rat and outcome(adm[0], "default")[0] == "builds" \
            and not any(rat[0]["counts"].get(t) for t in DECIDED):
        still.add(k)
        if not any(lag_refused(x) for x in rat[0]["lag_glyph"]):
            today.add(k)

rows = units(RUN)
ran, errs, missing, changed = set(), [], [], []
flags, flat, pts = [], set(), set()
tot, errs_h = C.Counter(), C.Counter()
for k in sorted(builds):
    if k not in rows:
        missing.append(k)
        continue
    ud, lines = rows[k]
    adm = [x for x in lines if x.get("t") == "admit"]
    nc = [x for x in lines if x.get("t") == "nc"]
    if not adm or not nc:
        errs.append((k, f"no record: late {ud['late']}, exit {ud['code']}"))
        continue
    ran.add(k)
    if outcome(adm[0], "default")[0] != "builds":
        changed.append(k)
    for s in nc:  # one line a scene class; a unit is one kept scene
        tot["plays"] += s["plays"]
        tot["flat_pairs"] += s["flat_pairs"]
        tot["flat_plays"] += s["flat_plays"]
        tot["points_pairs"] += s["points_only_pairs"]
        tot["points_plays"] += s["points_only_plays"]
        errs_h.update(s["errors"])
        if s["flat_pairs"]:
            flat.add(k)
        if s["points_only_pairs"]:
            pts.add(k)
        for f in s["flagged"]:
            flags.append((k, s["scene"], f))

flagged = {k for k, _, _ in flags}
undominated = {k for k, _, f in flags if not f["dominated"]}
rel = C.defaultdict(set)
for k, _, f in flags:
    for p in f["pairs"]:
        rel[p["relation"]].add(k)
n_pairs = sum(f["n_pairs"] for _, _, f in flags)


def split(s):
    return f"{sf(s)}; of the 605: {sf(s & still)}; of the 589: {sf(s & today)}"


L = [f"# The nested co-write run of the {sf(builds)} exact-pass scenes (measured, census mirror)", "",
     f"Scenes rerun: {sf(ran)}; no record: {len(errs)}; not run: {len(missing)}; admission verdict no longer builds on "
     f"exact: {len(changed)}. Plays: {tot['plays']}. The 605 [801] and 589 [783] are item 5's ratio run "
     f"({sf(still)} and {sf(today)} here).", "",
     f"**Nested co-write flagged: {split(flagged)}.** {len(flags)} plays, {n_pairs} pairs; every flag unsplit (main "
     f"untranslated).", "",
     f"- Some flagged play not dominated (the later writer does not cover the earlier one in some pair): "
     f"{split(undominated)}.",
     f"- Only dominated flagged plays: {split(flagged - undominated)}.",
     f"- Relation, by scenes holding a pair of it: " + "; ".join(f"{r} {sf(s)}" for r, s in sorted(rel.items())) + ".",
     f"- Counted apart, the flat form (two top-level writers): {split(flat)}; {tot['flat_plays']} plays, "
     f"{tot['flat_pairs']} pairs.",
     f"- Counted apart, a points-only writer in a nested pair: {split(pts)}; {tot['points_plays']} plays, "
     f"{tot['points_pairs']} pairs.", "",
     "Flagged plays (scene, play, line, pairs, dominated, first pair's writers as class, mobject class, start, end, "
     "order, nested, group path):", ""]
with open(FLAGS, "w") as fo:
    for k, scene, f in flags:
        tag = " (605)" if k in still else ""
        tag += " (589)" if k in today else ""
        p0 = f["pairs"][0]
        L.append(f"- `{k}`{tag} play {f['play']} {f['line']}: {f['n_pairs']} pairs, "
                 f"{'dominated' if f['dominated'] else 'NOT dominated'}, {p0['relation']}: {p0['writers']}")
        fo.write(json.dumps({"scene": k, "class": scene, "in_605": k in still, "in_589": k in today, "play": f["play"],
                             "frame": f["frame"], "line": f["line"], "n_pairs": f["n_pairs"],
                             "dominated": f["dominated"], "pairs": f["pairs"], "main": f["main"]}) + "\n")
L += ["", f"Hook errors (counted, never raised): {dict(errs_h) or 'none'}."]
if changed:
    L += ["", "Admission verdicts that changed: " + "; ".join(changed[:20])]
if errs:
    L += ["", "No record: " + "; ".join(f"{k} ({w})" for k, w in errs[:20])]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
