"""Liquids (`P.Liquid`): what a script says of one and what the package then holds. What the engine makes of it is
cpp/daemon/jobs/tests/bakes_test.cpp's and cpp/sim/tests/liquid_gpu_test.cpp's."""

import numpy as np
import pytest

import palladion as P
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from .test_cloth import FLICKS, Package, own_store  # noqa: F401  (a store of its own for each test)

CUP = [(0, 0), (.05, 0), (.05, .12), (.046, .12), (.046, .005), (0, .005)]


def cup():
    return P.SolidOfRevolution(CUP)


def poured(*things, **scene):
    s = P.Scene(**scene)
    s.add(*things)
    s.wait(1)
    return Package(s)


def test_a_liquid_is_a_run_and_a_surface_whose_moments_have_their_own_faces():
    glass, bowl, floor = cup(), cup().shift((.3, 0, 0)), P.Box(4, 4, .1).shift((0, 0, -.05))
    p = poured(glass, bowl, floor, P.Liquid(glass, "milk", litres=.2, touches=[bowl, floor], settle=.5))
    at, bake = p.of("Bake")
    k = bake.Gives(0)
    s = p.table(fb.SampledMesh, p.table(fb.Surface, p.nodes[k].Kind()).Source())
    assert s.Mesh() is None and s.SamplesLength() == 1 and s.SampleStep() == FLICKS // 30 and s.Samples(0).Count() == 3
    assert (bake.Space(), bake.Step(), bake.Settle(), bake.SolverType()) == (0xFFFFFFFF, FLICKS // 30, 15, fb.BakeSolver.LiquidSolver)
    solver = p.table(fb.LiquidSolver, bake.Solver())
    assert solver.Cell() == pytest.approx(.1 / 40) and solver.Weight() == 1030 and solver.FillsLength() == 1
    f = solver.Fills(0)
    assert (p.nodes[f.Of(0)].TypeName(), f.OfLength(), f.Whole(), f.Litres(), f.Level()) == (b"Turned", 1, False, .2, 0)
    assert [r.Node() for r in p.reads(bake)] != [] and f.Of(0) not in [r.Node() for r in p.reads(bake)]
    assert bake.Gravity().Z() == pytest.approx(-9.81, abs=.01)


def test_how_much_and_of_what():
    box = P.Cube(side_length=.5)
    p = poured(box, P.Liquid(box, whole=True), P.Liquid(P.Group(a := cup(), b := cup().shift((1, 0, 0))), "tea"), a, b)
    first, second = (p.table(fb.LiquidSolver, p.of("Bake", k)[1].Solver()).Fills(0) for k in range(2))
    assert first.Whole() and second.Level() == .8 and second.OfLength() == 2  # a group is one thing
    look = P.Liquid(cup()).clear
    assert look.ior == 1.333 and look.after == pytest.approx(.06)
    assert P.Liquid(cup(), clear="whisky").clear.after == P.Liquid(cup(), clear="whisky", finest=.002).clear.after == pytest.approx(.06)
    assert P.Liquid(cup(), "juice").clear is None and P.Liquid(cup(), color=P.RED).clear is None


def test_what_is_liquid_as_a_whole_need_not_be_added_and_is_not_seen_then():
    p = poured(P.Liquid(hidden := P.Box(1, 1, 1).shift((0, 0, 2)), whole=True))
    f = p.table(fb.LiquidSolver, p.of("Bake")[1].Solver()).Fills(0)
    assert p.nodes[f.Of(0)].TypeName() == b"Box" and hidden.node.visible == 0
    s = P.Scene()
    s.add(P.Liquid(block := P.Box(1, 1, 1), whole=True), block)
    s.wait(1)
    assert Package(s).of("Bake") and block.node.visible != 0 and len(s._handles) == 2
    s = P.Scene()  # of a group, what the script added itself is seen
    s.add(P.Liquid(P.Group(seen := P.Box(1, 1, 1), other := P.Box(1, 1, 1).shift((3, 0, 0))), whole=True), seen)
    s.wait(1)
    assert Package(s).of("Bake") and seen.node.visible != 0 and other.node.visible == 0 and len(s._handles) == 3


def test_it_comes_out_of_a_tap_that_is_opened_moved_and_turned():
    s, basin = P.Scene(), cup()
    tap = P.Tap((0, 0, .3), radius=.004, speed=.8, open=0)
    s.add(basin, tap, water := P.Liquid(tap, touches=basin))
    s.play(tap.animate.set(open=1), run_time=.2)
    s.play(tap.animate.shift((.02, 0, 0)).set(speed=.5))
    p = Package(s)
    bake = p.of("Bake")[1]
    solver = p.table(fb.LiquidSolver, bake.Solver())
    assert solver.Cell() == pytest.approx(.002) and solver.FillsLength() == 0
    k = next(p.nodes[r.Node()] for r in p.reads(bake) if p.nodes[r.Node()].KindType() == fb.NodeKind.Vent)
    v = p.table(fb.Vent, k.Kind())
    assert v.Form() == fb.VentForm.Disc and v.Size().X() == pytest.approx(.004) and v.Size().Y() > 0 and p.nodes[k.Parent()].TypeName() == b"Tap"
    assert water.get_center()[2] == pytest.approx(.3)
    assert water.clear.after == pytest.approx(.06) and P.Liquid(tap).clear.after == pytest.approx(.0048)  # as dark as a basin of it is, not as its stream
    both = P.Liquid([basin, tap], level=.3)
    assert len(both.node.liquid.fills) == len(both.node.liquid.taps) == 1 and both.node.liquid.cell == pytest.approx(.1 / 40)
    none = P.Liquid([basin, tap], level=0, touches=(floor := P.Box(1, 1, .1)))  # a vessel that is empty at first is one that it meets
    assert not none.node.liquid.fills and len(none.node.liquid.touches) == 2 and none.node.liquid.cell == both.node.liquid.cell and floor.node in none.node.liquid.touches
    for bad in (lambda: P.Liquid(basin, level=0), lambda: P.Tap(radius=0), lambda: P.Tap(open=2), lambda: P.Tap(speed=-1), lambda: P.Liquid(tap, level=.5)):
        with pytest.raises(DiagnosticError):
            bad()


def test_it_and_loose_things_that_it_meets_are_worked_out_together():
    s, basin, floor = P.Scene(), cup(), P.Box(1, 1, .1).move_to((0, 0, -.05))
    cork, die = P.Box(.02, .02, .02).move_to((0, 0, .1)), P.Box(.01, .01, .01).move_to((.02, 0, .12))
    s.add(basin, floor, loose := P.Loose(cork, die, touches=[basin, floor], kind={cork: "wood", die: "glass"}), P.Liquid(basin, level=.5, touches=[cork, die]))
    s.wait(1)
    p = Package(s)
    bakes = [p.of("Bake", k) for k in range(2)]
    stiff, wet = (next(b for _, b in bakes if b.SolverType() == t) for t in (fb.BakeSolver.StiffSolver, fb.BakeSolver.LiquidSolver))
    assert stiff.Step() == wet.Step() and p.nodes[wet.With()].KindType() == fb.NodeKind.Bake and stiff.With() == 0xFFFFFFFF
    assert sum(r.WhatType() == fb.BakeInput.BakeBody for r in (wet.Reads(k) for k in range(wet.ReadsLength()))) == 2
    assert loose is not None
    s, basin = P.Scene(), cup()  # and one that holds it may be loose itself: a glass that is knocked over
    s.add(basin, P.Loose(basin), P.Liquid(basin))
    s.wait(1)
    assert Package(s).of("Bake", 1)


def test_it_goes_by_its_vessel_alone_and_a_copy_by_the_copys():
    s = P.Scene()
    glass = cup()
    both = P.Group(glass, P.Liquid(glass))
    other = both.copy().shift((.5, 0, 0))
    s.add(both, other)
    s.play(both.animate.shift((0, .2, 0)))
    p = Package(s)
    filled = []
    for k in range(2):
        bake = p.of("Bake", k)[1]
        filled.append(p.table(fb.LiquidSolver, bake.Solver()).Fills(0).Of(0))
    assert filled[0] != filled[1]


def test_its_place_is_that_of_what_it_fills():
    glass = cup().shift((1, 0, 0))
    both = P.Group(glass, P.Liquid(glass))
    other = both.copy().shift((1, 0, 0))
    assert both[1].get_center() == pytest.approx([1, 0, .06]) and both[1].width == pytest.approx(.1)
    assert other[1].get_center() == pytest.approx([2, 0, .06])


def test_the_wire_may_be_written_twice():
    s = P.Scene()
    glass = cup()
    s.add(glass, P.Liquid(glass))
    s.wait(1)
    assert s.to_wire() == s.to_wire()


@pytest.mark.parametrize("make, says", [
    (lambda: P.Liquid(cup(), "lava"), "there are water"),
    (lambda: P.Liquid(cup(), level=1.2), "brim"),
    (lambda: P.Liquid(cup(), level=.5, litres=1), "Give one of them"),
    (lambda: P.Liquid((1, 2)), "what it fills"),
    (lambda: P.Liquid(cup(), touches="floor"), "solids and meshes"),
])
def test_what_makes_no_sense_is_said(make, says):
    with pytest.raises(DiagnosticError, match=says):
        make()


def test_what_it_fills_has_to_be_there():
    s = P.Scene()
    s.add(P.Liquid(cup()))
    s.wait(1)
    with pytest.raises(Exception, match="fills"):
        s.to_wire()


def test_a_part_of_a_sea_goes_with_what_splashes():
    sea, ball = P.Sea(3, fetch=2e3, current=(.5, 0)), P.Sphere(radius=.15).shift((P.time(), 2, 1))
    s = P.Scene()
    s.add(sea, ball, P.Liquid(sea, touches=ball, finest=.03, size=(1.5, 1.2, .9)))
    s.wait(1)
    p = Package(s)
    at, bake = p.of("Bake")
    solver = p.table(fb.LiquidSolver, bake.Solver())
    of = solver.Sea()
    assert solver.FillsLength() == 0 and [of.Wide().X(), of.Wide().Y(), of.Wide().Z()] == [1.5, 1.2, .9] and of.High() > 0
    assert bake.GivesLength() == 3 and bake.Gives(1) == of.Top()
    dark, thin = (p.table(fb.Surface, p.nodes[bake.Gives(k)].Kind()) for k in (0, 2))
    assert dark.Clear() is None and dark.Shader() != 0xFFFFFFFF, "the sea's own look"
    assert thin.Clear().Ior() == pytest.approx(1.333) and thin.Clear().Depth() == 1 and thin.Shader() == 0xFFFFFFFF, "what is thin is seen through"
    top = p.table(fb.SampledField, p.nodes[of.Top()].Kind())
    assert [(top.Axes(k).Count(), top.Axes(k).Past(), top.Axes(k).Step()) for k in range(2)] == [(50, fb.Spread.Repeat, .03), (40, fb.Spread.Repeat, .03)]
    assert top.Axes(0).First() == pytest.approx(.015) and top.SampleStep() == bake.Step() and top.Columns(0).Width() == 3
    assert of.LotsLength() == 1 and of.OfLength() == 6 and all(p.nodes[of.Of(k)].KindType() == fb.NodeKind.Tracker for k in range(6))
    waves = np.frombuffer(fb.ColumnData.GetRootAs(p.resources[of.Waves().Index()]).SinglesAsNumpy(), np.float32).reshape(-1, 6)
    assert len(waves) == of.Lots(0) > 50 and np.hypot(waves[:, 0], waves[:, 1]).max() * .12 < 2 * np.pi, "none shorter than four cells"
    assert len(p.reads(bake)) == 1, "the ball is what it goes round"
    assert sum(p.nodes[k].TypeName() == b"Went" for k in range(len(p.nodes))) == 1, "and it makes rings beyond"


def test_the_sheet_is_open_only_while_the_part_is_seen(monkeypatch):
    from palladion.water import splash

    said, settled = [], splash.Part.settled
    monkeypatch.setattr(splash.Part, "settled", lambda self, node: (settled(self, node), said.append((repr(self.there.base("value")[0]), len(node.clips("visible"))))))
    s = P.Scene()
    sea, ball = P.Sea(3), P.Sphere(radius=.2)
    part = P.Liquid(sea, touches=ball, finest=.05, size=(2, 2, 1))
    s.add(sea, ball)
    s.wait(1)
    s.add(part)
    s.wait(1)
    s.remove(part)
    s.wait(1)
    s.to_wire()
    (there, times), = said
    assert "read(Surface.property" in there and times == 2, "it comes and it goes"
    faded = P.Scene()
    sea, ball = P.Sea(3), P.Sphere(radius=.2)
    part = P.Liquid(sea, touches=ball, finest=.05, size=(2, 2, 1))
    faded.add(sea, ball)
    faded.play(P.FadeIn(part))
    with pytest.raises(NotImplementedError, match="doesn't fade"):
        faded.to_wire()


@pytest.mark.parametrize("say, why", [
    (lambda sea, x: P.Liquid(sea, "milk", touches=x), "that sea's water"), (lambda sea, x: P.Liquid(sea, level=.5, touches=x), "that sea's water"),
    (lambda sea, x: P.Liquid(sea), "touches= names what falls"), (lambda sea, x: P.Liquid(sea, touches=x, size=(1, -1)), "above 0"),
    (lambda sea, x: P.Liquid(x, size=2), "which part of a P.Sea"), (lambda sea, x: P.Liquid(sea, around=3, touches=x), "a place of the sea"),
])
def test_a_part_of_a_sea_that_cannot_be_is_refused(say, why):
    with pytest.raises(Exception, match=why):
        say(P.Sea(3), P.Box(1, 1, 1))
