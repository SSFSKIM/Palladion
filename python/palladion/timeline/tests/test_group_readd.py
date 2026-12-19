"""A play adds its subject again where Manim's lists do not hold it (C3 V3, own0558's class):
Manim's `Scene.add_mobjects_from_animations` (scene.py:523-533 of the pinned 0.20.1) adds each
non-introducer's mobject that is not among the scene's family members, with its whole family,
so an object a remover took off comes back when a later play acts on it, in the state the
remover's clean-up left. The scene-list model draws this on its arm. The tree's presence, which
draws a scene the model stops on, draws it only for C3's fail-closed cut (`PresenceMixin._readds`):
a plain play of one object of its own, taken off by an earlier play's removal of that same object;
every other case where a play's subject may be off at its start is refused by name
(PLAY_READD_UNKNOWN).

Each scene is checked against what the pinned release draws (`group_readd_ce.json`, recorded on
palladion-cpu): on both clocks as written, and on the default clock with a trailing play under
one frame, which makes the model stop before it runs, so the tree draws the whole scene."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.animation import Add
from palladion.ir.diagnostics import DiagnosticError



def _shown(pld_ir, scene) -> list:
    """Per frame, the shapes drawn with paint that shows, as `(fill opacity, stroke opacity)`
    rounded to 2 places and sorted: what `group_readd_ce.json` holds per frame."""
    from palladion.animation.tests import golden

    ev = golden.Evaluated(pld_ir.exe, scene, Path(pld_ir.tmp))
    by_id = {n["id"]: n for n in ev.nodes}
    out = []
    for at in ev.frames:
        got = []
        for n in ev.nodes:
            f, p, on = at[str(n["id"])], n["parent"], bool(at[str(n["id"])]["visible"])
            while on and p in by_id:
                on, p = bool(at[str(p)]["visible"]), by_id[p]["parent"]
            if not on or not f.get("geometry") or f["geometry"]["kind"] not in ("PathResource", "Path"):
                continue
            key = f"#{n['id']}"
            ev.ids.setdefault(key, str(n["id"]))
            s = ev.style(key, len(out))
            if s[3] > 1e-9 or (s[7] > 1e-9 and s[8] > 1e-9):
                got.append((round(float(s[3]), 2), round(float(s[7]), 2)))
        out.append(sorted(got))
    return out

CE = json.loads((Path(__file__).parent / "group_readd_ce.json").read_text())["rows"]


def _g():
    """own0558's collection: g0 = VGroup(x1, x0, x3), x0 the Star."""
    x1, x0, x3 = P.Circle(key="Ci"), P.Star(key="St"), P.Triangle(key="Tr")
    return x1, x0, x3, P.VGroup(x1, x0, x3)


def _target():
    return P.VGroup(P.Square(key="T1"), P.Dot(key="T2"), P.Square(key="T3")).shift(P.RIGHT * 2)


def _scene(name: str, clock: str, stop: bool) -> TL.Scene:
    from palladion.animation.updaters import ClearUpdaters

    s = TL.Scene(fps=30, frame_clock=clock)
    x1, x0, x3, g0 = _g()
    if name in ("cp_direct", "cp_top", "cp_top_uncreate", "cp_clear", "cp_emptygroup"):
        s.add(x1, x0, x3)
    elif name in ("cp_parent", "cp_parent_add"):
        h = P.VGroup(g0, P.Square(key="Sq"))
        s.add(h)
    else:
        s.add(g0)
    if name.startswith("rm_"):
        s.remove(x0)
    items = {
        "cp_indicate": lambda: [P.FadeOut(x0), P.Indicate(g0)],
        "cp_add": lambda: [P.FadeOut(x0), Add(g0), TL.Wait(1)],
        "cp_shift": lambda: [P.FadeOut(x0), g0.animate.shift(P.RIGHT)],
        "cp_uncreate": lambda: [P.Uncreate(x0), P.Indicate(g0)],
        "cp_parent": lambda: [P.FadeOut(x0), P.Indicate(h)],
        "cp_parent_add": lambda: [P.FadeOut(x0), Add(h), TL.Wait(1)],
        "cp_fadein": lambda: [P.FadeOut(x0), P.FadeIn(g0)],
        "cp_fadeout": lambda: [P.FadeOut(x0), P.FadeOut(g0)],
        "cp_direct": lambda: [P.FadeOut(x0), P.Indicate(g0)],
        "cp_member": lambda: [P.FadeOut(x0), P.Indicate(x1)],
        "cp_rt": lambda: [P.FadeOut(x0), P.ReplacementTransform(g0, _target())],
        "cp_tfc": lambda: [P.FadeOut(x0), P.TransformFromCopy(g0, _target())],
        "cp_top": lambda: [P.FadeOut(x0), P.Indicate(x0)],
        "cp_top_uncreate": lambda: [P.Uncreate(x0), P.Indicate(x0)],
        "cp_clear": lambda: [P.FadeOut(x0), ClearUpdaters(x0), TL.Wait(1)],
        "cp_emptygroup": lambda: [P.FadeOut(x0), P.AnimationGroup(P.Indicate(x0), group=P.Group())],
        "rm_indicate": lambda: [TL.Wait(1), P.Indicate(g0)],
        "rm_add": lambda: [TL.Wait(1), Add(g0), TL.Wait(1)],
        "rm_add_later": lambda: [TL.Wait(1), P.Indicate(g0), Add(x0), TL.Wait(1)],
    }[name]()
    if stop:  # a play under one frame: on the default clock the model stops before it runs (of a
        z = P.Dot(key="Z").set_opacity(0)  # shape added for it whose paint never shows)
        s.add(z)
        items.append(P.Indicate(z, run_time=0.01))
    s.timeline = TL.Sequential(*items)
    return s


