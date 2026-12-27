"""Who is drawn at each frame, and in which order, read from the built package: what a play brings
on, keeps in its place and takes off. An object is on by `scene.add` or by an animation that
introduces it; any other animation of it draws it only while it is on."""

from __future__ import annotations

import json
import struct
import subprocess

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.timeline import solve

FPS = 10


def drawn(pld_ir, s, frames) -> dict:
    """Each frame's drawn keyed leaves in paint order, each with its stroke opacity (its paint's
    alpha times the draw's opacity); one at opacity 0 is left out."""
    def f32(x: str) -> float:
        return struct.unpack(">f", bytes.fromhex(x[4:]))[0]

    b = pld_ir.build(s)
    assert b.returncode == 0, b.stderr
    pkg = str(pld_ir.tmp / "scene.pldn")
    dump = json.loads(subprocess.run([pld_ir.exe, "dump", pkg], capture_output=True, text=True, check=True).stdout)
    nodes, ents = dump["composition"]["nodes"], dump["entities"]
    out = {}
    for f in frames:
        snap = json.loads(subprocess.run([pld_ir.exe, "snapshot", pkg, "--frame", str(f)], capture_output=True,
                                         text=True, check=True).stdout)
        out[f] = []
        for d in (d for st in snap["overlay"]["steps"] for d in st.get("draws", [])):
            k = nodes[ents[d["entity"]]["node"]].get("key")
            if k is not None and d.get("stroke"):
                o = f32(d["paint"]["value"]["color"]["w"]) * f32(d.get("opacity", "f32:3f800000"))
                if o:
                    out[f].append((k, round(o, 3)))
    return out


def keys(pld_ir, s, frames) -> dict:
    return {f: [k for k, _ in row] for f, row in drawn(pld_ir, s, frames).items()}


def _scene(*on):
    s = TL.Scene(fps=FPS)
    x, y, z = P.Square(key="x"), P.Circle(key="y").shift(P.DOWN), P.Triangle(key="z").shift(P.LEFT)
    s.add(P.Circle(key="under"), *[{"x": x, "y": y, "z": z}[k] for k in on])
    return s, x, y, z


# -- what is on, and in which order ------------------------------------------------------------
def on_already():
    s, x, *_ = _scene("x", "y", "z")
    s.timeline = TL.Sequential(P.Indicate(x))
    return s


def introduced_while_on():
    s, x, *_ = _scene("x", "y")
    s.timeline = TL.Sequential(P.FadeIn(x))
    return s


def introduced_together():
    s, x, y, z = _scene()
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(x), P.FadeIn(y, run_time=0.5), P.FadeIn(z)))
    return s


def introduced_beside_removers():
    s, x, y, z = _scene("y", "z")
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(x, run_time=0.5), P.FadeOut(y, z)), TL.Wait(0.5))
    return s


def introduced_around_a_nested_group():
    s, x, y, z = _scene()
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(x), TL.Sequential(P.FadeIn(y), TL.Wait(1)), P.FadeIn(z)))
    return s


def added_again():
    s, x, *_ = _scene("x", "y")
    s.timeline = TL.Sequential(TL.Parallel(TL.Sequential(TL.Wait(1), P.Add(x), TL.Wait(1)), TL.Wait(2)))
    return s


def faded_one_after_the_other():
    s, x, y, _ = _scene("x", "y")
    s.timeline = TL.Sequential(P.LaggedStart(P.FadeOut(x), P.FadeOut(y), lag_ratio=1.0), TL.Wait(0.5))
    return s


ORDER = {
    # what an animation acts on stays in its place
    on_already: {5: "xyz", 9: "xyz"},
    introduced_while_on: {5: "xy", 9: "xy"},
    added_again: {5: "xy", 10: "xy", 15: "xy", 19: "xy"},
    # introductions of one play come on in the order written, whatever their lengths
    introduced_together: {3: "xyz", 9: "xyz"},
    introduced_around_a_nested_group: {5: "xyz", 15: "xyz"},
    introduced_beside_removers: {3: "yzx", 9: "yzx", 12: "x"},
    faded_one_after_the_other: {5: "xy", 12: "y", 22: ""},
}


@pytest.mark.parametrize("make", list(ORDER), ids=lambda f: f.__name__)
def test_objects_come_on_stay_and_leave_in_the_order_written(make, pld_ir) -> None:
    want = {f: ["under", *ks] for f, ks in ORDER[make].items()}
    assert keys(pld_ir, make(), want) == want


