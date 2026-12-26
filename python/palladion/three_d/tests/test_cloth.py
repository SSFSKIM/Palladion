"""Cloth and wind (`P.Cloth`, `P.Wind`): the cut, what a script says of them and what the package then holds. What the engine makes of
it is cpp/daemon/jobs/tests/bakes_test.cpp's and bake_job_gpu_test.cpp's."""

from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core import bakes
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d import cut

FLICKS = 705_600_000


@pytest.fixture(autouse=True)
def own_store(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    monkeypatch.setattr(bakes, "made", False)  # as it is again for the tests after these


def flown(fps=24, still=False, **cloth):
    scene = P.Scene(fps=fps)
    pole = P.Cylinder(radius=.03, height=3)
    said = dict(width=1.5, height=1, spacing=.1, pinned=(P.LEFT, pole)) | cloth
    flag = P.Cloth(**said)
    wind = P.Wind((7, 0, 0), gusts=0 if still else .4)
    scene.add(wind, pole, flag)
    return scene, pole, flag, wind


class Package:
    def __init__(self, scene):
        got = container.read(scene.to_wire())
        self.resources = [r[-1] for r in got.resources]
        self.comp = fb.ScenePackage.GetRootAs(got.ir).Composition()
        self.nodes = [self.comp.Nodes(k) for k in range(self.comp.NodesLength())]

    def of(self, kind, index=0):
        """The node of a kind, by its place in the package, and its table."""
        k = [i for i, n in enumerate(self.nodes) if n.KindType() == getattr(fb.NodeKind, kind)][index]
        return k, self.table(getattr(fb, kind), self.nodes[k].Kind())

    def count(self, kind):
        return sum(n.KindType() == getattr(fb.NodeKind, kind) for n in self.nodes)

    @staticmethod
    def table(cls, at):
        t = cls()
        t.Init(at.Bytes, at.Pos)
        return t

    def reads(self, bake):
        out = []
        for i in range(bake.ReadsLength()):
            r = bake.Reads(i)
            out.append(self.table({fb.BakeInput.BakeWind: fb.BakeWind, fb.BakeInput.BakePin: fb.BakePin, fb.BakeInput.BakeBody: fb.BakeBody, fb.BakeInput.BakeVent: fb.BakeVent}[r.WhatType()], r.What()))
        return out

    def numbers(self, ref, width):
        t = fb.ColumnData.GetRootAs(self.resources[ref.Index()], 0)
        return np.array([t.Singles(k) for k in range(t.SinglesLength())], np.float32).reshape(-1, width)

    def rows(self, ref):
        t = fb.RowList.GetRootAs(self.resources[ref.Index()], 0)
        return np.array([t.Rows(k) for k in range(t.RowsLength())])


def test_a_cut_is_even_and_covers_its_outline_whole():
    rim = np.array([(0, 0), (2, 0), (2, 1), (1, .4), (0, 1)], float)  # one that bends in
    p, f = cut.cut([rim], .05)
    a, b, c = p[f[:, 0]], p[f[:, 1]], p[f[:, 2]]
    area = ((b - a)[:, 0] * (c - a)[:, 1] - (b - a)[:, 1] * (c - a)[:, 0]) / 2
    assert area.min() > 0  # all turn one way
    assert area.sum() == pytest.approx(1.4, rel=1e-9)
    sides = np.concatenate([np.linalg.norm(b - a, axis=1), np.linalg.norm(c - b, axis=1), np.linalg.norm(a - c, axis=1)])
    assert sides.max() < .05 * 1.8 and sides.min() > .05 * .35
    # No direction has more of its edges than another, or it would fold there.
    e = np.concatenate([b - a, c - b, a - c])
    turn = np.arctan2(e[:, 1], e[:, 0]) % np.pi
    share = np.histogram(turn, 6, (0, np.pi))[0] / len(turn)
    assert share.max() < 1.5 / 6
    again, _ = cut.fill([cut.along(rim, .05)], .05)
    assert np.array_equal(p, again)


def test_a_hole_stays_open():
    square = lambda r: np.array([(-r, -r), (r, -r), (r, r), (-r, r)], float)  # noqa: E731
    p, f = cut.cut([square(1), square(.4)], .08)
    assert not ((np.abs(p[f].mean(1)) < .39).all(1)).any()
    assert len(cut.rim_edges(f)) == 4 * 25 + 4 * 10


def test_a_flag_is_a_surface_and_a_run_of_what_acts_on_it():
    scene, pole, flag, wind = flown()
    scene.wait(1)
    p = Package(scene)
    at, bake = p.of("Bake")
    surface = [i for i, n in enumerate(p.nodes) if n.TypeName() == b"Cloth" and n.KindType() == fb.NodeKind.Surface][0]
    assert (bake.Step(), bake.Settle(), bake.Begin(), bake.Steps(), bake.Done()) == (FLICKS // 24, 48, 0, 0, 0)  # it flies already
    assert bake.Space() == surface and bake.GivesLength() == 1 and bake.Gives(0) == surface
    blows, holds = p.reads(bake)
    assert blows.Node() == p.of("Wind")[0] and holds.Node() == p.of("Pin")[0]
    assert p.nodes[holds.With()].TypeName() == b"Cylinder"
    solver = p.table(fb.ClothSolver, bake.Solver())
    part = solver.Parts(0)
    start, pattern = p.numbers(part.Start(), 3), p.numbers(part.Pattern(), 2)
    left = p.rows(holds.Points())
    assert len(left) == 11 and np.allclose(start[left, 0], -.75) and (np.diff(left) > 0).all()
    assert np.ptp(pattern[:, 0]) == pytest.approx(1.5) and np.ptp(start[:, 2]) == pytest.approx(1) and np.ptp(start[:, 1]) == 0
    fabric = part.Fabric()
    assert (fabric.Weight(), fabric.BendWarp()) == (.12, 8e-6)
    mesh = p.table(fb.SampledMesh, p.table(fb.Surface, p.nodes[surface].Kind()).Source())
    assert mesh.SamplesLength() == 1 and mesh.SampleStep() == bake.Step() and mesh.Between() == fb.ShapeBetween.Carried


def test_the_wire_may_be_written_twice():
    scene, *_ = flown()
    scene.wait(1)
    first = scene.to_wire()
    assert scene.to_wire() == first
    assert Package(scene).count("Bake") == 1


@pytest.mark.parametrize("fps, samples", [(24, 24), (25, 25), (30, 30), (48, 24), (50, 25), (60, 30), (120, 30)])
def test_samples_fall_on_frames(fps, samples):
    scene, *_ = flown(fps)
    scene.wait(1)
    assert Package(scene).of("Bake")[1].Step() * samples == FLICKS


def test_a_cloth_that_nothing_blows_on_begins_at_rest():
    scene = P.Scene()
    scene.add(P.Cloth(width=1, depth=1, spacing=.1), P.Cloth(width=1, height=1, spacing=.1, settle=1.5))
    scene.wait(1)
    p = Package(scene)
    assert [p.of("Bake", k)[1].Settle() for k in range(2)] == [0, 45] and p.count("Pin") == 0


def test_which_cloth_a_wind_blows_on():
    scene, _, flag, wind = flown()
    sail = P.Cloth(width=1, height=1, spacing=.1)
    scene.add(sail, P.Wind((0, 3, 0), only=sail), P.Wind((0, 0, 1), exclude=[sail]))
    scene.wait(1)
    p = Package(scene)
    winds = [i for i, n in enumerate(p.nodes) if n.KindType() == fb.NodeKind.Wind]
    by = [[r.Node() for r in p.reads(p.of("Bake", k)[1]) if isinstance(r, fb.BakeWind)] for k in range(2)]
    assert by == [[winds[0], winds[2]], winds[:2]]


def test_a_wind_turns_and_a_pin_lets_go_as_everything_is_animated():
    scene, _, flag, wind = flown()
    corner = flag.pin(P.RIGHT + P.OUT)
    scene.wait(1)
    scene.play(wind.animate.set(velocity=(0, 9, 0), gusts=1), run_time=1)
    with pytest.raises(DiagnosticError, match="nothing holds it there"):
        flag.release(P.RIGHT + P.IN)
    with pytest.raises(NotImplementedError, match="before the first play"):
        flag.pin(P.OUT)
    flag.release(corner)
    scene.wait(1)
    p = Package(scene)
    tracks = [(p.comp.Tracks(k).Node(), p.comp.Tracks(k).Property()) for k in range(p.comp.TracksLength())]
    gone = [n for n, prop in tracks if prop == fb.PropertyId.Strength]
    held = [r for r in p.reads(p.of("Bake")[1]) if isinstance(r, fb.BakePin)]
    assert gone == [held[1].Node()] and len(p.rows(held[1].Points())) >= 3


def test_a_line_after_a_play_is_a_moment_of_the_story():
    scene, _, flag, wind = flown()
    scene.wait(1)
    wind.velocity = (0, 0, 3)
    wind.gusts = 0
    flag.pins[0].strength = 0
    scene.wait(1)
    p = Package(scene)
    tracks = {(p.comp.Tracks(k).Node(), p.comp.Tracks(k).Property()) for k in range(p.comp.TracksLength())}
    assert {(p.of("Pin")[0], fb.PropertyId.Strength), (p.of("Wind")[0], fb.PropertyId.Gusts)} <= tracks
    assert sum(prop == fb.PropertyId.Value for _, prop in tracks) == 3  # the wind reads three trackers


def test_a_rope_is_paid_out_and_what_it_lies_in_may_be_left_unfelt():
    scene = P.Scene()
    sail = P.Cloth(width=1, height=1, spacing=.1, inertia=.25)
    sheet = sail.pin(P.RIGHT + P.IN, slack=.1)
    scene.add(P.Group(P.Box(), sail))
    scene.wait(1)
    scene.play(sheet.animate.set(slack=.5), run_time=1)
    p = Package(scene)
    assert p.of("Bake")[1].Carry() == .25
    assert [p.comp.Tracks(k).Property() for k in range(p.comp.TracksLength())] == [fb.PropertyId.Slack]


def test_a_copy_is_a_cloth_of_its_own():
    scene, pole, flag, wind = flown()
    both = P.Group(pole, flag).copy()
    alone = flag.copy()
    scene.add(both.shift(3 * P.RIGHT), alone.shift(6 * P.RIGHT))
    flag.release()
    scene.wait(1)
    p = Package(scene)
    assert p.count("Bake") == p.count("Pin") == 3
    poles = [i for i, n in enumerate(p.nodes) if n.TypeName() == b"Cylinder"]
    held = [p.reads(p.of("Bake", k)[1])[1] for k in range(3)]
    assert len({h.Node() for h in held}) == 3
    assert sorted(h.With() for h in held) == sorted([poles[0], poles[0], poles[1]])  # what was copied with it is what it goes along with


def test_a_copy_touches_what_was_copied_with_it():
    scene = P.Scene(fps=24)
    table, floor = P.Cylinder(radius=.4, height=.1), P.Box()
    laid = P.Group(table, P.Cloth(width=1, depth=1, spacing=.1, touches=[table, floor]).shift(P.OUT))
    scene.add(floor, laid, laid.copy().shift(3 * P.RIGHT))
    scene.wait(1)
    p = Package(scene)
    tables = [i for i, n in enumerate(p.nodes) if n.TypeName() == b"Cylinder"]
    boxes = [i for i, n in enumerate(p.nodes) if n.TypeName() == b"Box"]
    on = [[r.Node() for r in p.reads(p.of("Bake", k)[1]) if isinstance(r, fb.BakeBody)] for k in range(2)]
    assert sorted(on) == [[tables[0], boxes[0]], [tables[1], boxes[0]]]


@pytest.mark.parametrize("shape, area, rims", [
    (lambda: P.Circle(radius=1), np.pi, 1), (lambda: P.Annulus(.25, 1), np.pi * (1 - .0625), 2), (lambda: P.Polygon((0, 0, 0), (2, 0, 0), (0, 1, 0)), 1, 1)])
def test_a_drawn_shape_is_a_cut_with_its_curves_and_holes(shape, area, rims):
    cloth = P.Cloth(shape(), spacing=.05).node.cloth
    assert cloth.area == pytest.approx(area, rel=.01)
    rim = cut.rim_edges(cloth.faces)
    long = np.linalg.norm(cloth.start[rim[:, 0]] - cloth.start[rim[:, 1]], axis=1)
    assert long.min() > .025 and long.max() < .08
    group = {int(v): int(v) for v in rim.ravel()}
    find = lambda v: v if group[v] == v else find(group[v])  # noqa: E731
    for a, b in rim.tolist():
        group[find(a)] = find(b)
    assert len({find(v) for v in group}) == rims


def test_what_holds_it_is_an_edge_a_corner_or_a_place():
    flag = P.Cloth(width=2, height=1, spacing=.1)
    at = flag.node.cloth.start
    points = lambda pin: at[pin.node.points]  # noqa: E731
    assert (points(flag.pin(P.OUT))[:, 2] == .5).all() and len(points(flag.pin(P.OUT))) == 21
    corner = points(flag.pin(P.LEFT + P.OUT))  # a patch, sewn up: several points, and more layers that run out
    assert len(corner) >= 3 and (np.linalg.norm(corner - (-1, 0, .5), axis=1) < .11).all()
    cloth = flag.node.cloth
    far = np.linalg.norm(cloth.start[cloth.faces].mean(1) - (-1, 0, .5), axis=1)
    assert cloth.layers[far < .06, 0].min() > 3 and np.allclose(cloth.layers[(far > .5) & (np.abs(cloth.start[cloth.faces].mean(1)) < (.8, 1, .3)).all(1)], 1)
    flag.shift(3 * P.RIGHT)
    near = points(flag.pin((3, 0, .5)))
    assert len(near) and (np.linalg.norm(near - (0, 0, .5), axis=1) < .11).all()
    with pytest.raises(DiagnosticError, match="flat that way"):
        flag.pin(P.UP)
    with pytest.raises(DiagnosticError, match="m away from there"):
        flag.pin((0, 0, 40))
    with pytest.raises(DiagnosticError, match="an edge or a corner"):
        flag.pin((1, 2, 3, 4))


@pytest.mark.parametrize("make, says", [
    (lambda: P.Cloth(width=1, height=1, fabric="velvet"), "there are silk, chiffon"),
    (lambda: P.Fabric("silk", weight=0), "weight, stretch and shear are above 0"),
    (lambda: P.Cloth(width=1), "two of its sides"),
    (lambda: P.Cloth(width=1, height=-2), "two of its sides"),
    (lambda: P.Cloth(width=1, height=1, spacing=0), "a number above 0"),
    (lambda: P.Cloth(width=10, height=10, spacing=.001), "two million points"),
    (lambda: P.Cloth([(0, 0, 0), (1, 0, 0), (0, 1, 1)]), "one of the scene's planes"),
    (lambda: P.Cloth([(0, 0), (1, 0), (0, 1)], width=2), "a cut has its own size"),
    (lambda: P.Cloth(P.Sphere(), width=2), "a mesh has its own size"),
    (lambda: P.Cloth([(0, 0), (1, 0)]), "three at least"),
    (lambda: P.Cloth(width=1, height=1, hem=-1), "metres, a number not below 0"),
    (lambda: P.Cloth(width=1, height=1, inertia=2), "from 0 to 1"),
    (lambda: P.Cloth(width=1, height=1).pin(P.LEFT, slack=-1), "not below 0"),
    (lambda: P.Cloth(width=1, height=1, pinned=(P.LEFT, P.Group(P.Box()))), "Name the one of its members that holds it"),
    (lambda: P.Cloth(width=1, height=1).pin(P.LEFT, to=P.Group(P.Box())), "a group has no place of its own"),
    (lambda: P.Wind((1, 2, 3, 4)), "three numbers"),
    (lambda: P.Wind(lumps=0), "a number above 0"),
])
def test_what_cannot_be_is_refused_by_name(make, says):
    with pytest.raises(DiagnosticError, match=says):
        make()


def test_a_mesh_as_the_cut_is_drawn_as_it_is_over_an_even_one():
    ball = P.Sphere(radius=.5).shift(2 * P.OUT)
    sack = P.Cloth(ball, spacing=.05)
    said = sack.node.cloth
    assert said.apart and said.pattern.shape == (len(said.faces), 3, 2) and said.layers is None
    off = np.linalg.norm(said.start - (0, 0, 2), axis=1)
    assert .47 < off.min() and off.max() < .505
    edge = np.linalg.norm(said.start[said.faces] - said.start[np.roll(said.faces, 1, 1)], axis=2)
    low, high = np.quantile(edge, (.01, .99))
    assert .03 < low and high < .07 and edge.max() < .075  # whatever the ball's own at its poles are
    assert np.bincount(np.unique(np.sort(np.concatenate([said.faces[:, k] for k in ((0, 1), (1, 2), (2, 0))]), 1), axis=0, return_inverse=True)[1].reshape(-1)).tolist() == [2] * (3 * len(said.faces) // 2)
    drawn = sack.node.mesh[0].reshape(-1, 3)
    assert np.abs(np.linalg.norm(drawn - (0, 0, 2), axis=1) - .5).max() < .01
    assert P.Cloth(P.Torus(), spacing=.2).node.uvs is not None


def test_a_formulas_surface_is_a_tube_that_may_be_held_by_its_rim():
    tube = P.ParametricSurface(lambda u, v: (.3 * X.cos(u), .3 * X.sin(u), v), u_range=(0, 2 * np.pi), v_range=(0, 1))
    sleeve = P.Cloth(tube, spacing=.04, fabric="silk", pinned=P.OUT)
    said = sleeve.node.cloth
    held = said.start[said.pins[0].points]
    assert len(held) > 30 and (held[:, 2] > .98).all()
    assert abs(said.area - .6 * np.pi) < .02
    assert said.layers is not None  # its lower rim is hemmed


def test_a_cut_has_its_edges_halved_until_they_are_short():
    from palladion.three_d.even import finer

    P0, F = np.array([(0., 0, 0), (1, 0, 0), (0, .1, 0), (1, .1, 0)]), np.array([(0, 1, 2), (1, 3, 2)])
    at, faces, own = finer(P0, F, P0[F], .06)
    assert np.allclose(at[faces], own)
    q = at[faces]
    assert np.linalg.norm(q - np.roll(q, 1, 1), axis=2).max() <= .06
    assert np.isclose(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])[:, 2].sum() / 2, .1)
    # Beside what stays as it is, however long that is.
    at, faces, _ = finer(np.append(P0, [(0, -1, 0)], 0), np.append(F, [(1, 0, 4)], 0), np.zeros((3, 3, 1)), .06, np.array([1, 1, 0, 0, 1], bool))
    q = at[faces]
    long = np.linalg.norm(q - np.roll(q, 1, 1), axis=2).max(1)
    assert np.isclose(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])[:, 2].sum() / 2, .6) and long[q[..., 1].max(1) > 1e-9].max() <= .06 < long.max()


