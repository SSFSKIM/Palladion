#!/usr/bin/env python3
"""Syntactic features of a set of Manim CE videos, per video and per scene (C3 V10, M1).

    <venv with manim==0.20.1>/bin/python -I tests/parity/registration/features.py OUT.json

Reads the scripts of the set `census.py` counts (docs/doperpowers/ledgers/p1-c3-coverage/,
same root, same files) with `ast`; nothing is run. The output is a per-video record: it
names videos, files and classes, so it is never committed, uploaded or printed. It is
written only to the path given, which must lie under the private root (`private.py`).
What this file prints is totals over the whole set, under names the pinned release defines.

Everything here is decided by names of the pinned Manim release and by syntax:

  names      per video, the census's tallies (`census.Tally`), so a video's vocabulary is
             counted exactly as the coverage table's Use column counts the set's.
  classes    every class definition of a video (two files may each define a class of one
             name; `body` tells a definition pasted into several files from a different
             one), with the category of its nearest Manim ancestor (bases resolved by name,
             in the file first, then in the video's other files), whether it overrides
             a method name the release defines, and how often the video constructs it.
  updaters   every function given to `add_updater`, `always_redraw`, `UpdateFromFunc`
             or `UpdateFromAlphaFunc`, resolved to its definition where the file has it,
             with whether the release hands it a time step (`step_parameter`: only a
             parameter named `dt` receives one), how it uses the step (see `dt_kinds`)
             and what else makes it hard to trace.
  rates      every `rate_func=` that is not a rate function of the release.
  design     counts the design session asked for: paint order against time (a nested
             `Succession` that introduces; an object removed and introduced again), custom
             TeX (templates, preamble lines, commands of packages outside the default
             preamble), and bold or italic text holding non-ASCII characters.
  scenes     every class with a scene ancestor that defines `construct`, in a fixed
             order (file path, then line): its ordinal in the video, and what its body
             plays (run times that are whole frames at 30 fps, a play with no `run_time`
             of its own lasting as long as its longest animation where the call says how
             long that is, see `play_duration`; animated coordinates; shapes placed by
             coordinates).
"""
from __future__ import annotations

import ast
import hashlib
import importlib.util
import json
import os
import re
import sys
from collections import Counter
from pathlib import Path

sys.dont_write_bytecode = True
REPO = Path(__file__).resolve().parents[3]
_spec = importlib.util.spec_from_file_location(
    "census", REPO / "docs/doperpowers/ledgers/p1-c3-coverage/census.py")
census = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(census)

sys.path.insert(0, str(Path(__file__).resolve().parent))
import shapes as _shapes  # noqa: E402
from private import private  # noqa: E402

FPS = 30
CLASS_CAT, METHODS, RATES, TOP = census.CLASS_CAT, census.METHODS, census.RATES, census.TOP

# Shapes whose position and size are exactly defined by their arguments (no typesetting,
# no import): the constructors a parity scene can be judged on.
SHAPES = set(_shapes.CONSTRUCTED)  # what a script constructs: an arrow builds its own tips
assert SHAPES <= set(CLASS_CAT), SHAPES - set(CLASS_CAT)
# Methods that set a position or a size from coordinates.
PLACEMENT = {"move_to", "shift", "next_to", "to_edge", "to_corner", "align_to", "arrange", "arrange_in_grid",
             "set_x", "set_y", "set_z", "scale", "rotate", "stretch", "stretch_to_fit_width",
             "stretch_to_fit_height", "scale_to_fit_width", "scale_to_fit_height", "set_width", "set_height",
             "center", "match_x", "match_y", "match_width", "match_height", "flip", "rotate_about_origin",
             "put_start_and_end_on", "set_value", "increment_value", "become", "move_arc_center_to",
             "set_coord", "align_on_border", "surround"}
assert PLACEMENT <= set(METHODS), PLACEMENT - set(METHODS)
# Animation classes that move or size their subject by exactly defined arithmetic.
MOVERS = {"MoveAlongPath", "Rotate", "Rotating", "GrowFromCenter", "GrowFromPoint", "GrowFromEdge", "ScaleInPlace",
          "ShrinkToCenter", "MoveToTarget", "ApplyMethod", "Restore", "Indicate", "Circumscribe", "Wiggle",
          "ApplyMatrix", "ApplyPointwiseFunction", "Homotopy", "PhaseFlow", "ChangeDecimalToValue",
          "ApplyFunction", "CyclicReplace", "Swap", "SpinInFromNothing", "GrowArrow", "FadeIn", "FadeOut"}
MOVERS = {m for m in MOVERS if m in CLASS_CAT}
INTRODUCERS = {"Add", "AddTextLetterByLetter", "Create", "DrawBorderThenFill", "FadeIn", "GrowArrow",
               "GrowFromCenter", "GrowFromEdge", "GrowFromPoint", "SpinInFromNothing", "SpiralIn", "TypeWithCursor",
               "Write", "ShowIncreasingSubsets", "ShowSubmobjectsOneByOne", "AddTextWordByWord"}
REMOVERS = {"FadeOut", "Uncreate", "Unwrite", "RemoveTextLetterByLetter", "UntypeWithCursor", "ShrinkToCenter"}
assert INTRODUCERS | REMOVERS <= set(CLASS_CAT), (INTRODUCERS | REMOVERS) - set(CLASS_CAT)
GROUPS = {"AnimationGroup", "LaggedStart"}
# Commands and environments of packages outside Manim's default preamble (babel, amsmath,
# amssymb), by the package that defines them. Only these fixed names are ever counted: a
# macro of the author's own is never read out of a string.
TEX_COMMANDS = {
    "tikz": [r"\\begin\{tikzpicture\}", r"\\tikz\b"],
    "chemfig": [r"\\chemfig\b"],
    "mhchem": [r"\\ce\{"],
    "siunitx": [r"\\SI\{", r"\\si\{", r"\\qty\{", r"\\num\{", r"\\unit\{", r"\\ang\{", r"\\SIrange\b"],
    "cancel": [r"\\cancel\b", r"\\bcancel\b", r"\\xcancel\b", r"\\cancelto\b"],
    "physics": [r"\\dv\b", r"\\pdv\b", r"\\bra\b", r"\\ket\b", r"\\braket\b", r"\\expval\b", r"\\vb\b",
                r"\\vu\b", r"\\abs\{", r"\\norm\{", r"\\qq\b", r"\\dd\b", r"\\grad\b", r"\\curl\b"],
    "xcolor": [r"\\textcolor\b", r"\\color\{", r"\\colorbox\b", r"\\fcolorbox\b", r"\\definecolor\b"],
    "mathrsfs": [r"\\mathscr\b"],
    "bm": [r"\\bm\b"],
    "dsfont": [r"\\mathds\b"],
    "bbm": [r"\\mathbbm\b"],
    "mathtools": [r"\\coloneqq\b", r"\\mathrlap\b", r"\\prescript\b", r"\\xleftrightarrow\b", r"\\mathclap\b",
                  r"\\begin\{[pbvBV]?matrix\*\}", r"\\begin\{dcases\*?\}", r"\\shortintertext\b"],
    "graphicx": [r"\\includegraphics\b", r"\\scalebox\b", r"\\rotatebox\b", r"\\resizebox\b"],
    "ulem or soul": [r"\\sout\b", r"\\uline\b", r"\\hl\{", r"\\uwave\b"],
    "booktabs or multirow": [r"\\toprule\b", r"\\midrule\b", r"\\multirow\b"],
    "gensymb or textcomp": [r"\\degree\b", r"\\celsius\b", r"\\textdegree\b", r"\\micro\b"],
    "pifont or fontawesome": [r"\\ding\{", r"\\faIcon\b"],
    "lists": [r"\\begin\{itemize\}", r"\\begin\{enumerate\}"],
    "CJK": [r"\\begin\{CJK"],
    "a definition in the string": [r"\\newcommand\b", r"\\def\\", r"\\DeclareMathOperator\b"],
}
TEX_COMMANDS = {k: [re.compile(p) for p in v] for k, v in TEX_COMMANDS.items()}
AMS_ENVIRONMENTS = {"align", "align*", "aligned", "alignat", "alignat*", "alignedat", "gather", "gather*", "gathered",
                    "cases", "matrix", "pmatrix", "bmatrix", "Bmatrix", "vmatrix", "Vmatrix", "smallmatrix",
                    "split", "multline", "multline*", "equation", "equation*", "flalign", "flalign*", "subarray",
                    "array", "center", "flushleft", "flushright", "tabular", "document", "minipage", "itemize",
                    "enumerate", "tikzpicture", "CJK", "CJK*", "dcases", "dcases*"}