@pytest.mark.parametrize("nested", [
    lambda x: TL.Parallel(P.Indicate(x), TL.Wait(1)),
    lambda x: TL.Sequential(P.Indicate(x), TL.Wait(1)),
    lambda x: TL.Sequential(TL.Wait(1), P.Indicate(x)),
], ids=["in_a_parallel", "in_a_sequential", "later_in_a_sequential"])
def test_an_animation_of_what_has_left_does_not_bring_it_back(nested, pld_ir) -> None:
    s, x, *_ = _scene("x", "y")
    s.timeline = TL.Sequential(P.FadeOut(x), TL.Parallel(nested(x), TL.Wait(1)), TL.Wait(0.5))
    got = keys(pld_ir, s, [5, 12, 17, 22])
    assert got.pop(5) == ["under", "x", "y"]
    assert all(row == ["under", "y"] for row in got.values()), got


def test_a_fade_of_what_was_never_on_draws_nothing(pld_ir) -> None:
    s, x, y, _ = _scene()
    s.timeline = TL.Sequential(P.LaggedStart(P.FadeOut(x), P.FadeOut(y), lag_ratio=1.0))
    assert all(row == ["under"] for row in keys(pld_ir, s, range(21)).values())


@pytest.mark.parametrize("first, then", [(1, 1), (2.3, .1)], ids=["a_second_each", "the_last_of_one_frame"])
def test_a_source_replaced_later_in_a_succession_is_drawn_until_then(first, then, pld_ir) -> None:
    s, x, y, z = _scene("x", "y")
    s.timeline = TL.Sequential(P.Succession(P.FadeOut(y, run_time=first), P.ReplacementTransform(x, z, run_time=then)))
    assert keys(pld_ir, s, [5]) == {5: ["under", "x", "y"]}


# -- the copies a fade and a replacement draw ----------------------------------------------------
def test_a_fade_into_a_group_draws_its_members_in_their_order_over_the_source(pld_ir) -> None:
    s = TL.Scene(fps=FPS)
    a, g = P.Circle(key="a"), P.VGroup(P.Square(), P.Star(), P.Triangle())
    s.add_foreground_mobject(a)
    s.timeline = TL.Sequential(P.FadeTransform(a, g, key="f"))
    got = keys(pld_ir, s, (1, 5, 9))
    assert all(row == ["a", "f.target.0", "f.target.1", "f.target.2"] for row in got.values()), got


@pytest.mark.parametrize("said", [False, True])
def test_a_fade_copy_takes_its_sources_z_index_and_keeps_its_own(said, pld_ir) -> None:
    """The target comes in over its source at z_index 2; one whose script gave it a z_index of 0 draws below."""
    s = TL.Scene(fps=FPS)
    a, b = P.Square(key="a").set_z_index(2), P.Circle(key="b")
    if said:
        b.set_z_index(0)
    s.add(a)
    s.timeline = TL.Sequential(P.FadeTransform(a, b, key="f"))
    got = keys(pld_ir, s, range(11))
    assert all(got[f] == (["f.target.0", "a"] if said else ["a", "f.target.0"]) for f in range(1, 10)), got
    assert got[10] == ["b"]


@pytest.mark.parametrize("under", [False, True], ids=["below_all", "above_a_node"])
def test_fade_copies_sharing_a_place_keep_their_fades_order(under, pld_ir) -> None:
    """Three fades in one play, the middle one shorter, their copies sharing one place."""
    s = TL.Scene(fps=FPS)
    a, b, c = P.Square(key="a"), P.Square(key="b").shift(P.LEFT), P.Square(key="c").shift(P.RIGHT)
    if under:
        s.add(P.Circle(key="d").shift(2 * P.UP))
    s.add_foreground_mobjects(a, b, c)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeTransform(a, P.Circle(key="ta"), key="f"),
                                           P.FadeTransform(b, P.Star(key="tb"), key="g", run_time=.5),
                                           P.FadeTransform(c, P.Triangle(key="tc"), key="h")))
    got = keys(pld_ir, s, range(1, 5))
    for f, row in got.items():
        copies = [k for k in row if ".target." in k]
        assert copies == ["f.target.0", "g.target.0", "h.target.0"], (f, row)
        assert row[0] == "d" if under else "d" not in row, (f, row)