def _ce(name: str) -> list:
    out = []
    for pairs, n in CE[name]:
        out += [[tuple(p) for p in pairs]] * n
    return out


def _model_stop(scene) -> str | None:
    import palladion.timeline.presence as PR

    got = {}
    real = PR.PresenceMixin.presence

    def presence(self):
        real(self)
        got["v"] = self.model_verdicts

    PR.PresenceMixin.presence = presence
    try:
        scene.to_wire()
    finally:
        PR.PresenceMixin.presence = real
    return got["v"].stop


def _differs(got: list, want: list) -> list:
    """The frames (of the release's) where the shapes whose paint shows differ, in count or by
    more than the 2-place rounding of either side."""
    bad = []
    for k, w in enumerate(want):
        g = got[k]
        if len(g) != len(w) or any(abs(a - b) > 0.011 for gp, wp in zip(g, w) for a, b in zip(gp, wp)):
            bad.append(k)
    return bad


ROWS = sorted(CE)
# Where the model stops, the tree draws these as the release does: a play of the object itself
# after its own removal (cp_top, cp_top_uncreate), an introducer or a morph whose stand-in draws
# its source, a member left on screen, no play at all (cp_clear: `clear_updaters`), an animation
# group whose given group is empty (cp_emptygroup: Manim adds nothing), a group added again.
TREE_DRAWS = ["cp_add", "cp_clear", "cp_emptygroup", "cp_fadein", "cp_member", "cp_parent_add", "cp_rt", "cp_tfc",
              "cp_top", "cp_top_uncreate", "rm_add"]
# ... and refuses these by name: the object comes back through its collection after a member's
# removal, or a scene.remove before the timeline took it off.
TREE_REFUSES = ["cp_direct", "cp_fadeout", "cp_indicate", "cp_parent", "cp_shift", "cp_uncreate", "rm_add_later",
                "rm_indicate"]


def test_every_row_is_drawn_or_refused_by_the_tree() -> None:
    assert sorted(TREE_DRAWS + TREE_REFUSES) == ROWS


@pytest.mark.parametrize("clock", ["exact", "manim"])
@pytest.mark.parametrize("name", ROWS)
def test_a_play_draws_what_the_releases_lists_add_back(pld_ir, name, clock) -> None:
    if name == "cp_clear" and clock == "manim":  # updaters changed during the scene: not under that clock
        from palladion.animation.updaters import UpdaterRefused

        with pytest.raises(UpdaterRefused):
            _scene(name, clock, stop=False).to_wire()
        return
    scene = _scene(name, clock, stop=False)
    assert _model_stop(scene) is None
    bad = _differs(_shown(pld_ir, _scene(name, clock, stop=False)), _ce(name))
    assert not bad, f"{name} [{clock}]: frames {bad[:5]}... differ from the release"


@pytest.mark.parametrize("name", TREE_DRAWS)
def test_the_trees_presence_draws_what_the_release_draws(pld_ir, name) -> None:
    """With the model stopped, the tree draws the release's frames (cp_top and cp_top_uncreate
    lost the Star from frame 30 before `_readds`)."""
    assert _model_stop(_scene(name, "exact", stop=True)) is not None
    bad = _differs(_shown(pld_ir, _scene(name, "exact", stop=True)), _ce(name))
    assert not bad, f"{name} (the tree's presence): frames {bad[:5]}... differ from the release"


@pytest.mark.parametrize("name", TREE_REFUSES)
def test_the_trees_presence_refuses_what_it_cannot_follow(name) -> None:
    """With the model stopped, a play whose subject comes back otherwise than after its own
    removal is refused by name, never drawn without it (they lost the Star before `_readds`)."""
    with pytest.raises(DiagnosticError, match="PLAY_READD_UNKNOWN") as e:
        _scene(name, "exact", stop=True).to_wire()
    why = "is not on screen before the play" if name.startswith("rm_") else "not by a play that removed"
    assert why in str(e.value)