TEX_CLASSES = {"MathTex", "Tex", "SingleStringMathTex", "Title", "BulletedList", "TexTemplate"}
TEXT_CLASSES = {"Text", "MarkupText", "Paragraph"}
UPDATER_SINKS = {"add_updater": 0, "always_redraw": 0, "UpdateFromFunc": 1, "UpdateFromAlphaFunc": 1}
CONCRETE = {"float", "int", "bool", "round", "str", "format", "abs", "len", "range", "min", "max"}


def whole_frames(v) -> bool:
    return v > 0 and abs(v * FPS - round(v * FPS)) < 1e-9


def literal(node):
    """A number written in the call, or None."""
    if isinstance(node, ast.Constant) and isinstance(node.value, (int, float)) and not isinstance(node.value, bool):
        return node.value
    if isinstance(node, ast.BinOp) and isinstance(node.op, (ast.Div, ast.Mult, ast.Add, ast.Sub)):
        a, b = literal(node.left), literal(node.right)
        if a is None or b is None:
            return None
        try:
            return {ast.Div: a / b, ast.Mult: a * b, ast.Add: a + b, ast.Sub: a - b}[type(node.op)]
        except ZeroDivisionError:
            return None
    return None


def step_parameter(fn, scene_updater=False) -> str | None:
    """The parameter through which the pinned release hands a function its time step, or
    None. A mobject's updater gets one only if a parameter is named `dt`
    (`"dt" in inspect.signature(updater).parameters`): a second parameter of another name,
    such as a captured default, is not a time step. A scene's updater is called with the
    step alone, whatever its parameter is called."""
    a = fn.args
    names = [x.arg for x in a.posonlyargs + a.args + a.kwonlyargs if x.arg not in ("self", "cls")]
    if scene_updater:
        return names[0] if names else None
    return "dt" if "dt" in names else None


GROUPS_OF_ANIMATIONS = {"AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession"}
assert GROUPS_OF_ANIMATIONS <= set(CLASS_CAT)


def play_duration(play):
    """How long a `self.play(...)` without `run_time=` lasts, where the call says: as long
    as its longest animation. An animation class of the release lasts its own `run_time=`
    or the release's default, taken as one second (the defaults are whole seconds, which
    is all that is asked of this number); an `.animate` chain likewise. A group of
    animations with no run time of its own, a starred argument, or anything the author
    built elsewhere is not known: None."""
    longest = 0.0
    for a in play.args:
        calls = [y for y in ast.walk(a) if isinstance(y, ast.Call)]
        animate = next((y for y in calls if isinstance(y.func, ast.Attribute) and y.func.attr == "animate"), None)
        bare = any(isinstance(y, ast.Attribute) and y.attr == "animate" for y in ast.walk(a))
        if isinstance(a, ast.Call) and CLASS_CAT.get(called(a)) == "animation":
            own = next((k.value for k in a.keywords if k.arg == "run_time"), None)
            if own is None and called(a) in GROUPS_OF_ANIMATIONS:
                return None
            d = 1.0 if own is None else literal(own)
        elif animate is not None or bare:
            own = next((k.value for k in animate.keywords if k.arg == "run_time"), None) if animate is not None else None
            d = 1.0 if own is None else literal(own)
        else:
            return None
        if d is None:
            return None
        longest = max(longest, d)
    return longest if play.args else None


def called(node) -> str | None:
    f = node.func
    return f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None


def has(node, pred) -> bool:
    return any(pred(n) for n in ast.walk(node))


def reads_value(node) -> bool:
    return has(node, lambda n: isinstance(n, ast.Attribute) and n.attr == "get_value")


