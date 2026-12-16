"""The always_redraw lift, sized (V10, 2026-12-16, for C3): for each core scene whose first refusal at b60c79f4b is
`MANIM_IDIOM:always-redraw` (P1's census, default clock), every always_redraw site its class can reach, each redraw
function classified from its source. A shape match: nothing is run but `import manim` (for its class names).

  T  traceable: a pure function of tracker values and object positions or boxes that builds standard shapes, with no
     Python state, no branch on a varying value, no loop whose count varies, no `.points` read
  B  bake-only: Python state, a branch on a varying value, a varying loop count, a points read, or a call the SDK
     cannot trace (an object copied live, an arbitrary function applied to points, randomness)
  U  unknown: the function cannot be resolved statically, or calls code this reader cannot see into

Also, per site, whether the object it makes is named by a play's animation (directly or through a group variable),
and which animations: under such a play the release suspends the object's updaters, so the redraw form is frozen
there (the copies class's frozen-redraw form).

    <pinned venv>/bin/python -I redraw.py REFROOT scenes.json copies.json OUTDIR
"""
import ast
import collections as C
import json
import os
import sys

import manim

REFROOT, SCENES, COPIES, OUTDIR = sys.argv[1:5]
os.makedirs(OUTDIR, exist_ok=True)

MOB = {n for n, o in vars(manim).items() if isinstance(o, type) and issubclass(o, manim.Mobject)}
ANIM = {n for n, o in vars(manim).items() if isinstance(o, type) and issubclass(o, manim.Animation)}
B_CTOR = {"DashedVMobject", "CurvesAsSubmobjects", "Intersection", "Union", "Difference", "Exclusion", "Cutout",
          "TracedPath", "AnimatedBoundary"}
PURE_FN = {"min", "max", "abs", "round", "int", "float", "str", "len", "range", "zip", "enumerate", "sum", "list",
           "tuple", "sorted", "reversed", "map", "dict", "set", "all", "any", "pow", "divmod", "format", "isinstance",
           "interpolate", "inverse_interpolate", "rotate_vector", "normalize", "angle_of_vector", "angle_between_vectors",
           "interpolate_color", "color_gradient", "ManimColor", "rgb_to_color", "color_to_rgb", "average_color",
           "smooth", "linear", "there_and_back", "rush_into", "rush_from", "double_smooth", "squish_rate_func",
           "rotation_matrix", "get_norm", "cartesian_to_spherical", "spherical_to_cartesian", "complex_to_R3",
           "R3_to_complex", "line_intersection", "midpoint", "mid", "choose", "binomial", "np", "array",
           "integer_interpolate", "clip", "sigmoid", "cross", "dot", "angle_axis_from_quaternion", "z_to_vector"}
PURE_MOD = {"np", "numpy", "math", "cmath", "it", "itertools", "functools", "operator", "rate_functions", "manim"}
RANDOM = {"random", "randint", "uniform", "choice", "shuffle", "normal", "rand", "randn", "seed", "default_rng"}
POS = {"get_center", "get_top", "get_bottom", "get_left", "get_right", "get_corner", "get_edge_center", "get_x",
       "get_y", "get_z", "get_width", "get_height", "get_depth", "get_start", "get_end", "get_angle", "get_length",
       "get_unit_vector", "get_vector", "get_critical_point", "get_center_of_mass", "get_value", "get_arc_center",
       "get_radius", "get_zenith", "get_nadir", "get_bounding_box_point", "get_boundary_point", "length_over_dim",
       "get_coord", "get_projection", "get_slope", "get_tip", "get_color", "get_fill_color", "get_stroke_color",
       "get_opacity", "get_fill_opacity", "get_stroke_opacity", "get_stroke_width", "get_tex_string", "get_part_by_tex",
       "get_parts_by_tex", "get_family", "get_x_axis", "get_y_axis", "get_z_axis", "get_axes", "get_origin",
       "get_x_unit_size", "get_y_unit_size", "get_axis_labels", "get_x_axis_label", "get_y_axis_label", "number_to_point",
       "n2p", "point_to_number", "p2n", "c2p", "coords_to_point", "p2c", "point_to_coords", "i2gp",
       "input_to_graph_point", "input_to_graph_coords", "angle_of_tangent", "slope_of_tangent", "get_phi", "get_theta",
       "get_focal_distance", "get_gamma", "get_frame_center", "keys", "values", "items", "index", "count", "format",
       "__len__", "get_text", "get_unit_size", "get_tick_range", "get_number_mobject",
       "flatten",
       "tolist", "astype", "dot", "cross", "reshape", "real", "imag", "conjugate", "conj", "split", "join", "upper",
       "lower", "strip", "replace", "rjust", "ljust", "zfill"}
