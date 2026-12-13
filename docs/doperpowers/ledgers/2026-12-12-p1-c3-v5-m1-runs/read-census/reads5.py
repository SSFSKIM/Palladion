"""After pass 3 (V10, 2026-12-13): the two-clip test is over the object read (two animations of the play writing an
aspect read on any member of its family; pass 3 asked it of the member read only), in all three readings; a
mismatch kinded two-clip only by the family test is named so. DIAG=1 adds the UNKNOWN diagnostic: a log of every
write to every member (marked events, `.points` and rgba sets, ValueTracker sets, unmarked changes found at a read,
each with its context, the release callable writing, and the updater call it runs in), and for each UNKNOWN mismatch
the writes to the object's members since the previous item's end, whether its members still hold their last marked
event's state at the read, and which candidates equal the value to float rounding (1e-9). Pass 3 ran this file
without those two changes (sha256 f0dfa528006014ee).

Second pass (C3's asks of 2026-12-12), three readings of every read side by side:
- wide: per object, as the first run (the last value event on any member of the object read), rule 4 wide;
- per aspect, rule 4 wide: by the last value event of a writer that writes the aspect the getter reads (points, fill,
  stroke; an animation counts as a writer of the aspects it changes at any time in its play, decided at the play's end;
  an aspect nothing wrote yet is "constant so far");
- per aspect, rule 4 narrow: the same, with each rule-4 read cut by V5's narrow reading into lines a-f.
For each: the reads by row and class, the refused sets, the classes a refused read needs (a copies' blend apart), the
value check of every classified read against the release's own shown(k), shown(k-1), end of the previous item and
(for F and A reads) this item's state after its finishes and clean-ups, with the mismatches on admitted rows; sites.

Which version of an animated value each updater read gets, in the pinned release's full loop (V10's census for V5's
closed table of read versions, 2026-12-12). Run by drive.py (mode `reads`) under the pinned release's venv (Manim CE
0.20.1), on the owner's reference set at ~/.local/share/palladion-manim-ref/ (never copied into the repository), each
unit in the owner-set driver's sandbox.

    python -I reads.py WORK MEDIA MODULE OUT full [SCENE ...]

Every frame at 30 fps through the release's loop, the raster stubbed (steps3.py's `full` mode).

Value events, marked on every member of the written object's family (an animation's `mobject`), with the frame, the
scene item (play counter), the leaf's top-level index in its play, the leaf's identity and class:
- `construct`: an animation's constructor changed its first argument's family (fingerprints before and after);
- `begin`, `interpolate` (a leaf's own interpolate, not inside its begin or finish), `finish`, `clean_up`
  (`clean_up_from_scene`), for leaf animations (a group's calls reach its leaves);
- `updater`: an updater call changed a member of its own object's family (fingerprints before and after);
- `body`: found at a read, when the member's fingerprint differs from the one taken at its last event (a write the
  instrument does not mark, by the scene's body between plays or by anything else).
Fingerprint: the member's points, fill and stroke rgbas and stroke width, as bytes, hashed.

Reads: the outermost call, during an updater call, of a wrapped getter on a mobject (get_critical_point and so every
get_center/get_x/get_top/..., length_over_dim and so width and height, get_start, get_end, point_from_proportion,
get_fill_opacity, get_stroke_opacity, get_fill_color, get_stroke_color, get_color, get_fill_rgbas, get_stroke_rgbas,
get_all_points, get_value, get_angle, get_length, get_start_and_end, get_vertices). NOT SEEN: a read of `.points` or
another attribute directly, a getter not in that list, and a read of a value through numpy on an array taken earlier.
Each read is attributed to the call's phase (O a scene updater on a frame, C a copy's call, F a finish's resume, A the
after-loop call, B a body call, E a wait's entry, N a play's first frame, Z frame 0) and to the read object's last
event, and classified by V5's table (draft of 2026-12-12) and its refusal rules; one `reads` line per scene."""
import collections as C, importlib.util, inspect, json, os, pathlib, socket, subprocess, sys

WORK, MEDIA, MODULE, OUT, MODE = sys.argv[1:6]
WORK_DIRS = tuple({os.path.abspath(WORK) + os.sep, os.path.realpath(WORK) + os.sep})
DUMP = os.environ.get("DUMP") == "1"  # every check as a line (the self-check on read_versions.py's scenes)
ONLY = set(sys.argv[6:])
DIAG = os.environ.get("DIAG") == "1"  # the write log of the UNKNOWN diagnostic (V10, after pass 3)
REL = os.environ.get("REL") == "1"  # row 3 at O and C by the finish's relation to the read (V10, run 5)
PTSROW = os.environ.get("PTSROW") == "1"  # job 2's count, if ruled: points reads by the row their geometry is on
WATCH_EXTRA = int(os.environ.get("WATCH_EXTRA", "0"))  # run 6: pairs watched beyond WATCH_CAP when wanted
NOMATCH = {"Write", "GrowFromCenter", "GrowFromEdge", "ReplacementTransform", "MoveAlongPath"}
UNK_CAP = int(os.environ.get("UNK_CAP", "200"))  # UNKNOWN mismatches listed a scene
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

import numpy as np  # noqa: E402
import manim  # noqa: E402
from manim import config  # noqa: E402
assert manim.__version__ == "0.20.1"
from manim.animation.animation import Animation  # noqa: E402
from manim.renderer.cairo_renderer import CairoRenderer  # noqa: E402

out = open(OUT, "a")
MANIM_DIR = os.path.dirname(os.path.realpath(manim.__file__)) + os.sep
S = {}


def reset(name):
    S.clear()
    S.update(name=name, frame=0, item=-1, inplay=False, play_first=None, ev={}, aev={}, fp={}, pobj={}, live=False,
             adv_aspects={}, objs={}, checks=[], watch={}, snap_prev={}, snap_end={}, snap_fin={}, fin_item=None,
             anims={}, finished=set(), own_kind={}, adv_kind={}, own_changed={}, diffs=C.defaultdict(list),
             r4_scene=C.Counter(), mism={}, sites=C.defaultdict(list), play_site=None, top={}, topobj={}, adv=set(),
             call=None, depth=0, inphase=set(), ininterp=set(), counts=C.Counter(), pending=[], since_frame=[],
             since_frame_rr=[], reads=0, calls=0, refused=0, errors=C.Counter(), seq=0, na={}, dec={}, cur={},
             aset={}, fpa={}, alpha={}, p2={}, p2objs={}, rrs=[], needs=C.defaultdict(C.Counter),
             need1=C.defaultdict(C.Counter), needplays=C.defaultdict(dict), unc=C.Counter(), refused_n=C.Counter(),
             refsets=C.defaultdict(set), rowsets=C.defaultdict(set),
             lv=C.defaultdict(lambda: C.defaultdict(lambda: {"reads": 0, "rows": set(), "sets": C.Counter(),
                                                              "classes": C.Counter(), "plays": C.defaultdict(set),
                                                              "unc": 0, "two": 0})),
             refkey=C.defaultdict(C.Counter), refkeyplays=C.defaultdict(lambda: C.defaultdict(set)),
             two=C.defaultdict(C.Counter), fp_entry_all={}, unknown_mism=[], rany=set(),
             wlog=C.defaultdict(lambda: C.deque(maxlen=96)), wseq=0, prev_end_wseq=0, astack=[], famsig_end={},
             famsig_frame={}, famsig_prev={}, fp_fin={}, rel3_sites=[], snap_entry={}, lastupd={})


def wctx():
    """The diagnostic's context of a write: the updater call it runs in (phase), and the animation phase calls open."""
    parts = []
    if S.get("call") is not None:
        parts.append("updater call " + S["call"]["phase"])
        S["wcall"] = S["calls"]  # the call's number (an id could be reused)
    else:
        S["wcall"] = None
    parts += [f"{k} {c}#{t}" for k, c, t in S["astack"]]
    return " > ".join(parts) or "scene body"


def wlog(x, what, by=None, depth=2):
    """One write to member x, for the diagnostic: (seq, frame, item, what, context, the release callable writing)."""
    if "wseq" not in S:
        return
    S["wseq"] += 1
    if by is None:
        f = sys._getframe(depth)
        by = getattr(f.f_code, "co_qualname", f.f_code.co_name)
        g = f.f_back
        if g is not None:
            by = getattr(g.f_code, "co_qualname", g.f_code.co_name) + " > " + by
    ctx = wctx()
    S["wlog"][id(x)].append((S["wseq"], S["frame"], S["item"], what, ctx, by, S["wcall"]))


def famsig(x):
    try:
        return hash(tuple(id(m) for m in x.get_family()))
    except Exception:  # noqa: BLE001
        return None


def _h(a):
    """A value's hash; + 0.0 folds -0.0 into 0.0, which an interpolation between equal values can produce."""
    return hash((a + 0.0).tobytes()) if isinstance(a, np.ndarray) else None


def _cols(a, sl):
    return hash((a[:, sl] + 0.0).tobytes()) if isinstance(a, np.ndarray) and a.ndim == 2 else _h(a)


def fingerprint(x):
    """Per aspect, in the release's terms: (points, fill colour, stroke colour and width, opacity of fill and stroke)."""
    try:
        d = x.__dict__
        f, st = d.get("fill_rgbas"), d.get("stroke_rgbas")
        return (_h(d.get("points")), _cols(f, slice(0, 3)), (_cols(st, slice(0, 3)), d.get("stroke_width")),
                (_cols(f, slice(3, 4)), _cols(st, slice(3, 4))))
    except Exception:  # noqa: BLE001
        return None


ASPECTS = ("points", "fill", "stroke", "opacity")


def points_kind(a, b):
    """none, translation (one constant offset over all points, to float rounding) or other, between two point arrays."""
    if not (isinstance(a, np.ndarray) and isinstance(b, np.ndarray)) or a.shape != b.shape:
        return "other"
    if a.size == 0:
        return "none"
    d = b - a
    if not d.any():
        return "none"
    tol = 1e-9 * max(1.0, float(np.abs(a).max()), float(np.abs(b).max()))  # float rounding of a shift
    return "translation" if (np.abs(d - d[0]) <= tol).all() else "other"


def family_points(m):
    fam = m.get_family()
    return [x.__dict__.get("points") for x in fam]


def own_change(anim):
    """The animation's own change per aspect, from its starting copy and its target at begin: none, translation, other
    (points), changed (fill, stroke, opacity), or unknown (no target; a partial draw counts as `other` in points)."""
    st, tg = getattr(anim, "starting_mobject", None), getattr(anim, "target_copy", None)
    out_ = {}
    if isinstance(st, manim.Mobject) and isinstance(tg, manim.Mobject):
        fs, ft = st.get_family(), tg.get_family()
        if len(fs) != len(ft):
            return {a: "unknown" for a in ASPECTS}
        try:
            ps = [x.__dict__.get("points") for x in fs]
            pt = [x.__dict__.get("points") for x in ft]
            if all(isinstance(q, np.ndarray) for q in ps + pt) and all(q.shape == r.shape for q, r in zip(ps, pt)):
                out_["points"] = points_kind(np.concatenate(ps) if ps else np.zeros((0, 3)),
                                             np.concatenate(pt) if pt else np.zeros((0, 3)))
            else:
                out_["points"] = "other"
        except Exception:  # noqa: BLE001
            out_["points"] = "unknown"
        for i, a in enumerate(ASPECTS[1:], 1):
            same = all(fingerprint(x) is not None and fingerprint(y) is not None and fingerprint(x)[i] == fingerprint(y)[i]
                       for x, y in zip(fs, ft))
            out_[a] = "none" if same else "changed"
        return out_
    if isinstance(anim, manim.ShowPartial):
        return {"points": "other", "fill": "unknown", "stroke": "unknown", "opacity": "unknown"}
    return {a: "unknown" for a in ASPECTS}


