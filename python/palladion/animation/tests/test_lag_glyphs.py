"""A lag over a family that holds a text or an equation (C3 V5).

Manim CE 0.20.1 staggers `family_members_with_points()` (`Animation.get_all_families_zipped`,
animation.py:284; `Transform`'s, transform.py:239; `interpolate_mobject`, animation.py:349-351;
each member's progress `get_sub_alpha`, animation.py:364-391), and a `Text` or `MathTex` has
no points of its own there (mobject.py:2492 filters `get_family`, mobject.py:2487-2490): its
letters or glyphs are the members, a space none. This build walks one whose glyphs are not
declared as one member, so a lagged animation that does not declare them is refused where
the counts differ (`reveal.refuse_lagged_glyphs`), and a lagged form that records no list
of what its lag walks is refused over such a typeset (`reveal.refuse_unrecorded_lag`). The
structures are composed (`text.tests.conftest.letters`,
`tex.tests.conftest.fake_structure`): one glyph per letter or command, none for a space.
"""

from __future__ import annotations


import pytest

import palladion as P
from palladion.glyphs.parts import TypesetGlyph
from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait


PID = fb.PropertyId


class _Composed:
    """Letters for a text, the fake structure for an equation."""

    def __init__(self):
        from palladion.tex.tests.conftest import FakeStructures
        from palladion.text.tests.conftest import Letters

        self.text, self.tex = Letters(), FakeStructures()

    def _of(self, request):
        return self.text if request.kind == "text" else self.tex

    def structure(self, request):
        return self._of(request).structure(request)

    def ink_box(self, request):
        return self._of(request).ink_box(request)


@pytest.fixture(autouse=True)
def composed():
    with using_measure_provider(_Composed()) as p:
        yield p


def _typeset(kind: str, source: str = "ab"):
    return P.Text(source, font_size=30) if kind == "text" else P.MathTex(source)


def _scene(anim, on, *, before=()) -> Scene:
    scene = Scene(fps=30)
    if on is not None:
        scene.add(on)
    scene.timeline = Sequential(Wait(1 / 30, key="before"), *before, anim, Wait(1 / 30, key="after"))
    return scene


def _build(make, on: bool, kind: str, source: str = "ab", lag: float = 0.5):
    t = _typeset(kind, source)
    s = P.Square(side_length=0.5).next_to(t, P.RIGHT)
    g = P.VGroup(t, s)
    _scene(make(g, t, s, lag), g if on else None).to_wire()
    return t, g


def _homotopy(x, y, z, u):
    return (x + 0.1 * u, y, z)


def _complex(z, u):
    return z + 0.1 * u