BUILD = {"plot", "get_graph", "plot_parametric_curve", "get_parametric_curve", "plot_polar_graph", "plot_line_graph",
         "plot_implicit_curve", "plot_derivative_graph", "plot_antiderivative_graph", "get_area", "get_riemann_rectangles",
         "get_vertical_line", "get_horizontal_line", "get_h_line", "get_v_line", "get_lines_to_point",
         "get_vertical_lines_to_graph", "get_line_from_axis_to_point", "get_T_label", "get_secant_slope_group",
         "get_graph_label", "get_derivative_graph", "get_x_axis_label", "get_y_axis_label", "get_dot", "add_coordinates",
         "get_axis_labels", "add_tip", "create_tip"}
STYLE = {"set_color", "set_stroke", "set_fill", "set_opacity", "set_style", "scale", "shift", "move_to", "next_to",
         "rotate", "to_edge", "to_corner", "align_to", "set_z_index", "set_x", "set_y", "set_z", "set_width",
         "set_height", "stretch_to_fit_width", "stretch_to_fit_height", "arrange", "arrange_in_grid", "set_sheen",
         "add", "set_value", "set_background_stroke", "add_background_rectangle", "match_color", "match_width",
         "match_height", "match_x", "match_y", "match_style", "fade", "set_color_by_gradient", "set_color_by_tex",
         "set_colors_by_radial_gradient", "flip", "put_start_and_end_on", "center", "surround", "rotate_about_origin",
         "stretch", "scale_to_fit_width", "scale_to_fit_height", "set_shade_in_3d",
         "set",
         "add_to_back", "set_submobject_colors_by_gradient", "set_angle", "set_length",
         "fix_in_frame", "set_backstroke", "set_color_by_tex_to_color_map",
         "rescale_to_fit", "apply_matrix",
         "set_sheen_direction", "arrange_submobjects", "shift_onto_screen", "add_tip", "pop_tips", "insert", "remove"}
POINTS = {"points", "get_points", "get_all_points", "point_from_proportion", "get_anchors", "get_start_anchors",
          "get_end_anchors", "get_vertices", "get_nth_curve_points", "get_subcurve", "pointwise_become_partial",
          "get_anchors_and_handles", "get_points_defining_boundary", "proportion_from_point", "get_arc_length",
          "get_curve_functions", "get_nth_curve_function", "set_points", "set_points_as_corners", "set_points_smoothly",
          "append_points", "apply_function", "apply_complex_function", "apply_points_function_about_point", "insert_n_curves",
          "match_points", "interpolate", "align_points", "get_num_curves", "get_last_point", "get_points_defining_boundary",
          "get_end_anchors_center", "get_cell_sizes"}
MUTATE = {"append", "extend", "pop", "update", "clear", "setdefault", "add_updater", "remove_updater",
          "clear_updaters", "become", "increment_value", "set_value", "suspend_updating", "resume_updating", "__setitem__"}


def parse(path):
    try:
        return ast.parse(open(path, encoding="utf-8").read())
    except (OSError, SyntaxError, ValueError):
        return None


class Mod:
    def __init__(self, path, root):
        self.path, self.root = path, root
        self.tree = parse(path)
        self.defs, self.classes, self.imports = {}, {}, {}
        if self.tree is None:
            return
        for n in self.tree.body:
            if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)):
                self.defs[n.name] = n
            elif isinstance(n, ast.ClassDef):
                self.classes[n.name] = n
            elif isinstance(n, ast.ImportFrom) and n.module and n.level == 0 or isinstance(n, ast.ImportFrom) and n.level:
                mod = (n.module or "").split(".")[-1]
                for a in n.names:
                    self.imports[a.asname or a.name] = (mod, a.name)
        for n in ast.walk(self.tree):
            for ch in ast.iter_child_nodes(n):
                ch._parent = n


_mods = {}


def mod_for(path, root):
    if path not in _mods:
        _mods[path] = Mod(path, root)
    return _mods[path]