def aspects_changed(before, after):
    if before is None or after is None:
        return {"unknown"}
    return {a for a, b, c in zip(ASPECTS, before, after) if b != c}


class HV(tuple):
    """A large array's compared form (shape, dtype, hash of bytes), carrying the array for the diagnostic's tolerance."""


def close(a, b, rtol=1e-9):
    """Equal to float rounding (the diagnostic): numbers, small and large arrays, nested tuples."""
    if isinstance(a, float) and isinstance(b, float):
        return abs(a - b) <= rtol * max(1.0, abs(a), abs(b))
    if isinstance(a, HV) and isinstance(b, HV):
        x, y = getattr(a, "arr", None), getattr(b, "arr", None)
        if x is None or y is None or x.shape != y.shape:
            return False
        sc = max(1.0, float(np.max(np.abs(x))) if x.size else 1.0)
        return bool(np.all(np.abs(x - y) <= rtol * sc))
    if isinstance(a, tuple) and isinstance(b, tuple) and len(a) == len(b):
        return all(close(x, y, rtol) for x, y in zip(a, b))
    return a == b


def norm(v):
    """A value as compared: exact float64, small arrays as tuples, large ones as (shape, hash of bytes)."""
    if isinstance(v, (bool, int, float, np.number)):
        return float(v)
    if isinstance(v, np.ndarray):
        if v.size > 12:
            h = HV((v.shape, v.dtype.str, hash(v.tobytes())))
            if (DIAG or REL) and v.dtype.kind == "f":
                h.arr = np.array(v, copy=True)
            return h
        return ("a", v.shape, tuple(v.ravel().tolist()))
    if hasattr(v, "to_rgba"):
        try:
            return ("c", tuple(float(c) for c in v.to_rgba()))
        except Exception:  # noqa: BLE001
            pass
    if isinstance(v, (list, tuple)):
        return tuple(norm(x) for x in v)
    if isinstance(v, (str, type(None))):
        return v
    return ("r", repr(v)[:80])


def short(v):
    r = repr(v)
    return r if len(r) <= 120 else r[:117] + "..."


def site(depth):
    """The innermost frame in the scene's own source above the read: (path relative to WORK, line)."""
    f = sys._getframe(depth)
    while f is not None:
        fn = f.f_code.co_filename
        if fn.startswith(WORK_DIRS) and not fn.endswith("reads5.py"):
            return f"{os.path.relpath(fn, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


WATCH_CAP = int(os.environ.get("WATCH_CAP", "200"))


def watch_key(x, name, args, kw):
    try:
        return (id(x), name, norm(args), norm(tuple(sorted(kw.items()))) if kw else None)
    except Exception:  # noqa: BLE001
        return None


def evaluate(entry):
    x, orig, args, kw = entry
    try:
        return norm(orig(x, *args, **kw))
    except Exception as ex:  # noqa: BLE001
        return ("raised", type(ex).__name__)


def snapshot():
    return {k: evaluate(v) for k, v in S["watch"].items()}


NAMED = {"1": "shown", "5": "shown", "2": "shown_before", "3": "left"}


ASP3 = ("points", "fill", "stroke")  # the aspects a read is classified by (fill and stroke carry their opacity)


def asp3(fp):
    return None if fp is None else {"points": fp[0], "fill": (fp[1], fp[3][0]), "stroke": (fp[2], fp[3][1])}


def changed3(b, a):
    if b is None or a is None:
        return set(ASP3)
    bb, aa = asp3(b), asp3(a)
    return {k for k in ASP3 if bb[k] != aa[k]}


def family(m):
    return m.get_family() if isinstance(m, manim.Mobject) else []


def raw3(x):
    d = x.__dict__
    return tuple(np.array(d[k], copy=True) if isinstance(d.get(k), np.ndarray) else d.get(k)
                 for k in ("points", "fill_rgbas", "stroke_rgbas", "stroke_width"))


def _moved(a, b):
    if not (isinstance(a, np.ndarray) and isinstance(b, np.ndarray)):
        return a is not b and not (a is None and b is None) and np.any(np.asarray(a) != np.asarray(b))
    if a.shape != b.shape:
        return True
    if a.size == 0:
        return False
    tol = 1e-9 * max(1.0, float(np.abs(a).max()), float(np.abs(b).max()))
    return bool((np.abs(a - b) > tol).any())


def changed3_tol(rb, ra):
    """The aspects an animation's call changed beyond float rounding (a scale by 1, a path between equal ends): the
    test for an animation's play-long aspects, so that a FadeOut with no shift is no writer of points."""
    out_ = set()
    if _moved(rb[0], ra[0]):
        out_.add("points")
    if _moved(rb[1], ra[1]):
        out_.add("fill")
    if _moved(rb[2], ra[2]) or _moved(rb[3], ra[3]):
        out_.add("stroke")
    return out_


def classes(a):
    """(the leaf's class, the top-level group's class or None) as the release names them."""
    if a is None:
        return None, None
    top = S["topobj"].get(id(a))
    return type(a).__name__, (type(top).__name__ if top is not None and top is not a else None)


def new_rec(kind, a):
    S["seq"] += 1
    lc, gc = classes(a)
    return (kind, S["frame"], S["item"], S["top"].get(id(a), -1), id(a), lc, bool(getattr(a, "remover", False)),
            S["seq"], gc)


def mark(kind, a, members, changed=None, fps=None):
    """A value event on members. The wide (per object) record as the first run keeps it; per aspect: an animation's
    event joins the current play's events of that animation on each member (its aspects decided at the play's end),
    a constructor's joins the members' last non-animation writes of the aspects it changed."""
    rec = new_rec(kind, a)
    for i, x in enumerate(members):
        oid = id(x)
        fp = fps[i] if fps is not None else fingerprint(x)
        if DIAG:
            wlog(x, f"event {kind}" + ("" if S["fp"].get(oid) is None or S["fp"][oid] != fp else " (no change)"),
                 by=(type(a).__name__ + f"#{S['top'].get(id(a), -1)}") if a is not None else "-")
        S["ev"][oid] = rec
        S["fp"][oid] = fp
        if REL and kind == "finish":
            S["fp_fin"][oid] = (rec[7], fp, rec[2], raw3(x))
        S["objs"][oid] = x
        if a is not None:
            S["aev"][oid] = rec
            if kind == "construct":
                for asp in (changed or {}).get(oid, ()):
                    S["na"][(oid, asp)] = rec
            else:
                S["cur"].setdefault(oid, {})[id(a)] = rec
                if changed and oid in changed:
                    S["aset"].setdefault((id(a), oid), set()).update(changed[oid])
            S["fpa"][oid] = fp
    if a is not None:
        S["anims"][id(a)] = a
    if kind == "begin":  # reads since the last frame write of an object this begin starts are reads before its begin
        ids = {id(x) for x in members}
        for r in S["since_frame"]:
            if r["oid"] in ids and not r.get("before_begin"):
                r["before_begin"] = True
                S["counts"][("5b tag", r["phase"], r["row"])] += 1
        for rr in S["since_frame_rr"]:
            if ids & rr["oids"]:
                rr["before_begin"] = True


# ---- animation events (leaves only: a group's calls reach its leaves)
def is_leaf(a):
    return not (isinstance(a, manim.AnimationGroup) and getattr(a, "animations", None))


_init = Animation.__init__


def anim_init(self, *args, **kw):
    m = args[0] if args and isinstance(args[0], manim.Mobject) else kw.get("mobject")
    fam = family(m)
    before = [fingerprint(x) for x in fam]
    _init(self, *args, **kw)
    if fam and is_leaf(self):
        after = [fingerprint(x) for x in fam]
        ch = [x for x, b, a in zip(fam, before, after) if a != b]
        if ch:
            mark("construct", self, ch, {id(x): changed3(b, a) for x, b, a in zip(fam, before, after) if a != b})


Animation.__init__ = anim_init


PHASES = (("begin", "begin"), ("finish", "finish"), ("clean_up_from_scene", "clean_up"))


def wrap_phase(cls, name, kind):
    """The outermost of a leaf's phase call (the base's or a subclass override) sets the context its interpolate calls
    mark under. A clean-up marks the members it changed; a begin adds what it changed outside its interpolate (an
    alignment) to the animation's aspects."""
    orig = vars(cls)[name]

    def w(self, *a, **k):
        key = (id(self), name)
        if not is_leaf(self) or key in S["inphase"]:
            return orig(self, *a, **k)
        S["inphase"].add(key)
        prev = S.get("ctx")
        S["ctx"] = kind
        if DIAG:
            S["astack"].append((kind, type(self).__name__, S["top"].get(id(self), -1)))
        fam = family(getattr(self, "mobject", None)) if kind in ("clean_up", "begin") else []
        before = [fingerprint(x) for x in fam]
        raws = [raw3(x) for x in fam]
        if kind == "finish":
            S["finished"].add(id(self))
        try:
            return orig(self, *a, **k)
        finally:
            S["ctx"] = prev
            S["inphase"].discard(key)
            if DIAG and S["astack"]:
                S["astack"].pop()
            after = [fingerprint(x) for x in fam]
            changed = {}
            for x, b, a_, rb in zip(fam, before, after, raws):
                if a_ != b:
                    c_ = changed3_tol(rb, raw3(x))
                    if c_:
                        changed[id(x)] = c_
            if kind == "clean_up":
                ch = [x for x, b, a_ in zip(fam, before, after) if a_ != b]
                if ch:
                    mark(kind, self, ch, changed)
            if kind == "begin":
                for oid, asps in changed.items():
                    S["aset"].setdefault((id(self), oid), set()).update(asps)
                try:
                    S["own_kind"][id(self)] = own_change(self)
                    S["anims"][id(self)] = self
                except Exception as ex:  # noqa: BLE001
                    S["errors"]["own_change " + type(ex).__name__] += 1
    setattr(cls, name, w)


for _cls in [Animation] + [c for c in vars(manim).values()
                           if isinstance(c, type) and issubclass(c, Animation) and c is not Animation]:
    for _n, _k in PHASES:
        if _n in vars(_cls):
            wrap_phase(_cls, _n, _k)


def marked_interpolate(orig):
    """A leaf's outermost interpolate marks its event at once: `interpolate` on a frame, or `begin`/`finish`/`clean_up`
    when it runs inside that phase; the aspects it changed (fingerprints before and after) join the animation's."""
    def w(self, alpha):
        if not is_leaf(self) or S.get("marking") or id(self) in S["ininterp"]:
            return orig(self, alpha)
        fam = family(getattr(self, "mobject", None))
        before = [fingerprint(x) for x in fam]
        known = [S["aset"].get((id(self), id(x)), ()) for x in fam]
        raws = [None if len(k) == 3 else raw3(x) for x, k in zip(fam, known)]
        S["ininterp"].add(id(self))
        if DIAG:
            S["astack"].append(("interpolate", type(self).__name__, S["top"].get(id(self), -1)))
        try:
            r = orig(self, alpha)
        finally:
            S["ininterp"].discard(id(self))
            if DIAG and S["astack"]:
                S["astack"].pop()
        S["marking"] = True
        try:
            after = [fingerprint(x) for x in fam]
            changed = {}
            for x, b, a_, rb in zip(fam, before, after, raws):
                if a_ != b and rb is not None:
                    c_ = changed3_tol(rb, raw3(x))
                    if c_:
                        changed[id(x)] = c_
            mark(S.get("ctx") or "interpolate", self, fam, changed, after)
            S["alpha"][id(self)] = alpha
        finally:
            S["marking"] = False
        return r
    return w