@pytest.mark.xfail(strict=True, raises=DiagnosticError, reason="refused by the tree: PLAY_READD_UNKNOWN")
@pytest.mark.parametrize("name", TREE_REFUSES)
def test_the_trees_presence_draws_what_the_release_adds_back(pld_ir, name) -> None:
    """The parity these rows are owed where the tree draws them (BX's register)."""
    bad = _differs(_shown(pld_ir, _scene(name, "exact", stop=True)), _ce(name))
    assert not bad, f"{name} (the tree's presence): frames {bad[:5]}... differ from the release"


def test_the_remedy_named_draws_what_the_release_draws(pld_ir) -> None:
    """The fix the refusal names, Add(x) for the play's subject before the play, builds where
    the model stops and draws the release's frames of the play as written (cp_indicate)."""
    s = TL.Scene(fps=30)
    x1, x0, x3, g0 = _g()
    s.add(g0)
    z = P.Dot(key="Z").set_opacity(0)
    s.add(z)
    s.timeline = TL.Sequential(P.FadeOut(x0), Add(g0), P.Indicate(g0), P.Indicate(z, run_time=0.01))
    assert _model_stop(s) is not None
    assert not _differs(_shown(pld_ir, s), _ce("cp_indicate"))


def _stopped(*items, add=(), arm=None):
    """The scene's wire on the default compile with a trailing play under one frame, so the model
    stops and the tree draws it throughout (the tree's own arm with `arm`: main's reference)."""
    s = TL.Scene(fps=30)
    z = P.Dot(key="Z").set_opacity(0)
    s.add(*add, z)
    s.timeline = TL.Sequential(*items, P.Indicate(z, run_time=0.01))
    return s._to_wire(arm) if arm is not None else s.to_wire()


def _tree(*items, add=None, given=None, tail=()):
    x1, x0, x3, g0 = given or _g()
    return _stopped(*items, *tail, add=add if add is not None else (g0,))


@pytest.mark.parametrize("form, why", [
    ("group", "an animation group's members"),
    ("fade_transform", "a FadeTransform's source beside a copy of its target"),
    ("replacement", "the replacement of"),
    ("later", "is not on screen before the play"),
    ("nested", "not a top-level animation of a play"),
])
def test_each_case_the_tree_cannot_follow_is_refused_and_its_remedy_builds(form, why) -> None:
    x1, x0, x3, g0 = given = _g()
    sq = P.Square(key="Sq")
    lead, play, add = {
        "group": ([P.FadeOut(x0)], P.AnimationGroup(P.Indicate(x0), P.Indicate(x1)), None),
        "fade_transform": ([P.FadeOut(x0)], P.FadeTransform(x0, sq), None),
        "replacement": ([P.ReplacementTransform(x0, sq)], P.Indicate(x0), None),
        "later": ([], x0.animate.shift(P.RIGHT), (x1, x3)),
        "nested": ([TL.Parallel(TL.Sequential(TL.Wait(1), P.FadeOut(g0)), P.FadeIn(sq))], P.Indicate(g0), None),
    }[form]
    with pytest.raises(DiagnosticError, match="PLAY_READD_UNKNOWN") as e:
        _tree(*lead, play, add=add, given=given, tail=[P.FadeIn(x0)] if form == "later" else ())
    assert why in str(e.value), str(e.value)
    x1, x0, x3, g0 = given = _g()
    sq = P.Square(key="Sq")
    lead, play, subject, add = {
        "group": ([P.FadeOut(x0)], P.AnimationGroup(P.Indicate(x0), P.Indicate(x1)), x0, None),
        "fade_transform": ([P.FadeOut(x0)], P.FadeTransform(x0, sq), x0, None),
        "replacement": ([P.ReplacementTransform(x0, sq)], P.Indicate(x0), x0, None),
        "later": ([], x0.animate.shift(P.RIGHT), x0, (x1, x3)),
        "nested": ([TL.Parallel(TL.Sequential(TL.Wait(1), P.FadeOut(g0)), P.FadeIn(sq))], P.Indicate(g0), g0, None),
    }[form]
    _tree(*lead, Add(subject), play, add=add, given=given)  # the fix the refusal names builds
    assert "Fix: Put Add(x), for the subject this message names, before the play" in str(e.value)


def test_a_member_a_container_releases_is_refused_when_played_after() -> None:
    """A layout container's edit takes a member off as a family edit, not as its own removal:
    a later play of the member is refused (C3's cut); the container's own play adds nothing of it."""
    from palladion.layout import Flex
    from palladion.layout.tests.test_vocabulary import rect

    a, b = rect(key="a"), rect(key="b")
    row = Flex(a, b, gap=0.3, key="row")
    with pytest.raises(DiagnosticError, match="PLAY_READD_UNKNOWN"):
        _stopped(row.animate.remove(b), b.animate.shift(P.RIGHT), add=(row,))


