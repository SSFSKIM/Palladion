"""held4 (V10 for C3, 2026-12-13): head 1's admission and its other refusals of an updater, mirrored on Manim objects in a
run of each core scene through the pinned release; not a compile through the SDK. held3.py's record (every updater
wrapped, its writes fingerprinted with their routes, its reads observed, its carrier's kind and place, kept Python state,
every item of every play whatever its flag), with what head 1's deciders at the head named in DECIDERS read besides:

- clause 1: an updater that is a method bound to a handle or an author's object; an identity test of its first
  parameter against a name holding the carrier (`_admit_together`'s parted traces, `_parted` under a live play);
- clause 2: the carrier's class ancestry (an author subclass of Group or VGroup is nodeless, as Group and VGroup are);
- clause 3: what the capture meets at the compile, walked as `_Capture.value` walks it (globals the code names, closure
  cells, defaults, a function's attributes, an author's functions in turn, containers' items, tuples, bound methods,
  partials, a builtin method's receiver, a callable on a handle's attribute that is not Manim's own method), each value
  classed as `_mutable` and `_unsteppable` class it, with Manim's own modules standing for palladion's as the library;
  a handle's own attribute holding a container or an array (`view_held`; by name, finding 4); a closure that reaches
  its own function again through cells alone; a draw or a read of the clock during a step; a schedule verb
  (`add_updater`, `remove_updater`, `clear_updaters`, `suspend_updating`, `resume_updating`) called in a step
  (`_refuse_in_step`, which head 1 refuses under clause 3);
- clause 4: a handle's plain attribute the code names that is not a callable, an expression, a handle or None
  (`_classified`; static, from the code and the handles it reaches); `type(m)` or `m.__class__` on a view (`_typed`);
- clause 5: each hold tagged as the final walk reads it (`_walked`: a known leaf, `_MANIM_LEAVES` or `.animate`,
  suspends only where its flag is on; anything else, a group, a wrapper, an author's class, whatever its flag), with
  its span, whether it is a lagged group, and whether it introduces its object (for `_held_by`'s unread holds); a
  carrier's updaters stateful together (`_admit_together`);
- the refusals outside the clauses the release can see: a morph over the carrier across its play (`_refuse_transform`),
  reads of what a morph or a fade draws (`_check_drawn`), `call_updater=True` after the scene starts (an `AddUpdater`
  item), a schedule verb inside a play outside any step (an item outside the root Sequential, `_placed`), two updaters
  of different carriers writing one object (`_refuse_two`, and `_refuse_stale` inside it), a stateful write over its
  carrier's exit and return (`_refuse_return`), an animation beside an updater writing what it writes with nothing
  holding the updater (`beside`, which head 1 raises as a refusal), a live play moving an axis of translation the
  updater passes through (`_refuse_passed`), a stateless window ending while its carrier is off the scene with the
  carrier on after (`_refuse_stranded`), and an ancestor left suspended (`_refuse_blocked`).
Clause 6 (`.at`/`.until` on the timeline) cannot fire on a Manim scene: Manim's timeline has no pins, and the release's
spelling of a pin is a wait, which the SDK's spelling of the same scene is too. Run by drive-reads.py (mode `held4`).

    python -I held4.py WORK MEDIA MODULE OUT full [SCENE ...]

One `held4` line per scene."""
import collections as C, hashlib, importlib.util, json, os, pathlib, socket, subprocess, sys

WORK, MEDIA, MODULE, OUT, MODE = sys.argv[1:6]
WORK_DIRS = tuple({os.path.abspath(WORK) + os.sep, os.path.realpath(WORK) + os.sep})
ONLY = set(sys.argv[6:])
TEX_PROGRAMS = {"latex", "xelatex", "lualatex", "pdflatex", "dvisvgm"}


def _no_network(*a, **k):
    raise OSError("the instrument has no network")


socket.socket = type("socket", (), {"__init__": _no_network})
socket.create_connection = socket.getaddrinfo = socket.gethostbyname = _no_network
_popen = subprocess.Popen


class Popen(_popen):
    def __init__(self, args, *a, **k):
        first = args if isinstance(args, str) else args[0]
        if pathlib.Path(str(first).split()[0]).name not in TEX_PROGRAMS:
            raise OSError("the instrument starts no program but TeX")
        super().__init__(args, *a, **k)


subprocess.Popen = Popen
os.system = os.popen = lambda *a, **k: (_ for _ in ()).throw(OSError("the instrument starts no program"))
# the owner's scene checks end the process on a clipped text (`os._exit(1)`, their never-hang rule): here that ends the
# scene, recorded as its error, and the unit's later scenes still run
os._exit = lambda code=0: (_ for _ in ()).throw(SystemExit(f"os._exit({code}) from the scene's own check"))

import numpy as np  # noqa: E402
import manim  # noqa: E402
from manim import config  # noqa: E402
assert manim.__version__ == "0.20.1"
from manim.animation.animation import Animation  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402
import manim.animation.updaters.mobject_update_utils as MUU  # noqa: E402

# Re-pointing at a later head: DECIDERS, MANIM_LEAVES (`_MANIM_LEAVES`), MORPH_PLAY_AND_AFTER and MORPH_PLAY
# (`drawn_elsewhere()` of palladion's morphs), MORPHS (`_is_transform`), FADES (`compiler.writers(x, "opacity")`),
# VERBS (`_refuse_in_step`), and held4_summary.py's kinds.
DECIDERS = "python/palladion/animation/updaters.py at 1716b4b70"
MANIM_LEAVES = frozenset({
    "Add", "AddTextLetterByLetter", "ApplyComplexFunction", "ApplyFunction", "ApplyMatrix", "ApplyMethod",
    "ApplyPointwiseFunction", "ApplyPointwiseFunctionToCenter", "ApplyWave", "ChangeDecimalToValue",
    "ChangingDecimal", "ClockwiseTransform", "ComplexHomotopy", "CounterclockwiseTransform", "Create",
    "CyclicReplace", "DrawBorderThenFill", "FadeIn", "FadeOut", "FadeToColor", "FadeTransform", "FadeTransformPieces",
    "FocusOn", "GrowArrow", "GrowFromCenter", "GrowFromEdge", "GrowFromPoint", "Homotopy", "Indicate",
    "MaintainPositionRelativeTo", "MoveAlongPath", "MoveToTarget", "PhaseFlow", "RemoveTextLetterByLetter",
    "ReplacementTransform", "Restore", "Rotate", "Rotating", "ScaleInPlace", "ShowIncreasingSubsets", "ShowPartial",
    "ShowPassingFlash", "ShowSubmobjectsOneByOne", "ShrinkToCenter", "SmoothedVectorizedHomotopy",
    "SpinInFromNothing", "SpiralIn", "Swap", "Transform", "TransformAnimations", "TransformFromCopy",
    "TypeWithCursor", "Uncreate", "UntypeWithCursor", "Unwrite", "UpdateFromAlphaFunc", "UpdateFromFunc", "Wait",
    "Wiggle", "Write", "_MethodAnimation"})  # `_MethodAnimation`: Manim's `.animate`, the SDK's AnimationBuilder
# Manim's Transform is the SDK's ReplacementTransform (`P.Transform` builds one); both draw the source through the
# target during the play and after it; TransformFromCopy draws its target from the source's place during the play;
# TransformMatchingShapes and TransformMatchingTex their matched parts during the play
MORPH_PLAY_AND_AFTER = {"Transform", "ReplacementTransform", "ClockwiseTransform", "CounterclockwiseTransform"}
MORPH_PLAY = {"TransformFromCopy", "TransformMatchingShapes", "TransformMatchingTex"}
MORPHS = MORPH_PLAY_AND_AFTER | MORPH_PLAY | {"FadeTransform", "FadeTransformPieces"}  # `_is_transform`
FADES = {"FadeIn", "FadeOut", "FadeTransform", "FadeTransformPieces"}  # what writes a node's opacity
VERBS = ("add_updater", "remove_updater", "clear_updaters", "suspend_updating", "resume_updating")
NODELESS_BASES = ("Group", "VGroup", "Mobject", "VMobject")
# `_refuse_passed` (`_play_moves`): the axes of its object's translation a live leaf moves, measured from a Transform's
# start against its target; a change of size moves every axis (palladion's scale about the centre moves translation,
# C3's finding 8); a leaf in NO_MOVE draws without moving; any other leaf moves every axis
NO_MOVE = {"Create", "Uncreate", "Write", "Unwrite", "DrawBorderThenFill", "ShowPartial", "ShowPassingFlash",
           "ShowIncreasingSubsets", "ShowSubmobjectsOneByOne", "AddTextLetterByLetter", "RemoveTextLetterByLetter",
           "Wait", "Add", "ChangingDecimal", "ChangeDecimalToValue", "TypeWithCursor", "UntypeWithCursor"}
