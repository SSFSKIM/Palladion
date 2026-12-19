# ---- M1 for V10 and V5 (C3, 2026-12-17): M1b's per-scene rule (c3/v5-m1b-r7 at 64d96ec8a, mirror-spec.md) and the
# served list's facts (A at a74388eb4, predicates-a74388eb4.txt), recorded on CE's own state: CE facts only, decided
# offline against the lane's predicates as its code states them; nothing here admits or refuses. Record-only; every
# failure is counted in M1B["errors"], never raised. Inserted into admit-census.py by mkrider.py.
# Per Scene.play, at begin (the play's animations as compiled), each leaf: groups are opened only through Manim's exact
# AnimationGroup, Succession, LaggedStart and LaggedStartMap (each member on its own; a matching transform, an
# AnimationGroup subclass, is one leaf, as the build's TransformMatchingShapes item is), with the path of indices to it.
# Per leaf: its class, Manim's own or the scene's, the Manim classes of its MRO and the nearest one; is_remover() and
# is_introducer(); the rate function by name and whether it is CE's linear or smooth itself; lag_ratio,
# reverse_rate_function, suspend_mobject_updating, run_time; a fade's shift, target_position and scale, with whether
# shift and target_position were passed at all (a zero vector passed is not None); a _MethodAnimation's methods, each
# with its positional arguments (a constant vector of 2 or 3 finite reals as written, a finite real other than a bool)
# and keywords; the subject (the leaf's mobject; a matching transform's source) by exact class, module and Manim MRO,
# and its family's classes. For a morph (by the nearest Manim class) or a remover that is not CE's exact FadeOut with
# the listed parameters, the subject's family structure (members, submobject counts, point counts) and points before
# begin, after begin (Transform.begin's align_data) and at the play's end, NaN-equal.
# And each leaf's play as one tuple, for an exact match against records derived from the goldens: the exact play class;
# the subject's exact-class tree with its members; the rate by name and whether it is the class's default; every
# constructor argument the author's call gives a value other than its default (the call as Animation.__new__ sees it,
# bound to the class's own signature, a passed-on keyword's default looked up along the MRO); lag_ratio,
# reverse_rate_function, suspend_mobject_updating, run time, (introducer, remover); .animate's method chain with its
# arguments; and the play's own keywords (Scene.play's run_time, rate_func, ...).
import collections as _m1b_C  # noqa: E402
import inspect as _m1b_inspect  # noqa: E402

M1B = {}
_M1B_CAP = 4000
_M1B_COMPOSITION = frozenset({"AnimationGroup", "Succession", "LaggedStart", "LaggedStartMap"})
# the morph classes the build's Morphing, TransformMatchingShapes and FadeTransform stand for (mirror-spec.md §2), by
# the leaf's nearest Manim class
_M1B_MORPH = frozenset({"Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform",
                        "CounterclockwiseTransform", "TransformMatchingShapes", "TransformMatchingTex", "FadeTransform",
                        "FadeTransformPieces"})


def _m1b_reset():
    M1B.clear()
    M1B.update(play=0, plays=[], errors=_m1b_C.Counter(), alive=[], subj={}, cur=None)


def _m1b_err(where, ex):
    M1B["errors"][where + " " + type(ex).__name__] += 1


def _m1b_site():
    f = sys._getframe(2)
    while f is not None:
        if _scene_code(f) and f.f_code.co_name not in ("play", "wait"):
            return f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


def _m1b_mro(x):
    return [k.__name__ for k in type(x).__mro__ if k.__module__.startswith("manim.")][:10]


def _m1b_nearest(x):
    for k in type(x).__mro__:
        if k.__module__.startswith("manim."):
            return k.__name__
    return type(x).__name__


def _m1b_real(v):
    import numbers
    return isinstance(v, numbers.Real) and not isinstance(v, bool) and bool(np.isfinite(float(v)))


def _m1b_const_vec(v):
    """A vector of 2 or 3 finite reals as written (list, tuple or 1-D numeric array; bool components excluded)."""
    try:
        if isinstance(v, np.ndarray):
            if v.dtype.kind not in "iuf" or v.ndim != 1:
                return False
            comps = v.tolist()
        elif isinstance(v, (list, tuple)):
            comps = list(v)
        else:
            return False
        return len(comps) in (2, 3) and all(_m1b_real(c) for c in comps)
    except Exception:  # noqa: BLE001
        return False


