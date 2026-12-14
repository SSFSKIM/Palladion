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


def _model_drew(compilers) -> None:
    """The compile that drew (the last to reach step 3) is the model's arm's, and the model drew it."""
    assert compilers[-1].arm is LP.MODEL and compilers[-1].__dict__.get("_model_drew"), compilers[-1].arm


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
    _model_drew(needs_solver)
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
    _model_drew(needs_solver)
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
    _model_drew(needs_solver)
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


def owner_refused_by_holds():
    s = TL.Scene(fps=10)
    a, b, x, z, y = P.Square(key="a"), P.Circle(key="b"), P.Square(key="x"), P.Square(key="z"), P.Circle(key="y")
    g = P.VGroup(a, b)
    s.add(g, x, z, y)
    s.timeline = TL.Parallel(TL.Sequential(TL.Wait(.9), P.FadeOut(x, run_time=.01), P.FadeOut(z, run_time=.01),
                                           P.FadeOut(y, target_position=g)),
                             P.ReplacementTransform(a, P.Triangle(key="u")))
    return s


def narrated_after_a_short_fade(tmp_path):
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store

    s = TL.Scene(fps=10)
    s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", fake_store(tmp_path / "blobs")
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1).until(n.cue("Here")), P.FadeOut(x, run_time=.04), n)
    return s


def shorter_than_a_flick():
    s = TL.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=1e-10), TL.Wait(1))
    return s


@pytest.fixture(params=["point_fixes", "net_alone"])
def holds(request, monkeypatch):
    """The read's findings 2 to 4 with their point fixes (`PresenceMixin._holds_unproved`,
    `_cue_targets`, `_too_short_to_hold`), and with the fixes off, where the refusal net alone
    (`compile.wire`) must give the tree's compile."""
    if request.param == "net_alone":
        from palladion.timeline.presence import PresenceMixin

        monkeypatch.setattr(PresenceMixin, "_holds_unproved", lambda self, root: False)
        monkeypatch.setattr(PresenceMixin, "_cue_targets", staticmethod(lambda root: set()))
        monkeypatch.setattr(PresenceMixin, "_too_short_to_hold", lambda self, iv: False)
    return request.param


@pytest.mark.parametrize("name", ["owner", "narrated", "flick"])
def test_a_scene_trunk_builds_is_never_refused_for_the_models_holds(name, holds, tmp_path, needs_solver,
                                                                    monkeypatch) -> None:
    """Read findings 2 to 4 (AD14): a remover's frame held for the model where the group shape is
    unproved (the owners' table then refuses, `OwnerRefused`), before a narration a cue anchors
    to, or for a run time under half a Flick, refused a scene trunk builds. Each builds, its
    timing solved, as the tree's compile, byte for byte: with the point fixes in one compile
    (nothing held), with the fixes off by the net (`compile.wire`), which compiles it again on
    the tree's arm."""
    from palladion.timeline import solve
    from palladion.timeline.compile import Compiler

    arms: list = []
    real = Compiler.__init__

    def init(self, scene, arm=None, **kw):
        arms.append(arm)
        real(self, scene, arm, **kw)

    monkeypatch.setattr(Compiler, "__init__", init)

    made = iter(range(2))
    make = {"owner": owner_refused_by_holds, "narrated": lambda: narrated_after_a_short_fade(tmp_path / str(next(made))),
            "flick": shorter_than_a_flick}[name]
    got = _wire(make(), None)
    assert arms == ([None] if holds == "point_fixes" else [None, LP.TREE]), arms
    assert got == _wire(make(), LP.TREE)
    solve.solved_frames(got)  # the timing is feasible: the build's solve answers


def _wire(scene, arm) -> bytes:
    return scene._to_wire(arm)  # one line for both arms: a morph made at compile names its caller's line


def _refusal(text: str):
    from palladion.timeline import solve

    return solve.SolveRefused("TIMING_CONFLICT", text)


