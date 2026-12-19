"""playreads (C3 V3's (a2) wave, 2026-12-17): a mirror over the pinned release (Manim CE 0.20.1), not an SDK
build, of the play form's script state (`timeline/script_state.py`) before and after the wave that inverts its
default to a proved list. Each scene runs through the release with plain.py's guards, config and raster stub; every
play's leaves are decided by both rules, and every plain read the scene's own code makes after a play (outside a
play, its updaters and the release's own reads inside a read) is judged by both: refused or answered.

- old: the rule at 49e9dc5dc: a deny-list (a class not ported is unknown; a ported class replays its end where its
  rate function, reversed where it is, gives 1, and nothing where it gives 0; fades, reveals and indications leave
  their subject as it was; groups through their members, a Succession or a lag of 1 in turn, a parallel group
  reading what it moves as it began, innermost scope only). Its answer is mirrored: a shadow per object (a copy taken
  at the object's first play, then the old rule's edits replayed on it with the release's own methods), so a read
  the old rule answered can be compared with the release's value at the same read.
- new, in two forms scored in one run: `cut`, the proved list (`ScriptState._decide`, `_settle`, `_several`) as cut
  (C3's ruling of 2026-12-16): a play of one acting animation answers where its class, argument shape and rate end
  are on the list, propagating through its subject's family and its operands; a play of several acting animations
  marks every object they touch unknown (its paint alone where each animation touching it writes paint alone); a
  mark may leave a kind of read answered (`_category`: paint, box, points). `opt1`, the same but a play of several
  that stand apart (`ScriptState._apart`, C3's ruling of 2026-12-17: each on the list of classes proved beside
  others at a proved end, no edit reading another object, no two touching a shared object) answers leaf by leaf.
  `opt1t` (run 6) is `opt1` with TransformFromCopy beside others at its partial end, its source counted with its
  target. `opt1t`'s answers are mirrored too (run 5: `opt1`'s), on shadows of its own (`nshadow`: made when an edit first reaches an object, with
  its outermost owner's family, members keeping the state they had), so a read `opt1` answers where `cut` refuses is
  compared with the release's value.

One line per scene. For each form: the first read it refuses; each read it refuses that the old rule answered, with
the release's value, the old answer and whether they differ beyond 1 px at 1080p (1/135 unit): a wrong read (the
refusal is justified) or a right read (an AD14 loss); and, for `opt1`, each read it answers where `cut` refuses,
with its own answer against the release's. Each read carries its site: `author` (the scene's own line), `checker`
(the bundled QA checker, scene_checks.py, which translations do not carry), `author-call` (inside the release, under
a call the scene's line made to an object, e.g. `next_to`), `compiled` (inside the release, under an animation's
constructor or the scene's own method, which the SDK compiles without a read) or `library` (no scene frame).

    <pinned venv>/bin/python -I -B playreads.py WORK MEDIA MODULE OUT MODE [SCENE ...]

MODE `census` runs the named scenes of MODULE (every Scene subclass with a construct of its own when none is named);
MODE `planted` ignores MODULE and runs the planted validation scenes below, each with its expected classification."""
import importlib.util
import json
import numbers
import os
import pathlib
import socket
import subprocess
import sys
import traceback

WORK, MEDIA, MODULE, OUT, MODE = sys.argv[1:6]
ONLY = sys.argv[6:]
TEX_PROGRAMS = {"latex", "xelatex", "lualatex", "pdflatex", "dvisvgm"}
TOL = 1 / 135
EPS = 1e-12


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
os._exit = lambda code=0: (_ for _ in ()).throw(SystemExit(f"os._exit({code}) from the scene's own check"))

import numpy as np  # noqa: E402
import manim as M  # noqa: E402
from manim import config  # noqa: E402
from manim.animation.transform import _MethodAnimation  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402
assert M.__version__ == "0.20.1"


def render(self, scene, time, moving_mobjects=None):
    self.time += 1 / self.camera.frame_rate


def freeze_current_frame(self, duration):
    dt = 1 / self.camera.frame_rate
    self.time += int(duration / dt) * dt


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None
M.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


# -- the reads: plain_reads.READS, PROPERTIES, SCRIPT_READS, PROPERTY_READS at the wave's head -------------------
READS = ("get_critical_point", "get_edge_center", "get_corner", "get_center", "get_bounding_box",
         "get_center_of_mass", "get_boundary_point", "get_midpoint", "get_top", "get_bottom", "get_right",
         "get_left", "get_zenith", "get_nadir", "length_over_dim", "get_width", "get_height", "get_depth",
         "get_coord", "get_x", "get_y", "get_z", "get_start", "get_end", "get_start_and_end",
         "get_color", "get_colors", "get_fill_color", "get_fill_colors", "get_fill_opacity",
         "get_fill_opacities", "get_stroke_color", "get_stroke_colors", "get_stroke_width",
         "get_stroke_opacity", "get_stroke_opacities", "get_opacity", "get_sheen_direction",
         "get_sheen_factor", "get_style", "get_all_points", "get_anchors", "get_start_anchors",
         "get_end_anchors", "get_vertices", "get_arc_length", "point_from_proportion", "get_angle",
         "get_length", "get_vector", "get_unit_vector", "get_slope", "get_projection", "get_arc_center",
         "get_first_handle", "get_last_handle", "get_num_points", "c2p", "coords_to_point", "p2c",
         "point_to_coords", "n2p", "number_to_point", "p2n", "point_to_number", "i2gp",
         "input_to_graph_point", "get_origin", "copy", "get_nth_curve_points", "get_subpaths",
         "get_anchors_and_handles", "get_points_defining_boundary", "get_last_point", "get_num_curves",
         "get_nth_curve_function", "get_nth_curve_function_with_length", "get_nth_curve_length",
         "get_nth_curve_length_pieces", "get_curve_functions", "get_curve_functions_with_lengths", "get_direction",
         "proportion_from_point", "get_subcurve")
PAINT_READS = {"get_color", "get_colors", "get_fill_color", "get_fill_colors", "get_fill_opacity",
               "get_fill_opacities", "get_stroke_color", "get_stroke_colors", "get_stroke_width",
               "get_stroke_opacity", "get_stroke_opacities", "get_opacity", "get_sheen_direction",
               "get_sheen_factor", "get_style", "color", "fill_color", "stroke_color"}