# Each animation whose release counterpart staggers its subject's family members with points,
# with the release's line that does: (name, make(g, t, s, lag), on screen before, CE line).
LAGGED = [
    ("FadeIn", lambda g, t, s, lag: P.FadeIn(g, lag_ratio=lag), False,
     "fading.py:34 _Fade(Transform) -> transform.py:239"),
    ("FadeOut", lambda g, t, s, lag: P.FadeOut(g, lag_ratio=lag), True,
     "fading.py:34 _Fade(Transform) -> transform.py:239"),
    ("Wiggle", lambda g, t, s, lag: P.Wiggle(g, lag_ratio=lag), True,
     "indication.py:553 interpolate_submobject, via animation.py:349-351"),
    ("SpinInFromNothing", lambda g, t, s, lag: P.SpinInFromNothing(g, lag_ratio=lag), False,
     "growing.py:214 SpinInFromNothing(GrowFromCenter) -> growing.py:49 GrowFromPoint(Transform) -> transform.py:239"),
    ("Rotate", lambda g, t, s, lag: P.Rotate(g, 1.0, axis=P.RIGHT, lag_ratio=lag), True,
     "rotation.py:115 Rotate(Transform) -> transform.py:239"),
    ("CyclicReplace", lambda g, t, s, lag: P.CyclicReplace(t, s, lag_ratio=lag), True,
     "transform.py:703 CyclicReplace(Transform) -> transform.py:239"),
    ("Swap", lambda g, t, s, lag: P.Swap(t, s, lag_ratio=lag), True,
     "transform.py:749 Swap(CyclicReplace) -> transform.py:239"),
    ("ApplyWave", lambda g, t, s, lag: P.ApplyWave(g, lag_ratio=lag), True,
     "indication.py:358 ApplyWave(Homotopy) -> movement.py:97 interpolate_submobject, via animation.py:349-351"),
    ("Homotopy", lambda g, t, s, lag: P.Homotopy(_homotopy, g, lag_ratio=lag), True,
     "movement.py:31 Homotopy(Animation) -> movement.py:97 interpolate_submobject, via animation.py:349-351"),
    ("SmoothedVectorizedHomotopy", lambda g, t, s, lag: P.SmoothedVectorizedHomotopy(_homotopy, g, lag_ratio=lag),
     True, "movement.py:111 SmoothedVectorizedHomotopy(Homotopy) -> movement.py:112 interpolate_submobject"),
    ("ComplexHomotopy", lambda g, t, s, lag: P.ComplexHomotopy(_complex, g, lag_ratio=lag), True,
     "movement.py:124 ComplexHomotopy(Homotopy) -> movement.py:97 interpolate_submobject"),
    ("ApplyPointwiseFunction",
     lambda g, t, s, lag: P.ApplyPointwiseFunction(lambda p: p + P.UP * 0.1, g, lag_ratio=lag), True,
     "transform.py:502 ApplyPointwiseFunction(ApplyMethod) -> transform.py:453 ApplyMethod(Transform) -> "
     "transform.py:239"),
    ("ApplyMatrix", lambda g, t, s, lag: P.ApplyMatrix([[1.0, 0.2], [0.0, 1.0]], g, lag_ratio=lag), True,
     "transform.py:637 ApplyMatrix(ApplyPointwiseFunction) -> transform.py:239"),
    ("ApplyComplexFunction", lambda g, t, s, lag: P.ApplyComplexFunction(lambda z: z + 0.1, g, lag_ratio=lag), True,
     "transform.py:688 ApplyComplexFunction(ApplyMethod) -> transform.py:239"),
]
WARPS = {"ApplyWave", "Homotopy", "SmoothedVectorizedHomotopy", "ComplexHomotopy", "ApplyPointwiseFunction",
         "ApplyMatrix", "ApplyComplexFunction"}


@pytest.mark.parametrize("kind", ["text", "tex"])
@pytest.mark.parametrize("name, make, on, ce", LAGGED, ids=[c[0] for c in LAGGED])
def test_a_lag_over_a_typeset_of_several_glyphs_is_refused_by_name(name, make, on, ce, kind) -> None:
    """The release staggers each glyph (`ce`), this build the typeset as one member."""
    with pytest.raises(NotImplementedError) as e:
        _build(make, on, kind)
    msg = str(e.value)
    assert msg.startswith(f"{name}(lag_ratio=0.5) staggers the drawn members of ")
    assert ("each of the 2 letters of <Text>" if kind == "text" else "each of the 2 glyphs of <MathTex>") in msg
    assert msg.endswith("Set lag_ratio=0 on it: every member then animates at once, with no stagger, where Manim "
                        "staggers them one letter or glyph at a time")


@pytest.mark.parametrize("kind", ["text", "tex"])
@pytest.mark.parametrize("name, make, on, ce", LAGGED, ids=[c[0] for c in LAGGED])
def test_the_remedy_builds_as_worded(name, make, on, ce, kind) -> None:
    """lag_ratio=0: the release's `get_sub_alpha` gives every member the animation's own
    progress (animation.py:384-391 with lag_ratio 0), as this build's unlagged form does."""
    _build(make, on, kind, lag=0)


@pytest.mark.parametrize("kind", ["text", "tex"])
@pytest.mark.parametrize("name, make, on, ce", LAGGED, ids=[c[0] for c in LAGGED])
def test_a_typeset_of_one_glyph_is_one_member_on_both_sides_and_builds(name, make, on, ce, kind) -> None:
    """One glyph with ink is one member in the release (mobject.py:2492: the typeset has no
    points, its one glyph path has) and here (the typeset's ink box): the lag is the same."""
    _build(make, on, kind, source="a")


