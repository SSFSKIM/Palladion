# ---- M1 for V10 (C3, 2026-12-17): the lowering triggers K1 matched statically, evaluated at each play's begin on the
# release's state, as main's compile would see them (main 96a57be74; python/palladion/ paths, lines at that commit).
# Record-only: nothing here changes what Manim does, and every failure is counted in R["errors"], never raised.
#   ratio       morph/morphing.py `_check_as` 616-704 with `_opacity_plan` 520-551, `_node_opacity` 553-583, `_alphas`
#               769-774, `_equal_when_it_starts` 788-801: a pair whose ends' node opacities differ (one is Manim's
#               faded copy of a repeated member, morph/family.py `_faded` 91-93) and whose (fill, stroke) paint
#               opacities keep no one ratio (the stroke left out where its width is 0 at both ends) -> `proof` raise.
#   ratio_width the same pair with the stroke dropped, an end's stroke width written by an earlier animation (a Write or
#               DrawBorderThenFill, or a play that left it changed) -> the `dropped` raise, 662-674.
#   ratio_paint the same pair, not refused above, an end's fill or stroke opacity written by an earlier animation (a
#               Write or DrawBorderThenFill, or a play other than a morph or a fade that left it changed) -> 691-703.
#   fade_beside an end (or the object it is drawn in) in a FadeIn/FadeOut of the same play overlapping it -> 640-645.
#   bands, adjacent  `_one_band` 290-323 and `_check_adjacent` 325-339: the replaced family's root children (Group and
#               VGroup, and an author's subclass of them, are nodeless) in several z_index bands, or another root child
#               of their band drawn between them that the morph does not act on.
#   fade_copied morph/fade.py `_check_as` 268-278 and `check_copied` 281-311: a FadeTransform(Pieces)'s target written
#               by an earlier play and not back at its state before that play; `_delayed` 314-327: it starts after the
#               lagged (non-Succession) group that begins it.
#   reveal      animation/creation.py `_check_whole` 142-181 (ShowPartial's and DrawBorderThenFill's, 131 and 406): a
#               reveal of a member an earlier ShowPartial left short of the whole path.
#   group       timeline/compile.py `lagged_with_branches` 1889-1900 and timeline/composition.py `_branches` 141-169: an
#               AnimationGroup (any depth, not a Succession) holding a Succession or a clip writer (`_write_clips`:
#               morphs, matchings, homotopies, PhaseFlow, the pointwise warps), whose rate function is not linear, or
#               whose run time is not its members' with a Succession among them.
#   succession  composition.py 352-362 (lag_ratio above 1 or below 0) and 424-428 (a rate function that decreases).
#   stretch     compile.py `_check_stretches` 3156-3170: an uneven stretch and a turn of one object in one play, not
#               ordered by a Succession.
#   tfc_offscreen  (V10's item 3) a TransformFromCopy whose source is in no family of the scene's objects at the play.
# Recorded, not decided: `holds` (composition.py `_holds` 263-278 needs the SDK's live-read test of each change): the
# members of a group that do not span its window, by class; `lag_glyph` (V10's item 1, by V5's lag PR's rule): each
# leaf with lag_ratio > 0 whose subject holds or is part of a Text-like object, by site, with the PR's raw fields
# (`_r_lag_site`: form, subject kind, whether the form declares glyphs, inked glyphs per typeset, the effective
# lag_ratio, the members drawn outside any typeset); and, for every morph and
# every fire, whether its pairs are glyphs of a Text-like object or its groups were built outside construct (runtime
# membership a static match cannot see).
R = {}
_RATIO_MORPHS = {"Transform", "ReplacementTransform", "TransformFromCopy", "ClockwiseTransform",
                 "CounterclockwiseTransform"}
_RATIO_MATCHING = {"TransformMatchingShapes", "TransformMatchingTex"}
_RATIO_CLIPW = _RATIO_MORPHS | _RATIO_MATCHING | {"Homotopy", "ComplexHomotopy", "SmoothedVectorizedHomotopy",
                                                    "ApplyWave", "PhaseFlow", "ApplyPointwiseFunction",
                                                    "ApplyComplexFunction"}