BOX_READS = {"get_critical_point", "get_edge_center", "get_corner", "get_center", "get_bounding_box", "get_top",
             "get_bottom", "get_right", "get_left", "get_zenith", "get_nadir", "length_over_dim", "get_width",
             "get_height", "get_depth", "get_coord", "get_x", "get_y", "get_z", "width", "height", "depth"}
PAINT_METHODS = {"set_color", "set_fill", "set_stroke", "set_opacity", "set_fill_color", "set_stroke_color",
                 "set_fill_opacity", "set_stroke_opacity", "set_sheen", "set_sheen_direction", "set_style", "fade",
                 "set_color_by_gradient"}


def _refuses(reads, name):
    """The SDK's `_Unknown.refuses`: a mark with `reads` None refuses every read."""
    if reads is None:
        return True
    kind = "paint" if name in PAINT_READS else "box" if name in BOX_READS else "whole" if name == "copy" else "points"
    return kind == "whole" or kind in reads
PROPS = ("width", "height", "depth", "color", "fill_color", "stroke_color")
CURRENT = [None]


def _caller_is_author(depth: int) -> tuple | None:
    f = sys._getframe(depth)
    file = f.f_code.co_filename
    return (file, f.f_lineno) if file.startswith(WORK) else None


def _site(depth: int) -> dict:
    """Where a read is made: the nearest scene frame below it, and what that frame called (module docstring)."""
    f, below = sys._getframe(depth), None
    while f is not None and not f.f_code.co_filename.startswith(WORK):
        f, below = f.f_back, f
    if f is None:
        return {"kind": "library", "at": None, "via": None}
    at = f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
    if "scene_checks" in f.f_code.co_filename:
        return {"kind": "checker", "at": at, "via": None}
    if below is None:
        return {"kind": "author", "at": at, "via": None}
    me = below.f_locals.get("self")
    via = f"{type(me).__name__}.{below.f_code.co_name}" if me is not None else below.f_code.co_name
    return {"kind": "compiled" if isinstance(me, (M.Animation, M.Scene)) else "author-call", "at": at, "via": via}


def _wrap(name, fn):
    def read(self, *a, **k):
        st = CURRENT[0]
        if st is None or st.busy or st.in_play or st.closed or not st.plays:
            return fn(self, *a, **k)
        st.busy += 1  # held through the read itself too: the release's own reads inside it are not the scene's
        try:
            try:
                st.read(self, name, fn, a, k, _caller_is_author(2), _site(2))
            except Exception as e:  # noqa: BLE001 - the instrument's own fault is recorded, never the scene's
                st.faults.append(f"{name}: {type(e).__name__}: {e}"[:300])
            return fn(self, *a, **k)
        finally:
            st.busy -= 1

    read._playreads = True
    return read


def _install():
    seen, stack = set(), [M.Mobject]
    while stack:
        cls = stack.pop()
        if cls in seen:
            continue
        seen.add(cls)
        stack.extend(cls.__subclasses__())
        for name in READS:
            fn = cls.__dict__.get(name)
            if callable(fn) and not getattr(fn, "_playreads", False):
                setattr(cls, name, _wrap(name, fn))
        for name in PROPS:
            p = cls.__dict__.get(name)
            if isinstance(p, property) and p.fget is not None and not getattr(p.fget, "_playreads", False):
                setattr(cls, name, property(_wrap(name, p.fget), p.fset, p.fdel))


# -- rates --------------------------------------------------------------------------------------------------------
def _num(v):
    if isinstance(v, numbers.Real):
        return float(v)
    if isinstance(v, np.ndarray) and v.shape == ():
        return float(v)
    return None


def _snap(r):
    return 0.0 if abs(r) <= EPS else 1.0 if abs(r - 1.0) <= EPS else r


def _new_ends(anim, p, rate_only=False):
    try:
        if rate_only:
            vals = [anim.rate_func(p)]
        else:
            n = 1
            if getattr(anim, "lag_ratio", 0):
                n = max(1, len(anim.mobject.get_family()))
            vals = [anim.get_sub_alpha(p, i, n) for i in range(n)]
    except Exception:  # noqa: BLE001
        return None
    got = [_num(v) for v in vals]
    if any(v is None for v in got) or max(got) - min(got) > EPS:
        return None
    return _snap(got[0])


def _old_end(anim):
    try:
        r = _num(anim.rate_func(0.0 if getattr(anim, "reverse_rate_function", False) else 1.0))
    except Exception:  # noqa: BLE001
        return None
    return r


def _mobjects_in(v, out):
    if isinstance(v, M.Mobject):
        out.append(v)
    elif isinstance(v, (list, tuple)):
        for x in v:
            _mobjects_in(x, out)
    elif isinstance(v, dict):
        for x in v.values():
            _mobjects_in(x, out)
    return out


def _cname(a):
    return type(a).__name__


NON_WRITERS = {"Wait", "Add", "Flash", "Circumscribe", "Broadcast", "ShowPassingFlashWithThinningStrokeWidth", "FocusOn"}
OWN_SHAPES = {"Flash", "Circumscribe", "Broadcast", "ShowPassingFlashWithThinningStrokeWidth"}
RECORDED = {"FadeToColor", "ScaleInPlace", "Indicate", "GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow",
            "SpinInFromNothing"}
BACKWARDS = {"GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing"}


def _shape_of(a):
    """The argument shape that decides a leaf: its class, its rate's ends, reversal and lag."""
    d = {"class": _cname(a), "reverse": bool(getattr(a, "reverse_rate_function", False)),
         "lag": float(getattr(a, "lag_ratio", 0) or 0)}
    for p in (0.0, 1.0):
        try:
            d[f"rate{int(p)}"] = _num(a.rate_func(p))
        except Exception:  # noqa: BLE001
            d[f"rate{int(p)}"] = None
    return d