def test_an_owners_replaced_parts_keep_their_order(pld_ir) -> None:
    from palladion.animation.tests.golden import Owned

    s = TL.Scene(fps=FPS)
    a, b = P.Square(key="a"), P.Circle(key="b")
    s.add(Owned(a, b, key="o"))
    s.timeline = TL.Sequential(TL.Parallel(P.ReplacementTransform(a, P.Star(key="u")),
                                           P.ReplacementTransform(b, P.Triangle(key="v"))), TL.Wait(1))
    assert all(row == ["u", "v"] for row in keys(pld_ir, s, [10, 15, 19]).values())


# -- a remover shorter than a frame ------------------------------------------------------------
def test_a_remover_shorter_than_a_frame_takes_its_subject_off_with_no_frame_of_its_own(pld_ir) -> None:
    s = TL.Scene(fps=FPS)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=.04), TL.Wait(1).at(1))
    got = keys(pld_ir, s, range(12))
    assert all(got[f] == ["x"] for f in range(10)) and got[10] == [] and got[11] == [], got


def owner_beside_short_fades(_tmp):
    s = TL.Scene(fps=FPS)
    a, b, x, z, y = P.Square(key="a"), P.Circle(key="b"), P.Square(key="x"), P.Square(key="z"), P.Circle(key="y")
    g = P.VGroup(a, b)
    s.add(g, x, z, y)
    s.timeline = TL.Parallel(TL.Sequential(TL.Wait(.9), P.FadeOut(x, run_time=.01), P.FadeOut(z, run_time=.01),
                                           P.FadeOut(y, target_position=g)),
                             P.ReplacementTransform(a, P.Triangle(key="u")))
    return s


def narrated(tmp):
    from palladion.narration.tests.test_narration import FIXTURE, REQUEST, SPEC, fake_store

    s = TL.Scene(fps=FPS)
    s.lock_dir, s.blob_store = FIXTURE / "riemann.lock", fake_store(tmp / "blobs")
    n = s.narrate(REQUEST["id"], REQUEST["spec"]["text"], **SPEC)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1).until(n.cue("Here")), P.FadeOut(x, run_time=.04), n)
    return s


def shorter_than_a_flick(_tmp):
    s = TL.Scene(fps=FPS)
    x = P.Square(key="x")
    s.add(x)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=1e-10), TL.Wait(1))
    return s


def after_a_layout_pose(_tmp):
    from palladion.layout import Flex

    s = TL.Scene(fps=FPS)
    a, x, z = P.Square(key="a"), P.Circle(key="x"), P.Square(key="z")
    row = Flex(a, P.Circle(key="b"))
    s.add(row, x, z)
    s.remove(a)
    s.timeline = TL.Sequential(row.animate.layout(gap=.25), P.ReplacementTransform(x, P.Triangle(key="t")),
                               P.FadeOut(z, run_time=.04))
    return s


def input_read_once(_tmp):
    s = TL.Scene(fps=FPS)
    x = P.Square(key="x")
    s.timeline = TL.Sequential(P.FadeIn(x, shift=iter((1., 0.))), TL.Animation(x), P.FadeOut(x, run_time=.04))
    return s


def two_around_a_pin(_tmp):
    s = TL.Scene(fps=FPS)
    x, y = P.Square(key="x"), P.Circle(key="y")
    s.add(x, y)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeOut(x, run_time=.04), TL.Wait(1).at(1), P.FadeOut(y, run_time=.04))
    return s


def beside_a_longer_one(_tmp=None):
    s = TL.Scene(fps=FPS)
    a, b = P.Square(key="a"), P.Circle(key="b")
    s.add(a)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeOut(a, run_time=.01), P.FadeIn(b, run_time=.04)), TL.Wait(1))
    return s


class Declares(TL.Animation):
    """An author's animation: `introduces` reads a time expression as a float where `reads` is
    set, and `places` answers by its own interval (`during`), made after the timing is solved."""

    def __init__(self, *a, reads: bool = False, **kw):
        super().__init__(*a, **kw)
        self.reads = reads

    def introduces(self):
        if self.reads:
            float(P.expr.time())
        return (self.mobject,)

    def places(self):
        return [(self.mobject, "front")] if getattr(self, "during", None) is not None else []