_RATIO_FADES = {"FadeIn", "FadeOut"}
_RATIO_REVEAL = (manim.ShowPartial, manim.DrawBorderThenFill)
_RATIO_TEXTS = tuple(c for c in (getattr(manim, n, None) for n in ("Text", "MarkupText", "SingleStringMathTex",
                                                                    "Paragraph")) if isinstance(c, type))
_RATIO_STRETCH = {"stretch", "stretch_to_fit_width", "stretch_to_fit_height", "stretch_to_fit_depth",
                  "stretch_about_point"}
_RATIO_CAP = 8


def _r_reset():
    R.clear()
    R.update(faded={}, pre_paint={}, copy_of={}, cur_t=None, align_depth=0, points=set(), aligning=False, alive=[], played=set(), first={}, op_written=set(),
             sw_written=set(), dbtf_written=set(), partial={}, left_partial=set(), ctor={}, fires=C.defaultdict(list),
             counts=C.Counter(), morphs=0, pairs=0, faded_pairs=0, lag_glyph=[], holds=C.Counter(), errors=C.Counter(),
             morph_rt=C.Counter(), pre_fam=set(), pre_roots=[], scene_ok=True)


def _r_err(where, ex):
    R["errors"][where + " " + type(ex).__name__] += 1


def _r_fire(kind, q, line, cls, **detail):
    R["counts"][kind] += 1
    if len(R["fires"][kind]) < _RATIO_CAP:
        R["fires"][kind].append({"play": q, "frame": S["frame"], "line": line, "class": cls, **detail})


def _r_alpha(m):
    """(fill opacity, stroke opacity, stroke width) as the member holds them (its first rgba row, as
    get_fill_opacity reads it), read from __dict__ so no read hook sees it; None for a non-VMobject."""
    d = m.__dict__
    f, s = d.get("fill_rgbas"), d.get("stroke_rgbas")
    if not isinstance(f, np.ndarray) or not isinstance(s, np.ndarray) or not len(f) or not len(s):
        return None
    return float(f[0, 3]), float(s[0, 3]), float(d.get("stroke_width") or 0.0)


def _r_nodeless(m):
    t = type(m)
    if t in (manim.VGroup, manim.Group):
        return True
    base, author = _ancestry(t)
    return author and base in ("VGroup", "Group")


def _r_roots(scene):
    """The scene's root children in paint order: its objects, nodeless groups opened into their members."""
    out = []

    def walk(m):
        if _r_nodeless(m):
            for x in m.submobjects:
                walk(x)
        else:
            out.append(m)
    for m in scene.mobjects:
        walk(m)
    return out


def _r_author_line():
    f = sys._getframe(2)
    while f is not None:
        if _scene_code(f):  # P1's author frame: the work tree less the repair layer (scene_checks.py)
            return f"{os.path.relpath(f.f_code.co_filename, WORK)}:{f.f_lineno}"
        f = f.f_back
    return "?"


# Manim's faded copies of repeated members (`add_n_more_submobjects`), tagged while a Transform aligns
_r_add_n_more = manim.Mobject.add_n_more_submobjects


def _r_add_n_more_w(self, n):
    if not R.get("aligning"):
        return _r_add_n_more(self, n)
    before = list(self.submobjects)
    r = _r_add_n_more(self, n)
    try:
        ids = {id(x) for x in before}
        if not before:
            for x in self.submobjects:
                R["points"].add(id(x))
                R["alive"].append(x)
        else:
            orig = None
            for x in self.submobjects:
                if id(x) in ids:
                    orig = x
                    continue
                for cf, of in zip(x.get_family(), orig.get_family()):
                    R["faded"][id(cf)] = of
                    R["alive"].extend((cf, of))
    except Exception as ex:  # noqa: BLE001
        _r_err("tag", ex)
    return r


manim.Mobject.add_n_more_submobjects = _r_add_n_more_w

