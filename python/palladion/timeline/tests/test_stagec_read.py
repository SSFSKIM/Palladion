"""Stage C's high read (C3 AD17): its repros, each against the pinned release's lists
(a dry run of Manim CE 0.20.1 at 10 fps, the camera's display list in paint order), and the
fail-closed rule (`listpresence._unproved`): a group shape the model does not prove is the
tree's compile, byte for byte. The scenes are the read's, with keys on every shape."""

from __future__ import annotations

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.timeline import listpresence as LP

from .test_listpresence import _stop_of
from .test_release_adds import built


def drawn(pld_ir, s, frames) -> dict:
    """Each frame's drawn keyed leaves, in paint order (`test_release_adds.built`)."""
    return {f: [k for k, _ in row] for f, row in built(pld_ir, s, frames).items()}


def z_above_target():
    s = TL.Scene(fps=10)
    a, b = P.Square(key="a").set_z_index(2), P.Circle(key="b")
    s.add(a)
    s.timeline = TL.Sequential(P.FadeTransform(a, b, key="fz"))
    return s


def test_a_fade_copy_keeps_its_own_z_index(pld_ir, needs_solver) -> None:
    """Read finding 1: the release copies the target at z_index 0 and its camera sorts the
    family by z_index, so the copy draws below a source of z_index 2 all through the play
    (`[copy:Circle, a]`); the copy keeps its own z_index, never its source's."""
    assert _stop_of(z_above_target()) is None  # the model draws it: the order is the model's, not the tree's
    got = drawn(pld_ir, z_above_target(), range(11))
    assert all(got[f] == ["fz.target.0", "a"] for f in range(1, 10)), got
    assert got[10] == ["b"]


def pinned_after_short_fade():
    s = TL.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=.04), TL.Wait(1).at(1))
    return s


def test_a_remover_shorter_than_a_frame_before_a_pinned_sibling_builds_as_the_tree(pld_ir, needs_solver) -> None:
    """Read finding 2: a later sibling pinned to t = 1 leaves the sub-frame fade no frame
    to hold, so it is not held (`hold_sub_frame_removers`): the model stops and the scene is
    the tree's compile byte for byte, which builds, the fade taking no frame (frame 10 draws
    nothing), as trunk's."""
    assert "remover shorter than a frame" in (_stop_of(pinned_after_short_fade()) or "")
    assert pinned_after_short_fade().to_wire() == pinned_after_short_fade()._to_wire(LP.TREE)
    got = drawn(pld_ir, pinned_after_short_fade(), range(12))
    assert all(got[f] == ["x"] for f in range(10)) and got[10] == [] and got[11] == [], got


def fades_ending_apart(under: bool):
    s = TL.Scene(fps=10)
    a, b, c = P.Square(key="a"), P.Square(key="b").shift(P.LEFT), P.Square(key="c").shift(P.RIGHT)
    if under:
        s.add(P.Circle(key="d").shift(2 * P.UP))
    s.add_foreground_mobjects(a, b, c)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeTransform(a, P.Circle(key="ta"), key="f"),
                                           P.FadeTransform(b, P.Star(key="tb"), key="g", run_time=.5),
                                           P.FadeTransform(c, P.Triangle(key="tc"), key="h")))
    return s


@pytest.mark.parametrize("under", [False, True], ids=["below_all", "above_a_node"])
def test_fade_copies_sharing_a_place_keep_their_fades_order(under, pld_ir, needs_solver) -> None:
    """Read finding 3: three fades in one play, the middle one shorter (the model's plays
    with one begin, `scenelist._CoBegin`), their copies sharing one place below the
    foreground: the release draws them in its fades' order, `f, g, h`, under the foreground
    `a, b, c`, with nothing under them or above `d` (`[d,] copy:Circle, copy:Star,
    copy:Triangle, a, b, c`). After the play the release restores each source, which the
    foreground still holds, on top (`FadeTransform.clean_up_from_scene`)."""
    assert _stop_of(fades_ending_apart(under)) is None
    got = drawn(pld_ir, fades_ending_apart(under), range(11))
    head = ["d"] if under else []
    for f in range(1, 5):
        assert got[f] == head + ["f.target.0", "g.target.0", "h.target.0", "a", "b", "c"], (f, got[f])
    assert got[10][-3:] == ["a", "b", "c"], got[10]


def introducers_around_a_nested_group():
    s = TL.Scene(fps=10)
    x, y, z = P.Square(key="x"), P.Circle(key="y"), P.Triangle(key="z")
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(x), TL.Sequential(P.FadeIn(y), TL.Wait(1)), P.FadeIn(z)))
    return s


def zero_add_in_a_nested_sequential():
    from palladion.animation import Add

    s = TL.Scene(fps=10)
    x, y = P.Square(key="x"), P.Circle(key="y")
    s.add(x, y)
    s.timeline = TL.Sequential(TL.Parallel(TL.Sequential(TL.Wait(1), Add(x), TL.Wait(1)), TL.Wait(2)))
    return s


