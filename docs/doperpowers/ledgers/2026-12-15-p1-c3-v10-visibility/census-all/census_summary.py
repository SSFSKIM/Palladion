"""The whole-set census's summary (M1 for V10, 2026-12-16): each distinct scene's verdict per clock, from the rider's
record of its one unit (its latest copy), decided by P1's admit_summary.py `outcome()` (taken by AST, unchanged).
A mirror, not an SDK build: a run of each scene through the pinned release (Manim CE 0.20.1) with each SDK refusal
predicate of b60c79f4b decided on the release's observed state (`run`) or by name and pattern (`shape`).

Verdicts: builds; refused (first class in build order); release-error (the rider's run errors, and the bare release,
plain.py, errors too); crash (the rider or the harness: the unit timed out or exited with no record, or the rider's run
errors where the bare release does not); not-a-scene (the class is not one of its module's manim.Scene subclasses, so
the release has no scene to run).

    python3 census_summary.py census.jsonl plain.jsonl population.json P1_scenes.json glyphs_all.jsonl \
        ADMIT_SUMMARY.py OUTDIR
Writes OUTDIR/verdicts.jsonl (one line per distinct scene), OUTDIR/summary.md and OUTDIR/summary.json."""
import ast
import collections as C
import json
import os
import re
import sys

CENSUS, PLAIN, POP, P1S, GLY, ADS, OUTDIR = sys.argv[1:8]
os.makedirs(OUTDIR, exist_ok=True)

# ---- P1's outcome(), fired(), ROWS and judge, by AST from admit_summary.py, nothing changed
ns = {"__file__": os.path.abspath(ADS), "__name__": "admit_summary"}
SKIP = ("sys.argv", "open(ADMIT", "open(R6", "open(COPIES", "makedirs", "OUTDIR", "cp[", "core_set")
for n in ast.parse(open(ADS).read()).body:
    if isinstance(n, ast.FunctionDef) and n.name == "summarize":
        break
    if any(s in ast.unparse(n) for s in SKIP):
        continue
    exec(compile(ast.Module([n], []), ADS, "exec"), ns)
outcome, ROWS = ns["outcome"], ns["ROWS"]

plain = {}  # PLAIN and CENSUS may each be several files, comma-separated: a later file's record of a unit replaces an
for PF in [p for p in PLAIN.split(",") if os.path.exists(p)]:  # earlier one's (a rerun batch after the main run)
    pb = []
    for line in open(PF):
        d = json.loads(line)
        if d.get("t") == "unit":
            plain[(d["video"], d["unit"], d["only"][0])] = (d, pb)
            pb = []
        else:
            pb.append(d)
pop = json.load(open(POP))
size = C.Counter(e[3] for e in pop["entries"])  # files (entries) per distinct scene
root_of = {"|".join(e[:3]): e[3] for e in pop["entries"]}
kept = pop["kept"]
p1 = json.load(open(P1S))
p1_roots = {root_of[k] for k in p1["default"] if k in root_of}
p1_missing = [k for k in p1["default"] if k not in root_of]


BOX = re.compile(r"/[^ '\"]*/scratch-[^/ ]*/box[0-9]+")  # a unit's sandbox path in an error: no host path is recorded


