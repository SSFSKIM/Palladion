"""P1's census (V10, 2026-12-15): each core scene's outcome under mirrors of the refusals at b60c79f4b, from admit.py's
record. A mirror, not an SDK build: a run of each scene through the pinned release (Manim CE 0.20.1) with each SDK
refusal predicate decided on the release's observed state (`run`) or by name and pattern (`shape`).

    python3 admit_summary.py admit.jsonl run6.jsonl copies.json classes.json OUTDIR

Writes OUTDIR/summary.md (the tables), OUTDIR/scenes.json (each core scene's outcome per clock) and
OUTDIR/class_map.json (every class of P2's taxonomy: its family, and mirrored, shape match or not mirrored, with why).
Counts are distinct scenes (copies.json: copies.py's union of rules (i) and (ii), the latest copy kept) first, then files
with their copies in brackets."""
import ast, collections as C, json, os, sys

ADMIT, R6, COPIES, CLASSES, OUTDIR = sys.argv[1:6]
os.makedirs(OUTDIR, exist_ok=True)
LABEL = "mirror, not an SDK build"

# head 1's admission judged as held4_summary.py judges it (its functions, taken by AST, unchanged)
_h4 = ast.parse(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "held4_summary.py")).read())
_ns = {"C": C}
for n in _h4.body:
    if isinstance(n, ast.FunctionDef) or (isinstance(n, ast.Assign) and any(
            getattr(t, "id", None) in ("BARE", "UNCERTAIN") for t in n.targets)):
        exec(compile(ast.Module([n], []), "held4_summary.py", "exec"), _ns)
judge = _ns["judge"]

core, recs, units, errors = [], {}, [], C.Counter()
for line in open(R6):
    d = json.loads(line)
    if d.get("t") == "reads" and "video" in d:
        core.append((d["video"], d["unit"], d["scene"]))
core_set = set(core)
for line in open(ADMIT):
    d = json.loads(line)
    if d.get("t") == "unit":
        units.append(d)
    elif d.get("t") == "admit":
        k = (d["video"], d["unit"], d["scene"])
        if k in core_set:
            recs[k] = d
            errors.update(d.get("errors", {}))
cp = json.load(open(COPIES))
kept = [tuple(x) for x in cp["kept"]]

# ---- the classes mirrored (family level): id -> (family, basis, stage, what)
ROWS = {}


def row(cid, family, basis, stage, what):
    ROWS[cid] = dict(family=family, basis=basis, stage=stage, what=what)


row("TIME_VARYING_READ:construct", "diagnostic:TIME_VARYING_READ", "run", "construct",
    "a ValueTracker's value used as a number by the author's code in construct, the tracker animated by a play")
row("BASE_EDIT_AFTER_TIMELINE", "diagnostic:BASE_EDIT_AFTER_TIMELINE", "run", "construct",
    "the script's body changes, between two plays, an object an earlier play named (the release's literal spelling: "
    "the SDK's message names `.animate(run_time=0)` as the remedy)")
row("scene-list:OwnerRefused", "scene-list", "run", "compile",
    "a play names an owner Manim's replace wrote into (owners.refuse: _later, _in_play)")
row("scene-list:ModelStopped", "scene-list", "shape", "compile",
    "Manim's replace wrote into an owner, and the model meets what it does not port (an exact Group added between "
    "plays, a TransformMatchingShapes or TransformMatchingTex play): owners.refuse's _stopped")
for c in (1, 3, 4, 5, 6):
    row(f"admission:clause-{c}", f"updater-admission-clause-{c}", "run", "routing",
        f"head 1's clause {c} fails for an author updater (held4's mirror, judge()): at b60c79f4b the scene bakes")
row("admission:clause-2", "updater-admission-clause-2", "run", "updaters",
    "the first updater refused fails clause 2 (a nodeless carrier) and not clause 1: refused, no bake")
row("TIME_VARYING_READ:step", "diagnostic:TIME_VARYING_READ", "run", "routing",
    "a step uses a tracker's value as a number (the trace's TIME_VARYING_READ): the scene bakes")
row("TIME_VARYING_READ:step-shape", "diagnostic:TIME_VARYING_READ", "shape", "routing",
    "a step reads an animated object and its code holds a concrete use (comparison, format, float/int/round/bool, math)")
row("traced:frame_clock", "updater-refused", "run", "updaters",
    "frame_clock='manim' with every updater tracing (_refuse_frame_clock)")