def test_introducers_around_a_nested_group_draw_in_the_releases_order(pld_ir, needs_solver) -> None:
    """Read finding 4: the release sets the nested group's first introducer up between its
    siblings', `x, y, z`; a group nested in a Parallel is outside the model's proved set
    (`listpresence._unproved`), so the tree draws it, in that order."""
    assert "nested in a Parallel" in (_stop_of(introducers_around_a_nested_group()) or "")
    got = drawn(pld_ir, introducers_around_a_nested_group(), [5, 15])
    assert got[5] == ["x", "y", "z"] and got[15] == ["x", "y", "z"], got


def test_a_zero_add_in_a_nested_sequential_keeps_a_present_subject_in_place(pld_ir, needs_solver) -> None:
    """Read finding 5: in a Sequential nested in a Parallel the release's `Add` is an
    animation of its structural Succession, whose set-up skips the present x: `x, y`
    throughout. Outside the proved set, the tree draws it."""
    assert "nested in a Parallel" in (_stop_of(zero_add_in_a_nested_sequential()) or "")
    got = drawn(pld_ir, zero_add_in_a_nested_sequential(), [5, 10, 15, 19])
    assert all(v == ["x", "y"] for v in got.values()), got


def owner_parts_replaced():
    from palladion.animation.tests.golden import Owned

    s = TL.Scene(fps=10)
    a, b = P.Square(key="a"), P.Circle(key="b")
    s.add(Owned(a, b, key="o"))
    s.timeline = TL.Sequential(TL.Parallel(P.ReplacementTransform(a, P.Star(key="u")),
                                           P.ReplacementTransform(b, P.Triangle(key="v"))), TL.Wait(1))
    return s


def test_an_owners_replaced_parts_keep_their_order(pld_ir, needs_solver) -> None:
    """Read finding 6: the release's `VGroup(a, b)` holds `u, v` after the two replacements,
    drawn `u, v` through the Wait; the owner's targets move above it as one block."""
    assert _stop_of(owner_parts_replaced()) is None
    got = drawn(pld_ir, owner_parts_replaced(), [10, 15, 19])
    assert all(v == ["u", "v"] for v in got.values()), got


def _nested_shapes():
    def par_in_par():
        s = TL.Scene(fps=10)
        x, y = P.Square(key="x"), P.Circle(key="y")
        s.add(x)
        s.timeline = TL.Sequential(P.FadeOut(x), TL.Parallel(TL.Parallel(P.Indicate(x), P.FadeIn(y)), TL.Wait(1)))
        return s

    def seq_at_root_par():
        s = TL.Scene(fps=10)
        x, y, z = P.Square(key="x"), P.Circle(key="y"), P.Triangle(key="z")
        s.add(x)
        s.timeline = TL.Parallel(TL.Sequential(P.FadeIn(y), P.FadeOut(x)), P.FadeIn(z, run_time=2))
        return s

    def deep():
        s = TL.Scene(fps=10)
        x, y = P.Square(key="x"), P.Circle(key="y")
        s.add(x, y)
        s.timeline = TL.Sequential(TL.Parallel(P.Indicate(x), TL.Sequential(TL.Parallel(
            P.FadeTransform(y, P.Star(key="t"), key="ft"), TL.Wait(.5)), P.FadeOut(x))))
        return s

    return {"introducers": introducers_around_a_nested_group, "zero_add": zero_add_in_a_nested_sequential,
            "par_in_par": par_in_par, "seq_at_root_par": seq_at_root_par, "deep": deep}


@pytest.mark.parametrize("name", list(_nested_shapes()))
def test_a_group_shape_outside_the_proved_set_is_the_trees_compile(name) -> None:
    """The fail-closed rule (`listpresence._unproved`): a group nested in a Parallel, at any
    depth, is a stop before the model plays anything, and the default compile is the tree's
    arm's byte for byte."""
    make = _nested_shapes()[name]
    assert "nested in a Parallel" in (_stop_of(make()) or "")
    assert make().to_wire() == make()._to_wire(LP.TREE)


# -- the fail-closed wave's read (C3's ruling): an anchored leaf beside a play, and refusals ------
def anchored_beside_a_play():
    s = TL.Scene(fps=10)
    x, y = P.Square(key="x"), P.Circle(key="y")
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(x).at(1), P.FadeIn(y, run_time=3)))
    return s


def test_a_leaf_that_begins_apart_from_its_parallels_play_is_the_trees(needs_solver) -> None:
    """Read finding 1: `FadeIn(x).at(1)` beside `FadeIn(y, run_time=3)` begins at frame 10, apart
    from the play's begin at 0 that the model ports (`scenelist._CoBegin`); outside the proved
    set (`listpresence._unproved`), the tree's compile, byte for byte."""
    assert "does not begin with them" in (_stop_of(anchored_beside_a_play()) or "")
    assert anchored_beside_a_play().to_wire() == anchored_beside_a_play()._to_wire(LP.TREE)