# Transform.begin aligns its mobject with `target_copy`, a fresh copy of target_mobject: each copy member stands for
# the target's member it copies (the SDK's end is the target's node), matched in family order before the alignment
_r_t_begin = manim.Transform.begin
_r_align = manim.Mobject.align_data


def _r_t_begin_w(self):
    R["cur_t"], R["align_depth"] = self, 0
    try:
        return _r_t_begin(self)
    finally:
        R["cur_t"] = None


def _r_align_w(self, mobject, *a, **k):
    t = R.get("cur_t")
    if t is not None and R.get("align_depth") == 0 and mobject is getattr(t, "target_copy", None):
        try:
            fc, fo = mobject.get_family(), t.target_mobject.get_family()
            if len(fc) == len(fo):
                for c_, o_ in zip(fc, fo):
                    R["copy_of"][id(c_)] = o_
                R["alive"].extend(fc)
            else:
                R["errors"]["copy family"] += 1
        except Exception as ex:  # noqa: BLE001
            _r_err("copy", ex)
    R["align_depth"] = R.get("align_depth", 0) + 1
    try:
        return _r_align(self, mobject, *a, **k)
    finally:
        R["align_depth"] -= 1


manim.Transform.begin = _r_t_begin_w
manim.Mobject.align_data = _r_align_w

# what a ShowPartial left of each member's path
_r_sp_interp = manim.ShowPartial.interpolate_submobject


def _r_sp_interp_w(self, submobject, starting_submobject, alpha):
    try:
        R["partial"][id(submobject)] = (submobject, self._get_bounds(alpha))
    except Exception as ex:  # noqa: BLE001
        _r_err("partial", ex)
    return _r_sp_interp(self, submobject, starting_submobject, alpha)


manim.ShowPartial.interpolate_submobject = _r_sp_interp_w


# where each group was built: construct, or a helper of the author's
def _r_group_init(orig):
    def w(self, *a, **k):
        try:
            f = sys._getframe(1)
            while f is not None and not _scene_code(f):
                f = f.f_back
            R["ctor"][id(self)] = None if f is None else f.f_code.co_name
        except Exception as ex:  # noqa: BLE001
            _r_err("ctor", ex)
        return orig(self, *a, **k)
    return w


for _g in (manim.VGroup, manim.Group):
    _g.__init__ = _r_group_init(_g.__init__)


def _r_tree(a, t0, scale, chain, leaves, groups):
    """Leaves (matchings counted as leaves too, since the SDK plays them as one) and groups of a play, each with its
    start and end on the play's clock and its chain of (group, its start in that group)."""
    subs = getattr(a, "animations", None)
    e = t0 + float(a.run_time) * scale
    if isinstance(a, manim.AnimationGroup) and subs:
        if type(a).__name__ in _RATIO_MATCHING:
            leaves.append((a, t0, e, chain))
        groups.append((a, t0, e, chain))
        k = float(a.run_time) / float(a.max_end_time) if a.max_end_time else 0.0
        for row in a.anims_with_timings:
            _r_tree(row["anim"], t0 + float(row["start"]) * k * scale, scale * k,
                    chain + [(a, float(row["start"]), float(row["end"]))], leaves, groups)
    else:
        leaves.append((a, t0, e, chain))


def _r_branches(g):
    """`_branches` of a group: does it hold, through nested groups that are not Successions, a Succession or a clip
    writer? (returns (any, any Succession))."""
    found, succ = False, False
    for a in g.animations:
        n = type(a).__name__
        if isinstance(a, manim.Succession):
            found = succ = True
        elif n in _RATIO_CLIPW:
            found = True
        elif isinstance(a, manim.AnimationGroup):
            f, s = _r_branches(a)
            found, succ = found or f, succ or s
    return found, succ


def _r_rate(rate):
    ys = [float(rate(i / 1024)) for i in range(1025)]
    return rate is manim.linear, any(b < a for a, b in zip(ys, ys[1:]))