def verdicts(k, ud, lines):
    s = k[2]
    adm = [d for d in lines if d.get("t") == "admit" and d.get("scene") == s]
    absent = [d for d in lines if d.get("t") == "absent"]
    mod_err = [d["error"] for d in lines if d.get("t") == "module" and d.get("error")]
    base = {"late": ud["late"], "code": ud["code"], "seconds": ud["seconds"]}
    if absent and not adm:
        return dict(base, verdict="not-a-scene", why=absent[0]["why"])
    err = adm[0]["error"] if adm else ("module " + mod_err[0]) if mod_err else None
    err = err and BOX.sub("<box>", err)
    if not adm and not mod_err:
        return dict(base, verdict="crash", why=f"no record: late {ud['late']}, exit {ud['code']}")
    if err:
        pl = plain.get(k)
        perr = [d.get("error") and BOX.sub("<box>", d["error"]) for d in (pl[1] if pl else []) if d.get("t") == "plain"]
        if pl is None or not perr:
            return dict(base, verdict="release-error?", error=err,
                        why="bare release not run" if pl is None else "bare release left no record")
        if perr[0]:
            return dict(base, verdict="release-error", error=err, plain_error=perr[0])
        return dict(base, verdict="crash", error=err, why="the rider's run errors where the bare release does not")
    d = adm[0]
    r = {}
    for clock in ("default", "manim"):
        o = outcome(d, clock)
        alone = []
        if o[0] == "refused":
            for c in o[2]:
                if outcome(d, clock, frozenset({c}))[0] == "builds":
                    alone.append(c)
        r[clock] = {"verdict": o[0], "first": o[1], "fires": o[2], "path": o[3], "alone": alone}
    return dict(base, verdict="ran", clocks=r, rider_errors=d.get("errors", {}), _rec=d)


GROUPS = {"MANIM_IDIOM (every family)": lambda c: c.startswith("MANIM_IDIOM"),
          "the updater path (admission clause 2, bake, traced)": lambda c: c.startswith(
              ("admission:", "bake:", "BAKE_", "traced:", "STEP_NOT")),
          "TIME_VARYING_READ (construct)": lambda c: c == "TIME_VARYING_READ:construct",
          "BASE_EDIT_AFTER_TIMELINE": lambda c: c == "BASE_EDIT_AFTER_TIMELINE",
          "scene-list": lambda c: c.startswith("scene-list"), "PROPERTY_CONFLICT": lambda c: c == "PROPERTY_CONFLICT"}
# (a2)'s generic fallback (C3's ruling, 2026-12-16, with AD18's choice A: exact composes two animations of one object
# per property, so no refusal is kept out of the fallback): on the manim clock, a scene an SDK refusal stops is
# recompiled on exact.
CLOCKS = {"default": 'exact: `Scene()` (frame_clock="exact", main\'s default), "builds today"',
          "manim": 'manim alone: `Scene(frame_clock="manim")`, the work list for the manim lowerings',
          "a2": "(a2) projected: builds on manim, or refused on manim and builds on exact"}
def finish(x):
    rec = x.pop("_rec", None)
    if rec is not None and x["clocks"]["default"]["verdict"] == "refused":
        x["pc_only"] = outcome(rec, "default", frozenset({"PROPERTY_CONFLICT"}))[0] == "builds"
    for clock in ("default", "manim"):
        if x["verdict"] == "ran":
            vv = x["clocks"][clock]
            if vv["verdict"] == "refused" and rec is not None:
                allc = set(vv["fires"]) | set(ROWS)
                vv["noshape"] = outcome(rec, clock, frozenset(c for c in vv["fires"]
                                                              if ROWS.get(c, {}).get("basis") == "shape"))[0]
                vv["freed_by_group"] = [g for g, inG in GROUPS.items() if outcome(
                    rec, clock, frozenset(c for c in allc if inG(c)))[0] == "builds"]
                vv["group_alone"] = [g for g, inG in GROUPS.items() if outcome(
                    rec, clock, frozenset(c for c in allc if not inG(c)))[0] == "refused"]
            elif vv["verdict"] == "builds":
                vv["noshape"] = "builds"
    if x["verdict"] == "ran":  # (a2): manim, and a scene manim refuses recompiled on exact
        ex, mn = x["clocks"]["default"], x["clocks"]["manim"]
        if mn["verdict"] == "builds":
            a2 = dict(mn, via="manim")
        else:
            a2 = dict(ex, via="exact (fallback)")
        x["clocks"]["a2"] = {k: v for k, v in a2.items() if k in ("verdict", "first", "fires", "path", "alone", "via",
                                                                  "noshape")}
    return x