Animation.interpolate = marked_interpolate(Animation.interpolate)
for _cls in [c for c in vars(manim).values() if isinstance(c, type) and issubclass(c, Animation) and c is not Animation]:
    if "interpolate" in vars(_cls):
        _cls.interpolate = marked_interpolate(vars(_cls)["interpolate"])


# ---- the call: phase and role, the copy calls that advance an animation's copies
PLACES = ("update_to_time", "begin", "compile_animation_data", "finish", "clean_up_from_scene", "play_internal")
BODY = ("resume_updating", "add_updater")


def where(_):
    place = body = None
    anim = fin = None
    f = sys._getframe(2)
    while f is not None:
        if f.f_code.co_filename.startswith(MANIM_DIR):
            name = f.f_code.co_name
            if anim is None and name == "update_mobjects" and isinstance(f.f_locals.get("self"), Animation):
                anim = f.f_locals["self"]
            if place is None and name in PLACES:
                place = name
            if fin is None and name == "finish" and isinstance(f.f_locals.get("self"), Animation):
                fin = f.f_locals["self"]
            if body is None and name in BODY:
                body = name
        f = f.f_back
    return place or body or "other", anim, fin


def phase_of(place, anim):
    if anim is not None:
        return "C"
    if place == "update_to_time":
        if S["frame"] == 0:
            return "Z"
        return "N" if S["frame"] == S["play_first"] else "O"
    return {"finish": "F", "play_internal": "A", "compile_animation_data": "E", "resume_updating": "B",
            "add_updater": "B", "begin": "begin", "clean_up_from_scene": "clean_up"}.get(place, "other")


def aspect_write(oid, asps, rec, call):
    """An updater (or unmarked) write of aspects of a member: the per-aspect last non-animation write, and rule 2's
    flag on this frame's earlier per-aspect reads of it."""
    for asp in asps:
        S["na"][(oid, asp)] = rec
        for rr in S["p2"].get((oid, asp), ()):
            if (oid, asp) not in rr["ow"]:
                rr["ow"][(oid, asp)] = "own earlier read" if call is not None and rr["callid"] == id(call) else "another call"


def traced(fam, invoke, timed=False):
    """One updater call: its phase, the reads it makes, the members of its own family it changes (an `updater` event),
    and a write it makes outside that family to an object read earlier this frame (rule 2)."""
    place, anim, fin = where(None)
    ph = phase_of(place, anim)
    before = [fingerprint(x) for x in fam]
    raw = [x.__dict__.get("points") for x in fam] if anim is not None else None
    raw = [q.copy() if isinstance(q, np.ndarray) else q for q in raw] if raw is not None else None
    S["call"] = call = {"phase": ph, "anim": anim, "own": {id(x) for x in fam}, "timed": timed, "own_rule6": False,
                        "top": S["top"].get(id(anim if anim is not None else fin), -1), "seen": set(), "seen2": set(),
                        "rmap": {}}
    S["calls"] += 1
    try:
        invoke()
    finally:
        S["call"] = None
    after = [fingerprint(x) for x in fam]
    ch = [x for x, b, a in zip(fam, before, after) if a != b]
    if ch and anim is not None:
        S["adv"].add(id(anim))  # this animation's copies are advanced by updaters (a call changed a copy)
        S["live"] = True
        asp = S["adv_aspects"].setdefault(id(anim), set())
        kinds = S["adv_kind"].setdefault(id(anim), set())
        for x, q, b, a in zip(fam, raw, before, after):
            if a != b:
                asp |= aspects_changed(b, a)
                if b is not None and a is not None and a[0] != b[0]:
                    kinds.add(points_kind(q, x.__dict__.get("points")))
    if ch and anim is None:
        for x, b, a in zip(fam, before, after):
            if a != b:
                S["own_changed"].setdefault((S["frame"], id(x)), set()).update(aspects_changed(b, a))
    for rr in call.get("rrs", ()):
        rr["stateful"] = bool(call["timed"] or call["own_rule6"])
    # per aspect: the call's own family, and members read earlier this frame outside it
    if ch or S["p2objs"]:
        urec = new_rec("updater", None)
        for x, b, a in zip(fam, before, after):
            if a != b:
                aspect_write(id(x), changed3(b, a), urec, call)
                S["fpa"][id(x)] = a
                if REL:
                    S["lastupd"][id(x)] = (S["calls"], type(fam[0]).__name__ if fam else "scene")
        own = call["own"]
        for oid, obj in S["p2objs"].items():
            if oid in own or oid not in S["fpa"]:
                continue
            fp = fingerprint(obj)
            if fp != S["fpa"][oid]:
                aspect_write(oid, changed3(S["fpa"][oid], fp), urec, call)
                S["fpa"][oid] = fp
    # wide (per object), as the first run: rule 2 on this frame's earlier row-1 reads of what the call overwrote
    chid = {id(x) for x in ch}
    for oid, (obj, readers) in S["pobj"].items():
        if oid not in chid and readers and fingerprint(obj) != S["fp"].get(oid):
            ch.append(obj)
            chid.add(oid)
    if ch:
        for r in S["pending"]:
            if r["oid"] in chid and r["row"] == "1" and not r.get("rule2"):  # the writer's own earlier read too
                r["rule2"] = True
                sub = "own earlier read" if r["call"] is call else "another call"
                r["rule2sub"] = sub
                S["refused"] += 1  # the read keeps its row count; rule 2 refuses it on top
                S["counts"][("rule 2", r["phase"])] += 1
                S["counts"][("rule 2 sub", "wide", sub)] += 1
                hw = r.get("how", ("?", "?", "?", "?"))
                S["counts"][("rule 2 sub how", "wide", sub, hw[0], hw[1], hw[2])] += 1
                refused_read("wide", hw, r.get("lv", 4), [("rule 2", r["ecls"], "event")], r.get("item"),
                             r.get("aspect", "?"), bucket=r.get("bucket", ("K", "?")), site_=r.get("site_"))
                S["counts"][("bucket", "wide", r.get("bucket", ("K", "?"))[0], r.get("bucket", ("K", "?"))[1],
                             "refused (rule 2 found later)")] += 1
                S["counts"][("rule 2 overrides row", r["row"])] += 1
                S["refused_n"]["wide"] += 1
                S["refsets"]["wide"].add("rule 2")
                need(None, "wide", [(r["ecls"], "event")], r.get("item"))
        mark("updater", None, ch)


def update(self, dt=0, recursive=True):
    if not self.updating_suspended:
        for updater in self.updaters:
            timed = "dt" in inspect.signature(updater).parameters
            if S.get("call") is None:
                traced(self.get_family(), (lambda: updater(self, dt)) if timed else (lambda: updater(self)), timed)
            elif timed:
                updater(self, dt)
            else:
                updater(self)
    if recursive:
        for submob in self.submobjects:
            submob.update(dt, recursive=recursive)
    return self


def update_self(self, dt):
    """The scene's own updaters (Scene.add_updater), last on each frame: traced like a mobject's, with no own family."""
    for func in self.updaters:
        if S.get("call") is None:
            traced([], lambda: func(dt), True)
        else:
            func(dt)


manim.Scene.update_self = update_self
manim.Mobject.update = update


# ---- how a read was made (pass 3)
PLACEMENT = ("move_to", "next_to", "align_to", "set_x", "set_y", "set_z", "set_coord", "to_edge", "to_corner",
             "center")  # the placement methods whose own-receiver reads cancel out of their result (no `shift`)
LEVELS = {1: "inside `become` on its receiver or its family", 2: "inside a placement method on its receiver",
          3: "inside `set_value` of a DecimalNumber, Integer or Variable on its receiver",
          4: "inside another method of the release", 5: "direct"}
BOUNDARY = {traced.__code__}  # the updater call's frame: a read's stack is walked up to it, not past it


def how_made(x, f):
    """(how, method, own/other, the release's updater function or "-") for a read whose getter was called from frame
    f: direct when f is the author's; else the outermost callable of the release entered from the last author frame,
    or, with no author frame inside the updater call, from the release's own updater function (always_redraw's)."""
    manim_frames = []
    author = None
    while f is not None:
        co = f.f_code
        if co in BOUNDARY:
            break
        fn = co.co_filename
        if fn.startswith(WORK_DIRS) and not fn.endswith("reads5.py"):
            author = f
            break
        if fn.startswith(MANIM_DIR):
            manim_frames.append(f)
        f = f.f_back
    if author is not None:
        if not manim_frames or is_getter(manim_frames[-1].f_code.co_name):
            return ("direct", "-", "-", "-")  # a getter the author called (get_x reaching the wrapped get_coord)
        mf, entry = manim_frames[-1], "-"
    else:
        if not manim_frames:
            return ("other", "-", "-", "-")
        entry = manim_frames[-1].f_code.co_qualname
        if len(manim_frames) == 1 or is_getter(manim_frames[-2].f_code.co_name):
            return ("release updater", "(a getter)", "-", entry)
        mf = manim_frames[-2]
    recv = mf.f_locals.get("self")
    if recv is None:
        rel = "no receiver"
    elif recv is x:
        rel = "own (receiver)"
    else:
        try:
            rel = "own (family)" if isinstance(recv, manim.Mobject) and any(y is x for y in recv.get_family()) \
                else "other"
        except Exception:  # noqa: BLE001  (a receiver still in its constructor)
            rel = "other (receiver under construction)"
    meth = mf.f_code.co_qualname
    if meth.endswith((".set_value", ".increment_value")) and recv is not None:
        meth += " on " + type(recv).__name__ + (" [number]" if isinstance(recv, manim.DecimalNumber) else
                                                " [tracker]" if isinstance(recv, manim.ValueTracker) else "")
    return ("through a method" if author is not None else "release updater", meth, rel, entry)


def is_getter(name):
    return name.startswith("get_") or name in ("length_over_dim", "point_from_proportion")


def level_of(hw):
    how, meth, rel, entry = hw
    if how == "direct":
        return 5
    own = rel.startswith("own")
    name = meth.split(" on ")[0].rsplit(".", 1)[-1]
    if own and name == "become":
        return 1
    if own and rel == "own (receiver)" and name in PLACEMENT:
        return 2
    if own and rel == "own (receiver)" and name == "set_value" and ("[number]" in meth or "Variable" in meth):
        return 3
    return 4


POINT_READS = {"points", "get_start", "get_end", "get_start_and_end", "point_from_proportion", "get_anchors",
               "get_all_points", "get_vertices", "get_nth_curve_points", "get_arc_length"}
COLOUR_READS = {"get_color", "get_fill_color", "get_stroke_color", "get_fill_rgbas", "get_stroke_rgbas"}
BOX_GETTERS = {"get_critical_point", "get_coord", "get_points_defining_boundary", "length_over_dim",
               "get_boundary_point", "get_center"}
PAINT_WRITES = ("set_color", "set_fill", "set_stroke", "set_opacity", "set_style")
INCREMENTAL = ("shift", "rotate", "scale", "stretch", "flip", "apply_matrix", "set_width", "set_height",
               "set_depth", "scale_to_fit_width", "scale_to_fit_height", "scale_to_fit_depth", "stretch_to_fit_width",
               "stretch_to_fit_height", "stretch_to_fit_depth", "match_width", "match_height", "match_depth",
               "rescale_to_fit", "rotate_about_origin")
POPULATION = ("become (always_redraw)", "a read of points", "a colour read", "a number's set_value")


def paints(x):
    """A painted handle (V5's sdk-reads table): not a Group or VGroup, whose colour is its constant style record."""
    return not isinstance(x, (manim.Group, manim.VGroup))