def test_a_space_is_no_glyph_so_a_text_of_one_letter_and_spaces_builds() -> None:
    """The release makes no member for a space (text_mobject.py:527-529: without
    `disable_ligatures` the members are the glyph paths Pango drew, and a space draws none;
    a dry run of the release gives `Text("a b  c")` 3 members)."""
    fade = LAGGED[0][1]
    _build(fade, False, "text", source=" a ")
    with pytest.raises(NotImplementedError, match="each of the 2 letters of <Text>"):
        _build(fade, False, "text", source="a b")


def test_a_typeset_of_no_glyph_beside_other_members_is_refused_and_alone_builds() -> None:
    """A text of spaces has no points in the release and no members (mobject.py:2492), so it
    takes no place in the lag; undeclared, it is one member here, which would shift the
    others' places. Alone it draws nothing on either side."""
    with pytest.raises(NotImplementedError, match=r"<Text>, which draws no glyph, has no points and takes no place "
                                                  r"in the lag; this build would stagger <Text> as one member"):
        _build(LAGGED[0][1], False, "text", source="  ")
    t = P.Text("  ")
    _scene(P.FadeIn(t, lag_ratio=0.5), None).to_wire()


def test_a_member_added_to_a_text_of_one_letter_is_a_member_on_both_sides_and_admitted() -> None:
    """`Text("a").add(square)`: the release's family is the letter's path, then the square
    (mobject.py:2487-2492); here the text (one member, its one letter) and the square. Only
    the typeset's own glyphs count, so the lag is not refused: a Homotopy builds, and a fade
    meets only its own refusal of a node that paints and carries (`fading._painted`), as
    on main."""
    def text():
        t = P.Text("a", font_size=30)
        t.add(P.Square(side_length=0.3).next_to(t, P.RIGHT))
        return t

    t = text()
    _scene(P.Homotopy(_homotopy, t, lag_ratio=0.5), t).to_wire()
    t = text()
    with pytest.raises(NotImplementedError, match="paints and also carries other members"):
        _scene(P.FadeIn(t, lag_ratio=0.5), None).to_wire()


# Refusals that do not depend on the lag come first, so the lag's remedy is never offered
# where it would not build: each subject is refused at lag 0.5 as at lag 0.
def _surface():
    return P.ParametricSurface(lambda u, v: (u, v, 0.0), resolution=2)


def _inside_an_owner(t):
    """`t` and a square drawn inside a rigid owner (its node the owner's child), grouped,
    and what is on screen: the text and the owner."""
    from .golden import Owned

    sq = P.Square(side_length=0.3).shift(P.RIGHT)
    owner = Owned(sq)
    return P.VGroup(t, sq), (t, owner)


OVERLAPS = [
    ("ApplyPointwiseFunction, not affine, of a group that is not a vector group",  # an affine map builds
     lambda t: (P.Group(t, P.Square(side_length=0.3).shift(P.RIGHT)),) * 2,
     lambda g, lag: P.ApplyPointwiseFunction(lambda p: p + P.UP * 0.1 * p[0] * p[0], g, lag_ratio=lag)),
    ("Homotopy of a group holding a surface, which has no points to warp",
     lambda t: (P.Group(t, _surface()),) * 2, lambda g, lag: P.Homotopy(_homotopy, g, lag_ratio=lag)),
    ("Rotate out of the plane of a member drawn inside a rigid owner", _inside_an_owner,
     lambda g, lag: P.Rotate(g, 1.0, axis=P.RIGHT, lag_ratio=lag)),
]


@pytest.mark.parametrize("name, subject, make", OVERLAPS, ids=[c[0] for c in OVERLAPS])
def test_a_refusal_that_does_not_depend_on_the_lag_comes_first(name, subject, make) -> None:
    from palladion.ir.diagnostics import DiagnosticError

    def message(lag):
        g, on = subject(_typeset("text"))
        scene = _scene(make(g, lag), None)
        scene.add(*(on if isinstance(on, tuple) else (on,)))
        try:
            scene.to_wire()
        except (NotImplementedError, ValueError, TypeError, DiagnosticError) as e:
            return f"{type(e).__name__}: {e}"
        return None

    unlagged = message(0)
    assert unlagged is not None, f"{name}: builds without a lag, so it is no overlap"
    assert message(0.5) == unlagged


