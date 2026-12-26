"""Each refusal of the morphs beside the nearest form that must still build: the refused form
raises, naming what to write, and its legitimate neighbour builds and its package evaluates.
And the rate functions, none of which is refused."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential

from . import golden


def _wire(*items, adds=()) -> bytes:
    scene = Scene(fps=30)
    scene.add(*adds)
    scene.timeline = Sequential(*items)
    return scene.to_wire()


class _Built:
    """Builds and evaluates a scene of the items given (`golden.Evaluated`)."""

    def __init__(self, pld_ir: str, tmp_path):
        self.pld_ir, self.tmp, self.n = pld_ir, tmp_path, 0

    def __call__(self, *items, adds=()):
        scene = Scene(fps=30)
        scene.add(*adds)
        scene.timeline = Sequential(*items)
        self.n += 1
        ev = golden.Evaluated(self.pld_ir, scene, self.tmp, name=f"scene{self.n}")
        assert ev.frames, "nothing evaluated"
        return ev


@pytest.fixture
def built(pld_ir, tmp_path):
    return _Built(pld_ir, tmp_path)


def test_an_axis_that_is_not_three_numbers_is_refused_and_a_straight_path_takes_any_axis(built) -> None:
    """Manim's `path_along_arc` takes the straight path below its threshold (0.01) before it
    reads the axis, so a zero arc about an axis out of the plane is a straight morph."""
    from palladion import RIGHT, ReplacementTransform, Square

    with pytest.raises(ValueError, match="path_arc_axis is a vector of 3 numbers"):
        ReplacementTransform(Square(), Square(), path_arc=1.0, path_arc_axis=[1.0, 0.0])
    with pytest.raises(NotImplementedError, match="leaves the plane"):
        ReplacementTransform(Square(), Square(), path_arc=0.01, path_arc_axis=RIGHT)
    for arc in (0.0, 0.005, -0.009):
        a = Square()
        straight = ReplacementTransform(a, Square(), path_arc=arc, path_arc_axis=RIGHT)
        assert straight._path_arc() == 0.0
        built(straight, adds=[a])


def test_path_arc_centers_is_refused_and_path_arc_builds(built) -> None:
    from palladion import ReplacementTransform, Square

    with pytest.raises(NotImplementedError, match="path_arc_centers"):
        ReplacementTransform(Square(), Square(), path_arc_centers=[[0.0, 0.0, 0.0]])
    a = Square()
    built(ReplacementTransform(a, Square(), path_arc=1.0), adds=[a])


def test_a_part_of_a_replaced_object_painted_meanwhile_is_refused_and_a_transform_paints_it(built) -> None:
    """The square is off the screen while its group is replaced. In a `Transform` it is what changes,
    and the fill it is given keeps it; the copy it is repeated as is the group's, which Manim's fill does not reach."""
    from palladion import Circle, ReplacementTransform, Square, Transform, VGroup
    from palladion.rate import smooth
    from palladion.timeline import Parallel

    def play(cls):
        s = Square()
        a, b = VGroup(s), VGroup(Circle(fill_opacity=1.0), Circle(fill_opacity=1.0))
        morph = cls(a, b)
        return a, morph, Parallel(s.animate.set_fill(opacity=0.5), morph)

    a, _, both = play(ReplacementTransform)
    with pytest.raises(DiagnosticError, match=r"changes the fill_opacity of Square, and while it runs ReplacementTransform "
                                                  r"at .* puts .* in its place.*Write `Transform\(x, y\)` there"):
        _wire(both, adds=[a])
    a, morph, both = play(Transform)
    ev = built(both, adds=[a])
    for k in range(30):
        got = [ev.style(n, k)[3] for n in golden.drawers(morph)]
        assert got == pytest.approx([0.5 * float(smooth(k / 30)), float(smooth(k / 30))], abs=golden.TOL), k


# -- the rate functions --------------------------------------------------------------------
def _rates() -> dict:
    """The library's, past an end or not, and what an author may write."""
    from palladion import ValueTracker
    from palladion import expr as X
    from palladion import rate as R

    tracker = ValueTracker(1.0)
    library = ("linear", "smooth", "smoothstep", "rush_into", "there_and_back", "wiggle", "ease_out_back",
               "ease_in_out_back", "ease_out_elastic", "ease_in_out_circ", "ease_out_bounce")
    return {**{n: getattr(R, n) for n in library}, "squished": R.squish_rate_func(R.smooth, 0.2, 0.7),
            "an author's": lambda p: p * p, "a remainder": lambda p: X.mod(p, 1.0), "the time": lambda p: p + 0 * X.time(),
            "a tracker": lambda p: p * tracker.live.get_value()}