def _m1b_val(v):
    try:
        if isinstance(v, manim.Mobject):
            return "<" + type(v).__name__ + ">"
        if isinstance(v, (np.ndarray, list, tuple)) and np.asarray(v).dtype.kind in "iuf":
            return [float(x) for x in np.ravel(v)][:9]
        if _m1b_real(v):
            return float(v)
        return repr(v)[:60]
    except Exception:  # noqa: BLE001
        return repr(v)[:60]


def _m1b_mname(m):
    """A chained method's own name, under admit's setter hooks (a closure holding the method as `orig`)."""
    f = getattr(m, "__func__", m)
    for _ in range(8):
        cells = dict(zip(getattr(getattr(f, "__code__", None), "co_freevars", ()), getattr(f, "__closure__", None) or ()))
        inner = cells["orig"].cell_contents if "orig" in cells else getattr(f, "__wrapped__", None)
        if not callable(inner):
            break
        f = getattr(inner, "__func__", inner)
    return getattr(f, "__name__", None) or repr(m)[:40]


def _m1b_pts_differ(p, q):
    """Points differ beyond 1e-6, NaN equal to NaN (and an infinity to itself); a shape change differs."""
    p = np.asarray(p, float) if p is not None else np.zeros((0, 3))
    if p.shape != q.shape:
        return True
    if not p.size:
        return False
    same = (p == q) | (np.isnan(p) & np.isnan(q))
    d = np.where(same, 0.0, np.abs(p - q))
    return bool(np.any(np.where(np.isnan(d), np.inf, d) > 1e-6))


def _m1b_subject_facts(m):
    if not isinstance(m, manim.Mobject):
        return {"cls": type(m).__name__ if m is not None else None}
    fam = m.get_family()
    return {"cls": type(m).__name__, "module": type(m).__module__, "manim": type(m).__module__.startswith("manim."),
            "mro": _m1b_mro(m), "n_family": len(fam),
            "family": dict(_m1b_C.Counter(f"{type(x).__name__}{'' if type(x).__module__.startswith('manim.') else ' (scene)'}"
                                          for x in fam))}


def _m1b_struct(m):
    """Per family member: (id, submobject count, points array copy, family size)."""
    out_ = []
    for x in m.get_family():
        p = x.__dict__.get("points")
        out_.append((id(x), len(x.submobjects), np.array(p, float) if isinstance(p, np.ndarray) else np.zeros((0, 3)),
                     len(x.get_family())))
    return out_


def _m1b_struct_cmp(a, b):
    """Whether the structure (members, submobject counts, point counts) and the points differ, NaN-equal."""
    if a is None or b is None:
        return None
    st = len(a) != len(b) or any(x[1] != y[1] or x[2].shape != y[2].shape for x, y in zip(a, b))
    pts = st or any(_m1b_pts_differ(x[2], y[2]) for x, y in zip(a, b))
    return {"structure": bool(st), "points": bool(pts), "n_before": len(a), "n_after": len(b),
            "pts_before": int(sum(len(x[2]) for x in a)), "pts_after": int(sum(len(x[2]) for x in b))}


# a fade's shift and target_position as passed (CE stores ORIGIN for an absent shift)
_m1b_fade_init = manim.animation.fading._Fade.__init__


def _m1b_fade_init_w(self, *a, **k):
    try:
        self.__dict__["_m1b_given"] = {**{n: (k.get(n) is not None) for n in ("shift", "target_position", "scale")},
                                       "n_mobjects": len(a)}
    except Exception as ex:  # noqa: BLE001
        _m1b_err("fade init", ex)
    return _m1b_fade_init(self, *a, **k)


manim.animation.fading._Fade.__init__ = _m1b_fade_init_w


def _m1b_listed_fade_out(a, leaf):
    """CE's side of the listed removal (mirror-spec.md §2): exact FadeOut, remover, not introducer, no shift or
    target_position passed, scale 1, CE's linear or smooth, lag 0, not reversed, suspending, run time > 0 (CE has no
    elastic run time). Returns (listed now, listed before the narrowing: the same less rate, lag, reverse, suspension
    and run time, which the narrowing added), and the departures from the listed form."""
    dep = []
    if type(a) is not manim.FadeOut:
        dep.append("class")
    if not leaf["remover"]:
        dep.append("not a remover")
    if leaf["introducer"]:
        dep.append("introducer")
    g = leaf.get("given") or {}
    if g.get("shift"):
        dep.append("shift")
    if g.get("target_position") or leaf.get("point_target"):
        dep.append("target_position")
    if "scale" in leaf and leaf["scale"] != 1:
        dep.append("scale")
    before = not dep
    if not (leaf["rate_linear"] or leaf["rate_smooth"]):
        dep.append("rate")
    if leaf["lag_ratio"] != 0:
        dep.append("lag_ratio")
    if leaf["reverse"]:
        dep.append("reverse")
    if not leaf["suspend"]:
        dep.append("suspend_mobject_updating")
    if not (leaf["run_time"] > 0):
        dep.append("run_time")
    return not dep, before, dep