# -- declared typesets -----------------------------------------------------------------------
def _effective(model, n: int, pid: int, k: int, spans) -> float:
    """`pid` of node `n` at frame `k`, times every ancestor's opacity: what is drawn."""
    from palladion.core.properties import UNSET

    v = model.value(n, pid, k, spans, unset=UNSET[pid])[0]
    while n >= 0:
        v *= model.value(n, PID.Opacity, k, spans, unset=UNSET[PID.Opacity])[0]
        n = model.parents[n]
    return v


def _wire(scene: Scene, labels=("before", "f", "after")):
    from palladion.timeline.tests.wiremodel import Model

    from .test_typeset_reveals import _in_succession, _spans

    model = Model(scene.to_wire())
    return model, _spans(model, 30, _in_succession(model, 30, labels))


@pytest.mark.parametrize("kind", ["text", "tex"])
def test_a_declared_typeset_is_walked_by_its_glyphs_at_the_releases_progress(kind) -> None:
    """Declared (here by `declare_glyphs`, as `Write` declares at the hand-over), a
    typeset has no points of its own and its glyphs are the members, in its family's order:
    the count and order the release's `family_members_with_points` gives, as the golden
    `v5_typeset_reveals` shows for a text ("Write a text of 21 letters: 2 s, lag 4/21") and an
    equation ("Create an equation: one glyph after another"). Each member's drawn opacity at
    every frame is the release's `get_sub_alpha` (animation.py:384-391) of it, index i of 3
    under lag 0.5, its rate function `smooth` (the rate goldens hold it to the release's)."""
    t = _typeset(kind)
    t.declare_glyphs()
    s = P.Square(side_length=0.5, fill_opacity=1.0).next_to(t, P.RIGHT)
    g = P.VGroup(t, s)
    scene = _scene(P.FadeIn(g, lag_ratio=0.5, run_time=1.0, key="f"), None)
    scene.to_wire()
    members = g.family_members_with_points()
    assert [isinstance(m, TypesetGlyph) for m in members] == [True, True, False]
    assert members[0].get_center()[0] < members[1].get_center()[0]
    for i, m in enumerate(members):
        m.node.key = f"m{i}"
    model, spans = _wire(scene)
    for i in range(3):
        n = model.node(f"m{i}")
        for k in range(31):
            want = float(P.smooth(min(max(k / 30 * 2.0 - i * 0.5, 0.0), 1.0)))
            got = _effective(model, n, PID.FillOpacity, 1 + k, spans)
            assert got == pytest.approx(want, abs=1e-9), f"member {i}, frame {k}"


def test_a_declared_typeset_of_no_glyph_takes_no_place_in_the_lag() -> None:
    """Declared, a text of spaces has no members, as in the release (mobject.py:2492): the
    square beside it is member 0 of 1, at the animation's own progress."""
    t = P.Text("  ")
    t.declare_glyphs()
    s = P.Square(side_length=0.5, fill_opacity=1.0, key="sq")
    scene = _scene(P.FadeIn(P.VGroup(t, s), lag_ratio=0.5, run_time=1.0, key="f"), None)
    model, spans = _wire(scene)
    n = model.node("sq")
    for k in range(31):
        assert _effective(model, n, PID.FillOpacity, 1 + k, spans) == pytest.approx(float(P.smooth(k / 30)), abs=1e-9)


@pytest.mark.parametrize("name, make, on, ce", [c for c in LAGGED if c[0] in WARPS],
                         ids=[c[0] for c in LAGGED if c[0] in WARPS])
