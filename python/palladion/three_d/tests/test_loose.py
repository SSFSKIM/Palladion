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


def test_where_it_fell_no_line_of_the_script_knows():
    scene, loose, ball, block = dropped(held=lambda ball, block: block)
    assert ball.get_center()[2] == pytest.approx(1)
    scene.play(block.animate.shift((0, 1, 0)), run_time=.5)
    for read in (ball.get_center, loose.get_top, lambda: ball.copy().next_to(ball)):
        with pytest.raises(DiagnosticError, match="is loose"):
            read()
    assert ball.get_color() is not None and block.get_center()[1] == pytest.approx(1)
    loose.release(block)
    scene.play(P.Wait(.5))
    with pytest.raises(DiagnosticError, match="is loose"):
        block.get_center()
    follows = P.Sphere(radius=.02)
    scene.add(follows)
    scene.play(ball.animate.set_color("#ff0000"), follows.animate.next_to(ball, P.UP), run_time=.5)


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
    with pytest.raises(DiagnosticError, match="none of what they touch"):
        P.Loose(box, kind={P.Box(1, 1, 1): "steel"})
    P.Loose(box)
    with pytest.raises(DiagnosticError, match="loose already"):
        P.Loose(box)


def test_each_dict_takes_groups_and_nothing_else():
    a, b, floor = P.Box(.1, .1, .1), P.Box(.1, .1, .1).shift((1, 0, 0)), P.Box(4, 4, .1).shift((0, 0, -1))
    pair, scene = P.Group(a, b), P.Scene()
    scene.add(floor, P.Loose(pair, touches=floor, kind={pair: "steel"}, bounce={pair: .9}, velocity={pair: (1, 0, 0)}, mass={b: 2}))
    scene.play(P.Wait(1))
    p = Package(scene)
    _, (first, second) = things(p)
    assert first.Bounce() == second.Bounce() == .9 and first.Density() == 7850 and p.numbers(second.Goes(), 6)[0, 0] == 1 and second.Masses() and not first.Masses()
    for name, value in dict(velocity=(1, 0, 0), mass=1, friction=1, bounce=1, spin=(0, 0, 1)).items():
        with pytest.raises(DiagnosticError, match="none of its things"):
            P.Loose(P.Box(1, 1, 1), **{name: {floor: value}})


def test_a_group_that_holds_together_is_let_go_by_its_name():
    hammer = P.Group(P.Cylinder(radius=.02, height=.3), P.Box(.12, .05, .05).shift((0, 0, .15)))
    scene = P.Scene()
    loose = P.Loose(hammer, together=hammer, held=hammer)
    scene.add(loose)
    scene.play(P.Wait(1))
    loose.release(hammer)
    scene.play(P.Wait(1))
    p = Package(scene)
    assert sum(isinstance(r, fb.BakePin) for r in p.reads(things(p)[0])) == 1


def test_what_is_copied_stands_in_the_way_as_what_it_is_a_copy_of():
    pegs = P.Copies(P.Sphere(radius=.05), P.Rows(place=[(0, 0, 0), (1, 0, 0)]))
    scene = P.Scene()
    scene.add(pegs, P.Loose(P.Sphere(radius=.1).shift((0, 0, 1)), touches=pegs))
    scene.play(P.Wait(1))
    p = Package(scene)
    assert sum(isinstance(r, fb.BakeBody) for r in p.reads(things(p)[0])) == 1


def test_copies_that_are_loose_elsewhere_say_so():
    beads = P.Copies(P.Sphere(radius=.05), P.Rows(place=[(0, 0, 0), (1, 0, 0)]))
    scene = P.Scene()
    scene.add(P.Loose(beads), P.Loose(P.Sphere(radius=.1).shift((0, 0, 1)), touches=beads))
    scene.play(P.Wait(1))
    with pytest.raises(NotImplementedError, match="a P.Loose of their own"):
        Package(scene)


def heap(**columns):
    columns = {"place": np.array([[0, 0, 1], [1, 0, 1], [2, 0, 1.5]]), **columns}
    coin, ball = P.Cylinder(radius=.1, height=.02), P.Group(P.Sphere(radius=.05), P.Sphere(radius=.05).shift((.05, 0, 0)))
    return coin, ball, P.Copies([coin, ball], P.Rows(which=[0, 1, 0], **columns))