# -- the new rule: `_leaves`, `_decide`, `_several` ---------------------------------------------------------------
def new_leaves(a, out, end):
    n = _cname(a)
    if isinstance(a, M.ChangeSpeed):
        held = a.anim
        if isinstance(held, M.AnimationGroup):
            return new_leaves(held, out, None)
        lag = getattr(held, "lag_ratio", 0)
        if _cname(held) != "_MethodAnimation" or type(lag) is not float or lag:
            out.append((held, ("unknown", f"ChangeSpeed over {_cname(held)} lag {lag!r}")))
            return
        if a.rate_func is M.linear:  # a float-valued rate: the remap ends at 1 ("speed_linear")
            return new_leaves(held, out, 1.0)
        saved = (getattr(a, "t", None), M.ChangeSpeed.dt, M.ChangeSpeed.is_changing_dt)
        try:
            r = _num(held.rate_func(1.0))  # the remapped rate the release set on it (`func`)
        except Exception:  # noqa: BLE001
            r = None
        finally:
            if saved[0] is not None:
                a.t = saved[0]
            M.ChangeSpeed.dt, M.ChangeSpeed.is_changing_dt = saved[1], saved[2]
        if r is None:
            out.append((held, ("unknown", "no number")))
            return
        if _snap(r) != 0.0:
            out.append((held, ("unknown", "ChangeSpeed remap ends short of 0")))
            return
        return new_leaves(held, out, 0.0)
    if n in OWN_SHAPES:
        out.append((a, ("noop",)))
        return
    if isinstance(a, M.AnimationGroup):
        for x in a.animations:
            new_leaves(x, out, None)
        return
    out.append((a, new_decide(a, end)))


def _paints_only(a):
    n = _cname(a)
    if n == "FadeToColor":
        return True
    return n == "_MethodAnimation" and bool(a.methods) and all(m.method.__name__ in PAINT_METHODS for m in a.methods)


COVERED = {"FadeToColor": (0.0, 1.0), "ScaleInPlace": (1.0,)}  # the rest of RECORDED: (0.0,)
# `script_state._beside`: the classes whose proved end holds beside animations touching nothing of theirs (by identity)
BESIDE = {"_MethodAnimation", "Rotate", "Rotating", "FadeToColor", "ScaleInPlace", "Indicate", "GrowFromPoint",
          "GrowFromCenter", "GrowFromEdge", "GrowArrow", "SpinInFromNothing", "FadeIn", "FadeOut", "Create", "Write",
          "DrawBorderThenFill", "Wiggle", "ApplyWave", "ShowPassingFlash"}
RULES = ("cut", "opt1", "opt1t")  # opt1t: option 1 with TransformFromCopy beside others (C3's class 1, run 6)


def new_decide(a, end):
    n = _cname(a)
    e1 = end if end is not None else _new_ends(a, 1.0)
    if n in ("Wait", "Add", "Flash", "Circumscribe", "Broadcast", "ShowPassingFlashWithThinningStrokeWidth",
             "FocusOn", "ShowPassingFlash", "FadeTransform", "FadeTransformPieces"):
        return ("noop",)
    if isinstance(a, _MethodAnimation) and n == "_MethodAnimation":
        ops = []
        for m in a.methods:
            _mobjects_in(list(m.args), ops)
            _mobjects_in(dict(m.kwargs), ops)
        return ("noop",) if e1 == 0.0 else ("edit", ops) if e1 == 1.0 else ("unknown", f"partway {e1}")
    if n == "Rotate":
        return ("noop",) if e1 == 0.0 else ("edit", []) if e1 == 1.0 else ("unknown", f"partway {e1}")
    if n == "Rotating":
        r = _new_ends(a, 1.0, rate_only=True)
        return ("edit", []) if r in (0.0, 1.0) else ("unknown", f"Rotating rate end {r}")
    if n in RECORDED:
        if e1 is None:
            return ("unknown", "no number")
        shape = _snap(1.0 - e1 if n in BACKWARDS else e1)
        if shape not in COVERED.get(n, (0.0,)):
            return ("unknown", f"{n} shape {shape} not covered")
        ops = _mobjects_in([getattr(a, "point", None)], []) if n in BACKWARDS else []
        return ("noop",) if shape == 0.0 else ("edit", ops)
    if n == "FadeIn":
        return ("noop",) if e1 == 1.0 else ("unknown", f"FadeIn ends at {e1}")
    if n == "FadeOut":
        e0 = _new_ends(a, 0.0)
        return ("noop",) if e0 == 0.0 else ("unknown", f"FadeOut clean-up at {e0}")
    if n in ("Create", "Write", "DrawBorderThenFill"):
        if getattr(a, "reverse", False):
            return ("unknown", "Write reversed")
        return ("noop",) if e1 == 1.0 else ("unknown", f"reveal ends at {e1}")
    if n == "ShowIncreasingSubsets":
        r = _new_ends(a, 1.0, rate_only=True)
        return ("partial", {"paint"}, [a.mobject]) if r == 1.0 else ("unknown", f"ShowIncreasingSubsets rate end {r}")
    if n in ("Wiggle", "ApplyWave"):
        return ("noop",) if e1 in (0.0, 1.0) else ("unknown", f"partway {e1}")
    if n == "TransformFromCopy":
        e0 = _new_ends(a, 0.0)
        return ("partial", {"points"}, [a.mobject]) if e0 == 0.0 else ("unknown", f"partway {e0}")
    if n == "ReplacementTransform":
        if e1 == 0.0:
            return ("partial", {"points"}, [a.mobject])
        return ("replace", [a.target_mobject]) if e1 == 1.0 else ("unknown", f"partway {e1}")
    if n == "MoveAlongPath":
        r = _new_ends(a, 1.0, rate_only=True)
        return ("edit", [a.path]) if r in (0.0, 1.0) else ("unknown", f"rate end {r}")
    return ("unknown", f"{n} is not on the proved list")


# -- the old rule: `_apply` at 49e9dc5dc ------------------------------------------------------------------------
OLD_NOOP = {"Wait", "Add", "TransformFromCopy", "FadeTransform", "FadeTransformPieces", "FocusOn", "Wiggle",
            "ApplyWave"}
OLD_RECORDED = RECORDED | {"Restore", "ApplyPointwiseFunctionToCenter"}


def old_leaves(a, out, seq):
    n = _cname(a)
    if n in OWN_SHAPES or n == "Blink":
        out.append((a, seq, ("noop",)))
        return
    if isinstance(a, M.AnimationGroup):
        inner = isinstance(a, M.Succession) or (a.lag_ratio >= 1 and len(a.animations) > 1)
        for x in a.animations:
            old_leaves(x, out, inner)
        return
    if isinstance(a, M.ChangeSpeed):
        return old_leaves(a.anim, out, seq)
    out.append((a, seq, old_decide(a)))