# V5's lag PR (c3/v5-lag-glyphs ec739621b, `reveal.refuse_lagged_glyphs`), as V10 relayed it settled: the reveals declare
# their subject's glyphs (`_members_needed`), FadeTransformPieces through `submobjects`; the refusal is asked only in the
# seven non-reveal families below (by the SDK class each CE class mirrors; an author's subclass by its MRO), Rotating
# exempt; the warps (homotopies, pointwise) ask with per_glyph_proved=False (several declared glyphs of one typeset too).
_RATIO_DECLARES = {"Write", "Unwrite", "Create", "Uncreate", "DrawBorderThenFill", "FadeTransformPieces"}
_RATIO_LAG_FAMILY = {**dict.fromkeys(("FadeIn", "FadeOut"), "fading"),
                     **dict.fromkeys(("GrowFromPoint", "GrowFromCenter", "GrowFromEdge", "GrowArrow",
                                      "SpinInFromNothing"), "growing"),
                     "Wiggle": "Wiggle",
                     **dict.fromkeys(("Homotopy", "ComplexHomotopy", "SmoothedVectorizedHomotopy", "ApplyWave"), "warp"),
                     **dict.fromkeys(("ApplyPointwiseFunction", "ApplyComplexFunction", "ApplyMatrix",
                                      "MatrixTransform"), "pointwise"),
                     "Rotating": None, "Rotate": "rotation", **dict.fromkeys(("CyclicReplace", "Swap"), "cyclic")}


def _r_lag_family(a):
    """(the CE class the form is, by its MRO, among the families' classes or None; its family or None)."""
    for c in type(a).__mro__:
        if c.__name__ in _RATIO_LAG_FAMILY:
            return c.__name__, _RATIO_LAG_FAMILY[c.__name__]
    return None, None


def _r_outer_texts(m):
    """The outermost Text-like objects of m's family (a MathTex's parts are SingleStringMathTex inside it)."""
    out, inner = [], set()
    for x in m.get_family():
        if id(x) in inner:
            continue
        if isinstance(x, _RATIO_TEXTS):
            out.append(x)
            inner.update(id(y) for y in x.get_family())
    return out


def _r_lag_site(scene, a, mob, n, lr):
    """V5's lag PR's raw fields for one lagged leaf: the form (its refusing family's class and family, or None), the
    subject's kind, whether the form declares glyphs, and per outermost typeset the release walks (its glyphs are
    members there) its inked glyph count (a `SingleStringMathTex` entry is a MathTex's part: declared in the SDK); plus
    the members with points outside any typeset (the PR's 'none while another staggered member draws')."""
    texts = _r_outer_texts(mob)
    in_ts, in_tf = None, set()
    if not texts or texts[0] is not mob or type(mob).__name__ == "SingleStringMathTex":  # a MathTex's part
        mids = {id(y) for y in mob.family_members_with_points()}  # a slice (`t[1:3]`) is a new group of t's members
        seen = R.setdefault("ts_seen", {})  # every typeset seen at a play: Manim's add of a part takes its typeset off
        for top in list(scene.mobjects) + [getattr(b, "mobject", None) for b, *_ in R.get("leaves", [])]:
            if isinstance(top, manim.Mobject):
                for t in _r_outer_texts(top):
                    seen[id(t)] = t
        for t in seen.values():
            tf = {id(y) for y in t.get_family()}
            if t is not mob and (id(mob) in tf or (mids and mids <= tf)):
                in_ts, in_tf = type(t).__name__, tf
                break
    if in_ts is None and not texts:
        return None
    if isinstance(mob, _RATIO_TEXTS) and texts and texts[0] is mob:
        kind = type(mob).__name__ if in_ts is None else "part of " + in_ts
    elif in_ts is not None:
        kind = "part of " + in_ts
    else:
        kind = "group"
    ts_ids = {id(y) for t in texts for y in t.get_family()} | in_tf  # a part's glyphs are its typeset's, not other
    base, fam = _r_lag_family(a)
    return {"form": n, "base": base, "family": fam, "subject": type(mob).__name__, "kind": kind,
            "declares": n in _RATIO_DECLARES, "lag_ratio": lr,
            "typesets": [(type(t).__name__, len(t.family_members_with_points())) for t in texts[:8]],
            "n_typesets": len(texts), "inked": sum(len(t.family_members_with_points()) for t in texts),
            "part_inked": len(mob.family_members_with_points()) if in_ts else None,
            "other_drawn": sum(1 for y in mob.family_members_with_points() if id(y) not in ts_ids)}


