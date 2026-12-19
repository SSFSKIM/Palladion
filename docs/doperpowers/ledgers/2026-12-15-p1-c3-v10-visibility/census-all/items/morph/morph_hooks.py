# ---- M1 for V10 (C3, 2026-12-17): V5's morph branch (c3/v5-morph-after-write 3bf613cf3), its mirror spec's P1–P4
# (python/palladion/morph/morphing.py at 3bf613cf3), decided on the release's state. Inserted after ratio_hooks.py, whose
# alignment tags it reads: R["faded"] (Manim's faded copies, `add_n_more_submobjects`), R["copy_of"] (target_copy's
# members to the target's), R["pre_paint"], R["leaves"] and `_r_alpha`. Record-only; every failure is counted in
# MR["errors"], never raised.
#   gate  `_check_as` 640 with `_opacity_plan` 525 and `_equal_when_it_starts` 1147: a pair (Animation
#         .get_all_families_zipped after begin) one of whose ends is a faded copy and the other not. The spec's (b), an
#         end at a node opacity a fade left other than the other end's, CE cannot reach (a completed FadeIn leaves 1, and
#         FadeIn/FadeOut write paint), so the gate is (a) alone.
#   P1    `_check_overshoot` 765/789: the morph's own rate_func is none of LIBRARY_RATES' 33 functions (identity).
#   P2    the same, 801: the rate is one of the 7 rates proved only within 2^-30 of 0..1.
#   P3    `_check_paint` 724/761: an updater writes an end's fill or stroke opacity before its sample (the source at the
#         morph's start, the target before its end).
#   P4    the width block 693-711/706: both ends' authored stroke width 0, some end's stroke alpha nonzero, and an end's
#         width at its sample made nonzero by an updater reaching it, or for the target by a writer during the morph.
# Morphs: Transform, ReplacementTransform, TransformFromCopy, Clockwise/CounterclockwiseTransform, Restore, MoveToTarget,
# ApplyMethod (an author's subclass by its first Manim class), and the morphs a TransformMatching* plays. Not `.animate`
# (CE's _MethodAnimation), which Palladion does not build as a Morphing.
# Updater writes: each Mobject.update of an object with updaters compares its family's (fill alpha, stroke alpha, stroke
# width) before and after; a member's first change keeps the value before it as the authored one.
# Main wrong / right per the spec's section 4, from the sub-alphas CE gave each gated pair (Transform
# .interpolate_submobject), in CE's own frame (TransformFromCopy's interpolate(1 - alpha) included).
import manim.utils.rate_functions as _M_RF  # noqa: E402

MR = {}
_M_EXACT = ("linear", "smooth", "slow_into", "double_smooth", "there_and_back", "there_and_back_with_pause",
            "lingering", "ease_in_sine", "ease_in_out_sine", "ease_in_quad", "ease_out_quad", "ease_in_out_quad",
            "ease_in_cubic", "ease_out_cubic", "ease_in_out_cubic", "ease_in_quart", "ease_out_quart",
            "ease_in_out_quart", "ease_in_quint", "ease_out_quint", "ease_in_out_quint", "ease_in_circ",
            "ease_in_out_circ", "ease_in_bounce", "ease_out_bounce", "ease_in_out_bounce")
_M_NONEXACT = ("smoothstep", "smootherstep", "smoothererstep", "rush_into", "rush_from", "exponential_decay",
               "ease_out_sine")
_M_RATES = {}
for _n in _M_EXACT + _M_NONEXACT:
    _f = getattr(_M_RF, _n, None)
    if _f is not None:
        _M_RATES[id(_f)] = (_n, _n in _M_NONEXACT, _f)
_M_MISSING = [n for n in _M_EXACT + _M_NONEXACT if getattr(_M_RF, n, None) is None]
_M_MORPHS = _RATIO_MORPHS | {"Restore", "MoveToTarget", "ApplyMethod"}
_M_CAP = 50
_M_VIS = 1 / 255


def _m_reset():
    MR.clear()
    MR.update(upd={}, gated={}, morphs=0, gated_morphs=0, gated_pairs=0, fires=C.defaultdict(list), counts=C.Counter(),
              split=C.defaultdict(C.Counter), rates=C.Counter(), errors=C.Counter(), alive=[],
              frozen_waits=0, frozen_upd_waits=0, frozen_upd_mobs=0, frozen_sites=[])


def _m_err(where, ex):
    MR["errors"][where + " " + type(ex).__name__] += 1


def _m_form(a):
    for c in type(a).__mro__:
        if c.__module__.startswith("manim."):
            return c.__name__
    return type(a).__name__