def bucket_of(hw, name, x):
    """V5's sdk-reads table (f6bc7c961) as C3 cut it: N, the SDK never makes the read; R, the SDK refuses it today;
    K, kept. Returns (bucket, why)."""
    how, meth, rel, entry = hw
    inside = how not in ("direct", "static")
    mname = meth.split(" on ")[0].rsplit(".", 1)[-1] if inside else ""
    if (inside and mname == "become") or "always_redraw" in entry:
        return "N", "become (always_redraw)"
    if inside and rel == "own (receiver)" and mname in PAINT_WRITES:
        return "N", "a paint write on its receiver"
    if inside and mname == "set_value" and "[tracker]" in meth:
        return "N", "ValueTracker.set_value"
    if inside and mname in ("set_value", "increment_value") and "[number]" in meth:
        return "R", "a number's set_value"
    if name == "points":
        if not inside:
            return "R", "a read of points"
        if mname in PLACEMENT:  # the release's placement ends in a shift; the SDK's twin writes absolutely (C3)
            return "N", "points inside a placement method (the release's implementation)"
        if mname in INCREMENTAL:
            return "K", "points inside an incremental method (the method's own working value)"
        return "K", "points inside " + mname + " (another method)"
    if name in POINT_READS:
        return "R", "a read of points"
    if name in COLOUR_READS and paints(x) and (not inside or mname in ("match_color", "match_style")):
        return "R", "a colour read"
    if name in BOX_GETTERS and (not inside or mname in PLACEMENT):
        return "K", "a box getter"
    if name == "get_value":
        return "K", "get_value"
    if name in ("get_fill_opacity", "get_stroke_opacity", "get_stroke_width"):
        return "K", "an opacity or width getter"
    if name in ("get_angle", "get_length"):
        return "K", "get_angle or get_length"
    return "K", f"unplaced: {name} via {mname or 'a direct call'}"


def refused_read(reading, hw, lv, rows_labels, item, aspect, twoclip=False, bucket=("K", "?"), site_=None):
    """One refused read under a reading: its exclusion level and bucket, its rows, the classes it needs, its key."""
    d = S["lv"][reading][f"{lv}|{bucket[0]}"]
    if site_ is not None:
        for row_ in {r for r, _lb, _k in rows_labels}:
            sk = f"{reading}: {row_} [{bucket[0]}]"
            if len(S["sites"][sk]) < 3 and site_["reader"] not in [z["reader"] for z in S["sites"][sk]]:
                S["sites"][sk].append(site_)
    d["reads"] += 1
    rows = sorted({r for r, _lb, _k in rows_labels})
    d["rows"].update(rows)
    labels = [(lb, k) for _r, lb, k in rows_labels]
    if any(lb is None for lb, _k in labels):
        d["unc"] += 1
    else:
        names = sorted({label_of(lb, k) for lb, k in labels})
        d["sets"][" + ".join(names)] += 1
        for nm in names:
            d["classes"][nm] += 1
            d["plays"][nm].add(item)
    key = (hw[0], hw[1], hw[2], aspect, ", ".join(rows), hw[3], site_["getter"] if site_ else "?", bucket[0], bucket[1])
    S["refkey"][reading][key] += 1
    S["refkeyplays"][reading][key].add(item)


# ---- reads: the wide (per object) classification, as the first run
def classify(call, x):
    oid = id(x)
    e = S["ev"].get(oid)
    if e is None:
        return "static", None
    a = S["aev"].get(oid)
    if a is not None and a[4] in S["adv"] and a[2] == S["item"]:
        return "rule 4", a  # this item's animation of the object has copies an updater advances (the wide line)
    kind, fr, it, top, aid, cls, remover = e[:7]
    if fingerprint(x) != S["fp"].get(oid):
        if not S["inplay"]:
            return "7", e  # a body write (outside a play every unmarked write is the body's)
        S["counts"][("rule 6 via", "own call in progress" if oid in call["own"] else "outside the writer's family",
                     call["phase"])] += 1
        mark("updater", None, [x])
        return "rule 6 (updater-written, working value)", S["ev"][oid]
    if kind == "body":
        return "7", e
    if kind == "updater":
        return "rule 6 (updater-written, working value)", e  # never a table read (C3, V5)
    return rowof(e, False, S["frame"], S["item"]), e


def rowof(e, adv, frame, item):
    """The table's row for a value event (an animation's, or a non-animation write)."""
    kind, fr, it, top, aid, cls, remover = e[:7]
    if kind == "updater":
        return "rule 6 (updater-written, working value)"
    if kind == "body":
        return "7"
    if kind == "construct":
        return "6"
    if adv and it == item:
        return "rule 4"
    if kind == "clean_up":
        return "4"
    if kind == "finish":
        return "rule 3" if remover else "3"
    if kind == "begin":
        return "5"
    if kind == "interpolate":
        if fr == frame:
            return "1"
        if fr == frame - 1:
            return "2"
        return "interpolate older than k-1"
    return "other"


def relation(call, e):
    if e is None:
        return "-"
    kind, fr, it, top, aid, cls, remover = e[:7]
    if kind in ("updater",):
        return "updater"
    if kind == "body":
        return "body"
    if it != S["item"] or not S["inplay"]:
        return "ended" if it < S["item"] or not S["inplay"] else "?"
    if call["top"] < 0:
        return "scene"
    return "own" if top == call["top"] else ("earlier" if top < call["top"] else "later")


REFUSED = {"4", "6", "rule 2", "rule 3", "rule 4", "interpolate older than k-1", "other",
           "rule 4 narrow d", "rule 4 narrow e"}
RANK = {"7": 1, "2": 2, "5": 3, "3": 4, "1": 5}
POINT_GETTERS = {"get_critical_point", "get_coord", "get_points_defining_boundary", "length_over_dim", "get_start",
                 "get_end", "point_from_proportion", "get_all_points", "get_start_and_end", "get_boundary_point",
                 "get_center", "get_anchors", "get_arc_length", "get_nth_curve_points", "get_angle", "get_length",
                 "get_vertices", "points", "get_value"}
READ3 = {"get_fill_opacity": {"fill"}, "get_fill_color": {"fill"}, "get_fill_rgbas": {"fill"},
         "get_stroke_opacity": {"stroke"}, "get_stroke_color": {"stroke"}, "get_stroke_rgbas": {"stroke"},
         "get_stroke_width": {"stroke"}}
READ4 = {"get_value": {"points"}, "get_fill_opacity": {"opacity"}, "get_stroke_opacity": {"opacity"},
         "get_fill_color": {"fill"}, "get_stroke_color": {"stroke"}, "get_fill_rgbas": {"fill", "opacity"},
         "get_stroke_rgbas": {"stroke", "opacity"}, "get_stroke_width": {"stroke"}}


def read_aspects3(x, name):
    if name in POINT_GETTERS:
        return {"points"}
    if name == "get_color":
        return {"fill"} if isinstance(x, manim.VMobject) else None
    return READ3.get(name)


def read_aspects4(x, name):
    """The narrow line's aspects: opacity apart from the colours (C3's item 3)."""
    if name in POINT_GETTERS:
        return {"points"}
    if name == "get_color":
        return {"fill"} if isinstance(x, manim.VMobject) else None
    return READ4.get(name)


def label(e, kind):
    """The class a refused read needs: the leaf's, with its group's beside it; a copies' blend apart."""
    if e is None or e[5] is None:
        return None
    return e[5] + (f" (in {e[8]})" if len(e) > 8 and e[8] else "") + (" as a copies' blend" if kind == "blend" else "")


def need(_, reading, labels, item):
    """Counts one refused read's needs for a reading: the classes whose value it needs (None: none would serve it)."""
    if any(lb is None for lb, _k in labels):
        S["unc"][reading] += 1
        return
    names = sorted({label_of(lb, k) for lb, k in labels})
    S["needs"][reading][" + ".join(names)] += 1
    for nm in names:
        S["need1"][reading][nm] += 1
        S["needplays"][reading].setdefault(nm, set()).add(item)


def label_of(lb, kind):
    return lb + (" as a copies' blend" if kind == "blend" and not lb.endswith("blend") else "")


def lab(e):
    if e is None or e[5] is None:
        return None
    return e[5] + (f" (in {e[8]})" if len(e) > 8 and e[8] else "")


def worst(call, members, collect=None):
    """The read object's family: the member whose version is worst (a refused row first, then 7, 2, 5, 3, 1); with
    `collect`, every refused member's (class, kind) is appended."""
    best = ("static", None, None)
    found = None
    for m in members:
        row, e = classify(call, m)
        if row == "static":
            continue
        if row in REFUSED:
            if collect is not None:
                collect.append((lab(e), "blend" if row == "rule 4" else "event"))
            if found is None:
                found = (row, e, m)
            if collect is None:
                return found
            continue
        if best[0] == "static" or RANK.get(row, 9) < RANK.get(best[0], 9):
            best = (row, e, m)
    return found or best


def counterpart(anim, attr, x):
    """x's member in one of the animation's copies (same index in the families), or None."""
    cp = getattr(anim, attr, None)
    mob = getattr(anim, "mobject", None)
    if not isinstance(cp, manim.Mobject) or not isinstance(mob, manim.Mobject):
        return None
    fm, fc = mob.get_family(), cp.get_family()
    if len(fm) != len(fc):
        return None
    for i, y in enumerate(fm):
        if y is x:
            return fc[i]
    return None


def numeric(v):
    try:
        if hasattr(v, "to_rgba"):
            return np.asarray(v.to_rgba(), float)
        return np.asarray(v, float)
    except Exception:  # noqa: BLE001
        return None


def narrow_fields(x, aid, name, args, kw, value, orig):
    """V5's narrow reading of a read that may be rule 4 under animation aid: what is known at the read."""
    anim = S["anims"].get(aid)
    f = {"aid": aid, "position": "at or after finish" if aid in S["finished"] else "interior",
         "suspend": str(getattr(anim, "suspend_mobject_updating", "?")), "asp_read": read_aspects4(x, name),
         "asp_copies": set(S["adv_aspects"].get(aid, set())), "kinds": set(S["adv_kind"].get(aid, set())),
         "own": dict(S["own_kind"].get(aid, {}))}
    v = norm(value)
    vals = {}
    for attr in ("starting_mobject", "target_copy"):
        y = counterpart(anim, attr, x) if anim is not None else None
        try:
            vals[attr] = None if y is None else orig(y, *args, **kw)
        except Exception:  # noqa: BLE001
            vals[attr] = None
    f["eq_start"] = None if vals["starting_mobject"] is None else norm(vals["starting_mobject"]) == v
    f["eq_target"] = None if vals["target_copy"] is None else norm(vals["target_copy"]) == v
    f["diff"] = None
    if vals["target_copy"] is not None:
        r_, t_ = numeric(value), numeric(vals["target_copy"])
        if r_ is not None and t_ is not None and r_.shape == t_.shape and r_.size:
            f["diff"] = float(np.abs(r_ - t_).max())
    return f


def own_line(f):
    """P's own change in the aspects R reads, against the copies' updaters' kind: none, same, other, unknown."""
    res = set()
    for a in f["asp_read"]:
        k = f["own"].get(a, "unknown")
        if k == "none":
            res.add("none")
        elif a == "points" and k == "translation":
            res.add("same" if f["kinds"] and f["kinds"] <= {"translation", "none"} else "other")
        elif k == "other":
            res.add("other")
        else:
            res.add("unknown")  # a colour or opacity both change, or no target: the kind is not decided
    for w in ("other", "unknown", "same"):
        if w in res:
            return w
    return "none"