class Video:
    def __init__(self, vid: str):
        self.id = vid
        self.files: list[tuple[str, str, ast.AST]] = []  # (relative path, sha1, tree)

    # ---------------------------------------------------------------- classes
    def classes(self):
        # Every definition is a class of its own: two files of a video may each define a
        # class of one name. A base is looked up by name in the same file first (the
        # nearest definition above the subclass, else the file's first), then in the
        # video's other files.
        sites, by_file, anywhere = [], {}, {}
        for rel, _, tree in self.files:
            for n in ast.walk(tree):
                if isinstance(n, ast.ClassDef):
                    sites.append((rel, n))
                    by_file.setdefault((rel, n.name), []).append(n)
                    anywhere.setdefault(n.name, (rel, n))

        def lookup(name, rel, line):
            here = by_file.get((rel, name))
            if here:
                above = [d for d in here if d.lineno < line]
                return rel, (above[-1] if above else here[0])
            return anywhere.get(name)

        def category(name, rel, line, seen=()):
            """(category, depth): the nearest Manim ancestor's category; depth 1 is a direct subclass."""
            if name in CLASS_CAT:
                return CLASS_CAT[name], 0, name
            found = lookup(name, rel, line)
            if found is None or id(found[1]) in seen:
                return None
            for b in found[1].bases:
                bn = b.id if isinstance(b, ast.Name) else b.attr if isinstance(b, ast.Attribute) else None
                r = category(bn, found[0], found[1].lineno, seen + (id(found[1]),)) if bn else None
                if r:
                    return r[0], r[1] + 1, r[2]
            return None

        constructed = Counter()
        for _, _, tree in self.files:
            for n in ast.walk(tree):
                if isinstance(n, ast.Call) and called(n) in anywhere:
                    constructed[called(n)] += 1
        out = []
        for rel, n in sites:
            name = n.name
            cat = category(name, rel, n.end_lineno + 1)
            methods = [m for m in n.body if isinstance(m, (ast.FunctionDef, ast.AsyncFunctionDef))]
            own = [m.name for m in methods if not m.name.startswith("__")]
            out.append({
                "file": rel, "line": n.lineno, "name": name,
                # one definition pasted into several files of a video is one class written once
                "body": hashlib.sha1(ast.dump(n).encode()).hexdigest()[:16],
                "category": cat[0] if cat else None, "depth": cat[1] if cat else None,
                "manim_base": cat[2] if cat else None,
                "init": any(m.name == "__init__" for m in methods),
                "methods": len(own),
                "overrides": sorted(m for m in own if m in METHODS or m in census.HOOKS),
                "dt_methods": sum(1 for m in methods if step_parameter(m) is not None),
                "adds_updater": has(n, lambda x: isinstance(x, ast.Attribute) and x.attr == "add_updater"),
                "state_attrs": len({t.attr for m in methods for s in ast.walk(m)
                                    if isinstance(s, (ast.Assign, ast.AugAssign, ast.AnnAssign))
                                    for t in (s.targets if isinstance(s, ast.Assign) else [s.target])
                                    if isinstance(t, ast.Attribute) and isinstance(t.value, ast.Name)
                                    and t.value.id == "self"}),
                "constructed": constructed[name],
                "construct": any(m.name == "construct" for m in methods),
                "node": n,
            })
        return out

    # ---------------------------------------------------------------- updaters
    def updaters(self, classes):
        out = []
        # `self.add_updater(f)` in a scene attaches a scene updater: f is called with the step alone.
        in_scene = {id(x) for c in classes if c["category"] == "scene" for x in ast.walk(c["node"])}
        # Functions by name across the video's files: where a step is handed to one, it is
        # looked up in its own file first and then in the video's other modules.
        everywhere = {}
        for _, _, tree in self.files:
            for n in ast.walk(tree):
                if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)):
                    everywhere.setdefault(n.name, []).append(n)
        for rel, _, tree in self.files:
            fdefs = {}
            for n in ast.walk(tree):
                if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)):
                    fdefs.setdefault(n.name, []).append(n)
            wide = {**everywhere, **fdefs}
            for n in ast.walk(tree):
                if not isinstance(n, ast.Call) or called(n) not in UPDATER_SINKS:
                    continue
                sink = called(n)
                i = UPDATER_SINKS[sink]
                arg = n.args[i] if len(n.args) > i else next(
                    (k.value for k in n.keywords if k.arg in ("update_function", "func")), None)
                if arg is None:
                    continue
                fn, form = None, "other"
                if isinstance(arg, ast.Lambda):
                    fn, form = arg, "lambda"
                elif isinstance(arg, ast.Name) and arg.id in fdefs:
                    fn, form = min(fdefs[arg.id], key=lambda d: abs(d.lineno - n.lineno)), "def"
                elif isinstance(arg, ast.Attribute) and arg.attr in fdefs:
                    fn, form = fdefs[arg.attr][0], "method"
                elif isinstance(arg, ast.Call) and called(arg) in fdefs:
                    # a factory: the function it returns, when it is written inside it
                    fac = fdefs[called(arg)][0]
                    inner = [x for x in ast.walk(fac) if isinstance(x, (ast.FunctionDef, ast.Lambda)) and x is not fac]
                    fn, form = (inner[0] if inner else None), "factory"
                elif isinstance(arg, ast.Call):
                    form = "call"
                of_scene = (sink == "add_updater" and id(n) in in_scene and isinstance(n.func, ast.Attribute)
                            and isinstance(n.func.value, ast.Name) and n.func.value.id == "self")
                dt = step_parameter(fn, of_scene) if fn is not None and sink == "add_updater" else None
                rec = {"file": rel, "line": n.lineno, "sink": sink, "form": form, "of_scene": of_scene,
                       **(self.function_features(fn, dt) if fn is not None else {"resolved": False})}
                if fn is not None and rec["uses_dt"]:
                    rec["moved_reads"] = moved_reads(tree, n, fn, fdefs, wide, dt)
                    rec["step"] = sorted(step_obstacles(fn, wide))
                out.append(rec)
        return out

    @staticmethod
    def function_features(fn, dt):
        params = [a.arg for a in fn.args.posonlyargs + fn.args.args + fn.args.kwonlyargs if a.arg not in ("self", "cls")]
        body = fn.body if isinstance(fn.body, list) else [fn.body]
        mod = ast.Module(body=[ast.Expr(b) if isinstance(b, ast.expr) else b for b in body], type_ignores=[])
        f = {"resolved": True, "params": len(params), "nodes": sum(1 for _ in ast.walk(mod)),
             "statements": sum(1 for x in ast.walk(mod) if isinstance(x, ast.stmt))}
        f["takes_dt"] = dt is not None
        uses = [x for x in ast.walk(mod) if isinstance(x, ast.Name) and x.id == dt] if dt else []
        f["uses_dt"] = bool(uses)
        f["dt_kinds"] = sorted(dt_kinds(mod, dt)) if uses else []
        f["dt_methods"] = sorted(dt_methods(mod, dt)) if uses else []
        # What else stands between the function and a traced expression.
        f["reads_tracker"] = reads_value(mod)
        f["branch"] = has(mod, lambda x: isinstance(x, (ast.If, ast.IfExp, ast.While, ast.Match)))
        f["branch_on_value"] = any(
            reads_value(x.test) for x in ast.walk(mod) if isinstance(x, (ast.If, ast.IfExp, ast.While)))
        f["loop"] = has(mod, lambda x: isinstance(x, (ast.For, ast.While, ast.ListComp, ast.GeneratorExp,
                                                      ast.SetComp, ast.DictComp)))
        f["count_from_value"] = any(  # range(int(tracker.get_value())): how many objects depends on a value
            isinstance(x, ast.Call) and called(x) == "range" and reads_value(x) for x in ast.walk(mod))
        f["concrete_of_value"] = sorted({called(x) for x in ast.walk(mod)
                                        if isinstance(x, ast.Call) and called(x) in CONCRETE and reads_value(x)})
        f["index_by_value"] = any(isinstance(x, ast.Subscript) and reads_value(x.slice) for x in ast.walk(mod))
        f["fstring_of_value"] = any(isinstance(x, ast.JoinedStr) and reads_value(x) for x in ast.walk(mod))
        f["random"] = has(mod, lambda x: isinstance(x, ast.Attribute) and x.attr in ("random", "uniform", "normal",
                                                                                   "randint", "choice", "rand",
                                                                                   "randn", "gauss"))
        stores = [t for x in ast.walk(mod) if isinstance(x, (ast.Assign, ast.AugAssign))
                  for t in (x.targets if isinstance(x, ast.Assign) else [x.target])]
        f["state_write"] = (any(isinstance(t, (ast.Attribute, ast.Subscript)) for t in stores)
                            or has(mod, lambda x: isinstance(x, (ast.Nonlocal, ast.Global))))
        f["appends"] = has(mod, lambda x: isinstance(x, ast.Call) and called(x) in ("append", "extend", "pop",
                                                                                    "insert"))
        f["scene_time"] = has(mod, lambda x: isinstance(x, ast.Attribute) and x.attr == "time"
                              and isinstance(x.value, (ast.Name, ast.Attribute)))
        f["own_calls"] = sum(1 for x in ast.walk(mod) if isinstance(x, ast.Call) and own_call(x))
        f["manim_classes"] = sorted({called(x) for x in ast.walk(mod)
                                     if isinstance(x, ast.Call) and called(x) in CLASS_CAT})
        f["gate_on_value"] = any(  # which objects exist depends on a value
            isinstance(x, ast.If) and reads_value(x.test) and any(
                isinstance(y, ast.Return) or (isinstance(y, ast.Call) and (
                    called(y) in CLASS_CAT or called(y) in ("add", "remove")))
                for b in x.body + x.orelse for y in ast.walk(b))
            or isinstance(x, ast.IfExp) and reads_value(x.test) and any(
                isinstance(y, ast.Call) and called(y) in CLASS_CAT for b in (x.body, x.orelse) for y in ast.walk(b))
            for x in ast.walk(mod))
        valued = [x for x in ast.walk(mod) if isinstance(x, ast.Call)
                  and any(reads_value(a) for a in list(x.args) + [k.value for k in x.keywords])]
        f["math_of_value"] = sorted({x.func.attr for x in valued if isinstance(x.func, ast.Attribute)
                                    and isinstance(x.func.value, ast.Name) and x.func.value.id == "math"})
        f["numpy_of_value"] = sorted({x.func.attr for x in valued if isinstance(x.func, ast.Attribute)
                                     and isinstance(x.func.value, ast.Name) and x.func.value.id in ("np", "numpy")})
        f["manim_of_value"] = sorted({called(x) for x in valued if called(x) in CLASS_CAT or (
            called(x) in METHODS and isinstance(x.func, ast.Attribute))})
        f["becomes"] = has(mod, lambda x: isinstance(x, ast.Attribute) and x.attr == "become")
        f["edits_points"] = has(mod, lambda x: isinstance(x, ast.Attribute) and x.attr in (
            "points", "set_points", "set_points_as_corners", "set_points_smoothly", "add_points_as_corners",
            "add_line_to", "start_new_path", "clear_points", "append_points"))
        f["edits_family"] = has(mod, lambda x: isinstance(x, ast.Attribute) and x.attr in ("submobjects",)) or any(
            isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute) and x.func.attr in ("add", "remove")
            for x in ast.walk(mod))
        return f

    # ---------------------------------------------------------------- rate functions
    def rates(self):
        out = Counter()
        for _, _, tree in self.files:
            ldefs = {n.name: n for n in ast.walk(tree) if isinstance(n, ast.FunctionDef)}
            for n in ast.walk(tree):
                if not isinstance(n, ast.Call):
                    continue
                for k in n.keywords:
                    if k.arg != "rate_func":
                        continue
                    v = k.value
                    name = v.id if isinstance(v, ast.Name) else v.attr if isinstance(v, ast.Attribute) else None
                    if name in RATES:
                        out["release"] += 1
                        continue
                    fn = v if isinstance(v, ast.Lambda) else ldefs.get(name)
                    if isinstance(v, ast.Call):
                        inner = called(v)
                        out["call:release" if inner in RATES or inner in TOP else "call:own"] += 1
                    elif fn is None:
                        out["unresolved"] += 1
                    else:
                        body = fn.body if isinstance(fn.body, list) else [fn.body]
                        mod = ast.Module(body=[ast.Expr(b) if isinstance(b, ast.expr) else b for b in body],
                                         type_ignores=[])
                        branch = has(mod, lambda x: isinstance(x, (ast.If, ast.IfExp, ast.Compare, ast.BoolOp)))
                        out["own:branch" if branch else "own:arithmetic"] += 1
        return dict(out)

    # ---------------------------------------------------------------- scenes
    def scenes(self, classes):
        out = []
        ordered = sorted((c for c in classes if c["category"] == "scene" and c["construct"]),
                         key=lambda c: (c["file"], c["line"]))
        for ordinal, c in enumerate(ordered):
            n = c["node"]
            plays, waits = [], []
            for x in ast.walk(n):
                if not (isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute)
                        and isinstance(x.func.value, ast.Name) and x.func.value.id == "self"):
                    continue
                if x.func.attr == "play":
                    rt = next((k.value for k in x.keywords if k.arg == "run_time"), None)
                    v = literal(rt) if rt is not None else play_duration(x)
                    whole = v is not None and whole_frames(v)
                    animated = sorted({a.attr for a in ast.walk(x) if isinstance(a, ast.Attribute)
                                       and a.attr in PLACEMENT and has(a.value, lambda y: isinstance(
                                           y, ast.Attribute) and y.attr == "animate")})
                    movers = sorted({called(a) for a in ast.walk(x) if isinstance(a, ast.Call)
                                     and called(a) in MOVERS})
                    plays.append({"line": x.lineno, "run_time": v, "whole": whole,
                                  "animated": animated, "movers": movers,
                                  "rate": sorted({a.id if isinstance(a, ast.Name) else a.attr
                                                  for k in ast.walk(x) if isinstance(k, ast.keyword)
                                                  and k.arg == "rate_func" for a in [k.value]
                                                  if isinstance(a, (ast.Name, ast.Attribute))
                                                  and (a.id if isinstance(a, ast.Name) else a.attr) in RATES})})
                elif x.func.attr == "wait":
                    v = 1.0 if not x.args and not x.keywords else literal(x.args[0]) if x.args else literal(
                        next((k.value for k in x.keywords if k.arg == "duration"), ast.Constant(1.0)))
                    waits.append({"line": x.lineno, "duration": v, "whole": v is not None and whole_frames(v)})
            shapes = Counter(called(x) for x in ast.walk(n) if isinstance(x, ast.Call) and called(x) in SHAPES)
            out.append({
                "ordinal": ordinal, "file": c["file"], "line": c["line"], "name": c["name"], "body": c["body"],
                "manim_base": c["manim_base"], "depth": c["depth"],
                "plays": plays, "waits": waits, "shapes": dict(shapes),
                "placement": dict(Counter(x.attr for x in ast.walk(n)
                                          if isinstance(x, ast.Attribute) and x.attr in PLACEMENT)),
                "typeset": sum(1 for x in ast.walk(n) if isinstance(x, ast.Call) and called(x) in (
                    "MathTex", "Tex", "Text", "Paragraph", "MarkupText", "DecimalNumber", "Integer", "Title",
                    "BulletedList", "Variable", "Code", "Table", "MathTable", "Matrix")),
                "updaters": sum(1 for x in ast.walk(n) if isinstance(x, ast.Call) and called(x) in UPDATER_SINKS),
                "own_calls": sum(1 for x in ast.walk(n) if isinstance(x, ast.Call) and own_call(x)),
                "loops": sum(1 for x in ast.walk(n) if isinstance(x, (ast.For, ast.While))),
                "nodes": sum(1 for _ in ast.walk(n)),
            })
        return out

    # ---------------------------------------------------------------- scene-level idioms
    def idioms(self):
        c = Counter()
        for _, _, tree in self.files:
            for x in ast.walk(tree):
                if isinstance(x, ast.Attribute) and isinstance(x.value, ast.Name) and x.value.id == "self":
                    if x.attr in ("mobjects", "time", "renderer", "camera", "foreground_mobjects"):
                        c["self." + x.attr] += 1
                if isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute):
                    a = x.func.attr
                    if a in ("play", "wait") and isinstance(x.func.value, ast.Name) and x.func.value.id == "self":
                        key = "run_time" if a == "play" else None
                        rt = next((k.value for k in x.keywords if k.arg == key), None) if key else (
                            x.args[0] if x.args else next((k.value for k in x.keywords if k.arg == "duration"), None))
                        v = 1.0 if rt is None else literal(rt)
                        c[f"{a}:" + ("default" if rt is None else "computed" if v is None
                                     else "whole" if whole_frames(v) else "fractional")] += 1
                        if a == "wait" and any(k.arg == "stop_condition" for k in x.keywords):
                            c["wait:stop_condition"] += 1
                    if a in ("wait_until", "add_sound", "next_section", "add_subcaption", "bring_to_front",
                             "bring_to_back", "add_foreground_mobject", "add_foreground_mobjects",
                             "remove_updater", "clear_updaters", "suspend_updating", "resume_updating",
                             "set_z_index", "interactive_embed", "update_self"):
                        c[a] += 1
                    if a == "clear" and isinstance(x.func.value, ast.Name) and x.func.value.id == "self":
                        c["self.clear"] += 1
                    if a == "update" and len(x.args) == 1 and literal(x.args[0]) is not None:
                        c["update(literal dt)"] += 1
        return dict(c)

    # ---------------------------------------------------------------- the design session's counts
    def design(self, classes):
        import unicodedata
        scene_spans = [(c["file"], c["node"].lineno, c["node"].end_lineno) for c in classes
                       if c["category"] == "scene" and c["construct"]]

        def scene_of(rel, line):
            return next(((f, a) for f, a, b in scene_spans if f == rel and a <= line <= b), None)

        per_file = []
        for rel, _, tree in self.files:
            paint = Counter()
            paint_scenes = {"succession": set(), "reintroduced": set(), "reintroduced_possible": set()}
            tex = Counter()
            tex_scenes = {"template": set(), "command": set()}
            packages, environments, commands = Counter(), Counter(), Counter()
            text = Counter()
            text_scenes = set()
            # ---- paint order: a Succession inside a group or a play of several
            for outer in ast.walk(tree):
                if not isinstance(outer, ast.Call):
                    continue
                is_play = (isinstance(outer.func, ast.Attribute) and outer.func.attr == "play"
                           and isinstance(outer.func.value, ast.Name) and outer.func.value.id == "self")
                if not (is_play or called(outer) in GROUPS):
                    continue
                members = list(outer.args)
                if len(members) < 2 and not any(isinstance(m, ast.Starred) for m in members):
                    continue
                for m in members:
                    if not (isinstance(m, ast.Call) and called(m) == "Succession"):
                        continue
                    paint["succession_nested"] += 1
                    literal_members = all(isinstance(a, ast.Call) for a in m.args)
                    later = [a for a in m.args[1:] if isinstance(a, ast.Call)]
                    inner = any(has(a, lambda x: isinstance(x, ast.Call) and called(x) in INTRODUCERS) for a in later)
                    others = [o for o in members if o is not m]
                    other = any(has(o, lambda x: isinstance(x, ast.Call) and called(x) in INTRODUCERS) for o in others)
                    opaque = (not literal_members) or any(not isinstance(o, ast.Call) for o in others)
                    if inner and other:
                        paint["succession_sure"] += 1
                        paint_scenes["succession"].add(scene_of(rel, m.lineno))
                    elif opaque and (inner or not literal_members) and (other or any(
                            not isinstance(o, ast.Call) for o in others)):
                        paint["succession_possible"] += 1
            paint["succession_total"] += sum(1 for x in ast.walk(tree) if isinstance(x, ast.Call)
                                             and called(x) == "Succession")
            # ---- paint order: removed, then introduced again, in one function
            for fn in ast.walk(tree):
                if not isinstance(fn, (ast.FunctionDef, ast.AsyncFunctionDef)):
                    continue
                removed, introduced, rebound = {}, {}, {}
                loops = [(x.lineno, x.end_lineno) for x in ast.walk(fn) if isinstance(x, (ast.For, ast.While))]

                def subjects(call):
                    out = []
                    for a in call.args:
                        for y in ([a.value] if isinstance(a, ast.Starred) else a.elts
                                  if isinstance(a, (ast.List, ast.Tuple)) else a.args
                                  if isinstance(a, ast.Call) and called(a) in ("VGroup", "Group") else [a]):
                            p = path(y.value if isinstance(y, ast.Starred) else y)
                            if p:
                                out.append(p)
                    return out

                for x in ast.walk(fn):
                    if isinstance(x, ast.Call):
                        name = called(x)
                        scene_call = isinstance(x.func, ast.Attribute) and isinstance(x.func.value, ast.Name) \
                            and x.func.value.id == "self"
                        if name in REMOVERS or (scene_call and name == "remove"):
                            for p in subjects(x):
                                removed.setdefault(p, []).append(x.lineno)
                        elif name in INTRODUCERS or (scene_call and name in ("add", "add_foreground_mobject",
                                                                             "add_foreground_mobjects")):
                            for p in subjects(x):
                                introduced.setdefault(p, []).append(x.lineno)
                    elif isinstance(x, ast.Name) and isinstance(x.ctx, ast.Store):
                        rebound.setdefault(x.id, []).append(x.lineno)
                for p, outs in removed.items():
                    ins = introduced.get(p, [])
                    sure = any(a < b and not any(a < r <= b for r in rebound.get(p.split(".")[0], []))
                               for a in outs for b in ins)
                    loop = any(lo <= a <= hi and lo <= b <= hi for a in outs for b in ins for lo, hi in loops)
                    again = any(a < b for a in outs for b in ins)
                    if sure:
                        paint["reintroduced_sure"] += 1
                        paint_scenes["reintroduced"].add(scene_of(rel, fn.lineno) or (rel, fn.lineno))
                    elif loop or again:
                        paint["reintroduced_possible"] += 1
                        paint_scenes["reintroduced_possible"].add(scene_of(rel, fn.lineno) or (rel, fn.lineno))
            # ---- custom TeX and styled text
            for x in ast.walk(tree):
                if isinstance(x, ast.Call):
                    name = called(x)
                    if any(k.arg == "tex_template" for k in x.keywords):
                        tex["tex_template keyword"] += 1
                        tex_scenes["template"].add(scene_of(rel, x.lineno))
                    if name == "TexTemplate":
                        tex["TexTemplate()"] += 1
                    if name in ("add_to_preamble", "add_to_document"):
                        tex[name] += 1
                    if name in TEXT_CLASSES:
                        styled = [k.arg for k in x.keywords if k.arg in ("weight", "slant", "t2w", "t2s")
                                  and not (isinstance(k.value, ast.Name) and k.value.id == "NORMAL")]
                        markup = name == "MarkupText"
                        if not styled and not markup:
                            continue
                        arg = x.args[0] if x.args else next((k.value for k in x.keywords if k.arg == "text"), None)
                        parts = [arg.value] if isinstance(arg, ast.Constant) and isinstance(arg.value, str) else [
                            v.value for v in arg.values if isinstance(v, ast.Constant) and isinstance(v.value, str)
                        ] if isinstance(arg, ast.JoinedStr) else None
                        if markup and not styled:
                            if parts is None or not re.search(r"<(b|i|span)\b", "".join(parts)):
                                continue
                        text["styled calls"] += 1
                        if parts is None:
                            text["string not literal"] += 1
                            continue
                        chars = {ch for part in parts for ch in part if ord(ch) > 127}
                        if not chars:
                            continue
                        text["with non-ASCII"] += 1
                        text_scenes.add(scene_of(rel, x.lineno))
                        kinds = set()
                        for ch in chars:
                            cat, nm = unicodedata.category(ch), unicodedata.name(ch, "")
                            kinds.add("arrow" if 0x2190 <= ord(ch) <= 0x21FF or "ARROW" in nm
                                      else "math symbol" if cat == "Sm"
                                      else "greek" if "GREEK" in nm
                                      else "superscript, subscript or fraction" if cat == "No" or "SUPERSCRIPT" in nm
                                      or "SUBSCRIPT" in nm
                                      else "other symbol" if cat.startswith("S")
                                      else "punctuation" if cat.startswith("P")
                                      else "latin letter" if "LATIN" in nm
                                      else "letter of another script" if cat.startswith("L")
                                      else "other")
                        for kind in kinds:
                            text["holds: " + kind] += 1
                        if kinds & {"arrow", "math symbol", "greek", "superscript, subscript or fraction",
                                    "other symbol"}:
                            text["with a symbol"] += 1
                elif isinstance(x, (ast.Assign, ast.AugAssign)):
                    for t in (x.targets if isinstance(x, ast.Assign) else [x.target]):
                        if (isinstance(t, ast.Attribute) and t.attr == "tex_template") or (
                                isinstance(t, ast.Subscript) and isinstance(t.slice, ast.Constant)
                                and t.slice.value == "tex_template"):
                            tex["tex_template assigned"] += 1
                            tex_scenes["template"].add(scene_of(rel, x.lineno))
                elif isinstance(x, ast.Constant) and isinstance(x.value, str) and "\\" in x.value:
                    for pk in re.findall(r"\\usepackage(?:\[[^\]]*\])?\{([A-Za-z0-9,\- ]+)\}", x.value):
                        for one in pk.split(","):
                            packages[one.strip()] += 1
                    for env in re.findall(r"\\begin\{([A-Za-z]+\*?)\}", x.value):
                        environments[env if env in AMS_ENVIRONMENTS else "(other)"] += 1
                    for pkg, pats in TEX_COMMANDS.items():
                        n = sum(len(p.findall(x.value)) for p in pats)
                        if n:
                            commands[pkg] += n
                            tex_scenes["command"].add(scene_of(rel, x.lineno))
            known = {"amsmath", "amssymb", "babel", "tikz", "chemfig", "mhchem", "siunitx", "cancel", "physics", "xcolor",
                     "color", "mathrsfs", "bm", "dsfont", "bbm", "mathtools", "graphicx", "ulem", "soul", "booktabs",
                     "multirow", "gensymb", "textcomp", "pifont", "fontawesome", "fontawesome5", "enumitem", "CJK",
                     "CJKutf8", "ctex", "kotex", "xeCJK", "fontspec", "inputenc", "fontenc", "amsthm", "amsfonts",
                     "geometry", "hyperref", "tcolorbox", "pgfplots", "circuitikz", "tikz-cd", "esint", "upgreek",
                     "wasysym", "stmaryrd", "calligra", "setspace", "ragged2e", "microtype", "relsize", "tipa",
                     "lmodern", "mathpazo", "newtxmath", "newtxtext", "unicode-math", "array", "empheq", "nicefrac",
                     "xfrac", "units", "accents", "mathdots", "bbold", "eucal", "euler", "isomath", "braket"}
            per_file.append({"file": rel, "paint": dict(paint), "paint_scenes": {k: len(v - {None}) for k, v in paint_scenes.items()},
                    "tex": dict(tex), "tex_scenes": {k: len(v - {None}) for k, v in tex_scenes.items()},
                    "tex_packages": {(k if k in known else "(other)"): v for k, v in packages.items()},
                    "tex_environments": dict(environments), "tex_commands": dict(commands),
                    "text": dict(text), "text_scenes": len(text_scenes - {None})})
        return per_file

    def record(self) -> dict:
        tally = census.Tally()
        for _, _, tree in self.files:
            tally.add(tree)
        classes = self.classes()
        scenes = self.scenes(classes)
        design = self.design(classes)
        updaters = self.updaters(classes)
        for c in classes:
            del c["node"]
        d = tally.dump()
        return {"id": self.id, "files": [{"path": r, "sha1": h} for r, h, _ in self.files],
                "use": {f: {k: v[0] for k, v in d[f].items()} for f in ("names", "methods", "animate", "bases",
                                                                         "hooks", "camera", "config")},
                "classes": classes, "updaters": updaters, "rates": self.rates(), "scenes": scenes,
                "idioms": self.idioms(), "design": design}


