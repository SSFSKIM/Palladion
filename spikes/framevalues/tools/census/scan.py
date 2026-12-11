#!/usr/bin/env python3
"""Census of per-frame regeneration in the owner's Manim CE scenes, read with `ast` and never run.

    python3 -I scan.py            # writes counts.json beside this file
    python3 -I scan.py --sample K # prints K classified sites per class (for spot checks; to the terminal only)

Unit rules follow C3's census.py (docs/doperpowers/ledgers/p1-c3-coverage/census.py): the videos INDEX.md lists, every
.py under <video>/source except render output and the copied assertion helper, one unit per distinct content. A scene is
a class whose base chain (through the video's own modules) reaches a Manim Scene class; where the video kept its render
output, only the scenes it rendered count. Each scene is walked from `setup` and `construct` through the calls it makes
into the video's own functions, methods and classes (each call site once; a loop's repetitions are not multiplied).

Only counts and Manim's own API names are written: no file name, identifier or string of a script.
"""
from __future__ import annotations

import ast
import hashlib
import json
import os
import re
import statistics
import sys
from collections import Counter, defaultdict
from pathlib import Path

sys.setrecursionlimit(10000)
ROOT = Path(os.environ.get("OWNER_ROOT", os.path.expanduser("~/.local/share/palladion-manim-ref")))
HERE = Path(__file__).resolve().parent
C3_USAGE = Path(os.environ.get(
    "C3_USAGE", str(HERE.parents[3] / "docs/doperpowers/ledgers/p1-c3-coverage/usage.json")))
MANIM_METHODS = set(json.loads(C3_USAGE.read_text())["method_owners"]) if C3_USAGE.exists() else set()

# ------------------------------------------------------------------ Manim vocabulary
SCENE_BASES = {"Scene", "MovingCameraScene", "ThreeDScene", "ZoomedScene", "LinearTransformationScene", "VectorScene",
               "SpecialThreeDScene"}
MOVING_BASES = {"MovingCameraScene", "ZoomedScene"}
THREED_BASES = {"ThreeDScene", "SpecialThreeDScene"}

CURVE_METHODS = {"plot", "plot_parametric_curve", "plot_polar_graph", "get_graph", "plot_implicit_curve",
                 "plot_derivative_graph", "plot_antiderivative_graph", "get_parametric_curve"}
CURVE_CLASSES = {"ParametricFunction", "FunctionGraph", "ImplicitFunction"}
AREA_METHODS = {"get_area"}  # a fill bounded by a curve
RANGE_KWS = {"x_range", "t_range", "theta_range", "x_min", "x_max", "t_min", "t_max", "bounded_graph"}
SURFACE_CLASSES = {"Surface", "ParametricSurface", "OpenGLSurface"}
PLANE_CLASSES = {"NumberPlane", "ComplexPlane", "PolarPlane", "Axes", "ThreeDAxes", "NumberLine"}
GRID_PLANES = {"NumberPlane", "ComplexPlane", "PolarPlane"}
TYPESET_CLASSES = {"MathTex", "Tex", "Text", "MarkupText", "DecimalNumber", "Integer", "Variable", "Paragraph",
                   "SingleStringMathTex", "Title", "BulletedList", "MathTable", "Table", "IntegerTable",
                   "DecimalTable", "Code"}
NUMBER_CLASSES = {"DecimalNumber", "Integer", "Variable"}
DOT_CLASSES = {"Dot", "Dot3D", "SmallDot", "AnnotationDot", "LabeledDot", "Sphere"}
SHAPE_SUBTYPE = {}
for n in ("Line", "Arrow", "Vector", "DoubleArrow", "TangentLine", "Elbow", "Line3D", "Arrow3D", "Cylinder"):
    SHAPE_SUBTYPE[n] = "segment"
for n in ("DashedLine", "DashedVMobject"):
    SHAPE_SUBTYPE[n] = "dashed"
for n in ("Polygon", "Polygram", "RegularPolygon", "RegularPolygram", "Triangle", "Star", "Cutout",
          "ConvexHull", "ArcPolygon", "Prism", "Cube", "Polyhedron"):
    SHAPE_SUBTYPE[n] = "polygon"
for n in ("Rectangle", "Square", "Circle", "Ellipse", "RoundedRectangle", "Annulus", "SurroundingRectangle",
          "BackgroundRectangle", "Underline", "Cross", "Cone", "Torus"):
    SHAPE_SUBTYPE[n] = "box_circle"
for n in ("Arc", "ArcBetweenPoints", "Angle", "RightAngle", "Sector", "AnnularSector", "CurvedArrow",
          "CurvedDoubleArrow", "TangentialArc"):
    SHAPE_SUBTYPE[n] = "arc"
for n in ("Brace", "BraceBetweenPoints", "BraceLabel", "BraceText", "ArcBrace"):
    SHAPE_SUBTYPE[n] = "brace"
for n in ("VMobject", "CubicBezier", "VectorField", "ArrowVectorField", "StreamLines", "ImageMobject",
          "SVGMobject", "Graph", "DiGraph", "BarChart", "Mobject1D", "PMobject", "PointCloudDot"):
    SHAPE_SUBTYPE[n] = "other"
for n in DOT_CLASSES:
    SHAPE_SUBTYPE[n] = "dot"
GROUPS = {"VGroup", "Group", "VDict"}
# constructors whose (first) arguments are other mobjects they follow
MOBJECT_ARG = {"Brace", "BraceLabel", "BraceText", "SurroundingRectangle", "BackgroundRectangle", "Underline", "Cross",
               "Line", "Arrow", "DashedLine", "DoubleArrow", "Angle", "RightAngle", "TangentLine", "DashedVMobject",
               "ArcBrace"}

PLACEMENT = {"move_to", "next_to", "shift", "align_to", "to_edge", "to_corner", "set_x", "set_y", "set_z", "rotate",
             "scale", "set_width", "set_height", "stretch", "stretch_to_fit_width", "stretch_to_fit_height",
             "match_x", "match_y", "match_width", "match_height", "flip", "rotate_about_origin", "set", "center",
             "arrange", "scale_to_fit_width", "scale_to_fit_height", "set_depth", "move_arc_center_to",
             "set_coord", "shift_onto_screen", "surround", "apply_matrix", "restore", "generate_target"}
POINTS = {"set_points_as_corners", "set_points_smoothly", "set_points", "add_points_as_corners",
          "put_start_and_end_on", "pointwise_become_partial", "become", "match_points", "start_new_path",
          "add_line_to", "add_cubic_bezier_curve_to", "add_quadratic_bezier_curve_to", "add_smooth_curve_to",
          "append_points", "set_anchors_and_handles", "apply_function", "apply_complex_function",
          "apply_points_function_about_point", "set_points_by_ends", "interpolate", "clear_points",
          "add_tip", "set_angle", "set_length", "set_start_and_end_attrs"}