def narrow_line(f, eq_shown, stateful, own_upd):
    changed = None if f["asp_read"] is None or "unknown" in f["asp_copies"] else bool(f["asp_read"] & f["asp_copies"])
    own = own_line(f) if f["asp_read"] else "unknown"
    both = f["eq_start"] is True and f["eq_target"] is not False
    if f["suspend"] == "False":
        line = "c"
    elif f["position"] == "at or after finish":
        line = "a"
    elif changed is None:
        line = "f"
    elif not changed:
        line = "a"
    elif own == "other":
        line = "e"
    elif own in ("none", "same"):
        if f["eq_start"] is None:
            line = "f"  # the copies' values are not to hand
        elif both:
            line = "a"
        else:
            line = "d" if stateful else "b"
    else:
        line = "f"
    asp = "+".join(sorted(f["asp_read"])) if f["asp_read"] else "unknown"
    extra = ("own updater changed it this frame" if f["asp_read"] and own_upd & f["asp_read"] else "not") \
        if line == "c" else ""
    key = ("rule 4 narrow", line, f["position"], "suspend " + f["suspend"], "reads " + asp,
           "copies changed it" if changed else ("not" if changed is False else "unknown"), "own " + own,
           f"eq target {f['eq_target']}, start {f['eq_start']}, shown {eq_shown}",
           "stateful" if stateful else "not stateful", extra)
    return line, asp, own, key


def named_state(row, phase, before_begin):
    if row == "7":
        return "shown" if phase == "N" else "capture"
    if row in REFUSED or row.startswith("rule 6") or row.startswith("rule 4") or row == "constant so far":
        return None
    if before_begin:
        return "left"  # 5b: read before the begin that starts its object
    return NAMED.get(row)


def status_of(row, phase, before_begin, rule2, cand, value):
    st = None if rule2 else named_state(row, phase, before_begin)
    if rule2:
        return st, "refused (rule 2)"
    if st is None:
        return st, ("constant so far" if row == "constant so far" else
                    "served by the rule-4 lift (line a, b)" if row in ("rule 4 narrow a", "rule 4 narrow b")
                    else "not checked (refused, apart, or rule 6)")
    if st == "capture":
        return st, "no candidate (capture)"
    cn = {"shown": "shown", "shown_before": "shown_before", "left": "fin" if phase in ("F", "A") else "end_prev"}[st]
    if cand[cn] is None:
        return st, "no candidate"
    return st, ("match" if cand[cn] == value else "mismatch")


def mismatch(reading, c, row, st):
    lst = S["mism"].setdefault(reading, [])
    if len(lst) < 40:
        cand = c["cand"]
        lst.append({"frame": c["frame"], "phase": c["phase"], "reader": c["site"], "object": c["cls_obj"],
                    "getter": c["name"], "class": c["acls"], "row": row, "state": st, "value": short(c["value"]),
                    **{n: short(v) for n, v in cand.items()}})


def resolve(c, shown):
    """A read's check once frame k's shown values exist (None past the scene's last frame): the candidates, and the
    wide reading's status; the per-aspect readings' statuses follow when their rows are final."""
    k = c["wkey"]
    c["cand"] = cand = {"shown": None if shown is None else shown.get(k), "shown_before": c["sb"], "end_prev": c["end"],
                        "fin": c.get("fin")}
    c["eq"] = sorted(n for n, v in cand.items() if v is not None and v == c["value"])
    r = c["r"]
    row, ph = r["row"], r["phase"]
    st, status = status_of(row, ph, r.get("before_begin"), r.get("rule2"), cand, c["value"])
    if status == "mismatch":
        mismatch("wide", c, row, st)
    S["counts"][("check", "wide", row, ph, c["acls"], st or "-", status)] += 1
    if row == "interpolate older than k-1":
        agree = cand["shown"] == c["value"] and cand["shown_before"] == c["value"]
        S["counts"][("older", "wide", "member's interval ended" if c.get("ended") else "not ended",
                     "every candidate agrees" if agree else "candidates differ")] += 1
    if DUMP:
        out.write(json.dumps({"t": "check", "scene": S["name"], "frame": c["frame"], "phase": ph, "row": row,
                              "before_begin": bool(r.get("before_begin")), "obj": c["oname"], "getter": c["name"],
                              "args": short(c["args"]), "value": short(c["value"]),
                              **{n: short(v) for n, v in cand.items()}, "eq": c["eq"], "status": status}) + "\n")


def flush_checks(shown, frame):
    keep = []
    for c in S["checks"]:
        if c["frame"] == frame:
            resolve(c, shown)
        else:
            keep.append(c)
    S["checks"] = keep


# ---- the per-aspect readings
def aspect_snapshot(x, ra):
    """At a read: per member of x with any per-aspect state, the last non-animation write and the last decided
    animation event of each aspect read, and this play's animation events on it (their aspects decided at its end)."""
    snap = []
    for m in x.get_family():
        oid = id(m)
        if oid not in S["fpa"]:
            if oid not in S["cur"]:
                continue
        else:
            fp = fingerprint(m)
            if fp != S["fpa"][oid]:  # an unmarked write: the body's outside a play, an updater call's inside one
                rec = new_rec("updater" if S["inplay"] else "body", None)
                if DIAG:
                    wlog(m, "unmarked change found at a read", by="-")
                for asp in changed3(S["fpa"][oid], fp):
                    S["na"][(oid, asp)] = rec
                S["fpa"][oid] = fp
        nas = {a: S["na"].get((oid, a)) for a in ra}
        decs = {a: S["dec"].get((oid, a)) for a in ra}
        decs = {a: (e, e is not None and e[4] in S["adv"] and e[2] == S["item"],
                    e is not None and S["alpha"].get(e[4], 0) >= 1) for a, e in decs.items()}
        cur = [(aid, rec, aid in S["adv"], S["alpha"].get(aid, 0) >= 1) for aid, rec in S["cur"].get(oid, {}).items()]
        if any(nas.values()) or any(e for e, _a, _b in decs.values()) or cur:
            snap.append((oid, m, nas, decs, cur))
    return snap


def finalize(rr):
    """A per-aspect read's rows under both per-aspect readings, its needs, its check statuses."""
    rows2 = []  # (row, e, ended, oid, asp)
    famw = []  # this play's animations writing an aspect read on any member of the object read
    for oid, m, nas, decs, cur in rr["snap"]:
        for asp in rr["ra"]:
            cands = []
            if nas.get(asp) is not None:
                cands.append((nas[asp], False, False))
            de = decs.get(asp)
            if de is not None and de[0] is not None:
                cands.append(de)
            for aid, rec, adv, ended in cur:
                if asp in S["aset"].get((aid, oid), ()):
                    cands.append((rec, adv, ended))
            if not cands:
                rows2.append(("constant so far", None, False, oid, asp))
                continue
            e, adv, ended = max(cands, key=lambda t: t[0][7])
            row = rowof(e, adv, rr["frame"], rr["item"])
            writers = [(aid, rec, adv_) for aid, rec, adv_, _en in cur if asp in S["aset"].get((aid, oid), ())]
            if len({aid for aid, _r, _a in writers}) >= 2:  # two animations of this play write this aspect
                rr["two_member"] = True                     # on the member read
            famw.extend(writers)
            if row == "1" and (oid, asp) in rr["ow"]:
                S["counts"][("rule 2 sub", "aspect", rr["ow"][(oid, asp)])] += 1
                hw = rr["how"]
                S["counts"][("rule 2 sub how", "aspect", rr["ow"][(oid, asp)], hw[0], hw[1], hw[2])] += 1
                row = "rule 2"
            rows2.append((row, e, ended, oid, asp))
    if len({aid for aid, _r, _a in famw}) >= 2:  # a reach over two clips: two animations of this play write an
        rr["two"] = True                           # aspect read on the object read (any member of its family)
        if len({rowof(rec, adv_, rr["frame"], rr["item"]) for _aid, rec, adv_ in famw}) >= 2:
            rr["two_rows"] = True
    if not rows2:
        rows2 = [("constant so far", None, False, None, None)]
    shown_eq = None
    c = rr.get("check")
    if c is not None and c.get("cand") is not None and c["cand"]["shown"] is not None:
        shown_eq = c["cand"]["shown"] == c["value"]
    rows3 = []
    for row, e, ended, oid, asp in rows2:
        if row == "rule 4":
            f = rr["narrow"].get(e[4])
            if f is None:
                rows3.append(("rule 4 narrow f", e, ended, None))
                continue
            line, nasp, own, key = narrow_line(f, shown_eq, rr.get("stateful") or False, rr.get("own_upd", set()))
            rows3.append(("rule 4 narrow " + line, e, ended, (line, nasp, own, key, f)))
        else:
            rows3.append((row, e, ended, None))
    for reading, rows in (("aspect, rule 4 wide", [(r, e, en) for r, e, en, _o, _a in rows2]),
                          ("aspect, rule 4 narrow", [(r, e, en) for r, e, en, _x in rows3])):
        ref = [(r, e) for r, e, en in rows if r in REFUSED]
        if ref:
            row, e, ended = next((r, e, en) for r, e, en in rows if r in REFUSED)
        else:
            row, e, ended = min(rows, key=lambda t: RANK.get(t[0], 9))
        acls = (e[5] if e is not None and e[5] else "-")
        S["counts"][("aspect row", reading, row, rr["phase"], acls)] += 1
        if REL:
            tag = row
            if row == "3" and e is not None:
                tag = ("3e (ended at an earlier boundary)" if e[2] < rr["item"] else
                       "3e? (finished in this play, an earlier frame)" if e[1] < rr["frame"] else
                       "3h (finished in this frame)" if e[1] == rr["frame"] else "3 (finish after the read?)")
            S["counts"][("rpcb", reading, tag, rr["phase"], acls, rr["bucket"][0])] += 1
            if PTSROW and "points" in rr["ra"] and (rr["name"] == "points" or rr["name"] in POINT_READS):
                S["counts"][("ptsrow", reading, tag, rr["phase"], rr["bucket"][0])] += 1
            if row == "7":
                c7 = rr.get("check")
                if c7 is None or c7.get("cand") is None:
                    res = ("unwatched",) * 4
                else:
                    res = (_cmp(c7["value"], c7.get("entry")), _cmp(c7["value"], c7["cand"]["shown"]),
                           _cmp(c7["value"], c7["cand"]["shown_before"]), _cmp(c7["value"], c7["cand"]["end_prev"]))
                S["counts"][("row7chk", reading, rr["phase"], "entry " + res[0], "shown " + res[1],
                             "shown_before " + res[2], "end_prev " + res[3])] += 1
        if REL and row.startswith("rule 4 narrow"):
            S["counts"][("narrow line bucket", reading, row, rr["bucket"][0])] += 1
        if REL and row == "3" and rr["phase"] in ("O", "C") and e is not None:
            rel3(rr, reading, e, acls, rows2)
        if REL and row == "interpolate older than k-1" and e is not None:
            older(rr, reading, e, acls, rows2)
        S["rowsets"][reading].add(row)
        if ref:
            S["refused_n"][reading] += 1
            S["refsets"][reading].update(r for r, _e in ref)
            need(None, reading, [(lab(e2), "blend" if r2.startswith("rule 4") else "event") for r2, e2 in ref], rr["item"])
            refused_read(reading, rr["how"], rr["lv"],
                         [(r2, lab(e2), "blend" if r2.startswith("rule 4") else "event") for r2, e2 in ref],
                         rr["item"], "+".join(sorted(rr["ra"])), bucket=rr["bucket"],
                         site_={"reader": rr["site"], "play": rr["play_site"], "class": lab(ref[0][1]) or "-",
                                "phase": rr["phase"], "getter": rr["name"], "object": rr["xcls"],
                                "how": list(rr["how"])})
        S["counts"][("bucket", reading, rr["bucket"][0], rr["bucket"][1], "refused" if ref else "served")] += 1
        if rr.get("two"):
            S["two"][reading][("reads", f'{rr["lv"]}|{rr["bucket"][0]}', "rows differ" if rr.get("two_rows")
                               else "same row", "refused" if ref else "not refused")] += 1
        if row == "interpolate older than k-1":
            agree = c is not None and c.get("cand") is not None and c["cand"]["shown"] == c["value"] \
                and c["cand"]["shown_before"] == c["value"]
            S["counts"][("older", reading, "member's interval ended" if ended else "not ended",
                         "every candidate agrees" if agree else "candidates differ or no check")] += 1
        if REL:
            S["counts"][("chk6", reading, tag, rr["phase"], acls, outcome6(rr, row, e, c, rows2))] += 1
        if c is not None and c.get("cand") is not None:
            st, status = status_of(row, rr["phase"], rr.get("before_begin"), False, c["cand"], c["value"])
            S["counts"][("check", reading, row, rr["phase"], acls, st or "-", status)] += 1
            if status == "mismatch":
                mismatch(reading, c, row, st)
                kind = mismatch_kind(rr)
                S["counts"][("mismatch kind", reading, kind)] += 1
                if (kind == "UNKNOWN" or (DIAG and kind.startswith("two-clip reach ("))) \
                        and len(S["unknown_mism"]) < UNK_CAP:
                    cand = c["cand"]
                    S["unknown_mism"].append({**({"kind": kind, **diag_fields(rr)} if DIAG else {}),"reading": reading, "frame": c["frame"], "phase": c["phase"],
                                              "reader": c["site"], "how": list(rr["how"]), "object": c["cls_obj"],
                                              "getter": c["name"], "class": c["acls"], "row": row, "state": st,
                                              "value": short(c["value"]), **{n: short(v) for n, v in cand.items()}})
        sk = reading + ": " + row
        if row in REFUSED or row.startswith("rule 4 narrow"):
            if len(S["sites"][sk]) < 3 and rr["site"] not in [z["reader"] for z in S["sites"][sk]]:
                S["sites"][sk].append({"reader": rr["site"], "play": rr["play_site"], "class": lab(e) or "-",
                                       "phase": rr["phase"], "getter": rr["name"], "object": rr["xcls"]})
    for row, e, ended, nl in rows3:
        if nl is not None:
            line, nasp, own, key, f = nl
            S["counts"][key + (e[5] or "-",)] += 1
            S["r4_scene"][line] += 1
            if line == "b" and f["diff"] is not None and len(S["diffs"][nasp]) < 2000:
                S["diffs"][nasp].append(f["diff"])
            break  # one narrow record a read (its worst member's)