@pytest.mark.parametrize("name", _rates())
def test_every_rate_draws_manims_alpha_past_its_ends_too(name, built) -> None:
    """A square at stroke 0.8 into two circles at 0.5, so the second is repeated from opacity 0. Under
    `ease_out_back` the progress passes 1 (1.0994 at frame 18), and so do the alphas: 0.5497 and 0.4702."""
    from palladion import Circle, ReplacementTransform, Square, VGroup

    a = VGroup(Square().set_stroke(opacity=0.8))
    morph = ReplacementTransform(a, VGroup(*(Circle().set_stroke(opacity=0.5) for _ in range(2))), rate_func=_rates()[name])
    ev = built(morph, adds=[a])
    plain = {"the time": lambda p: p, "a tracker": lambda p: p, "a remainder": lambda p: p}.get(name, _rates()[name])
    for k in range(30):
        r = float(plain(k / 30))
        got = [ev.style(n, k)[7] for n in golden.drawers(morph)]
        np.testing.assert_allclose(got, [(1 - r) * 0.8 + r * 0.5, r * 0.5], rtol=0, atol=1e-9, err_msg=f"frame {k}")


@pytest.mark.parametrize("name", ["smooth", "smoothstep", "ease_out_back", "ease_in_out_circ"])
def test_a_lagged_pair_waits_at_its_start_and_stays_at_its_end(name, built) -> None:
    """A lag of 1 over two pairs, the second a repeated member: each rate function takes an argument from -1
    to 2, and is 0 or 1 outside its own play."""
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion import rate as R

    a, f = VGroup(Square().set_stroke(opacity=0.8)), getattr(R, name)
    morph = ReplacementTransform(a, VGroup(*(Circle().set_stroke(opacity=0.5) for _ in range(2))), rate_func=f,
                                 lag_ratio=1.0)
    ev = built(morph, adds=[a])
    for k in range(30):
        r0, r1 = (float(f(min(max(2 * k / 30 - i, 0.0), 1.0))) for i in range(2))
        got = [ev.style(n, k)[7] for n in golden.drawers(morph)]
        np.testing.assert_allclose(got, [(1 - r0) * 0.8 + r0 * 0.5, r1 * 0.5], rtol=0, atol=1e-9, err_msg=f"frame {k}")


def test_two_families_without_points_are_refused_and_an_empty_one_facing_members_builds(built) -> None:
    from palladion import Circle, ReplacementTransform, Square, VGroup

    with pytest.raises(ValueError, match="neither family has a member with points"):
        _wire(ReplacementTransform(VGroup(), VGroup()))
    a = VGroup()
    built(ReplacementTransform(a, VGroup(Square(), Circle())), adds=[a])


def test_fade_transforms_fixed_keywords_are_refused_and_its_defaults_build(built) -> None:
    from palladion import Circle, FadeTransform, Square

    with pytest.raises(NotImplementedError, match="path_func moves the points"):
        FadeTransform(Square(), Circle(), path_func=lambda a, b, t: a)
    with pytest.raises(NotImplementedError, match="path_arc_centers moves the points"):
        FadeTransform(Square(), Circle(), path_arc_centers=[[0.0, 0.0, 0.0]])
    with pytest.raises(TypeError, match="remover and introducer are fixed"):
        FadeTransform(Square(), Circle(), remover=True)
    a = Square()
    built(FadeTransform(a, Circle(), path_arc_axis=[1.0, 0.0, 0.0]), adds=[a])


def test_a_lag_over_a_node_that_carries_its_members_is_refused_and_over_a_group_builds(built) -> None:
    from palladion import Circle, FadeTransform, Square, VGroup

    from .golden import Owned

    a = Owned(Square(), Circle())
    with pytest.raises(NotImplementedError, match="stagger"):
        _wire(FadeTransform(a, Circle(), lag_ratio=0.3), adds=[a])
    a = VGroup(Square(), Circle())
    built(FadeTransform(a, Circle(), lag_ratio=0.3), adds=[a])


def test_pieces_of_an_object_with_no_members_facing_members_are_refused_and_leaves_or_arrows_build(built) -> None:
    """Manim gives a member-less side points at its centre to ghost the other's members
    onto, which is refused; two leaves (each its family's root) and two arrows (a shaft
    with a tip) ghost member by member, the roots included."""
    from palladion import Arrow, Circle, FadeTransformPieces, Square, VGroup

    a = Square()
    with pytest.raises(NotImplementedError, match="has no members, which Manim gives points"):
        _wire(FadeTransformPieces(a, VGroup(Circle())), adds=[a])
    a = Square()
    built(FadeTransformPieces(a, Circle()), adds=[a])
    a = VGroup(Arrow())
    built(FadeTransformPieces(a, VGroup(Arrow())), adds=[a])