STYLE = {"set_color", "set_fill", "set_stroke", "set_opacity", "set_style", "fade", "set_fill_opacity",
         "set_stroke_opacity", "set_z_index", "set_sheen", "set_color_by_gradient", "set_colors_by_radial_gradient",
         "set_backstroke", "set_background_stroke", "match_color", "match_style", "set_fill_color",
         "set_stroke_color", "set_stroke_width"}
VALUE = {"set_value", "increment_value"}
DYN_CALLS = {"get_value", "get_center", "get_start", "get_end", "get_top", "get_bottom", "get_left", "get_right",
             "get_corner", "get_x", "get_y", "get_z", "point_from_proportion", "get_boundary_point",
             "get_critical_point", "get_edge_center", "get_points", "get_anchors", "get_vertices",
             "get_start_and_end", "get_width", "get_height", "get_angle", "get_length", "get_arc_center",
             "get_projection", "get_all_points", "get_unit_vector", "get_vector", "get_last_point", "get_nadir",
             "get_zenith", "get_center_of_mass", "get_midpoint", "get_number", "get_phi", "get_theta", "get_zoom",
             "get_fill_opacity", "get_stroke_width", "get_opacity", "get_color", "get_fill_color",
             "get_stroke_color", "proportion_from_point", "length_over_dim", "get_extremum_along_dim", "get_coord",
             "get_tip", "get_slope", "get_focal_distance", "get_gamma", "get_radius"}
DYN_ATTRS = {"points", "number", "time"}
CAMERA_ZOOM = {"scale", "set_width", "set_height", "set", "scale_to_fit_width", "scale_to_fit_height",
               "stretch_to_fit_width", "stretch_to_fit_height", "match_width", "match_height", "restore", "surround"}
CAMERA_PAN = {"move_to", "shift", "set_x", "set_y", "next_to", "align_to", "to_edge", "center", "match_x", "match_y"}
NONLINEAR_ANIMS = {"ApplyPointwiseFunction", "ApplyComplexFunction", "Homotopy", "ComplexHomotopy",
                   "SmoothedVectorizedHomotopy", "PhaseFlow", "ApplyFunction", "ApplyPointwiseFunctionToCenter"}
LINEAR_ANIMS = {"ApplyMatrix"}
NONLINEAR_METHODS = {"apply_function", "apply_complex_function", "prepare_for_nonlinear_transform",
                     "apply_points_function_about_point"}
TRANSFORMS = {"Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform",
              "CounterclockwiseTransform", "FadeTransform", "TransformMatchingShapes", "MoveToTarget"}


# ------------------------------------------------------------------ units
def video_names():
    return sorted(set(re.findall(r"^\| \[[^\]]+\]\(([^)/]+)/REF\.md\)", (ROOT / "INDEX.md").read_text(), re.M)))


def video_modules(v):
    sd = ROOT / v / "source"
    mods = []
    if not sd.is_dir():
        return mods
    seen = set()
    for dp, dns, fns in os.walk(sd, followlinks=True):
        dns.sort()
        if "media" in Path(dp).relative_to(sd).parts:
            continue
        for fn in sorted(fns):
            if not fn.endswith(".py") or fn == "scene_checks.py":
                continue
            f = Path(dp) / fn
            real = os.path.realpath(f)
            if real in seen:
                continue
            seen.add(real)
            src = f.read_text(errors="replace")
            try:
                tree = ast.parse(src)
            except (SyntaxError, ValueError):
                tree = None
            mods.append({"stem": f.stem, "src": src, "hash": hashlib.sha1(src.encode()).hexdigest(), "tree": tree,
                         "top": Path(dp) == sd})
    return mods


def rendered_scenes(v):
    out = set()
    vd = ROOT / v / "source" / "media" / "videos"
    if not vd.is_dir():
        return out
    for dp, dns, fns in os.walk(vd, followlinks=True):
        if "partial_movie_files" in dp:
            continue
        rel = Path(dp).relative_to(vd).parts
        for fn in fns:
            if fn.endswith(".mp4") and len(rel) >= 1:
                out.add((rel[0], fn[:-4]))
    return out


# ------------------------------------------------------------------ helpers
def call_name(f):
    if isinstance(f, ast.Name):
        return f.id
    if isinstance(f, ast.Attribute):
        return f.attr
    return None


def attr_chain(e):
    """['self','camera','frame','animate','scale'] for self.camera.frame.animate.scale (calls collapsed)."""
    out = []
    while True:
        if isinstance(e, ast.Attribute):
            out.append(e.attr)
            e = e.value
        elif isinstance(e, ast.Call):
            e = e.func
        elif isinstance(e, ast.Name):
            out.append(e.id)
            break
        elif isinstance(e, ast.Subscript):
            e = e.value
        else:
            break
    return out[::-1]


def params_of(fn):
    a = fn.args
    return [x.arg for x in a.posonlyargs + a.args] + ([a.vararg.arg] if a.vararg else []) + \
        [x.arg for x in a.kwonlyargs] + ([a.kwarg.arg] if a.kwarg else [])


def in_loop_map(func):
    """ids of nodes lying inside a for/while/comprehension within func."""
    ids = set()

    def mark(n):
        for c in ast.walk(n):
            ids.add(id(c))
    for n in ast.walk(func):
        if isinstance(n, (ast.For, ast.While, ast.AsyncFor)):
            for c in n.body:
                mark(c)
        elif isinstance(n, (ast.ListComp, ast.SetComp, ast.GeneratorExp, ast.DictComp)):
            mark(n)
    return ids


_LOCAL_DEFS = {}
SHOW = None
SHOWN = []