# what each setter sets of its object's translation (`Write.through` is the rest); the others read their arguments
SETS = {"set_x": (0,), "set_y": (1,), "set_z": (2,), "match_x": (0,), "match_y": (1,), "match_z": (2,)}
SETTERS = ("set_x", "set_y", "set_z", "match_x", "match_y", "match_z", "set_coord", "match_coord", "align_to", "move_to",
           "shift", "next_to", "to_edge", "to_corner", "center")

out = open(OUT, "a")
S = {}
ALIVE = []  # every object an id is taken of, kept alive so no id is reused within a scene


def reset(name):
    S.clear()
    S.update(name=name, frame=0, play=0, ups={}, by_owner={}, plays=[], sus_all=[], errors=C.Counter(), scene=None,
             inplay=False, verbs_inplay=[], morphs=[], late_call=[], sus_events=[], sus_objs={}, fn2uid={},
             sdepth=0)
    ALIVE.clear()


def flush():
    pass


def _fp(m):
    h = hashlib.blake2b(digest_size=10)
    for a in ("points", "fill_rgbas", "stroke_rgbas"):
        v = getattr(m, a, None)
        if isinstance(v, np.ndarray):
            h.update(str(v.shape).encode())
            h.update(np.ascontiguousarray(v).tobytes())
    h.update(repr(getattr(m, "stroke_width", None)).encode())
    return h.digest()


def _mobs(v):
    if isinstance(v, manim.Mobject):
        return [v]
    if isinstance(v, (list, tuple)):
        return [x for x in v if isinstance(x, manim.Mobject)]
    return []


_BASE_ATTRS = set(vars(manim.VMobject())) | set(vars(manim.Mobject())) | set(vars(manim.ValueTracker()))
_SCALARS = (int, float, bool, str, type(None), complex)


def _shallow(v, depth=0):
    """A shallow value of captured Python state: scalars by value, Mobjects and other objects by identity."""
    if isinstance(v, _SCALARS) or isinstance(v, np.generic):
        return repr(v)
    if isinstance(v, manim.Mobject):
        return ("m", id(v))
    if isinstance(v, np.ndarray):
        return ("a", v.shape, hashlib.blake2b(np.ascontiguousarray(v).tobytes(), digest_size=8).digest())
    if depth:
        return ("o", id(v))
    if isinstance(v, (list, tuple)):
        return (type(v).__name__, len(v), tuple(_shallow(x, 1) for x in v[:200]))
    if isinstance(v, (set, frozenset)):
        return ("s", len(v), frozenset(_shallow(x, 1) for x in list(v)[:200]))
    if isinstance(v, dict):
        return ("d", len(v), tuple((repr(k), _shallow(x, 1)) for k, x in list(v.items())[:200]))
    try:
        d = vars(v)
    except TypeError:
        return ("o", id(v))
    return ("v", tuple((k, _shallow(x, 1)) for k, x in list(d.items())[:200] if not isinstance(x, manim.Mobject)))


def _state_info(f):
    """Kept Python state: the code's own stores (a rebound cell or global, an attribute stored that a Mobject does
    not have) and the captured non-Mobject values, defaults and function attributes, snapshotted per call."""
    code = getattr(f, "__code__", None)
    static = set()
    vals = []
    if code is not None:
        import dis
        for ins in dis.get_instructions(code):
            if ins.opname == "STORE_DEREF":
                static.add("cell rebound")
            elif ins.opname == "STORE_GLOBAL":
                static.add("global written")
            elif ins.opname == "STORE_ATTR" and ins.argval not in _BASE_ATTRS:
                static.add("attribute stored")
        for c in (getattr(f, "__closure__", None) or ()):
            try:
                vals.append(c.cell_contents)
            except ValueError:
                pass
        g = getattr(f, "__globals__", {})
        vals += [g[n] for n in code.co_names if n in g]
    vals += list(getattr(f, "__defaults__", None) or ()) + list((getattr(f, "__kwdefaults__", None) or {}).values())
    vals += [v for k, v in vars(f).items() if not k.startswith("_held")] if hasattr(f, "__dict__") else []
    vals = [v for v in vals if not (isinstance(v, (type, manim.Mobject)) or callable(v)
                                    or type(v).__name__ == "module" or isinstance(v, _SCALARS))]
    return sorted(static), vals


def _code_info(f):
    code = getattr(f, "__code__", None)
    if code is None:
        return None, False, [], []
    params = code.co_varnames[:code.co_argcount]
    first = params[0] if params else None
    import dis
    reads_param = any(ins.opname.startswith("LOAD_FAST") and ins.argval == first for ins in dis.get_instructions(code)) \
        if first else False
    direct, attr = [], []

    def reach(v):  # a captured Mobject (direct), or the Mobjects one attribute away from a captured non-Mobject
        if isinstance(v, manim.Mobject) or isinstance(v, (list, tuple)):
            direct.extend(_mobs(v))
            return
        try:
            attr.extend(m for a in vars(v).values() for m in _mobs(a))
        except TypeError:
            pass
    for c in (getattr(f, "__closure__", None) or ()):
        try:
            reach(c.cell_contents)
        except ValueError:
            pass
    g = getattr(f, "__globals__", {})
    for n in code.co_names:
        if n in g and not isinstance(g[n], type) and not callable(g[n]):
            reach(g[n])
    return first, reads_param, direct, attr


def _candidates(owner, info):
    first, reads_param, direct, attr = info
    routes = {}

    def add(objs, r):
        for o in objs:
            for m in o.get_family():
                routes.setdefault(id(m), [m, set()])[1].add(r)
    if reads_param:
        add([owner], "argument, family")
        add([v for v in vars(owner).values() for v in _mobs(v)], "argument, attribute")
    add(direct, "captured, direct")
    add(attr, "captured, attribute")
    if not reads_param:
        add([owner], "owner, not read")
    return routes


def _kind(m):
    if isinstance(m, manim.ValueTracker):
        return "tracker"
    if len(m.__dict__.get("points", ())):
        return "own geometry"
    return "collection" if m.submobjects else "empty"


def _in_scene(m):
    sc = S.get("scene")
    if sc is None:
        return "no scene yet"
    key = (S["frame"], S["play"], len(sc.mobjects))
    if S.get("fam_key") != key:
        S["fam_key"], S["fam_ids"] = key, {id(x) for x in sc.get_mobject_family_members()}
    return "in the scene" if id(m) in S["fam_ids"] else "not in the scene"


_add_updater, _remove_updater = manim.Mobject.add_updater, manim.Mobject.remove_updater


def _verb(name):
    c = S.get("call")
    if c is not None and c.get("rec") is not None:
        c["rec"]["verbs_step"].add(name)
    elif S.get("inplay") and S.get("call") is None and sys._getframe(2).f_code.co_filename.startswith(WORK_DIRS):
        f, site = sys._getframe(2), "?"  # the author's own call (Manim's begin and clean-up suspend and resume)
        while f is not None:
            if f.f_code.co_filename.startswith(WORK_DIRS):
                site = f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
                break
            f = f.f_back
        S["verbs_inplay"].append((name, site, S["play"]))