def test_what_it_touches_is_every_surface_of_what_is_named():
    scene = P.Scene(fps=24)
    table, bowls = P.Cylinder(radius=.4, height=.1), P.Group(P.Sphere(radius=.1), P.Group(P.Sphere(radius=.2)))
    scene.add(table, bowls, P.Box(), P.Cloth(width=1, depth=1, spacing=.1, touches=[table, bowls, table]).shift(P.OUT))
    scene.wait(1)
    p = Package(scene)
    on = [r.Node() for r in p.reads(p.of("Bake")[1]) if isinstance(r, fb.BakeBody)]
    assert [p.nodes[n].TypeName() for n in on] == [b"Cylinder", b"Sphere", b"Sphere"]
    alone = P.Scene(fps=24)
    alone.add(P.Cloth(width=1, depth=1, spacing=.1, touches=table))
    alone.wait(1)
    with pytest.raises(Exception, match="what a cloth touches"):
        alone.to_wire()
    with pytest.raises(DiagnosticError, match="solids and meshes of the scene"):
        P.Cloth(width=1, depth=1, touches="table")


def test_a_draft_is_coarser_and_says_so(monkeypatch):
    def flag():
        scene = P.Scene(fps=24)
        big, small = P.Cloth(width=3, height=2, spacing=.02), P.Cloth(width=1, height=1, spacing=.05)
        scene.add(big, small)
        scene.wait(1)
        p = Package(scene)
        return [len(c.node.cloth.start) for c in (big, small)], [p.of("Bake", k)[1].Draft() for k in range(2)]

    final, told = flag()
    assert told == [False, False]
    monkeypatch.setattr("sys.argv", ["scene.py", "--draft"])
    draft, told = flag()
    assert told == [True, False]  # the small one has few points as it is
    assert final[0] > 15_000 and 4_000 < draft[0] < 5_500 and draft[1] == final[1]


