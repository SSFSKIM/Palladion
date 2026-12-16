"""O12's owner-shape counts (C3 V10, 2026-12-16): for each shape behind P2's twelve visible oracle controls, a
conservative static shape match over the owner's scenes, not a scene run. Walk: redraw.py's (a scene class's methods
and the module-level helpers they call by name), taken verbatim as ad14.py takes it. Per function, in source order:

  Scene calls: `self.play/add/wait`, or `scene.`/`s.` (a helper's scene parameter).
  A   reuse after replacement: `ReplacementTransform(s, t)` in a play, then, with `s` not rebound in between, `s` named
      again by a later play (A-morph: as an operand of a later morph; A-play: by any other animation) or by
      `self.add` (A-add). The release keeps drawing s as it was morphed (t's shape at t's place); the SDK as s was made.
  B   a sub-frame play: an animation whose constant run_time is under one frame at the owner's 30 fps (B-morph: a
      morph's); release and SDK disagree on whether it gets a frame.
  D   a member pulled out of a shown group: `LaggedStartMap(X, g)` with X not an introducer and g on screen before the
      play (D-strict); or an AnimationGroup/LaggedStart/Succession whose non-introducer members animate g[i] or the
      loop variable of a comprehension over g, g on screen (D-broad). The release's Scene.add of the group's Group
      restructures g and paints the members on top; the SDK keeps them in g's slot (visible only where they overlap).
  E   a morph shorter than its play: ReplacementTransform/FadeTransform/TransformFromCopy with an explicit run_time
      below another animation's in the same play (the reader's presence artefact; no pixel differs).
  S   one object written by two animations of one play (flattened through groups): S-animate (`x.animate` and
      another animation of x), S-introducers (two introducers of x), S-other.
  T   a play or wait whose length, where it can be read statically, is not whole frames at 30 fps (T30; T60 at 60).
      A play's length: its own run_time=, else the longest member of a play of plain animation calls with constant or
      default (1 s) run times, skipping a play with a group, a starred or a variable argument, or a Write/Unwrite/
      AddTextLetterByLetter without run_time (their default length depends on the text).

Counts: distinct scenes (P1's copies.json `kept`) first, then scenes with their copies in brackets.

    <pinned venv>/bin/python -I owner_shapes.py REFROOT scenes.json copies.json redraw.py OUTDIR
"""
import ast
import collections as C
import inspect
import json
import os
import sys
from fractions import Fraction

REFROOT, SCENES, COPIES, REDRAW, OUTDIR = sys.argv[1:6]
os.makedirs(OUTDIR, exist_ok=True)
_src = ast.parse(open(REDRAW).read())
ns = {"ast": ast, "os": os, "C": C}
exec("import manim\nMOB = {n for n, o in vars(manim).items() if isinstance(o, type) and issubclass(o, manim.Mobject)}",
     ns)
for n in _src.body:  # redraw.py's module walk, taken verbatim
    if isinstance(n, (ast.FunctionDef, ast.ClassDef)) and n.name in (
            "parse", "Mod", "mod_for", "sibling", "resolve_name", "class_chain", "method", "enclosing_fns",
            "root_name") or isinstance(n, ast.Assign) and any(getattr(t, "id", "") == "_mods" for t in n.targets):
        exec(compile(ast.Module([n], []), "redraw.py", "exec"), ns)
mod_for, resolve_name, class_chain = ns["mod_for"], ns["resolve_name"], ns["class_chain"]
import manim  # noqa: E402

ANIM = {n: o for n, o in vars(manim).items() if isinstance(o, type) and issubclass(o, manim.Animation)}


def _default(cls, name):
    for k in cls.__mro__:
        try:
            p = inspect.signature(k.__init__).parameters.get(name)
        except (TypeError, ValueError):
            continue
        if p is not None and p.default is not inspect.Parameter.empty:
            return p.default
    return None


