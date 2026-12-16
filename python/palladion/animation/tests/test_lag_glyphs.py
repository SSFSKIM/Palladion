"""A lag over a family that holds a text or an equation (C3 V5).

Manim CE 0.20.1 staggers `family_members_with_points()` (`Animation.get_all_families_zipped`,
animation.py:284; `Transform`'s, transform.py:239; `interpolate_mobject`, animation.py:349-351;
each member's progress `get_sub_alpha`, animation.py:364-391), and a `Text` or `MathTex` has
no points of its own there (mobject.py:2492 filters `get_family`, mobject.py:2487-2490): its
letters or glyphs are the members, a space none. This build walks one whose glyphs are not
declared as one member, so a lagged animation that does not declare them is refused where
the counts differ (`reveal.refuse_lagged_glyphs`); a typeset holding a construct whose glyphs
differ from Manim's (`glyphs.structure.GLYPH_DIFFERENCES`) is warned of under any lag
(`reveal.warn_glyph_differences`). The structures are composed (`text.tests.conftest.letters`,
`tex.tests.conftest.fake_structure`): one glyph per letter or command, none for a space.
"""

from __future__ import annotations

import warnings

import pytest

import palladion as P
from palladion.glyphs.parts import TypesetGlyph
from palladion.ir import schema_fb as fb
from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential, Wait

from ..reveal import GlyphTimingWarning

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
    assert msg.endswith("Write it with lag_ratio=0: every member then moves at once, where Manim staggers them")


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
    ("ApplyPointwiseFunction of a group that is not a vector group",
     lambda t: (P.Group(t, P.Square(side_length=0.3).shift(P.RIGHT)),) * 2,
     lambda g, lag: P.ApplyPointwiseFunction(lambda p: p + P.UP * 0.1, g, lag_ratio=lag)),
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


# -- the named differences -------------------------------------------------------------------
def _entries():
    from palladion.glyphs.structure import GLYPH_DIFFERENCES

    return [(c, next(iter(d.cases))) for c, d in GLYPH_DIFFERENCES.items()]


def _end(lag, make, source):
    """Each glyph's drawn fill opacity and visible end at the end of `make(eq, lag)`, and
    the warnings it gives."""
    eq = P.MathTex(source)
    eq.declare_glyphs()
    f = make(eq, lag)
    f.key = "f"
    scene = _scene(f, None)
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        scene.to_wire()
    glyphs = eq.family_members_with_points()
    for i, m in enumerate(glyphs):
        m.node.key = f"g{i}"
    model, spans = _wire(scene)
    end = 1 + round(f.run_time * 30)
    state = [v for i in range(len(glyphs)) for v in (
        _effective(model, model.node(f"g{i}"), PID.FillOpacity, end, spans),
        model.value(model.node(f"g{i}"), PID.TrimEnd, end, spans, unset=(1.0,))[0])]
    return state, [w for w in caught if issubclass(w.category, GlyphTimingWarning)]


@pytest.mark.parametrize("animation", ["Write", "FadeIn"])
@pytest.mark.parametrize("construct, source", _entries(), ids=[c for c, _ in _entries()])
def test_each_named_difference_warns_under_a_lag_and_the_end_frame_is_the_unlagged_one(construct, source,
                                                                                       animation) -> None:
    """The release staggers its own glyphs of the construct (GLYPH_DIFFERENCES' entry, its
    golden case typeset here), not as many or not in the order of this build's: the glyphs'
    timing within the animation differs, which is warned of at the animation's line, and
    every glyph keeps its end, so the end frame is the unlagged one."""
    make = {"Write": lambda m, lag: P.Write(m, lag_ratio=lag),
            "FadeIn": lambda m, lag: P.FadeIn(m, lag_ratio=lag)}[animation]
    lagged, said = _end(0.3, make, source)
    unlagged, quiet = _end(0, make, source)
    assert lagged == pytest.approx(unlagged, abs=1e-12)
    assert not quiet
    assert said, f"{animation} of {source!r} gave no warning"
    text = str(said[0].message)
    assert text.startswith(f"{animation}(lag_ratio=0.3) staggers the glyphs of <MathTex>, which holds ")
    from palladion.glyphs.structure import GLYPH_DIFFERENCES

    names = [c for c, d in GLYPH_DIFFERENCES.items() if d is GLYPH_DIFFERENCES[construct]]  # \ne is \neq's
    assert any(f"GLYPH_DIFFERENCES[{c!r}]" in str(w.message) for w in said for c in names)
    assert text.endswith("so the timing of the glyphs within the animation differs from Manim's; its end frame is "
                         "the same")
    assert said[0].filename == __file__