def _m_site():
    """The author's line of the play: the first work-tree frame that is not a Scene's own play or wait (an author's
    override of them, as in a style.py base class, sends on to its caller)."""
    f, first = sys._getframe(2), None
    while f is not None:
        if _scene_code(f):
            here = f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
            if f.f_code.co_name in ("play", "wait") and isinstance(f.f_locals.get("self"), manim.Scene):
                first = first or here
            else:
                return here
        f = f.f_back
    return first or "?"


# ---- updater writes of paint and stroke width
_m_update = manim.Mobject.update


def _m_update_w(self, dt=0, recursive=True):
    if not self.updaters or self.updating_suspended:
        return _m_update(self, dt, recursive)
    try:
        before = {id(x): _r_alpha(x) for x in self.get_family()}
    except Exception as ex:  # noqa: BLE001
        _m_err("upd pre", ex)
        before = None
    r = _m_update(self, dt, recursive)
    if before is not None:
        try:
            for x in self.get_family():
                b, a = before.get(id(x)), _r_alpha(x)
                if b is None or a is None or a == b:
                    continue
                u = MR["upd"].get(id(x))
                if u is None:
                    u = MR["upd"][id(x)] = {"m": x, "auth": b, "first": {}}
                for k, ch in enumerate(("fill", "stroke", "width")):
                    if a[k] != b[k]:
                        u["first"].setdefault(ch, S["frame"])
        except Exception as ex:  # noqa: BLE001
            _m_err("upd post", ex)
    return r


manim.Mobject.update = _m_update_w

# ---- the sub-alphas CE gives each gated pair
_m_interp = manim.Transform.interpolate_submobject


def _m_interp_w(self, submobject, starting_submobject, target_copy, alpha, *a, **k):
    g = MR["gated"].get(id(self))
    if g is not None:
        p = g["pairs"].get(id(submobject))
        if p is not None and len(p["a"]) < 4096:
            try:
                p["a"].add(round(float(alpha), 12))
            except Exception as ex:  # noqa: BLE001
                _m_err("alpha", ex)
    return _m_interp(self, submobject, starting_submobject, target_copy, alpha, *a, **k)


manim.Transform.interpolate_submobject = _m_interp_w


def _m_paint(x):
    v = R["pre_paint"].get(id(x)) if id(x) in R["pre_paint"] else None
    return v if v is not None else _r_alpha(x)


def _m_register(scene, q, line):
    for a, s0, e0, chain in R.get("leaves", []):
        form = _m_form(a)
        if form not in _M_MORPHS or not isinstance(getattr(a, "mobject", None), manim.Mobject):
            continue
        MR["morphs"] += 1
        tfc = form == "TransformFromCopy"
        pairs = {}
        for mm, sm, em in a.get_all_families_zipped():
            fs, ft = id(mm) in R["faded"], id(em) in R["faded"]
            if fs == ft or not (len(sm.__dict__.get("points", ())) or len(em.__dict__.get("points", ()))):
                continue
            As, At = _r_alpha(sm), _r_alpha(em)
            if As is None or At is None:
                continue
            so = R["faded"].get(id(mm), mm)  # CE's s side: a.mobject's member (a faded copy's original)
            to = R["faded"].get(id(em), em)
            to = R["copy_of"].get(id(to), to)  # CE's t side: the target's member target_copy copies
            Xs = _m_paint(so) if fs else As
            Xt = _r_alpha(to) if ft else At
            if Xs is None or Xt is None:
                continue
            pairs[id(mm)] = {"As": As, "At": At, "Xs": Xs, "Xt": Xt, "so": so, "to": to, "fs": fs, "ft": ft,
                             "s_at": "end" if tfc else "start", "t_at": "start" if tfc else "end",
                             "w0": {id(so): _r_alpha(so), id(to): _r_alpha(to)}, "a": set()}
            MR["alive"].extend((mm, so, to))
        if not pairs:
            continue
        MR["gated_morphs"] += 1
        MR["gated_pairs"] += len(pairs)
        rate = getattr(a, "rate_func", None)
        hit = _M_RATES.get(id(rate))
        rname = hit[0] if hit is not None and hit[2] is rate else None
        shown = getattr(rate, "__name__", type(rate).__name__)
        MR["rates"][rname or ("other: " + shown)] += 1
        MR["gated"][id(a)] = {"a": a, "q": q, "frame": S["frame"], "line": line, "form": form, "rate": rname,
                              "rate_shown": shown, "nonexact": bool(hit and hit[1] and rname), "pairs": pairs}
        MR["alive"].append(a)


def _m_lerp(a, s, t):
    return (1 - a) * s + a * t


def _m_clamp(v):
    return 0.0 if v < 0 else 1.0 if v > 1 else v