def _intro(cls):
    """Whether manim makes the class an introducer: a default `introducer=True`, or an `__init__` in its MRO (below
    Animation) that passes `introducer=True` up."""
    if _default(cls, "introducer") is True:
        return True
    for k in cls.__mro__:
        if k is manim.Animation:
            break
        try:
            if "introducer=True" in inspect.getsource(k.__init__):
                return True
        except (TypeError, OSError):
            continue
    return False


INTRO = {n for n, o in ANIM.items() if _intro(o)}
GROUPS = {"AnimationGroup", "LaggedStart", "Succession", "LaggedStartMap"}
MORPHS = {"Transform", "ReplacementTransform", "TransformFromCopy", "FadeTransform", "FadeTransformPieces",
          "TransformMatchingShapes", "TransformMatchingTex", "ClockwiseTransform", "CounterclockwiseTransform",
          "MoveToTarget", "CyclicReplace", "Swap"}
TEXT_LEN = {"Write", "Unwrite", "AddTextLetterByLetter", "RemoveTextLetterByLetter"}


def name_of(e):
    if isinstance(e, ast.Name):
        return e.id
    if isinstance(e, ast.Attribute) and isinstance(e.value, ast.Name) and e.value.id == "self":
        return "self." + e.attr
    return None


def fname(call):
    f = call.func
    return f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None


def animate_subject(e):
    """x for `x.animate...(...)` (any chain), else None."""
    while isinstance(e, (ast.Call, ast.Attribute)):
        if isinstance(e, ast.Attribute) and e.attr == "animate":
            return name_of(e.value)
        e = e.func if isinstance(e, ast.Call) else e.value
    return None


def const(e):
    if isinstance(e, ast.Constant) and isinstance(e.value, (int, float)) and not isinstance(e.value, bool):
        return e.value
    if isinstance(e, ast.UnaryOp) and isinstance(e.op, ast.USub):
        v = const(e.operand)
        return -v if v is not None else None
    if isinstance(e, ast.BinOp) and isinstance(e.op, (ast.Div, ast.Mult)):
        a, b = const(e.left), const(e.right)
        if a is not None and b:
            return a / b if isinstance(e.op, ast.Div) else a * b
    return None


def kw(call, name):
    for k in call.keywords:
        if k.arg == name:
            return k.value
    return None


def leaves(e, out, in_group=None):
    """Flatten a play argument into (call, class name, subject, group name or None) leaf animations."""
    if not isinstance(e, ast.Call):
        return
    a = animate_subject(e)
    if a is not None:
        out.append((e, ".animate", a, in_group))
        return
    nm = fname(e)
    if nm == "ChangeSpeed" and e.args:
        return leaves(e.args[0], out, in_group)
    if nm in GROUPS and nm != "LaggedStartMap":
        for x in e.args:
            if isinstance(x, ast.Starred):
                v = x.value
                if isinstance(v, (ast.ListComp, ast.GeneratorExp)):
                    sub = []
                    leaves(v.elt, sub, nm)
                    for s in sub:
                        out.append(s)
                continue
            leaves(x, out, nm)
        return
    if nm == "LaggedStartMap" and len(e.args) >= 2:
        out.append((e, "LaggedStartMap:" + (fname(e.args[0]) if isinstance(e.args[0], ast.Call) else
                                             getattr(e.args[0], "id", "?")), name_of(e.args[1]), nm))
        return
    if nm in ANIM and e.args:
        out.append((e, nm, name_of(e.args[0]), in_group))


SCENE = {"self", "scene"}  # the receivers taken for the scene; scan() adds a helper's first parameter


def is_play(n):
    return is_self_call(n, "play")


def is_self_call(n, attr):
    return isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == attr and \
        isinstance(n.func.value, ast.Name) and n.func.value.id in SCENE


def bound_lines(fn):
    """name -> sorted lines where it is (re)bound in fn."""
    out = C.defaultdict(list)
    for n in ast.walk(fn):
        tg = []
        if isinstance(n, ast.Assign):
            tg = n.targets
        elif isinstance(n, (ast.AugAssign, ast.AnnAssign)):
            tg = [n.target]
        elif isinstance(n, (ast.For, ast.comprehension)):
            tg = [n.target]
        for t in tg:
            for x in ast.walk(t):
                nm = name_of(x)
                if nm:
                    out[nm].append(getattr(n, "lineno", getattr(t, "lineno", 0)))
    return out