def beside_an_authors_places(_tmp=None, reads: bool = False):
    s = TL.Scene(fps=FPS)
    x, z = P.Square(key="x"), P.Circle(key="z")
    s.add(z)
    s.timeline = TL.Sequential(Declares(x, reads=reads), P.FadeOut(z, run_time=.04), TL.Wait(1))
    return s


@pytest.mark.parametrize("make", [
    owner_beside_short_fades, narrated, shorter_than_a_flick, after_a_layout_pose, input_read_once,
    two_around_a_pin, beside_a_longer_one, beside_an_authors_places], ids=lambda f: f.__name__)
def test_a_remover_shorter_than_a_frame_compiles_once_to_a_timing_the_solve_answers(make, tmp_path, needs_solver,
                                                                                    monkeypatch) -> None:
    from palladion.timeline.compile import Compiler

    s, made, real = make(tmp_path), [], Compiler.__init__
    monkeypatch.setattr(Compiler, "__init__", lambda self, *a, **kw: made.append(self) or real(self, *a, **kw))
    wire = s.to_wire()
    assert len(made) == 1
    solve.solved_frames(wire)


def test_an_incompatible_solver_refuses_a_short_fades_compile(monkeypatch, tmp_path) -> None:
    """A solver that cannot read the wire (another schema) refuses a compile whose order the solve
    settles."""
    from .test_solve import _other_schema

    monkeypatch.setenv("PALLADION_PLD_IR", _other_schema(tmp_path))
    with pytest.raises(solve.SolveRefused) as e:
        beside_a_longer_one().to_wire()
    assert solve.unreadable(e.value) and e.value.code == "PACKAGE_INVALID"


# -- what an author's animation is asked, and when -----------------------------------------------
@pytest.mark.parametrize("nested", [True, False], ids=["nested", "straight"])
def test_removes_is_asked_only_after_the_animation_planned(nested) -> None:
    asked: list = []

    class Late(TL.Animation):
        def _plan(self, compiler) -> None:
            super()._plan(compiler)
            self.off = ()

        def removes(self):
            asked.append(hasattr(self, "off"))
            return self.off

    s = TL.Scene(fps=FPS)
    x = P.Square(key="x")
    s.add(x)
    late = TL.Sequential(Late(x, run_time=.04), TL.Wait(1))
    s.timeline = TL.Parallel(late, TL.Wait(1)) if nested else late
    s.to_wire()
    assert asked and all(asked)


class Check(TL.Animation):
    """`_prepare` makes state that `_check` consumes, reading a time expression as a float."""

    def _prepare(self):
        self.pending = iter([P.expr.time()])

    def _check(self, compiler):
        list(map(float, self.pending))


@pytest.mark.parametrize("where", ["check", "check_beside_a_short_fade", "introduces"])
def test_a_moving_value_read_as_a_float_in_an_authors_hook_is_refused(where) -> None:
    from palladion.ir.diagnostics import DiagnosticError

    if where == "introduces":
        s = beside_an_authors_places(reads=True)
    else:
        s = TL.Scene(fps=FPS)
        x, z = P.Square(key="x"), P.Circle(key="z")
        s.add(x, z)
        s.timeline = Check(x) if where == "check" else \
            TL.Sequential(Check(x), P.FadeOut(z, run_time=.04), TL.Wait(1))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    assert e.value.code == "TIME_VARYING_READ"


@pytest.mark.parametrize("make", [P.ReplacementTransform, P.TransformFromCopy, P.FadeTransform, P.TransformMatchingShapes])
@pytest.mark.parametrize("run_time", [.02, 0, .1])
def test_what_a_change_of_shape_draws_on_the_way_is_gone_when_it_ends(pld_ir, make, run_time) -> None:
    """One of 0.02 s takes no frame at 10 a second: what it drew on the way stayed over the target."""
    s = TL.Scene(fps=FPS)
    a, b = P.Square(key="a"), P.Circle(key="b")
    s.add(a)
    s.wait(.2)
    s.play(make(a, b, run_time=run_time))
    s.wait(.2)
    assert pld_ir.build(s).returncode == 0
    at = lambda f: len(pld_ir.entities(f))  # noqa: E731
    assert at(1) == 1 and at(2 + bool(run_time == .1)) == (2 if make is P.TransformFromCopy else 1)