def old_decide(a):
    n = _cname(a)
    if n in OLD_NOOP or isinstance(a, (M.FadeIn, M.FadeOut)):
        return ("noop",)
    if isinstance(a, (M.Uncreate, M.Unwrite)):
        return ("unknown", "uncreate")
    if isinstance(a, (M.Create, M.DrawBorderThenFill, M.ShowIncreasingSubsets, M.SpiralIn, M.ShowPartial)):
        return ("noop",)
    r = _old_end(a)
    if n in ("_MethodAnimation", "Rotate", "Rotating") or n in OLD_RECORDED:
        if r is not None and n in BACKWARDS:
            r = 1.0 - r
        if r is None:
            return ("unknown", "no number")
        if abs(r) <= EPS:
            return ("noop",)
        if abs(r - 1) > EPS:
            return ("unknown", f"partway {r}")
        return ("edit",)
    if n == "MoveAlongPath":
        return ("unknown", "no number") if r is None else ("move", r)
    if n == "ReplacementTransform":
        if r is not None and abs(r) <= EPS:
            return ("noop",)
        return ("replace",) if r is not None and abs(r - 1) <= EPS else ("unknown", "partway")
    return ("unknown", f"{n} not ported")


# -- the mirror of one scene -------------------------------------------------------------------------------------
class State:
    def __init__(self, scene):
        self.scene = scene
        self.plays = 0
        self.busy = 0
        self.in_play = 0
        self.faults = []
        self.unk = {r: {} for r in RULES}  # rule -> id -> (why, reads)
        self.old_unknown = {}
        self.nshadow = {}  # opt1's shadows: id(real) -> copy
        self.nfrozen = {}
        self.shadow = {}  # id(real) -> the old rule's shadow (a copy)
        self.pinned = []
        self.parents = {}  # id(child) -> [parent]
        self.played_on = set()  # ids of mobjects on the scene during a play (an updater on one refuses both)
        self.reads = 0
        self.first_old = None
        self.first = {r: None for r in RULES}
        self.newly = {r: [] for r in RULES}  # reads the rule refuses and the old answered (capped per site kind)
        self.counts = {r: {} for r in RULES}  # rule -> site kind -> reads newly refused
        self.answers = []  # reads opt1 answers where cut refuses, against the release (capped per site kind)
        self.answer_counts = {}
        self.pending = None
        self.frozen = {}
        self.closed = False  # construct returned: what the renderer reads after it is not the script's

    # family and owners
    def _index(self, roots):
        for r in roots:
            for m in r.get_family():
                for c in m.submobjects:
                    lst = self.parents.setdefault(id(c), [])
                    if not any(p is m for p in lst):
                        lst.append(m)

    def owners(self, h):
        out, stack, seen = [], [h], {id(h)}
        while stack:
            x = stack.pop()
            for p in self.parents.get(id(x), ()):
                if id(p) not in seen:
                    seen.add(id(p))
                    out.append(p)
                    stack.append(p)
        return out

    def fam(self, h):
        return {id(x) for x in h.get_family()} | {id(x) for x in self.owners(h)}

    def own(self, h):
        return {id(x) for x in h.get_family()}

    def mark(self, table, h, why):
        for x in list(h.get_family()) + self.owners(h):
            table.setdefault(id(x), why)
            self.pinned.append(x)

    def mark_new(self, rule, h, why, reads=None):
        """The SDK's `mark_unknown`: a mark refusing every read stands over one refusing some; two partial ones join."""
        table = self.unk[rule]
        for x in list(h.get_family()) + self.owners(h):
            cur = table.get(id(x))
            if cur is None or (cur[1] is not None and reads is None):
                table[id(x)] = (why, reads)
            elif cur[1] is not None and not set(reads) <= set(cur[1]):
                table[id(x)] = (cur[0], set(cur[1]) | set(reads))
            self.pinned.append(x)

    # opt1's shadows: made when an edit first reaches an object, with its outermost owner's family; a member that has
    # a shadow already keeps its state in the new copy (the SDK's `touch` reuses it through its memo)
    def ntouch(self, h):
        top = h
        while self.parents.get(id(top)):
            top = self.parents[id(top)][0]
        if id(top) not in self.nshadow or id(h) not in self.nshadow:
            c = top.copy()
            for real, mine in zip(top.get_family(), c.get_family()):
                had = self.nshadow.get(id(real))
                if had is not None:
                    mine.points = had.points.copy()
                    if hasattr(mine, "match_style"):
                        mine.match_style(had, family=False)
                self.nshadow[id(real)] = mine
                self.pinned.append(real)
            if id(h) not in self.nshadow:
                self.nshadow[id(h)] = h.copy()
                self.pinned.append(h)
        return self.nshadow[id(h)]

    def nview(self, h):
        got = self.nshadow.get(id(h))
        if got is not None:
            return got
        fam = h.get_family()
        if not any(id(x) in self.nshadow for x in fam):
            return h
        c = h.copy()
        for real, mine in zip(fam, c.get_family()):
            s = self.nshadow.get(id(real))
            if s is not None and real is not h:
                mine.points = s.points.copy()
                mine.match_style(s, family=False) if hasattr(mine, "match_style") else None
        return c

    def _new_arg(self, v):
        if isinstance(v, M.Mobject):
            got = self.nfrozen.get(id(v))
            return got if got is not None else self.nview(v)
        if isinstance(v, (list, tuple)):
            return type(v)(self._new_arg(x) for x in v)
        return v

    def _replay_new(self, a, d, h):
        """opt1's replay of a leaf it carries out, on its own shadows (`script_state._decide`'s edits)."""
        n = _cname(a)
        if d[0] == "replace":
            worn = self.nfrozen.get(id(a.target_mobject))
            self.nshadow[id(h)] = (worn if worn is not None else self.nview(a.target_mobject)).copy()
            return
        s = self.ntouch(h)
        if n == "_MethodAnimation":
            for m in a.methods:
                m.method.__func__(s, *[self._new_arg(x) for x in m.args],
                                  **{k: self._new_arg(v) for k, v in m.kwargs.items()})
        elif n in ("Rotate", "Rotating"):
            r = 1.0 if n == "Rotate" else _new_ends(a, 1.0, rate_only=True)
            kw = {"axis": a.axis}
            if a.about_point is not None:
                kw["about_point"] = a.about_point
            elif getattr(a, "about_edge", None) is not None and n == "Rotating":
                kw["about_edge"] = a.about_edge
            s.rotate(r * a.angle, **kw)
        elif n in ("FadeToColor", "ScaleInPlace"):
            a.method.__func__(s, *a.method_args)
        elif n == "MoveAlongPath":
            r = _new_ends(a, 1.0, rate_only=True)
            s.move_to(self._new_arg(a.path).point_from_proportion(r))
        else:
            raise ValueError(f"no replay for {n}")

    def updated(self, h):
        return any(x.updaters and id(x) in self.played_on for x in list(h.get_family()) + self.owners(h))

    # the old rule's view of an object: its shadow, a copy over the shadows its family holds, or itself
    def view(self, h):
        got = self.shadow.get(id(h))
        if got is not None:
            return got
        fam = h.get_family()
        if not any(id(x) in self.shadow for x in fam):
            return h
        c = h.copy()
        for real, mine in zip(fam, c.get_family()):
            s = self.shadow.get(id(real))
            if s is not None and real is not h:
                mine.points = s.points.copy()
                mine.match_style(s, family=False) if hasattr(mine, "match_style") else None
        return c

    def touch(self, h):
        """The old rule's shadow of `h`, made with its outermost owner's family at its first play."""
        if id(h) in self.shadow:
            return self.shadow[id(h)]
        top = h
        while self.parents.get(id(top)):
            top = self.parents[id(top)][0]
        c = top.copy()
        for real, mine in zip(top.get_family(), c.get_family()):
            if id(real) not in self.shadow:
                self.shadow[id(real)] = mine
                self.pinned.append(real)
        if id(h) not in self.shadow:
            self.shadow[id(h)] = h.copy()
            self.pinned.append(h)
        return self.shadow[id(h)]

    # a play
    def before(self, anims):
        self.plays += 1
        roots = list(self.scene.mobjects)
        for a in anims:
            roots.append(a.mobject)
            for x in _mobjects_in([getattr(a, k, None) for k in ("path", "target_mobject")], []):
                roots.append(x)
        self._index(roots)
        for m in self.scene.mobjects:
            for x in m.get_family():
                self.played_on.add(id(x))
        new, old = [], []
        for a in anims:
            new_leaves(a, new, None)
            old_leaves(a, old, False)
        # the old rule's shadows of every subject, as they stood before this play
        for a, _, _ in old:
            if getattr(a, "mobject", None) is not None:
                self.touch(a.mobject)
        # opt1's shadows of every subject an edit may reach, as they stood before this play, and its operands then
        self.nfrozen = {}
        for a, d in new:
            if d[0] in ("edit", "replace") and getattr(a, "mobject", None) is not None:
                for op in d[1]:
                    if id(op) not in self.nfrozen:
                        self.nfrozen[id(op)] = self.nview(op).copy()
                self.ntouch(a.mobject)
        # the old rule's parallel snapshot (one scope a play): operands it reads as the play began
        self.frozen = {}
        self.pending = (new, old)
        f = sys._getframe(1)
        while f is not None and not f.f_code.co_filename.startswith(WORK):
            f = f.f_back
        self.play_at = f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}" if f is not None else None
        self.play_leaves = [[_cname(a), _cname(getattr(a, "mobject", None)), id(getattr(a, "mobject", None)) % 100000, d[0]] for a, d in new]

    def after(self):
        new, old = self.pending
        self.pending = None
        for rule in RULES:
            self._settle_new(rule, new)
        self._apply_old(old)
        self.frozen = {}
        self.nfrozen = {}

    def _apart(self, acting, copies=False):
        """`script_state._apart`: why a play of several is not answered leaf by leaf, or None. `copies`: with
        TransformFromCopy beside others (its source, Manim's `target_mobject`, counted with its target)."""
        seen = []
        for a, d in acting:
            n = _cname(a)
            tfc = copies and n == "TransformFromCopy"
            if n not in BESIDE and not tfc:
                return f"{n} not beside others"
            if d[0] not in ("noop", "edit") and not (tfc and d[0] == "partial"):
                return f"{n} end not proved"
            if d[0] == "edit" and d[1]:
                return f"{n} reads another object"
            h = getattr(a, "mobject", None)
            if h is None:
                return f"{n} has no subject"
            fam, above = self.own(h), {id(x) for x in self.owners(h)}
            if tfc:
                src = a.target_mobject
                fam, above = fam | self.own(src), above | {id(x) for x in self.owners(src)}
            for other, f2, a2 in seen:
                if fam & f2 or fam & a2 or f2 & above:
                    return f"{n} and {other} share an object"
            seen.append((n, fam, above))
        return None

    def _settle_new(self, rule, leaves):
        acting = [(a, d) for a, d in leaves if _cname(a) not in NON_WRITERS]
        base = {"play_at": getattr(self, "play_at", None), "leaves": getattr(self, "play_leaves", None)}
        if len(acting) > 1:
            reason = ("several animations in one play" if rule == "cut" else
                      self._apart(acting, copies=rule == "opt1t"))
            if reason is not None:
                for a, d in acting:
                    h = getattr(a, "mobject", None)
                    if h is None:
                        continue
                    paint = _paints_only(a) or (d[0] == "partial" and set(d[1]) == {"paint"})
                    why = dict(base, leaf=_shape_of(a), subject=id(h) % 100000,
                               why="several animations in one play" + ("" if rule == "cut" else f": {reason}"))
                    self.mark_new(rule, h, why, {"paint"} if paint else None)
                return
        for a, d in acting:
            if d[0] == "noop":
                continue
            h = getattr(a, "mobject", None)
            why = dict(base, leaf=_shape_of(a), subject=id(h) % 100000)
            if d[0] == "unknown":
                why["why"] = d[1]
                if h is not None:
                    self.mark_new(rule, h, why)
                continue
            if d[0] == "partial":
                why["why"] = f"partial {sorted(d[1])}"
                for x in d[2]:
                    self.mark_new(rule, x, why, set(d[1]))
                continue
            table = self.unk[rule]
            bad = None
            if any(id(x) in table for x in list(h.get_family()) + self.owners(h)):
                bad = "subject holds an unknown object"
            for op in (d[1] if bad is None else ()):
                if any(id(x) in table for x in list(op.get_family()) + self.owners(op)) or self.updated(op):
                    bad = "unknown operand"
                    break
            if bad is not None:
                why["why"] = bad
                self.mark_new(rule, h, why)
                continue
            if rule == "opt1t":
                try:
                    self._replay_new(a, d, h)
                except Exception as e:  # noqa: BLE001 - a replay the mirror cannot make: unknown to opt1
                    why["why"] = f"opt1t replay {type(e).__name__}"
                    self.mark_new(rule, h, why)
                    continue
            if d[0] == "replace":  # the SDK's `_replaced`: members and owners unknown, the source's points
                for x in h.get_family()[1:] + self.owners(h):
                    table.setdefault(id(x), (dict(why, why="replaced members"), None))
                    self.pinned.append(x)
                cur = table.get(id(h))
                if cur is None:
                    table[id(h)] = (dict(why, why="replaced points"), {"points"})
                elif cur[1] is not None:
                    table[id(h)] = (cur[0], set(cur[1]) | {"points"})
                self.pinned.append(h)

    def _apply_old(self, leaves):
        for a, seq, d in leaves:
            h = getattr(a, "mobject", None)
            if d[0] == "noop" or h is None:
                continue
            if d[0] == "unknown":
                self.mark(self.old_unknown, h, {"leaf": _shape_of(a), "why": d[1]})
                continue
            try:
                self._replay_old(a, d, h)
            except Exception as e:  # noqa: BLE001 - the old rule's replay failing: unknown there too
                self.mark(self.old_unknown, h, {"leaf": _shape_of(a), "why": f"replay {type(e).__name__}"})

    def _old_arg(self, v):
        if isinstance(v, M.Mobject):
            got = self.frozen.get(id(v))
            return got if got is not None else self.view(v)
        if isinstance(v, (list, tuple)):
            return type(v)(self._old_arg(x) for x in v)
        return v

    def _freeze(self, h):
        if id(h) not in self.frozen:
            self.frozen[id(h)] = self.view(h).copy()

    def _replay_old(self, a, d, h):
        n = _cname(a)
        self._freeze(h)
        s = self.touch(h)
        if d[0] == "edit":
            if n == "_MethodAnimation":
                for m in a.methods:
                    m.method.__func__(s, *[self._old_arg(x) for x in m.args],
                                      **{k: self._old_arg(v) for k, v in m.kwargs.items()})
            elif n in ("Rotate", "Rotating"):
                kw = {"axis": a.axis}
                if a.about_point is not None:
                    kw["about_point"] = a.about_point
                elif getattr(a, "about_edge", None) is not None and n == "Rotating":
                    kw["about_edge"] = a.about_edge
                s.rotate(a.angle, **kw)
            elif n in ("FadeToColor", "ScaleInPlace"):
                a.method.__func__(s, *a.method_args)
            elif n in BACKWARDS:
                s.become(a.starting_mobject)  # the old rule's backwards shape 1: the shrunk start
            else:
                s.become(a.target_copy if hasattr(a, "target_copy") else a.target_mobject)
        elif d[0] == "move":
            path = self.frozen.get(id(a.path))
            path = path if path is not None else self.view(a.path)
            s.move_to(path.point_from_proportion(min(max(d[1], 0.0), 1.0)))
        elif d[0] == "replace":
            t = a.target_mobject
            if any(id(x) in self.old_unknown for x in t.get_family()):
                self.mark(self.old_unknown, h, {"leaf": _shape_of(a), "why": "target unknown"})
                return
            worn = self.frozen.get(id(t))
            worn = (worn if worn is not None else self.view(t)).copy()
            for x in h.get_family()[1:] + self.owners(h):
                self.old_unknown.setdefault(id(x), {"leaf": _shape_of(a), "why": "replaced members"})
            self.shadow[id(h)] = worn

    # a read
    CAP = 12  # events kept per rule and site kind

    def read(self, h, name, fn, a, k, site, where):
        self.reads += 1
        if self.updated(h):
            return  # an updater moves it: every rule refuses
        fam = list(h.get_family()) + self.owners(h)
        marks = {r: next((self.unk[r][id(x)][0] for x in fam
                          if id(x) in self.unk[r] and _refuses(self.unk[r][id(x)][1], name)), None) for r in RULES}
        old = next((self.old_unknown[id(x)] for x in fam if id(x) in self.old_unknown), None)
        at = f"{os.path.relpath(site[0], WORK)}:{site[1]}" if site else None
        kind = where["kind"]
        for r in RULES:
            if marks[r] is not None and self.first[r] is None:
                self.first[r] = {"read": name, "obj": _cname(h), "at": at, "site": where, "why": marks[r],
                                 "play": self.plays}
        if old is not None and self.first_old is None:
            self.first_old = {"read": name, "obj": _cname(h), "at": at, "site": where, "why": old, "play": self.plays}
        judged = None
        if old is None:
            for r in RULES:
                if marks[r] is None:
                    continue
                c = self.counts[r]
                c[kind] = c.get(kind, 0) + 1
                if c[kind] > self.CAP:
                    continue
                if judged is None:
                    judged = self._judge(fn, h, a, k, self.view, self._old_arg)
                self.newly[r].append(dict(judged, read=name, obj=_cname(h), at=at, site=where, why=marks[r],
                                          play=self.plays))
        if marks["cut"] is not None and marks["opt1t"] is None:
            c = self.answer_counts
            c[kind] = c.get(kind, 0) + 1
            if c[kind] <= self.CAP:
                ev = self._judge(fn, h, a, k, self.nview, self._new_arg)
                self.answers.append(dict(ev, read=name, obj=_cname(h), at=at, site=where, play=self.plays,
                                         cut_why=marks["cut"]))

    def _judge(self, fn, h, a, k, view, arg):
        """The release's value of the read against a rule's answer (its view of `h`, its arguments as it holds them)."""
        try:
            ce = fn(h, *a, **k)
        except Exception as e:  # noqa: BLE001
            ce = e
        try:
            was = fn(view(h), *[arg(x) for x in a], **k)
        except Exception as e:  # noqa: BLE001
            was = e
        if isinstance(ce, Exception) or isinstance(was, Exception):
            same = type(ce) is type(was)
            return {"kind": "raises", "wrong": not same, "error": f"ce {type(ce).__name__}, rule {type(was).__name__}"}
        try:
            return _compare(ce, was)
        except Exception as e:  # noqa: BLE001
            return {"kind": "error", "wrong": None, "error": f"{type(e).__name__}: {e}"[:200]}