def play_length(p):
    rt = kw(p, "run_time")
    if rt is not None:
        return const(rt)
    best = None
    for a in p.args:
        if not isinstance(a, ast.Call):
            return None
        if animate_subject(a) is not None:
            v = kw(a, "run_time")
            # x.animate(run_time=...).m(): the kwarg sits on the inner call
            inner = a
            while isinstance(inner, ast.Call) and v is None:
                inner = inner.func.value if isinstance(inner.func, ast.Attribute) else None
                if isinstance(inner, ast.Call):
                    v = kw(inner, "run_time")
            v = 1.0 if v is None else const(v)
        else:
            nm = fname(a)
            if nm in GROUPS or nm == "ChangeSpeed" or nm not in ANIM:
                return None
            v = kw(a, "run_time")
            if v is None and nm in TEXT_LEN:
                return None
            v = 1.0 if v is None else const(v)
        if v is None:
            return None
        best = v if best is None else max(best, v)
    return best


def whole(t, fps):
    x = Fraction(t).limit_denominator(10 ** 6) * fps
    return abs(float(x) - round(float(x))) < 1e-6


def scan(fn):
    global SCENE
    a0 = fn.args.args[0].arg if fn.args.args else None
    SCENE = {"self", "scene"} | ({a0} if a0 and a0 != "self" and a0 in ("scene", "s", "sc", "self_") else set())
    hits = []
    nodes = sorted((n for n in ast.walk(fn) if isinstance(n, ast.Call)), key=lambda n: (n.lineno, n.col_offset))
    plays = [n for n in nodes if is_play(n)]
    binds = bound_lines(fn)
    on_screen = {}
    for n in nodes:
        if is_self_call(n, "add") or is_self_call(n, "add_foreground_mobjects") or is_play(n):
            for x in ast.walk(ast.Tuple(elts=n.args, ctx=ast.Load())):
                nm = name_of(x)
                if nm:
                    on_screen.setdefault(nm, n.lineno)
    # A
    for p in plays:
        for a in ast.walk(p):
            if isinstance(a, ast.Call) and fname(a) == "ReplacementTransform" and len(a.args) >= 2:
                s = name_of(a.args[0])
                if not s:
                    continue
                for q in nodes:
                    if q.lineno <= p.lineno:
                        continue
                    if any(p.lineno < b <= q.lineno for b in binds.get(s, ())):
                        break
                    kind = None
                    if is_play(q):
                        for b in ast.walk(q):
                            if isinstance(b, ast.Call) and fname(b) in MORPHS and any(name_of(x) == s for x in b.args[:2]):
                                kind = "A-morph"
                                break
                        if kind is None and any(name_of(x) == s for x in ast.walk(ast.Tuple(elts=q.args, ctx=ast.Load()))):
                            kind = "A-play"
                    elif is_self_call(q, "add") and any(name_of(x) == s for x in q.args):
                        kind = "A-add"
                    if kind:
                        hits.append((kind, p.lineno, f"{s} replaced at {p.lineno}, used at {q.lineno}"))
                        break
    for p in plays:
        L = []
        for x in p.args:
            leaves(x, L)
        # B
        for c, nm, subj, grp in L:
            rt = kw(c, "run_time")
            v = const(rt) if rt is not None else None
            if v is not None and 0 <= v < 1 / 30:
                hits.append(("B-morph" if nm in MORPHS else "B-any", p.lineno, f"{nm} run_time {v}"))
        prt = const(kw(p, "run_time")) if kw(p, "run_time") is not None else None
        if prt is not None and 0 <= prt < 1 / 30:
            hits.append(("B-any", p.lineno, f"play run_time {prt}"))
        # D
        for c, nm, subj, grp in L:
            if nm.startswith("LaggedStartMap:") and nm.split(":")[1] not in INTRO and subj and \
                    on_screen.get(subj, 10 ** 9) < p.lineno:
                hits.append(("D-strict", p.lineno, f"{nm} over {subj}"))
        for g in (a for x in p.args for a in ast.walk(x) if isinstance(a, ast.Call) and fname(a) in GROUPS - {"LaggedStartMap"}):
            for x in g.args:
                v = x.value if isinstance(x, ast.Starred) else x
                if isinstance(v, (ast.ListComp, ast.GeneratorExp)) and isinstance(v.elt, ast.Call):
                    it = name_of(v.generators[0].iter)
                    tgt = name_of(v.generators[0].target)
                    e = v.elt
                    nm = ".animate" if animate_subject(e) else fname(e)
                    subj = animate_subject(e) or (name_of(e.args[0]) if e.args else None)
                    if it and subj == tgt and nm not in INTRO and on_screen.get(it, 10 ** 9) < p.lineno:
                        hits.append(("D-broad", p.lineno, f"{fname(g)} of {nm} over {it}"))
                elif isinstance(v, ast.Call):
                    e = v
                    s0 = animate_subject(e) or (e.args[0] if e.args and not animate_subject(e) else None)
                    nm = ".animate" if animate_subject(e) else fname(e)
                    if isinstance(s0, ast.Subscript) and name_of(s0.value) and nm not in INTRO and \
                            on_screen.get(name_of(s0.value), 10 ** 9) < p.lineno:
                        hits.append(("D-broad", p.lineno, f"{fname(g)} of {nm} on {name_of(s0.value)}[...]"))
            # x.animate on g[i]: animate_subject gives None for a subscript; catch it here
            for x in g.args:
                v = x.value if isinstance(x, ast.Starred) else x
                e = v.elt if isinstance(v, (ast.ListComp, ast.GeneratorExp)) else v
                ch = e
                while isinstance(ch, (ast.Call, ast.Attribute)):
                    if isinstance(ch, ast.Attribute) and ch.attr == "animate":
                        if isinstance(ch.value, ast.Subscript) and name_of(ch.value.value) and \
                                on_screen.get(name_of(ch.value.value), 10 ** 9) < p.lineno:
                            hits.append(("D-broad", p.lineno, f"{fname(g)} of .animate on {name_of(ch.value.value)}[...]"))
                        break
                    ch = ch.func if isinstance(ch, ast.Call) else ch.value
        # E
        rts = []
        for c, nm, subj, grp in L:
            rt = kw(c, "run_time")
            rts.append((nm, const(rt) if rt is not None else (None if nm in TEXT_LEN else 1.0), grp))
        if prt is None and len(L) > 1:
            for c, nm, subj, grp in L:
                if nm in ("ReplacementTransform", "FadeTransform", "TransformFromCopy") and grp is None:
                    v = const(kw(c, "run_time")) if kw(c, "run_time") is not None else 1.0
                    others = [r for n2, r, g2 in rts if r is not None]
                    if v is not None and others and max(others) > v + 1e-9:
                        hits.append(("E", p.lineno, f"{nm} {v} in a play of {max(others)}"))
                        break
        # S
        by = C.defaultdict(list)
        for c, nm, subj, grp in L:
            if subj and not nm.startswith("LaggedStartMap") and nm != "Wait":
                by[subj].append(nm)
        for subj, ks in by.items():
            if len(ks) > 1:
                if ".animate" in ks and len(ks) >= 2:
                    k = "S-animate" if not all(x == ".animate" for x in ks) else "S-other"
                elif sum(x in INTRO for x in ks) >= 2:
                    k = "S-introducers"
                else:
                    k = "S-other"
                hits.append((k, p.lineno, f"{subj}: {', '.join(ks)}"))
        # T
        t = play_length(p)
        if t is not None and t > 0:
            for fps, k in ((30, "T30"), (60, "T60")):
                if not whole(t, fps):
                    hits.append((k, p.lineno, f"play of {t} s"))
    for n in nodes:
        if is_self_call(n, "wait") and n.args:
            t = const(n.args[0])
            if t is not None and t > 0:
                for fps, k in ((30, "T30"), (60, "T60")):
                    if not whole(t, fps):
                        hits.append((k, n.lineno, f"wait {t} s"))
    return hits