def diag_fields(rr):
    """The diagnostic's view of one mismatch: every logged write to the object's members since the previous item's
    end, before and after the read (to the read's finalisation), summed by (when, what, context, writer, the call it
    runs in, and for F and A reads whether it precedes the fin snapshot); whether the object's family (its
    membership) changed since the previous item's end, and by its frame's end."""
    if S.get("fin_item") == rr["item"] and rr["phase"] in ("F", "A"):
        rr["wfin"] = S.get("fin_wseq", 1 << 62)
    w = C.Counter()
    for m in rr.get("famobjs", ())[:256]:
        for seq, fr, it, what, ctx, by, wc in S["wlog"].get(id(m), ()):
            if seq > rr["w0"]:
                w[("before" if seq <= rr["wr"] else "after", what, ctx, by, "frame " + ("k" if fr == rr["frame"]
                   else "k-1" if fr == rr["frame"] - 1 else "older"),
                   "the reading call" if wc is not None and wc == rr["callno"] else "another updater call"
                   if wc is not None else "no updater call", "before fin" if seq <= rr.get("wfin", 1 << 62)
                   else "after fin")] += 1
    wk = rr.get("wkey")
    c = rr.get("check") or {}
    cand = c.get("cand") or {}
    return {"close": {n: v is not None and close(c.get("value"), v) for n, v in cand.items()}, "writes": [[list(k), v] for k, v in w.most_common(24)], "two_member": bool(rr.get("two_member")),
            "family_changed_since_end_prev": None if wk not in S["famsig_end"] else S["famsig_end"][wk] != rr["fsig"],
            "family_changed_since_frame_k_1": None if wk not in S["famsig_prev"] else S["famsig_prev"][wk] != rr["fsig"],
            "item": rr["item"], "read_frame": rr["frame"], "at_last_event": rr.get("at_last_event")}


def _cmp(value, cand):
    if cand is None:
        return "no candidate"
    return "equal" if cand == value else "equal to 1e-9" if close(value, cand) else "differs"


def _aspect_close(rb, ra_, rtol=1e-9):
    """Per aspect, whether two raw3 tuples (points, fill rgbas, stroke rgbas, stroke width) agree to float rounding."""
    def cl(a, b):
        if isinstance(a, np.ndarray) and isinstance(b, np.ndarray):
            if a.shape != b.shape:
                return False
            sc = max(1.0, float(np.max(np.abs(a))) if a.size else 1.0)
            return bool(np.all(np.abs(a - b) <= rtol * sc))
        return a is b or a == b
    return {"points": cl(rb[0], ra_[0]), "fill": cl(rb[1], ra_[1]),
            "stroke": cl(rb[2], ra_[2]) and cl(rb[3], ra_[3])}


def later_writers(rr):
    """At frame k's end, for a read at O or C: the writes to the read object's members after the read, in frame k:
    marked events (an animation's, an updater's of its own family, with the call) and an unmarked change (the
    member's fingerprint moved since the read with no marked write)."""
    out = C.Counter()
    for oid, (mm, fp0) in rr.get("fp_read", {}).items():
        marked = False
        ev = S["ev"].get(oid)
        if ev is not None and ev[0] != "updater" and ev[7] > rr["rseq"] and ev[1] == rr["frame"]:
            out[f"{ev[0]} {ev[5] or '-'}"] += 1
            marked = True
        for a in ASP3:
            na = S["na"].get((oid, a))
            if na is not None and na[7] > rr["rseq"] and na[1] == rr["frame"]:
                lu = S["lastupd"].get(oid)
                who = ("the reading call's own later write" if lu is not None and lu[0] == rr["callno6"]
                       else f"another updater call (of a {lu[1]})" if lu is not None else f"{na[0]} (unattributed)")
                out[f"{na[0]}: {who}"] += 1
                marked = True
                break
        if not marked and fingerprint(mm) != fp0:
            out["unmarked change after the read"] += 1
    return out


def outcome6(rr, row, e, c, rows2):
    """Run 6: a read's check outcome as the stage page's head rule 7 counts it: matched when it equals its row's
    state exactly or to float rounding (1e-9), or, for a finish read, when every member whose row the finish decides
    still holds the finish's state in the aspects read (the finish's state, whatever the stand-in fin holds later)."""
    if c is None or c.get("cand") is None:
        return "unwatched"
    st, status = status_of(row, rr["phase"], rr.get("before_begin"), False, c["cand"], c["value"])
    if status != "mismatch":
        return status
    cn = {"shown": "shown", "shown_before": "shown_before",
          "left": "fin" if rr["phase"] in ("F", "A") else "end_prev"}.get(st)
    if cn is not None and close(c["value"], c["cand"].get(cn)):
        return "match (float rounding)"
    if row == "3" and rr["phase"] == "F" and e is not None:
        fs = rr.get("fin_state", {})
        oids = [oid for r2, e2, _en, oid, _a in rows2 if r2 == "3" and e2 is e]
        stt = [fs[o] for o in oids if o in fs and fs[o][0] == e[7]]
        if stt and all(all(v.values()) for _s, v in stt):
            return "match (the finish's state)"
    return "mismatch"


def rel3(rr, reading, e, acls, rows2):
    """Run 5: a row-3 read at O or C, by when its finish ran (an earlier item; this play at an earlier frame; this
    frame, the hand-off), and its value against the clip's end (`left`: every member whose row this finish decides
    still holds the finish's state in the aspects read), shown(k) and shown(k-1)."""
    if e[2] < rr["item"]:
        when = "clip ended at an earlier boundary"
    elif e[1] < rr["frame"]:
        when = "clip finished in this play, an earlier frame"
    elif e[1] == rr["frame"]:
        when = "clip finished in this frame (hand-off)"
    else:
        when = "finish after the read (?)"
    fs = rr.get("fin_state", {})
    oids = [oid for row, e2, _en, oid, _a in rows2 if row == "3" and e2 is e]
    st = [fs[o] for o in oids if o in fs and fs[o][0] == e[7]]
    vals = [x for _s, v in st for x in v.values()]
    left = ("no finish state" if not st else "equal" if all(x is True for x in vals) else
            "equal to 1e-9" if all(x in (True, "rounding") for x in vals) else "differs")
    if left == "differs":
        for o in oids:
            ev = S["ev"].get(o)
            na = [S["na"].get((o, a)) for a in rr["ra"]]
            na = max((x for x in na if x is not None), key=lambda t: t[7], default=None)
            last = max((x for x in (ev, na) if x is not None), key=lambda t: t[7], default=None)
            if last is not None:
                S["counts"][("rel3 left differs writer", reading, rr["phase"], acls, f"{last[0]} {last[5] or '-'}",
                             "this frame" if last[1] == rr["frame"] else "earlier frame",
                             "this item" if last[2] == rr["item"] else "earlier item",
                             "after the finish" if last[7] > e[7] else "the finish itself")] += 1
    c = rr.get("check")
    if c is None or c.get("cand") is None:
        sh = sb = "unwatched"
    else:
        sh, sb = _cmp(c["value"], c["cand"]["shown"]), _cmp(c["value"], c["cand"]["shown_before"])
    S["counts"][("rel3", reading, rr["phase"], acls, when, "left " + left, "shown " + sh, "shown_before " + sb)] += 1
    if sh in ("differs",) and left in ("equal", "equal to 1e-9"):
        for w, n in (rr.get("later") or {"(no later write found)": 1}).items():
            S["counts"][("rel3 shown differs writer", reading, rr["phase"], acls, w)] += 1
    if when != "clip ended at an earlier boundary" and len(S["rel3_sites"]) < 60:
        S["rel3_sites"].append({"reading": reading, "phase": rr["phase"], "class": acls, "when": when,
                                "left": left, "shown": sh, "shown_before": sb, "frame": rr["frame"],
                                "reader": rr["site"], "play": rr["play_site"], "getter": rr["name"],
                                "object": rr["xcls"], "finish_frame": e[1]})


def older(rr, reading, e, acls, rows2):
    """Run 5: a read of a lagged member whose interval ended (row "interpolate older than k-1"): its value against
    `left` (every member whose row this event decides still holds that event's state in the aspects read),
    shown(k) and shown(k-1), by whether the member's rate function ends at 1."""
    a = S["anims"].get(e[4])
    try:
        rf = "rate function ends at 1" if a is not None and abs(float(a.rate_func(1.0)) - 1.0) <= 1e-12 \
            else "rate function does not end at 1" if a is not None else "animation not kept"
    except Exception:  # noqa: BLE001
        rf = "rate function not evaluable"
    es = rr.get("ev_state", {})
    oids = [oid for row, e2, _en, oid, _a in rows2 if row == "interpolate older than k-1" and e2 is e]
    st = [es[o] for o in oids if o in es and es[o][0] == e[7]]
    left = "no event state" if not st else "equal" if all(all(v.values()) for _s, v in st) else "differs"
    c = rr.get("check")
    if c is None or c.get("cand") is None:
        sh = sb = "unwatched"
    else:
        sh, sb = _cmp(c["value"], c["cand"]["shown"]), _cmp(c["value"], c["cand"]["shown_before"])
    S["counts"][("older5", reading, rr["phase"], acls, rf, "left " + left, "shown " + sh, "shown_before " + sb)] += 1