TRACED = [
    ("call_updater=True after the scene starts", "traced:_refuse_call_updater", "run"),
    ("an ancestor left suspended (`_refuse_blocked`)", "traced:_refuse_blocked", "run"),
    ("verbs_inplay", "traced:schedule._placed", "run"),
    ("a morph over the carrier across its play", "traced:_refuse_transform", "run"),
    ("a stateful write over its carrier's exit and return", "traced:schedule._refuse_return", "run"),
    ("a live play moving an axis the updater passes through (`_refuse_passed`)", "traced:_refuse_passed", "run"),
    ("a stateless window ending off the lists, its carrier on after (`_refuse_stranded`)", "traced:_refuse_stranded",
     "run"),
    ("two carriers' updaters write one object (`_refuse_two`, `_refuse_stale`)", "traced:schedule._refuse_two", "run"),
    ("reads of what a morph or a fade draws", "traced:_check_drawn", "run"),
    ("an animation beside the updater writing what it writes (`beside`)", "traced:_check_writers(beside)", "run"),
]
for _, cid, b in TRACED:
    row(cid, "updater-refused", b, "updaters", "head 1's refusal outside the clauses (held4's mirror), on the traced path")
BAKE = [  # (id, family, field, tie order within a frame)
    ("bake:_refuse_call_updater", "updater-refused", None, -2),
    ("bake:_refuse_blocked", "updater-refused", None, -1),
    ("bake:live-copy", "updater-refused", "copy_first", 0),
    ("BAKE_MAKES_MOBJECT", "diagnostic:BAKE_MAKES_MOBJECT", "makes", 1),
    ("BAKE_EDITS_UPDATERS", "diagnostic:BAKE_EDITS_UPDATERS", "verbs_first", 1),
    ("BAKE_ANIMATED_READ", "diagnostic:BAKE_ANIMATED_READ", "animated_read", 1),
    ("BAKE_LIVE_OBJECT_WRITE", "diagnostic:BAKE_LIVE_OBJECT_WRITE", "live_obj", 2),
    ("bake:hold", "updater-refused (re-raise)", "bake_hold", 3),
    ("bake:two-writers", "updater-refused (built elsewhere)", "two_writers_bake", 4),
    ("STEP_NOT_FINITE", "diagnostic:STEP_NOT_FINITE", "nonfinite", 5),
]
for cid, fam, field, _ in BAKE:
    row(cid, fam, "run", "bake", "a refusal of the Python stepped bake, in a bake scene")
row("PROPERTY_CONFLICT", "engine", "run", "engine",
    "two leaves of one play, overlapping in time, write one aspect (points, fill, stroke, width, members) of one member")
IDIOM_FAMILY = {}
for n, r, a, f in json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "idiom_raise_rows.json"))):
    IDIOM_FAMILY[f"{r}.{a}:{n}"] = f or "(no family)"


def idiom_id(label, how):
    return f"MANIM_IDIOM:{IDIOM_FAMILY.get(label, '?')}" + ("" if how == "run" else " (shape)")


def fired(d, clock):
    """Every mirrored class whose predicate holds on the scene's path, each with its place in build order."""
    out = {}

    def add(cid, key):
        if cid not in out or key < out[cid]:
            out[cid] = key
    for label, (how, frame) in d.get("idioms", {}).items():
        cid = idiom_id(label, "run" if how == "run" else "shape")
        if cid not in ROWS:
            row(cid, "idiom", "run" if how == "run" else "shape", "construct", "MANIM_IDIOM: the compat table's raise "
                "rows of this family, " + ("by the author's own call" if how == "run" else "named in the class source"))
        add(cid, (0, frame if frame is not None else 0, 0))
    for x in d.get("tvr_construct", []):
        if x[-1]:
            add("TIME_VARYING_READ:construct", (0, x[0], 1))
    if d.get("base_edit"):
        add("BASE_EDIT_AFTER_TIMELINE", (0, d["base_edit"][0], 2))
    for fr, q, kind, _ in d.get("owners", []):
        add("scene-list:OwnerRefused", (1, fr or 0, 0))
    if d.get("replace_calls") and (d.get("group_adds") or d.get("matching")):
        add("scene-list:ModelStopped", (1, 0, 0))
    for c in d.get("conflicts", []):
        add("PROPERTY_CONFLICT", (4, c[0] or 0, 0))
    U = {u: x for u, x in d["updaters"].items() if x["added_by"] == "author"}
    if not U:
        return out, None
    j = judge(d)
    route = {}  # uid -> admission classes
    for uid in sorted(U, key=int):
        u, (old, new, beyond) = U[uid], j[uid]
        cl = set()
        for t in new:
            c = t[0]
            if t.startswith("3 (Manim's config") or c == "2":
                continue
            cl.add(f"admission:clause-{c}")
        # clause 2 at b60c79f4b: the carrier has no node on a tree the compile writes (`_tops`: the scene's tree and
        # every handle the timeline names), so held3's off-the-scene reading is dropped; a nodeless carrier by ancestry
        if _ns["nodeless"](u):
            cl.add("admission:clause-2")
        if u.get("verbs_step"):
            cl.add("admission:clause-3")  # `_refuse_in_step`: clause 3 at b60c79f4b
        if u.get("tvr") and u["tvr"][-1]:
            cl.add("TIME_VARYING_READ:step")
        if u.get("concrete_ops") and u.get("animated_read"):
            cl.add("TIME_VARYING_READ:step-shape")
        route[uid] = cl
    tr = {}
    for uid in U:
        for t in j[uid][2]:
            for name, cid, _ in TRACED:
                if t.startswith(name):
                    tr[cid] = True
    if d.get("verbs_inplay"):
        tr["traced:schedule._placed"] = True
    bk = {}
    for uid, u in U.items():
        if u.get("late_call"):
            bk["bake:_refuse_call_updater"] = (2, 0, -2)
        if u.get("blocked"):
            bk["bake:_refuse_blocked"] = (2, 0, -1)
        for cid, fam, field, tie in BAKE:
            v = u.get(field) if field else None
            if v is None or v is False:
                continue
            fr = v if isinstance(v, int) else v[0]
            key = (3, fr if fr is not None else 0, tie)
            if cid not in bk or key < bk[cid]:
                bk[cid] = key
    return out, (route, tr, bk, sorted(U, key=int))