scenes = json.load(open(SCENES))["default"]
kept = {tuple(x) for x in json.load(open(COPIES))["kept"]}
rows = []
USE = C.defaultdict(set)
for key in sorted(scenes):
    video, unit, scene = key.split("|")
    src = os.path.join(REFROOT, video, "source")
    m = mod_for(os.path.join(src, unit), src)
    if m.tree is None:
        continue
    chain = class_chain(m, scene)
    fns = [(mm, n) for mm, c in chain for n in c.body if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))]
    seen, todo = {id(n) for _, n in fns}, list(fns)
    while todo:
        mm, fn = todo.pop()
        for n in ast.walk(fn):
            if isinstance(n, ast.Call) and isinstance(n.func, ast.Name):
                r = resolve_name(mm, n.func.id)
                if r and not isinstance(r[1], ast.ClassDef) and id(r[1]) not in seen:
                    seen.add(id(r[1]))
                    fns.append(r)
                    todo.append(r)
    for mm, fn in fns:
        for n in ast.walk(fn):
            if isinstance(n, ast.Call) and fname(n) in ("ReplacementTransform", "LaggedStartMap", "AnimationGroup",
                                                         "LaggedStart", "Succession", "ChangeSpeed", "FadeTransform"):
                USE[fname(n)].add(key)
        for kind, line, what in scan(fn):
            rows.append({"scene": key, "distinct": (video, unit, scene) in kept, "file": os.path.relpath(mm.path, src),
                         "function": fn.name, "shape": kind, "line": line, "what": what})