def test_a_shape_is_a_cut():
    sail = P.Cloth([(0, 0, 0), (2, 0, 0), (0, 0, 3)], spacing=.1, fabric=P.Fabric("canvas", weight=.3))
    start, faces = sail.node.cloth.start, sail.node.shape.constant
    assert np.ptp(start[:, 1]) == 0 and np.ptp(start[:, 2]) == 3 and sail.fabric.numbers.weight == .3
    assert "weight=0.3" in repr(sail.fabric)


def test_a_hem_weighs_the_same_however_far_apart_the_points_lie():
    def heavier(**k):  # square metres of cloth that lie there beyond the piece's own
        node = P.Cloth(width=2, height=1, fabric="nylon", **k).node
        c = node.shape.constant
        faces = np.empty_like(c.indices)
        faces[c.triangles] = c.numbers[c.vertices[c.indices]]
        p = node.cloth.pattern[faces]
        u, v = p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]
        area = np.abs(u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]) / 2
        return float(area @ (node.cloth.layers[:, 0] - 1))

    said = 2 * (2 * 1 - 1.95 * .95)  # two layers more, 25 mm wide all round
    assert [heavier(spacing=s) for s in (.01, .03, .08)] == pytest.approx([said] * 3, rel=.03)
    raw, leather = P.Cloth(width=1, height=1, hem=0), P.Cloth(width=1, height=1, fabric="leather")
    assert raw.node.cloth.layers is None and leather.node.cloth.layers is None