def outcome(d, clock, off=frozenset()):
    """(verdict, first class, every class that fires). verdict: builds, refused, release-error."""
    if d.get("error"):
        return "release-error", None, []
    base, upd = fired(d, clock)
    every = {c: k for c, k in base.items()}
    path = None
    if upd is not None:
        route, tr, bk, order = upd
        for uid in order:
            for c in route[uid]:
                every.setdefault(c, (2, 0, 0))
        first_fail = next(((uid, route[uid] - off) for uid in order if route[uid] - off), None)
        if first_fail is None:
            path = "traced"
            if clock == "manim":
                every["traced:frame_clock"] = (2, 0, 0)
            else:
                for i, (_, cid, _) in enumerate(TRACED):
                    if tr.get(cid):
                        every[cid] = (2, 1, i)
        else:
            cl = first_fail[1]
            if "admission:clause-2" in cl and "admission:clause-1" not in cl:
                path = "clause-2"
            else:
                path = "bake"
                for cid, key in bk.items():
                    if cid == "bake:_refuse_call_updater" and clock == "manim":
                        continue
                    every[cid] = key
    terminal = {c: k for c, k in every.items() if c not in off and ROWS.get(c, {}).get("stage") != "routing"
                and not (c == "admission:clause-2" and path != "clause-2")}
    if path == "clause-2" and "admission:clause-2" not in off:
        terminal["admission:clause-2"] = (2, 0, 0)
    elif "admission:clause-2" in terminal and path != "clause-2":
        terminal.pop("admission:clause-2")
    if not terminal:
        return "builds", None, sorted(every), path
    first = min(terminal, key=lambda c: terminal[c])
    return "refused", first, sorted(every), path


def summarize(clock):
    res, per = {}, {}
    for k in core:
        d = recs.get(k)
        if d is None:
            res[k] = ("no-record", None, [], None)
            continue
        o = outcome(d, clock)
        if o[0] == "release-error":
            o = (o[0], None, [], None)
        alone = []
        if o[0] == "refused":
            for c in o[2]:
                if outcome(d, clock, frozenset({c}))[0] == "builds":
                    alone.append(c)
        res[k] = (o[0], o[1], o[2], o[3], alone)
    return res


def pop(keys):  # distinct, files
    files = len(keys)
    kk = set(keys)
    dist = 0
    for kp in kept:
        if kp in kk:
            dist += 1
    return dist, files


def fmt(keys):
    a, b = pop(keys)
    return f"{a} [{b}]"


lines = [f"# P1 census at b60c79f4b: {LABEL}", "",
         f"Population: core scenes {fmt(core)} (distinct [files with copies]). Units in the record: {len(units)}; "
         f"core scenes with a record: {fmt([k for k in core if k in recs])}. Rider errors: {dict(errors)}.", ""]
