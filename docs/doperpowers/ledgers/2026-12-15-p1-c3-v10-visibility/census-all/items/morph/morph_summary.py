"""The morph run's summary (M1 for V10, C3, 2026-12-17): the exact-pass scenes rerun under admit-morph.py (census +
ratio_hooks.py + morph_hooks.py), V5's morph branch's P1-P4 (c3/v5-morph-after-write, mirror-spec.md) decided at each
gated morph. A run of a mirror, not an SDK build.

Per refusal: the scenes [files] and plays it fires on, split main wrong / main right / unsplit (a scene is wrong if any
of its fires is, else unsplit if any is, else right), and what it takes from the scenes that still pass lowering and the
lag PR in this same run (ratio_summary.py's DECIDED and lag_refused, by AST). P3/P4 are a measured floor: CE freezes a
Wait with no time-based updater, so the mirror never sees a non-time-based updater's write there; the frozen-Wait line
gives the gap's size.

    python3 morph_summary.py morph.jsonl census-verdicts.jsonl ADMIT_SUMMARY.py RATIO_SUMMARY.py OUT.md"""
import ast
import collections as C
import json
import os
import sys

RUN, VERD, ADS, RS, OUT = sys.argv[1:6]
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
PIDS = ("P1", "P2", "P3", "P4")

files, builds = {}, set()
for line in open(VERD):
    d = json.loads(line)
    files[d["kept"]] = d["files"]
    if d.get("exact", [None])[0] == "builds":
        builds.add(d["kept"])

rows, buf = {}, []
for line in open(RUN):
    d = json.loads(line)
    if d.get("t") != "unit":
        buf.append(d)
        continue
    rows["|".join((d["video"], d["unit"], d["only"][0]))] = (d, buf)
    buf = []


def sf(s):
    return f"{len(s)} [{sum(files[x] for x in s)}]"


fires = {p: C.defaultdict(list) for p in PIDS}  # pid -> scene -> fire records
plays = C.Counter()
split_plays = {p: C.Counter() for p in PIDS}
rates, errs_h, sites = C.Counter(), C.Counter(), []
still, still_lag, ran, errs, missing, changed = set(), set(), set(), [], [], []
tot = C.Counter()
frozen_s, frozen_any = set(), set()
for k in sorted(builds):
    if k not in rows:
        missing.append(k)
        continue
    ud, lines = rows[k]
    adm = [x for x in lines if x.get("t") == "admit"]
    rat = [x for x in lines if x.get("t") == "ratio"]
    mor = [x for x in lines if x.get("t") == "morph"]
    if not adm or not rat or not mor:
        errs.append((k, f"no record: late {ud['late']}, exit {ud['code']}"))
        continue
    ran.add(k)
    v = outcome(adm[0], "default")
    if v[0] != "builds":
        changed.append((k, v[0], v[1]))
    r, m = rat[0], mor[0]
    if v[0] == "builds" and not any(r["counts"].get(t) for t in DECIDED):
        still.add(k)
        if not any(lag_refused(x) for x in r["lag_glyph"]):
            still_lag.add(k)
    for key in ("morphs", "gated_morphs", "gated_pairs", "frozen_waits", "frozen_upd_waits", "frozen_upd_mobs"):
        tot[key] += m.get(key, 0)
    if m.get("frozen_upd_waits"):
        frozen_s.add(k)
    if m.get("frozen_waits"):
        frozen_any.add(k)
    for p in PIDS:
        plays[p] += m["counts"].get(p, 0)
        for w, n in m["split"].get(p, {}).items():
            split_plays[p][w] += n
        for f in m["fires"].get(p, []):
            fires[p][k].append(f)
            sites.append((p, k, f))
    rates.update(m["rates"])
    errs_h.update(m["errors"])


def scene_split(p):
    out = {"wrong": set(), "right": set(), "unsplit": set()}
    for k, fs in fires[p].items():
        ws = [f["main_wrong"] for f in fs]
        out["wrong" if any(w is True for w in ws) else "unsplit" if any(w is None for w in ws) else "right"].add(k)
    return out


any_p = set().union(*(set(fires[p]) for p in PIDS))
L = [f"# The morph run of the {sf(builds)} exact-pass scenes (a run of the mirror)", "",
     f"Scenes rerun: {sf(ran)}; no record: {len(errs)}; not run: {len(missing)}; admission verdict no longer builds on "
     f"exact: {len(changed)}. In this run, still pass lowering: {sf(still)}; and the lag PR too: {sf(still_lag)}.", "",
     f"Morphs seen: {tot['morphs']}; gated (a faded-copy pair): {tot['gated_morphs']} morphs, {tot['gated_pairs']} "
     "pairs.", "",
     f"**Refused by any of P1-P4: {sf(any_p)}**; of the still-pass {sf(still)}: {sf(any_p & still)}, leaving "
     f"{sf(still - any_p)}; of the {sf(still_lag)} that pass the lag PR too: {sf(any_p & still_lag)}, leaving "
     f"{sf(still_lag - any_p)}.", "",
     "| refusal | scenes [files] | plays | main wrong | main right | unsplit | of still-pass | of still + lag PR |",
     "|---|---|---|---|---|---|---|---|"]
for p in PIDS:
    s, ss = set(fires[p]), scene_split(p)
    sp = split_plays[p]
    L.append(f"| {p} | {sf(s)} | {plays[p]} | {sf(ss['wrong'])} ({sp['wrong']} plays) | {sf(ss['right'])} "
             f"({sp['right']}) | {sf(ss['unsplit'])} ({sp['unsplit']}) | {sf(s & still)} | {sf(s & still_lag)} |")
L += ["", "Scenes split: wrong if any fire is main wrong, else unsplit if any is, else right. Plays beyond 50 a scene "
      "are counted, their sites not kept.", "",
      "**P3 and P4 are a measured floor.** CE freezes a Wait with no time-based updater anywhere (scene.py:423-434), so a "
      "non-time-based updater does not run there and the mirror never sees its write. Frozen Waits carrying a "
      f"non-time-based updater (not suspended): **{sf(frozen_s)}**, {tot['frozen_upd_waits']} Waits "
      f"({tot['frozen_upd_mobs']} mobjects with such updaters, summed over them); frozen Waits of any kind: "
      f"{sf(frozen_any)}, {tot['frozen_waits']} Waits.", "",
      "Rates of gated morphs (a library name by identity, else `other:` and its name): "
      + ", ".join(f"{n} {c}" for n, c in rates.most_common()) + ".", "",
      f"Hook errors (counted, never raised): {dict(errs_h) or 'none'}.", "", "Every fire site kept:", ""]
for p, k, f in sorted(sites, key=lambda x: (x[0], x[1], x[2]["play"])):
    L.append(f"- {p} `{k}` play {f['play']} frame {f['frame']} {f['line']}: {f['class']}, rate {f['rate']}, "
             f"{f['gated_pairs']} gated pairs, main {'wrong' if f['main_wrong'] else 'right' if f['main_wrong'] is False else 'unsplit'}"
             + (f" ({f['why']})" if f["why"] else ""))
if changed:
    L += ["", "Admission verdicts that changed: " + "; ".join(f"{k} {v} {c}" for k, v, c in changed[:20])]
if errs:
    L += ["", "No record: " + "; ".join(f"{k} ({w})" for k, w in errs[:20])]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