def test_points_come_from_how_the_fabric_folds_and_from_how_large_it_is():
    count = lambda **k: len(P.Cloth(**k).node.cloth.start)  # noqa: E731
    small, silk, tent = count(width=.2, height=.2, fabric="canvas"), count(width=1, height=1, fabric="silk"), count(width=20, height=10, fabric="nylon")
    assert 2_500 < small < 4_000 and small < silk <= 55_000 and 40_000 < tent < 55_000


@pytest.mark.parametrize("which, reads", [(0, ["BakeWind", "BakePin"]), (1, ["BakeBody", "BakeBody"])])
def test_what_the_guide_says_is_a_scene(monkeypatch, which, reads):
    text = (Path(__file__).resolve().parents[4] / "docs/authoring.md").read_text().split("### Cloth and wind")[1]
    ran = []
    monkeypatch.setattr(P, "run", ran.append)
    exec(compile(text.split("```python\n")[1 + which].split("```")[0], "guide.py", "exec"), {"__name__": "guide"})
    p = Package(ran[0])
    assert [type(r).__name__ for r in p.reads(p.of("Bake")[1])] == reads


def test_a_scene_without_cloth_has_nothing_of_it(monkeypatch):
    monkeypatch.setattr(bakes, "made", False)
    scene = P.Scene()
    scene.add(P.Sphere())
    scene.wait(1)
    assert Package(scene).count("Bake") == 0
    scene.to_wire(at=0)  # and its frames are written one by one
    draped = P.Scene()
    draped.add(P.Cloth(width=1, height=1, spacing=.2))
    draped.wait(1)
    with pytest.raises(NotImplementedError, match="written whole"):
        draped.to_wire(at=0)