def _ancestry(cls):
    """(the nearest Manim base class's name, whether the class is the author's)."""
    author = (getattr(sys.modules.get(cls.__module__), "__file__", None) or "").startswith(WORK_DIRS)
    for b in cls.__mro__:
        if (b.__module__ or "").startswith("manim"):
            return b.__name__, author
    return "?", author


def add_updater(self, update_function, index=None, call_updater=False):
    _verb("add_updater")
    f = sys._getframe(1)  # who called add_updater: the author's own call, or a library helper (named)
    added_by = "author" if f.f_code.co_filename.startswith(WORK_DIRS) else \
        f"{os.path.basename(f.f_code.co_filename)}:" + (type(f.f_locals.get("self")).__name__ + ".__init__"
                                                        if f.f_code.co_name == "__init__" else f.f_code.co_name)
    try:
        timed = "dt" in __import__("inspect").signature(update_function).parameters
    except (TypeError, ValueError):
        timed = False
    if getattr(update_function, "_held_wrapped", False):
        return _add_updater(self, update_function, index=index, call_updater=call_updater)
    info = _code_info(update_function)
    uid = len(S["ups"])
    code = getattr(update_function, "__code__", None)
    site = (f"{os.path.relpath(code.co_filename, WORK) if code.co_filename.startswith(WORK_DIRS) else os.path.basename(code.co_filename)}"
            f":{code.co_firstlineno}") if code else type(update_function).__name__
    if code and not code.co_filename.startswith(WORK_DIRS):  # a library wrapper (always_redraw): the author's function
        for c in (getattr(update_function, "__closure__", None) or ()):
            try:
                inner = getattr(c.cell_contents, "__code__", None)
            except ValueError:
                continue
            if inner is not None and inner.co_filename.startswith(WORK_DIRS):
                site = f"{os.path.relpath(inner.co_filename, WORK)}:{inner.co_firstlineno} (via {site})"
                break
    rec = {"uid": uid, "owner": id(self), "owner_obj": self, "owner_fam": {id(m) for m in self.get_family()},
           "added_at_play": S["play"], "owner_class": type(self).__name__, "site": site, "reads_param": info[1],
           "calls": 0, "copy_calls": 0, "writes": {}, "copy_writes": {}, "timed": timed, "read_nothing": 0, "incidental": 0, "added_by": added_by,
           "reads": {}, "kinds": C.Counter(), "in_scene": C.Counter(), "pystate": set(),
           "fn": update_function, "verbs_step": set(), "draws": set(), "reads_t": set(), "opacity_t": set(),
           "presence": [], "removed_at_play": None, "removed": None, "sets": {},
           "bound": type(update_function).__name__ == "method" and (
               isinstance(update_function.__self__, manim.Mobject) or _author_obj(update_function.__self__)),
           "ancestry": _ancestry(type(self)), "late_call": bool(call_updater) and S["play"] > 0}
    static, svals = _state_info(update_function)
    rec["pystate"] |= set(static)
    ALIVE.extend(self.get_family())
    S["ups"][uid] = rec
    S["by_owner"].setdefault(id(self), []).append(uid)
    S["fn2uid"][id(update_function)] = uid
    ALIVE.append(self)
    orig_owner = self

    def call(m, dt):
        prev, S["call"] = S.get("call"), {"fam": {id(x) for x in m.get_family()}, "r": {}, "i": 0, "rec": rec, "arg": m}
        try:
            return update_function(m, dt) if timed else update_function(m)
        finally:
            c, S["call"] = S["call"], prev
            seen = c["r"]
            rec["incidental"] += c["i"]
            if not seen:
                rec["read_nothing"] += 1
            for o, fam in seen.values():
                for x in (o.get_family() if fam else [o]):
                    if id(x) not in rec["reads"]:
                        rec["reads"][id(x)] = x
                        ALIVE.append(x)

    global CALL_CODE
    CALL_CODE = call.__code__

    def wrapper(m, dt=0):
        outer, S["call"] = S.get("call"), None  # an updater run from inside another's call: fingerprints read nothing
        try:
            return _wrapped(m, dt)
        finally:
            S["call"] = outer

    def _wrapped(m, dt):
        on_orig = m is orig_owner
        if on_orig:
            try:
                rec["kinds"][_kind(m)] += 1
                rec["in_scene"][_in_scene(m)] += 1
            except Exception as ex:  # noqa: BLE001
                S["errors"]["kind " + type(ex).__name__] += 1
        try:
            sv0 = [_shallow(v) for v in svals] if svals else None
        except Exception as ex:  # noqa: BLE001
            S["errors"]["pystate " + type(ex).__name__] += 1
            sv0 = None
        try:
            routes = _candidates(m, info)
            before = {k: _fp(v[0]) for k, v in routes.items()}
        except Exception as ex:  # noqa: BLE001
            S["errors"]["candidates " + type(ex).__name__] += 1
            return call(m, dt)
        r = call(m, dt)
        if sv0 is not None:
            try:
                if [_shallow(v) for v in svals] != sv0:
                    rec["pystate"].add("captured value changed")
            except Exception as ex:  # noqa: BLE001
                S["errors"]["pystate " + type(ex).__name__] += 1
        rec["calls" if on_orig else "copy_calls"] += 1
        tgt = rec["writes" if on_orig else "copy_writes"]
        for k, (obj, rs) in routes.items():
            try:
                if _fp(obj) != before[k]:
                    ALIVE.append(obj)
                    e = tgt.setdefault(k, {"class": type(obj).__name__, "routes": set(), "calls": 0})
                    e["routes"] |= rs
                    e["calls"] += 1
            except Exception as ex:  # noqa: BLE001
                S["errors"]["fingerprint " + type(ex).__name__] += 1
        return r
    if not timed:
        _w = wrapper

        def wrapper(m):
            return _w(m)
    wrapper._held_wrapped = True
    wrapper._held_orig = update_function
    S.setdefault("w2o", {})[id(update_function)] = wrapper
    return _add_updater(self, wrapper, index=index, call_updater=call_updater)


def _removed(uid):
    """`_refuse_stranded`: where an updater's window ends, whether its carrier is on the scene's lists then."""
    r = S["ups"].get(uid)
    if r is not None and r["removed"] is None:
        r["removed"] = (S["play"], _in_scene(r["owner_obj"]) == "in the scene")


def _author_caller(depth=2):
    return sys._getframe(depth).f_code.co_filename.startswith(WORK_DIRS)


def remove_updater(self, update_function):
    _verb("remove_updater")
    if S.get("call") is None and _author_caller():
        uid = S["fn2uid"].get(id(update_function))
        if uid is not None and S["ups"][uid]["owner"] == id(self):
            _removed(uid)
    w = S.get("w2o", {}).get(id(update_function))
    if w is not None:
        _remove_updater(self, w)
    return _remove_updater(self, update_function)


manim.Mobject.add_updater = add_updater


# ---- reads inside an updater call (reads5's getters and `.points`); the fingerprints run outside a call
CALL_CODE = None


def _incidental(c, o, f):
    """A read of the carrier's own family made inside a library method the updater called on its own family (`set_y`
    reading the centre it moves, `next_to` reading its own extent): Manim's implementation, not the author's read."""
    if id(o) not in c["fam"]:
        return False
    prev = None
    while f is not None:
        if f.f_code.co_filename.startswith(WORK_DIRS) or (f.f_back is not None and f.f_back.f_code is CALL_CODE):
            break
        prev, f = f, f.f_back
    if f is None or prev is None:
        return False
    slf = prev.f_locals.get("self")
    name = prev.f_code.co_name
    return (slf is not None and id(slf) in c["fam"] and name not in GETTER_NAMES and not name.startswith("get_")
            and name not in ("width", "height", "depth") and name not in RELATIVE)


# a method whose result depends on the receiver's prior state: its read of its own receiver is the author's
RELATIVE = {"shift", "rotate", "rotate_about_origin", "scale", "stretch", "flip", "apply_function", "apply_matrix",
            "apply_complex_function", "apply_points_function_about_point", "apply_function_to_position",
            "apply_function_to_submobject_positions", "increment_value", "wag", "add_points_as_corners",
            "add_line_to", "add_smooth_curve_to", "add_cubic_bezier_curve_to", "append_points", "fade",
            "set_opacity_by_tex"}