with open(os.path.join(OUTDIR, "owner_shapes.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")


def fmt(keys):
    keys = set(keys)
    return f"{len({k for k in keys if tuple(k.split('|')) in kept})} [{len(keys)}]"


st = json.load(open(SCENES))["default"]
KINDS = ["A-morph", "A-play", "A-add", "B-morph", "B-any", "D-strict", "D-broad", "E", "S-animate", "S-introducers",
         "S-other", "T30", "T60"]
L = ["# Owner-shape counts for P2's visible oracle controls: a conservative static shape match, not a scene run", "",
     f"Population: P1's core scenes, {fmt(scenes)} (distinct [with copies]). Introducers (manim's `introducer=True` "
     f"defaults): {', '.join(sorted(INTRO))}.", "",
     "| shape | scenes | sites | of the scenes, P1 census: builds / refused / release-error |", "|---|---|---|---|"]
for k in KINDS:
    rk = [r for r in rows if r["shape"] == k]
    sc = {r["scene"] for r in rk}
    L.append(f"| {k} | {fmt(sc)} | {len(rk)} | " + " / ".join(fmt(s for s in sc if st[s]['verdict'] == v)
                                                            for v in ("builds", "refused", "release-error")) + " |")
L += ["", "Every scene is refused at b60c79f4b in P1's census (default clock), so each count is of scenes a lift or a "
      "later admission would expose.", "", "Uses (scenes naming the call anywhere in a reached function): " +
      "; ".join(f"{k} {fmt(v)}" for k, v in sorted(USE.items()))]
L += ["", "Per shape, up to 12 distinct-scene examples:", ""]
for k in KINDS:
    ex = [r for r in rows if r["shape"] == k and r["distinct"]][:12]
    if ex:
        L.append(f"- {k}: " + "; ".join(f"{r['scene'].split('|')[0]} {r['scene'].split('|')[2]} "
                                         f"({r['file']}:{r['line']}: {r['what']})" for r in ex))
open(os.path.join(OUTDIR, "owner_shapes.md"), "w").write("\n".join(L) + "\n")
print("\n".join(L[:22]))
