"""The stale-at-play run's summary (M1 for V10 and V11, C3, 2026-12-17): the exact-pass scenes rerun under
admit-stale.py (census + stale_hooks.py). At each play's entry every animated family member with updaters is probed in
a forked child (its own updaters at dt 0); stale is a move above 1 px at 1080p. A run of a mirror, not an SDK build.

Headline: OFF-LIST-STALE, the subjects never added or removed (and not re-added) that are stale; then every subject
whatever its list state. Rows are subject-plays; a scene counts where any of its rows does. "Builds today" is the
589 [783] that pass lowering and the lag PR in item 5's ratio run (ratio_summary.py's DECIDED and lag_refused by AST,
P1's outcome() on that run's admit lines).

    python3 stale_summary.py stale.jsonl census-verdicts.jsonl ADMIT_SUMMARY.py RATIO_SUMMARY.py ratio.jsonl OUT.md"""
import ast
import collections as C
import json
import os
import sys

RUN, VERD, ADS, RS, RAT, OUT = sys.argv[1:7]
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


today = set()
for k, (ud, lines) in units(RAT).items():
    adm = [x for x in lines if x.get("t") == "admit"]
    rat = [x for x in lines if x.get("t") == "ratio"]
    if k in builds and adm and rat and outcome(adm[0], "default")[0] == "builds" \
            and not any(rat[0]["counts"].get(t) for t in DECIDED) and not any(lag_refused(x) for x in rat[0]["lag_glyph"]):
        today.add(k)

rows = units(RUN)
ran, errs, missing, changed = set(), [], [], []
st_rows, n_kept, tot = [], 0, C.Counter()
errs_h = C.Counter()
for k in sorted(builds):
    if k not in rows:
        missing.append(k)
        continue
    ud, lines = rows[k]
    adm = [x for x in lines if x.get("t") == "admit"]
    st = [x for x in lines if x.get("t") == "stale"]
    if not adm or not st:
        errs.append((k, f"no record: late {ud['late']}, exit {ud['code']}"))
        continue
    ran.add(k)
    if outcome(adm[0], "default")[0] != "builds":
        changed.append(k)
    s = st[0]
    for key in ("plays", "probed", "n_rows", "begin_new"):
        tot[key] += s.get(key, 0)
    n_kept += len(s["rows"])
    errs_h.update(s["errors"])
    for r in s["rows"]:
        st_rows.append((k, r))


def kind(r):
    """The run's hook compared points with a plain max, so a NaN anywhere in a subject's points made its distance NaN
    and its status "fresh" whatever else moved: such a row is unmeasured here, not fresh."""
    s = r.get("status", "?")
    d = r.get("dist")
    if s in ("stale", "fresh") and isinstance(d, float) and d != d:
        return "unmeasured: NaN in points"
    return "stale" if s == "stale" else "fresh" if s == "fresh" else "chain" if s.startswith("chain") else \
        "unmeasured: outside write" if "outside" in s else "unmeasured: other"


KINDS = ("stale", "fresh", "chain", "unmeasured: outside write", "unmeasured: NaN in points", "unmeasured: other")
SCOPES = (("off-list (never added or removed)", ("never added", "removed")), ("never added", ("never added",)),
          ("removed", ("removed",)), ("on the list", ("on",)), ("every subject", ("never added", "removed", "on")))
by = {}
for name, ol in SCOPES:
    for kd in KINDS:
        sel = [(k, r) for k, r in st_rows if r.get("on_list") in ol and kind(r) == kd]
        by[(name, kd)] = ({k for k, _ in sel}, len(sel))
off_stale = by[(SCOPES[0][0], "stale")][0]
L = [f"# The stale-at-play run of the {sf(builds)} exact-pass scenes (a run of the mirror)", "",
     f"Scenes rerun: {sf(ran)}; no record: {len(errs)}; not run: {len(missing)}; admission verdict no longer builds on "
     f"exact: {len(changed)}. Plays: {tot['plays']}; plays probed (some animated member has updaters): {tot['probed']}; "
     f"subject rows: {tot['n_rows']} ({n_kept} kept, 400 a scene at most); members given updaters only at begin "
     f"(not probed): {tot['begin_new']}.", "",
     f"**OFF-LIST-STALE: {sf(off_stale)}**, {by[(SCOPES[0][0], 'stale')][1]} subject-plays (never added "
     f"{sf(by[('never added', 'stale')][0])}, removed {sf(by[('removed', 'stale')][0])}). Of builds today "
     f"({sf(today)}): {sf(off_stale & today)}; outside it: {sf(off_stale - today)}.", "",
     "| scope | " + " | ".join(KINDS) + " |", "|---|" + "---|" * len(KINDS)]
for name, _ in SCOPES:
    L.append(f"| {name} | " + " | ".join(f"{sf(by[(name, kd)][0])}, {by[(name, kd)][1]} rows" for kd in KINDS) + " |")
L += ["", "Scenes count where any row of that kind is; chain: the updater read another off-list object with updaters "
      "of its own, whose order one update here may resolve differently; unmeasured outside write: the updater wrote "
      "outside its object (another scene object or a ValueTracker), and every later subject of that play is unmeasured.",
      ""]
for name, ol in SCOPES[:1] + SCOPES[4:]:
    pd = {k for k, r in st_rows if r.get("on_list") in ol and kind(r) == "fresh" and r.get("paint_differs")}
    L.append(f"- {name}: fresh in points but paint differs: {sf(pd)}.")
for name, ol in (SCOPES[0], SCOPES[4]):
    s = by[(name, "stale")][0]
    L.append(f"- {name}, stale, builds today {sf(s & today)}, not {sf(s - today)}.")
big = sorted(((k, r) for k, r in st_rows if kind(r) == "stale" and (r.get("dist") or 0) > 0.05),
             key=lambda x: (x[1].get("on_list") == "on", x[0], x[1]["play"]))
L += ["", f"Stale plays above 0.05 units ({len(big)} subject-plays; off-list first):", ""]
for k, r in big:
    px = r.get("dist_px")
    L.append(f"- `{k}`{' (builds today)' if k in today else ''} play {r['play']} frame {r['frame']} {r['line']}: "
             f"{r['anim']} on {r['subject']}, {r['on_list']}, {r['dist']:.3g} units"
             + (f" ({px:.0f} px)" if px is not None else "") + (", paint differs" if r.get("paint_differs") else ""))
L += ["", f"Hook errors (counted, never raised): {dict(errs_h) or 'none'}."]
if changed:
    L += ["", "Admission verdicts that changed: " + "; ".join(changed[:20])]
if errs:
    L += ["", "No record: " + "; ".join(f"{k} ({w})" for k, w in errs[:20])]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