def _note(c, o, fam, f, name=None):
    if _incidental(c, o, f):
        c["i"] += 1
        return
    if id(o) not in c["r"] or fam:
        c["r"][id(o)] = (o, fam)
    rec = c.get("rec")
    if rec is not None:
        key = (S["play"], S["inplay"])
        for x in (o.get_family() if fam else [o]):
            rec["reads_t"].add((key, id(x)))
        if name in ("get_fill_opacity", "get_stroke_opacity"):
            rec["opacity_t"].add((key, id(o)))


def _read_hook(orig, name=None):
    def w(self, *a, **k):
        c = S.get("call")
        if c is not None and not S.get("depth"):
            _note(c, self, True, sys._getframe(1), name)
            S["depth"] = 1
            try:
                return orig(self, *a, **k)
            finally:
                S["depth"] = 0
        return orig(self, *a, **k)
    return w


GETTERS = {manim.Mobject: ("get_critical_point", "get_coord", "get_points_defining_boundary", "length_over_dim",
                           "get_start", "get_end", "point_from_proportion", "get_all_points", "get_start_and_end",
                           "get_color", "get_boundary_point", "get_center"),
           manim.VMobject: ("get_fill_opacity", "get_stroke_opacity", "get_fill_color", "get_stroke_color",
                            "get_fill_rgbas", "get_stroke_rgbas", "get_color", "get_start", "get_end",
                            "point_from_proportion", "get_start_and_end", "get_points_defining_boundary",
                            "get_anchors", "get_arc_length", "get_nth_curve_points", "get_stroke_width"),
           manim.ValueTracker: ("get_value",), manim.Line: ("get_angle", "get_length", "get_start", "get_end"),
           manim.Polygram: ("get_vertices",)}
GETTER_NAMES = {n for v in GETTERS.values() for n in v}
for _cls, _names in GETTERS.items():
    for _n in _names:
        if _n in vars(_cls):
            setattr(_cls, _n, _read_hook(vars(_cls)[_n], _n))


def _points_get(self):
    v = self.__dict__["points"]
    c = S.get("call")
    if c is not None and not S.get("depth"):
        _note(c, self, False, sys._getframe(1))  # `.points` read directly: this member alone
    return v


def _points_set(self, v):
    self.__dict__["points"] = v


manim.Mobject.points = property(_points_get, _points_set)
manim.Mobject.remove_updater = remove_updater


def _verb_hook(name):
    orig = getattr(manim.Mobject, name)

    def w(self, *a, **k):
        _verb(name)
        if S.get("call") is None and _author_caller():
            recursive = k.get("recursive", a[0] if a else True)
            targets = list(self.get_family()) if recursive else [self]
            if name == "clear_updaters":  # `ClearUpdaters`: the window of each updater it takes off ends here
                for m in targets:
                    for uid in S["by_owner"].get(id(m), []):
                        _removed(uid)
            else:  # `_refuse_blocked`: the script's last suspend or resume of each object
                ALIVE.append(self)
                S["sus_objs"][id(self)] = self
                S["sus_events"].append((name.split("_")[0], [id(m) for m in targets]))
        return orig(self, *a, **k)
    setattr(manim.Mobject, name, w)


for _n in ("clear_updaters", "suspend_updating", "resume_updating"):
    _verb_hook(_n)


# ---- `_refuse_passed`: the components of its object's translation an updater sets through its first parameter
def _set_hook(name):
    orig = getattr(manim.Mobject, name)

    def w(self, *a, **k):
        c = S.get("call")
        if c is None or c.get("rec") is None or S["sdepth"] or id(self) not in c["fam"]:
            return orig(self, *a, **k)
        key, arg, owner = id(self), c.get("arg"), c["rec"]["owner_obj"]
        if arg is not None and arg is not owner:  # a play's copy: the member of the carrier it stands for
            fa, fo = arg.get_family(), owner.get_family()
            idx = next((i for i, x in enumerate(fa) if x is self), None)
            if idx is not None and len(fa) == len(fo):
                key = id(fo[idx])
        e = c["rec"]["sets"].setdefault(key, {"comps": set(), "rel": False})
        try:
            if name in SETS:
                e["comps"].update(SETS[name])
            elif name in ("set_coord", "match_coord"):
                e["comps"].add(int(k.get("dim", a[1] if len(a) > 1 else 0)))
            elif name == "align_to":
                d = np.asarray(k.get("direction", a[1] if len(a) > 1 else manim.ORIGIN), dtype=float)
                e["comps"].update(int(i) for i in np.nonzero(d)[0])
            elif name == "move_to":
                mask = np.asarray(k.get("coor_mask", a[2] if len(a) > 2 else (1, 1, 1)), dtype=float)
                e["comps"].update(int(i) for i in np.nonzero(mask)[0])
            elif name == "shift":
                e["rel"] = True
            else:  # next_to, to_edge, to_corner, center: every component
                e["comps"].update((0, 1, 2))
        except Exception:  # noqa: BLE001
            e["comps"].update((0, 1, 2))
        S["sdepth"] = 1
        try:
            return orig(self, *a, **k)
        finally:
            S["sdepth"] = 0
    w.__code__ = w.__code__.replace(co_name=name)  # held3's `_incidental` reads the method's name off the frame
    setattr(manim.Mobject, name, w)


for _n in SETTERS:
    _set_hook(_n)


def _moves(a):
    """`_play_moves` for a live leaf's own object: the axes of its translation the leaf moves."""
    if not isinstance(a, manim.Transform):
        return [] if type(a).__name__ in NO_MOVE else [0, 1, 2]
    s, t = getattr(a, "starting_mobject", None), getattr(a, "target_copy", None) or getattr(a, "target_mobject", None)
    if not isinstance(s, manim.Mobject) or not isinstance(t, manim.Mobject):
        return [0, 1, 2]
    try:
        ps, pt = s.get_all_points(), t.get_all_points()
        if len(ps) == 0 and len(pt) == 0:
            return []
        if len(ps) == 0 or len(pt) == 0 or ps.shape != pt.shape:
            return [0, 1, 2]
        for i in range(3):
            x, y = s.length_over_dim(i), t.length_over_dim(i)
            if abs(x - y) > 1e-9 * max(1.0, abs(x)):
                return [0, 1, 2]  # a change of size: scale about the centre (finding 8)
        d = t.get_center() - s.get_center()
        if not np.allclose(ps + d, pt, atol=1e-7):
            return [0, 1, 2]
        return [i for i in range(3) if abs(d[i]) > 1e-9]
    except Exception:  # noqa: BLE001
        return [0, 1, 2]


# ---- a draw or a read of the clock during a step (`_c_unshown`), by the module functions the author's code calls
import random as _random, time as _time  # noqa: E402


def _draw_hook(mod, name, label):
    orig = getattr(mod, name, None)
    if orig is None or not callable(orig):
        return

    def w(*a, **k):
        c = S.get("call")
        if c is not None and c.get("rec") is not None:
            c["rec"]["draws"].add(label)
        return orig(*a, **k)
    setattr(mod, name, w)


for _n in ("random", "uniform", "randint", "randrange", "choice", "choices", "shuffle", "sample", "gauss",
           "normalvariate", "triangular", "betavariate", "expovariate", "vonmisesvariate", "getrandbits"):
    _draw_hook(_random, _n, "random." + _n)
for _n in ("random", "rand", "randn", "randint", "uniform", "normal", "choice", "shuffle", "permutation",
           "random_sample", "standard_normal", "integers", "exponential", "poisson", "binomial", "default_rng"):
    _draw_hook(np.random, _n, "numpy.random." + _n)
for _n in ("time", "perf_counter", "monotonic", "process_time", "time_ns", "perf_counter_ns", "monotonic_ns"):
    _draw_hook(_time, _n, "time." + _n)