def sibling(m, modname):
    d = os.path.dirname(m.path)
    while True:
        p = os.path.join(d, modname + ".py")
        if os.path.exists(p):
            return mod_for(p, m.root)
        if os.path.abspath(d) == os.path.abspath(m.root) or d in ("", "/"):
            return None
        d = os.path.dirname(d)


def resolve_name(m, name, seen=0):
    """A module-level def or class reachable by `name` from module m (its own, or imported from a sibling)."""
    if name in m.defs:
        return m, m.defs[name]
    if name in m.classes:
        return m, m.classes[name]
    if name in m.imports and seen < 4:
        mod, orig = m.imports[name]
        s = sibling(m, mod)
        if s is not None and s.tree is not None:
            return resolve_name(s, orig, seen + 1)
    if seen < 4:  # star imports
        for n in (m.tree.body if m.tree else []):
            if isinstance(n, ast.ImportFrom) and any(a.name == "*" for a in n.names):
                s = sibling(m, (n.module or "").split(".")[-1])
                if s is not None and s.tree is not None and s is not m:
                    r = resolve_name(s, name, seen + 1)
                    if r:
                        return r
    return None


def class_chain(m, cname, depth=0):
    r = resolve_name(m, cname)
    if not r or not isinstance(r[1], ast.ClassDef) or depth > 6:
        return []
    mm, c = r
    out = [(mm, c)]
    for b in c.bases:
        if isinstance(b, ast.Name):
            out += class_chain(mm, b.id, depth + 1)
    return out


def method(chain, name):
    for mm, c in chain:
        for n in c.body:
            if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)) and n.name == name:
                return mm, n
    return None


def enclosing_fns(node):
    out, p = [], getattr(node, "_parent", None)
    while p is not None:
        if isinstance(p, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)):
            out.append(p)
        p = getattr(p, "_parent", None)
    return out


def local_def(fn, name):
    for n in ast.walk(fn):
        if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)) and n.name == name and n is not fn:
            return n
    for n in ast.walk(fn):  # name = lambda ...
        if isinstance(n, ast.Assign) and isinstance(n.value, ast.Lambda) and any(
                isinstance(t, ast.Name) and t.id == name for t in n.targets):
            return n.value
    return None


def params(fn):
    a = fn.args
    return {x.arg for x in a.posonlyargs + a.args + a.kwonlyargs} | ({a.vararg.arg} if a.vararg else set()) | (
        {a.kwarg.arg} if a.kwarg else set())


def is_redraw_call(n):
    if not isinstance(n, ast.Call):
        return False
    f = n.func
    return (isinstance(f, ast.Name) and f.id == "always_redraw" or
                                        isinstance(f, ast.Attribute) and f.attr == "always_redraw")


def root_name(e):
    while isinstance(e, (ast.Attribute, ast.Subscript, ast.Call)):
        e = e.func if isinstance(e, ast.Call) else e.value
    return e.id if isinstance(e, ast.Name) else None


def resolve_fn(m, chain, site, arg):
    """(module, FunctionDef|Lambda) the redraw calls, or (None, reason)."""
    if isinstance(arg, ast.Lambda):
        return m, arg
    if isinstance(arg, ast.Name):
        for fn in enclosing_fns(site):
            d = local_def(fn, arg.id)
            if d is not None:
                return m, d
            if not isinstance(fn, ast.Lambda) and arg.id in params(fn):
                return None, "redraw function passed in as a parameter"
        r = resolve_name(m, arg.id)
        if r and not isinstance(r[1], ast.ClassDef):
            return r
        return None, f"name `{arg.id}` not resolved"
    if isinstance(arg, ast.Attribute) and isinstance(arg.value, ast.Name) and arg.value.id in ("self", "cls"):
        r = method(chain, arg.attr)
        return r if r else (None, f"method `self.{arg.attr}` not found")
    if isinstance(arg, ast.Call):
        f = arg.func
        if isinstance(f, ast.Name) and f.id == "partial" or isinstance(f, ast.Attribute) and f.attr == "partial":
            return resolve_fn(m, chain, site, arg.args[0]) if arg.args else (None, "partial without a function")
        r = resolve_fn(m, chain, site, f)  # a factory: take the function it returns
        if r[0] is not None:
            fm, fn = r
            if isinstance(fn, ast.Lambda):
                return fm, fn.body if isinstance(fn.body, ast.Lambda) else (None, "factory lambda")
            for n in ast.walk(fn):
                if isinstance(n, ast.Return) and n.value is not None:
                    if isinstance(n.value, ast.Lambda):
                        return fm, n.value
                    if isinstance(n.value, ast.Name):
                        d = local_def(fn, n.value.id)
                        if d is not None:
                            return fm, d
            return None, "factory returns no function this reader sees"
        return r
    return None, f"redraw argument is a {type(arg).__name__}"