class Video:
    def __init__(self, name, mods):
        self.name = name
        mods = sorted(mods, key=lambda m: not m["top"])  # top-level modules index first
        self.mods = mods
        self.intrinsic_memo = {}
        self.funcs = defaultdict(list)   # module-level def name -> [(stem, node)]
        self.classes = {}                # name -> (stem, ClassDef)
        self.lambdas = defaultdict(list)  # module-level name = lambda
        self.stems = {m["stem"] for m in mods}
        for m in mods:
            if m["tree"] is None:
                continue
            for n in m["tree"].body:
                if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)):
                    self.funcs[n.name].append((m["stem"], n))
                elif isinstance(n, ast.ClassDef):
                    self.classes.setdefault(n.name, (m["stem"], n))
                elif isinstance(n, ast.Assign) and isinstance(n.value, ast.Lambda):
                    for t in n.targets:
                        if isinstance(t, ast.Name):
                            self.lambdas[t.id].append((m["stem"], n.value))
        self.project_methods = defaultdict(list)  # method name -> [(class, node)] over non-scene project classes
        for cname, (stem, cd) in self.classes.items():
            if not self.is_scene(cname):
                for it in cd.body:
                    if isinstance(it, (ast.FunctionDef, ast.AsyncFunctionDef)):
                        self.project_methods[it.name].append((cname, it))

    def bases(self, cname):
        cd = self.classes.get(cname)
        if not cd:
            return []
        return [call_name(b) for b in cd[1].bases if call_name(b)]

    def ancestry(self, cname, seen=None):
        seen = seen or set()
        if cname in seen:
            return set()
        seen.add(cname)
        out = set()
        for b in self.bases(cname):
            out.add(b)
            if b in self.classes:
                out |= self.ancestry(b, seen)
        return out

    def is_scene(self, cname):
        return bool(self.ancestry(cname) & SCENE_BASES)

    def method(self, cname, mname, seen=None):
        seen = seen or set()
        if cname in seen or cname not in self.classes:
            return None
        seen.add(cname)
        cd = self.classes[cname][1]
        for it in cd.body:
            if isinstance(it, (ast.FunctionDef, ast.AsyncFunctionDef)) and it.name == mname:
                return (cname, it)
        for b in self.bases(cname):
            r = self.method(b, mname, seen)
            if r:
                return r
        return None

    def func(self, name, stem=None):
        c = self.funcs.get(name)
        if not c:
            return None
        for s, n in c:
            if s == stem:
                return n
        return c[0][1]


# ------------------------------------------------------------------ per-scene analysis
class Ctx:
    """Where a function body sits: its class (for self.x) and the defs/lambdas nested in its enclosing functions."""

    def __init__(self, video, cls, stem, local_defs, env=None):
        self.video, self.cls, self.stem, self.local_defs = video, cls, stem, local_defs
        self.env = env or {}  # parameter name -> (argument expression, caller ctx)


def bind_env(fn, call, caller):
    """The callee's parameters bound to the call's argument expressions (callables only matter here)."""
    if isinstance(fn, ast.Lambda) or call is None:
        return {}
    ps = [x.arg for x in fn.args.posonlyargs + fn.args.args]
    if ps and ps[0] == "self":
        ps = ps[1:]
    env = {}
    for p_, a in zip(ps, call.args):
        if not isinstance(a, ast.Starred):
            env[p_] = (a, caller)
    for k in call.keywords:
        if k.arg:
            env[k.arg] = (k.value, caller)
    return env


def local_defs_of(func):
    if id(func) in _LOCAL_DEFS:
        return _LOCAL_DEFS[id(func)][1]
    d = {}
    for n in ast.walk(func):
        if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)) and n is not func:
            d.setdefault(n.name, n)
        elif isinstance(n, ast.Assign) and isinstance(n.value, (ast.Lambda,)):
            for t in n.targets:
                if isinstance(t, ast.Name):
                    d.setdefault(t.id, n.value)
        elif isinstance(n, ast.Assign) and isinstance(n.value, ast.Call):
            # name = factory(...) where factory returns a closure: resolved later by resolve_callable
            for t in n.targets:
                if isinstance(t, ast.Name):
                    d.setdefault("=call:" + t.id, n.value)
    _LOCAL_DEFS[id(func)] = (func, d)  # the node is kept so its id is not reused
    return d