def test_a_warp_of_a_declared_typeset_of_several_glyphs_under_a_lag_is_refused(name, make, on, ce) -> None:
    """Declared by an earlier `Write`, the typeset is walked by its glyphs, as the release's
    members are (`ce`); each glyph warped on its own is not checked against the release's
    frames, so the lag is refused, and its remedy builds."""
    for lag in (0.5, 0):
        t = _typeset("text")
        s = P.Square(side_length=0.5).next_to(t, P.RIGHT)
        g = P.VGroup(t, s)
        scene = _scene(make(g, t, s, lag), None, before=(P.Write(g),))
        if lag:
            with pytest.raises(NotImplementedError, match=rf"^{name}\(lag_ratio=0.5\) staggers the drawn members of "
                                                          r".*, and 2 letters of <Text> are among them"):
                scene.to_wire()
        else:
            scene.to_wire()


# -- the members a lag walks: recorded by each form, or refused ------------------------------
def test_texts_of_spaces_alone_draw_nothing_on_either_side_and_build() -> None:
    """Two texts of spaces have no members in the release (mobject.py:2492) and draw
    nothing here: no member that draws takes another place."""
    _scene(P.FadeIn(P.VGroup(P.Text(" "), P.Text("  ")), lag_ratio=0.5), None).to_wire()


def test_a_lagged_warp_of_an_equations_part_is_refused_and_unlagged_builds() -> None:
    """`MathTex("ab")[0]`, the equation's one part: the release's members are its two glyph
    paths (tex_mobject.py:526 `MathTexPart`; mobject.py:2492), each warped on its own by
    `Homotopy.interpolate_submobject` (movement.py:97) at its own sub-alpha."""
    for lag in (0.5, 0):
        eq = P.MathTex("ab")
        scene = _scene(P.Homotopy(_homotopy, eq[0], lag_ratio=lag), eq)
        if lag:
            with pytest.raises(NotImplementedError, match=r"^Homotopy\(lag_ratio=0.5\) staggers the drawn members"):
                scene.to_wire()
        else:
            scene.to_wire()


def _forms() -> list:
    """Every lagged form class of the SDK's vocabulary."""
    from palladion.timeline.animation import Animation

    return sorted({v for v in vars(P).values() if isinstance(v, type) and issubclass(v, Animation)},
                  key=lambda c: c.__name__)


def test_the_forms_proved_to_stagger_nothing_are_named_with_the_releases_line() -> None:
    """The allow-list of the fail-closed rule (`reveal.refuse_unrecorded_lag`): a form whose
    release counterpart staggers nothing under a lag, each naming the release's line. Today
    `Rotating` alone (rotation.py:109-119: `interpolate_mobject` turns the whole by its own
    alpha)."""
    allowed = {c.__name__: c.__dict__["_staggers_nothing"] for c in _forms() if "_staggers_nothing" in c.__dict__}
    assert allowed == {"Rotating": "rotation.py:109-119"}
    t = P.Text("ab", font_size=30)
    _scene(P.Rotating(t, run_time=1.0, lag_ratio=0.5), t).to_wire()


def test_a_lagged_form_that_records_no_members_is_refused_over_a_typeset() -> None:
    """Fails closed: a lagged form that keeps no list of what its lag walks is refused where
    its subject holds a typeset of several glyphs not declared (the release's members are its
    letters, mobject.py:2492), and builds over members that are one on both sides."""
    from palladion.animation._base import ManimAnimation

    class Unrecorded(ManimAnimation):
        def changes(self):
            return []

    t = _typeset("text")
    with pytest.raises(NotImplementedError, match=r"^Unrecorded\(lag_ratio=0.5\) staggers the drawn members of "
                                                  r"<Text> .*this build does not record which members Unrecorded's "
                                                  r"lag walks"):
        _scene(Unrecorded(t, lag_ratio=0.5), t).to_wire()
    t = _typeset("text")
    _scene(Unrecorded(t, lag_ratio=0), t).to_wire()
    sq = P.Square()
    _scene(Unrecorded(P.VGroup(sq, P.Circle()), lag_ratio=0.5), sq).to_wire()


