"""Smoke (`P.Smoke`): what a script says of it and what the package then holds. What the engine makes of it is
cpp/daemon/jobs/tests/bakes_test.cpp's and cpp/sim/tests/gas_gpu_test.cpp's."""

import math

import pytest

import palladion as P
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from .test_cloth import FLICKS, Package, own_store  # noqa: F401  (a store of its own for each test)


def smoked(*things, wait=1, **scene):
    s = P.Scene(**scene)
    s.add(*things)
    s.wait(wait)
    return Package(s)


def test_a_smoke_is_a_gas_and_a_run_of_what_acts_on_it():
    smoke, ball = P.Smoke((1, 0, 3.2), radius=.5), P.Sphere(radius=1)
    p = smoked(P.Wind((3, 0, 0)), ball, smoke, P.Smoke((5, 0, 0), touches=ball, settle=0, finest=.1, lasts=4, kind="dust"))
    k, density = p.of("Density")
    gas = density.Gas()
    assert density.Kind() == fb.DensityKind.Gas and density.Covers() and gas.SamplesLength() == 1 and gas.SampleStep() == FLICKS // 30 and gas.Low() is None
    at, bake = p.of("Bake")
    assert (bake.Gives(0), bake.Space(), bake.Step(), bake.Done(), bake.Steps()) == (k, 0xFFFFFFFF, FLICKS // 30, 0, 0)
    assert bake.SolverType() == fb.BakeSolver.GasSolver
    solver = p.table(fb.GasSolver, bake.Solver())
    assert solver.Cell() == .5 / 16 and solver.Dark() == 5.5 and not solver.Ground() and solver.Rough() == .05
    blows, vent = p.reads(bake)
    v, form = p.of("Vent")
    assert blows.Node() == p.of("Wind")[0] and vent.Node() == v and vent.OfLength() == 0 and p.nodes[v].Parent() == k
    assert (form.Form(), form.Size().X()) == (fb.VentForm.Disc, .5)
    speed = 1.2 * math.sqrt(9.81 * .5 * (70 / 300) / (1 + 70 / 900))
    assert vent.Ahead() == pytest.approx(min(8, 25 * .5 / speed)) and bake.Settle() == math.ceil(vent.Ahead() * 30)  # it stands there already
    other = p.of("Bake", 1)[1]
    dust = p.table(fb.GasSolver, other.Solver())
    assert other.Settle() == 0 and (dust.Cell(), dust.Lasts()) == (.1, 4) and dust.Heavy() > 0
    _, vent, body = p.reads(other)
    assert vent.Ahead() == 0 and p.nodes[body.Node()].TypeName() == b"Sphere"


def test_the_wire_may_be_written_twice_and_names_the_empty_moment():
    s = P.Scene()
    s.add(P.Smoke())
    s.wait(1)
    first = s.to_wire()
    assert s.to_wire() == first
    from palladion.ir import container

    package = fb.ScenePackage.GetRootAs(container.read(first).ir)
    blob = package.Blobs(Package(s).of("Density")[1].Gas().Samples(0).Bricks())
    assert blob.Role() == b"field" and blob.Size() == 512


def test_smoke_comes_off_an_object():
    cup = P.Group(P.Cylinder(radius=.04, height=.1), P.Sphere(radius=.01).shift((.05, 0, 0)))
    p = smoked(cup, P.Smoke(cup, kind="steam"))
    bake = p.of("Bake")[1]
    vent, = p.reads(bake)
    assert [p.nodes[vent.Of(k)].TypeName() for k in range(vent.OfLength())] == [b"Cylinder", b"Sphere"]
    solver = p.table(fb.GasSolver, bake.Solver())
    assert solver.Cell() == pytest.approx(.045 / 16, rel=.2) and solver.Dries() > 0


def test_what_comes_out_changes_and_is_the_copys_own():
    s = P.Scene()
    a = P.Smoke((0, 0, 1))
    b = a.copy().shift((3, 0, 0))
    s.add(a, b)
    s.play(a.animate.set(amount=0, speed=(1, 0, 2)), run_time=1)
    s.play(b.animate.set(density=.2))
    p = Package(s)
    assert p.count("Vent") == p.count("Bake") == 2
    assert a.sends is not b.sends and p.of("Bake")[1].Gives(0) != p.of("Bake", 1)[1].Gives(0)


def test_a_copy_goes_round_and_comes_off_what_was_copied_with_it():
    s = P.Scene()
    box, lid = P.Box(), P.Sphere(radius=.1)
    both = P.Group(box, lid, P.Smoke(box, touches=lid))
    s.add(both, both.copy().shift((5, 0, 0)))
    p = Package(s)
    named = []
    for k in range(2):
        vent, body = p.reads(p.of("Bake", k)[1])
        named.append((vent.Of(0), body.Node()))
    assert len({n for pair in named for n in pair}) == 4


def test_a_thing_of_the_scene_carries_only_the_mouth():
    ship = P.Group(P.Box())
    smoke = P.Smoke((0, 0, 2))
    ship.add(smoke)
    s = P.Scene()
    s.add(ship)
    s.play(ship.animate.shift((5, 0, 0)))
    assert Package(s).of("Bake")[1].Space() == 0xFFFFFFFF


@pytest.mark.parametrize("said, why", [(dict(kind="fog"), "there are wood"), (dict(finest=0), "finest=0"), (dict(settle=-1), "settle=-1"), (dict(heat=-400), "heat"),
                                       (dict(amount=-1), "amount"), (dict(radius=0), "radius"), (dict(touches=3), "touches"), (dict(speed=(1, 2, float("nan"))), "speed")])
def test_what_is_no_smoke_is_refused(said, why):
    with pytest.raises((ValueError, TypeError, DiagnosticError), match=why):
        P.Smoke(**said)


def test_a_draft_is_coarse(monkeypatch):
    monkeypatch.setattr("palladion.core.invocation.draft", lambda: True)
    p = smoked(P.Smoke())
    bake = p.of("Bake")[1]
    assert bake.Draft() and p.table(fb.GasSolver, bake.Solver()).Cell() == .1


def test_it_says_that_no_frame_shows_it_yet():
    with pytest.warns(UserWarning, match="no frame shows it yet"):
        P.Smoke((0, 0, 1))