def held_scene():
    s = TL.Scene(fps=10)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=.04), TL.Wait(1))
    return s


def test_a_refusal_the_tree_raises_too_is_the_trees(monkeypatch, needs_solver) -> None:
    """The net never masks a real refusal: where the tree's compile refuses too, its refusal is
    the one raised, with its code and its text."""
    from palladion.timeline import solve
    from palladion.timeline.compile import Compiler

    def refuse(self, wire):
        raise _refusal(f"refused on the {self.arm!r} arm")

    monkeypatch.setattr(Compiler, "check_solve", refuse)
    with pytest.raises(solve.SolveRefused) as default:
        held_scene().to_wire()
    with pytest.raises(solve.SolveRefused) as tree:
        held_scene()._to_wire(LP.TREE)
    assert (default.value.code, str(default.value)) == (tree.value.code, str(tree.value))
    assert "refused on the TREE arm" in str(tree.value)


def test_a_refusal_of_the_models_arm_alone_is_the_trees_compile_and_any_other_error_is_raised(
        monkeypatch, needs_solver) -> None:
    """A timing refusal only the model's arm raises (here from its order writer) is the tree's
    compile; an author's error (`ValueError`) and an internal one (`RuntimeError`) there are
    raised as they are, never masked."""
    from palladion.timeline.presence import PresenceMixin

    def raising(e):
        def write(self, order):
            raise e
        return write

    monkeypatch.setattr(PresenceMixin, "write_model_order", raising(_refusal("the model's alone")))
    assert held_scene().to_wire() == held_scene()._to_wire(LP.TREE)
    for e in (ValueError("an author's"), RuntimeError("internal: a test's")):
        monkeypatch.setattr(PresenceMixin, "write_model_order", raising(e))
        with pytest.raises(type(e), match=str(e)):
            held_scene().to_wire()


class Check(TL.Animation):
    """The read's author hook: `_prepare` makes state that `_check` consumes, reading a time
    expression as a float (an I1 read, TIME_VARYING_READ)."""

    def _prepare(self):
        from palladion import expr as X

        self.pending = iter([X.time()])

    def _check(self, compiler):
        list(map(float, self.pending))


def i1_read(held: bool):
    s = TL.Scene(fps=10)
    x, z = P.Square(key="x"), P.Circle(key="z")
    s.add(x, z)
    s.timeline = TL.Sequential(Check(x), P.FadeOut(z, run_time=.04), TL.Wait(1)) if held else Check(x)
    return s


@pytest.mark.parametrize("held", [False, True], ids=["alone", "with_a_frame_held"])
def test_an_i1_read_refuses_on_the_models_arm_as_on_the_trees(held, needs_solver) -> None:
    """The read of the net (critical): an author hook's I1 read is no refusal the model causes,
    so the net never compiles it again (its hand-over's state consumed): the default raises the
    tree's refusal, code and text, a frame held for the model or not."""
    with pytest.raises(Exception) as default:
        i1_read(held).to_wire()
    with pytest.raises(Exception) as tree:
        i1_read(held)._to_wire(LP.TREE)
    assert getattr(default.value, "code", None) == getattr(tree.value, "code", None) == "TIME_VARYING_READ"
    assert str(default.value) == str(tree.value)


def test_an_incompatible_solver_refuses_a_held_frames_compile(monkeypatch, tmp_path) -> None:
    """The read of the net: a solver that cannot read the wire (another schema, PACKAGE_INVALID)
    refuses whatever the arm, a frame held or not (`solve.unreadable`), never the tree's compile."""
    from palladion.timeline import solve

    from .test_solve import _other_schema

    monkeypatch.setenv("PALLADION_PLD_IR", _other_schema(tmp_path))
    with pytest.raises(solve.SolveRefused) as e:
        held_scene().to_wire()
    assert solve.unreadable(e.value) and e.value.code == "PACKAGE_INVALID"