# ---- the play's suspenders
def _walk(a, t0, scale, path, out_):
    subs = getattr(a, "animations", None)
    group = isinstance(a, manim.AnimationGroup) and subs
    e = t0 + float(a.run_time) * scale
    if True:  # every item, its flag recorded (`suspends`): clause 5 counts groups and wrappers whatever their flag
        held = a.group if group else getattr(a, "mobject", None)
        if isinstance(held, manim.Mobject):
            fam = held.get_family()
            ALIVE.extend(fam)
            if group:
                own = {id(r["anim"].mobject) for r in a.anims_with_timings
                       if isinstance(getattr(r["anim"], "mobject", None), manim.Mobject) and not r["anim"].is_introducer()}
                explicit = {id(m) for m in held.submobjects} != own
                kind = "group, explicit" if explicit else "group, of its members"
                frozen = explicit
            else:
                kind = "leaf"
                frozen = type(a) in (manim.Wait, Animation)
                explicit = False
            cls_ = type(a)
            known = cls_.__name__ in MANIM_LEAVES and (cls_.__module__ or "").startswith("manim") and not group
            tgt = getattr(a, "target_mobject", None)
            tfam = {id(m) for m in tgt.get_family()} if isinstance(tgt, manim.Mobject) else set()
            if isinstance(tgt, manim.Mobject):
                ALIVE.extend(tgt.get_family())
            if cls_.__name__ in MORPHS or cls_.__name__ in FADES:
                src = getattr(a, "mobject", None)
                S["morphs"].append({"play": S["play"], "class": cls_.__name__,
                                    "src": {id(m) for m in src.get_family()} if isinstance(src, manim.Mobject) else set(),
                                    "tgt": tfam})
            leaf_moves = None
            if not group and any(id(m) in S["by_owner"] for m in fam):
                leaf_moves = _moves(a)
            try:
                intro = bool(a.is_introducer())
            except Exception:  # noqa: BLE001
                intro = False
            out_.append({"path": path, "class": type(a).__name__, "kind": kind, "known_leaf": known,
                         "lagged": bool(group) and not isinstance(a, manim.Succession), "explicit": bool(explicit),
                         "introducer": intro, "moves": leaf_moves,
                         "author_class": not (cls_.__module__ or "").startswith("manim"),
                         "morph": cls_.__name__ in MORPHS,
                         "suspends": bool(a.suspend_mobject_updating),
                         "frozen": frozen, "s": t0, "e": e, "fam": {id(m) for m in fam},
                         "in_succession": "Succession" in path, "mob": id(held), "mob_class": type(held).__name__,
                         "mob_on_scene": id(held) in S.get("begin_fam", ())})
    if group:
        k = float(a.run_time) / float(a.max_end_time) if a.max_end_time else 0.0
        for j, row in enumerate(a.anims_with_timings):
            _walk(row["anim"], t0 + float(row["start"]) * k * scale, scale * k,
                  f"{path}.{type(a).__name__}[{j}]", out_)


_begin = manim.Scene.begin_animations


def begin_animations(self):
    r = _begin(self)
    S["scene"] = self
    sus = []
    for j, a in enumerate(self.animations or []):
        _walk(a, 0.0, 1.0, str(j), sus)
    for x in sus:
        x["play"] = S["play"]
    S["sus_all"].extend(sus)
    try:
        fam_now = {id(m) for m in self.get_mobject_family_members()}
    except Exception:  # noqa: BLE001
        fam_now = set()
    for u in S["ups"].values():
        u["presence"].append((S["play"], u["owner"] in fam_now))
    for u in S["ups"].values():  # the carrier's family as it stands at each play
        u["owner_fam"] |= {id(m) for m in u["owner_obj"].get_family()}
        ALIVE.extend(u["owner_obj"].get_family())
    held = []
    for s in sus:
        if not s["suspends"]:
            continue
        uids = [u for oid in s["fam"] for u in S["by_owner"].get(oid, [])]
        if uids:
            s["held"] = sorted(set(uids))
            held.append(s)
    f = sys._getframe(1)
    line = "?"
    while f is not None:
        if f.f_code.co_filename.startswith(WORK_DIRS):
            line = f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
            break
        f = f.f_back
    if held:
        S["plays"].append({"play": S["play"], "line": line, "duration": float(self.duration),
                           "top": len(self.animations or []), "suspenders": held})
    S["play"] += 1
    return r


manim.Scene.begin_animations = begin_animations
_play = manim.Scene.play


def _play_w(self, *a, **k):
    # the scene's family before the play adds its animations' objects (a several-object FadeOut's Group included)
    S["begin_fam"] = {id(m) for m in self.get_mobject_family_members()}
    S["inplay"] = True
    try:
        return _play(self, *a, **k)
    finally:
        S["inplay"] = False


manim.Scene.play = _play_w
_scene_init = manim.Scene.__init__


def _scene_init_w(self, *a, **k):
    _scene_init(self, *a, **k)
    S["scene"] = self


manim.Scene.__init__ = _scene_init_w


# ---- frames: the raster stubbed
def render(self, scene, time, moving_mobjects=None):
    self.time += 1 / self.camera.frame_rate
    S["frame"] += 1
    S["scene"] = scene
    flush()


def freeze_current_frame(self, duration):
    dt = 1 / self.camera.frame_rate
    n = int(duration / dt)
    self.time += n * dt
    S["frame"] += 1
    flush()
    S["frame"] += n - 1


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None
manim.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


# ---- clause 3: what the capture meets (`_Capture.value`, `_mutable`, `_unsteppable`), Manim's modules as the library
import types as _types, functools as _functools, io as _io  # noqa: E402
from collections.abc import MutableMapping as _MM, MutableSequence as _MS, MutableSet as _MSet  # noqa: E402
_CONST = [-1, frozenset()]


def _lib_file(file):
    return bool(file) and ("site-packages" in file or file.startswith(sys.base_prefix) or
                           file.startswith(os.path.dirname(os.path.dirname(manim.__file__))))


def _author_cls(cls):
    file = getattr(sys.modules.get(cls.__module__), "__file__", None) or ""
    return bool(file) and not _lib_file(file)


def _author_obj(v):
    if isinstance(v, (type, _types.ModuleType, _types.FunctionType, _types.BuiltinFunctionType)):
        return False
    return hasattr(v, "__dict__") and _author_cls(type(v))


def _constants():
    if _CONST[0] != len(sys.modules):
        ids = set()
        for name, m in list(sys.modules.items()):
            if m is None or name.partition(".")[0] not in ("manim", "numpy"):
                continue
            try:
                vals = list(vars(m).values())
            except TypeError:
                continue
            ids.update(id(x) for x in vals if not isinstance(x, (_types.ModuleType, type, _types.FunctionType,
                                                                 _MM, _MS, _MSet)))
        _CONST[:] = [len(sys.modules), frozenset(ids)]
    return _CONST[1]


def _mutable(v):
    if v is None or v is Ellipsis or isinstance(v, (bool, int, float, complex, str, bytes, range, slice, np.generic,
                                                    tuple, manim.Mobject)):
        return None
    if isinstance(v, frozenset):
        return next((w for w in map(_mutable, v) if w is not None), None)
    if isinstance(v, (_types.BuiltinMethodType, _types.MethodWrapperType)):  # its receiver is what it holds
        own = v.__self__
        what = None if own is None or isinstance(own, _types.ModuleType) else _mutable(own)
        if what is not None:
            return f"the {v.__name__} method of {what}"
    if callable(v) and isinstance(v, (_types.FunctionType, _types.BuiltinFunctionType, _types.MethodType,
                                      _functools.partial, np.ufunc, _types.MethodDescriptorType,
                                      _types.WrapperDescriptorType, _types.MethodWrapperType)):
        return None
    if isinstance(v, type):
        return f"the class {v.__name__}, whose attributes are state" if _author_cls(v) else None
    if isinstance(v, _types.ModuleType):
        file = getattr(v, "__file__", None) or ""
        return f"the module {v.__name__}, whose attributes are state" if file and not _lib_file(file) else None
    if isinstance(v, np.ndarray) and not v.flags.writeable:
        return None
    if id(v) in _constants():
        return None
    return f"a {type(v).__name__}"