def _m_channels(p):
    out = [0]
    if p["As"][2] != 0 or p["At"][2] != 0:  # a stroke of width 0 at both ends draws nothing
        out.append(1)
    return out


def _m_p1_wrong(p):
    """Main draws clamp01(α/L)·clamp01(L) (frame_snapshot.cpp:617/:621/:623, the factor emitted and composed unclamped),
    CE clamp01(α). For a faded source copy this is V5's `a > 1` and `min(a·Xt, 1) − L ≥ 1/255`, for a faded target copy
    `a < 0` and `min((1 − a)·Xs, 1) − L ≥ 1/255` (an L below 0 included: main draws 0 there)."""
    for ch in _m_channels(p):
        a_s, a_t = (0.0 if p["fs"] else p["As"][ch]), (0.0 if p["ft"] else p["At"][ch])
        xs, xt = p["Xs"][ch], p["Xt"][ch]
        if xs == 0 and xt == 0:
            continue
        for a in p["a"]:
            al, L = _m_lerp(a, a_s, a_t), _m_lerp(a, xs, xt)
            if abs(L) < 1e-15:
                return True, f"pole at a={a:.4g}"
            off = abs(_m_clamp(al) - _m_clamp(al / L) * _m_clamp(L))
            if off >= _M_VIS:
                return True, f"a={a:.4g} {('fill', 'stroke')[ch]} off by {off:.3g}"
    return False, None


def _m_written(obj, chans, upto, strict):
    u = MR["upd"].get(id(obj))
    if u is None:
        return None
    for ch in chans:
        fr = u["first"].get(ch)
        if fr is not None and (fr < upto if strict else fr <= upto):
            return u
    return None


def _m_p3(p, s, t):
    if s["act"] is None or t["act"] is None:
        return None, "paint unread"
    chans = _m_channels(p)
    if not any(s["act"][ch] * t["auth"][ch] != s["auth"][ch] * t["act"][ch] for ch in chans):
        return False, "the ratio is kept"
    if not p["a"]:
        return None, "no frame seen"
    for ch in chans:
        xs_a, xt_a, xs_c, xt_c = s["auth"][ch], t["auth"][ch], s["act"][ch], t["act"][ch]
        a_s_auth, a_t_auth = (0.0 if p["fs"] else xs_a), (0.0 if p["ft"] else xt_a)
        a_s, a_t = (0.0 if p["fs"] else p["As"][ch]), (0.0 if p["ft"] else p["At"][ch])
        for a in p["a"]:
            L_auth, L_act, al = _m_lerp(a, xs_a, xt_a), _m_lerp(a, xs_c, xt_c), _m_lerp(a, a_s, a_t)
            if abs(L_auth) < 1e-15:
                return True, "pole"
            drawn = _m_clamp(_m_lerp(a, a_s_auth, a_t_auth) / L_auth) * _m_clamp(L_act)
            if abs(drawn - _m_clamp(al)) >= _M_VIS:
                return True, f"a={a:.4g} {('fill', 'stroke')[ch]} off by {abs(drawn - _m_clamp(al)):.3g}"
    return False, "below 1/255 at every frame"


def _m_decide(g, end_frame):
    """Which of P1–P4 the gated morph fires: {id: (main wrong True / False / None for unsplit, why)}."""
    out = {}
    pairs = list(g["pairs"].values())
    if g["rate"] is None:
        wrong, why = (False, None) if any(p["a"] for p in pairs) else (None, "no frame seen")
        for p in pairs:
            w, why_ = _m_p1_wrong(p)
            if w:
                wrong, why = True, why_
                break
        out["P1"] = (wrong, why)
    elif g["nonexact"]:
        pole = any(0 < min(p["Xs"][ch], p["Xt"][ch]) <= 2 ** -30 * max(p["Xs"][ch], p["Xt"][ch])
                   for p in pairs for ch in _m_channels(p))
        out["P2"] = (pole, "a paint alpha near 0 at one end" if pole else None)
    start = g["frame"]
    p3 = p4 = None
    for p in pairs:
        sides = []
        for obj, at, faded in ((p["so"], p["s_at"], p["fs"]), (p["to"], p["t_at"], p["ft"])):
            upto, strict = (start, False) if at == "start" else (end_frame, True)
            act = p["w0"][id(obj)] if at == "start" else _r_alpha(obj)
            u = MR["upd"].get(id(obj))
            sides.append({"at": at, "act": act, "auth": u["auth"] if u is not None else act,
                          "paint_upd": _m_written(obj, ("fill", "stroke"), upto, strict),
                          "width_upd": _m_written(obj, ("width",), upto, strict), "w_begin": p["w0"][id(obj)]})
        s, t = sides
        if p3 is None and (s["paint_upd"] or t["paint_upd"]):
            p3 = _m_p3(p, s, t)
        if p4 is None and s["auth"] is not None and t["auth"] is not None and s["auth"][2] == 0 \
                and t["auth"][2] == 0 and (p["Xs"][1] != 0 or p["Xt"][1] != 0):
            given = [x for x in (s, t) if x["act"] is not None and x["act"][2] != 0 and (
                x["width_upd"] or (x["at"] == "end" and x["w_begin"] is not None and x["w_begin"][2] != x["act"][2]))]
            if given:
                vis = any(x["act"][1] != 0 for x in given)
                differ = s["act"] is not None and t["act"] is not None and \
                    s["act"][1] * t["act"][0] != s["act"][0] * t["act"][1]
                p4 = (bool(vis and differ), f"width {given[0]['act'][2]:.3g} at the {given[0]['at']}")
    if p3 is not None:
        out["P3"] = p3
    if p4 is not None:
        out["P4"] = p4
    return out


