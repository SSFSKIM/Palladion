# ---- M1 for V10 (C3, 2026-12-17): V5's copies fallback, recorded as facts on CE's own state inside Scene.play, so the
# refusals of whichever head is confirmed (G1/G2 PLAY_COPIES_UNMODELLED, FOLLOW_CONSTANT_RESTORED, FOLLOW_STOPPED, and
# the background I2, I3, I5, C6) are decided offline from one run. Record-only; failures counted in CP["errors"].
# Per play over a carrier (a family member of a leaf's mobject or target with updaters), at begin:
#   each leaf (groups flattened only through Manim's exact AnimationGroup, Succession, LaggedStart, LaggedStartMap): its
#   class, its nearest Manim class along the MRO (an author's subclass of Manim's Animation named apart), run time,
#   rate function by name and whether it is the class's own default, reversal, lag, the enclosing groups' class, rate
#   (default or not) and reversal, the play's frame count on Manim's clock (len(arange(0, duration, 1/fps))), and each
#   carrier: class, updater kinds (.always, stepped, a number), suspended or live, on the scene or not, and the channels
#   its own updaters write (sentinel values set, then overwritten or not); whether the leaf's class is Manim's own or the
#   scene's; its constructor arguments whose value differs from the default, with the channels each writes (a static
#   reading of CE's classes, _CP_ARG_CH), and the channels where those meet the carriers' writes;
#   three CE comparisons, each in forked children (nothing they run reaches this process or admit's record):
#     "all frames": the play stepped as written against the same play with no updater on any of its objects (every
#       mobject its animations hold suspended): equal (1e-6, NaN-equal) means updaters change no frame of this play;
#     "first frame": the first frame as written against the first frame with the play's copies stripped of updaters and
#       every rate forced to 0 (G2's CE condition), and against the first frame with the copies stripped and the rates
#       as written (main's own first frame).
# Follow facts:
#   at each resume (explicit or from Animation.finish, below admit's own hook): per channel (points, fill, stroke,
#     width) whether the object's own updaters move it, and whether each moved channel follows another object (its value
#     changes when every other scene object and ValueTracker is shifted) or is constant;
#   at each author stop of a follow (clear_updaters, remove_updater, suspend_updating; below admit's hooks): the stopped
#     updaters, then at each later play entry, play end and the scene's end while the object is drawn other than in a
#     play of its own: whether the stopped updaters would move it, the channels they follow, and the channels they and
#     any later-attached updaters write (sentinel values set, then overwritten or not).
# "its updaters move m": m's family state (points, fill and stroke rgba, stroke width) before and after its updaters run
# at dt 0 on m itself in a forked child (always_redraw's updater writes the object it closes over); tolerance 1e-6,
# NaN-equal. ".always": added through Manim's always/f_always helpers or its `.always` builder (admit's added_by names the
# helper, mobject.py:add_updater for the builder); "a number": a DecimalNumber's updater.
import copy as _cp_copy  # noqa: E402
import gc as _cp_gc  # noqa: E402
import inspect as _cp_inspect  # noqa: E402
import pickle as _cp_pickle  # noqa: E402
import select as _cp_select  # noqa: E402
import signal as _cp_signal  # noqa: E402
import posix as _cp_posix  # noqa: E402  (the real _exit: P1 turns os._exit into a SystemExit)
import tempfile as _cp_tempfile  # noqa: E402
import time as _cp_time  # noqa: E402

CP = {}
_CP_TOL = 1e-6
_CP_CAP = 1000
_CP_COMPOSITION = frozenset({"AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap"})
_CP_CH = ("points", "fill", "stroke", "width")
_CP_MAXF = 4e6  # floats one run of a frame comparison may hold; above it the comparison is recorded as too large


def _cp_reset():
    CP.clear()
    CP.update(play=0, copied={}, fires=C.defaultdict(list), counts=C.Counter(), apart=C.Counter(), errors=C.Counter(),
              alive=[], susp_play={}, sus_seen=0, play_begin_frame=None, resumes=[], probes=0, plays=[], stops=[],
              resume_rows=[], n_plays_carrier=0)


def _cp_err(where, ex):
    CP["errors"][where + " " + type(ex).__name__] += 1


def _cp_names(x):
    return {c.__name__ for c in type(x).__mro__}


def _cp_live(m):
    return bool(m.updaters) and not m.updating_suspended


def _cp_site():
    f = sys._getframe(2)
    while f is not None:
        if _scene_code(f) and f.f_code.co_name not in ("play", "wait"):
            return f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


def _cp_state(m):
    out_ = []
    for x in m.get_family():
        d = x.__dict__
        for k in ("points", "fill_rgbas", "stroke_rgbas"):
            v = d.get(k)
            out_.append(np.array(v, float) if isinstance(v, np.ndarray) else np.zeros(0))
        out_.append(np.array([float(d.get("stroke_width") or 0.0)]))
    return out_