def test_copies_are_loose_one_by_one():
    coin, ball, copies = heap(size=[1, 2, .5], velocity=[(1, 0, 0), (0, 0, 0), (0, 0, 0)], tint=["#ff0000", "#00ff00", "#0000ff"])
    copies.rotate(P.PI / 2, about_point=P.ORIGIN).shift((0, 0, 1))
    floor, box = P.Box(8, 8, .1).shift((0, 0, -.05)), P.Box(.1, .1, .1).shift((-1, 0, .05))
    scene = P.Scene(fps=30, gravity=1.62)
    loose = P.Loose(copies, box, touches=floor, kind={coin: "gold", ball: "rubber"})
    follows = P.Sphere(radius=.01).move_to(copies[2].get_center())
    scene.add(floor, loose, follows)
    scene.play(P.Wait(1))
    p = Package(scene)
    bake, (single, coins, balls) = things(p)
    assert bake.GivesLength() == 2 and bake.Gravity().Z() == pytest.approx(-1.62)
    assert single.To() == 0 and coins.To() == balls.To() == 1 and coins.Lead() == balls.Lead() == 0xFFFFFFFF
    assert coins.RowsAsNumpy().tolist() == [0, 2] and balls.RowsAsNumpy().tolist() == [1] and balls.OfLength() == 2
    assert np.allclose(p.numbers(coins.Sizes(), 1)[:, 0], [1, .5]) and np.allclose(p.numbers(balls.Sizes(), 1), 2)
    starts = p.numbers(coins.Starts(), 7)
    assert np.allclose(starts, [[0, 0, 2, 0, 0, .5 ** .5, .5 ** .5], [0, 2, 2.5, 0, 0, .5 ** .5, .5 ** .5]], atol=1e-6)
    assert coins.Density() == 19300 and balls.Bounce() == .75 and np.allclose(p.numbers(coins.Goes(), 6)[0], [1, 0, 0, 0, 0, 0])
    node = p.table(fb.Copies, p.nodes[coins.Within()].Kind())
    table = p.table(fb.Table, p.nodes[node.Table()].Kind())
    assert node.Table() == bake.Gives(1) and table.Columns(node.Place()).Name() == b"loose place" and table.Columns(node.Turn()).Source() == fb.ColumnSource.Sampled


def test_copies_are_let_go_together():
    scene = P.Scene(fps=30)
    _, _, copies = heap()
    scene.play(P.FadeIn(copies), run_time=1)
    loose = P.Loose(copies, held=copies)
    scene.play(P.Wait(1))
    loose.release()
    scene.play(P.Wait(1))
    p = Package(scene)
    (pin,) = [r for r in p.reads(things(p)[0]) if isinstance(r, fb.BakePin)]
    assert list(p.rows(pin.Points())) == [0, 1, 2]


def test_copies_that_stay_held():
    scene = P.Scene(fps=30)
    _, _, copies = heap()
    scene.add(P.Loose(copies, held=copies))
    scene.play(P.Wait(1))
    p = Package(scene)
    assert sum(isinstance(r, fb.BakePin) for r in p.reads(things(p)[0])) == 1


def test_what_is_said_of_copies_goes_over_what_one_is_made_of():
    coin, _, copies = heap()
    scene = P.Scene()
    scene.add(P.Loose(copies, kind={coin: "gold"}, bounce=.8, friction=.1))
    scene.play(P.Wait(1))
    _, (coins, balls) = things(Package(scene))
    assert coins.Density() == 19300 and coins.Bounce() == balls.Bounce() == pytest.approx(.8) and coins.Friction() == pytest.approx(.1)


def test_two_copies_of_the_same_rows_are_refused():
    rows = P.Rows(place=[(0, 0, 0), (1, 0, 0)])
    a, b = P.Copies(P.Sphere(radius=.1), rows), P.Copies(P.Box(.1, .1, .1), rows)
    with pytest.raises(DiagnosticError, match="its own P.Rows"):
        P.Loose(a, b)


def test_copies_that_cannot_be_loose_are_refused_by_name():
    for columns, why in (({"place": lambda r: (r.number, 0, 0)}, "is a function or samples"), ({"shown": [1, 0, 1]}, "Leave out the rows"), ({"size": [1, 0, 1]}, "copy 1 has no size"),
                         ({"mass": [1, 0, 1]}, "above 0"), ({"velocity": [1, 2, 3]}, "three numbers")):
        with pytest.raises(DiagnosticError, match=why):
            P.Loose(heap(**columns)[2])
    _, _, copies = heap()
    P.Loose(copies)
    with pytest.raises(DiagnosticError, match="loose already"):
        P.Loose(copies)


def test_gravity_is_the_scenes():
    with pytest.raises(ValueError, match="1.62 on the moon"):
        P.Scene(gravity="down")
    assert P.Scene(gravity=(1, 0, -2)).core.gravity == (1, 0, -2)


def spread(cloth=(), loose=(), **more):
    """A cloth over two boxes on a table: what the cloth and the boxes each say they touch."""
    scene = P.Scene(fps=24)
    table, boxes = P.Box(4, 4, .1).shift((0, 0, -.05)), P.Group(P.Box(.2, .2, .2).shift((-.3, 0, .1)), P.Box(.2, .2, .2).shift((.3, 0, .1)))
    named = {"table": table, "boxes": boxes, "one": boxes[0]}
    sheet = P.Cloth(width=1, depth=1, spacing=.1, touches=[named[k] for k in cloth]).shift((0, 0, .5))
    named["sheet"] = sheet
    things = P.Loose(boxes, touches=[named[k] for k in loose], **more)
    scene.add(table, things, sheet)
    scene.play(P.Wait(1))
    return scene