def _r_lag_sites():
    """The lagged leaves by site (line and every recorded field but the play and frame): the first play and frame,
    and how many plays; up to 200 sites a scene."""
    by = {}
    for x in R["lag_glyph"]:
        key = json.dumps({k: v for k, v in x.items() if k not in ("play", "frame")}, sort_keys=True, default=str)
        if key in by:
            by[key]["plays"] += 1
        else:
            by[key] = dict(x, plays=1)
    return list(by.values())[:200]


def _r_in_text(fam_ids_by_text, m):
    return any(id(m) in ids for ids in fam_ids_by_text)


def _r_pre(scene, anims, q, line):
    """Before the play's begin: the checks that read the state the play starts from."""
    leaves, groups = [], []
    for a in anims:
        _r_tree(a, 0.0, 1.0, [], leaves, groups)
    try:  # the typesets on screen at each play, for `_r_lag_site`'s parts (kept after Manim's add splits them off)
        seen = R.setdefault("ts_seen", {})
        for top in scene.mobjects:
            for t in _r_outer_texts(top):
                seen[id(t)] = t
    except Exception as ex:  # noqa: BLE001
        _r_err("ts_seen", ex)
    R["leaves"], R["groups"] = leaves, groups
    for a, s0, e0, chain in leaves:  # authored state: each member as it stands before the first play that names it
        mob = getattr(a, "mobject", None)
        if isinstance(mob, manim.Mobject):
            for m in mob.get_family():
                if id(m) not in R["first"]:
                    R["first"][id(m)] = _fpa(m)
                    R["alive"].append(m)
    R["pre_paint"] = {}  # the morphs' ends' paint before the begin (TransformFromCopy's begin draws its mobject over)
    for a, s0, e0, chain in leaves:
        if type(a).__name__ in _RATIO_MORPHS:
            for x in (getattr(a, "mobject", None), getattr(a, "target_mobject", None)):
                if isinstance(x, manim.Mobject):
                    for m in x.get_family():
                        R["pre_paint"][id(m)] = _r_alpha(m)
                        R["alive"].append(m)
    roots = R["pre_roots"]
    root_at = {}
    for i, r in enumerate(roots):
        for m in r.get_family():
            root_at.setdefault(id(m), i)
    own_all = set()
    for a, s0, e0, chain in leaves:
        for x in (getattr(a, "mobject", None), getattr(a, "target_mobject", None)):
            if isinstance(x, manim.Mobject):
                own_all |= {id(m) for m in x.get_family()}
    for a, s0, e0, chain in leaves:
        n = type(a).__name__
        mob = getattr(a, "mobject", None)
        try:
            if n == "TransformFromCopy":  # Manim's TransformFromCopy is Transform(target, source): its source is
                src = a.target_mobject       # target_mobject
                if isinstance(src, manim.Mobject) and id(src) not in R["pre_fam"]:
                    _r_fire("tfc_offscreen", q, line, n, src=type(src).__name__)
            if isinstance(a, _RATIO_REVEAL) and isinstance(mob, manim.Mobject):
                short = [m for m in mob.get_family() if id(m) in R["left_partial"]]
                if short:
                    _r_fire("reveal", q, line, n, member=type(short[0]).__name__, members=len(short))
            if n in ("FadeTransform", "FadeTransformPieces"):
                tgt = getattr(a, "to_add_on_completion", None)
                if isinstance(tgt, manim.Mobject):
                    moved = [m for m in tgt.get_family() if id(m) in R["played"] and id(m) in R["first"]
                             and _fpa(m) != R["first"][id(m)]]
                    if moved:
                        _r_fire("fade_copied", q, line, n, member=type(moved[0]).__name__,
                                aspects=sorted(_changed(R["first"][id(moved[0])], _fpa(moved[0]))))
                x_chain = list(chain)
                while x_chain:  # `_delayed`: a nonzero start in a group that is not a Succession, groups that begin
                    g, gs, ge = x_chain.pop()  # together upward
                    if isinstance(g, manim.Succession):
                        break
                    if gs > 0:
                        _r_fire("fade_delayed", q, line, n, group=type(g).__name__)
                        break
            if n in _RATIO_MORPHS and n != "TransformFromCopy" and isinstance(mob, manim.Mobject):
                at = sorted({root_at[id(m)] for m in mob.family_members_with_points() if id(m) in root_at})
                if len(at) > 1:
                    zs = {float(getattr(roots[i], "z_index", 0) or 0) for i in at}
                    if len(zs) > 1:
                        _r_fire("bands", q, line, n, bands=sorted(zs))
                    else:
                        z = zs.pop()
                        ids = set(at)
                        between = [roots[i] for i in range(at[0], at[-1] + 1) if i not in ids
                                   and float(getattr(roots[i], "z_index", 0) or 0) == z and id(roots[i]) not in own_all]
                        if between:
                            _r_fire("adjacent", q, line, n, between=type(between[0]).__name__, n_between=len(between))
            lr = float(getattr(a, "lag_ratio", 0) or 0)
            if lr > 0 and isinstance(mob, manim.Mobject) and not isinstance(a, manim.AnimationGroup):
                site = _r_lag_site(scene, a, mob, n, lr)
                if site is not None:
                    R["lag_glyph"].append({"play": q, "frame": S["frame"], "line": line, **site})
        except Exception as ex:  # noqa: BLE001
            _r_err("pre " + n, ex)
    try:  # stretch and turn of one object in one play, not ordered by a Succession
        st, tu = [], []
        for a, s0, e0, chain in leaves:
            n = type(a).__name__
            mob = getattr(a, "mobject", None)
            if not isinstance(mob, manim.Mobject):
                continue
            names = set()
            for mt in getattr(a, "methods", None) or []:
                fn = getattr(mt, "method", None) or (mt[0] if isinstance(mt, tuple) else mt)  # MethodWithArgs
                names.add(getattr(fn, "__name__", str(fn)))
            if names & _RATIO_STRETCH:
                st.append((a, s0, e0, chain, {id(m) for m in mob.get_family()}))
            if n in ("Rotate", "Rotating") or "rotate" in names:
                tu.append((a, s0, e0, chain, {id(m) for m in mob.get_family()}))
        for a, s0, e0, ca, fa in st:
            for b, s1, e1, cb, fb in tu:
                if a is b or not (fa & fb):
                    continue
                common = [g for g, _, _ in ca if any(g is h for h, _, _ in cb)]
                if common and isinstance(common[-1], manim.Succession) and e0 <= s1 + 1e-9:
                    continue
                _r_fire("stretch", q, line, type(a).__name__, turn=type(b).__name__)
    except Exception as ex:  # noqa: BLE001
        _r_err("stretch", ex)
    for g, s0, e0, chain in groups:  # groups and successions
        n = type(g).__name__
        if n in _RATIO_MATCHING:
            continue
        try:
            lin, dec = _r_rate(g.rate_func)
            if isinstance(g, manim.Succession):
                if g.lag_ratio > 1 or g.lag_ratio < 0:
                    _r_fire("succession", q, line, n, why=f"lag_ratio {g.lag_ratio}")
                elif dec:
                    _r_fire("succession", q, line, n, why="decreasing rate")
                continue
            found, succ = _r_branches(g)
            retimed = abs(float(g.run_time) - float(g.max_end_time)) > 1e-9
            if found and (not lin or (retimed and succ)):
                _r_fire("group", q, line, n, why="rate" if not lin else "retimed around a Succession")
            M = float(g.max_end_time)
            for row in g.anims_with_timings:
                if row["start"] > 1e-9 or abs(row["end"] - M) > 1e-9 or not (lin or not dec):
                    R["holds"][type(row["anim"]).__name__] += 1
        except Exception as ex:  # noqa: BLE001
            _r_err("group " + n, ex)