def _cp_absmax(u, v):
    """The largest |u - v| with NaN equal to NaN and an infinity equal to itself; NaN against anything else counts as
    an infinite difference (a plain max would let NaN hide a move)."""
    with np.errstate(invalid="ignore"):
        d = np.abs(u - v)
    d[(u == v) | (np.isnan(u) & np.isnan(v))] = 0.0
    d[np.isnan(d)] = np.inf
    return float(d.max()) if d.size else 0.0


def _cp_diff(a, b):
    """The channels that changed beyond the tolerance (points, fill, stroke, width), or 'structure'."""
    if len(a) != len(b):
        return ["structure"]
    ch = set()
    for i, (u, v) in enumerate(zip(a, b)):
        if u.shape != v.shape or (u.size and _cp_absmax(u, v) > _CP_TOL):
            ch.add(_CP_CH[i % 4])
    return sorted(ch)


def _cp_maxdiff(a, b):
    """The largest difference between two lists of states (None where the structure differs)."""
    if len(a) != len(b):
        return None
    m = 0.0
    for sa, sb in zip(a, b):
        if len(sa) != len(sb):
            return None
        for u, v in zip(sa, sb):
            if u.shape != v.shape:
                return None
            if u.size:
                m = max(m, _cp_absmax(u, v))
    return m


def _cp_fork(fn, timeout=120.0, to_file=False):
    """fn() in a forked child; its result through a pipe (JSON) or a temp file (pickle). The child's own pid is killed
    on a timeout; the temp file is removed by its exact path."""
    path = None
    if to_file:
        fd, path = _cp_tempfile.mkstemp(prefix="m1cp-", suffix=".pkl")
        os.close(fd)
    rfd, wfd = os.pipe()
    pid = os.fork()
    if pid == 0:
        os.close(rfd)
        try:
            res = fn()
            if to_file:
                with open(path, "wb") as fh:
                    _cp_pickle.dump(res, fh, protocol=4)
                data = b'"file"'
            else:
                data = json.dumps(res, default=str).encode()
        except BaseException as ex:  # noqa: BLE001
            data = json.dumps({"error": type(ex).__name__}).encode()
        try:
            while data:
                data = data[os.write(wfd, data):]
        finally:
            _cp_posix._exit(0)
    os.close(wfd)
    CP["probes"] += 1
    buf, deadline = b"", _cp_time.monotonic() + timeout
    try:
        while True:
            left = deadline - _cp_time.monotonic()
            if left <= 0:
                os.kill(pid, _cp_signal.SIGKILL)  # this probe's own child, by its pid
                CP["errors"]["probe timeout"] += 1
                break
            r, _, _ = _cp_select.select([rfd], [], [], left)
            if not r:
                continue
            chunk = os.read(rfd, 65536)
            if not chunk:
                break
            buf += chunk
    finally:
        os.close(rfd)
        os.waitpid(pid, 0)
    try:
        res = json.loads(buf.decode()) if buf else None
    except Exception as ex:  # noqa: BLE001
        _cp_err("probe json", ex)
        res = None
    if to_file:
        try:
            if res == "file":
                with open(path, "rb") as fh:
                    res = _cp_pickle.load(fh)
        finally:
            os.remove(path)
    return res


def _cp_call(fs, m):
    for f in fs:
        try:
            dt = "dt" in _cp_inspect.signature(f).parameters
        except (TypeError, ValueError):
            dt = False
        f(m, 0) if dt else f(m)


def _cp_saved(fam):
    return [(x, {k: _cp_copy.deepcopy(x.__dict__.get(k)) for k in ("points", "fill_rgbas", "stroke_rgbas",
                                                                   "stroke_width")}) for x in fam]


def _cp_restore(saved):
    for x, d in saved:
        x.__dict__.update(_cp_copy.deepcopy(d))


def _cp_perturb_others(scene, famids):
    for y in scene.get_mobject_family_members():
        p = y.__dict__.get("points")
        if id(y) not in famids and isinstance(p, np.ndarray) and len(p):
            y.__dict__["points"] = p + np.array([0.37, 0.23, 0.0])
    for o in _cp_gc.get_objects():
        if isinstance(o, manim.ValueTracker) and id(o) not in famids:
            o.__dict__["points"] = o.__dict__["points"] + 0.37


def _cp_sentinel(fam):
    for x in fam:
        d = x.__dict__
        p = d.get("points")
        if isinstance(p, np.ndarray) and len(p):
            d["points"] = p + np.array([0.1234, 0.5678, 0.0])
        for k, v in (("fill_rgbas", (0.11, 0.22, 0.33, 0.44)), ("stroke_rgbas", (0.55, 0.66, 0.77, 0.88))):
            a = d.get(k)
            if isinstance(a, np.ndarray) and a.size:
                d[k] = np.tile(np.array(v, float), (len(a), 1))
        d["stroke_width"] = 7.77