# ---- the record, streamed: per unit (video, unit, scene), the lines its run wrote, then its unit line; each unit of a
# kept copy decided as it is read (the record is GBs; only the verdicts are kept)
want = {tuple(v): r for r, v in kept.items()}
res, out_rows, buf = {}, [], []
for line in (x for cf in CENSUS.split(",") for x in open(cf)):
    try:
        d = json.loads(line)
    except ValueError:
        buf = []
        continue
    if d.get("t") == "unit":
        k = (d["video"], d["unit"], d["only"][0])
        if k in want:
            res[want[k]] = finish(verdicts(k, d, buf))
        buf = []
    else:
        buf.append(d)
for root in sorted(kept):
    x = res.setdefault(root, {"verdict": "not-run"})
    out_rows.append(dict(scene=root, kept="|".join(kept[root]), files=size[root], in_p1=root in p1_roots, **x))
with open(os.path.join(OUTDIR, "verdicts.jsonl"), "w") as f:
    for r in out_rows:
        f.write(json.dumps(r, sort_keys=True) + "\n")


def v_of(root, clock):
    x = res[root]
    return x["clocks"][clock]["verdict"] if x["verdict"] == "ran" else x["verdict"]


def fmt(roots):
    roots = set(roots)
    return f"{len(roots):,} [{sum(size[r] for r in roots):,}]"


ORDER = ("builds", "refused", "release-error", "release-error?", "crash", "not-a-scene", "not-run")
summ = {}
L = ["# The whole-set census: a mirror, not an SDK build", "",
     f"Population: {fmt(kept)} (distinct scenes [files, every copy counted]); P1's part (a distinct scene any of whose "
     f"copies is one of P1's 557 updater-scene files): {fmt(p1_roots)}; the rest: {fmt(set(kept) - p1_roots)}. "
     f"P1 keys outside the population: {len(p1_missing)}.", ""]
for clock in CLOCKS:
    L += [f"## {CLOCKS[clock]}", "", "| verdict | whole set | P1's part | the rest |", "|---|---|---|---|"]
    by = C.defaultdict(set)
    for r in kept:
        by[v_of(r, clock)].add(r)
    summ[clock] = {v: [len(by[v]), sum(size[r] for r in by[v])] for v in ORDER}
    for v in ORDER:
        if by[v] or v in ("builds", "refused", "release-error", "crash"):
            L.append(f"| {v} | {fmt(by[v])} | {fmt(by[v] & p1_roots)} | {fmt(by[v] - p1_roots)} |")
    ran = [r for r in kept if res[r]["verdict"] == "ran"]
    ns_b = {r for r in ran if res[r]["clocks"][clock].get("noshape") == "builds"}
    L += ["", f"With every shape-match class switched off: builds {fmt(ns_b)}.", "",
          "First refusal class (the class that refuses first in build order), ranked by the scenes it blocks first:", "",
          "| first class | family | basis | whole set | P1's part | the rest |", "|---|---|---|---|---|---|"]
    first = C.defaultdict(set)
    for r in ran:
        f_ = res[r]["clocks"][clock]["first"]
        if f_:
            first[f_].add(r)
    for c in sorted(first, key=lambda c: (-len(first[c]), c)):
        rw = ROWS.get(c, {})
        L.append(f"| {c} | {rw.get('family', '?')} | {rw.get('basis', '?')} | {fmt(first[c])} | "
                 f"{fmt(first[c] & p1_roots)} | {fmt(first[c] - p1_roots)} |")
    if clock == "a2":
        via = C.defaultdict(set)
        for r in ran:
            via[res[r]["clocks"]["a2"]["via"] + ", " + res[r]["clocks"]["a2"]["verdict"]].add(r)
        L += ["", "(a2) by route: " + "; ".join(f"{k} {fmt(s)}" for k, s in sorted(via.items())), ""]
        continue
    L += ["", "By group: `builds gained if the group alone is lifted` counts the scenes that build with every class of the "
          "group switched off (the group is their only blocker); `fires on` counts the scenes the group still refuses "
          "with every class outside it switched off.", "",
          "| group | builds gained if the group alone is lifted | fires on |", "|---|---|---|"]
    for g in GROUPS:
        fr = {r for r in ran if g in res[r]["clocks"][clock].get("freed_by_group", [])}
        al = {r for r in ran if g in res[r]["clocks"][clock].get("group_alone", [])}
        L.append(f"| {g} | {fmt(fr)} | {fmt(al)} |")
    hit, alone = C.defaultdict(set), C.defaultdict(set)
    for r in ran:
        for c in res[r]["clocks"][clock]["fires"]:
            hit[c].add(r)
        for c in res[r]["clocks"][clock]["alone"]:
            alone[c].add(r)
    L += ["", "| class | family | basis | stage | fires | first | alone |", "|---|---|---|---|---|---|---|"]
    for c in sorted(set(hit) | set(first), key=lambda c: (-len(hit[c]), c)):
        rw = ROWS.get(c, {})
        L.append(f"| {c} | {rw.get('family', '?')} | {rw.get('basis', '?')} | {rw.get('stage', '?')} | {fmt(hit[c])} | "
                 f"{fmt(first[c])} | {fmt(alone[c])} |")
    paths = C.defaultdict(set)
    for r in ran:
        paths[res[r]["clocks"][clock]["path"] or "no author updater"].add(r)
    L += ["", "Updater path: " + "; ".join(f"{p} {fmt(s)}" for p, s in sorted(paths.items())), ""]