def _r_post(scene, q, line):
    """After the play's begin (Transforms aligned): the morphs' pairs, and the paint each leaf starts from."""
    leaves = R.get("leaves", [])
    fades = []
    for a, s0, e0, chain in leaves:
        if type(a).__name__ in _RATIO_FADES and isinstance(getattr(a, "mobject", None), manim.Mobject):
            fades.append((s0, e0, {id(m) for m in a.mobject.get_family()}))
    texts = [{id(m) for m in t.get_family()} for t in scene.get_mobject_family_members() if isinstance(t, _RATIO_TEXTS)]
    for a, s0, e0, chain in leaves:
        n = type(a).__name__
        if n not in _RATIO_MORPHS:
            continue
        try:
            R["morphs"] += 1
            if n == "TransformFromCopy":  # the SDK's source end is Manim's target_copy, its target end the mobject
                src, tgt = a.target_copy, a.mobject
            else:
                src, tgt = a.mobject, a.target_copy
            sm, tm = src.family_members_with_points(), tgt.family_members_with_points()
            own = [{id(m) for m in t.get_family()} for x in (src, tgt) for t in x.get_family()
                   if isinstance(t, _RATIO_TEXTS)]
            glyph = any(_r_in_text(texts + own, R["faded"].get(id(m), m)) for m in [*sm, *tm])
            helper = any(R["ctor"].get(id(m)) not in (None, "construct") for x in (src, tgt) for m in x.get_family())
            if glyph:
                R["morph_rt"]["glyph"] += 1
            if helper:
                R["morph_rt"]["helper"] += 1
            beside = [f for f in fades if f[0] < e0 - 1e-9 and s0 < f[1] - 1e-9
                      and any(id(R["faded"].get(id(m), m)) in f[2] for m in [*sm, *tm])]
            if beside:
                _r_fire("fade_beside", q, line, n)
            fired = None
            for ms, mt in zip(sm, tm):
                R["pairs"] += 1
                fs, ft = id(ms) in R["faded"], id(mt) in R["faded"]
                o_s, o_t = 0.0 if fs else 1.0, 0.0 if ft else 1.0
                if o_s == o_t:
                    continue
                R["faded_pairs"] += 1
                es, et = R["faded"].get(id(ms), ms), R["faded"].get(id(mt), mt)  # a faded copy's paint: its original's
                es, et = R["copy_of"].get(id(es), es), R["copy_of"].get(id(et), et)  # target_copy's: the target's
                As, At = (R["pre_paint"][id(x)] if id(x) in R["pre_paint"] else _r_alpha(x) for x in (es, et))
                if As is None or At is None:
                    R["morph_rt"]["not a VMobject"] += 1
                    continue
                Sv, Tv = (As[0], As[1]), (At[0], At[1])
                dropped = As[2] == 0 and At[2] == 0 and (Sv[1] != 0 or Tv[1] != 0)
                if dropped:
                    Sv, Tv = (Sv[0], 0.0), (Tv[0], 0.0)
                if Sv != Tv:
                    live = [k for k in (0, 1) if Sv[k] != 0 or Tv[k] != 0]
                    one = len(live) < 2 or Sv[0] * Tv[1] == Sv[1] * Tv[0]
                    if not one:
                        fired = ("ratio", dict(S=Sv, T=Tv, faded="source" if fs else "target"))
                        break
                ends = [x for x in (es, et) if x is not None]
                if dropped and any(id(x) in R["dbtf_written"] or id(x) in R["sw_written"] for x in ends):
                    fired = ("ratio_width", dict(S=Sv, T=Tv, faded="source" if fs else "target",
                                                 by="Write" if any(id(x) in R["dbtf_written"] for x in ends) else "play"))
                    break
                if any(id(x) in R["dbtf_written"] or id(x) in R["op_written"] for x in ends):
                    fired = ("ratio_paint", dict(S=Sv, T=Tv, faded="source" if fs else "target",
                                                 by="Write" if any(id(x) in R["dbtf_written"] for x in ends) else "play"))
                    break
            if fired is not None:
                _r_fire(fired[0], q, line, n, glyph=glyph, helper=helper,
                        counts=[len(sm), len(tm)], **fired[1])
        except Exception as ex:  # noqa: BLE001
            _r_err("pairs " + n, ex)
    snap = {}
    for a, s0, e0, chain in leaves:  # the paint each other leaf starts from, to see what it leaves changed
        n = type(a).__name__
        mob = getattr(a, "mobject", None)
        if n in _RATIO_MORPHS or n in _RATIO_MATCHING or n in _RATIO_FADES or n == "Wait" \
                or not isinstance(mob, manim.Mobject):
            continue
        for m in mob.get_family():
            v = _r_alpha(m)
            if v is not None:
                snap[id(m)] = (m, v, isinstance(a, manim.DrawBorderThenFill))
    R["snap"] = snap