def own_call(x: ast.Call) -> bool:
    """A call to something the release does not define and Python does not build in."""
    name = called(x)
    if name is None or name in TOP or name in CLASS_CAT or name in METHODS or name in RATES:
        return False
    if isinstance(x.func, ast.Name):
        return name not in dir(__builtins__) and name not in __builtins__.__dict__
    root = x.func
    while isinstance(root, ast.Attribute):
        root = root.value
    return isinstance(root, ast.Name) and root.id == "self"


def dt_kinds(mod, dt) -> set[str]:
    """How a function that receives a time step uses it (C3 AD13's kinds, read from syntax).

    rate          it is an argument of a method the release defines, scaled by constants only:
                  a closed form of elapsed time (`increment_value(dt)`, `rotate(0.5 * dt)`)
    rate_of_value the same, scaled by a tracker's value: an integral of another value
    rate_of_state the same, scaled by something else the function reads
    accumulate    it is added into an attribute, a subscript or an outer variable: stepped state
    delegate      it is handed to a function or method the release does not define
    branch        the function also branches (a state machine when combined with the above)
    local         none of these: arithmetic into a local value
    """
    kinds = set()
    is_dt = lambda x: isinstance(x, ast.Name) and x.id == dt
    for x in ast.walk(mod):
        if isinstance(x, ast.Call) and any(has(a, is_dt) for a in list(x.args) + [k.value for k in x.keywords]):
            name = called(x)
            if name in METHODS and isinstance(x.func, ast.Attribute):
                # `t.set_value(t.get_value() + dt)` reads the value it advances: that read is
                # the current value, not another one, and neither is the receiver's own name.
                own = ast.dump(x.func.value)
                skip = {id(z) for y in ast.walk(x) if isinstance(y, (ast.Attribute, ast.Name))
                        and ast.dump(y) == own for z in ast.walk(y)}
                args = [a for a in list(x.args) + [k.value for k in x.keywords] if has(a, is_dt)]
                others = [y for a in args for y in ast.walk(a)
                          if isinstance(y, (ast.Name, ast.Attribute)) and not is_dt(y) and id(y) not in skip]
                if any(isinstance(y, ast.Attribute) and y.attr == "get_value"
                       and ast.dump(y.value) != own for y in others):
                    kinds.add("rate_of_value")
                elif any((isinstance(y, ast.Attribute) and y.attr != "get_value")
                         or (isinstance(y, ast.Name) and y.id not in TOP and y.id not in ("np", "math"))
                         for y in others):
                    kinds.add("rate_of_state")
                else:
                    kinds.add("rate")
            elif name not in dir(__builtins__) and name not in ("sin", "cos", "exp", "sqrt", "array", "min", "max",
                                                               "clip", "abs", "float", "int"):
                kinds.add("delegate")
        elif isinstance(x, (ast.AugAssign, ast.Assign)) and has(x.value, is_dt):
            targets = x.targets if isinstance(x, ast.Assign) else [x.target]
            if any(isinstance(t, (ast.Attribute, ast.Subscript)) for t in targets):
                kinds.add("accumulate")
    if has(mod, lambda x: isinstance(x, (ast.Nonlocal, ast.Global))):
        kinds.add("accumulate")
    if has(mod, lambda x: isinstance(x, (ast.If, ast.IfExp, ast.While))):
        kinds.add("branch")
    return kinds or {"local"}