# ---- PROPERTY_CONFLICT, the mirror's stand-in for shape S: under AD18's choice A exact composes two animations of one
# object per property (a named difference), so a scene only it refuses builds on exact with that named difference
ran = [r for r in kept if res[r]["verdict"] == "ran"]
pc_fires = {r for r in ran if "PROPERTY_CONFLICT" in res[r]["clocks"]["default"]["fires"]}
pc_only = {r for r in ran if res[r].get("pc_only")}
ex_b = {r for r in ran if res[r]["clocks"]["default"]["verdict"] == "builds"}
L += ["## PROPERTY_CONFLICT, the stand-in for shape S (AD18's named difference)", "",
      "Under AD18 (choice A) exact composes two animations of one object per property, as a named difference, so S "
      "refuses nothing on exact. The mirror's PROPERTY_CONFLICT (two leaves of one play, overlapping in time, writing "
      "one aspect of one member) still refuses on both clocks, so the exact column can refuse an AD18 scene through it.",
      "", f"- PROPERTY_CONFLICT fires on exact: {fmt(pc_fires)}.",
      f"- Refused on exact by PROPERTY_CONFLICT alone (builds with it off): {fmt(pc_only)}. Exact with these counted as "
      f"builds with AD18's named difference: {fmt(ex_b | pc_only)} (of which the named difference {fmt(pc_only)}).",
      ""] + [f"  - `{r}` ({size[r]} files): first {res[r]['clocks']['default']['first']}" for r in sorted(pc_fires)] + [""]

# ---- coverage, per column, as a range over the scenes with no settled verdict
unsettled = {r for r in kept if res[r]["verdict"] in ("release-error?", "crash", "not-run")}
L += ["## Coverage (a run of the mirror), per column", "",
      "Every column counts the scenes that pass the mirrored refusals: an upper bound on what the SDK builds. The "
      "mirror decides admission predicates, not the lowering refusals compile raises later (compile.py, "
      "composition.py, the morph and fade `_check_as`, creation `_check_whole`), engine rejections or typeset errors.", "",
      "`low` counts every scene with no settled verdict (unconfirmed release errors and crashes) as not building, "
      "`high` as building. Exact and (a2) count the scenes PROPERTY_CONFLICT alone refuses as builds, with AD18's "
      "named difference (beside them).", "",
      "| column | passes the mirrored refusals (an upper bound on SDK builds) | with AD18's named difference | unsettled | coverage low–high |", "|---|---|---|---|---|"]