def _cp_probe(scene, m, perturb=False):
    """Its updaters move m: {moves, channels, follows, constant} from a forked child; None on failure."""
    def run():
        out_ = {"moves": None}
        fam = m.get_family()
        saved = _cp_saved(fam)
        s0 = _cp_state(m)
        for x in fam:
            x.updating_suspended = False
        m.update(0)
        s1 = _cp_state(m)
        out_["channels"] = _cp_diff(s0, s1)
        out_["moves"] = bool(out_["channels"])
        if perturb and out_["moves"]:
            _cp_restore(saved)
            _cp_perturb_others(scene, {id(x) for x in fam})
            m.update(0)
            fol = _cp_diff(s1, _cp_state(m))
            out_["follows"] = fol
            out_["constant"] = [c for c in out_["channels"] if c not in fol and "structure" not in fol]
            out_["reads_other"] = bool(fol)
        return out_
    return _cp_fork(run, 60.0)


def _cp_sus_hist(i):
    """The author's suspend/resume history of object id i: (any, last kind)."""
    last = None
    for kind, ids in S["sus_events"]:
        if i in ids:
            last = kind
    return last is not None, last


def _cp_kind_of(uid):
    r = S["ups"][uid]
    ab = r.get("added_by") or ""
    if ab.endswith(":always") or ab.endswith(":f_always") or ab == "mobject.py:add_updater":  # Manim's always helpers, or .always
        return "always"
    o = r.get("owner_obj")
    return "number" if isinstance(o, manim.DecimalNumber) else "stepped"


def _cp_kinds(m, family=True):
    """The updaters on m (and its family) by kind: 'always', 'number' or 'stepped'."""
    out_ = set()
    for x in (m.get_family() if family else [m]):
        for uid in S["by_owner"].get(id(x), []):
            out_.add(_cp_kind_of(uid))
    return out_


def _cp_fire(pid, rec):
    CP["counts"][pid] += 1
    if len(CP["fires"][pid]) < _CP_CAP:
        CP["fires"][pid].append(rec)


def _cp_manim_class(a):
    for k in type(a).__mro__:
        if k.__module__.startswith("manim."):
            if k.__name__ == "Animation" and type(a) is not k:
                return "Animation (an author's subclass of Manim's)"
            return k.__name__
    return type(a).__name__


def _cp_rate_name(f):
    return getattr(f, "__name__", None) or repr(f)[:40]


def _cp_unwrap(fn):
    """The constructor itself, under admit's idiom wrappers (a closure holding it as `orig`) or a functools wrapper."""
    for _ in range(8):
        cells = dict(zip(getattr(getattr(fn, "__code__", None), "co_freevars", ()), getattr(fn, "__closure__", None) or ()))
        inner = cells["orig"].cell_contents if "orig" in cells else getattr(fn, "__wrapped__", None)
        if not callable(inner):
            break
        fn = inner
    return fn


def _cp_default_rate(a):
    for k in type(a).__mro__:
        init = k.__dict__.get("__init__")
        if init is None:
            continue
        try:
            p = _cp_inspect.signature(_cp_unwrap(init)).parameters.get("rate_func")
        except (TypeError, ValueError):
            continue
        if p is not None and p.default is not _cp_inspect.Parameter.empty:
            return p.default
    return None


def _cp_rate_facts(a):
    d = _cp_default_rate(a)
    rf = getattr(a, "rate_func", None)
    return {"rate": _cp_rate_name(rf), "default_rate": _cp_rate_name(d) if d is not None else None,
            "rate_is_default": None if d is None else rf is d, "reverse": bool(getattr(a, "reverse_rate_function", False))}


def _cp_leaves(a, chain, out_):
    if type(a).__name__ in _CP_COMPOSITION and type(a).__module__.startswith("manim.") and getattr(a, "animations", None):
        for x in a.animations:
            _cp_leaves(x, chain + [a], out_)
    else:
        out_.append((a, chain))


def _cp_flat(a, out_, nested=False):
    out_.append((a, nested))
    for x in getattr(a, "animations", None) or ():
        _cp_flat(x, out_, True)


def _cp_held(an):
    """Every Mobject an animation holds in its attributes (its mobject, target, copies, a fade's or a group's own)."""
    return [v for v in an.__dict__.values() if isinstance(v, manim.Mobject)]


def _cp_class_facts(an):
    """Whether the leaf's class is Manim's own (by its module) or the scene's (its source file, relative to the work
    directory); the nearest library class is `manim_class`."""
    lib = type(an).__module__.startswith("manim.")
    src = None
    if not lib:
        try:
            src = os.path.relpath(_cp_inspect.getsourcefile(type(an)) or "?", WORK)
        except (TypeError, OSError):
            src = "?"
    return {"defined_in": "library" if lib else "author", "class_src": src}


# the channels a constructor argument writes (a static reading of CE 0.20.1's classes; "unknown" where not listed)
_CP_ARG_CH = {"shift": ("translation",), "target_position": ("translation",), "direction": ("translation",),
              "edge": ("translation", "shape"), "point": ("translation", "shape"), "about_point": ("translation", "shape"),
              "about_edge": ("translation", "shape"), "path_arc": ("translation", "shape"), "path_func": ("translation", "shape"),
              "path_arc_axis": ("translation", "shape"), "path": ("translation",), "scale": ("shape",),
              "scale_factor": ("shape",), "angle": ("shape",), "axis": ("shape",), "amplitude": ("shape",),
              "wave_func": ("shape",), "ripples": ("shape",), "time_width": ("shape",), "n_wiggles": ("shape",),
              "scale_value": ("shape",), "rotation_angle": ("shape",), "rotation_axis": ("shape",),
              "scale_about_point": ("translation", "shape"), "rotation_about_point": ("translation", "shape"),
              "matrix": ("shape",), "function": ("shape",), "complex_function": ("shape",), "homotopy": ("shape",),
              "color": ("fill", "stroke"), "fill_color": ("fill",), "stroke_color": ("stroke",), "fill_opacity": ("fill",),
              "stroke_opacity": ("stroke",), "stroke_width": ("width",), "point_color": ("fill", "stroke")}