def path(node) -> str | None:
    """`a`, `a.b`, `self.a.b` for a name or an attribute chain rooted at a name; else None."""
    parts = []
    while isinstance(node, ast.Attribute):
        parts.append(node.attr)
        node = node.value
    if isinstance(node, ast.Name):
        return ".".join([node.id] + parts[::-1])
    return None


def updater_functions(tree, fdefs):
    """(call, function, receiver path) for every `add_updater` whose function the file has."""
    for n in ast.walk(tree):
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == "add_updater" and n.args:
            a = n.args[0]
            fn = a if isinstance(a, ast.Lambda) else fdefs[a.id][0] if isinstance(a, ast.Name) and a.id in fdefs \
                else fdefs[a.attr][0] if isinstance(a, ast.Attribute) and a.attr in fdefs else None
            yield n, fn, path(n.func.value)


def moved_in(scope, skip, tree, fdefs, after=0, before=10 ** 9):
    """Paths the code in `scope` moves between two lines, by how: `animate` (a `.animate`
    on it), `animation` (an argument of an animation class), `updater` (it has an updater
    of its own, or another updater sets its value), `set` (a `set_value` on it outside any
    updater). `skip` is the updater call being judged."""
    out = {}

    def note(p, how, line):
        if p and after < line < before:
            out.setdefault(p, set()).add(how)

    inside, here = set(), {id(x) for x in ast.walk(scope)}
    for call, fn, recv in updater_functions(tree, fdefs):
        if fn is not None:
            inside.update(id(x) for x in ast.walk(fn))
        if call is skip or id(call) not in here:
            continue  # an attachment in another function says nothing of this scope's names
        note(recv, "updater", call.lineno)
        if fn is not None:
            own = {a.arg for a in fn.args.posonlyargs + fn.args.args + fn.args.kwonlyargs}
            for x in ast.walk(fn):
                if isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute) and x.func.attr in (
                        "set_value", "increment_value"):
                    p = path(x.func.value)
                    note(recv if p and p.split(".")[0] in own else p, "updater", call.lineno)
    for x in ast.walk(scope):
        if isinstance(x, ast.Attribute) and x.attr == "animate":
            note(path(x.value), "animate", x.lineno)
        elif isinstance(x, ast.Call) and CLASS_CAT.get(called(x)) == "animation":
            for a in x.args:
                for y in ([a.value] if isinstance(a, ast.Starred) else a.elts if isinstance(a, (ast.List, ast.Tuple))
                          else a.args if isinstance(a, ast.Call) and called(a) in ("VGroup", "Group") else [a]):
                    note(path(y.value if isinstance(y, ast.Starred) else y), "animation", x.lineno)
        elif (isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute) and id(x) not in inside
              and x.func.attr in ("set_value", "increment_value")):
            note(path(x.func.value), "set", x.lineno)
    return out