def _unsteppable(v):
    cls = type(v)
    if cls is _types.BuiltinMethodType or cls is _types.MethodWrapperType:
        own = getattr(v, "__self__", None)
        what = None if own is None or isinstance(own, (type, _types.ModuleType)) else _unsteppable(own)
        return None if what is None else f"the {v.__name__} method of {what}"
    if isinstance(v, _io.IOBase):
        try:
            read = v.readable()
        except Exception:  # noqa: BLE001
            read = True
        return f"a {cls.__name__}" if read else None
    if not hasattr(cls, "__next__"):
        return None
    if cls is _types.GeneratorType or (cls.__module__ or "").partition(".")[0] in sys.stdlib_module_names:
        return f"a {cls.__name__}"
    file = getattr(sys.modules.get(cls.__module__ or ""), "__file__", None)
    if not (file and _lib_file(file)):
        return f"a {cls.__name__}, whose class has __next__"
    return None


def _gnames(code):
    names = set(code.co_names)
    for c in code.co_consts:
        if isinstance(c, _types.CodeType):
            names |= _gnames(c)
    return names


def _is_author_fn(f):
    code = getattr(f, "__code__", None)
    return code is not None and code.co_filename.startswith(WORK_DIRS)


def _vclass(v, what):
    """The class of a held value, for the summary's split of clause 3 by how sure its mirror is."""
    if isinstance(v, np.ndarray):
        return "array"
    if isinstance(v, manim.Scene):
        return "scene"
    if _author_obj(v):
        return "author object"
    if isinstance(v, (_MM, _MS, _MSet)):
        items = list(v.values()) if isinstance(v, _MM) else list(v)
        if any(_author_obj(x) for x in items[:500]):
            return "container of author objects"
        if any(isinstance(x, manim.Mobject) for x in items[:500]):
            return "container of handles"
        return "container"
    if type(v).__name__ == "ManimConfig":
        return "config"
    if isinstance(v, (_types.BuiltinMethodType, _types.MethodWrapperType)):
        return "builtin method"
    if isinstance(v, (type, _types.ModuleType)):
        return "class or module"
    return "other"


def capture_walk(fn, owner):
    """What head 1's capture would meet in `fn` at the compile (the values as they stand at the scene's end): each
    held value that is Python state (clause 3), each iterator a step would advance, a closure that reaches its own
    function again through cells alone, attributes on a function, a closure variable not yet assigned; a callable read
    from a handle's attribute that is not Manim's own method (`view_callable`), walked as a captured value; and the
    handles reached (for clause 4's attribute test)."""
    got = {"mutables": [], "unsteppable": [], "selfref": False, "handles": [], "codes": [], "view_codes": []}
    made, gdone, copying, once = set(), set(), {}, [0]

    def value(v, label):
        w = _unsteppable(v)
        if w is not None:
            got["unsteppable"].append([label, w])
            return
        if isinstance(v, manim.Mobject):
            got["handles"].append(v)
            return
        if id(v) in made:
            return
        what = _mutable(v)
        if what is not None:
            if _author_obj(v):
                what = f"an author's object ({type(v).__name__})"
            got["mutables"].append([label, what, _vclass(v, what)])
        if isinstance(v, _types.MethodType):
            value(v.__func__, label)
            value(v.__self__, label)
        elif isinstance(v, _functools.partial):
            value(v.func, label)
            for a in v.args:
                value(a, label)
            for k_, x in v.keywords.items():
                value(x, label)
        elif isinstance(v, _types.FunctionType) and _is_author_fn(v):
            function(v)
            return
        elif isinstance(v, (_MM, _MS, _MSet)):
            made.add(id(v))
            once[0] += 1
            try:
                items = list(v.items()) if isinstance(v, _MM) else list(enumerate(v)) if isinstance(v, _MS) else \
                    [(None, x) for x in v]
                for k_, x in items[:500]:
                    value(x, f"{label}[{k_!r}]")
            finally:
                once[0] -= 1
            return
        elif type(v) is tuple:
            for i, x in enumerate(v[:500]):
                value(x, f"{label}[{i}]")
            return
        made.add(id(v))

    def function(f):
        if copying.get(id(f)) == once[0]:
            got["selfref"] = True
            return
        if id(f) in made:
            return
        outer = copying.get(id(f))
        copying[id(f)] = once[0]
        try:
            made.add(id(f))
            code = f.__code__
            got["codes"].append(code)
            g = f.__globals__
            once[0] += 1
            try:
                for name in sorted(_gnames(code)):
                    if name in g and (id(g), name) not in gdone:
                        gdone.add((id(g), name))
                        value(g[name], name)
            finally:
                once[0] -= 1
            for name, c in zip(code.co_freevars, f.__closure__ or ()):
                if name == "__class__":  # the class a method's `super()` reads, made by Python: kept as it is
                    continue
                try:
                    content = c.cell_contents
                except ValueError:
                    got["mutables"].append([name, "a closure variable not yet assigned", "cell"])
                    continue
                value(content, name)
            for d in (f.__defaults__ or ()):
                value(d, "a default")
            for k_, d in (f.__kwdefaults__ or {}).items():
                value(d, k_)
            if f.__dict__ and not all(k_.startswith("_held") for k_ in f.__dict__):
                got["mutables"].append([f.__name__, "a function carrying attributes", "function attributes"])
        finally:
            if outer is None:
                copying.pop(id(f), None)
            else:
                copying[id(f)] = outer

    try:
        value(fn, getattr(fn, "__name__", "the updater"))
        # `view_callable`: a callable the code reads from a handle's attribute, not a method of Manim's own (palladion's
        # in the SDK), met as a captured value; an author's method of the handle's class walked bound to the handle
        tried = set()
        while True:
            n0 = len(got["codes"])
            names = set()
            for code in got["codes"]:
                names |= _gnames(code)
            hs = {id(m): m for x in [owner] + got["handles"] for m in x.get_family()}
            for h in list(hs.values()):
                for nm in names:
                    if (id(h), nm) in tried:
                        continue
                    tried.add((id(h), nm))
                    v = h.__dict__.get(nm, _GONE)
                    if v is not _GONE:
                        if callable(v) and not isinstance(v, manim.Mobject) and not (
                                _lib_file(getattr(getattr(v, "__code__", None), "co_filename", "") or "")):
                            value(v, f"{type(h).__name__}.{nm}")
                        continue
                    for k_ in type(h).__mro__:
                        if nm in vars(k_):
                            f = vars(k_)[nm]
                            if not _author_cls(k_):
                                break
                            if isinstance(f, staticmethod):
                                value(f.__func__, f"{type(h).__name__}.{nm}")
                            elif isinstance(f, classmethod):
                                value(_types.MethodType(f.__func__, type(h)), f"{type(h).__name__}.{nm}")
                            elif isinstance(f, _types.FunctionType):
                                function(f)
                                got["view_codes"].append(f.__code__)
                            break
            if len(got["codes"]) == n0:
                break
    except RecursionError:
        got["mutables"].append(["?", "a capture too deep to walk", "other"])
    return got


_GONE = object()


def _resolve(ins, j, fn, params):
    """The operand that ends at instruction `j` (a load and its attribute chain): ("param", None), ("value", v) or
    ("?", None), and the index before it."""
    attrs = []
    while j >= 0 and ins[j].opname == "LOAD_ATTR":
        attrs.append(ins[j].argval)
        j -= 1
    if j < 0:
        return ("?", None), j
    op = ins[j]
    if op.opname in ("LOAD_FAST", "LOAD_FAST_CHECK") and op.argval in params and not attrs:
        return ("param", None), j - 1
    v = _GONE
    code = fn.__code__ if fn is not None else None
    if op.opname == "LOAD_DEREF" and code is not None and op.argval in code.co_freevars and fn.__closure__:
        try:
            v = fn.__closure__[code.co_freevars.index(op.argval)].cell_contents
        except ValueError:
            v = _GONE
    elif op.opname in ("LOAD_GLOBAL", "LOAD_NAME") and fn is not None:
        v = fn.__globals__.get(op.argval, _GONE)
    elif op.opname == "LOAD_CONST":
        v = op.argval
    for a in reversed(attrs):
        if v is _GONE:
            break
        d = getattr(v, "__dict__", None)
        v = d.get(a, _GONE) if isinstance(d, dict) else _GONE
    return (("?", None) if v is _GONE else ("value", v)), j - 1