def ambiguous(rr):
    """Whether a play-long aspect set still undecided could change the read's rows: an animation of this play on a
    member, later than the chosen writer of an aspect read, that has not (yet) changed that aspect."""
    for oid, m, nas, decs, cur in rr["snap"]:
        for asp in rr["ra"]:
            best = -1
            if nas.get(asp) is not None:
                best = nas[asp][7]
            de = decs.get(asp)
            if de is not None and de[0] is not None:
                best = max(best, de[0][7])
            pend = []
            for aid, rec, adv, ended in cur:
                if asp in S["aset"].get((aid, oid), ()):
                    best = max(best, rec[7])
                else:
                    pend.append(rec[7])
            if any(q > best for q in pend):
                return True
    return False


def mismatch_kind(rr):
    """A value-check mismatch's known kind: a reach over two animations of one play writing the aspect read; a write
    the rider cannot see (a member of the object read with no per-aspect state whose fingerprint moved since the
    play's entry); else UNKNOWN (a defect of the table, listed)."""
    if rr.get("two"):
        return "two-clip reach" if rr.get("two_member") else "two-clip reach (family, not the member read)"
    for m in rr.get("famobjs", ()):
        if id(m) not in S["fpa"]:
            before = S["fp_entry_all"].get(id(m))
            if before is None or fingerprint(m) != before:
                return "a write the rider cannot see"
    return "UNKNOWN"


def try_finalize(rr):
    if rr.get("done") or rr["need_frame"]:
        return False
    if rr["need_play"] and ambiguous(rr):
        return False
    if True:
        rr["done"] = True
        try:
            finalize(rr)
        except Exception as ex:  # noqa: BLE001
            S["errors"]["finalize " + type(ex).__name__] += 1
        return True
    return False


def note_read(call, x, members, name, args, kw, value, orig, caller=None):
    try:
        wneeds = []
        row, e, m = worst(call, members, wneeds)
        hw, lv, aspect = ("static", "-", "-", "-"), 5, "-"
        if row != "static" or len(S["rany"]) < len(POPULATION):
            hw = how_made(x, caller)
            bk = bucket_of(hw, name, x)
            if bk[1] in POPULATION:
                S["rany"].add(bk[1])
        if row != "static":
            lv = level_of(hw)
            ra_ = read_aspects3(x, name)
            aspect = "+".join(sorted(ra_)) if ra_ else "unknown"
        if row == "static" and not S["fpa"].keys() & {id(y) for y in members}:
            wk = watch_key(x, name, args, kw)  # watched from its first read, so later checks have candidates
            if wk is not None and wk not in S["watch"] and len(S["watch"]) < WATCH_CAP:
                S["watch"][wk] = (x, orig, args, kw)
            if ("static", id(x)) not in call["seen"]:
                call["seen"].add(("static", id(x)))
                S["counts"][("static read", call["phase"])] += 1
                S["since_frame"].append({"oid": id(x), "row": "static", "phase": call["phase"], "call": call})
            return
        if row == "rule 6 (updater-written, working value)" and id(x) in call["own"]:
            call["own_rule6"] = True
        acls = (e[5] if e is not None and e[5] else "-")
        key = (id(x), row)
        if row != "static" and key not in call["seen"]:  # the first run's count: one read per (call, object, row)
            call["seen"].add(key)
            rel = relation(call, e)
            own = "own key" if id(x) in call["own"] else "other key"
            S["reads"] += 1
            S["counts"][("row", row, call["phase"], rel, own)] += 1
            if row in REFUSED:
                S["refused"] += 1
            r = {"oid": id(m), "obj": m, "row": row, "phase": call["phase"], "call": call, "ecls": lab(e),
                 "item": S["item"], "how": hw, "lv": lv, "aspect": aspect, "bucket": bk,
                 "site_": {"reader": site(3), "play": S["play_site"], "class": lab(e) or "-", "phase": call["phase"],
                           "getter": name, "object": type(x).__name__, "how": list(hw)}}
            call["rmap"][key] = r
            S["pending"].append(r)
            S["since_frame"].append(r)
            if row == "1":
                S["pobj"].setdefault(id(m), (m, set()))[1].add(id(call))
            if row in ("rule 4", "rule 3", "4", "interpolate older than k-1") and len(S["sites"][row]) < 3:
                where_ = site(3)
                if where_ not in [z["reader"] for z in S["sites"][row]]:
                    S["sites"][row].append({"reader": where_, "play": S["play_site"], "class": lab(e) or "-",
                                            "phase": call["phase"], "getter": name, "object": type(x).__name__})
        r = call["rmap"].get(key)
        wk = watch_key(x, name, args, kw)
        if (wk, row) in call["seen2"]:  # the second pass's unit: one read per (call, object, getter and arguments)
            return
        call["seen2"].add((wk, row))
        S["counts"][("reads per getter", row)] += 1
        if row != "static":
            S["counts"][("wide row", row, call["phase"], acls)] += 1
            S["rowsets"]["wide"].add(row)
            if row in REFUSED:
                S["refused_n"]["wide"] += 1
                S["refsets"]["wide"].add(row)
                need(None, "wide", wneeds or [(lab(e), "blend" if row == "rule 4" else "event")], S["item"])
                refused_read("wide", hw, lv, [(row, lb, k) for lb, k in (wneeds or [(lab(e), "blend" if row == "rule 4"
                                                                                        else "event")])],
                             S["item"], aspect, bucket=bk,
                             site_={"reader": site(3), "play": S["play_site"], "class": lab(e) or "-",
                                    "phase": call["phase"], "getter": name, "object": type(x).__name__,
                                    "how": list(hw)})
            S["counts"][("bucket", "wide", bk[0], bk[1], "refused" if row in REFUSED else "served")] += 1
            S["counts"][("how made", "wide", hw[0], hw[1], hw[2], hw[3])] += 1
            curs = [S["cur"].get(id(y), {}) for y in members]
            if len({aid for cd in curs for aid in cd}) >= 2:  # two animations of this play on the object read
                rows_ = {rowof(rec, aid in S["adv"], S["frame"], S["item"]) for cd in curs for aid, rec in cd.items()}
                S["two"]["wide"][("reads", f"{lv}|{bk[0]}", "rows differ" if len(rows_) >= 2 else "same row",
                                  "refused" if row in REFUSED else "not refused")] += 1
        # the per-aspect record
        ra = read_aspects3(x, name)
        if ra is None:
            S["counts"][("aspect unknown getter", name)] += 1
            ra = set(ASP3)
        snap = aspect_snapshot(x, ra)
        rr = {"snap": snap, "ra": ra, "frame": S["frame"], "item": S["item"], "phase": call["phase"],
              "callid": id(call), "ow": {}, "need_play": S["inplay"], "need_frame": True,
              "oids": {t[0] for t in snap}, "fam": [id(y) for y in x.get_family()], "site": site(3),
              "play_site": S["play_site"], "name": name, "xcls": type(x).__name__, "narrow": {}, "how": hw,
              "lv": lv, "bucket": bk, "famobjs": x.get_family() if len(x.get_family()) <= 256 else []}
        if DIAG:
            rr.update(w0=S["prev_end_wseq"], wr=S["wseq"], fsig=famsig(x), wkey=wk, callno=S["calls"])
        if REL and call["phase"] in ("O", "C", "F"):
            fs = {}
            for oid, mm, _n, _d, _c in snap:
                ff = S["fp_fin"].get(oid)
                fpn = fingerprint(mm)
                rr.setdefault("fp_read", {})[oid] = (mm, fpn)
                if ff is not None:
                    now, then = asp3(fpn), asp3(ff[1])
                    eq = {a: now[a] == then[a] for a in ra}
                    if not all(eq.values()):
                        tol = _aspect_close(ff[3], raw3(mm))
                        eq = {a: True if eq[a] else ("rounding" if tol.get(a) else False) for a in ra}
                    fs[oid] = (ff[0], eq)
            rr["fin_state"] = fs
            rr["rseq"] = S["seq"]
            rr["callno6"] = S["calls"]
        if REL:  # a member whose last event is an interpolate older than k-1 (a lagged member that ended)
            es = {}
            for oid, mm, _n, _d, _c in snap:
                ev = S["ev"].get(oid)
                if ev is not None and ev[0] == "interpolate" and ev[1] < S["frame"] - 1:
                    now, then = asp3(fingerprint(mm)), asp3(S["fp"][oid])
                    es[oid] = (ev[7], {a: now[a] == then[a] for a in ra})
            rr["ev_state"] = es
        for oid, mm, nas, decs, cur in snap:
            for a in ra:
                S["p2"].setdefault((oid, a), []).append(rr)
            S["p2objs"][oid] = mm
            for aid, rec, adv, ended in cur:
                if adv and aid not in rr["narrow"]:
                    rr["narrow"][aid] = narrow_fields(x, aid, name, args, kw, value, orig)
            for a, (de, adv, ended) in decs.items():
                if adv and de[4] not in rr["narrow"]:
                    rr["narrow"][de[4]] = narrow_fields(x, de[4], name, args, kw, value, orig)
        S["rrs"].append(rr)
        S["since_frame_rr"].append(rr)
        call.setdefault("rrs", []).append(rr)
        # the value check: the pair joins the watch set (up to WATCH_CAP pairs a scene)
        cap = WATCH_CAP
        if WATCH_EXTRA and wk is not None and wk not in S["watch"] and len(S["watch"]) >= WATCH_CAP:
            for mm in x.get_family():
                ev = S["ev"].get(id(mm))
                if ev is not None and (ev[0] == "body" or (ev[0] == "interpolate" and ev[1] < S["frame"] - 1)
                                       or ev[5] in NOMATCH):
                    cap = WATCH_CAP + WATCH_EXTRA
                    break
        if wk is None or (wk not in S["watch"] and len(S["watch"]) >= cap):
            S["counts"][("check", "all", "no candidate (watch set full or unhashable arguments)")] += 1
            return
        S["watch"].setdefault(wk, (x, orig, args, kw))
        if r is None:  # a static wide read (its object had no per-object event) still gets a check for the aspects
            r = {"row": "static", "phase": call["phase"]}
        c = {"wkey": wk, "frame": S["frame"], "value": norm(value), "sb": S["snap_prev"].get(wk),
             "end": S["snap_end"].get(wk), "r": r, "site": rr["site"], "name": name, "args": args, "acls": acls,
             "cls_obj": type(x).__name__, "oname": getattr(x, "_rv_name", type(x).__name__), "item": S["item"],
             "phase": call["phase"], "ended": e is not None and S["alpha"].get(e[4], 0) >= 1}
        if call["phase"] == "A" and S["fin_item"] == S["item"]:
            c["fin"] = S["snap_fin"].get(wk)
        if REL:
            c["entry"] = S["snap_entry"].get(wk) if S["inplay"] else None
        rr["check"] = c
        S["checks"].append(c)
        if DIAG:  # does the read see exactly the state each member's last marked event left?
            same, diff = 0, C.Counter()
            for m in rr["famobjs"]:
                f0 = S["fp"].get(id(m))
                if f0 is None:
                    continue
                if fingerprint(m) == f0:
                    same += 1
                else:
                    e0 = S["ev"].get(id(m))
                    diff[(e0[0], e0[5] or "-") if e0 is not None else ("-", "-")] += 1
            rr["at_last_event"] = {"members equal": same, "members moved since": [[list(k), v] for k, v in diff.items()]}
    except Exception as ex:  # noqa: BLE001
        S["errors"][type(ex).__name__] += 1
        if os.environ.get("DEBUGERR") and S["errors"][type(ex).__name__] == 1:
            import traceback
            traceback.print_exc()