def test_a_mesh_gives_its_picture_to_the_cloth_that_is_made_of_it():
    v, f = np.array([(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)], float), np.array([(0, 1, 2), (0, 2, 3)])
    pixels = np.full((8, 8, 4), 200, np.uint8)
    pixels[..., 3] = 255
    mesh = P.Mesh(v, f, uvs=v[:, [0, 2]], color=P.ImagePaint(pixels))
    flag = P.Cloth(mesh, spacing=.1)
    (m,), = [flag.node.maps]
    assert m.kind == "color" and m.paint.node.parent is flag.node and m.paint.node is not mesh.node.maps[0].paint.node
    assert not P.Cloth(mesh, spacing=.1, color="#ff0000").node.maps
    s = P.Scene()
    s.add(flag)
    s.wait(.5)
    assert Package(s).count("Bake") == 1


def test_two_rims_that_lie_on_each_other_are_one_and_what_only_touches_is_two():
    from palladion.three_d.even import edges_of, sewn_up

    v = np.array([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (1, 0, 0), (2, 0, 0), (2, 1, 0), (1, 1, 0), (2, 1, 0), (3, 1, 0), (3, 2, 0)], float)
    f = np.array([(0, 1, 2), (0, 2, 3), (4, 5, 6), (4, 6, 7), (8, 9, 10)])
    got = sewn_up(v, f)
    assert (edges_of(got, len(v))[2] == 2).sum() == 3 and len(np.unique(got)) == 9