def pair(package):
    """The stiff bodies' Bake and the cloth's, by where they are, and the names of what each touches."""
    found = {}
    for k, n in enumerate(package.nodes):
        if n.KindType() == fb.NodeKind.Bake:
            bake = package.table(fb.Bake, n.Kind())
            found[bake.SolverType()] = (k, bake, [r.Node() for r in package.reads(bake) if isinstance(r, fb.BakeBody)])
    return found[fb.BakeSolver.StiffSolver], found[fb.BakeSolver.ClothSolver]


@pytest.mark.parametrize("cloth, loose, meets", [(("table", "boxes"), ("table",), 3), (("table",), ("table", "sheet"), 3), (("table", "one"), ("table",), 2), (("boxes",), ("table", "sheet"), 2)])
def test_a_cloth_and_the_things_that_it_meets_are_one_run_whoever_names_the_other(cloth, loose, meets):
    p = Package(spread(cloth, loose))
    (at, stiff, floor), (_, its, on) = pair(p)
    assert its.With() == at and stiff.With() == 0xFFFFFFFF and its.Step() == stiff.Step()
    assert len(floor) == 1 and len(on) == meets and sum(p.nodes[n].TypeName() == b"Box" for n in on) == meets


def test_a_cloth_that_meets_none_of_them_is_a_run_of_its_own():
    p = Package(spread(("table",), ("table",)))
    (_, stiff, _), (_, its, _) = pair(p)
    assert its.With() == 0xFFFFFFFF


def test_a_cloth_tied_to_a_loose_thing_is_in_its_run():
    scene = P.Scene(fps=24)
    floor, pole = P.Box(4, 4, .1).shift((0, 0, -.05)), P.Cylinder(radius=.03, height=2).shift((0, 0, 1))
    flag = P.Cloth(width=1, height=.6, spacing=.1, pinned=(P.LEFT, pole)).shift((.55, 0, 1.6))
    scene.add(floor, P.Loose(pole, touches=floor), flag)
    scene.play(P.Wait(1))
    p = Package(scene)
    (at, _, _), (_, its, on) = pair(p)
    tie = next(r for r in p.reads(its) if isinstance(r, fb.BakePin))
    assert its.With() == at and not on and p.nodes[tie.With()].TypeName() == b"Cylinder"


def test_together_they_go_in_the_finer_steps():
    scene = P.Scene(fps=60)
    ball = P.Sphere(radius=.1).shift((0, 0, 1))
    scene.add(P.Loose(ball), P.Cloth(width=1, depth=1, spacing=.1, touches=ball, settle=1))
    scene.play(P.Wait(1))
    p = Package(scene)
    (_, stiff, _), (_, its, _) = pair(p)
    assert its.Step() == stiff.Step() == FLICKS // 60 and its.Settle() == 60
    mesh = next(p.table(fb.Surface, n.Kind()) for n in p.nodes if n.TypeName() == b"Cloth" and n.KindType() == fb.NodeKind.Surface)
    assert p.table(fb.SampledMesh, mesh.Source()).SampleStep() == FLICKS // 60


def test_a_cloth_meets_every_one_of_loose_copies():
    scene = P.Scene(fps=24)
    _, _, copies = heap()
    scene.add(P.Loose(copies), P.Cloth(width=1, depth=1, spacing=.1, touches=copies))
    scene.play(P.Wait(1))
    (_, _, _), (_, _, on) = pair(Package(scene))
    assert len(on) == 3  # the coin, and the ball of two


def test_a_cloth_hangs_from_none_of_many():
    scene = P.Scene(fps=24)
    _, _, copies = heap()
    scene.add(P.Loose(copies), P.Cloth(width=1, depth=1, spacing=.1, pinned=(P.LEFT, copies)))
    scene.play(P.Wait(1))
    with pytest.raises(NotImplementedError, match="Pin it to a thing that is loose by itself"):
        Package(scene)


def test_one_run_has_one_cloth_yet():
    scene = P.Scene(fps=24)
    box = P.Box(.1, .1, .1)
    scene.add(P.Loose(box), *[P.Cloth(width=1, depth=1, spacing=.1, touches=box).shift((0, 0, 1 + k)) for k in range(2)])
    scene.play(P.Wait(1))
    with pytest.raises(NotImplementedError, match="one cloth or one liquid yet"):
        Package(scene)
    scene, boxes = P.Scene(fps=24), [P.Box(.1, .1, .1).shift((k, 0, 0)) for k in range(2)]
    scene.add(*[P.Loose(b) for b in boxes], P.Cloth(width=1, depth=1, spacing=.1, touches=boxes).shift((0, 0, 1)))
    scene.play(P.Wait(1))
    with pytest.raises(NotImplementedError, match="name them all in one P.Loose"):
        Package(scene)