def typed_and_parted(fn, owner, cw):
    """Clause 4's `_typed` (`type(m)`, `m.__class__` on a view: the first parameter of the updater or of an author's
    method walked bound to a handle, or a name holding a handle) and clause 1's identity test (`_admit_together`'s
    parted traces outside a play, `_parted` under one: the first parameter compared by `is`, `==` or `!=` with a name
    holding the carrier itself), statically from the code."""
    import dis
    typed, parted = [], []
    own = getattr(fn, "__code__", None)
    for code in cw["codes"]:
        f = fn if code is own else None
        params = set(code.co_varnames[:1]) if code is own or code in cw["view_codes"] else set()
        ins = [i for i in dis.get_instructions(code) if i.opname not in ("CACHE", "EXTENDED_ARG", "NOP")]
        for i, x in enumerate(ins):
            def handle(o):
                return o[0] == "param" or o[0] == "value" and isinstance(o[1], manim.Mobject)
            if x.opname == "LOAD_ATTR" and x.argval == "__class__" and i:
                o, _ = _resolve(ins, i - 1, f, params)
                if handle(o):
                    typed.append(f"{code.co_name}: .__class__")
            elif x.opname in ("LOAD_GLOBAL", "LOAD_NAME") and x.argval == "type" and i + 2 < len(ins):
                k = i + 2  # the operand's load, its attribute chain, then the call with one argument
                while k < len(ins) and ins[k].opname == "LOAD_ATTR":
                    k += 1
                if k < len(ins) and ins[k].opname == "CALL" and ins[k].arg == 1:
                    o, _ = _resolve(ins, k - 1, f, params)
                    if handle(o):
                        typed.append(f"{code.co_name}: type()")
            elif code is own and (x.opname == "IS_OP" or x.opname == "COMPARE_OP" and str(x.argval).strip("bol()")
                                  in ("==", "!=")):
                r, j = _resolve(ins, i - 1, f, params)
                l_, _ = _resolve(ins, j, f, params)
                kinds = {r[0], l_[0]}
                other = r if l_[0] == "param" else l_
                if "param" in kinds and other[0] == "value" and other[1] is owner:
                    parted.append(f"{code.co_name}: {x.opname} {x.argval}")
    return typed, parted


def _classified(v):
    if v is None or callable(v) or isinstance(v, manim.Mobject):
        return True
    return isinstance(v, (list, tuple)) and bool(v) and all(isinstance(x, manim.Mobject) for x in v)


_MANIM_NAMES = {}


def _manim_names(cls):
    """`_sdk_attribute`, by name (C3's finding 4), with Manim's classes standing for palladion's: every attribute a
    method of a Manim class in `cls`'s ancestry stores (`STORE_ATTR`, nested code and properties included)."""
    import dis
    got = _MANIM_NAMES.get(cls)
    if got is None:
        got = set()
        for b in cls.__mro__:
            if not (b.__module__ or "").startswith("manim"):
                continue
            for v in vars(b).values():
                for f in ((v.fget, v.fset) if isinstance(v, property) else (getattr(v, "__func__", v),)):
                    code = getattr(f, "__code__", None)
                    stack = [code] if code is not None else []
                    while stack:
                        c = stack.pop()
                        got.update(i.argval for i in dis.get_instructions(c) if i.opname == "STORE_ATTR")
                        stack.extend(x for x in c.co_consts if isinstance(x, _types.CodeType))
        _MANIM_NAMES[cls] = got = frozenset(got)
    return got


def _held_attr(v):
    """`_held`: a value of a handle's attribute the trace copies before the author's code reads it."""
    return isinstance(v, np.ndarray) and v.dtype != object or isinstance(v, (_MM, _MS, _MSet))


def unclassified_attrs(owner, cw):
    """A handle's own attribute (set on the object; not one Manim's code for its class stores, by name) that the
    updater's code names: `view_held`'s refusal under clause 3 where it holds a container or an array (`_held`), a
    container of handles named as one, or `_classified`'s under clause 4 where it is not a callable, a handle, a
    sequence of handles or None. Returns (clause 3's, clause 4's)."""
    names = set()
    for code in cw["codes"]:
        names |= _gnames(code)
    c3, c4 = [], set()
    for h in [owner] + cw["handles"]:
        for m in h.get_family():
            for k_, v in vars(m).items():
                if k_ not in names or k_ in _BASE_ATTRS or k_ in _manim_names(type(m)):
                    continue
                label = f"{type(m).__name__}.{k_}"
                if _held_attr(v):
                    what = _mutable(v)
                    if what is None:
                        continue
                    items = list(v.values()) if isinstance(v, _MM) else list(v) if not isinstance(v, np.ndarray) else []
                    if any(isinstance(x, manim.Mobject) for x in items[:500]):
                        c3.append([label, f"{what} holding handles", "container of handles"])
                    else:
                        c3.append([label, what, _vclass(v, what)])
                elif not _classified(v):
                    c4.add(label)
    uniq = {x[0]: x for x in c3}
    return list(uniq.values()), sorted(c4)


def drawn_elsewhere(u):
    """`_check_drawn`, from the reads' times: a read of a replaced source after its play (any updater); a stateful
    updater's read through a morph during its play (the source of a Transform's kin, TransformFromCopy's target, the
    matched parts' sources); a stateful updater's opacity read during a fade of the node or an ancestor."""
    got = set()
    for mo in S["morphs"]:
        p = mo["play"]
        during, after = (p + 1, True), lambda key: key[0] > p + 1 or (key[0] == p + 1 and not key[1])
        if mo["class"] in MORPH_PLAY_AND_AFTER:
            if any(after(k) and i in mo["src"] for k, i in u["reads_t"]):
                got.add(("a read of a replaced source after its play", False))
            if any(k == during and i in mo["src"] for k, i in u["reads_t"]):
                got.add(("a stateful read of a morph's source during its play", True))
        elif mo["class"] == "TransformFromCopy":
            if any(k == during and i in mo["tgt"] for k, i in u["reads_t"]):
                got.add(("a stateful read of TransformFromCopy's target during its play", True))
        elif mo["class"] in ("TransformMatchingShapes", "TransformMatchingTex"):
            if any(k == during and i in mo["src"] for k, i in u["reads_t"]):
                got.add(("a stateful read of matched parts during their play", True))
        if mo["class"] in FADES:
            if any(k == during and i in mo["src"] for k, i in u["opacity_t"]):
                got.add(("a stateful opacity read during a fade of the node or an ancestor", True))
    return sorted(got)  # (kind, whether it refuses only a stateful write: the summary decides statefulness)