def free_reads(fn, also_self=False):
    """(tracker paths, other paths) a function reads from outside itself."""
    own = {a.arg for a in fn.args.args + fn.args.kwonlyargs} - ({"self"} if also_self else set())
    own |= {x.id for x in ast.walk(fn) if isinstance(x, ast.Name) and isinstance(x.ctx, ast.Store)}
    trackers, others = set(), set()
    for x in ast.walk(fn):
        if isinstance(x, ast.Attribute) and x.attr == "get_value":
            p = path(x.value)
            if p and p.split(".")[0] not in own:
                trackers.add(p)
        elif isinstance(x, (ast.Name, ast.Attribute)) and isinstance(getattr(x, "ctx", None), ast.Load):
            p = path(x)
            if p is None:
                continue
            root = p.split(".")[0]
            if root in own or root in TOP or root in CLASS_CAT or root in RATES or root in ("np", "numpy", "math") \
                    or root in __builtins__.__dict__:
                continue
            others.add(".".join(p.split(".")[:2]) if root == "self" else root)
    return trackers, others - {t.split(".")[0] if not t.startswith("self.") else ".".join(t.split(".")[:2])
                               for t in trackers}


def moved_reads(tree, call, fn, fdefs, wide, dt) -> dict:
    """Whether a time-step updater reads something the same scene also moves (C3 AD13:
    a stepped bake cannot read what the timeline moves). Read from syntax, in one file.

    lower   it reads, by the same name, a tracker or object that the function attaching
            it also moves on a later line, before the updater is cleared: direct evidence.
    upper   it cannot be excluded: something it reads, or something a function of the
            video that it hands the step to reads, is moved somewhere in the file (matched
            by path or by last name), or it hands the step to a function the video lacks.
    """
    recv = path(call.func.value) if isinstance(call.func, ast.Attribute) else None
    trackers, others = free_reads(fn)
    if recv:
        trackers.discard(recv)
        others.discard(recv)
    enclosing = None
    for f in ast.walk(tree):
        if isinstance(f, (ast.FunctionDef, ast.AsyncFunctionDef)) and f is not fn \
                and any(x is call for x in ast.walk(f)):
            if enclosing is None or f.lineno > enclosing.lineno:
                enclosing = f
    cleared = min((x.lineno for x in ast.walk(enclosing or tree)
                   if isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute)
                   and x.func.attr in ("clear_updaters", "remove_updater") and x.lineno > call.lineno
                   and recv and path(x.func.value) == recv), default=10 ** 9)
    # The pinned release hands an updater a zero step on the first frame of every play and
    # wait, so a time step is lost at each one the updater stays attached across.
    crossed = sum(1 for x in ast.walk(enclosing) if isinstance(x, ast.Call) and isinstance(x.func, ast.Attribute)
                  and x.func.attr in ("play", "wait") and isinstance(x.func.value, ast.Name)
                  and x.func.value.id == "self" and call.lineno < x.lineno < cleared) if enclosing else 0
    near = moved_in(enclosing, call, tree, fdefs, after=call.lineno, before=cleared) if enclosing else {}
    far = moved_in(tree, call, tree, fdefs)
    last = {}
    for p, how in far.items():
        last.setdefault(p.split(".")[-1], set()).update(how)
    # what the functions it hands the step to read, where the file has them
    handed, handed_trackers, missing = set(), 0, False
    for x in ast.walk(fn):
        if isinstance(x, ast.Call) and own_call_any(x) and any(
                isinstance(y, ast.Name) and y.id == dt for a in list(x.args) + [k.value for k in x.keywords]
                for y in ast.walk(a)):
            name = called(x)
            if name in wide:
                t2, o2 = free_reads(wide[name][0], also_self=True)
                handed |= t2 | o2
                handed_trackers += len(t2)
            else:
                missing = True
    low_t = sorted(h for t in trackers for h in near.get(t, ()))
    low_o = sorted(h for o in others for h in near.get(o, ()))
    # A tracker the handed-to function reads through its own object cannot be matched to a
    # name of the scene: it counts whenever the file moves any tracker at all.
    moves_a_tracker = any(h & {"updater", "set"} for h in far.values()) or any(
        isinstance(x, ast.Attribute) and x.attr in ("set_value", "increment_value")
        and has(x.value, lambda y: isinstance(y, ast.Attribute) and y.attr == "animate") for x in ast.walk(tree))
    up = any(p in far or p.split(".")[-1] in last for p in trackers | others | handed) or missing \
        or (handed_trackers > 0 and moves_a_tracker)
    return {"trackers": len(trackers), "others": len(others), "lower_tracker": low_t, "lower_other": low_o,
            "upper": up, "handed_missing": missing, "handed_reads": len(handed), "plays_crossed": crossed,
            "handed_trackers": handed_trackers}


