"""Things that are loose (`P.Loose`): what a script says of them and what the package then holds. What the engine makes of it is
cpp/daemon/jobs/tests/bakes_test.cpp's and bake_job_gpu_test.cpp's."""

import numpy as np
import pytest

import palladion as P
from palladion.core import bakes
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d.tests.test_cloth import FLICKS, Package


@pytest.fixture(autouse=True)
def own_store(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    monkeypatch.setattr(bakes, "made", False)  # as it is again for the tests after these


def dropped(fps=30, **said):
    scene = P.Scene(fps=fps)
    floor, ball = P.Box(4, 4, .1).shift((0, 0, -.05)), P.Sphere(radius=.1).shift((0, 0, 1))
    block = P.Box(.2, .1, .1).shift((.05, 0, .05))
    said = {k: v(ball, block) if callable(v) else v for k, v in said.items()}
    loose = P.Loose(ball, block, touches=floor, **said)
    scene.add(floor, loose)
    return scene, loose, ball, block


def things(package):
    k, bake = package.of("Bake")
    solver = package.table(fb.StiffSolver, bake.Solver())
    return bake, [solver.Things(i) for i in range(solver.ThingsLength())]


def test_what_is_loose_goes_by_the_rows_of_a_table_from_where_it_was_put():
    scene, _, ball, block = dropped(kind=lambda ball, block: {ball: "steel"}, velocity=lambda ball, block: {ball: (3, 0, 1)})
    scene.play(P.Wait(1))
    p = Package(scene)
    bake, (a, b) = things(p)
    assert bake.SolverType() == fb.BakeSolver.StiffSolver and bake.Step() == FLICKS // 30 and bake.Steps() == 0
    table = p.table(fb.Table, p.nodes[bake.Gives(0)].Kind())
    assert [table.Columns(k).Name() for k in range(4)] == [b"place", b"turn", b"speed", b"spin"] and table.Rows() == 2
    assert [table.Columns(k).Rate() for k in range(2)] == [2, 3]
    assert a.Density() == 7850 and b.Density() == 650 and a.Bounce() == .55 and not b.Goes()
    assert np.allclose(p.numbers(a.Goes(), 6), [3, 0, 1, 0, 0, 0])
    lead = p.nodes[a.Lead()]
    assert lead.KindType() == fb.NodeKind.Group and lead.Parent() == p.nodes[a.Within()].Parent()
    said = {lead.Properties(k).Id() for k in range(lead.PropertiesLength())}
    assert fb.PropertyId.Translation in said and fb.PropertyId.Scale not in said
    (body,) = p.reads(bake)
    assert body.Friction() == .5 and p.nodes[body.Node()].TypeName() == b"Box"


def test_what_is_held_is_moved_by_hand_until_it_is_let_go():
    scene, loose, ball, _ = dropped(held=lambda ball, block: ball)
    scene.play(ball.animate.shift((1, 0, 0)), run_time=1)
    loose.release(ball)
    scene.play(P.Wait(1))
    p = Package(scene)
    bake, (a, _) = things(p)
    pins = [r for r in p.reads(bake) if isinstance(r, fb.BakePin)]
    assert len(pins) == 1 and list(p.rows(pins[0].Points())) == [0]
    with pytest.raises(DiagnosticError, match="isn't held"):
        P.Loose(P.Box(1, 1, 1)).release()  # nothing to let go is no fault
        dropped()[1].release(P.Box(1, 1, 1))


def test_after_a_play_it_is_loose_from_that_line_on():
    scene = P.Scene(fps=24)
    blocks = P.Group(*[P.Box(.1, .1, .1).shift((0, 0, .05 + .1 * k)) for k in range(3)])
    floor = P.Box(1, 1, .1).shift((0, 0, -.05))
    scene.add(floor)
    scene.play(P.FadeIn(blocks), run_time=1)
    P.Loose(blocks, touches=floor)
    scene.play(P.Wait(1))
    p = Package(scene)
    bake, all_of = things(p)
    assert len(all_of) == 3 and sum(isinstance(r, fb.BakePin) for r in p.reads(bake)) == 3


def test_what_holds_together_is_one_thing_about_its_middle():
    scene = P.Scene()
    hammer = P.Group(P.Cylinder(radius=.02, height=.3), P.Box(.12, .05, .05).shift((0, 0, .15))).shift((3, 0, 1))
    scene.add(P.Loose(hammer, together=hammer, kind="oak"))
    scene.play(P.Wait(1))
    _, (one,) = things(Package(scene))
    assert one.OfLength() == 2 and one.Middle().X() == pytest.approx(3) and .9 < one.Middle().Z() < 1.1


def test_what_cannot_be_loose_is_refused_by_name():
    box = P.Box(1, 1, 1)
    with pytest.raises(DiagnosticError, match="there are wood"):
        P.Loose(box, kind="cheese")
    with pytest.raises(DiagnosticError, match="from 0"):
        P.Loose(box, bounce=2)
    with pytest.raises(DiagnosticError, match="none of its things"):
        P.Loose(box, held=P.Box(1, 1, 1))
    with pytest.raises(DiagnosticError, match="moves by itself already"):
        P.Loose(P.Cloth(width=1, height=1, spacing=.3))
    with pytest.raises(DiagnosticError, match="no solid"):
        P.Loose(P.Circle())
    P.Loose(box)
    with pytest.raises(DiagnosticError, match="loose already"):
        P.Loose(box)