def test_a_hinge_and_a_tether_say_where_each_holds():
    door, frame = P.Box(.8, .04, 2).rotate(.3, axis=P.OUT).shift((1, 2, 1)), P.Box(.1, .1, 2.1).shift((.5, 2, 1))
    lamp = P.Sphere(radius=.1).shift((0, 0, 2))
    loose = P.Loose(door, lamp, touches=frame, joints=[P.Hinge(door, frame, at=(.6, 2, 1), axis=P.OUT, bears=50), P.Tether(lamp, to=(0, 0, 3))])
    hinge, tether = loose._run.joints
    assert hinge.places.shape == (2, 6) and hinge.bears == pytest.approx(490.5) and not hinge.meets
    from palladion.mobject.frame import linear_of
    for k, m in ((0, door), (3, frame)):
        there = hinge.places[:, k:k + 3] @ linear_of(m.node).T + np.array(m.node.base("translation"), float)
        assert np.allclose(there.mean(0), (.6, 2, 1)) and np.allclose(there[0, :2], there[1, :2])
    assert tether.slack == pytest.approx(1) and tether.b is None and np.allclose(tether.places[0, 3:], (0, 0, 3))


def test_a_joint_between_what_is_not_loose_is_refused():
    a, b, c = (P.Cube(.1).shift((k, 0, 0)) for k in range(3))
    for q, says in ((P.Hinge(b, c, at=(0, 0, 0)), "neither"), (P.Hinge(a, c, at=(0, 0, 0)), "touches="), (3, "a P.Hinge")):
        with pytest.raises(DiagnosticError, match=says):
            P.Loose(a, touches=b, joints=q)
        a.node.loose = None
    with pytest.raises(DiagnosticError, match="to what"):
        P.Tether(a)


def test_a_joint_is_of_two_and_none_of_many():
    a, copies, rope = P.Cube(.1), heap()[2], P.Rope((0, 0, 2), (0, 0, 1))
    for make, says in ((lambda: P.Hinge(a, a, at=(0, 0, 0)), "not to itself"), (lambda: P.Tether(a, a), "not to itself"), (lambda: P.Hinge(copies, rope, at=(0, 0, 1)), "of copies none"),
                       (lambda: P.Tether(a, copies), "of copies none")):
        with pytest.raises(DiagnosticError, match=says):
            make()
    b, floor = P.Cube(.1).shift((1, 0, 0)), P.Box(4, 4, .1)
    with pytest.raises(DiagnosticError, match="none of what they touch"):
        P.Loose(a, b, rope, joints=P.Hinge(a, floor, at=(0, 0, 0)))
    P.Loose(a, b, rope)  # nothing of them was made loose by that


def test_joints_are_said_before_the_first_play():
    def scene(lies_in=None):
        door, frame = P.Box(.8, .04, 2), P.Box(.1, .1, 2).shift((-.45, 0, 0))
        scene = P.Scene()
        play = door if lies_in is None else lies_in(door)
        scene.play(play.animate.shift((0, 0, 1)))
        return door, frame, scene
    door, frame, film = scene()
    for make in (lambda: P.Loose(door, touches=frame, joints=P.Hinge(door, frame, at=(-.4, 0, 0))), lambda: P.Loose(P.Rope((0, 0, 3), (0, 0, 2), ties=(True, door)), door)):
        with pytest.raises(DiagnosticError, match="before the first play"):
            make()
    door, frame, film = scene(P.Group)
    with pytest.raises(DiagnosticError, match="before the first play"):
        P.Loose(door, touches=frame, joints=P.Hinge(door, frame, at=(-.4, 0, 0)))
    lamp = P.Sphere(radius=.1)  # what the film has nothing of
    P.Loose(lamp, joints=P.Tether(lamp, to=(0, 0, 3)))


def test_a_joint_lies_right_on_what_is_skewed():
    from palladion.three_d.joints import _in_scene, _own
    a = P.Box(.8, .4, 2).rotate(.4).shift((1, 0, 0))
    a.node.skew = (.3, 0, .1)
    at = np.array([[.2, .3, .4], [1, 2, 3.]])
    there = _own(a.node, at)
    from palladion.core.properties import linear_part
    L = np.array(linear_part(a.node.base("rotation"), a.node.base("angle"), (.3, 0, .1), a.node.base("scale")))
    assert np.allclose(there @ L.T + np.array(a.node.base("translation"), float), at) and np.allclose(_in_scene(a.node, there), at)