# ---- each leaf's play as one tuple (C3's ruling: _PROVED derived from the goldens, matched by the whole tuple): the
# constructor call as the author wrote it (Animation.__new__ sees it), bound to the class's own signature
_m1b_new = manim.Animation.__new__


def _m1b_new_w(cls, *a, **k):
    inst = _m1b_new(cls, *a, **k)
    try:
        if isinstance(inst, manim.Animation) and "_m1b_call" not in inst.__dict__:
            inst.__dict__["_m1b_call"] = (a, dict(k))
    except Exception as ex:  # noqa: BLE001
        _m1b_err("new", ex)
    return inst


manim.Animation.__new__ = staticmethod(_m1b_new_w)


def _m1b_unwrap(fn):
    """A constructor itself, under admit's idiom wrappers (a closure holding it as `orig`) or a functools wrapper."""
    for _ in range(8):
        cells = dict(zip(getattr(getattr(fn, "__code__", None), "co_freevars", ()), getattr(fn, "__closure__", None) or ()))
        inner = cells["orig"].cell_contents if "orig" in cells else getattr(fn, "__wrapped__", None)
        if not callable(inner):
            break
        fn = inner
    return fn


def _m1b_sigs(cls):
    """(class, signature) of every __init__ along the MRO, nearest first."""
    out_ = []
    for k in cls.__mro__:
        init = k.__dict__.get("__init__")
        if init is None or k is object:
            continue
        try:
            out_.append((k, _m1b_inspect.signature(_m1b_unwrap(init))))
        except (TypeError, ValueError):
            continue
    return out_


def _m1b_same(v, d):
    if v is d:
        return True
    try:
        va, da = np.asarray(v, float), np.asarray(d, float)
        return va.shape == da.shape and bool(np.all((va == da) | (np.isnan(va) & np.isnan(da))))
    except (TypeError, ValueError):
        try:
            return bool(v == d)
        except Exception:  # noqa: BLE001
            return False


def _m1b_params(a):
    """Every constructor argument the author's call gives a value that differs from its default, by name: bound to the
    class's own __init__, and a keyword it passes on (**kwargs) looked up along the MRO; positional mobjects by class.
    None where the call was not seen."""
    call = a.__dict__.get("_m1b_call")
    if call is None:
        return None
    args, kw = call
    sigs = _m1b_sigs(type(a))
    if not sigs:
        return [["<no signature>", None]]
    try:
        ba = sigs[0][1].bind(a, *args, **kw)
    except TypeError as ex:
        return [["<unbound>", str(ex)[:80]]]
    out_ = []
    for name, p in sigs[0][1].parameters.items():
        if name in ("self", "mobject", "methods") or name not in ba.arguments:  # the subject and chain kept apart
            continue
        v = ba.arguments[name]
        if p.kind is p.VAR_POSITIONAL:
            if v:
                out_.append([name, [_m1b_val(x) for x in v]])
        elif p.kind is p.VAR_KEYWORD:
            for kk, vv in v.items():
                d = next((s.parameters[kk].default for _, s in sigs[1:] if kk in s.parameters), _m1b_inspect.Parameter.empty)
                if d is _m1b_inspect.Parameter.empty or not _m1b_same(vv, d):
                    out_.append([kk, _m1b_val(vv) if not callable(vv) else getattr(vv, "__name__", repr(vv)[:40])])
        elif p.default is p.empty or not _m1b_same(v, p.default):
            out_.append([name, _m1b_val(v) if not callable(v) or isinstance(v, manim.Mobject)
                         else getattr(v, "__name__", repr(v)[:40])])
    return out_