@pytest.mark.parametrize("kind", ["text", "tex"])
def test_fade_transform_pieces_under_a_lag_over_a_typeset(kind) -> None:
    """The release's `FadeTransform` and `FadeTransformPieces` stagger the family members
    with points of the group of source and target (`get_all_families_zipped`,
    transform.py:884-885, is `Animation`'s, animation.py:284): a text's letters. Its set-up
    here keeps no list of what its lag walks (the fail-closed rule would refuse it over a
    typeset walked as one member), and its set-up reads the pieces (`_ghosts` reads
    `submobjects`, which declares a typeset's glyphs), so it walks the glyphs and builds."""
    a, b = _typeset(kind), _typeset(kind, "cd").shift(P.RIGHT)
    _scene(P.FadeTransformPieces(a, b, lag_ratio=0.5), a).to_wire()
    assert a.glyphs_declared


def test_the_owners_rows_of_texts_and_equations_are_refused_and_build_on_the_remedy_as_worded() -> None:
    """The owner's S10_Inverse plays `FadeIn(row, lag_ratio=0.3)` over two rows of
    `VGroup(Text("on:"), icon, MathTex(r"\\to"), icon)` (repair/scenes.py:1227, :1229). The
    release staggers 14 members there (`v5_lagged_typeset_fades`, its S10 case), this build
    would stagger the typesets as one member each: refused, naming what the remedy changes
    (no stagger, where Manim staggers letter by letter). Its advice taken literally, the
    scene builds."""
    def rows():
        def icon():
            return P.VGroup(P.Square(side_length=0.3), P.Circle(radius=0.1))

        on = P.VGroup(P.Text("on:", font_size=30), icon(), P.MathTex(r"\to", font_size=40), icon()).arrange(P.RIGHT)
        off = P.VGroup(P.Text("off:", font_size=30), icon(), P.MathTex(r"\to", font_size=40), icon()).arrange(P.RIGHT)
        return on, off

    def scene(lag):
        on, off = rows()
        s = Scene(fps=30)
        s.timeline = Sequential(P.FadeIn(on, lag_ratio=lag, run_time=1.4), P.FadeIn(off, lag_ratio=lag, run_time=1.4))
        return s

    with pytest.raises(NotImplementedError) as refused:
        scene(0.3).to_wire()
    text = str(refused.value)
    assert text.startswith("FadeIn(lag_ratio=0.3) staggers the drawn members of VGroup(<Text>, "), text
    assert "in Manim each of the 3 letters of <Text> is a member" in text, text
    assert text.endswith("Set lag_ratio=0 on it: every member then animates at once, with no stagger, where Manim "
                         "staggers them one letter or glyph at a time"), text
    scene(0).to_wire()


@pytest.mark.parametrize("kind", ["text", "tex"])
def test_a_groups_lag_times_its_animations_and_is_not_refused(kind) -> None:
    """`Blink` (indication.py:668: a `Succession` of `UpdateFromFunc`s setting the whole
    subject's opacity) and `Broadcast` (specialized.py:15: a `LaggedStart` of `Restore`s of
    copies, each at lag 0) lag their animations, not the subject's members
    (`build_animations_with_timings`, composition.py:146-160): a typeset is set whole there
    as here, so they build over a text or an equation as on main (the authoring grid's
    cells; the timing at every frame is the goldens `v5_indication`'s Blink and
    `v5_specialized`'s Broadcast)."""
    t = _typeset(kind)
    _scene(P.Blink(t), t).to_wire()
    t = _typeset(kind)
    _scene(P.Broadcast(t), t).to_wire()
    t = _typeset(kind)
    g = P.VGroup(t, P.Square(side_length=0.5).next_to(t, P.RIGHT))
    _scene(P.Blink(g, lag_ratio=1), g).to_wire()


def test_an_escaped_backslash_is_no_command() -> None:
    """`a\\\\vdots`: TeX reads `\\\\` (a line break), then the letters `vdots`."""
    from palladion.glyphs.structure import differences_in

    assert differences_in(r"a\\vdots b") == []
    assert [c for c, _ in differences_in(r"a\\\vdots b")] == [r"\vdots"]
    assert [c for c, _ in differences_in(r"a \vdots b")] == [r"\vdots"]