_CP_ARG_SKIP = frozenset({"self", "mobject", "mobjects", "run_time", "rate_func", "lag_ratio", "reverse_rate_function",
                          "name", "remover", "introducer", "suspend_mobject_updating", "use_override", "_on_finish",
                          "target_mobject", "replace_mobject_with_target_in_scene", "apply_function_kwargs", "args",
                          "kwargs", "vmobject", "animations", "group"})


def _cp_same(v, d):
    if v is d:
        return True
    try:
        if d is None:  # an argument left out: absent, or a zero vector standing for it (a fade's shift)
            return v is None or (np.asarray(v, float).size > 0 and not np.any(np.asarray(v, float)))
        va, da = np.asarray(v, float), np.asarray(d, float)
        return va.shape == da.shape and bool(np.all((va == da) | (np.isnan(va) & np.isnan(da))))
    except (TypeError, ValueError):
        try:
            return bool(v == d)
        except Exception:  # noqa: BLE001
            return False


def _cp_args(an):
    """The leaf's constructor arguments whose stored value differs from the constructor's default (by name, the
    attribute it is stored under, its value, and the channels it writes)."""
    out_, seen = [], set()
    for k in type(an).__mro__:
        init = k.__dict__.get("__init__")
        if init is None or k is object:
            continue
        try:
            params = _cp_inspect.signature(_cp_unwrap(init)).parameters
        except (TypeError, ValueError):
            continue
        for name, p in params.items():
            if name in seen or name in _CP_ARG_SKIP or p.kind in (p.VAR_POSITIONAL, p.VAR_KEYWORD):
                continue
            seen.add(name)
            attr = next((a for a in (name, name + "_vector", name + "_factor") if a in an.__dict__), None)
            if attr is None:
                continue
            v, d = an.__dict__[attr], (None if p.default is p.empty else p.default)
            if _cp_same(v, d):
                continue
            val = (type(v).__name__ if isinstance(v, manim.Mobject) else
                   [round(float(x), 6) for x in np.ravel(v)][:9] if isinstance(v, (np.ndarray, list, tuple)) and
                   np.asarray(v).dtype.kind in "fiu" else getattr(v, "__name__", None) or repr(v)[:60])
            out_.append({"param": name, "attr": attr, "value": val, "channels": list(_CP_ARG_CH.get(name, ("unknown",)))})
    if getattr(an, "point_target", False):
        out_.append({"param": "target_position", "attr": "point_target", "value": True, "channels": ["translation"]})
    return out_


def _cp_carrier_writes(xs):
    """Per carrier, the channels its own updaters write at dt 0 (sentinel values set first, then overwritten or not):
    points split into translation (every point moved by one vector) or shape, then fill, stroke and width."""
    def run():
        res = []
        for x in xs:
            try:
                fam = x.get_family()
                saved = _cp_saved(fam)
                _cp_sentinel(fam)
                sb = _cp_state(x)
                for y in fam:
                    y.updating_suspended = False
                x.update(0)
                sa = _cp_state(x)
                ch = set()
                if len(sa) != len(sb):
                    ch.add("shape")
                else:
                    for i, (u, v) in enumerate(zip(sb, sa)):
                        if u.shape != v.shape:
                            ch.add("shape" if i % 4 == 0 else _CP_CH[i % 4])
                        elif u.size and _cp_absmax(u, v) > _CP_TOL:
                            if i % 4 == 0:
                                dlt = v - u
                                ch.add("translation" if np.allclose(dlt, dlt[:1], atol=1e-6) else "shape")
                            else:
                                ch.add(_CP_CH[i % 4])
                res.append(sorted(ch))
                _cp_restore(saved)
            except Exception as ex:  # noqa: BLE001
                res.append(["error: " + type(ex).__name__])
        return res
    return _cp_fork(run, 60.0)


# ---- copies: which objects came from Mobject.copy, and whether their source had the author's suspend/resume history
def _cp_copy_hook(cls):
    orig = cls.copy

    def w(self, *a, **k):
        r = orig(self, *a, **k)
        try:
            if isinstance(r, manim.Mobject):
                for src, x in zip(self.get_family(), r.get_family()):
                    CP["copied"][id(x)] = _cp_sus_hist(id(src))[0] or CP["copied"].get(id(src), False)
                    CP["alive"].append(x)
        except Exception as ex:  # noqa: BLE001
            _cp_err("copy", ex)
        return r
    w.__name__ = "copy"
    cls.copy = w


for _c in (manim.VMobject, manim.Mobject):
    _cp_copy_hook(_c)