def emit_scene(err):
    ups = {}
    try:
        sc = S.get("scene")
        end_fam = {id(m) for m in sc.get_mobject_family_members()} if sc is not None else set()
    except Exception:  # noqa: BLE001
        end_fam = set()
    end_on = {u["owner"]: u["owner"] in end_fam for u in S["ups"].values()}
    last_sus = {}
    for kind, tids in S["sus_events"]:
        for t_ in tids:
            last_sus[t_] = kind
    for uid, u in S["ups"].items():
        fam = u["owner_fam"] | {id(m) for m in u["owner_obj"].get_family()}
        holds = []
        for s in S["sus_all"]:
            if u["owner"] in s["fam"]:
                rel = "carrier"
            elif fam & s["fam"]:
                rel = "carrier's family"
            else:
                continue
            holds.append({"play": s["play"], "path": s["path"], "class": s["class"], "kind": s["kind"],
                          "suspends": s["suspends"],
                          "shape": ("a part of the carrier's family" if rel == "carrier's family" else
                                    "the carrier itself" if s["mob"] == u["owner"] else
                                    "an ancestor group on the scene" if s["mob_on_scene"] else
                                    f"a {s['mob_class']} the animation made (several objects)"
                                    if s["mob_class"] in ("Group", "VGroup") else
                                    f"a {s['mob_class']} off the scene holding the carrier"),
                          "frozen": s["frozen"], "top_level_leaf": s["kind"] == "leaf" and "." not in s["path"],
                          "known_leaf": s.get("known_leaf"), "author_class": s.get("author_class"),
                          "morph": s.get("morph"), "s": s["s"], "e": s["e"], "lagged": s.get("lagged"),
                          "explicit": s.get("explicit"), "introducer": s.get("introducer"),
                          "moves": s.get("moves") if s["mob"] in u["sets"] else None, "mob": s["mob"],
                          "rel": rel, "attached": u["added_at_play"] <= s["play"],
                          "writes": [{"routes": sorted(e["routes"]), "in_family": k in s["fam"]}
                                     for k, e in u["writes"].items()],
                          "copy_writes": [{"routes": sorted(e["routes"]), "in_family": k in s["fam"]}
                                          for k, e in u["copy_writes"].items()]})
        ups[uid] = {k: v for k, v in u.items() if k not in ("writes", "copy_writes", "owner", "owner_obj", "owner_fam",
                                                            "reads", "kinds", "in_scene", "pystate", "fn", "verbs_step",
                                                            "draws", "reads_t", "opacity_t", "presence", "ancestry",
                                                            "removed", "sets")}
        try:
            cw = capture_walk(u["fn"], u["owner_obj"])
            attrs3, attrs4 = unclassified_attrs(u["owner_obj"], cw)
            ups[uid]["mutables"] = (cw["mutables"] + attrs3)[:40]
            ups[uid]["unsteppable"] = cw["unsteppable"][:10]
            ups[uid]["selfref"] = cw["selfref"]
            ups[uid]["unclassified_attrs"] = attrs4[:20]
            ups[uid]["typed"], ups[uid]["parted"] = typed_and_parted(u["fn"], u["owner_obj"], cw)
        except Exception as ex:  # noqa: BLE001
            S["errors"]["capture " + type(ex).__name__] += 1
            ups[uid]["capture_error"] = type(ex).__name__
        try:
            ups[uid]["drawn"] = drawn_elsewhere(u)
        except Exception as ex:  # noqa: BLE001
            S["errors"]["drawn " + type(ex).__name__] += 1
        # `_refuse_passed`: per object the updater sets through its argument, the translation axes it passes through
        ups[uid]["passes"] = {str(k): sorted({0, 1, 2} - e["comps"]) for k, e in u["sets"].items()
                              if e["comps"] and not e["rel"] and e["comps"] != {0, 1, 2}}
        # `_refuse_stranded`: removed while its carrier is off the lists, the carrier on the lists after it
        rm = u["removed"]
        if rm is not None:
            later = [on for p_, on in u["presence"] if p_ >= rm[0]] + [end_on.get(u["owner"], False)]
            ups[uid]["stranded"] = (not rm[1]) and any(later)
        else:
            ups[uid]["stranded"] = False
        # `_refuse_blocked`: an ancestor whose last suspend or resume in the script is a suspend, its own updating on
        mine = {id(m) for m in u["owner_obj"].get_family()}
        ups[uid]["blocked"] = last_sus.get(u["owner"]) != "suspend" and any(
            xid != u["owner"] and last_sus.get(xid) == "suspend" and u["owner"] in {id(m) for m in x.get_family()}
            for xid, x in S["sus_objs"].items())
        del mine
        ups[uid]["verbs_step"] = sorted(u["verbs_step"])
        ups[uid]["draws"] = sorted(u["draws"])
        ups[uid]["ancestry"] = list(u["ancestry"])
        pres = [on for _p, on in u["presence"]]
        ups[uid]["returns"] = any(pres[i] and not pres[j] and any(pres[j + 1:]) for i in range(len(pres))
                                  for j in range(i + 1, len(pres)))
        ups[uid]["holds"] = holds
        ups[uid]["read_written"] = sorted(v for v, w in S["ups"].items() if w["writes"].keys() & u["reads"].keys())
        ups[uid]["n_read"] = len(u["reads"])
        outside = u["reads"].keys() - fam
        ups[uid]["read_written_outside_family"] = sorted(v for v, w in S["ups"].items() if w["writes"].keys() & outside)
        ups[uid]["reads_own_write"] = bool(u["writes"].keys() & u["reads"].keys())
        ups[uid]["kinds"] = dict(u["kinds"])
        ups[uid]["in_scene"] = dict(u["in_scene"])
        ups[uid]["pystate"] = sorted(u["pystate"])
        ups[uid]["writes"] = [{"id": k, "class": e["class"], "routes": sorted(e["routes"]), "calls": e["calls"]}
                              for k, e in u["writes"].items()]
        ups[uid]["copy_writes"] = [{"class": e["class"], "routes": sorted(e["routes"]), "calls": e["calls"]}
                                   for e in u["copy_writes"].values()]
    by_owner = C.defaultdict(list)  # `_admit_together`: a carrier's author updaters together, as Manim runs them
    for uid, u in S["ups"].items():
        if u["added_by"] == "author":
            by_owner[u["owner"]].append(u)
    together = {}  # one updater reads what another writes (on the carrier or on a play's copy of it, which they share)
    for o_, group_ in by_owner.items():
        together[o_] = any(v is not w and (v["writes"].keys() | v["copy_writes"].keys()) & w["reads"].keys()
                           for v in group_ for w in group_)
    for uid, u in S["ups"].items():
        ups[uid]["together_stateful"] = u["added_by"] == "author" and together.get(u["owner"], False)
    for uid, u in S["ups"].items():  # `_refuse_two`: another carrier's updater writing an object this one writes
        ups[uid]["two_writers"] = sorted(v for v, w in S["ups"].items() if v != uid and w["owner"] != u["owner"]
                                         and w["writes"].keys() & u["writes"].keys())
    plays = []
    for p in S["plays"]:
        sus = []
        for s in p["suspenders"]:
            held = []
            for uid in s["held"]:
                u = S["ups"][uid]
                held.append({"uid": uid, "writes": [{"class": e["class"], "routes": sorted(e["routes"]),
                                                     "in_family": k in s["fam"]} for k, e in u["writes"].items()]})
            sus.append({k: v for k, v in s.items() if k not in ("fam", "held")} | {"held": held})
        plays.append({**p, "suspenders": sus})
    out.write(json.dumps({"t": "held4", "deciders": DECIDERS, "scene": S["name"], "error": err, "plays": plays,
                          "n_plays": S["play"], "updaters": ups, "verbs_inplay": S["verbs_inplay"],
                          "errors": dict(S["errors"])}) + "\n")
    out.flush()


reset("<module>")
os.chdir(WORK)
module_path = pathlib.Path(WORK, MODULE)
sys.path[:0] = [str(module_path.parent), WORK]
settle()
np.random.seed(0)
spec = importlib.util.spec_from_file_location(module_path.stem, module_path)
module = importlib.util.module_from_spec(spec)
sys.modules[module_path.stem] = module
try:
    spec.loader.exec_module(module)
except BaseException as e:
    out.write(json.dumps({"t": "module", "error": type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]}) + "\n")
    sys.exit(0)
scenes = [c for c in vars(module).values() if isinstance(c, type) and issubclass(c, manim.Scene)
          and c.__module__ == module_path.stem and "construct" in vars(c)]
if ONLY:
    scenes = [c for c in scenes if c.__name__ in ONLY]
out.write(json.dumps({"t": "module", "scenes": len(scenes)}) + "\n"); out.flush()
for cls in scenes:
    settle()
    np.random.seed(0)
    reset(cls.__name__)
    err = None
    try:
        cls().render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
        if isinstance(e, KeyboardInterrupt):
            raise
    emit_scene(err)
