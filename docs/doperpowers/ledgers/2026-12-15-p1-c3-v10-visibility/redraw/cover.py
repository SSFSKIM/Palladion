"""Greedy and beam cover over P1's refusal classes (V10, 2026-12-16), for C3: for k = 1..10, the set of k lifted classes
that frees the most refused core scenes. admit_summary.py's record and outcome() up to its tables, unchanged (taken
verbatim below), then the cover. A mirror, not an SDK build; a class keeps its run or shape basis.

    python3 cover.py admit.jsonl run6-core.jsonl copies.json classes.json OUTDIR
"""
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


import itertools, time

KMAX = 10
REDRAW = json.load(open(os.path.join(OUTDIR, "redraw.json")))["fires"]
ALL_T = {tuple(k.split("|")) for k, v in REDRAW.items() if v and all(x == "T" for x in v)}
TRACED_AR = "always-redraw, traced (all-T scenes only)"

_fired, _fc = fired, {}


def fired(d, clock):  # noqa: F811  the cover calls outcome() many times per scene; fired() does not depend on `off`
    k = (id(d), clock)
    if k not in _fc:
        _fc[k] = _fired(d, clock)
    return _fc[k]


CLOCKS = ("default", "manim")
out = {}
md = [f"# Cover over P1's refusal classes at b60c79f4b: {LABEL}", "",
      "For k = 1..10, the k classes whose lifting (switching off, every other class on) frees the most of the core "
      "scenes refused with all classes on. Counts are distinct scenes [files]. Three searches: greedy (best marginal "
      "gain, ties broken by how many refused scenes lose a terminal class), beam (width 64, the same score), and "
      "exhaustive for k <= 3. A class's basis (run, shape match) is its P1 row's.", ""]
RUNS = [(c, v) for c in CLOCKS for v in ("classes", "traced")]
for clock, variant in RUNS:
    t0 = time.time()
    refused = [k for k in core if k in recs and outcome(recs[k], clock)[0] == "refused"]
    cand = sorted({c for k in refused for c in outcome(recs[k], clock)[2]
                   if ROWS.get(c, {}).get("stage") != "routing"} | {"admission:clause-2"})
    if variant == "traced":  # always_redraw lifted only where every site is traceable (redraw.py's T)
        cand = sorted((set(cand) - {"MANIM_IDIOM:always-redraw"}) | {TRACED_AR})
    memo = {}

    def scene_off(off, k):
        if TRACED_AR in off:
            off = off - {TRACED_AR}
            if k in ALL_T:
                off = off | {"MANIM_IDIOM:always-redraw"}
        return off

    def score(off):
        off = frozenset(off)
        if off not in memo:
            freed, left = [], 0
            for k in refused:
                o = outcome(recs[k], clock, scene_off(off, k))
                if o[0] == "builds":
                    freed.append(k)
                else:  # tie-break: terminal classes left over the still-refused scenes (fewer is closer)
                    left += sum(1 for c in o[2] if c not in scene_off(off, k) and ROWS.get(c, {}).get("stage") != "routing")
            memo[off] = (pop(freed), -left, freed)
        return memo[off]

    def key(off):  # noqa: E306
        s = score(off)
        return (s[0][0], s[0][1], s[1])

    res = {"refused": pop(refused), "candidates": {c: ROWS.get(c, {}).get("basis") for c in cand}}
    g, greedy = [], []
    for k in range(1, KMAX + 1):
        best = max((c for c in cand if c not in g), key=lambda c: key(g + [c]))
        g.append(best)
        greedy.append((list(g), score(g)[0]))
    beam, beams = [()], []
    for k in range(1, KMAX + 1):
        nxt = {tuple(sorted(b + (c,))) for b in beam for c in cand if c not in b}
        beam = sorted(nxt, key=key, reverse=True)[:64]
        beams.append((list(beam[0]), score(beam[0])[0]))
    exact = []
    for k in (1, 2, 3):
        b = max(itertools.combinations(cand, k), key=key)
        exact.append((list(b), score(b)[0]))
    res.update(greedy=greedy, beam=beams, exact=exact, seconds=round(time.time() - t0, 1))
    out[f"{clock}/{variant}"] = res
    md += [f"## Clock: {clock}; " + ("classes lifted whole" if variant == "classes" else
                                     "always_redraw lifted only on scenes whose every site is T (a traced lowering)"),
           "", f"Refused with every class on: {fmt(refused)}. Candidates: {len(cand)} classes "
           f"(terminal on some refused scene's path, plus admission clause 2).", "",
           "| k | greedy frees | greedy set | beam frees | beam set | exhaustive frees |", "|---|---|---|---|---|---|"]
    for i in range(KMAX):
        ex = f"{exact[i][1][0]} [{exact[i][1][1]}]" if i < 3 else "-"
        md.append(f"| {i + 1} | {greedy[i][1][0]} [{greedy[i][1][1]}] | {', '.join(greedy[i][0])} | "
                  f"{beams[i][1][0]} [{beams[i][1][1]}] | {', '.join(beams[i][0])} | {ex} |")
    md += ["", "Bases: " + ", ".join(f"`{c}` {ROWS.get(c, {}).get('basis')}" for c in
                                     sorted({c for s, _ in beams + greedy for c in s})), ""]
md += ["The best sets (k <= 3, exhaustive): " + "; ".join(f"{r}: " + " | ".join(
    f"k={i + 1} {', '.join(s)}" for i, (s, _) in enumerate(out[r]["exact"])) for r in out), ""]
open(os.path.join(OUTDIR, "cover.md"), "w").write("\n".join(md) + "\n")
json.dump(out, open(os.path.join(OUTDIR, "cover.json"), "w"), indent=1)
print("\n".join(md))
