# ---- M1 for V10 and V3 (C3, 2026-12-17): a restoring remover inside a group, CE side only; measured (census mirror),
# each scene at its own fps. At each play's begin (self.animations final): every leaf with its real interval in play
# time, through each group's anims_with_timings, its group time mapped back to real time over the group's own real
# interval through the group's rate_func (linear: scaled by interval / max_end_time), recursively. Groups are
# AnimationGroup and its subclasses except the TransformMatching forms, which are leaves. A restoring remover is a leaf
# nested in a group whose class (for a ChangeSpeed, its wrapped animation's) has FadeOut, ShowPassingFlash,
# FadeTransform, FadeTransformPieces or TransformMatchingShapes in its MRO, and whose is_remover() is True. For each
# one, the record keeps: whether it ends before its outermost group ends (and before its own group ends); (a) the
# group's other leaves whose families meet its subject's family and that run past its end; the other top-level
# animations of the play that do, apart; (b) the first later play with a leaf whose family meets it, and every later
# author scene.add of a mobject whose family meets it. Families are matched by ids, with every member held so no id is
# reused. Record-only: nothing here decides admission; failures are counted in RR["errors"].
RR = {}
_RR_EPS = 1e-9
_RR_NAMES = ("FadeOut", "ShowPassingFlash", "FadeTransform", "FadeTransformPieces", "TransformMatchingShapes")
_RR_CAP = 40


def _rr_reset():
    RR.clear()
    RR.update(removers=[], watch=[], hold=[], n_plays=0, n_nested_listed=0, errors=C.Counter())


def _rr_names(a):
    return [c.__name__ for c in type(a).__mro__]


def _rr_site(depth=2):
    f = sys._getframe(depth)
    while f is not None:
        if _scene_code(f) and f.f_code.co_name not in ("play", "wait"):
            return f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


def _rr_mark(init):
    def w(self, *a, **k):
        try:
            if "_rr_site" not in self.__dict__:
                self.__dict__["_rr_site"] = _rr_site(2)
        except Exception as ex:  # noqa: BLE001
            RR["errors"]["site " + type(ex).__name__] += 1
        return init(self, *a, **k)
    return w


manim.Animation.__init__ = _rr_mark(manim.Animation.__init__)
manim.AnimationGroup.__init__ = _rr_mark(manim.AnimationGroup.__init__)


def _rr_inv(rf, x):
    """The least alpha in [0, 1] with rf(alpha) >= x, by bisection (rf checked non-decreasing first)."""
    lo, hi = 0.0, 1.0
    if float(rf(lo)) >= x:
        return lo
    for _ in range(64):
        mid = (lo + hi) / 2
        if float(rf(mid)) >= x:
            hi = mid
        else:
            lo = mid
    return hi


def _rr_walk(a, s, e, groups, path, out_):
    names = _rr_names(a)
    if isinstance(a, manim.AnimationGroup) and "TransformMatchingAbstractBase" not in names:
        awt = getattr(a, "anims_with_timings", None)
        met = float(getattr(a, "max_end_time", 0) or 0)
        if awt is None or not len(awt):
            return
        rf = getattr(a, "rate_func", None)
        rname = getattr(rf, "__name__", str(rf))
        warp = met > 0 and e - s > 0 and rf is not None and rname != "linear"
        if warp:
            vals = [float(rf(i / 200)) for i in range(201)]
            if not all(vals[i + 1] >= vals[i] - 1e-12 for i in range(200)):
                RR["errors"]["group rate not monotonic (linear used)"] += 1
                warp = False

        def real(x):
            if met <= 0:
                return s
            return s + (e - s) * (_rr_inv(rf, x / met) if warp else x / met)

        g = groups + [{"cls": type(a).__name__, "site": a.__dict__.get("_rr_site", "?"), "start": s, "end": e,
                       "rate": rname, "lag_ratio": float(getattr(a, "lag_ratio", 0) or 0), "max_end_time": met,
                       "run_time": float(getattr(a, "run_time", 0) or 0), "n": len(awt)}]
        for i, row in enumerate(awt):
            _rr_walk(row["anim"], real(float(row["start"])), real(float(row["end"])), g, path + [i], out_)
        return
    m = getattr(a, "mobject", None)
    inner = getattr(a, "anim", None) if "ChangeSpeed" in names else None
    if inner is not None and isinstance(inner, manim.AnimationGroup):
        RR["errors"]["ChangeSpeed over a group (not walked)"] += 1
    test = _rr_names(inner) if inner is not None else names
    listed = [n for n in _RR_NAMES if n in test]
    try:
        rem = bool(a.is_remover())
    except Exception:  # noqa: BLE001
        rem = None
    try:
        rem_inner = bool(inner.is_remover()) if inner is not None else None
    except Exception:  # noqa: BLE001
        rem_inner = None
    fam = list(m.get_family()) if isinstance(m, manim.Mobject) else []
    out_.append({"a": a, "cls": type(a).__name__, "inner": type(inner).__name__ if inner is not None else None,
                 "listed": listed, "remover": rem, "remover_inner": rem_inner, "mob": m,
                 "mob_cls": type(m).__name__ if m is not None else None, "start": s, "end": e, "groups": groups,
                 "path": path, "fam": fam, "ids": {id(x) for x in fam}, "site": a.__dict__.get("_rr_site", "?")})