def _m1b_tree(m, budget):
    """The subject's exact classes as a tree: a leaf member is its class name, a member with members [name, [...]];
    a scene's class is marked; 400 nodes at most (then "...")."""
    if budget[0] <= 0:
        return "..."
    budget[0] -= 1
    c = type(m).__name__ + ("" if type(m).__module__.startswith("manim.") else " (scene)")
    subs = list(m.__dict__.get("submobjects") or [])
    return [c, [_m1b_tree(s, budget) for s in subs]] if subs else c


def _m1b_default_rate(a):
    for _, sig in _m1b_sigs(type(a)):
        p = sig.parameters.get("rate_func")
        if p is not None and p.default is not p.empty:
            return p.default
    return None


def _m1b_tuple(a, subj):
    rf = getattr(a, "rate_func", None)
    d = _m1b_default_rate(a)
    t = {"play_class": type(a).__name__ + ("" if type(a).__module__.startswith("manim.") else " (scene)"),
         "subject": _m1b_tree(subj, [400]) if isinstance(subj, manim.Mobject) else None,
         "rate": getattr(rf, "__name__", None) or repr(rf)[:40], "rate_default": None if d is None else rf is d,
         "params": _m1b_params(a), "lag_ratio": float(getattr(a, "lag_ratio", 0) or 0),
         "reverse": bool(getattr(a, "reverse_rate_function", False)),
         "suspend": bool(getattr(a, "suspend_mobject_updating", True)),
         "run_time": float(getattr(a, "run_time", 0) or 0)}
    try:
        t["flags"] = [bool(a.is_introducer()), bool(a.is_remover())]
    except Exception:  # noqa: BLE001
        t["flags"] = None
    if hasattr(a, "methods"):
        t["methods"] = [[_m1b_mname(x.method), [_m1b_val(y) for y in x.args],
                         {k: _m1b_val(v) for k, v in sorted(x.kwargs.items())}] for x in a.methods]
    return t


def _m1b_leaf(a, path, chain):
    rf = getattr(a, "rate_func", None)
    leaf = {"path": path, "class": type(a).__name__, "class_manim": type(a).__module__.startswith("manim."),
            "form": _m1b_nearest(a), "mro": _m1b_mro(a), "transform_family": isinstance(a, manim.Transform),
            "rate": getattr(rf, "__name__", None) or repr(rf)[:40],
            "rate_linear": rf is manim.rate_functions.linear, "rate_smooth": rf is manim.rate_functions.smooth,
            "lag_ratio": float(getattr(a, "lag_ratio", 0) or 0),
            "reverse": bool(getattr(a, "reverse_rate_function", False)),
            "suspend": bool(getattr(a, "suspend_mobject_updating", True)),
            "run_time": float(getattr(a, "run_time", 0) or 0),
            "groups": [{"class": type(g).__name__, "rate": getattr(getattr(g, "rate_func", None), "__name__", None),
                        "lag_ratio": float(getattr(g, "lag_ratio", 0) or 0)} for g in chain]}
    try:
        leaf["remover"] = bool(a.is_remover())
    except Exception as ex:  # noqa: BLE001
        leaf["remover"] = None
        _m1b_err("is_remover", ex)
    try:
        leaf["introducer"] = bool(a.is_introducer())
    except Exception as ex:  # noqa: BLE001
        leaf["introducer"] = None
        _m1b_err("is_introducer", ex)
    leaf["morph"] = leaf["form"] in _M1B_MORPH
    if hasattr(a, "shift_vector"):
        leaf.update(shift=_m1b_val(a.shift_vector), scale=float(getattr(a, "scale_factor", 1)),
                    point_target=bool(getattr(a, "point_target", False)), given=a.__dict__.get("_m1b_given"))
    if hasattr(a, "methods"):
        ms = []
        for x in a.methods:
            ms.append({"name": _m1b_mname(x.method), "n_args": len(x.args),
                       "args": [_m1b_val(y) for y in x.args], "args_const_vec": [_m1b_const_vec(y) for y in x.args],
                       "args_real": [_m1b_real(y) for y in x.args], "kwargs": sorted(x.kwargs),
                       "kw": {k: _m1b_val(v) for k, v in x.kwargs.items()}})
        leaf["methods"] = ms
    subj = getattr(a, "mobject", None)
    if leaf["form"] in ("TransformMatchingShapes", "TransformMatchingTex") and getattr(a, "to_remove", None):
        subj = a.to_remove[0]
    leaf["subject"] = _m1b_subject_facts(subj)
    tgt = getattr(a, "target_mobject", None)
    if isinstance(tgt, manim.Mobject):
        leaf["target"] = _m1b_subject_facts(tgt)
    if leaf["remover"] is not None and leaf["introducer"] is not None:
        leaf["listed_removal"], leaf["listed_before"], leaf["departures"] = _m1b_listed_fade_out(a, leaf)
    try:
        leaf["tuple"] = _m1b_tuple(a, subj)
    except Exception as ex:  # noqa: BLE001
        _m1b_err("tuple", ex)
    return leaf, subj