class SceneScan:
    def __init__(self, video, cname):
        self.v = video
        self.cname = cname
        anc = video.ancestry(cname)
        self.kind = {"moving": bool(anc & MOVING_BASES), "zoomed": "ZoomedScene" in anc,
                     "threed": bool(anc & THREED_BASES), "lts": "LinearTransformationScene" in anc}
        self.ev = Counter()           # event -> count (multiplied by call sites)
        self.sites = []               # (class, products, snippet-ref) for regenerators
        self.trackers = set()         # names and self-attrs bound to ValueTracker
        self.mobnames = set()         # names bound to mobject constructors
        self.decimals = set()         # names bound to DecimalNumber/Integer/Variable
        self.planes = set()           # names bound to plane/axes constructors
        self.curvenames = set()       # names bound to curve makers
        self.camframes = {"frame"} if self.kind["moving"] else set()  # aliases of self.camera.frame
        self.visited_stack = []
        self.memo = {}
        self.depth = 0

    # ---------------- binding pre-pass over everything reachable
    def bindings(self, func):
        for n in ast.walk(func):
            if isinstance(n, ast.Assign):
                v = n.value
                cn = call_name(v.func) if isinstance(v, ast.Call) else None
                names = []
                for t in n.targets:
                    for tt in ast.walk(t):
                        if isinstance(tt, ast.Name):
                            names.append(tt.id)
                        elif isinstance(tt, ast.Attribute) and isinstance(tt.value, ast.Name) and tt.value.id == "self":
                            names.append("self." + tt.attr)
                if cn in ("ValueTracker", "ComplexValueTracker"):
                    self.trackers.update(names)
                if cn in NUMBER_CLASSES:
                    self.decimals.update(names)
                if cn in PLANE_CLASSES:
                    self.planes.update(names)
                if cn in CURVE_METHODS or cn in CURVE_CLASSES:
                    self.curvenames.update(names)
                if cn and (cn in SHAPE_SUBTYPE or cn in CURVE_CLASSES or cn in TYPESET_CLASSES or cn in GROUPS
                           or cn in PLANE_CLASSES or cn == "always_redraw" or cn in CURVE_METHODS
                           or cn in self.v.classes or cn in ("copy", "TracedPath")):
                    self.mobnames.update(names)
                if attr_chain(v)[-2:] == ["camera", "frame"]:
                    self.camframes.update(names)

    # ---------------- reachability
    def resolve_call(self, call, ctx):
        """(callee FunctionDef, its ctx) for a call into the video's own code, else None."""
        f = call.func
        v = self.v
        if isinstance(f, ast.Name):
            n = f.id
            if n in ctx.local_defs and isinstance(ctx.local_defs[n], (ast.FunctionDef, ast.AsyncFunctionDef)):
                d = ctx.local_defs[n]
                return d, Ctx(v, ctx.cls, ctx.stem, ctx.local_defs, {**ctx.env, **bind_env(d, call, ctx)})
            if n in ctx.env:
                expr, caller = ctx.env[n]
                if expr is not f:
                    return self.resolve_callable(expr, caller)
            fn = v.func(n, ctx.stem)
            if fn is not None:
                return fn, Ctx(v, None, ctx.stem, local_defs_of(fn), bind_env(fn, call, ctx))
            if n in v.classes and n not in SCENE_BASES:
                m = v.method(n, "__init__")
                if m:
                    return m[1], Ctx(v, n, v.classes[m[0]][0], local_defs_of(m[1]), bind_env(m[1], call, ctx))
            return None
        if isinstance(f, ast.Attribute):
            recv = f.value
            if isinstance(recv, ast.Name) and recv.id == "self" and ctx.cls:
                m = v.method(ctx.cls, f.attr)
                if m:
                    return m[1], Ctx(v, ctx.cls, v.classes[m[0]][0], local_defs_of(m[1]), bind_env(m[1], call, ctx))
                return None
            if isinstance(recv, ast.Name) and recv.id in v.stems:
                fn = v.func(f.attr, recv.id)
                if fn is not None:
                    return fn, Ctx(v, None, recv.id, local_defs_of(fn), bind_env(fn, call, ctx))
                if f.attr in v.classes:
                    m = v.method(f.attr, "__init__")
                    if m:
                        return m[1], Ctx(v, m[0], v.classes[m[0]][0], local_defs_of(m[1]))
                return None
            if f.attr not in MANIM_METHODS and f.attr in v.project_methods and len(v.project_methods[f.attr]) >= 1:
                c, node = v.project_methods[f.attr][0]
                return node, Ctx(v, c, v.classes[c][0], local_defs_of(node), bind_env(node, call, ctx))
        return None

    def resolve_callable(self, e, ctx):
        """The body (Lambda or FunctionDef) a callable expression stands for, with its ctx."""
        if isinstance(e, ast.Lambda):
            return e, ctx
        if isinstance(e, ast.Name):
            d = ctx.local_defs.get(e.id)
            if isinstance(d, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)):
                return d, ctx
            if e.id in ctx.env:
                expr, caller = ctx.env[e.id]
                if expr is not e and caller is not ctx:
                    return self.resolve_callable(expr, caller)
            c = ctx.local_defs.get("=call:" + e.id)
            if c is not None:
                r = self.resolve_callable(c, ctx)
                if r:
                    return r
            fn = self.v.func(e.id, ctx.stem)
            if fn is not None:
                return fn, Ctx(self.v, None, ctx.stem, local_defs_of(fn))
            lam = self.v.lambdas.get(e.id)
            if lam:
                return lam[0][1], ctx
            return None
        if isinstance(e, ast.Attribute) and isinstance(e.value, ast.Name) and e.value.id == "self" and ctx.cls:
            m = self.v.method(ctx.cls, e.attr)
            if m:
                return m[1], Ctx(self.v, ctx.cls, self.v.classes[m[0]][0], local_defs_of(m[1]))
            return None
        if isinstance(e, ast.Attribute):
            v = self.v
            if isinstance(e.value, ast.Name) and e.value.id in v.classes:
                m = v.method(e.value.id, e.attr)
                if m:
                    return m[1], Ctx(v, e.value.id, v.classes[m[0]][0], local_defs_of(m[1]))
            if e.attr not in MANIM_METHODS and e.attr in v.project_methods:
                c, node = v.project_methods[e.attr][0]
                return node, Ctx(v, c, v.classes[c][0], local_defs_of(node))
            return None
        if isinstance(e, ast.Call):
            # a factory returning a closure: its returned lambda or nested def
            r = self.resolve_call(e, ctx)
            if r:
                fn, c2 = r
                for n in ast.walk(fn):
                    if isinstance(n, ast.Return) and n.value is not None:
                        rv = n.value
                        if isinstance(rv, ast.Lambda):
                            return rv, c2
                        if isinstance(rv, ast.Name) and isinstance(c2.local_defs.get(rv.id),
                                                                    (ast.FunctionDef, ast.Lambda)):
                            return c2.local_defs[rv.id], c2
            if call_name(e.func) == "partial" and e.args:
                return self.resolve_callable(e.args[0], ctx)
        return None

    # ---------------- dynamics
    def dynamic(self, e, ctx, taint, shadow=frozenset(), depth=0, mob_context=False):
        """Whether expression e varies per frame inside a regenerator body."""
        if e is None:
            return False
        stack = [(e, shadow)]
        while stack:
            n, sh = stack.pop()
            if isinstance(n, ast.Lambda):
                sh = sh | set(params_of(n))
                stack.append((n.body, sh))
                continue
            if isinstance(n, ast.Call):
                cn = call_name(n.func)
                if cn in DYN_CALLS:
                    return True
                if depth < 3:
                    r = self.resolve_call(n, ctx)
                    if r:
                        fn, c2 = r
                        if self.intrinsic_dynamic(fn, c2, depth + 1):
                            return True
                if mob_context and cn in GROUPS:
                    pass
            if isinstance(n, ast.Attribute):
                if n.attr in DYN_ATTRS and not (isinstance(n.value, ast.Name) and n.value.id in ("config", "np",
                                                                                                    "math")):
                    return True
                if isinstance(n.value, ast.Name) and n.value.id == "self":
                    k = "self." + n.attr
                    if k in self.trackers or k in taint:
                        return True
            if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Load) and n.id not in sh:
                if n.id in taint or n.id in self.trackers:
                    return True
                if mob_context and n.id in self.mobnames:
                    return True
            for c in ast.iter_child_nodes(n):
                stack.append((c, sh))
        return False

    def intrinsic_dynamic(self, fn, ctx, depth):
        key = (id(fn), depth > 2)
        memo = self.v.intrinsic_memo
        if key in memo:
            return memo[key]
        memo[key] = False
        body = fn.body if isinstance(fn, ast.Lambda) else fn
        res = False
        for n in ast.walk(body):
            if isinstance(n, ast.Call) and call_name(n.func) == "get_value":
                res = True
                break
            if isinstance(n, ast.Attribute) and n.attr == "time" and isinstance(n.value, (ast.Name, ast.Attribute)):
                res = True
                break
        if not res and depth < 3:
            for n in ast.walk(body):
                if isinstance(n, ast.Call):
                    r = self.resolve_call(n, ctx)
                    if r and r[0] is not fn and self.intrinsic_dynamic(r[0], r[1], depth + 1):
                        res = True
                        break
        memo[key] = res
        return res

    def taint_of(self, body, params, ctx):
        """Names assigned (to a fixpoint) from dynamic expressions in a def body, plus the given params."""
        taint = set(params)
        if isinstance(body, ast.Lambda):
            return taint
        changed = True
        while changed:
            changed = False
            for n in ast.walk(body):
                tgts, val = None, None
                if isinstance(n, ast.Assign):
                    tgts, val = n.targets, n.value
                elif isinstance(n, (ast.AugAssign, ast.AnnAssign)) and n.value is not None:
                    tgts, val = [n.target], n.value
                elif isinstance(n, (ast.For, ast.comprehension)):
                    tgts, val = [n.target], n.iter
                elif isinstance(n, ast.NamedExpr):
                    tgts, val = [n.target], n.value
                if tgts is None:
                    continue
                if self.dynamic(val, ctx, taint, depth=1):
                    for t in tgts:
                        for tt in ast.walk(t):
                            if isinstance(tt, ast.Name) and tt.id not in taint:
                                taint.add(tt.id)
                                changed = True
        return taint

    # ---------------- regenerator classification
    def products(self, fnode, ctx, params_dyn, depth=0, seen=None):
        """Products of a regenerator body: list of (label, manim_name)."""
        seen = seen if seen is not None else set()
        if id(fnode) in seen or depth > 3:
            return []
        seen.add(id(fnode))
        body = fnode.body if isinstance(fnode, ast.Lambda) else fnode
        params = params_of(fnode)
        taint = self.taint_of(fnode, [p for i, p in enumerate(params) if params_dyn(i, p)], ctx)
        out = []
        lctx = Ctx(self.v, ctx.cls, ctx.stem, {**ctx.local_defs, **local_defs_of(fnode)}, ctx.env) \
            if not isinstance(fnode, ast.Lambda) else ctx
        D = lambda e, mob=False: self.dynamic(e, lctx, taint, mob_context=mob)  # noqa: E731
        nodes = list(ast.walk(body)) if isinstance(body, list) is False else [x for b in body for x in ast.walk(b)]
        if isinstance(fnode, (ast.FunctionDef, ast.AsyncFunctionDef)):
            nodes = [x for b in fnode.body for x in ast.walk(b)]
        handled = set()
        for n in nodes:
            if not isinstance(n, ast.Call) or id(n) in handled:
                continue
            f = n.func
            cn = call_name(f)
            if cn is None:
                continue
            args = list(n.args) + [k.value for k in n.keywords]
            kw = {k.arg: k.value for k in n.keywords if k.arg}
            if (isinstance(f, ast.Attribute) and cn in CURVE_METHODS) or (cn in CURVE_CLASSES):
                fn_e = n.args[0] if n.args else kw.get("function") or kw.get("func") or kw.get("r_func")
                rng = [kw[k] for k in RANGE_KWS if k in kw]
                if len(n.args) > 1:
                    rng.append(n.args[1])
                fdyn = False
                if fn_e is not None:
                    if isinstance(fn_e, ast.Lambda):
                        fdyn = self.dynamic(fn_e, lctx, taint)
                    elif isinstance(fn_e, ast.Name) and fn_e.id in taint:
                        fdyn = True
                    else:
                        r = self.resolve_callable(fn_e, lctx)
                        if r:
                            fdyn = self.intrinsic_dynamic(r[0], r[1], 1) or self.dynamic(fn_e, lctx, taint)
                        else:
                            fdyn = self.dynamic(fn_e, lctx, taint)
                rdyn = any(D(x) for x in rng)
                recv_dyn = isinstance(f, ast.Attribute) and D(f.value)
                out.append(("curve_fn" if fdyn else "curve_range" if rdyn else
                            "curve_axes" if recv_dyn else "curve_static", cn))
                continue
            if isinstance(f, ast.Attribute) and cn in AREA_METHODS:
                out.append(("area_dyn" if any(D(x) for x in args) else "area_static", cn))
                continue
            if cn == "get_riemann_rectangles":
                out.append(("riemann_dyn" if any(D(x) for x in args) else "riemann_static", cn))
                continue
            if cn in SURFACE_CLASSES:
                out.append(("surface_dyn" if any(D(x) for x in args) else "surface_static", cn))
                continue
            if cn in PLANE_CLASSES and not isinstance(f, ast.Attribute):
                out.append(("plane_dyn" if any(D(x) for x in args) else "plane_static", cn))
                continue
            if cn == "TracedPath":
                out.append(("traced", cn))
                continue
            if cn in TYPESET_CLASSES and not isinstance(f, ast.Attribute):
                out.append(("typeset_dyn" if any(D(x) for x in args) else "typeset_static", cn))
                continue
            if cn in SHAPE_SUBTYPE and not (isinstance(f, ast.Attribute) and f.attr not in SHAPE_SUBTYPE):
                st = SHAPE_SUBTYPE[cn]
                style = {"color", "stroke_width", "stroke_color", "fill_color", "fill_opacity", "stroke_opacity",
                         "opacity", "z_index", "sheen_factor", "background_stroke_width", "background_stroke_color",
                         "tip_length", "max_tip_length_to_length_ratio", "max_stroke_width_to_length_ratio",
                         "dash_length", "dashed_ratio", "tip_shape", "tip_width"}
                if st == "dot":
                    place = [n.args[0]] if n.args else []
                    place += [kw[k] for k in ("point",) if k in kw]
                    shape = [kw[k] for k in ("radius",) if k in kw]
                    style_dyn = any(D(kw[k]) for k in kw if k in style)
                    if any(D(x) for x in shape):
                        out.append(("shape_box_circle", cn))
                    elif any(D(x) for x in place):
                        out.append(("move", cn))
                    else:
                        out.append(("style" if style_dyn else "static_shape", cn))
                    continue
                shape_args = list(n.args) + [v for k, v in kw.items() if k not in style]
                mob = cn in MOBJECT_ARG
                if any(D(x, mob) for x in shape_args):
                    out.append(("shape_" + st, cn))
                elif any(D(kw[k]) for k in kw if k in style):
                    out.append(("style", cn))
                else:
                    out.append(("static_shape", cn))
                continue
            if cn in GROUPS and not isinstance(f, ast.Attribute):
                for a in n.args:
                    if isinstance(a, ast.Starred) and isinstance(a.value, (ast.ListComp, ast.GeneratorExp)):
                        if any(D(g.iter) for g in a.value.generators):
                            out.append(("shape_count", cn))
                    if isinstance(a, (ast.ListComp, ast.GeneratorExp)):
                        if any(D(g.iter) for g in a.generators):
                            out.append(("shape_count", cn))
                continue
            if isinstance(f, ast.Attribute):
                if cn in POINTS:
                    if cn == "become" and n.args:
                        # its argument's own products are walked as nodes of this body
                        if isinstance(n.args[0], (ast.Name, ast.Attribute)):
                            out.append(("become_ref_dyn" if D(n.args[0], True) else "become_ref", cn))
                        continue
                    if any(D(x) for x in args):
                        sub = {"put_start_and_end_on": "segment", "set_points_as_corners": "polygon",
                               "add_points_as_corners": "polygon", "set_points_smoothly": "smooth",
                               "pointwise_become_partial": "trim", "apply_function": "warp",
                               "apply_complex_function": "warp", "set_angle": "arc", "set_length": "segment"}
                        out.append(("shape_" + sub.get(cn, "points"), cn))
                    else:
                        out.append(("static_points", cn))
                    continue
                if cn in PLACEMENT:
                    if any(D(x, True) for x in args) or args:
                        out.append(("move", cn))
                    continue
                if cn in STYLE:
                    if any(D(x) for x in args):
                        out.append(("style", cn))
                    continue
                if cn in VALUE:
                    recv = f.value
                    rn = recv.id if isinstance(recv, ast.Name) else ("self." + recv.attr if isinstance(
                        recv, ast.Attribute) and isinstance(recv.value, ast.Name) and recv.value.id == "self" else None)
                    if rn in self.decimals:
                        out.append(("typeset_value", cn))
                    elif rn in self.trackers:
                        out.append(("tracker_value", cn))
                    else:
                        # the updater's own mobject: a number if the site's target is one (decided by caller)
                        out.append(("value_self", cn))
                    continue
            # a call into the video's own code: its products, with its params dynamic where its args are
            r = self.resolve_call(n, lctx)
            if r:
                fn2, c2 = r
                pd = [D(a, True) for a in n.args]
                kwd = {k.arg: D(k.value, True) for k in n.keywords if k.arg}
                p2 = params_of(fn2)
                off = 1 if p2 and p2[0] == "self" and not isinstance(f, ast.Name) else 0
                if p2 and p2[0] == "self" and isinstance(f, ast.Name):
                    off = 1  # class construction: __init__(self, ...)

                def pdyn(i, p, pd=pd, kwd=kwd, off=off):
                    j = i - off
                    return (0 <= j < len(pd) and pd[j]) or kwd.get(p, False)
                sub = self.products(fn2, c2, pdyn, depth + 1, seen)
                if not sub and isinstance(f, ast.Name) and f.id in self.v.classes:
                    sub = [("project_mobject_dyn" if any(pd) or any(kwd.values()) else "project_mobject", "?")]
                out.extend(sub)
        return out

    def classify_site(self, kind, F, ctx, target):
        """A regenerator site: kind is always_redraw / add_updater / UpdateFromFunc / UpdateFromAlphaFunc /
        scene_updater / camera_updater; F the callable expression."""
        r = self.resolve_callable(F, ctx) if F is not None else None
        if r is None:
            return "unresolved", []
        fnode, c2 = r
        if kind == "always_redraw":
            pdyn = lambda i, p: True  # noqa: E731
        elif kind == "UpdateFromAlphaFunc":
            pdyn = lambda i, p: i >= 1  # noqa: E731
        elif kind in ("add_updater", "UpdateFromFunc", "camera_updater"):
            pdyn = lambda i, p: i >= 1  # noqa: E731  (dt)
        else:  # scene_updater(dt)
            pdyn = lambda i, p: True  # noqa: E731
        prods = self.products(fnode, c2, pdyn)
        if target is not None and any(p[0] == "value_self" for p in prods):
            lab = "typeset_value" if target in self.decimals else "tracker_value" if target in self.trackers \
                else "value_other"
            prods = [(lab, n) if p == "value_self" else (p, n) for p, n in prods]
        prods = [("value_other", n) if p == "value_self" else (p, n) for p, n in prods]
        labels = {p for p, _ in prods}
        order = ["curve_fn", "curve_range", "surface_dyn", "plane_dyn", "traced"] + \
                sorted(l for l in labels if l.startswith("shape_")) + \
                ["area_dyn", "riemann_dyn", "project_mobject_dyn", "become_ref_dyn", "curve_axes", "curve_static",
                 "area_static", "riemann_static", "typeset_dyn", "typeset_value", "move", "style", "tracker_value",
                 "value_other", "typeset_static", "static_shape", "static_points", "plane_static", "surface_static",
                 "project_mobject", "become_ref"]
        for o in order:
            if o in labels:
                return o, prods
        return "nothing", prods

    # ---------------- the walk
    def regenerates(self, fn):
        for n in ast.walk(fn):
            if isinstance(n, ast.Call):
                cn = call_name(n.func)
                if cn in ("always_redraw", "add_updater", "UpdateFromFunc", "UpdateFromAlphaFunc"):
                    return True
        return False

    def walk(self, fn, ctx, mult=1, depth=0):
        if depth > 10 or id(fn) in self.visited_stack:
            return
        self.visited_stack.append(id(fn))
        loops = in_loop_map(fn)
        fn_nodes = {id(x) for x in ast.walk(fn)}
        regen_bodies = set()
        # first: regenerator sites in this body (their callables' nodes are excluded from the plain walk)
        for n in ast.walk(fn):
            if not isinstance(n, ast.Call):
                continue
            cn = call_name(n.func)
            kind, F, target = None, None, None
            if cn == "always_redraw" and isinstance(n.func, ast.Name) and n.args:
                kind, F = "always_redraw", n.args[0]
            elif cn == "add_updater" and isinstance(n.func, ast.Attribute) and n.args:
                ch = attr_chain(n.func.value)
                if ch == ["self"]:
                    kind = "scene_updater"
                elif ch[-2:] == ["camera", "frame"] or (len(ch) == 1 and ch[0] in self.camframes):
                    kind = "camera_updater"
                else:
                    kind = "add_updater"
                F = n.args[0]
                recv = n.func.value
                target = recv.id if isinstance(recv, ast.Name) else (
                    "self." + recv.attr if isinstance(recv, ast.Attribute) and isinstance(recv.value, ast.Name)
                    and recv.value.id == "self" else None)
            elif cn in ("UpdateFromFunc", "UpdateFromAlphaFunc") and len(n.args) >= 2:
                kind, F = cn, n.args[1]
                recv = n.args[0]
                target = recv.id if isinstance(recv, ast.Name) else None
            elif cn in ("always", "f_always") and isinstance(n.func, ast.Name):
                self.ev["regen.always_fn"] += mult
                self.ev["regen.class.move"] += mult
                continue
            if kind is None:
                continue
            cls, prods = self.classify_site(kind, F, ctx, target)
            for x in ast.walk(F):
                regen_bodies.add(id(x))
            rr = self.resolve_callable(F, ctx)
            if rr is not None and id(rr[0]) in fn_nodes:
                for x in ast.walk(rr[0]):
                    regen_bodies.add(id(x))
            loop = id(n) in loops
            self.ev["regen.site." + kind] += mult
            self.ev["regen.class." + cls] += mult
            if loop:
                self.ev["regen.in_loop"] += mult
                self.ev["regen.in_loop.class." + cls] += mult
            for p, nm in prods:
                self.ev["regen.product." + p] += mult
                if p.startswith("curve_") or p.startswith("shape_") or p in ("surface_dyn", "plane_dyn", "traced"):
                    self.ev["regen.productname." + p + "." + nm] += mult
            self.sites.append((kind, cls, prods, loop))
            if SHOW and cls in SHOW[0]:
                rr2 = self.resolve_callable(F, ctx)
                node = rr2[0] if rr2 else F
                src = None
                if not hasattr(self.v, "node_mod"):
                    self.v.node_mod = {}
                    for m in self.v.mods:
                        if m["tree"] is not None:
                            for x in ast.walk(m["tree"]):
                                if isinstance(x, (ast.FunctionDef, ast.Lambda, ast.AsyncFunctionDef)):
                                    self.v.node_mod[id(x)] = m
                m = self.v.node_mod.get(id(node))
                if m is not None:
                    src = ast.get_source_segment(m["src"], node)
                SHOWN.append((cls, kind, (src or ast.unparse(F))[:SHOW[1]]))
        # callables handed to the video's own helpers that regenerate them are not drawn once here
        for n in ast.walk(fn):
            if isinstance(n, ast.Call) and id(n) not in regen_bodies and any(
                    isinstance(a, ast.Lambda) for a in list(n.args) + [k.value for k in n.keywords]):
                r = self.resolve_call(n, ctx)
                if r and not isinstance(r[0], ast.Lambda) and self.regenerates(r[0]):
                    for a in list(n.args) + [k.value for k in n.keywords]:
                        if isinstance(a, ast.Lambda):
                            for x in ast.walk(a):
                                regen_bodies.add(id(x))
        # then: everything else in this body
        for n in ast.walk(fn):
            if id(n) in regen_bodies:
                continue
            if isinstance(n, ast.Call):
                f = n.func
                cn = call_name(f)
                ch = attr_chain(f)
                # curves drawn outside any regenerator
                if (isinstance(f, ast.Attribute) and cn in CURVE_METHODS) or (isinstance(f, ast.Name) and cn in CURVE_CLASSES):
                    self.ev["curve.once"] += mult
                    self.ev["curve.once." + cn] += mult
                if cn in ("ValueTracker", "ComplexValueTracker") and isinstance(f, ast.Name):
                    self.ev["tracker"] += mult
                if cn in NUMBER_CLASSES and isinstance(f, ast.Name):
                    self.ev["number." + cn] += mult
                if cn in ("ChangeDecimalToValue", "ChangingDecimal"):
                    self.ev["number.anim." + cn] += mult
                if cn == "TracedPath":
                    self.ev["traced"] += mult
                    if any(k.arg == "dissipating_time" for k in n.keywords):
                        self.ev["traced.dissipating"] += mult
                if cn == "DashedVMobject":
                    self.ev["dashedvm.once"] += mult
                if cn in SURFACE_CLASSES and isinstance(f, ast.Name):
                    self.ev["surface.once"] += mult
                if cn in PLANE_CLASSES and isinstance(f, ast.Name):
                    self.ev["plane." + cn] += mult
                if cn == "become" and isinstance(f, ast.Attribute):
                    self.ev["become.outside"] += mult
                if cn in TRANSFORMS and isinstance(f, ast.Name) and any(
                        (isinstance(a, ast.Call) and (call_name(a.func) in CURVE_METHODS or call_name(a.func) in CURVE_CLASSES))
                        or (isinstance(a, ast.Name) and a.id in self.curvenames) for a in n.args):
                    self.ev["curve.morph"] += mult
                if cn == "become" and isinstance(f, ast.Attribute) and isinstance(f.value, ast.Name) and \
                        f.value.id in self.curvenames:
                    self.ev["curve.morph"] += mult
                if cn in ("Create", "Write", "ShowCreation", "DrawBorderThenFill", "Uncreate", "Unwrite",
                          "ShowPassingFlash", "ShowIncreasingSubsets") and isinstance(f, ast.Name) and n.args:
                    a = n.args[0]
                    if (isinstance(a, ast.Call) and (call_name(a.func) in CURVE_METHODS or call_name(a.func) in CURVE_CLASSES)) \
                            or (isinstance(a, ast.Name) and a.id in self.curvenames):
                        self.ev["curve.reveal"] += mult
                if cn == "play" and ch[:1] == ["self"]:
                    self.ev["play.total"] += mult
                    rt = next((k.value for k in n.keywords if k.arg == "run_time"), None)
                    lit = None
                    if rt is None:
                        lit = 1.0
                    elif isinstance(rt, ast.Constant) and isinstance(rt.value, (int, float)):
                        lit = float(rt.value)
                    tracker_anim = False
                    for a in n.args:
                        for x in ast.walk(a):
                            if isinstance(x, ast.Attribute) and x.attr in ("set_value", "increment_value") and \
                                    "animate" in attr_chain(x):
                                tracker_anim = True
                            if isinstance(x, ast.Call) and call_name(x.func) in (
                                    "ChangeDecimalToValue", "ChangingDecimal", "UpdateFromAlphaFunc", "UpdateFromFunc"):
                                tracker_anim = True
                    if tracker_anim:
                        self.ev["play.tracker"] += mult
                    if lit is not None:
                        self.ev["time.play_lit_ms"] += int(1000 * lit) * mult
                        if tracker_anim:
                            self.ev["time.tracker_lit_ms"] += int(1000 * lit) * mult
                    else:
                        self.ev["play.nonliteral"] += mult
                if cn == "wait" and ch[:1] == ["self"]:
                    self.ev["wait.total"] += mult
                    a0 = n.args[0] if n.args else next((k.value for k in n.keywords if k.arg == "duration"), None)
                    if a0 is None:
                        self.ev["time.wait_lit_ms"] += 1000 * mult
                    elif isinstance(a0, ast.Constant) and isinstance(a0.value, (int, float)):
                        self.ev["time.wait_lit_ms"] += int(1000 * a0.value) * mult
                    else:
                        self.ev["wait.nonliteral"] += mult
                # camera
                if "camera" in ch or (ch and ch[0] in self.camframes):
                    i = ch.index("camera") if "camera" in ch else -1
                    rest = ch[i + 1:] if i >= 0 else ch[1:]
                    if (i >= 0 and rest[:1] == ["frame"]) or i < 0:
                        rest2 = rest[1:] if i >= 0 else rest
                        if rest2[:1] == ["animate"]:
                            rest2 = rest2[1:]
                            self.ev["camera.frame.animate"] += mult
                        if any(m in CAMERA_ZOOM for m in rest2[:3]):
                            self.ev["camera.zoom"] += mult
                        elif any(m in CAMERA_PAN for m in rest2[:3]):
                            self.ev["camera.pan"] += mult
                        elif any(m == "rotate" for m in rest2[:3]):
                            self.ev["camera.rotate2d"] += mult
                if cn == "Restore" and n.args and ("camera" in attr_chain(n.args[0]) or
                                                   attr_chain(n.args[0])[:1] and attr_chain(n.args[0])[0] in self.camframes):
                    self.ev["camera.zoom"] += mult
                if ch[:1] == ["self"] and cn in ("move_camera",):
                    self.ev["camera.move3d"] += mult
                    if any(k.arg in ("zoom", "frame_center", "focal_distance") for k in n.keywords):
                        self.ev["camera.move3d.zoom_or_pan"] += mult
                if ch[:1] == ["self"] and cn in ("begin_ambient_camera_rotation", "begin_3dillusion_camera_rotation"):
                    self.ev["camera.ambient"] += mult
                if ch[:1] == ["self"] and cn == "set_camera_orientation":
                    self.ev["camera.orient3d"] += mult
                    if any(k.arg in ("zoom", "frame_center") for k in n.keywords):
                        self.ev["camera.orient3d.zoom"] += mult
                if ch[:1] == ["self"] and cn in ("activate_zooming",):
                    self.ev["camera.zoomed_display"] += mult
                # planes animated
                recv_names = set(ch[:2]) | ({"self." + ch[1]} if len(ch) > 1 and ch[0] == "self" else set())
                if recv_names & self.planes:
                    rest = ch[1:] if ch[0] != "self" else ch[2:]
                    if rest[:1] == ["animate"]:
                        rest = rest[1:]
                        if any(m in NONLINEAR_METHODS for m in rest[:2]):
                            self.ev["plane.nonlinear"] += mult
                        elif any(m in PLACEMENT for m in rest[:2]):
                            self.ev["plane.animated_affine"] += mult
                    elif any(m in NONLINEAR_METHODS for m in rest[:1]):
                        self.ev["plane.nonlinear"] += mult
                if cn in NONLINEAR_ANIMS and isinstance(f, ast.Name):
                    tgt = [a for a in n.args if isinstance(a, (ast.Name, ast.Attribute))]
                    names = {attr_chain(a)[0] if attr_chain(a)[0] != "self" else "self." + attr_chain(a)[1]
                             for a in tgt if len(attr_chain(a)) > 1 or (attr_chain(a) and attr_chain(a)[0] != "self")}
                    self.ev["anim.nonlinear"] += mult
                    if names & self.planes:
                        self.ev["plane.nonlinear"] += mult
                if cn in LINEAR_ANIMS and isinstance(f, ast.Name):
                    names = {attr_chain(a)[0] for a in n.args if attr_chain(a)}
                    if names & self.planes:
                        self.ev["plane.animated_affine"] += mult
                # recursion into the video's own code
                r = self.resolve_call(n, ctx)
                if r and r[0] is not fn and not isinstance(r[0], ast.Lambda):
                    self.walk(r[0], r[1], mult, depth + 1)
        self.visited_stack.pop()

    def reach(self, fn, ctx, seen):
        if id(fn) in seen:
            return
        seen[id(fn)] = fn
        for n in ast.walk(fn):
            if isinstance(n, ast.Call):
                r = self.resolve_call(n, ctx)
                if r:
                    self.reach(r[0], r[1], seen)
                for a in n.args[:2]:
                    if isinstance(a, (ast.Name, ast.Attribute)):
                        r = self.resolve_callable(a, ctx)
                        if r and not isinstance(r[0], ast.Lambda):
                            self.reach(r[0], r[1], seen)

    def run(self):
        v = self.v
        entries = []
        for h in ("setup", "construct"):
            m = v.method(self.cname, h)
            if m:
                entries.append(m)
        seen = {}
        for c, node in entries:
            self.reach(node, Ctx(v, self.cname, v.classes[c][0], local_defs_of(node)), seen)
        for node in seen.values():
            self.bindings(node)
        for c, node in entries:
            self.walk(node, Ctx(v, self.cname, v.classes[c][0], local_defs_of(node)))
        return self