def test_walls_that_meet_in_one_edge_are_parted():
    from palladion.three_d.even import edges_of, even

    # Two halves of a sheet with a fin on the line between them.
    points = np.array([(0, 0, 0), (0, 1, 0), (1, 0, 0), (1, 1, 0), (-1, 0, .1), (-1, 1, .1), (0, 0, 1), (0, 1, 1)], float)
    faces = np.array([(0, 2, 3), (0, 3, 1), (4, 0, 1), (4, 1, 5), (0, 1, 7), (0, 7, 6)])
    e = even(points, faces, .1)
    _, _, count = edges_of(e.faces, len(e.points))
    assert count.max() == 2
    sheet = np.abs(e.points[e.faces][:, :, 2]).max(1) < .11  # and the sheet is still one: no rim along the line
    E, _, count = edges_of(e.faces[sheet & (np.ptp(e.points[e.faces][:, :, 0], axis=1) > 1e-6)], len(e.points))
    rim = e.points[E[count == 1]].mean(1)
    assert not (np.abs(rim[:, 0]) < .02)[(rim[:, 1] > .05) & (rim[:, 1] < .95)].any()


def test_walls_round_both_ends_of_the_edge_they_meet_in_are_parted_too():
    from palladion.three_d.even import edges_of, parted

    # Three leaves of a book, bound together at the back by a triangle at each end of it.
    points = np.array([(0, 0, 0), (0, 0, 1), (1, 0, .5), (1, 1, .5), (1, -1, .5)], float)
    faces = np.array([(0, 1, 2), (1, 0, 3), (1, 0, 4), (0, 2, 3), (0, 2, 4), (1, 3, 2), (1, 4, 2)])
    at, f = parted(points, faces)
    assert edges_of(f, len(at))[2].max() == 2 and np.array_equal(at[f], faces)