# ---- the two CE comparisons of a play over a carrier
def _cp_frames(scene, ts, watch, mode, leaves):
    def run():
        if mode == "none":  # no updater on any object the play's animations hold
            for an, chain in leaves:
                for v in _cp_held(an):
                    v.suspend_updating()
                for g in chain:
                    for v in _cp_held(g):
                        v.suspend_updating()
        if sum(sum(u.size for u in _cp_state(w)) for w in watch) * max(1, len(ts)) > _CP_MAXF:
            return "too large"
        frames = []
        for t in ts:
            scene.update_to_time(t)
            frames.append([_cp_state(w) for w in watch])
        return frames
    return _cp_fork(run, 300.0, to_file=True)


def _cp_first(scene, ts, watch, mode, leaves):
    def run():
        if mode in ("main", "stripped"):  # the play's copies stripped of updaters
            for an, chain in leaves:
                for v in _cp_held(an):
                    if v is not an.mobject and v is not getattr(an, "target_mobject", None):
                        v.clear_updaters()
        if mode == "main":  # and every rate forced to 0: the first-frame record's assumption
            zero = (lambda t: 0.0)
            for an, chain in leaves:
                for x in [an] + chain:
                    x.rate_func = zero
                    x.reverse_rate_function = False
            for anim in scene.animations:
                anim.update_mobjects(0)
                anim.interpolate(0)
            scene.update_mobjects(0)
        else:  # as written, or stripped with the rates as written (main's own first frame)
            scene.update_to_time(ts[0] if len(ts) else 0.0)
        return [_cp_state(w) for w in watch]
    return _cp_fork(run, 120.0, to_file=True)


def _cp_compare(scene, leaves, dur):
    fps = float(manim.config.frame_rate)
    ts = list(np.arange(0, dur, 1 / fps))
    watch, seen = [], set()
    for an, _ in leaves:
        for v in (an.mobject, getattr(an, "target_mobject", None)):
            if isinstance(v, manim.Mobject) and id(v) not in seen:
                seen.add(id(v))
                watch.append(v)
    out_ = {}
    a, n = _cp_frames(scene, ts, watch, "written", leaves), _cp_frames(scene, ts, watch, "none", leaves)
    if isinstance(a, list) and isinstance(n, list):
        md = [_cp_maxdiff(x, y) for x, y in zip(a, n)]
        bad = [i for i, d in enumerate(md) if d is None or d > _CP_TOL]
        out_["all_frames"] = {"equal": not bad, "frames": len(ts), "first_differs": bad[0] if bad else None,
                              "max_diff": None if any(d is None for d in md) else max(md, default=0.0)}
    else:
        out_["all_frames"] = {"equal": None, "why": str(a if not isinstance(a, list) else n)[:80]}
    f1, f0, fs = (_cp_first(scene, ts, watch, m, leaves) for m in ("written", "main", "stripped"))
    for key, other in (("first_frame", f0), ("first_frame_stripped", fs)):
        if isinstance(f1, list) and isinstance(other, list):
            d = _cp_maxdiff(f1, other)
            out_[key] = {"equal": d is not None and d <= _CP_TOL, "max_diff": d}
        else:
            out_[key] = {"equal": None, "why": str(f1 if not isinstance(f1, list) else other)[:80]}
    return out_


# ---- at each play: the follow events since the last play, the stops' checks, and the play's facts
_cp_begin = manim.Scene.begin_animations
_cp_play = manim.Scene.play


def _cp_own_ids(args):
    own = set()

    def walk(a):
        m = a if isinstance(a, manim.Mobject) else getattr(a, "mobject", None)
        if isinstance(m, manim.Mobject):
            own.update(id(x) for x in m.get_family())
        for x in getattr(a, "animations", None) or ():
            walk(x)
    for a in args:
        walk(a)
    return own


def _cp_play_w(self, *a, **k):
    CP["play"] += 1
    CP["play_begin_frame"] = None
    try:
        new = S["sus_events"][CP["sus_seen"]:]  # the author events since the last play: the first play each suspension spans
        CP["sus_seen"] = len(S["sus_events"])
        for kind, ids in new:
            for i in ids:
                if kind == "suspend":
                    CP["susp_play"].setdefault(i, CP["play"])
                else:
                    CP["susp_play"].pop(i, None)
    except Exception as ex:  # noqa: BLE001
        _cp_err("play", ex)
    try:
        _cp_check_stops(self, _cp_own_ids(a), "play entry")
    except Exception as ex:  # noqa: BLE001
        _cp_err("stops entry", ex)
    try:
        return _cp_play(self, *a, **k)
    finally:
        try:
            on = {id(x) for x in self.get_mobject_family_members()}
            for rec, m in CP["resumes"]:  # resumes from this play's finishes: m must stay in the scene
                rec["stays"] = id(m) in on
                if len(CP["resume_rows"]) < _CP_CAP:
                    CP["resume_rows"].append(rec)
            CP["resumes"] = []
            _cp_check_stops(self, set(), "play end")
        except Exception as ex:  # noqa: BLE001
            _cp_err("play end", ex)