def _compare(ce, was):
    if isinstance(ce, M.Mobject):
        try:
            d = float(np.max(np.abs(ce.get_all_points() - was.get_all_points()))) if len(ce.get_all_points()) == len(
                was.get_all_points()) else float("inf")
            d = max(d, abs(float(ce.get_fill_opacity()) - float(was.get_fill_opacity())),
                    abs(float(ce.get_stroke_opacity()) - float(was.get_stroke_opacity())))
            same_colour = M.ManimColor(ce.get_color()).to_hex() == M.ManimColor(was.get_color()).to_hex()
        except Exception as e:  # noqa: BLE001
            return {"kind": "copy", "error": str(e)[:200]}
        return {"kind": "copy", "diff": d, "wrong": d > TOL or not same_colour}
    try:
        x, y = np.asarray(ce, dtype=float), np.asarray(was, dtype=float)
        if x.shape != y.shape:
            return {"kind": "numeric", "diff": float("inf"), "wrong": True}
        d = float(np.max(np.abs(x - y))) if x.size else 0.0
        return {"kind": "numeric", "diff": d, "wrong": d > TOL, "ce": _short(x), "old": _short(y)}
    except (TypeError, ValueError):
        pass
    try:
        hx, hy = M.ManimColor(ce).to_hex(), M.ManimColor(was).to_hex()
        return {"kind": "colour", "wrong": hx != hy, "ce": hx, "old": hy}
    except Exception:  # noqa: BLE001
        return {"kind": "other", "wrong": None, "ce": repr(ce)[:80], "old": repr(was)[:80]}