def read_hook(name, orig):
    def w(self, *a, **k):
        call = S.get("call")
        if call is None or S["depth"]:
            return orig(self, *a, **k)
        S["depth"] += 1
        try:
            v = orig(self, *a, **k)
            note_read(call, self, self.get_family(), name, a, k, v, orig, sys._getframe(1))
            return v
        finally:
            S["depth"] -= 1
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
for _cls, _names in GETTERS.items():
    for _n in _names:
        if _n in vars(_cls):
            setattr(_cls, _n, read_hook(_n, vars(_cls)[_n]))


def _points_raw(self):
    return self.__dict__["points"]


def _points_get(self):
    """`.points` read directly during an updater call, outside a wrapped getter: a read of this member alone."""
    v = self.__dict__["points"]
    if S.get("call") is not None and not S["depth"]:
        S["depth"] += 1
        try:
            note_read(S["call"], self, [self], "points", (), {}, v, _points_raw, sys._getframe(1))
        finally:
            S["depth"] -= 1
    return v


def _points_set(self, v):
    self.__dict__["points"] = v
    if DIAG:
        wlog(self, "points set")


if DIAG:
    _ura = manim.VMobject.update_rgbas_array

    def _ura_w(self, array_name, *a, **k):
        r = _ura(self, array_name, *a, **k)
        wlog(self, array_name + " set")
        return r
    manim.VMobject.update_rgbas_array = _ura_w
    for _vn in ("set_value", "increment_value"):
        def _mk(orig, nm):
            def w(self, *a, **k):
                r = orig(self, *a, **k)
                wlog(self, f"ValueTracker.{nm}")
                return r
            return w
        setattr(manim.ValueTracker, _vn, _mk(getattr(manim.ValueTracker, _vn), _vn))


manim.Mobject.points = property(_points_get, _points_set)


def flag_calls(cls, name, what):
    """A call of a method the SDK does not run in a step, made inside an updater call, flags the scene."""
    orig = vars(cls)[name]

    def w(self, *a, **k):
        if S.get("call") is not None:
            S["rany"].add(what)
        return orig(self, *a, **k)
    setattr(cls, name, w)


flag_calls(manim.Mobject, "become", "become (always_redraw)")
for _n in ("set_value", "increment_value"):
    if _n in vars(manim.DecimalNumber):
        flag_calls(manim.DecimalNumber, _n, "a number's set_value")


# ---- plays, frames
def tops(anims):
    out_, objs = {}, {}

    def walk(a, t, top):
        out_[id(a)] = t
        objs[id(a)] = top
        for c in getattr(a, "animations", None) or ():
            walk(c, t, top)
    for i, a in enumerate(anims):
        walk(a, i, a)
    return out_, objs


_play = manim.Scene.play


def body_scan():
    """At a play's entry: every object with a value event whose fingerprint moved since is marked as a body write
    (per object, and per aspect for the aspects that moved)."""
    ch = [x for i, x in S["objs"].items() if fingerprint(x) != S["fp"].get(i)]
    if ch:
        mark("body", None, ch)
    rec = None
    for oid, x in S["objs"].items():
        if oid in S["fpa"]:
            fp = fingerprint(x)
            if fp != S["fpa"][oid]:
                rec = rec or new_rec("body", None)
                for asp in changed3(S["fpa"][oid], fp):
                    S["na"][(oid, asp)] = rec
                S["fpa"][oid] = fp


def play_end():
    """The play's animation events move to the decided per-aspect store by each animation's play-long aspects; the
    reads waiting on those sets are finalised."""
    for oid, d in S["cur"].items():
        for aid, rec in d.items():
            for asp in S["aset"].get((aid, oid), ()):
                old = S["dec"].get((oid, asp))
                if old is None or rec[7] > old[7]:
                    S["dec"][(oid, asp)] = rec
    for rr in S["rrs"]:
        rr["need_play"] = False
        try_finalize(rr)
    S["rrs"] = [rr for rr in S["rrs"] if not rr.get("done")]
    S["cur"] = {}


def play(self, *a, **k):
    body_scan()
    try:
        S["fp_entry_all"] = {id(m): fingerprint(m) for m in self.get_mobject_family_members()}
    except Exception:  # noqa: BLE001
        S["fp_entry_all"] = {}
    if REL:
        S["snap_entry"] = snapshot()  # run 6: the watched values at the play's entry, after the body scan
    S["item"] += 1
    S["inplay"] = True
    S["play_first"] = S["frame"]
    S["adv"] = set()
    S["play_site"] = site(2)
    try:
        return _play(self, *a, **k)
    finally:
        S["inplay"] = False
        S["pending"] = []
        S["pobj"] = {}
        S["snap_end"] = snapshot()  # end(prev) for the reads until the next play ends
        if DIAG:
            S["prev_end_wseq"] = S["wseq"]
            S["famsig_end"] = {k: famsig(v[0]) for k, v in S["watch"].items()}
        play_end()


_update_mobjects = manim.Scene.update_mobjects


def scene_update_mobjects(self, dt):
    if sys._getframe(1).f_code.co_name == "play_internal":  # the after-loop call: this item's state after its
        S["snap_fin"] = snapshot()  # finishes and clean-ups, the stand-in for `left` at an F or A read
        S["fin_wseq"] = S.get("wseq", 0)
        S["fin_item"] = S["item"]
        for c in S["checks"]:
            if c["r"]["phase"] == "F" and c.get("item") == S["item"]:
                c["fin"] = S["snap_fin"].get(c["wkey"])
    return _update_mobjects(self, dt)


manim.Scene.update_mobjects = scene_update_mobjects
manim.Scene.play = play
_begin = manim.Scene.begin_animations


def begin_animations(self):
    S["top"], S["topobj"] = tops(self.animations or [])
    return _begin(self)


manim.Scene.begin_animations = begin_animations


def frame_end(shown):
    """Frame S["frame"] is written: its checks are resolved against it, and its per-aspect reads finalised when no
    play-long aspect set can still change them."""
    k = S["frame"]
    flush_checks(shown, k)
    if REL:
        for rr in S["rrs"]:
            if rr["frame"] == k and rr["need_frame"] and "fp_read" in rr:
                rr["later"] = later_writers(rr)
    for rr in S["rrs"]:
        if rr["frame"] == k and rr["need_frame"]:
            rr["need_frame"] = False
            own_upd = set()
            for i in rr["fam"]:
                own_upd |= S["own_changed"].get((k, i), set())
            rr["own_upd"] = own_upd
            try_finalize(rr)
    S["rrs"] = [rr for rr in S["rrs"] if not rr.get("done")]
    for key in [q for q in S["own_changed"] if q[0] <= k]:
        del S["own_changed"][key]


def new_frame():
    S["pending"] = []
    S["pobj"] = {}
    S["since_frame"] = []
    S["since_frame_rr"] = []
    S["p2"] = {}
    S["p2objs"] = {}


def render(self, scene, time, moving_mobjects=None):
    self.time += 1 / self.camera.frame_rate
    shown = snapshot()
    if DIAG:
        S["famsig_frame"] = {k: famsig(v[0]) for k, v in S["watch"].items()}
    frame_end(shown)
    S["snap_prev"] = shown
    if DIAG:
        S["famsig_prev"] = S["famsig_frame"]
    S["frame"] += 1
    new_frame()


def freeze_current_frame(self, duration):
    dt = 1 / self.camera.frame_rate
    n = int(duration / dt)
    self.time += n * dt
    if n:
        shown = snapshot()
        frame_end(shown)
        S["snap_prev"] = shown
    S["frame"] += n
    new_frame()


CairoRenderer.render = render
CairoRenderer.freeze_current_frame = freeze_current_frame
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
CairoRenderer.update_frame = lambda self, *a, **k: None
manim.Scene.add_sound = lambda self, *a, **k: None


def settle():
    config.dry_run, config.disable_caching, config.media_dir = True, True, MEDIA
    config.verbosity, config.progress_bar = "ERROR", "none"
    config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 30


def overlap_population():
    """Plays of live copies whose own change overlaps in kind what an updater on their copies changes."""
    res = C.Counter()
    for aid, asp in S["adv_aspects"].items():
        own = S["own_kind"].get(aid, {})
        kinds = S["adv_kind"].get(aid, set())
        for a in asp:
            k = own.get(a, "unknown")
            if k == "none":
                continue
            if a == "points" and k == "translation":
                res["same kind" if kinds and kinds <= {"translation", "none"} else "other kind"] += 1
            elif k in ("other",):
                res["other kind"] += 1
            else:
                res["unknown"] += 1
    return dict(res)


READINGS = ("wide", "aspect, rule 4 wide", "aspect, rule 4 narrow")


def emit_scene(err):
    if S.get("frame") is not None:
        frame_end(None)  # reads past the last frame: no shown(k)
        for c in S["checks"]:
            resolve(c, None)
        S["checks"] = []
        for rr in S["rrs"]:
            rr["need_frame"] = False
            rr["need_play"] = False
            try_finalize(rr)
        S["rrs"] = []
    cnt = {" | ".join(map(str, k)): v for k, v in S["counts"].items()}
    needs = {rd: {"sets": dict(S["needs"][rd]), "classes": dict(S["need1"][rd]),
                  "plays": {k: sorted(v) for k, v in S["needplays"][rd].items()}, "uncoverable": S["unc"][rd]}
             for rd in READINGS}
    out.write(json.dumps({"t": "reads", "scene": S["name"], "error": err, "frames": S["frame"], "plays": S["item"] + 1,
                          "calls": S["calls"], "reads": S["reads"], "refused": S["refused"], "counts": cnt,
                          "live": S["live"], "overlap": overlap_population(), "r4_lines": dict(S["r4_scene"]),
                          "refused_n": dict(S["refused_n"]), "refsets": {k: sorted(v) for k, v in S["refsets"].items()},
                          "needs": needs, "mismatches": S["mism"], "sites": dict(S["sites"]),
                          "levels": {rd: {str(lv_): {"reads": d["reads"], "rows": sorted(d["rows"]), "sets": dict(d["sets"]),
                                                     "classes": dict(d["classes"]),
                                                     "plays": {k: sorted(v) for k, v in d["plays"].items()},
                                                     "unc": d["unc"]} for lv_, d in lvs.items()}
                                     for rd, lvs in S["lv"].items()},
                          "refkey": {rd: [[list(k), v, sorted(S["refkeyplays"][rd][k])] for k, v in kc.items()]
                                     for rd, kc in S["refkey"].items()},
                          "two": {rd: [[list(k), v] for k, v in tc.items()] for rd, tc in S["two"].items()},
                          "unknown_mismatches": S["unknown_mism"], "rany": sorted(S["rany"]),
                          "rel3_sites": S["rel3_sites"],
                          "diffs": dict(S["diffs"]), "errors": dict(S["errors"]),
                          **({"debug_aset": [[type(S["anims"][aid]).__name__ if aid in S["anims"] else "?",
                                              type(S["objs"].get(oid)).__name__, sorted(v)]
                                             for (aid, oid), v in S["aset"].items()]} if DUMP else {})}) + "\n")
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