def assigned_names(fn):
    out = set()
    body = [fn.body] if isinstance(fn, ast.Lambda) else fn.body
    for st in body:
        for n in ast.walk(st):
            if isinstance(n, (ast.Name,)) and isinstance(n.ctx, ast.Store):
                out.add(n.id)
            elif isinstance(n, ast.arg):
                out.add(n.arg)
    return out | params(fn)


def varying(e, local_vary):
    for n in ast.walk(e):
        if isinstance(n, ast.Call):
            return True
        if isinstance(n, ast.Attribute) and root_name(n) not in PURE_MOD and not (
                isinstance(n.value, ast.Name) and n.value.id[:1].isupper()):
            return True
        if isinstance(n, ast.Name) and n.id in local_vary:
            return True
    return False


def shape_of(e, fn, m=None, depth=0):
    """The kind of object the redraw returns, coarse: the constructor at the root of a call chain (an author helper
    is followed to what it returns)."""
    if isinstance(e, ast.Call):
        f = e.func
        if isinstance(f, ast.Name) and f.id not in MOB and m is not None and depth < 4:
            d = None
            for efn in enclosing_fns(e) + ([fn] if not isinstance(fn, ast.Lambda) else []):
                d = local_def(efn, f.id)
                if d is not None:
                    break
            r = (m, d) if d is not None else resolve_name(m, f.id)
            if r and not isinstance(r[1], ast.ClassDef):
                inner = sorted({shape_of(x, r[1], r[0], depth + 1) for x in returned(r[1])})
                if inner:
                    return " | ".join(inner[:2])
        if isinstance(f, ast.Name):
            if f.id in ("VGroup", "Group", "VDict") and e.args:
                inner = sorted({shape_of(a, fn, m, depth + 1) for a in e.args if not isinstance(a, ast.Starred)})
                return f"{f.id}({', '.join(inner)})" if len(inner) <= 3 else f"{f.id}(...)"
            return f.id
        if isinstance(f, ast.Attribute):
            if f.attr in BUILD:
                return f"axes.{f.attr}"
            if f.attr in STYLE or f.attr == "copy":
                return shape_of(f.value, fn, m, depth + 1) + (".copy" if f.attr == "copy" else "")
            return f".{f.attr}()"
    if isinstance(e, ast.Name) and not isinstance(fn, ast.Lambda):
        for n in ast.walk(fn):
            if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == e.id for t in n.targets):
                return shape_of(n.value, fn, m, depth + 1)
        return "name"
    if isinstance(e, ast.IfExp):
        return shape_of(e.body, fn, m, depth + 1)
    return type(e).__name__


def empty_arm(e):
    """An arm that draws nothing: VGroup(), VMobject(), Group(), Mobject(), or an author helper called bare."""
    return isinstance(e, ast.Call) and not e.args and not e.keywords and (
        isinstance(e.func, ast.Name) and (e.func.id in ("VGroup", "VMobject", "Group", "Mobject") or e.func.id not in MOB))


def returned(fn):
    if isinstance(fn, ast.Lambda):
        return [fn.body]
    return [n.value for n in ast.walk(fn) if isinstance(n, ast.Return) and n.value is not None]