def _short(x):
    return [round(float(v), 4) for v in np.ravel(x)[:6]]


# -- the hooks ---------------------------------------------------------------------------------------------------
_compile = M.Scene.compile_animation_data
_play = M.Scene.play


def compile_animation_data(self, *args, **kwargs):
    out = _compile(self, *args, **kwargs)
    st = CURRENT[0]
    if st is not None and st.scene is self and st.pending is None and not st.busy:
        try:
            st.before(list(self.animations or ()))
        except Exception as e:  # noqa: BLE001
            st.faults.append(f"before: {type(e).__name__}: {e}"[:300])
            st.pending = None
    return out


def play(self, *args, **kwargs):
    st = CURRENT[0]
    mine = st is not None and st.scene is self
    if mine:
        st.in_play += 1
    try:
        return _play(self, *args, **kwargs)
    finally:
        if mine:
            st.in_play -= 1
            if st.pending is not None and not st.in_play:
                try:
                    st.after()
                except Exception as e:  # noqa: BLE001
                    st.faults.append(f"after: {type(e).__name__}: {e}"[:300])
                    st.pending = None


def _quiet(fn):
    """`fn` with no read counted: `.animate` builds its target on a copy at the line, eagerly, where the SDK
    records the calls and reads nothing then."""
    def run(*a, **k):
        st = CURRENT[0]
        if st is None:
            return fn(*a, **k)
        st.busy += 1
        try:
            out = fn(*a, **k)
        finally:
            st.busy -= 1
        if callable(out) and getattr(out, "__name__", "") == "update_target":
            return _quiet(out)
        return out

    return run