def _cp_tree(m, budget=None):
    """The exact-class tree of m and its members (a scene's class marked " (scene)", a member carrying updaters "*"); a
    leaf member is its name, a member with members [name, [...]]; 400 nodes at most (then "...")."""
    budget = budget if budget is not None else [400]
    if budget[0] <= 0:
        return "..."
    budget[0] -= 1
    c = (type(m).__name__ + ("" if type(m).__module__.startswith("manim.") else " (scene)")
         + ("*" if m.__dict__.get("updaters") else ""))
    subs = list(m.__dict__.get("submobjects") or [])
    return [c, [_cp_tree(s, budget) for s in subs]] if subs else c


def _cp_path(root, x, limit=20000):
    """The index path from root to its member x through submobjects ([] for root itself), None if not found."""
    stack, n = [(root, [])], 0
    while stack and n < limit:
        node, p = stack.pop()
        n += 1
        if node is x:
            return p
        subs = node.__dict__.get("submobjects") or []
        for i in range(len(subs) - 1, -1, -1):
            stack.append((subs[i], p + [i]))
    return None


def _cp_begin_w(self):
    CP["play_begin_frame"] = S["frame"]
    todo = {"I2": [], "I5": [], "I3": False}
    flat, line, leaves, facts = [], None, [], None
    try:
        line = _cp_site()
        for x in self.animations or []:
            _cp_flat(x, flat)
            _cp_leaves(x, [], leaves)
        fps = float(manim.config.frame_rate)
        dur = float(self.get_run_time(self.animations)) if self.animations else 0.0
        nfr = len(np.arange(0, dur, 1 / fps))
        todo["I3"] = nfr <= 1
        on = {id(x) for x in self.get_mobject_family_members()}
        rows, any_carrier, cobj_rows = [], False, []
        for an, chain in leaves:
            m = getattr(an, "mobject", None)
            if not isinstance(m, manim.Mobject) or isinstance(an, manim.Wait):
                continue
            fams = list(m.get_family())
            mine = {id(x) for x in fams}
            tgt = getattr(an, "target_mobject", None)
            if isinstance(tgt, manim.Mobject):
                fams += [x for x in tgt.get_family() if id(x) not in mine]
            cobjs = [x for x in fams if x.updaters]
            carriers = [{"cls": type(x).__name__, "n": len(x.updaters), "kinds": sorted(_cp_kinds(x, False)),
                         "suspended": bool(x.updating_suspended), "on_scene": id(x) in on,
                         "in": "mobject" if id(x) in mine else "target",
                         "pos": _cp_path(m, x) if id(x) in mine else _cp_path(tgt, x)} for x in cobjs]
            any_carrier |= bool(carriers)
            cobj_rows.append(cobjs)
            rows.append({"class": type(an).__name__, "manim_class": _cp_manim_class(an), **_cp_class_facts(an),
                         "class_manim": type(an).__module__.startswith("manim."),
                         "run_time": float(getattr(an, "run_time", 0) or 0), "lag": float(getattr(an, "lag_ratio", 0) or 0),
                         **_cp_rate_facts(an), "args": _cp_args(an), "mob": type(m).__name__,
                         "target": type(tgt).__name__ if isinstance(tgt, manim.Mobject) else None,
                         "groups": [{"class": type(g).__name__, **_cp_rate_facts(g)} for g in chain],
                         "carriers": carriers, "subject_tree": _cp_tree(m) if carriers else None,
                         "target_tree": _cp_tree(tgt) if carriers and isinstance(tgt, manim.Mobject) else None})
        if any_carrier:
            facts = {"play": CP["play"], "frame": S["frame"], "line": line, "duration": dur, "frames": nfr, "fps": fps,
                     "leaves": rows}
        for an, nested in flat:
            m = getattr(an, "mobject", None)
            if not isinstance(m, manim.Mobject):
                continue
            base = {"play": CP["play"], "frame": S["frame"], "line": line, "cls": type(an).__name__,
                    "mob": type(m).__name__}
            for x in m.get_family():
                if id(x) in CP["copied"] and _cp_live(x):
                    if CP["copied"][id(x)]:
                        todo["I2"].append((an, base))
                    else:
                        CP["apart"]["I2 shape without the suspend/resume history (B7's)"] += 1
                    break
            if nested and _cp_names(an) & {"_MethodAnimation", "MoveToTarget"} and "stepped" in _cp_kinds(m):
                todo["I5"].append((an, base))
    except Exception as ex:  # noqa: BLE001
        _cp_err("begin pre", ex)
    r = _cp_begin(self)
    try:
        if facts is not None:
            CP["n_plays_carrier"] += 1
            uniq, idx = [], {}
            for cobjs in cobj_rows:
                for x in cobjs:
                    if id(x) not in idx:
                        idx[id(x)] = len(uniq)
                        uniq.append(x)
            wr = _cp_carrier_writes(uniq) if uniq else []
            for row, cobjs in zip(rows, cobj_rows):
                cw = set()
                for c, x in zip(row["carriers"], cobjs):
                    c["writes"] = wr[idx[id(x)]] if isinstance(wr, list) and idx[id(x)] < len(wr) else None
                    cw |= set(c["writes"] or [])
                argch = {ch for a in row["args"] for ch in a["channels"]}
                # a carrier's shape write sets absolute points, so it overwrites a translation as well
                over = argch & (cw | ({"translation"} if "shape" in cw else set()))
                row["arg_carrier_overlap"] = sorted(over)
            facts.update(_cp_compare(self, leaves, facts["duration"]))
            if len(CP["plays"]) < _CP_CAP:
                CP["plays"].append(facts)
        for an, base in todo["I2"]:
            src = getattr(an, "target_copy", None) if isinstance(an, manim.Transform) else None
            src = src if isinstance(src, manim.Mobject) else getattr(an, "starting_mobject", None)
            pr = _cp_probe(self, src) if isinstance(src, manim.Mobject) else None
            _cp_fire("I2", {**base, "main_wrong": None if pr is None or pr.get("moves") is None else pr["moves"],
                            "channels": (pr or {}).get("channels")})
        if todo["I3"]:
            for an, nested in flat:
                sm = getattr(an, "starting_mobject", None)
                if isinstance(sm, manim.Mobject) and _cp_live(sm):
                    pr = _cp_probe(self, sm)
                    if pr and pr.get("moves"):
                        _cp_fire("I3", {"play": CP["play"], "frame": S["frame"], "line": line,
                                        "cls": type(an).__name__, "mob": type(an.mobject).__name__,
                                        "main_wrong": True, "channels": pr.get("channels")})
                    elif pr is None:
                        CP["apart"]["I3 probe failed"] += 1
        for an, base in todo["I5"]:
            tc = getattr(an, "target_copy", None)
            if isinstance(tc, manim.Mobject) and _cp_live(tc):
                pr = _cp_probe(self, tc)
                if pr and pr.get("moves"):
                    _cp_fire("I5", {**base, "main_wrong": True, "channels": pr.get("channels"), "at": "begin"})
    except Exception as ex:  # noqa: BLE001
        _cp_err("begin post", ex)
    return r