def classify(m, chain, fn, depth=0, seen=None, plotted=frozenset()):
    """Reasons: a set of (verdict, why). T when empty of B and U."""
    seen = set() if seen is None else seen
    if id(fn) in seen or depth > 6:
        return set()
    seen.add(id(fn))
    R = set()
    loc = assigned_names(fn)
    # names local to fn that hold a varying value (fixed point over plain assignments)
    lv = set()
    body = [fn.body] if isinstance(fn, ast.Lambda) else fn.body
    for _ in range(3):
        for st in body:
            for n in ast.walk(st):
                if isinstance(n, ast.Assign) and varying(n.value, lv):
                    lv |= {t.id for t in n.targets if isinstance(t, ast.Name)}
                elif isinstance(n, (ast.For, ast.comprehension)) and varying(n.iter, lv):
                    lv |= {t.id for t in ast.walk(n.target) if isinstance(t, ast.Name)}
    inner_params = set()
    for st in body:
        for n in ast.walk(st):
            if isinstance(n, ast.Lambda):
                inner_params |= params(n)
    for st in body:
        for n in ast.walk(st):
            if isinstance(n, (ast.Global, ast.Nonlocal)):
                R.add(("B", "Python state: global or nonlocal"))
            elif isinstance(n, (ast.Assign, ast.AugAssign, ast.AnnAssign)):
                tg = n.targets if isinstance(n, ast.Assign) else [n.target]
                for t in tg:
                    if isinstance(t, (ast.Attribute, ast.Subscript)):
                        r = root_name(t)
                        if r not in loc:
                            R.add(("B", "Python state: writes an outer object or container"))
            elif isinstance(n, (ast.If, ast.IfExp, ast.While)):
                if varying(n.test, lv):
                    tn = {x.id for x in ast.walk(n.test) if isinstance(x, ast.Name)}
                    if tn and tn <= (inner_params | plotted) and not any(isinstance(x, ast.Call) for x in ast.walk(n.test)):
                        R.add(("U", "branch inside a plotted function, on its variable"))
                    elif isinstance(n, ast.IfExp) and (empty_arm(n.body) or empty_arm(n.orelse)):
                        R.add(("B", "branch on a varying value: shows or hides (one arm empty)"))
                    else:
                        R.add(("B", "branch on a varying value"))
            elif isinstance(n, ast.Try):
                R.add(("B", "try/except in the redraw"))
            elif isinstance(n, (ast.For, ast.comprehension)):
                if varying(n.iter, lv):
                    R.add(("B", "loop whose count varies"))
            elif isinstance(n, ast.Attribute) and isinstance(n.ctx, ast.Load) and n.attr in POINTS:
                R.add(("B", f"points: .{n.attr}"))
            elif isinstance(n, ast.Call):
                f = n.func
                if isinstance(f, ast.Name):
                    nm = f.id
                    if nm in B_CTOR:
                        R.add(("B", f"points: {nm}"))
                    elif nm in MOB or nm in ANIM or nm in PURE_FN:
                        pass
                    elif nm in RANDOM:
                        R.add(("B", "Python state: randomness"))
                    elif nm in loc:
                        d = local_def(fn, nm) if not isinstance(fn, ast.Lambda) else None
                        if d is not None:
                            R |= classify(m, chain, d, depth + 1, seen)
                        else:
                            R.add(("U", "calls a local value"))
                    else:
                        r = None
                        for efn in enclosing_fns(fn):
                            d = local_def(efn, nm)
                            if d is not None:
                                r = (m, d)
                                break
                        r = r or resolve_name(m, nm)
                        if r is None:
                            R.add(("U", f"call to `{nm}` not resolved"))
                        elif isinstance(r[1], ast.ClassDef):
                            R.add(("U", f"author class `{nm}`"))
                        else:
                            R |= classify(r[0], chain, r[1], depth + 1, seen)
                elif isinstance(f, ast.Attribute):
                    a, rn = f.attr, root_name(f.value)
                    if rn in PURE_MOD or rn in ("np", "numpy"):
                        if a in RANDOM or "random" in ast.unparse(f):
                            R.add(("B", "Python state: randomness"))
                    elif rn == "random":
                        R.add(("B", "Python state: randomness"))
                    elif a in POINTS:
                        R.add(("B", f"points: .{a}()"))
                    elif a == "copy":
                        if rn in loc or isinstance(f.value, ast.Call):
                            pass
                        else:
                            R.add(("U", "copies a live object"))
                    elif a in MUTATE:
                        if rn not in loc and not isinstance(f.value, ast.Call):
                            R.add(("B", f"Python state: .{a} on an outer object"))
                    elif a in STYLE:
                        if rn not in loc and not isinstance(f.value, (ast.Call,)) and rn not in ("self",):
                            R.add(("B", f"Python state: .{a} on an outer object"))
                        elif rn == "self" and isinstance(f.value, ast.Attribute):
                            R.add(("B", f"Python state: .{a} on an outer object"))
                    elif a in POS or a in BUILD:
                        pass
                    elif rn in ("self", "cls") and isinstance(f.value, ast.Name):
                        r = method(chain, a)
                        if r:
                            R |= classify(r[0], chain, r[1], depth + 1, seen)
                        else:
                            R.add(("U", f"self.{a} not found"))
                    else:
                        R.add(("U", f"method .{a}"))
    # late binding: a free name of the redraw rebound later in an enclosing function (not a default argument)
    if depth == 0:
        free = {n.id for st in body for n in ast.walk(st) if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Load)
                } - loc
        for efn in enclosing_fns(fn)[:1]:
            if isinstance(efn, ast.Lambda):
                continue
            cnt = C.Counter()
            for n in ast.walk(efn):
                if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Store):
                    cnt[n.id] += 1
                    p = getattr(n, "_parent", None)
                    if isinstance(p, (ast.For, ast.comprehension)) and p.target is n:
                        cnt[n.id] += 1
            if any(cnt[x] > 1 for x in free):
                R.add(("L", "late-bound closure: a free name is rebound in the enclosing function"))
    return R