from manim.mobject.mobject import _AnimationBuilder  # noqa: E402

_AnimationBuilder.__init__ = _quiet(_AnimationBuilder.__init__)
_AnimationBuilder.__getattr__ = _quiet(_AnimationBuilder.__getattr__)
_AnimationBuilder.__call__ = _quiet(_AnimationBuilder.__call__)
M.Scene.compile_animation_data = compile_animation_data
M.Scene.play = play
_install()


def run_scene(cls, name):
    settle()
    np.random.seed(0)
    scene = cls()
    st = State(scene)
    body = scene.construct

    def construct(*a, **k):
        try:
            return body(*a, **k)
        finally:
            st.closed = True

    scene.construct = construct
    CURRENT[0] = st
    err = None
    try:
        scene.render()
    except BaseException as e:  # noqa: BLE001
        err = type(e).__name__ + ": " + (str(e).splitlines() or [""])[0][:200]
    finally:
        CURRENT[0] = None
    return {"t": "playreads", "scene": name, "error": err, "plays": st.plays, "reads": st.reads,
            "old_refused": st.first_old, "faults": st.faults[:10],
            "rules": {r: {"refused": st.first[r], "newly": st.newly[r], "counts": st.counts[r]} for r in RULES},
            "opt1_answers": st.answers, "opt1_answer_counts": st.answer_counts, "answers_form": "opt1t"}


# -- planted validation scenes -----------------------------------------------------------------------------------
class PlantedWrong(M.Scene):  # expected: newly refused, wrong read
    def construct(self):
        a = M.Square()
        self.add(a)
        self.play(M.FadeIn(a, shift=M.UP, rate_func=M.there_and_back))
        a.get_center()


class PlantedRight(M.Scene):  # expected: newly refused, right read (Blink is off the list; it leaves the centre)
    def construct(self):
        a = M.Square()
        self.add(a)
        self.play(M.Blink(a))
        a.get_center()


class PlantedFamily(M.Scene):  # expected: newly refused through a member, wrong read
    def construct(self):
        a, b = M.Square(), M.Circle().shift(2 * M.RIGHT)
        g = M.VGroup(a, b)
        self.add(g)
        self.play(M.FadeIn(a, shift=M.UP, rate_func=M.there_and_back))
        g.get_center()


class PlantedOperand(M.Scene):  # expected: newly refused through an unknown operand, wrong read
    def construct(self):
        a, b = M.Square(), M.Circle().shift(3 * M.LEFT)
        self.add(a, b)
        self.play(a.animate(rate_func=lambda t: 0.5 * t).shift(M.RIGHT))
        self.play(b.animate.move_to(a))
        b.get_center()