ARITHMETIC = {"sin", "cos", "tan", "exp", "log", "log10", "log2", "sqrt", "abs", "fabs", "floor", "ceil", "sign",
              "clip", "arctan2", "atan2", "arctan", "arcsin", "arccos", "atan", "asin", "acos", "hypot", "radians",
              "degrees", "deg2rad", "rad2deg", "min", "max", "minimum", "maximum", "float", "int", "round", "pow",
              "power", "array", "dot", "norm", "tanh", "sinh", "cosh", "fmod", "mod", "where", "copysign", "bool"}


def step_obstacles(fn, fdefs, seen=()) -> set[str]:
    """What stands between a step function and a traced expression: empty when the step is
    arithmetic on what it reads, the step and its own state, with at most branches.

    loop        a `for`, a `while` or a comprehension
    container   it appends to or removes from a list, or assigns at a computed index
    random      it draws random numbers
    text        it formats a string
    call        it calls something that is not arithmetic, not the release's, and not a
                function of the video that is itself free of obstacles
    unresolved  it calls a function or method the video does not define
    other       try, with, raise, delete, a nested definition
    """
    out = set()
    for x in ast.walk(fn):
        if x is fn:
            continue
        if isinstance(x, (ast.For, ast.While, ast.ListComp, ast.SetComp, ast.DictComp, ast.GeneratorExp)):
            out.add("loop")
        elif isinstance(x, (ast.Try, ast.With, ast.Raise, ast.Delete, ast.FunctionDef, ast.Lambda, ast.ClassDef)):
            out.add("other")
        elif isinstance(x, ast.JoinedStr):
            out.add("text")
        elif isinstance(x, ast.Subscript) and isinstance(x.ctx, (ast.Store, ast.Del)):
            # `state["t"] += dt` is a cell of the step's own state; `values[i] = ...` is a container
            if not isinstance(x.slice, ast.Constant):
                out.add("container")
        elif isinstance(x, ast.Attribute) and x.attr in ("random", "uniform", "normal", "randint", "choice", "rand",
                                                         "randn", "gauss"):
            out.add("random")
        elif isinstance(x, ast.Call):
            name = called(x)
            if name in ("append", "extend", "pop", "insert", "clear", "sort", "setdefault", "popleft", "appendleft"):
                out.add("container")
            elif name in ARITHMETIC or name in CLASS_CAT or name in RATES or name in TOP \
                    or (name in METHODS and isinstance(x.func, ast.Attribute)):
                continue
            elif name in ("format", "str", "len", "range", "enumerate", "zip", "list", "tuple", "dict", "sorted",
                          "sum", "any", "all", "print", "isinstance", "getattr", "setattr", "hasattr"):
                out.add("text" if name in ("format", "str") else "call")
            elif name in fdefs and name not in seen and len(seen) < 4:
                out |= step_obstacles(fdefs[name][0], fdefs, seen + (name,))
            elif name in fdefs:
                out.add("call")
            else:
                out.add("unresolved")
    return out