def test_the_warning_reaches_the_author_on_the_build_path(tmp_path, monkeypatch, capsys) -> None:
    """`palladion build` (the runner) replays a warning that is not a generation warning
    through `warnings.showwarning` at the author's line: a lagged fade of `\\vdots` (one
    glyph here, three in the release) builds and says so."""
    import inspect
    import json
    import sys

    from palladion import runner
    from palladion.runner.tests.test_builder_diagnostics import _lint_reply

    monkeypatch.setattr(runner.Runner, "build", lambda self, wire, package: True)
    monkeypatch.setattr(runner.Runner, "_job", _lint_reply)
    monkeypatch.setattr(warnings, "showwarning",  # as Python shows a warning outside pytest
                        lambda m, c, f, n, file=None, line=None: sys.stderr.write(warnings.formatwarning(m, c, f, n)))
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "lag"}))
    s = Scene(fps=30)
    line = inspect.currentframe().f_lineno + 1
    s.timeline = P.FadeIn(P.MathTex(r"\vdots"), lag_ratio=0.5)
    with warnings.catch_warnings():
        warnings.simplefilter("default")  # Python's own filter for a script's warnings
        status = runner.run(s, ["--out", str(tmp_path / "out")], script=tmp_path / "probe.py")
    assert status == runner.EXIT_OK
    err = capsys.readouterr().err
    assert f"{__file__}:{line}: GlyphTimingWarning: FadeIn(lag_ratio=0.5) staggers the glyphs of <MathTex>, which " \
           r"holds \vdots" in err


# -- the members a lag walks: one list for the refusal and the warning ------------------------
def _warned(scene: Scene, times: int = 1) -> list:
    """The GlyphTimingWarnings of building `scene`'s wire `times` times."""
    with warnings.catch_warnings(record=True) as caught:
        warnings.simplefilter("always")
        for _ in range(times):
            scene.to_wire()
    return [w for w in caught if issubclass(w.category, GlyphTimingWarning)]


def _neq():
    eq = P.MathTex(r"a \neq b")
    eq.declare_glyphs()
    return eq


def test_rotating_staggers_nothing_so_it_warns_of_nothing() -> None:
    """The release's `Rotating` turns the whole by its own alpha (rotation.py:109-119,
    `interpolate_mobject` overridden): its `lag_ratio` staggers no member, so no glyph's
    timing differs."""
    eq = _neq()
    assert not _warned(_scene(P.Rotating(eq, run_time=1.0, lag_ratio=0.5), eq))


def test_a_text_that_spells_a_command_is_no_equation_and_is_not_warned_of() -> None:
    """`GLYPH_DIFFERENCES` measures TeX's glyphs: a `Text` of the letters `\\neq` is
    Pango's letters, one per character in the release (text_mobject.py:527-529), as here."""
    t = P.Text(r"\neq", font_size=30)
    t.declare_glyphs()
    assert not _warned(_scene(P.FadeIn(t, lag_ratio=0.5), None))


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


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_a_lagged_chain_over_a_named_difference_warns_once(clock) -> None:
    """`.animate(lag_ratio=...)` staggers the family its target copy has (animation.py:284
    over `family_members_with_points`, mobject.py:2492): the glyphs of `a \\neq b`, whose
    `\\neq` is a named difference. A chain is prepared at each hand-over (each build of the
    wire, and again where a lens replays it): it warns once, under either frame clock."""
    eq = _neq()
    scene = Scene(fps=30, frame_clock=clock)
    scene.add(eq)
    scene.timeline = Sequential(Wait(1 / 30), eq.animate(lag_ratio=0.5, run_time=1.0).set_fill(P.RED), Wait(1 / 30))
    said = _warned(scene, times=2)
    assert len(said) == 1, [str(w.message) for w in said]
    assert str(said[0].message).startswith(r".animate(lag_ratio=0.5) staggers the glyphs of <MathTex>, which "
                                           r"holds \neq")
    assert said[0].filename == __file__


def test_a_construct_that_draws_no_glyph_is_found_by_the_whole_source() -> None:
    """Negative space draws no glyph of its own, so no glyph's span overlaps it: walked
    whole, an equation is read by its source (GLYPH_DIFFERENCES' golden case, typeset by
    this build's typesetter); walked by one glyph beside other members, only that glyph's
    span is read."""
    from palladion.glyphs.structure import TypesetToolProvider, typeset_tool

    if typeset_tool() is None:
        pytest.skip("no pld-measure: build the release preset, or set PALLADION_TYPESET_TOOL")
    with using_measure_provider(TypesetToolProvider()):
        eq = P.MathTex(r"a\hspace{-.18em}B\hspace{-.76em}i")
        eq.declare_glyphs()
        said = _warned(_scene(P.FadeIn(eq, lag_ratio=0.5), None))
        assert [w for w in said if r"which holds \hspace{-" in str(w.message)], [str(w.message) for w in said]
        eq = P.MathTex(r"a\hspace{-.18em}B\hspace{-.76em}i")
        eq.declare_glyphs()
        sq = P.Square(side_length=0.3).next_to(eq, P.RIGHT)
        scene = _scene(P.Homotopy(_homotopy, P.VGroup(eq[0][0], sq), lag_ratio=0.5), P.VGroup(eq, sq))
        assert not _warned(scene)


def test_an_escaped_backslash_is_no_command() -> None:
    """`a\\\\neq`: TeX reads `\\\\` (a line break), then the letters `neq`."""
    from palladion.glyphs.structure import differences_in

    assert differences_in(r"a\\neq b") == []
    assert [c for c, _ in differences_in(r"a\\\neq b")] == [r"\neq"]
    assert [c for c, _ in differences_in(r"a \neq b")] == [r"\neq"]