manim.Scene.play = _cp_play_w
manim.Scene.begin_animations = _cp_begin_w

# ---- C6: at each animation's begin (a Succession member's at its hand-off), an author-suspended object it writes
_cp_a_begin = manim.Animation.begin


def _cp_a_begin_w(self):
    try:
        m = getattr(self, "mobject", None)
        if isinstance(m, manim.Mobject) and S.get("inplay") and S.get("scene") is not None:
            later = CP["play_begin_frame"] is not None and S["frame"] > CP["play_begin_frame"]
            for x in m.get_family():
                if not (x.updaters and x.updating_suspended) or _cp_sus_hist(id(x))[1] != "suspend":
                    continue
                if not (later or CP["susp_play"].get(id(x), CP["play"]) < CP["play"]):
                    continue  # the first writer, at the span's start
                pr = _cp_probe(S["scene"], x)
                if pr and pr.get("moves"):
                    _cp_fire("C6", {"play": CP["play"], "frame": S["frame"], "line": _cp_site(),
                                    "cls": type(self).__name__, "mob": type(x).__name__, "main_wrong": True,
                                    "at": "hand-off" if later else "later root child", "channels": pr.get("channels")})
                break
    except Exception as ex:  # noqa: BLE001
        _cp_err("c6", ex)
    return _cp_a_begin(self)


manim.Animation.begin = _cp_a_begin_w


# ---- resumes: at each resume_updating, explicit or from Animation.finish (below admit's own verb hook)
def _cp_resume_inner(orig):
    def r(self, *a, **k):
        try:
            if self.updaters and self.updating_suspended and S.get("scene") is not None:
                pr = _cp_probe(S["scene"], self, perturb=True)
                if pr and pr.get("moves"):
                    rec = {"play": CP["play"], "frame": S["frame"], "inplay": bool(S.get("inplay")),
                           "author": bool(S.get("call") is None and _author_caller(3)), "mob": type(self).__name__,
                           "kinds": sorted(_cp_kinds(self)), "channels": pr.get("channels"),
                           "follows": pr.get("follows"), "constant": pr.get("constant")}
                    if S.get("inplay"):
                        CP["resumes"].append((rec, self))
                    else:
                        rec["stays"] = id(self) in {id(y) for y in S["scene"].get_mobject_family_members()}
                        if len(CP["resume_rows"]) < _CP_CAP:
                            CP["resume_rows"].append(rec)
        except Exception as ex:  # noqa: BLE001
            _cp_err("resume", ex)
        return orig(self, *a, **k)
    return r


def _cp_cell(fn):
    cell = dict(zip(fn.__code__.co_freevars, fn.__closure__ or ())).get("orig")
    assert cell is not None, f"admit's {fn.__name__} hook: its `orig` cell not found"
    return cell


_c = _cp_cell(manim.Mobject.resume_updating)
_c.cell_contents = _cp_resume_inner(_c.cell_contents)