def own_call_any(x: ast.Call) -> bool:
    name = called(x)
    return not (name is None or name in TOP or name in CLASS_CAT or name in METHODS or name in RATES
                or name in __builtins__.__dict__
                or (isinstance(x.func, ast.Attribute) and isinstance(x.func.value, ast.Name)
                    and x.func.value.id in ("np", "numpy", "math")))


def dt_methods(mod, dt) -> set[str]:
    is_dt = lambda x: isinstance(x, ast.Name) and x.id == dt
    return {called(x) for x in ast.walk(mod) if isinstance(x, ast.Call) and called(x) in METHODS
            and isinstance(x.func, ast.Attribute)
            and any(has(a, is_dt) for a in list(x.args) + [k.value for k in x.keywords])}


def videos():
    """Each video of the set with its unit files: the census's files, kept per video."""
    root = census.OWNER_ROOT
    names = sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (root / "INDEX.md").read_text(), re.M)))
    for n in names:
        v = Video(n)
        sd = root / n / "source"
        seen = set()
        if sd.is_dir():
            for dp, dns, fns in os.walk(sd, followlinks=True):
                dns.sort()
                if "media" in Path(dp).relative_to(sd).parts:
                    continue
                for fn in sorted(fns):
                    if not fn.endswith(".py") or fn == "scene_checks.py":
                        continue
                    f = Path(dp) / fn
                    real = os.path.realpath(f)
                    # A video's `source` may itself be a link to where its scripts lie. A file
                    # is of the video when it resolves into that directory or into the set; a
                    # link from there to anywhere else is not (the driver's copy omits it too).
                    if real in seen or not ({root.resolve(), sd.resolve()} & set(Path(real).parents)):
                        continue
                    seen.add(real)
                    src = f.read_text(errors="replace")
                    tree = census.parse(src)
                    if tree is not None:
                        v.files.append((str(f.relative_to(sd)), hashlib.sha1(src.encode()).hexdigest(), tree))
        yield v


def main() -> None:
    out = private(sys.argv[1], "features: the per-video record")
    records = [v.record() for v in videos()]
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps({"manim": census.manim.__version__, "fps": FPS, "videos": records}, sort_keys=True))
    print("videos", len(records), "files", sum(len(r["files"]) for r in records),
          "scenes", sum(len(r["scenes"]) for r in records),
          "sha256", hashlib.sha256(out.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