def test_a_container_played_beside_its_own_release_builds() -> None:
    """The release and the container's play in one play: the member is on screen at the play's
    begin (what the play does is not before it), so nothing is added or refused, and the release's
    order is never asked of an addition that does not happen."""
    from palladion.layout import Flex
    from palladion.layout.tests.test_vocabulary import rect
    from palladion.timeline.listpresence import TREE

    for arm in (TREE, None):
        for play in (lambda row: TL.Animation(row), lambda row: P.Indicate(row)):
            a, b = rect(key="a"), rect(key="b")
            row = Flex(a, b, gap=0.3, key="row")
            _stopped(TL.Parallel(row.animate.remove(b), play(row)), TL.Wait(1), add=(row,), arm=arm)


@pytest.mark.parametrize("form", ["fadeout", "add"])
def test_repeated_plays_after_removals_cost_work_linear_in_their_number(monkeypatch, form) -> None:
    from palladion.timeline import compile as C

    calls = [0]
    before = C.Compiler._before

    def counted(self, a, b):
        calls[0] += 1
        return before(self, a, b)

    monkeypatch.setattr(C.Compiler, "_before", counted)

    def work(n: int) -> int:
        x = P.Square(key="x")
        first = (lambda: P.FadeOut(x, run_time=1 / 30)) if form == "fadeout" else (lambda: Add(x))
        items = [first() if k % 2 == 0 else P.Indicate(x, run_time=1 / 30) for k in range(n)]
        calls[0] = 0
        _stopped(*items, add=(x,))
        return calls[0]

    small, large = work(100), work(400)
    assert large <= 5 * small  # linear: 4x the plays, about 4x the questions (quadratic is 16x)


def _verdicts(scene):
    import palladion.timeline.presence as PR

    got = {}
    real = PR.PresenceMixin.presence

    def presence(self):
        got["v"] = self
        real(self)

    PR.PresenceMixin.presence = presence
    try:
        scene.to_wire()
    finally:
        PR.PresenceMixin.presence = real
    return got["v"].model_verdicts


def test_where_manim_raises_nothing_after_is_judged_and_what_comes_before_is() -> None:
    """A play that raises in Manim (an animation group with no animations): the model stops
    there as Manim does, no picture of Manim's exists past it, so a play after it is not refused;
    a refusable play before it still is."""
    x1, x0, x3, g0 = _g()
    s = TL.Scene(fps=30)
    s.add(g0)
    s.timeline = TL.Sequential(P.AnimationGroup(run_time=1), P.FadeOut(x0), P.Indicate(g0))
    assert _verdicts(s).raised
    x1, x0, x3, g0 = _g()
    s = TL.Scene(fps=30)
    s.add(g0)
    s.timeline = TL.Sequential(P.FadeOut(x0), P.Indicate(g0), P.AnimationGroup(run_time=1), TL.Wait(1))
    with pytest.raises(DiagnosticError, match="PLAY_READD_UNKNOWN"):
        s.to_wire()


def test_the_trees_own_arm_is_mains_reference_and_never_builds() -> None:
    """The tree's arm draws a scene the default refuses as main's tree does (the harnesses'
    reference), and a build never compiles on it."""
    from palladion.timeline.listpresence import TREE, TREE_ONLY

    def scene():
        x1, x0, x3, g0 = _g()
        s = TL.Scene(fps=30)
        s.add(g0)
        s.timeline = TL.Sequential(P.FadeOut(x0), P.Indicate(g0), P.Indicate(x1, run_time=0.01))
        return s

    with pytest.raises(DiagnosticError, match="PLAY_READD_UNKNOWN"):
        scene().to_wire()
    for arm in (TREE, TREE_ONLY):
        scene()._to_wire(arm)
        with pytest.raises(ValueError, match="a build compiles on the model's arm"):
            scene()._to_wire(arm, for_build=True)


def test_uncreates_end_state_comes_back_degenerate(pld_ir) -> None:
    """Uncreate leaves its object as its last frame made it (no restore at its clean-up): the
    Star comes back with the next play as one point, the release's: through its collection on
    the model's arm (scaled by the Indicate about the collection's centre), and as itself on
    the tree's (cp_top_uncreate: Indicate about its own centre, the point)."""
    from palladion.animation.tests import golden

    for name, stop, ys in (("cp_uncreate", False, (1.0, 1.2, 1.0012691639718057)),
                           ("cp_top_uncreate", True, (1.0, 1.0, 1.0))):
        ev = golden.Evaluated(pld_ir.exe, _scene(name, "exact", stop), Path(pld_ir.tmp), name=f"uncreate_{name}")
        star = next(n for n in ev.nodes if n.get("key") == "St")
        key = f"#{star['id']}"
        ev.ids.setdefault(key, str(star["id"]))
        for frame, y in zip((30, 45, 59), ys, strict=True):
            pts = ev.points(key, frame)
            assert pts.max(axis=0)[:2] - pts.min(axis=0)[:2] == pytest.approx([0.0, 0.0], abs=1e-6), frame
            assert pts[0][:2] == pytest.approx([0.0, y], abs=1e-5), frame