def test_matching_shapes_fixed_and_unknown_keywords_are_refused_and_its_members_keywords_build(built) -> None:
    from palladion import Circle, Square, TransformMatchingShapes, VGroup

    with pytest.raises(TypeError, match="remover is the group's clean-up"):
        TransformMatchingShapes(VGroup(Square()), VGroup(Circle()), remover=True)
    with pytest.raises(TypeError, match="unexpected keyword argument"):
        TransformMatchingShapes(VGroup(Square()), VGroup(Circle()), stretch=False)
    a = VGroup(Square())
    t = TransformMatchingShapes(a, VGroup(Circle()), run_time=0.5, lag_ratio=0.2, path_arc=0.0)
    built(t, adds=[a])


# -- a family that holds one drawable twice ------------------------------------------------

def _twice(cls: str, side: str, remedy: bool):
    """A `cls` morph whose `side` ("source" or "target") holds a square at the top and in
    a member (`VGroup(x, VGroup(x, c))`), or with `remedy`, a copy of it in the second
    place; the other side three shapes. The morph and the source, which the scene adds."""
    import palladion.morph as A
    from palladion import Circle, RegularPolygon, Square, Star, Triangle, VGroup

    x = Square()
    held = VGroup(x, VGroup(x.copy() if remedy else x, Circle()))
    other = VGroup(Triangle(), Star(), RegularPolygon(5))
    source, target = (held, other) if side == "source" else (other, held)
    return getattr(A, cls)(source, target, key="m"), source


@pytest.mark.parametrize("side", ["source", "target"])
@pytest.mark.parametrize("cls", ["ReplacementTransform", "TransformFromCopy"])
def test_a_family_holding_one_drawable_twice_is_refused_and_a_copy_in_the_second_place_builds(
        cls, side, built) -> None:
    """Manim's family counts `x` once, so the pinned release's zip of the aligned families
    raises at `begin` (`zip() argument 3 is longer than arguments 1-2`); expanded twice, `x`
    would morph twice. The message names the copy as the form to write."""
    m, source = _twice(cls, side, remedy=False)
    with pytest.raises(ValueError, match=rf"MORPH_DUPLICATE_MEMBER: {cls}: .* is in the family of .* twice \(as its "
                                         r"member \[0\] and as \[1\]\[0\]\).*put a copy of it in the second place "
                                         r"\(`\.copy\(\)`\), building the group with `x\.copy\(\)` where it holds x as "
                                         r"\[1\]\[0\]") as info:
        _wire(m, adds=[source])
    from palladion.morph.family import DuplicateMember

    assert isinstance(info.value, DuplicateMember) and info.value.code == "MORPH_DUPLICATE_MEMBER"
    assert (info.value.file, info.value.line) == tuple(m.site[:2])  # the animation's own line
    m, source = _twice(cls, side, remedy=True)
    built(m, adds=[source])
    assert len(golden.drawers(m)) == 4  # the pair and the group face three shapes: one is repeated


def test_one_drawable_in_two_members_on_both_sides_is_refused_and_a_copy_in_each_second_place_builds(built) -> None:
    """`VGroup(VGroup(x), VGroup(x))` into `VGroup(VGroup(y), VGroup(y))`: the pinned release
    gives one pair (its family counts each drawable once on both sides, so the zip does not
    raise), and here it is refused as any twice-held drawable is. The remedy as the message
    words it, a copy in the second place, applied to each drawable it names in turn, builds."""
    from palladion import Circle, ReplacementTransform, Square, VGroup

    def scene(copy_x: bool, copy_y: bool):
        x, y = Square(), Circle()
        a = VGroup(VGroup(x), VGroup(x.copy() if copy_x else x))
        b = VGroup(VGroup(y), VGroup(y.copy() if copy_y else y))
        return ReplacementTransform(a, b, key="m"), a

    m, a = scene(False, False)
    with pytest.raises(ValueError, match=r"ReplacementTransform: <Square> is in the family of .* twice \(as its member "
                                         r"\[0\]\[0\] and as \[1\]\[0\]\).*put a copy of it in the second place"):
        _wire(m, adds=[a])
    m, a = scene(True, False)
    with pytest.raises(ValueError, match=r"ReplacementTransform: <Circle> is in the family of .* twice \(as its member "
                                         r"\[0\]\[0\] and as \[1\]\[0\]\).*put a copy of it in the second place"):
        _wire(m, adds=[a])
    m, a = scene(True, True)
    built(m, adds=[a])
    assert len(golden.drawers(m)) == 2


def test_a_group_given_one_drawable_twice_holds_it_once_and_builds(built) -> None:
    """`VGroup(x, x)` holds `x` once, as Manim's does (`add` skips a member it has), so its
    family is one drawable and morphs as one."""
    from palladion import ReplacementTransform, Square, Triangle, VGroup

    x = Square()
    g = VGroup(x, x)
    assert len(g) == 1
    m = ReplacementTransform(g, Triangle())
    built(m, adds=[g])
    assert len(golden.drawers(m)) == 1