class PlantedProved(M.Scene):  # expected: answered by both (a proved play)
    def construct(self):
        a = M.Square()
        self.add(a)
        self.play(a.animate.shift(M.RIGHT))
        a.get_center()


class PlantedCovered(M.Scene):  # expected: answered (two paint chains on one subject, the last covers the first)
    def construct(self):
        a = M.Square()
        self.add(a)
        self.play(a.animate.set_color(M.RED), a.animate.set_color(M.BLUE))
        a.get_center()


class PlantedComposed(M.Scene):  # expected: answered (two paint chains in one play: the geometry stays known)
    def construct(self):
        a = M.Square()
        self.add(a)
        self.play(a.animate.set_stroke(opacity=0.35), a.animate.set_fill(opacity=0.35))
        a.get_center()


class PlantedSuccession(M.Scene):  # expected: newly refused, right read (a play of several animations, cut)
    def construct(self):
        d, path = M.Dot(), M.Line(2 * M.LEFT, 2 * M.RIGHT + M.UP)
        self.add(d, path)
        self.play(M.Succession(M.FadeIn(d), M.MoveAlongPath(d, path), M.FadeOut(d)))
        d.get_center()


class PlantedLagged(M.Scene):  # expected: newly refused, wrong read (a lagged group begins the fade at once)
    def construct(self):
        d, path = M.Dot(), M.Line(2 * M.LEFT, 2 * M.RIGHT + M.UP)
        self.add(d, path)
        self.play(M.AnimationGroup(M.FadeIn(d), M.MoveAlongPath(d, path), M.FadeOut(d), lag_ratio=1))
        d.get_center()


class PlantedSeveral(M.Scene):  # expected: cut refuses, right read; opt1 answers (two moves apart)
    def construct(self):
        a, b = M.Square(), M.Circle().shift(2 * M.LEFT)
        self.add(a, b)
        self.play(a.animate.shift(M.RIGHT), b.animate.shift(M.UP))
        a.get_center()


class PlantedApartOperand(M.Scene):  # expected: both forms refuse, right read (b reads a, which the play moves)
    def construct(self):
        a, b = M.Square(), M.Circle().shift(3 * M.LEFT)
        self.add(a, b)
        self.play(a.animate.shift(M.RIGHT), b.animate.next_to(a, M.UP))
        b.get_center()


class PlantedNested(M.Scene):  # expected: both forms refuse, wrong read (the fade, listed later, undoes the shift)
    def construct(self):
        a, b = M.Square(), M.Circle().shift(3 * M.LEFT)
        self.add(a, b)
        self.play(a.animate.shift(M.RIGHT), M.FadeIn(M.VGroup(a, b), shift=M.UP))
        a.get_center()


class PlantedTfcBeside(M.Scene):  # expected: cut and opt1 refuse, right read; opt1t answers the target's box
    def construct(self):
        a, b, c = M.Square(), M.Circle().shift(3 * M.LEFT), M.Triangle().shift(2 * M.DOWN)
        self.add(a, b, c)
        self.play(M.TransformFromCopy(a, b), M.FadeIn(c))
        b.get_center()


class PlantedOwnerAfter(M.Scene):  # expected: cut refuses, wrong read (old shadows stale); opt1 answers, right
    def construct(self):
        a, b = M.Square(), M.Circle().shift(3 * M.LEFT)
        self.add(a, b)
        self.play(M.FadeIn(a), M.FadeIn(b))
        g = M.VGroup(a, b)
        self.play(g.animate.scale(0.72).move_to([0, 2.35, 0]))
        a.get_center()


# per form: (cut, opt1, opt1t)
PLANTED = {"PlantedWrong": ("wrong",) * 3, "PlantedRight": ("right",) * 3, "PlantedFamily": ("wrong",) * 3,
           "PlantedOperand": ("wrong",) * 3, "PlantedProved": ("answered",) * 3,
           "PlantedCovered": ("answered",) * 3, "PlantedComposed": ("answered",) * 3,
           "PlantedSuccession": ("right",) * 3, "PlantedLagged": ("wrong",) * 3,
           "PlantedSeveral": ("right", "answered", "answered"), "PlantedApartOperand": ("right",) * 3,
           "PlantedNested": ("wrong",) * 3, "PlantedOwnerAfter": ("wrong", "answered", "answered"),
           "PlantedTfcBeside": ("right", "right", "answered")}


def verdict(rec, rule):
    got = rec["rules"][rule]
    if got["refused"] is None:
        return "answered"
    if rec["old_refused"] is not None:
        return "both"
    first = got["newly"][0] if got["newly"] else None
    if first is None or first.get("wrong") is None:
        return "unclassified"
    return "wrong" if first["wrong"] else "right"


out = open(OUT, "a")
if MODE == "planted":
    for name, want in PLANTED.items():
        rec = run_scene(globals()[name], name)
        rec["want"], rec["got"] = list(want), [verdict(rec, r) for r in RULES]
        out.write(json.dumps(rec) + "\n")
    sys.exit(0)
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
except BaseException as e:  # noqa: BLE001
    out.write(json.dumps({"t": "playreads", "scene": None, "error": "module " + type(e).__name__ + ": " +
                          (str(e).splitlines() or [""])[0][:200]}) + "\n")
    sys.exit(0)
_install()  # the module's own subclasses of Mobject that override a read
names = ONLY or [k for k, v in vars(module).items() if isinstance(v, type) and issubclass(v, M.Scene)
                 and "construct" in v.__dict__ and v.__module__ == module.__name__]
for name in names:
    cls = vars(module).get(name)
    if cls is None:
        out.write(json.dumps({"t": "playreads", "scene": name, "error": "no such scene"}) + "\n")
        continue
    try:
        rec = run_scene(cls, name)
    except BaseException:  # noqa: BLE001
        rec = {"t": "playreads", "scene": name, "error": "instrument " + traceback.format_exc()[-300:]}
    rec["got"] = {r: verdict(rec, r) for r in RULES} if "rules" in rec else "error"
    out.write(json.dumps(rec) + "\n")
    out.flush()