# -- the closed shape (C3's ruling on the high read of e657bc5ad): what is outside it refuses ------------------
def _flex(*keys):
    from palladion.layout import Flex
    from palladion.layout.tests.test_vocabulary import rect

    members = [rect(key=k) for k in keys]
    return Flex(*members, gap=0.3, key="row"), members


def _readd_refused(scene_or_items, add=(), why=None) -> None:
    with pytest.raises(DiagnosticError, match="PLAY_READD_UNKNOWN") as e:
        scene_or_items.to_wire() if isinstance(scene_or_items, TL.Scene) else _stopped(*scene_or_items, add=add)
    assert why is None or why in str(e.value), str(e.value)


def test_a_group_given_its_group_is_not_the_closed_shape() -> None:
    """C1: `group=VGroup(x)` after `FadeOut(x)`: Manim adds the group given, and x with it."""
    x = P.Square(key="x")
    _readd_refused([P.FadeOut(x), P.AnimationGroup(P.Indicate(x), group=P.VGroup(x))], add=(x,),
                   why="an animation group's members")


def test_a_raise_at_a_frame_judges_what_begins_before_its_play_ends() -> None:
    """C2: the owners' table raises at a frame of a play (an empty group's member set up, behind
    an unrelated replacement that runs the table): the succession that begins before then is
    judged, not taken to begin after the raise."""
    x, p, q = P.Square(key="x"), P.Circle(key="p"), P.Triangle(key="q")
    _readd_refused([P.ReplacementTransform(p, q), P.FadeOut(x),
                    TL.Succession(P.Indicate(x), P.AnimationGroup(run_time=1))], add=(x, p))


def test_a_play_beside_others_is_asked_at_its_own_start_and_refused() -> None:
    """C3: an animation in a Parallel starts at its own time (`.at(2)`), after its play's begin
    where Manim's play adds: not the closed shape, refused."""
    x, y = P.Square(key="x"), P.Circle(key="y")
    _readd_refused([P.FadeOut(x), TL.Parallel(P.Indicate(x).at(2), P.Indicate(y, run_time=3))], add=(x, y),
                   why="begins after its play")


ORDER = json.loads((Path(__file__).parent / "group_readd_ce.json").read_text())["order"]


def _painted(items, add, keys, mid=False) -> tuple:
    """The PLAY_PAINT_ORDER warnings of the scene, the model stopped (`_stopped`), and the tree's
    paint order (bottom to top) of the shapes keyed `keys` after its last play (`mid`: five
    frames into its first): what `group_readd_ce.json`'s `order` holds for Manim's."""
    import warnings

    from palladion.timeline.presence import PaintOrderWarning

    from . import listdiff as LD
    from .wiremodel import Model

    with warnings.catch_warnings(record=True) as seen:
        warnings.simplefilter("always")
        m = Model(_stopped(*items, add=add))
    read = LD.Read(m, LD.solve(m, 30))
    frame = read.starts()[0] + 5 if mid else read.starts()[-1] - 1
    return ([w for w in seen if issubclass(w.category, PaintOrderWarning)],
            [k for k in read.drawn(frame) if k in keys])


def _squares(*keys):
    return [P.Square(key=k).shift(P.RIGHT * 0.25 * i) for i, k in enumerate(keys)]


def _warns(w, cases: tuple, at, later: int = 0) -> None:
    """The scene's one PLAY_PAINT_ORDER warning: at the animation `at`'s line (the first play
    that qualifies), naming `later` later plays and exactly the cases `cases`."""
    from palladion.timeline.presence import PAINT_ORDER_CASES

    text = str(w.message)
    named = "; ".join(PAINT_ORDER_CASES[c] for c in ("members", "adds") if c in cases)
    assert "PLAY_PAINT_ORDER" in text and f"to the top ({named})." in text, text
    assert (w.filename, w.lineno) == tuple(at.site) and text.startswith(f"{at.site[0]}:{at.site[1]}: "), text
    head = f"PLAY_PAINT_ORDER: {type(at).__name__}"
    said = f"{head} and {later} later play{'' if later == 1 else 's'}: " if later else f"{head}: "
    assert said in text, text


def test_an_animation_groups_subject_warns_and_keeps_the_trees_order(pld_ir) -> None:
    """C1's shape: Manim adds the animation group's own Group of its members, a on top of c
    (as `Indicate(VGroup(a))` does, the `group_reslot` row); the tree keeps a below c, and says so."""
    a, c = _squares("a", "c")
    play = P.AnimationGroup(P.Indicate(a))
    (w,), got = _painted([play], (a, c), ("a", "c"))
    _warns(w, ("members",), play)
    assert "keeps Square 'a' at its place" in str(w.message) and "may move it to the top" in str(w.message)
    assert got == ["a", "c"] != ORDER["group_reslot"]