_m_begin_inner = manim.Scene.begin_animations


def _m_begin_w(self):
    r = _m_begin_inner(self)
    try:
        _m_register(self, S["play"], _m_site())
    except Exception as ex:  # noqa: BLE001
        _m_err("register", ex)
    return r


manim.Scene.begin_animations = _m_begin_w
_m_play_inner = manim.Scene.play


def _m_play_w(self, *a, **k):
    MR["gated"] = {}
    try:
        return _m_play_inner(self, *a, **k)
    finally:
        try:
            for g in MR["gated"].values():
                for pid, (wrong, why) in _m_decide(g, S["frame"]).items():
                    MR["counts"][pid] += 1
                    MR["split"][pid]["wrong" if wrong else "right" if wrong is False else "unsplit"] += 1
                    if len(MR["fires"][pid]) < _M_CAP:
                        MR["fires"][pid].append({"play": g["q"], "frame": g["frame"], "line": g["line"],
                                                 "class": g["form"], "rate": g["rate"] or g["rate_shown"],
                                                 "gated_pairs": len(g["pairs"]), "main_wrong": wrong, "why": why})
        except Exception as ex:  # noqa: BLE001
            _m_err("decide", ex)
        MR["gated"] = {}


manim.Scene.play = _m_play_w

# ---- the gap in P3/P4: a Wait CE freezes (no time-based updater anywhere, scene.py:423-434) runs no updater, so a
# non-time-based updater's write there is never seen. Count such Waits: frozen, with some family member carrying a
# non-time-based updater, not suspended.
import inspect as _m_inspect  # noqa: E402

_m_compile = manim.Scene.compile_animation_data


def _m_nondt(u):
    try:
        return "dt" not in _m_inspect.signature(u).parameters
    except Exception:  # noqa: BLE001
        return False


def _m_compile_w(self, *a, **k):
    r = _m_compile(self, *a, **k)
    try:
        an = self.animations
        if r is None and an and len(an) == 1 and isinstance(an[0], manim.Wait) and an[0].is_static_wait:
            MR["frozen_waits"] += 1
            n = sum(1 for m in self.get_mobject_family_members()
                    if m.updaters and not m.updating_suspended and any(_m_nondt(u) for u in m.updaters))
            if n:
                MR["frozen_upd_waits"] += 1
                MR["frozen_upd_mobs"] += n
                if len(MR["frozen_sites"]) < _M_CAP:
                    MR["frozen_sites"].append({"play": S["play"], "frame": S["frame"], "line": _m_site(),
                                               "mobs": n})
    except Exception as ex:  # noqa: BLE001
        _m_err("frozen wait", ex)
    return r


manim.Scene.compile_animation_data = _m_compile_w
_m_reset_inner = reset


def reset(name):  # noqa: F811
    _m_reset_inner(name)
    _m_reset()


_m_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    _m_emit_inner(err, cls)
    out.write(json.dumps({"t": "morph", "scene": S["name"], "error": err, "morphs": MR["morphs"],
                          "gated_morphs": MR["gated_morphs"], "gated_pairs": MR["gated_pairs"],
                          "counts": dict(MR["counts"]), "split": {k: dict(v) for k, v in MR["split"].items()},
                          "fires": dict(MR["fires"]), "rates": dict(MR["rates"]), "missing_rates": _M_MISSING,
                          "upd_written": len(MR["upd"]), "frozen_waits": MR["frozen_waits"],
                          "frozen_upd_waits": MR["frozen_upd_waits"], "frozen_upd_mobs": MR["frozen_upd_mobs"],
                          "frozen_sites": MR["frozen_sites"], "errors": dict(MR["errors"])}, default=str) + "\n")
    out.flush()


_m_reset()