def _rr_rel(m_leaf, ids_leaf, subj, ids_subj):
    if m_leaf is subj:
        return "same"
    if id(subj) in ids_leaf:
        return "holds it"
    if id(m_leaf) in ids_subj:
        return "a member of it"
    return "families meet"


def _rr_frames(s, e, fps, n, b):
    """The play's frames k (time k/fps, k < n) inside [s, e], as play frames and scene frames (b + k)."""
    ks = [k for k in range(n) if s - _RR_EPS <= k / fps <= e + _RR_EPS]
    return [ks[0], ks[-1], b + ks[0], b + ks[-1]] if ks else None


_rr_begin = manim.Scene.begin_animations


def _rr_begin_w(self):
    RR["n_plays"] += 1
    try:
        q, b = S["play"], S["frame"]
        fps = float(manim.config.frame_rate)
        dur = float(self.get_run_time(self.animations)) if self.animations else 0.0
        n = len(np.arange(0, dur, 1 / fps))
        line = _rr_site(2)
        leaves, tops = [], []
        for t, a in enumerate(self.animations or []):
            k0 = len(leaves)
            _rr_walk(a, 0.0, float(getattr(a, "run_time", 0) or 0), [], [t], leaves)
            tops.append((t, k0, len(leaves)))
        top_of = {}
        for t, k0, k1 in tops:
            for k in range(k0, k1):
                top_of[k] = t
        # (b) for the removers of earlier plays: the first later play with a leaf whose family meets the subject's
        for w in RR["watch"]:
            if w["later_play"] is not None:
                w["later_plays"] += any(L["ids"] & w["ids"] for L in leaves)
                continue
            for L in leaves:
                if L["ids"] & w["ids"]:
                    w["later_play"] = {"play": q, "line": line, "frame": b, "leaf": L["cls"], "leaf_site": L["site"],
                                       "subject": L["mob_cls"],
                                       "relation": _rr_rel(L["mob"], L["ids"], w["subj"], w["ids"])}
                    w["later_plays"] = 1
                    break
        for i, L in enumerate(leaves):
            if not L["groups"] or not L["listed"]:
                continue
            RR["n_nested_listed"] += 1
            restoring = L["remover"] is True
            outer, own = L["groups"][0], L["groups"][-1]
            rec = {"play": q, "line": line, "play_frame": b, "fps": fps, "play_duration": dur, "play_frames": n,
                   "leaf": L["cls"], "inner": L["inner"], "listed": L["listed"], "is_remover": L["remover"],
                   "inner_is_remover": L["remover_inner"], "restoring": restoring, "leaf_site": L["site"],
                   "path": L["path"], "subject": L["mob_cls"], "subject_family": len(L["fam"]),
                   "groups": L["groups"], "interval": [L["start"], L["end"]],
                   "frames": _rr_frames(L["start"], L["end"], fps, n, b),
                   "outer_group_end": outer["end"], "own_group_end": own["end"],
                   "ends_before_outer": L["end"] < outer["end"] - _RR_EPS,
                   "ends_before_own": L["end"] < own["end"] - _RR_EPS,
                   "gap_frames_to_outer_end": [k for k in range(n) if L["end"] + _RR_EPS < k / fps < outer["end"] - _RR_EPS],
                   "siblings_after": [], "others_after": []}
            g = rec["gap_frames_to_outer_end"]
            rec["gap_frames_to_outer_end"] = [len(g), g[0], g[-1], b + g[0], b + g[-1]] if g else [0]
            if restoring and rec["ends_before_outer"]:
                for j, M in enumerate(leaves):
                    if j == i or M["a"] is L["a"] or not (M["ids"] & L["ids"]) or M["end"] <= L["end"] + _RR_EPS:
                        continue
                    row = {"leaf": M["cls"], "subject": M["mob_cls"], "site": M["site"], "path": M["path"],
                           "relation": _rr_rel(M["mob"], M["ids"], L["mob"], L["ids"]),
                           "interval": [M["start"], M["end"]], "frames": _rr_frames(M["start"], M["end"], fps, n, b),
                           "starts_after_its_end": M["start"] >= L["end"] - _RR_EPS}
                    same = top_of[j] == top_of[i]
                    if same:
                        common = 0
                        while (common < min(len(M["path"]), len(L["path"])) - 1
                               and M["path"][common] == L["path"][common]):
                            common += 1
                        row["common_group"] = L["groups"][common - 1]["cls"] if common >= 1 else None
                        row["common_group_depth"] = common
                    lst = rec["siblings_after"] if same else rec["others_after"]
                    if len(lst) < _RR_CAP:
                        lst.append(row)
                w = {"subj": L["mob"], "ids": L["ids"], "play": q, "later_play": None, "later_plays": 0, "adds": [],
                     "rec": rec}
                RR["hold"].append(L["fam"])
                RR["watch"].append(w)
            if len(RR["removers"]) < 400:
                RR["removers"].append(rec)
            else:
                RR["errors"]["removers past the cap"] += 1
    except Exception as ex:  # noqa: BLE001
        RR["errors"]["begin " + type(ex).__name__] += 1
    return _rr_begin(self)