def test_each_play_of_a_group_not_added_as_itself_warns(pld_ir) -> None:
    """C2's shape: `Indicate(VGroup(a))`, then `Indicate(g)` of a group whose members were added
    one by one (Manim: `group_named`); one warning for the scene, at the first play and naming
    the second, the tree's order kept."""
    a, b, c = _squares("a", "b", "c")
    g = P.VGroup(a, b)
    first, second = P.Indicate(P.VGroup(a)), P.Indicate(g)
    (w,), got = _painted([first, second], (a, b, c), ("a", "b", "c"))
    _warns(w, ("members",), first, later=1)
    assert got == ["a", "b", "c"] != ORDER["group_named"]


def test_two_group_subjects_in_one_play_warn_once(pld_ir) -> None:
    """C3's shape: two groups of the same members in one play (Manim's second add skips what the
    first brought in): one warning for the play and its case, the tree's order kept."""
    a, b, c = _squares("a", "b", "c")
    first = P.Indicate(P.VGroup(a, b))
    (w,), got = _painted([TL.Parallel(first, P.FadeOut(P.VGroup(b, a)))], (a, b, c), ("a", "b", "c"), mid=True)
    _warns(w, ("members",), first)
    assert "at their place" in str(w.message) and "may move them to the top" in str(w.message)
    assert got == ["a", "b", "c"]


def test_an_introducer_of_a_new_group_warns(pld_ir) -> None:
    """I4's shape: `FadeIn(VGroup(a))` with a on: Manim's set-up adds the group, a to the top;
    the tree keeps a where it is: both cases, in one warning at the FadeIn."""
    a, c = _squares("a", "c")
    play = P.FadeIn(P.VGroup(a))
    (w,), got = _painted([play], (a, c), ("a", "c"))
    _warns(w, ("members", "adds"), play)
    assert got == ["a", "c"]


def test_a_readd_beside_an_introducer_warns(pld_ir) -> None:
    """Manim adds the non-introducers' subjects before the introducers' set-up (scene.py:523,
    begin_animations: the `phase_order` row, x below y); the tree places in its own order."""
    x, y = _squares("x", "y")
    fade = P.FadeIn(y)
    (w,), got = _painted([P.FadeOut(x), TL.Parallel(fade, P.Indicate(x))], (x,), ("x", "y"))
    _warns(w, ("adds",), fade)
    assert got == ["y", "x"] != ORDER["phase_order"]


def test_a_nested_composition_warns(pld_ir) -> None:
    """The low read's first finding: a play's composition at any depth is read."""
    a, c = _squares("a", "c")
    fade = P.FadeIn(P.VGroup(a))
    (w,), _ = _painted([TL.Parallel(TL.Parallel(fade, TL.Wait(1)), TL.Wait(1))], (a, c), ("a", "c"))
    _warns(w, ("members", "adds"), fade)


def test_an_owners_members_and_subjects_warn(pld_ir) -> None:
    """The low read's second finding: an owner with members (Axes, its axis) is a subject that
    holds members; the axis's FadeIn adds a subject. One warning for the scene, at the first
    play that qualifies (the axis's own FadeOut where the axis holds members), with both cases;
    the Indicate of the Axes is among the later plays."""
    ax = P.Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    fade_out, fade_in, ind = P.FadeOut(ax.x_axis), P.FadeIn(ax.x_axis), P.Indicate(ax)
    (w,), _ = _painted([fade_out, fade_in, ind], (ax,), ())
    first = next((p for p in (fade_out, fade_in) if p.site[1] == w.lineno), None)
    assert first is not None, str(w.message)
    _warns(w, ("members", "adds"), first, later=2 if first is fade_out else 1)


def test_a_lone_introduction_of_a_handle_with_no_members_does_not_warn(pld_ir) -> None:
    """The tree places a lone introduction of a handle with no members, in no group, on top where
    it comes on, as Manim's add does: no warning. Beside another animation, or of a group's
    member, it warns (`adds`)."""
    a, c = _squares("a", "c")
    seen, _ = _painted([P.FadeIn(a)], (c,), ("a", "c"))
    assert seen == []
    a, c = _squares("a", "c")
    fade = P.FadeIn(a)
    (w,), _ = _painted([TL.Parallel(fade, P.Indicate(c))], (c,), ("a", "c"))
    _warns(w, ("adds",), fade)
    a, b, c = _squares("a", "b", "c")
    g = P.VGroup(a, b)  # held: a's group lives on
    fade = P.FadeIn(a)
    (w,), _ = _painted([fade], (b, c), ("a", "b", "c"))
    _warns(w, ("adds",), fade)
    assert a in g.submobjects