def verdict(R):
    if any(v == "B" for v, _ in R):
        return "B"
    if any(v == "U" for v, _ in R):
        return "U"
    return "T"


def plays_of(chain_fns):
    """Every self.play(...) call in the given functions."""
    for fn in chain_fns:
        for n in ast.walk(fn):
            if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == "play":
                yield fn, n


def anim_names(arg, target_names):
    """The animations in one play argument that name one of target_names: (anim name, how)."""
    out = []
    for n in ast.walk(arg):
        if isinstance(n, ast.Call):
            f = n.func
            nm = f.id if isinstance(f, ast.Name) else f.attr if isinstance(f, ast.Attribute) else None
            if nm in ANIM or (nm and nm[:1].isupper() and nm not in MOB):
                if n.args and root_name(n.args[0]) in target_names:
                    out.append(nm)
            if isinstance(f, ast.Attribute) and isinstance(f.value, ast.Attribute) and f.value.attr == "animate":
                if root_name(f.value.value) in target_names:
                    out.append(".animate")
            if isinstance(f, ast.Attribute) and isinstance(f.value, ast.Call) and isinstance(f.value.func, ast.Attribute) \
                    and f.value.func.attr == "animate" and root_name(f.value.func.value) in target_names:
                out.append(".animate")
    return out


def bound_name(site):
    p = getattr(site, "_parent", None)
    if isinstance(p, ast.Assign):
        t = p.targets[0]
        if isinstance(t, ast.Name):
            return t.id
        if isinstance(t, ast.Attribute):
            return t.attr
    return None


def groups_holding(fn, name):
    """Names bound to a VGroup/Group/VDict call (or list) whose arguments include `name`, transitively."""
    names, grew = {name}, True
    while grew:
        grew = False
        for n in ast.walk(fn):
            if isinstance(n, ast.Assign) and isinstance(n.targets[0], (ast.Name, ast.Attribute)):
                tgt = n.targets[0].id if isinstance(n.targets[0], ast.Name) else n.targets[0].attr
                if tgt in names:
                    continue
                v = n.value
                if isinstance(v, (ast.Call, ast.List, ast.Tuple)):
                    args = v.args if isinstance(v, ast.Call) else v.elts
                    if any(root_name(a) in names or isinstance(a, ast.Name) and a.id in names for a in args):
                        names.add(tgt)
                        grew = True
            if isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute) and n.func.attr == "add" and \
                    any(isinstance(a, (ast.Name, ast.Attribute)) and (getattr(a, "id", None) or getattr(a, "attr", None))
                        in names for a in n.args):
                r = n.func.value
                r = r.id if isinstance(r, ast.Name) else r.attr if isinstance(r, ast.Attribute) else None
                if r and r not in names and r != "self":
                    names.add(r)
                    grew = True
    return names