# ---- stops: an author's clear_updaters, remove_updater or suspend_updating of a follow (below admit's hooks)
def _cp_record_stop(x, how, fns):
    if not fns:
        return
    CP["alive"].append(x)
    CP["stops"].append({"obj": x, "fns": list(fns), "how": how, "play": CP["play"], "frame": S["frame"], "tree": _cp_tree(x),
                        "line": _cp_site(), "cls": type(x).__name__,
                        "kinds": sorted({_cp_kind_of(u) for u in S["by_owner"].get(id(x), [])}), "checks": [],
                        "active": True, "drawn": False, "moved": False, "follows": set(), "w_old": None,
                        "w_new": None, "later": False})


def _cp_stop_inner(name, orig):
    def r(self, *a, **k):
        try:
            if S.get("call") is None and _author_caller(3) and S.get("scene") is not None:
                if name == "remove_updater":
                    f = a[0] if a else k.get("update_function")
                    if f is not None and any(g is f for g in self.updaters):
                        _cp_record_stop(self, name, [f])
                else:
                    recursive = k.get("recursive", a[0] if a else True)
                    for x in (self.get_family() if recursive else [self]):
                        if x.updaters and not (name == "suspend_updating" and x.updating_suspended):
                            _cp_record_stop(x, name, list(x.updaters))
        except Exception as ex:  # noqa: BLE001
            _cp_err("stop " + name, ex)
        return orig(self, *a, **k)
    return r


for _n in ("clear_updaters", "suspend_updating"):
    _c = _cp_cell(getattr(manim.Mobject, _n))
    _c.cell_contents = _cp_stop_inner(_n, _c.cell_contents)
_remove_updater = _cp_stop_inner("remove_updater", _remove_updater)  # noqa: F821  (admit's module global)


def _cp_stop_probe(scene, st, new):
    x, fns = st["obj"], st["fns"]

    def run():
        fam = x.get_family()
        saved = _cp_saved(fam)
        s0 = _cp_state(x)
        _cp_call(fns, x)
        s1 = _cp_state(x)
        out_ = {"changed": _cp_diff(s0, s1)}
        _cp_restore(saved)
        _cp_sentinel(fam)
        sb = _cp_state(x)
        _cp_call(fns, x)
        out_["w_old"] = _cp_diff(sb, _cp_state(x))
        if new:
            _cp_restore(saved)
            _cp_sentinel(fam)
            _cp_call(new, x)
            out_["w_new"] = _cp_diff(sb, _cp_state(x))
        _cp_restore(saved)
        _cp_perturb_others(scene, {id(y) for y in fam})
        _cp_call(fns, x)
        out_["follows"] = _cp_diff(s1, _cp_state(x))
        return out_
    return _cp_fork(run, 60.0)


def _cp_check_stops(scene, own, at):
    if not CP["stops"]:
        return
    on = {id(y) for y in scene.get_mobject_family_members()}
    for st in CP["stops"]:
        if not st["active"]:
            continue
        x = st["obj"]
        if st["how"] == "suspend_updating":
            if not x.updating_suspended:
                st["active"] = False
                continue
        elif any(f is g for f in st["fns"] for g in x.updaters):
            st["active"] = False  # re-attached
            continue
        if id(x) not in on or id(x) in own:
            continue
        new = [g for g in x.updaters if not any(g is f for f in st["fns"])] if st["how"] != "suspend_updating" else []
        pr = _cp_stop_probe(scene, st, new)
        st["drawn"] = True
        if pr is None or pr.get("error"):
            st["checks"].append({"at": at, "play": CP["play"], "error": (pr or {}).get("error", "no answer")})
            continue
        st["moved"] |= bool(pr["changed"])
        st["follows"] |= set(pr.get("follows") or [])
        st["w_old"] = pr.get("w_old")
        if new:
            st["later"] = True
            st["w_new"] = pr.get("w_new")
        if len(st["checks"]) < 20:
            st["checks"].append({"at": at, "play": CP["play"], "frame": S["frame"], "changed": pr["changed"],
                                 "follows": pr.get("follows"), "w_new": pr.get("w_new")})


_cp_reset_inner = reset


def reset(name):  # noqa: F811
    _cp_reset_inner(name)
    _cp_reset()


_cp_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    try:
        if S.get("scene") is not None:
            _cp_check_stops(S["scene"], set(), "scene end")
    except Exception as ex:  # noqa: BLE001
        _cp_err("stops end", ex)
    _cp_emit_inner(err, cls)
    stops = [{k: (sorted(v) if isinstance(v, set) else v) for k, v in st.items() if k not in ("obj", "fns")}
             | {"n_fns": len(st["fns"])} for st in CP["stops"][:_CP_CAP]]
    out.write(json.dumps({"t": "copies", "rev": "copies facts recorder, CE-side; no SDK head",
                          "scene": S["name"], "error": err, "plays": CP["play"], "plays_with_carrier": CP["n_plays_carrier"],
                          "play_facts": CP["plays"], "resumes": CP["resume_rows"], "stops": stops,
                          "counts": dict(CP["counts"]), "fires": dict(CP["fires"]), "apart": dict(CP["apart"]),
                          "probes": CP["probes"], "errors": dict(CP["errors"])}, default=str) + "\n")
    out.flush()


_cp_reset()