def test_a_scene_warns_once_and_names_at_most_eight_handles(pld_ir) -> None:
    """C3's once-per-scene form: ten plays that qualify give one warning, at the first, naming
    the nine later plays and the handles across them in first-firing order, at most eight and
    then how many more."""
    squares = _squares(*(f"k{i}" for i in range(10)))
    plays = [P.AnimationGroup(P.Indicate(q)) for q in squares]
    (w,), _ = _painted(plays, tuple(squares), ())
    _warns(w, ("members",), plays[0], later=9)
    shown = ", ".join(f"Square 'k{i}'" for i in range(8))
    assert f"keeps {shown}, and 2 more at their place" in str(w.message), str(w.message)


def test_handles_that_share_a_label_are_named_apart_and_counted(pld_ir) -> None:
    """The low read's second finding: ten distinct unkeyed squares, each in its own
    `AnimationGroup(Indicate(sq))`, are ten handles, not one `Square`: named apart (by the
    line that first names each, then by count), eight shown and two more, in the plural."""
    squares = [P.Square().shift(P.RIGHT * 0.25 * i) for i in range(10)]
    plays = [P.AnimationGroup(P.Indicate(q)) for q in squares]
    (w,), _ = _painted(plays, tuple(squares), ())
    _warns(w, ("members",), plays[0], later=9)
    text = str(w.message)
    line = plays[0].site[1]
    shown = ", ".join(f"Square at line {line} (#{i + 1})" for i in range(8))
    assert f"keeps {shown}, and 2 more at their place" in text and "may move them" in text, text


def test_a_second_export_of_the_scene_warns_no_more(pld_ir) -> None:
    """The low read's third finding: the warning is once per scene, not once per export. A
    second `to_wire()` of the same scene gives none; a scene whose plays changed since says
    it again (its text differs)."""
    import warnings

    from palladion.timeline.presence import PaintOrderWarning

    a, c = _squares("a", "c")
    s = TL.Scene(fps=30)
    z = P.Dot(key="Z").set_opacity(0)
    s.add(a, c, z)
    s.timeline = TL.Sequential(P.AnimationGroup(P.Indicate(a)), P.Indicate(z, run_time=0.01))

    def export() -> list:
        with warnings.catch_warnings(record=True) as seen:
            warnings.simplefilter("always")
            s.to_wire()
        return [w for w in seen if issubclass(w.category, PaintOrderWarning)]

    assert len(export()) == 1
    assert export() == []
    s.timeline = TL.Sequential(P.AnimationGroup(P.Indicate(a)), P.AnimationGroup(P.Indicate(c)),
                               P.Indicate(z, run_time=0.01))
    (w,) = export()
    assert "and 1 later play" in str(w.message), str(w.message)


def test_a_lazy_equation_given_as_a_group_is_refused_not_left_off() -> None:
    """The low read's first finding: an equation whose glyphs are not declared yet holds
    members it cannot show without declaring them. Faded out, then the `group=` of an
    animation group (Manim's subject, which its play adds back): taken as holding members,
    so the play is refused by name, not left off screen with nothing said."""
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex import SingleStringMathTex
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        eq = SingleStringMathTex("x")
        _readd_refused([P.FadeOut(eq), P.AnimationGroup(P.Wait(1), group=eq)], add=(eq,),
                       why="an animation group's members")


def test_the_closed_shape_paints_the_object_back_on_top(pld_ir) -> None:
    """The closed shape over an overlapping shape: Manim's add puts the object at the end of
    its list, so it paints above what stayed on screen, as the release does."""
    from palladion.ir import schema_fb as fb

    from . import listdiff as LD
    from .wiremodel import Model

    x, y = P.Square(key="x"), P.Square(key="y").shift(P.RIGHT * 0.5)
    s = TL.Scene(fps=30)
    z = P.Dot(key="Z").set_opacity(0)
    s.add(x, y, z)  # x below y
    s.timeline = TL.Sequential(P.FadeOut(x), P.Indicate(x), P.Indicate(z, run_time=0.01))
    m = Model(s.to_wire())
    read = LD.Read(m, LD.solve(m, 30))
    first = read.starts()[1]
    assert [k for k in read.drawn(first - 2) if k in ("x", "y")] == ["x", "y"]
    assert [k for k in read.drawn(first + 15) if k in ("x", "y")] == ["y", "x"]
    assert read.prop(m.node("x"), fb.PropertyId.Visible, first + 15)[0] > 0.5


def test_a_member_released_then_its_container_added_stays_refused() -> None:
    """I5: `Add(row)` after `row.animate.remove(b)` does not bring the released b on (as
    `introduce` walks it), so a later play of b is refused."""
    row, (a, b) = _flex("a", "b")
    _readd_refused([row.animate.remove(b), Add(row), b.animate.shift(P.RIGHT)], add=(row,))