def scene_sites(video, unit, scene):
    src = os.path.join(REFROOT, video, "source")
    path = os.path.join(src, unit)
    m = mod_for(path, src)
    if m.tree is None:
        return None, "source not parsed"
    chain = class_chain(m, scene)
    if not chain:
        return None, "scene class not found"
    fns = [(mm, n) for mm, c in chain for n in c.body if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef))]
    # module-level helpers reachable by name from the class's methods
    todo, seen = list(fns), {id(n) for _, n in fns}
    while todo:
        mm, fn = todo.pop()
        for n in ast.walk(fn):
            if isinstance(n, ast.Call) and isinstance(n.func, ast.Name):
                r = resolve_name(mm, n.func.id)
                if r and not isinstance(r[1], ast.ClassDef) and id(r[1]) not in seen:
                    seen.add(id(r[1]))
                    fns.append(r)
                    todo.append(r)
                elif r and isinstance(r[1], ast.ClassDef) and r[1].name not in MOB:
                    for mm2, c2 in class_chain(r[0], r[1].name):
                        for n2 in c2.body:
                            if isinstance(n2, ast.FunctionDef) and id(n2) not in seen:
                                seen.add(id(n2))
                                fns.append((mm2, n2))
                                todo.append((mm2, n2))
    sites = []
    for mm, fn in fns:
        for n in ast.walk(fn):
            if is_redraw_call(n) and n.args:
                r = resolve_fn(mm, chain, n, n.args[0])
                site = {"file": os.path.relpath(mm.path, src), "line": n.lineno}
                if r[0] is None:
                    site.update(verdict="U", reasons=[["U", r[1]]], shape=None)
                else:
                    R = classify(r[0], chain, r[1])
                    rets = returned(r[1]) if isinstance(r[1], (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)) else []
                    shp = sorted({shape_of(e, r[1], r[0]) for e in rets})
                    site.update(verdict=verdict(R), reasons=sorted([list(x) for x in R]),
                                shape=" | ".join(shp[:3]) if shp else None)
                # the plays that name the object it makes
                name = bound_name(n)
                encl = next((e for e in enclosing_fns(n) if isinstance(e, (ast.FunctionDef, ast.AsyncFunctionDef))), None)
                anims = []
                if name and encl is not None:
                    holders = groups_holding(encl, name)
                    for _, p in plays_of([encl]):
                        for a in p.args:
                            anims += anim_names(a, holders)
                    # returned from a helper: the caller's plays are not followed (counted as `returned`)
                site["bound"] = name
                site["plays"] = sorted(C.Counter(anims).items())
                sites.append(site)
    return sites, None


scenes = json.load(open(SCENES))["default"]
cp = json.load(open(COPIES))
kept = {tuple(x) for x in cp["kept"]}
target = [tuple(k.split("|")) for k, v in scenes.items() if v["first"] == "MANIM_IDIOM:always-redraw"]
# every scene the class fires on is classified too (the cover's traced-lift variant needs them); the tables are of
# `target` unless they say otherwise
fires = [tuple(k.split("|")) for k, v in scenes.items() if "MANIM_IDIOM:always-redraw" in v["fires"]]


def fmt(keys):
    keys = set(keys)
    return f"{len(keys & kept)} [{len(keys)}]"


rows, per_scene, problems = [], {}, {}
all_sites = {}
for k in sorted(fires):
    s, why = scene_sites(*k)
    all_sites["|".join(k)] = None if s is None else [x["verdict"] for x in s]
for k in sorted(target):
    s, why = scene_sites(*k)
    if s is None:
        problems["|".join(k)] = why
        continue
    per_scene[k] = s
    for x in s:
        rows.append({"scene": "|".join(k), "distinct": k in kept, **x})

with open(os.path.join(OUTDIR, "sites.jsonl"), "w") as f:
    for r in rows:
        f.write(json.dumps(r) + "\n")

L = ["# The always_redraw lift, sized: a shape match", "",
     "Population: the core scenes whose first refusal at b60c79f4b is `MANIM_IDIOM:always-redraw` (P1's census, "
     f"default clock): {fmt(target)} (distinct [files]). Scenes whose source this reader could not place: "
     f"{len(problems)} {sorted(set(problems.values()))}.", ""]
sv = {k: [x["verdict"] for x in s] for k, s in per_scene.items()}
cls = {"all T": [k for k, v in sv.items() if v and all(x == "T" for x in v)],
       "some B": [k for k, v in sv.items() if "B" in v],
       "no B, some U": [k for k, v in sv.items() if v and "B" not in v and "U" in v],
       "no site found": [k for k, v in sv.items() if not v]}
def soft(x):
    return x["verdict"] == "T" or x["verdict"] == "B" and all(
        w.startswith("branch on a varying value: shows or hides") for v, w in x["reasons"] if v == "B") and not any(
        v == "U" for v, _ in x["reasons"])