# ------------------------------------------------------------------ driver
def main():
    sample = None
    if "--sample" in sys.argv:
        sample = int(sys.argv[sys.argv.index("--sample") + 1])
    global SHOW
    if "--show" in sys.argv:
        i = sys.argv.index("--show")
        SHOW = (set(sys.argv[i + 1].split(",")), int(sys.argv[i + 2]))
        globals()["SHOW_N"] = int(sys.argv[i + 3]) if len(sys.argv) > i + 3 and sys.argv[i + 3].isdigit() else 12
    only = None
    if "--limit" in sys.argv:
        only = int(sys.argv[sys.argv.index("--limit") + 1])
    stats = Counter()
    seen_scenes = set()
    scenes = []
    for vi, vname in enumerate(video_names()):
        if only is not None and vi >= only:
            break
        mods = video_modules(vname)
        stats["videos"] += 1
        if not mods:
            stats["videos_without_source"] += 1
            continue
        video = Video(vname, mods)
        rendered = {name for _, name in rendered_scenes(vname)}
        if not rendered:
            stats["videos_without_renders"] += 1
        taken = set()
        for m in video.mods:
            if m["tree"] is None or not m["top"]:
                continue
            for n in m["tree"].body:
                if not isinstance(n, ast.ClassDef) or not video.is_scene(n.name):
                    continue
                if video.classes.get(n.name, (None,))[0] != m["stem"] or not video.method(n.name, "construct"):
                    continue
                if rendered:
                    if n.name not in rendered:
                        stats["scene_not_rendered"] += 1
                        continue
                elif any(n.name in video.bases(c) for c in video.classes):
                    stats["scene_base_skipped"] += 1
                    continue
                if n.name in taken:
                    continue
                taken.add(n.name)
                key = (m["hash"], n.name)
                if key in seen_scenes:
                    stats["scene_duplicate"] += 1
                    continue
                seen_scenes.add(key)
                sc = SceneScan(video, n.name).run()
                scenes.append({"unit": m["hash"][:12], "video": hashlib.sha1(vname.encode()).hexdigest()[:10],
                               "rendered": bool(rendered), "kind": sc.kind, "ev": dict(sc.ev), "sites": sc.sites})
        stats["rendered_names"] += len(rendered)
        stats["rendered_names_matched"] += len(rendered & taken)
    stats["scenes"] = len(scenes)
    if sample:
        import random
        rnd = random.Random(7)
        by = defaultdict(list)
        for sc in scenes:
            for site in sc["sites"]:
                by[site[1]].append(site)
        for k, lst in sorted(by.items()):
            print(k, len(lst))
            for site in rnd.sample(lst, min(sample, len(lst))):
                print("   ", site[0], [p for p in site[2]][:8])
    if SHOW:
        import random
        rnd = random.Random(11)
        for c, k, src in rnd.sample(SHOWN, min(SHOW_N, len(SHOWN))):
            print("=====", c, k)
            print(src)
        return
    (HERE / "scenes.json").write_text(json.dumps({"stats": stats, "scenes": scenes}, default=list))
    print(dict(stats))


if __name__ == "__main__":
    main()