for clock in CLOCKS:
    b = {r for r in ran if res[r]["clocks"][clock]["verdict"] == "builds"}
    bn = b | (pc_only if clock != "manim" else set())
    L.append(f"| {clock} | {fmt(b)} | {fmt(bn)} (+{fmt(bn - b)}) | {fmt(unsettled)} | {fmt(bn)} – "
             f"{fmt(bn | unsettled)} of {fmt(kept)} |")
L.append("")

# ---- P1's part against P1's own verdicts, where the census ran the same copy P1 ran
agree, differ = C.Counter(), []
for clock in ("default", "manim"):
    for k, pv in p1[clock].items():
        rt = root_of.get(k)
        if rt is None or "|".join(kept[rt]) != k:
            continue
        x = res[rt]
        cv = (x["clocks"][clock]["verdict"], x["clocks"][clock]["first"]) if x["verdict"] == "ran" else (x["verdict"], None)
        pvv = (pv["verdict"], pv["first"])
        if cv[0] == "release-error" and pvv[0] == "release-error":
            agree[clock] += 1
        elif cv == pvv:
            agree[clock] += 1
        else:
            differ.append((clock, k, pvv, cv))
L += ["## P1's part against P1's census", "",
      "Where the census ran the copy P1 ran (same video, file and scene), verdict and first class compared: "
      + "; ".join(f"{c}: {agree[c]} agree" for c in ("default", "manim")) + f"; {len(differ)} differ.", ""]
for d in differ[:200]:
    L.append(f"- {d[0]} `{d[1]}`: P1 {d[2]}, census {d[3]}")

# ---- the glyph-morph scenes by verdict
gl = C.defaultdict(set)  # form -> the entries (copies) with such a morph, as glyphs_all.py counts them
for line in open(GLY):
    g = json.loads(line)
    if g["scene"] in root_of:
        gl[g["form"]].add(g["scene"])
        gl["either"].add(g["scene"])


def gfmt(entries):  # distinct scenes [the entries that reach the row], as glyphs_all.md counts
    return f"{len({root_of[e] for e in entries}):,} [{len(entries):,}]"


L += ["", "## Glyph-to-glyph morph scenes (counts/glyphs_all.jsonl, a shape match) by the census's verdict", "",
      "A distinct scene's verdict is its census copy's; [files] counts the copies that have such a morph, as "
      "glyphs_all.md does.", ""]
for clock in CLOCKS:
    L += [f"{CLOCKS[clock]}:", "", "| verdict | whole | indexed | either |", "|---|---|---|---|"]
    for v in ORDER:
        rows = [{e for e in gl[f] if v_of(root_of[e], clock) == v} for f in ("whole", "indexed", "either")]
        if any(rows) or v in ("builds", "refused", "release-error", "crash"):
            L.append(f"| {v} | " + " | ".join(gfmt(x) for x in rows) + " |")
    L.append(f"| all | {gfmt(gl['whole'])} | {gfmt(gl['indexed'])} | {gfmt(gl['either'])} |")
    L.append("")
crash = [r for r in kept if res[r]["verdict"] in ("crash", "release-error?")]
L += ["## Crashes and unconfirmed release errors", ""] + [
    f"- `{r}`: {res[r]['verdict']}, {res[r].get('why', '')} {res[r].get('error', '')}" for r in crash]
rel = C.Counter((res[r].get("plain_error") or "").split(":")[0] for r in kept if res[r]["verdict"] == "release-error")
L += ["", "Release errors by the bare release's exception: " + ", ".join(f"{k} {n}" for k, n in rel.most_common())]
rid = C.Counter()
for r in kept:
    for k, n in (res[r].get("rider_errors") or {}).items():
        rid[k] += n
L += ["", f"Rider errors caught inside runs (P1's `errors`): {dict(rid)}", ""]
open(os.path.join(OUTDIR, "summary.md"), "w").write("\n".join(L) + "\n")
json.dump({"by_verdict": summ, "differ_from_p1": differ, "glyph": {f: len(s) for f, s in gl.items()}},
          open(os.path.join(OUTDIR, "summary.json"), "w"), indent=1)
print("\n".join(L[:40]))