def test_a_layout_pose_of_a_removed_container_is_refused() -> None:
    """I6: `row.animate.add(b)` after `FadeOut(row)`: the play changes what row holds (its added
    member is no stand-in), not the closed shape."""
    row, (a,) = _flex("a")
    from palladion.layout.tests.test_vocabulary import rect

    b = rect(key="b")
    _readd_refused([P.FadeOut(row), row.animate.add(b)], add=(row,), why="layout")


def test_an_object_removed_before_the_timeline_is_refused_when_played() -> None:
    """I7: `s.add(x); s.remove(x)`, then plays of x: x is on the scene's tree and never on
    screen, which Manim's play would put on: refused by name."""
    x = P.Square(key="x")
    s = TL.Scene(fps=30)
    z = P.Dot(key="Z").set_opacity(0)
    s.add(x, z)
    s.remove(x)
    s.timeline = TL.Sequential(P.FadeOut(x), P.Indicate(x), P.Indicate(z, run_time=0.01))
    _readd_refused(s, why="is not on screen before the play")


def test_a_family_only_ever_removed_is_refused() -> None:
    """I5: a removal with no presence before it. Never added, `FadeOut(x)` then `Indicate(x)`
    (Manim's play adds x to fade it); and a `scene.remove` of x before the timeline, then a
    play of a group holding it (the record names x, not the group)."""
    x = P.Square(key="x")
    _readd_refused([P.FadeOut(x), P.Indicate(x)], why="is not on screen before the play")
    x = P.Square(key="x")
    _readd_refused([P.FadeOut(x)], why="is not on screen before the play")  # a full-length fade alone
    # a remover under one frame (0.01 s at 30 fps), then a later play of x, which Manim's play
    # adds back; and two such removers in two plays
    for later in ([P.Indicate], [lambda x: TL.Wait(1), P.Indicate],
                  [lambda x: TL.Wait(1), lambda x: P.FadeOut(x, run_time=0.01)]):
        x = P.Square(key="x")
        _readd_refused([P.FadeOut(x, run_time=0.01), *(f(x) for f in later)], why="is not on screen before the play")
    # the same remover alone, bare or in an animation group, builds as on main
    for alone in (lambda x: P.FadeOut(x, run_time=0.01), lambda x: P.AnimationGroup(P.FadeOut(x, run_time=0.01))):
        _stopped(alone(P.Square(key="x")))
    x = P.Square(key="x")
    s = TL.Scene(fps=30)
    z = P.Dot(key="Z").set_opacity(0)
    s.add(x, z)
    s.remove(x)
    s.timeline = TL.Sequential(P.FadeOut(P.VGroup(x)), P.Indicate(z, run_time=0.01))
    _readd_refused(s, why="is not on screen before the play")


@pytest.mark.parametrize("beside", ["group", "group and its own group"])
def test_a_subject_another_animation_of_its_play_brings_on_at_its_begin_is_refused(beside) -> None:
    """The release grid's `an introducer member with no group=` rows (windows route): x, never
    added, comes on at the play's begin by a FadeIn inside an animation group of the same play,
    beside a plain Indicate(x). Where the model stops, refused by name (C3's fail-closed cut: an
    accepted cost on these synthetic forms, which main builds and the release grid matches;
    admitting them would take a rule beyond the rows)."""
    x, y = P.Dot(), P.Dot([-2, -1, 0])
    items = [P.AnimationGroup(P.FadeIn(x), P.Wait(1))]
    if beside == "group and its own group":
        items.append(P.AnimationGroup(P.Wait(1), group=x))
    _readd_refused([TL.Parallel(*items, P.Indicate(x, run_time=2))], add=(y,),
                   why="is not on screen before the play")


def test_the_readd_pass_reads_declarations_through_the_compiles_answers(monkeypatch) -> None:
    """M7: where the model stops, the re-add pass reads a remover's declaration (`flags`) through
    presence's one answer per item (`of`): its author method is called as often as with the pass
    left out."""
    import palladion.timeline.presence as PR

    class Gone(TL.Animation):
        calls = [0]

        def removes(self):
            Gone.calls[0] += 1
            return (self.mobject,)

    ran = [0]
    real = PR.PresenceMixin._readds

    def counted(self, *a, **k):
        ran[0] += 1
        return real(self, *a, **k)

    def count() -> int:
        Gone.calls[0] = 0
        x = P.Square(key="x")
        _stopped(Gone(x), P.Indicate(x), add=(x,))
        return Gone.calls[0]

    monkeypatch.setattr(PR.PresenceMixin, "_readds", counted)
    with_pass = count()
    assert ran[0] == 1
    monkeypatch.setattr(PR.PresenceMixin, "_readds", lambda self, *a, **k: None)
    assert with_pass == count() > 0