cls["all T, a show-or-hide select admitted"] = [k for k, s in per_scene.items() if s and all(soft(x) for x in s)]
late = [k for k, s in per_scene.items() if s and all(x["verdict"] == "T" for x in s) and any(
    r[0] == "L" for x in s for r in x["reasons"])]
L += ["## Per scene", "", "| scenes | count |", "|---|---|"] + [f"| {c} | {fmt(v)} |" for c, v in cls.items()]
L += ["", f"Of the all-T scenes, {fmt(late)} hold a site whose redraw reads a name the enclosing function rebinds "
      "later (late binding): Python state in the strict reading, kept T here because the redraw itself is pure.", ""]
sc = C.Counter(x["verdict"] for x in rows)
scd = C.Counter(x["verdict"] for x in rows if x["distinct"])
L += ["## Per site", "", "| verdict | sites in distinct scenes [all files] |", "|---|---|"] + [
    f"| {v} | {scd[v]} [{sc[v]}] |" for v in ("T", "B", "U")]
why = C.Counter()
whyd = C.Counter()
for x in rows:
    if x["verdict"] == "T":
        continue
    for v, w in x["reasons"]:
        if v == x["verdict"]:
            why[(v, w.split(":")[0] if w.startswith("points") else w)] += 1
            if x["distinct"]:
                whyd[(v, w.split(":")[0] if w.startswith("points") else w)] += 1
L += ["", "Reasons (a site may have several; distinct [all]):", "", "| verdict | reason | sites |", "|---|---|---|"]
for (v, w), n in sorted(why.items(), key=lambda t: -t[1])[:30]:
    L.append(f"| {v} | {w} | {whyd[(v, w)]} [{n}] |")
shp = C.Counter(x["shape"] for x in rows if x["verdict"] == "T")
shpd = C.Counter(x["shape"] for x in rows if x["verdict"] == "T" and x["distinct"])
L += ["", "## The most common T shapes", "", "| shape | T sites, distinct [all] |", "|---|---|"]
for s, n in sorted(shpd.items(), key=lambda t: -t[1])[:12]:
    L.append(f"| `{s}` | {n} [{shp[s]}] |")
# frozen-redraw: sites whose object a play names
under = [x for x in rows if x["plays"]]
an = C.Counter()
and_ = C.Counter()
for x in under:
    for a, _ in x["plays"]:
        an[a] += 1
        if x["distinct"]:
            and_[a] += 1
sc_under = {tuple(x["scene"].split("|")) for x in under}
L += ["", "## always_redraw objects under their own play", "",
      f"Sites whose object (bound to a name, directly or through a group variable holding it) a `self.play` in the "
      f"same function animates: {sum(1 for x in under if x['distinct'])} [{len(under)}] of "
      f"{sum(1 for x in rows if x['distinct'])} [{len(rows)}] sites, in {fmt(sc_under)} scenes. By verdict: "
      + ", ".join(f"{v} {sum(1 for x in under if x['verdict'] == v and x['distinct'])} "
                  f"[{sum(1 for x in under if x['verdict'] == v)}]" for v in ("T", "B", "U"))
      + f". Sites not bound to a name (returned or passed straight on): "
        f"{sum(1 for x in rows if not x['bound'] and x['distinct'])} [{sum(1 for x in rows if not x['bound'])}]; their "
        "plays are not followed.", "", "| animation | sites, distinct [all] |", "|---|---|"]
for a, n in sorted(and_.items(), key=lambda t: -t[1])[:15]:
    L.append(f"| {a} | {n} [{an[a]}] |")
open(os.path.join(OUTDIR, "redraw.md"), "w").write("\n".join(L) + "\n")
fz = [k for k in fires if all_sites.get("|".join(k)) and all(v == "T" for v in all_sites["|".join(k)])]
L += ["", f"Over every scene the class fires on ({fmt(fires)}), not only those it refuses first: all T {fmt(fz)}."]
open(os.path.join(OUTDIR, "redraw.md"), "w").write("\n".join(L) + "\n")
json.dump({"problems": problems, "per_scene": {"|".join(k): v for k, v in sv.items()}, "fires": all_sites}, open(
    os.path.join(OUTDIR, "redraw.json"), "w"), indent=0)
print("\n".join(L))