def test_an_even_mesh_faces_one_way_all_over():
    """Of a mesh with a patch that faces the other way, and of a band that has but one side: the solver takes a cloth's edges to be passed once each way."""
    from palladion.three_d.even import even, parted

    def passed(F, n):
        way = F * n + np.roll(F, -1, 1)
        return np.unique(way, return_counts=True)[1].max()

    i, j = (k.ravel() for k in np.meshgrid(np.arange(6), np.arange(6), indexing="ij"))
    points = np.array([(x / 6, y / 6, 0) for x in range(7) for y in range(7)])
    F = np.concatenate([np.stack([7 * i + j, 7 * i + 7 + j, 7 * i + 8 + j], 1), np.stack([7 * i + j, 7 * i + 8 + j, 7 * i + 1 + j], 1)])
    patch = points[F].mean(1)[:, 0] < .4
    F[patch] = F[patch][:, ::-1]
    e = even(points, F, .1)
    assert passed(e.faces, len(e.points)) == 1 and len(e.points) == len(even(points, F[:, ::-1], .1).points)
    at = (e.share[..., None] * points[F[e.on]]).sum(1)  # by the corners as they were given
    assert np.abs(at - e.points).max() < 1e-9 and np.linalg.norm(np.ptp(e.points, axis=0)) == pytest.approx(2**.5)
    rim = np.unique(np.sort(np.concatenate([e.faces[:, [0, 1]], e.faces[:, [1, 2]], e.faces[:, [2, 0]]]), 1), axis=0, return_counts=True)[1]
    assert (rim == 1).sum() < 60  # and no border at the patch
    n = 24
    a = np.arange(n) * 2 * np.pi / n
    band = np.concatenate([np.stack([(1 + w * np.cos(a / 2)) * np.cos(a), (1 + w * np.cos(a / 2)) * np.sin(a), w * np.sin(a / 2)], 1) for w in (-.2, .2)])
    k = np.arange(n - 1)
    F = np.concatenate([np.stack([k, k + 1, k + 1 + n], 1), np.stack([k, k + 1 + n, k + n], 1), [(n - 1, n, 0), (n - 1, 0, 2 * n - 1)]])
    where, F = parted(band, F)
    assert passed(F, len(where)) == 1 and len(where) in (2 * n + 1, 2 * n + 2)


@pytest.mark.parametrize("sliver", [(4, 1, 5), (6, 7, 8)])  # at the sheet's side, and by itself
def test_an_even_mesh_has_no_triangle_without_an_area(sliver):
    from palladion.three_d.even import edges_of, even

    points = np.array([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (1, 0, 0), (.6, 0, 0), (1.455, .774, 0), (1.143, .668, 0), (1.385044, .750386, 3.9e-5)], float)
    e = even(points, np.array([(0, 1, 2), (0, 2, 3), sliver]), .1)
    E, _, _ = edges_of(e.faces, len(e.points))
    assert np.linalg.norm(e.points[E[:, 0]] - e.points[E[:, 1]], axis=1).min() > .01
    assert len(np.unique(e.faces)) == len(e.points)