def _m1b_walk(a, path, chain, out_):
    if type(a).__name__ in _M1B_COMPOSITION and type(a).__module__.startswith("manim.") and getattr(a, "animations", None):
        out_.append(("group", a, path, chain))
        for i, x in enumerate(a.animations):
            _m1b_walk(x, path + [i], chain + [a], out_)
    else:
        out_.append(("leaf", a, path, chain))


_m1b_begin = manim.Scene.begin_animations
_m1b_play = manim.Scene.play


def _m1b_play_w(self, *a, **k):
    M1B["play"] += 1
    rec = {"play": M1B["play"], "admit_play": S.get("play"), "frame0": S.get("frame"), "line": None, "leaves": [],
           "play_kwargs": {kk: (getattr(v, "__name__", None) if callable(v) else _m1b_val(v)) for kk, v in k.items()},
           "groups": []}
    M1B["cur"] = rec
    try:
        return _m1b_play(self, *a, **k)
    finally:
        try:
            rec["frame1"] = S.get("frame")
            for lf, m, pre, post in rec.pop("_hits", []):
                lf["struct_end"] = _m1b_struct_cmp(pre, _m1b_struct(m))
            if len(M1B["plays"]) < _M1B_CAP:
                M1B["plays"].append(rec)
        except Exception as ex:  # noqa: BLE001
            _m1b_err("play end", ex)
        M1B["cur"] = None


def _m1b_begin_w(self):
    rec, walked, pre = M1B.get("cur"), [], []
    try:
        if rec is not None:
            rec["line"] = _m1b_site()
            for i, x in enumerate(self.animations or []):
                _m1b_walk(x, [i], [], walked)
            for kind, an, path, chain in walked:
                if kind == "group":
                    rec["groups"].append({"path": path, "class": type(an).__name__, "lag_ratio":
                                          float(getattr(an, "lag_ratio", 0) or 0), "n": len(an.animations)})
                    continue
                lf, subj = _m1b_leaf(an, path, chain)
                rec["leaves"].append(lf)
                if isinstance(subj, manim.Mobject) and (lf["morph"] or (lf.get("remover") is not False
                                                                         and not lf.get("listed_removal"))):
                    pre.append((lf, subj, _m1b_struct(subj)))
                    M1B["alive"].append(subj)
                    lf["subject_ids"] = [id(y) for y in subj.get_family()][:2000]
    except Exception as ex:  # noqa: BLE001
        _m1b_err("begin pre", ex)
    r = _m1b_begin(self)
    try:
        hits = []
        for lf, subj, st in pre:
            post = _m1b_struct(subj)
            lf["struct_begin"] = _m1b_struct_cmp(st, post)
            hits.append((lf, subj, st, post))
            for x in subj.get_family():  # the subject's members as authored (pre-begin), for the read checks
                M1B["subj"].setdefault(id(x), (rec["play"], lf["path"], "M" if lf["morph"] else "R",
                                               next((s for s in st if s[0] == id(x)), None)))
                M1B["alive"].append(x)
        if rec is not None:
            rec["_hits"] = hits
    except Exception as ex:  # noqa: BLE001
        _m1b_err("begin post", ex)
    return r


_m1b_play_w.__name__ = "play"  # CE names the method in its run-time error, which admit records
manim.Scene.play = _m1b_play_w
manim.Scene.begin_animations = _m1b_begin_w
_m1b_reset_inner = reset


def reset(name):  # noqa: F811
    _m1b_reset_inner(name)
    _m1b_reset()


_m1b_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    _m1b_emit_inner(err, cls)
    out.write(json.dumps({"t": "m1b", "rev": "M1b leaf facts and play tuples, CE-side; matched offline against the head named", "scene": S["name"],
                          "error": err, "plays": M1B["plays"], "n_plays": M1B["play"],
                          "sreads": M1B.get("sreads_out", []), "errors": dict(M1B["errors"])}, default=str) + "\n")
    out.flush()


_m1b_reset()
