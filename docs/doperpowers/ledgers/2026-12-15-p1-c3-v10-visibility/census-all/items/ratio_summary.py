"""The ratio rerun's summary (M1 for V10, C3, 2026-12-17): the 792 [1,031] scenes the census found building on exact,
rerun under admit-ratio.py, each lowering trigger decided at its plays' begins (ratio_hooks.py names each trigger's
predicate on main). A run of a mirror, not an SDK build.

Per trigger: the scenes [files] it fires on. "Still pass": the scenes no decided trigger fires on, whose `admit` line
still builds on exact (P1's `outcome()`, by AST, unchanged). `_check_as` of the morph (ratio, ratio_width,
ratio_paint, fade_beside, adjacent) as a lift: the scenes it fires on, and those it alone refuses.

    python3 ratio_summary.py ratio.jsonl census-verdicts.jsonl ADMIT_SUMMARY.py OUT.md"""
import ast
import collections as C
import json
import os
import sys

RUN, VERD, ADS, OUT = sys.argv[1:5]
ns = {"__file__": os.path.abspath(ADS), "__name__": "admit_summary"}
SKIP = ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR", "cp[", "core_set")
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in SKIP):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome = ns["outcome"]

DECIDED = ["ratio", "ratio_width", "ratio_paint", "fade_beside", "bands", "adjacent", "fade_copied", "fade_delayed",
           "reveal", "group", "succession", "stretch", "tfc_offscreen"]
CHECK_AS = {"ratio", "ratio_width", "ratio_paint", "fade_beside", "adjacent"}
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
    k = "|".join((d["video"], d["unit"], d["only"][0]))
    rows[k] = (d, buf)
    buf = []

def lag_refused(x):
    """V5's lag PR (c3/v5-lag-glyphs ec739621b, `refuse_lagged_glyphs`) as V10 relayed it settled, over one recorded
    site: only in the seven non-reveal families (the rider's `family`; Rotating none), over a typeset walked whole (not a
    part: a MathTex's part is a `SingleStringMathTex` entry, a Text's part has none) with several inked glyphs, or none
    while another member draws; in the warps (warp, pointwise) also several declared glyphs among the members (a part's
    inked glyphs, the MathTex parts' together: the parts' owners are not told apart, an over-count only there)."""
    if not x.get("family"):
        return None
    if not x["kind"].startswith("part of"):
        whole = [n for c, n in x["typesets"] if c != "SingleStringMathTex"]
        drawn = x["other_drawn"] + sum(n for c, n in x["typesets"])
        for n in whole:
            if n > 1:
                return f"a typeset walked whole, {n} inked glyphs"
            if n == 0 and drawn:
                return "a typeset of no inked glyph walked whole beside a drawn member"
    if x["family"] in ("warp", "pointwise"):
        parts = (x["part_inked"] or 0) if x["kind"].startswith("part of") else sum(
            n for c, n in x["typesets"] if c == "SingleStringMathTex")
        if parts > 1:
            return f"a warp over {parts} declared glyphs"
    return None


lag_sites = []
fires = C.defaultdict(set)
lag = C.defaultdict(set)
lag_any, lag_pr, rt = set(), set(), C.Counter()
fire_rt = C.Counter()
still, missing, admit_changed, errs, hook_err = set(), [], [], [], C.Counter()
for k in sorted(builds):
    if k not in rows:
        missing.append(k)
        continue
    ud, lines = rows[k]
    adm = [x for x in lines if x.get("t") == "admit"]
    rat = [x for x in lines if x.get("t") == "ratio"]
    if not adm or not rat:
        errs.append((k, f"no record: late {ud['late']}, exit {ud['code']}"))
        continue
    v = outcome(adm[0], "default")
    if v[0] != "builds":
        admit_changed.append((k, v[0], v[1]))
    r = rat[0]
    for kind, n in r["counts"].items():
        if n:
            fires[kind].add(k)
    for x in r["lag_glyph"]:
        lag[(x["form"], x.get("family"), x["kind"])].add(k)
        why = lag_refused(x)
        if why:
            lag_pr.add(k)
            lag_sites.append((k, x["line"], x["form"], x["kind"], x["typesets"], x["lag_ratio"], why))
    if r["n_lag_glyph"]:
        lag_any.add(k)
    for e, n in r["errors"].items():
        hook_err[e] += n
    for kind in CHECK_AS:
        for f in r["fires"].get(kind, []):
            fire_rt["glyph" if f.get("glyph") else "not glyph"] += 1
            fire_rt["helper" if f.get("helper") else "construct"] += 1
    if v[0] == "builds" and not any(r["counts"].get(t) for t in DECIDED):
        still.add(k)


def sf(s):
    return f"{len(s)} [{sum(files[x] for x in s)}]"


ran = [k for k in builds if k in rows and k not in dict(errs)]
any_fire = set().union(*fires.values()) if fires else set()
ca = set().union(*(fires[t] for t in CHECK_AS))
other = set().union(*(fires[t] for t in DECIDED if t not in CHECK_AS))
L = [f"# The ratio rerun of the {len(builds)} exact-pass scenes (a run of the mirror)", "",
     f"Scenes rerun: {sf(set(ran))} of {sf(builds)}; no record: {len(errs)}; not run: {len(missing)}; admission verdict "
     f"no longer builds on exact: {len(admit_changed)}.", "",
     f"**Still pass** (no decided trigger fires): **{sf(still)}**.", "",
     "| trigger | fires on | alone among the decided |", "|---|---|---|"]
for t in DECIDED:
    alone = {k for k in fires[t] if not any(k in fires[u] for u in DECIDED if u != t)}
    L.append(f"| {t} | {sf(fires[t])} | {sf(alone)} |")
L += ["", f"`_check_as` of the morph as a lift ({', '.join(sorted(CHECK_AS))}): fires on {sf(ca)}, the sole refusal of "
      f"{sf(ca - other)}.", "",
      f"Among `_check_as` fires: {dict(fire_rt)} (glyph: its pairs are glyphs of a Text or Tex; helper: a group in it "
      "was built outside construct).", "",
      f"**Refused by V5's lag PR's rule** (`refuse_lagged_glyphs`, ec739621b, as settled; `lag_refused`): "
      f"**{sf(lag_pr)}** of the {sf(builds)}, against K1's static 0–1 [0–1]; of the still-pass scenes it refuses "
      f"{sf(lag_pr & still)}, leaving {sf(still - lag_pr)}. Lagged leaves whose subject holds or is part of a typeset: "
      f"{sf(lag_any)}. Refused sites:", ""]
for k, ln, f_, kd, ts, lr, why in lag_sites:
    L.append(f"- `{k}` {ln}: {f_}(lag_ratio={lr:.3g}) over {kd} {ts}: {why}")
L += ["", "Lagged leaves by form, refusing family (none: a reveal or another form the PR does not ask), subject kind:",
      ""]
for (f_, fam, kd), s in sorted(lag.items(), key=lambda x: -len(x[1])):
    L.append(f"- {f_}, {fam or 'none'}, {kd}: {sf(s)}")
L += ["", f"Hook errors (counted, never raised): {dict(hook_err) or 'none'}."]
if admit_changed:
    L += ["", "Admission verdicts that changed: " + "; ".join(f"{k} {v} {c}" for k, v, c in admit_changed[:20])]
if errs:
    L += ["", "No record: " + "; ".join(f"{k} ({w})" for k, w in errs[:20])]
open(OUT, "w").write("\n".join(L) + "\n")
print("\n".join(L))
