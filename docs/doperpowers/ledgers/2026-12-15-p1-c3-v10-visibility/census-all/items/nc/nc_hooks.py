# ---- M1 for V10 (C3, 2026-12-17): nested co-write, V3's census-mirror predicate (v3 scratch
# nested-cowrite-mirror-spec.md), CE side only. At each play's begin (self.animations final, after compile), every leaf
# with its real interval in play time (a group's members through anims_with_timings, scaled by run_time /
# max_end_time, recursively); whole-style writers (Transform and subclasses, _MethodAnimation, Write,
# DrawBorderThenFill, Unwrite; not TransformFromCopy, FocusOn, copies or new shapes); a pair flagged when the two
# writers' families intersect, their intervals overlap by more than 1e-9 and one of them is nested in a group below the
# play. Pairs of two top-level writers (the flat form) are counted apart; pairs with a points-only writer (ShowPartial
# forms, MoveAlongPath, Homotopy, Rotating) are a second bucket. Record-only; failures counted in NC["errors"].
NC = {}
_NC_EPS = 1e-9
_NC_NOT_WRITERS = ("TransformFromCopy", "FocusOn")


def _nc_reset():
    NC.clear()
    NC.update(play=0, flagged=[], flat=0, flat_plays=0, points_only=0, points_plays=0, errors=C.Counter(), alive=[])


def _nc_kind(a):
    """'whole', 'points' or None for a leaf."""
    names = {c.__name__ for c in type(a).__mro__}
    if names & set(_NC_NOT_WRITERS) or isinstance(a, manim.Wait):
        return None
    if isinstance(a, (manim.Transform, manim.DrawBorderThenFill)):
        return "whole"
    if isinstance(a, (manim.ShowPartial, manim.MoveAlongPath, manim.Homotopy, manim.Rotating)):
        return "points"
    return None


def _nc_leaves(a, start, end, nested, path, out_):
    if isinstance(a, manim.AnimationGroup):
        awt = getattr(a, "anims_with_timings", None)
        met = float(getattr(a, "max_end_time", 0) or 0)
        scale = (float(a.run_time) / met) if met > 0 else 1.0
        if awt is None or not len(awt):
            return
        for i, row in enumerate(awt):
            _nc_leaves(row["anim"], start + float(row["start"]) * scale, start + float(row["end"]) * scale, True,
                       path + [type(a).__name__], out_)
        return
    m = getattr(a, "mobject", None)
    if not isinstance(m, manim.Mobject):
        return
    kind = _nc_kind(a)
    if kind is None:
        return
    out_.append({"a": a, "cls": type(a).__name__, "mob": m, "mob_cls": type(m).__name__, "start": start, "end": end,
                 "nested": nested, "path": path, "kind": kind, "order": len(out_),
                 "fam": {id(x) for x in m.get_family()}})


def _nc_site():
    f = sys._getframe(2)
    while f is not None:
        if _scene_code(f) and f.f_code.co_name not in ("play", "wait"):
            return f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


_nc_begin = manim.Scene.begin_animations


def _nc_begin_w(self):
    NC["play"] += 1
    try:
        leaves = []
        for a in self.animations or []:
            _nc_leaves(a, 0.0, float(getattr(a, "run_time", 0) or 0), False, [], leaves)
        pairs, flat, pts = [], 0, 0
        for i in range(len(leaves)):
            for j in range(i + 1, len(leaves)):
                A, B = leaves[i], leaves[j]
                if A["mob"] is B["mob"] and A["a"] is B["a"]:
                    continue
                if not (A["fam"] & B["fam"]):
                    continue
                if min(A["end"], B["end"]) - max(A["start"], B["start"]) <= _NC_EPS:
                    continue
                if A["kind"] != "whole" or B["kind"] != "whole":
                    if A["nested"] or B["nested"]:
                        pts += 1
                    continue
                if not (A["nested"] or B["nested"]):
                    flat += 1
                    continue
                late, early = (B, A) if B["order"] > A["order"] else (A, B)
                pairs.append({"writers": [[w["cls"], w["mob_cls"], round(w["start"], 6), round(w["end"], 6),
                                           w["order"], w["nested"], "/".join(w["path"])] for w in (A, B)],
                              "relation": "same" if A["mob"] is B["mob"] else "member",
                              "dominated": late["start"] <= early["start"] + _NC_EPS
                              and late["end"] >= early["end"] - _NC_EPS})
        NC["flat"] += flat
        NC["flat_plays"] += bool(flat)
        NC["points_only"] += pts
        NC["points_plays"] += bool(pts)
        if pairs:
            NC["flagged"].append({"play": NC["play"], "frame": S["frame"], "line": _nc_site(), "pairs": pairs[:50],
                                  "n_pairs": len(pairs), "dominated": all(p["dominated"] for p in pairs),
                                  "main": "untranslated"})
        NC["alive"].extend(x["mob"] for x in leaves)
    except Exception as ex:  # noqa: BLE001
        NC["errors"]["begin " + type(ex).__name__] += 1
    return _nc_begin(self)


manim.Scene.begin_animations = _nc_begin_w
_nc_reset_inner = reset


def reset(name):  # noqa: F811
    _nc_reset_inner(name)
    _nc_reset()


_nc_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    _nc_emit_inner(err, cls)
    out.write(json.dumps({"t": "nc", "scene": S["name"], "error": err, "plays": NC["play"], "flagged": NC["flagged"],
                          "flat_pairs": NC["flat"], "flat_plays": NC["flat_plays"],
                          "points_only_pairs": NC["points_only"], "points_only_plays": NC["points_plays"],
                          "errors": dict(NC["errors"])}, default=str) + "\n")
    out.flush()


_nc_reset()