out_json = {}
for clock in ("default", "manim"):
    res = summarize(clock)
    out_json[clock] = {"|".join(k): {"verdict": v[0], "first": v[1], "fires": v[2], "path": v[3],
                                    "alone": v[4] if len(v) > 4 else []} for k, v in res.items()}
    spelled = "Scene()" if clock == "default" else 'Scene(frame_clock="manim")'
    lines += [f"## Clock: {clock} ({spelled})", ""]
    by = C.defaultdict(list)
    for k, v in res.items():
        by[v[0]].append(k)
    lines += ["| outcome | scenes |", "|---|---|"]
    for v in ("builds", "refused", "release-error", "no-record"):
        lines.append(f"| {v} | {fmt(by[v])} |")
    noshape = C.defaultdict(list)  # the same, every shape-match class switched off
    for k in core:
        d = recs.get(k)
        if d is None:
            continue
        o = outcome(d, clock)
        if o[0] == "refused":
            o = outcome(d, clock, frozenset(c for c in o[2] if ROWS.get(c, {}).get("basis") == "shape"))
        noshape[o[0]].append(k)
    lines += ["", "With every shape-match class switched off: " + "; ".join(f"{v} {fmt(noshape[v])}" for v in
                                                                         ("builds", "refused", "release-error"))]
    GROUPS = {"MANIM_IDIOM (every family)": lambda c: c.startswith("MANIM_IDIOM"),
              "the updater path (admission clause 2, bake, traced)": lambda c: c.startswith(("admission:", "bake:",
                                                                                              "BAKE_", "traced:",
                                                                                              "STEP_NOT")),
              "TIME_VARYING_READ (construct)": lambda c: c == "TIME_VARYING_READ:construct",
              "BASE_EDIT_AFTER_TIMELINE": lambda c: c == "BASE_EDIT_AFTER_TIMELINE",
              "scene-list": lambda c: c.startswith("scene-list"), "PROPERTY_CONFLICT": lambda c: c == "PROPERTY_CONFLICT"}
    lines += ["", "By group (a group switched off whole): `builds with G off` frees the scenes G alone holds; "
              "`refused by G alone` counts the scenes still refused with every class outside G switched off and G "
              "on: the scenes G blocks by itself.", "",
              "| group | builds with G off | refused by G alone with all else off |", "|---|---|---|"]
    for gname, inG in GROUPS.items():
        freed, needs = [], []
        for k in core:
            d = recs.get(k)
            if d is None:
                continue
            o = outcome(d, clock)
            if o[0] != "refused":
                continue
            allc = set(o[2]) | set(ROWS)
            if outcome(d, clock, frozenset(c for c in allc if inG(c)))[0] == "builds":
                freed.append(k)
            if outcome(d, clock, frozenset(c for c in allc if not inG(c)))[0] == "refused":
                needs.append(k)
        lines.append(f"| {gname} | {fmt(freed)} | {fmt(needs)} |")
    paths = C.defaultdict(list)
    for k, v in res.items():
        if v[0] not in ("release-error", "no-record"):
            paths[v[3] or "no author updater"].append(k)
    lines += ["", "Updater path (scenes with a record): " + "; ".join(f"{p} {fmt(ks)}" for p, ks in sorted(paths.items())),
              "", "| class | family | basis | stage | fires | first | alone |", "|---|---|---|---|---|---|---|"]
    hit, first, alone = C.defaultdict(list), C.defaultdict(list), C.defaultdict(list)
    for k, v in res.items():
        if v[0] in ("release-error", "no-record"):
            continue
        for c in v[2]:
            hit[c].append(k)
        if v[1]:
            first[v[1]].append(k)
        for c in (v[4] if len(v) > 4 else []):
            alone[c].append(k)
    for c in sorted(ROWS, key=lambda c: (-pop(hit[c])[0], c)):
        r = ROWS[c]
        lines.append(f"| {c} | {r['family']} | {r['basis']} | {r['stage']} | {fmt(hit[c])} | {fmt(first[c])} | "
                     f"{fmt(alone[c])} |")
    lines.append("")
lines += ["Columns: `fires` counts a scene once per class whose predicate holds on its path (construct-time classes, "
          "the scene-list, the updater path the routing picks, the engine); `first` the class that refuses first in "
          "build order (construct, then compile: scene-list, updaters, then the engine; within the bake by frame); "
          "`alone` the scenes that build with that class switched off and every other on. Routing rows (admission "
          "clauses but 2, TIME_VARYING_READ in a step) refuse nothing by themselves at b60c79f4b: they send the scene "
          "to the bake, so their `alone` is the scenes that build once the updater traces instead.", ""]
lines += ["## Class definitions", ""] + [f"- `{c}`: {r['what']}" for c, r in sorted(ROWS.items())]
open(os.path.join(OUTDIR, "summary.md"), "w").write("\n".join(lines) + "\n")
json.dump(out_json, open(os.path.join(OUTDIR, "scenes.json"), "w"), indent=0)
print("\n".join(lines[:60]))