_r_begin_inner = manim.Scene.begin_animations


def _r_begin_w(self):
    q, line = S["play"], _r_author_line()
    try:
        _r_pre(self, list(self.animations or []), q, line)
    except Exception as ex:  # noqa: BLE001
        _r_err("pre", ex)
    R["aligning"] = True
    try:
        r = _r_begin_inner(self)
    finally:
        R["aligning"] = False
    try:
        _r_post(self, q, line)
    except Exception as ex:  # noqa: BLE001
        _r_err("post", ex)
    return r


manim.Scene.begin_animations = _r_begin_w
_r_play_inner = manim.Scene.play


def _r_play_w(self, *a, **k):
    try:
        R["pre_fam"] = {id(m) for m in self.get_mobject_family_members()}
        R["pre_roots"] = _r_roots(self)
        R["snap"] = {}
    except Exception as ex:  # noqa: BLE001
        _r_err("play pre", ex)
    try:
        return _r_play_inner(self, *a, **k)
    finally:
        try:
            for i, (m, v, dbtf) in R.get("snap", {}).items():
                w = _r_alpha(m)
                if dbtf:
                    R["dbtf_written"].add(i)
                elif w is not None:
                    if (w[0], w[1]) != (v[0], v[1]):
                        R["op_written"].add(i)
                    if w[2] != v[2]:
                        R["sw_written"].add(i)
            for a_, s0, e0, chain in R.get("leaves", []):
                mob = getattr(a_, "mobject", None)
                if type(a_).__name__ != "Wait" and isinstance(mob, manim.Mobject):
                    R["played"] |= {id(m) for m in mob.get_family()}
            for i, (m, (lo, hi)) in list(R["partial"].items()):
                if lo > 1e-6 or hi < 1 - 1e-6:
                    R["left_partial"].add(i)
                else:
                    R["left_partial"].discard(i)
                R["alive"].append(m)
            R["partial"] = {}
            R["leaves"], R["groups"] = [], []
        except Exception as ex:  # noqa: BLE001
            _r_err("play post", ex)


manim.Scene.play = _r_play_w
_r_reset_inner = reset


def reset(name):  # noqa: F811
    _r_reset_inner(name)
    _r_reset()


_r_emit_inner = emit_scene


def emit_scene(err, cls=None):  # noqa: F811
    _r_emit_inner(err, cls)
    out.write(json.dumps({"t": "ratio", "scene": S["name"], "error": err, "morphs": R["morphs"], "pairs": R["pairs"],
                          "faded_pairs": R["faded_pairs"], "counts": dict(R["counts"]),
                          "fires": {k: v for k, v in R["fires"].items()}, "lag_glyph": _r_lag_sites(),
                          "n_lag_glyph": len(R["lag_glyph"]), "holds": dict(R["holds"]), "morph_rt": dict(R["morph_rt"]),
                          "errors": dict(R["errors"])}, default=str) + "\n")
    out.flush()


_r_reset()