manim.Scene.begin_animations = _rr_begin_w
_rr_add = manim.Scene.add


def _rr_add_w(self, *mobjects):
    try:
        if RR["watch"] and _caller_is_author(self, name="add"):
            line = _rr_site(2)
            for m in mobjects:
                if not isinstance(m, manim.Mobject):
                    continue
                ids = {id(x) for x in m.get_family()}
                for w in RR["watch"]:
                    if ids & w["ids"] and len(w["adds"]) < _RR_CAP:
                        w["adds"].append({"line": line, "frame": S["frame"], "after_play": S["play"] - 1,
                                          "inplay": bool(S.get("inplay")), "added": type(m).__name__,
                                          "relation": _rr_rel(m, ids, w["subj"], w["ids"])})
    except Exception as ex:  # noqa: BLE001
        RR["errors"]["add " + type(ex).__name__] += 1
    return _rr_add(self, *mobjects)


manim.Scene.add = _rr_add_w
_rr_reset_inner = reset


def reset(name):  # noqa: F811
    _rr_reset_inner(name)
    _rr_reset()


_rr_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    _rr_emit_inner(err, cls)
    for w in RR["watch"]:
        w["rec"]["later_play"] = w["later_play"]
        w["rec"]["later_plays"] = w["later_plays"]
        w["rec"]["later_adds"] = w["adds"]
    out.write(json.dumps({"t": "rr", "scene": S["name"], "error": err, "plays": RR["n_plays"],
                          "nested_listed_leaves": RR["n_nested_listed"], "removers": RR["removers"],
                          "errors": dict(RR["errors"])}, default=str) + "\n")
    out.flush()


_rr_reset()
