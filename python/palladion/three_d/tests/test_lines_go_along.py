"""Lines of a shader that works in the space of a thing go along with it: where the engine has them, frame by frame.

`pld-ir` compiles no shader, and builds no package that holds one. So what is evaluated is the same film with constant points in
the place of the made ones (`_constant`), put there once the lines are laid with what they go along with."""

import json
import os
import subprocess
from itertools import permutations
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core import Group, Lines, ShaderValue, Table
from palladion.figures import vrm
from palladion.figures.tests.test_figures import small
from palladion.ir import schema_fb as fb
from palladion.mobject import along
from palladion.mobject.owner import Owner
from palladion.shader.tests.test_effects import Wire

AXIS = np.array([1, 2, .5])


@pytest.fixture
def ink(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    file = tmp_path / "ink.slang"
    file.write_text("""import palladion.shader;
struct Crease : IDataRow {
    struct Params { Points skin; float smile; };
    struct Row { float3 place; float weight; };
    static const uint run = 2;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {
        for (uint i = 0; i < run; ++i) { Row r; r.place = p.skin.at(i).place * p.smile; r.weight = 1; rows.put(i, r); }
    }
};
""")

    def lines(thing, frame=None, **given):
        skin = thing.mesh("face") if isinstance(thing, P.Figure) else thing
        return P.Lines(P.ShaderRows(file, "Crease", count=2, range={"place": ((-1,) * 3, (1,) * 3), "weight": (0, 1)}, skin=skin,
                                    frame=thing if frame is None else frame, smile=0), **given)

    return lines


@pytest.fixture
def actor(tmp_path):
    made = str(vrm.Source(small(tmp_path / "a.vrm")).write(tmp_path / "actor"))
    return lambda: P.Figure(made, alive=0)


def cloth():
    return P.Mesh.from_samples(24, np.array([np.eye(3), np.eye(3) + .1]), [(0, 1, 2)])


def _below(n) -> list:
    return [n, *(x for c in n.children for x in _below(c))]


def owner(*members):
    return Owner(Group(type_name="Own"), *members)


def _constant(place, frames: list):
    """As `place`, and what the shaders made is constant then. The lines and the `frames` they go along with have labels to be found by."""
    def placed(compiler) -> None:
        place(compiler)
        lines = [n for n in _below(compiler.core.root) if isinstance(n, Lines) and n.table.makers()]
        for k, n in enumerate(lines):
            n.label = f"lines {k}"
        for n in lines:
            frame = n.table.makers()[0].frame
            frame.label = frame.label or f"thing {len(frames)}"
            frames.append(frame.label)
            n.table = Table(2)
            n.table.constant("place", np.eye(3)[:2], "place")
            n.by = dict.fromkeys(n.by) | {"place": "place"}
        for k in [k for k, (n, _) in compiler.touched.items() if isinstance(n, ShaderValue)]:
            del compiler.touched[k]

    return placed


class Film:
    """What the engine has at every frame of the lines of a scene, in the order the tree has them, and of what each goes along with.
    `w` is the scene's own wire, `makers` the shader of each of the lines there."""

    def __init__(self, scene, tmp_path, at=None):
        exe = os.environ.get("PALLADION_PLD_IR") or str(Path(__file__).parents[4] / "build/release/cpp/ir/pld-ir")
        if not os.path.exists(exe):
            pytest.skip("no pld-ir built")
        self.w = Wire(scene, at=at)
        lines = [i for i, n in enumerate(self.w.nodes) if n.KindType() == fb.NodeKind.Lines]
        self.makers = [self.w.table(self.w.table(i, fb.Lines).Table(), fb.Table).Columns(0).Maker() for i in lines]
        nodes, frames = _below(scene.core.root), []
        kept = [(n, dict(vars(n))) for n in nodes]
        with pytest.MonkeyPatch.context() as m:
            m.setattr(along, "place", _constant(along.place, frames))
            (tmp_path / "s.wire").write_bytes(scene.to_wire(at=at))
        for n, had in kept:
            vars(n).update(had)
        made = subprocess.run([exe, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
        assert not made.returncode, made.stderr
        ids = {n["label"]: str(n["id"]) for n in json.loads(subprocess.check_output([exe, "dump", str(tmp_path / "s.pldn")]))["composition"]["nodes"] if n.get("label")}
        film = [json.loads(f)["nodes"] for f in subprocess.check_output([exe, "evaluate", str(tmp_path / "s.pldn")], text=True).splitlines()]
        assert len(frames) == len(lines)
        self.lines = [self._of(film, ids[f"lines {k}"]) for k in range(len(lines))]
        self.things = [self._of(film, ids[label]) for label in frames]

    @staticmethod
    def _of(film, node):
        its = [f[node] for f in film]
        world = np.array([[float.fromhex(v) for v in x["world"]] for x in its]).reshape(-1, 4, 4).transpose(0, 2, 1)
        return world, [bool(x["visible"]) for x in its]

    def goes_along(self, k=0, own=None):
        """Whether lines `k` are, at every frame, where the thing is, but for their `own` map. Gives the thing's maps."""
        (lines, _), (thing, _) = self.lines[k], self.things[k]
        np.testing.assert_allclose(lines, thing if own is None else thing @ own, atol=1e-9)
        return thing


def leans(world) -> bool:
    """Whether the axes of a map are no longer square to one another."""
    m = world[:3, :3].T @ world[:3, :3]
    return bool(np.abs(m - np.diag(np.diag(m))).max() > .01)


@pytest.mark.parametrize("first", ["thing", "lines"])
def test_a_thing_that_moves_turns_and_is_stretched_in_others_that_do(ink, tmp_path, first):
    s, a = P.Scene(fps=10), cloth()
    a.stretch(3, 0).rotate(.7, axis=AXIS).shift(P.RIGHT)
    inner = owner(a).rotate(.4, axis=P.UP, about_point=P.ORIGIN)
    outer = owner(inner).stretch(2, 1, about_point=P.ORIGIN).shift(P.OUT)
    l = ink(a)
    s.add(*((outer, l) if first == "thing" else (l, outer)))
    s.play(a.animate.shift(P.UP))
    s.play(outer.animate.shift(P.LEFT), run_time=.5)
    s.play(P.Rotate(inner, 1.2, axis=P.OUT, about_point=P.ORIGIN), run_time=.5)
    outer.shift(P.DOWN)
    s.wait(.2)
    thing = Film(s, tmp_path).goes_along()
    assert leans(thing[-1]) and len({m.tobytes() for m in thing}) > 15


def test_a_group_of_both_is_moved_once(ink, actor, tmp_path):
    for a in (cloth(), actor()):
        s, l = P.Scene(fps=10), ink(a)
        both = P.Group(a, P.Group(l))
        both.shift(P.UP).rotate(.3, axis=P.OUT).scale(2)
        was = np.array(a.node.base("translation"), float)
        both.shift(P.RIGHT)
        assert np.allclose(np.array(a.node.base("translation"), float) - was, P.RIGHT) and l.node.is_unplaced()
        assert np.allclose(both.get_center(), a.get_center())
        s.add(both)
        s.play(both.animate.shift(P.UP))
        s.play(both.animate.scale(.5))
        both.shift(P.LEFT)
        s.play(P.Rotate(both, .5, about_point=P.ORIGIN), run_time=.5)
        s.play(P.FadeOut(both, shift=P.UP), run_time=.5)
        film = Film(s, tmp_path)
        thing = film.goes_along()
        assert len({m.tobytes() for m in thing}) > 20 and not film.lines[0][1][-1]


def test_a_group_of_both_is_as_large_as_the_thing_and_stands_beside_others(ink, actor):
    for a in (cloth(), actor()):
        both, s = P.Group(P.Group(ink(a)), a), P.Scene()
        s.add(both)
        for _ in range(2):  # before a play and after
            assert both.width == a.width and np.allclose(both.get_center(), a.get_center()) and np.allclose(both.get_top(), a.get_top())
            ball = P.Sphere(radius=.1).next_to(both, P.RIGHT, buff=0)
            assert np.isclose(ball.get_left()[0], a.get_right()[0])
            s.play(both.animate.shift(P.RIGHT))
        with pytest.raises(TypeError, match="Only the frame knows"):
            both[0].get_center()
        s.to_wire()


@pytest.mark.parametrize("order", list(permutations(range(3))), ids=str)
def test_lines_that_go_along_with_lines_do_so_in_any_order(ink, tmp_path, order):
    s, a = P.Scene(fps=10), cloth()
    a.rotate(.4, axis=AXIS)
    first = ink(a).shift(P.UP)
    second = ink(a, first)
    things = a, first, second
    s.add(*(things[k] for k in order))
    s.play(a.animate.shift(P.RIGHT))
    s.play(first.animate.shift(P.UP))
    film = Film(s, tmp_path)
    one, two = (0, 1) if order.index(1) < order.index(2) else (1, 0)  # which of the film's lines each of them is
    np.testing.assert_allclose(film.lines[two][0], film.lines[one][0], atol=1e-9)
    own = np.eye(4)
    own[1, 3] = 1
    np.testing.assert_allclose(film.lines[one][0][:11], film.things[one][0][:11] @ own, atol=1e-9)
    assert not np.allclose(film.lines[one][0][10], film.lines[one][0][-1])


@pytest.mark.parametrize("held", ["all", "without the first"])
def test_a_group_with_lines_of_lines_is_moved_once_and_copied(ink, tmp_path, held):
    s, a = P.Scene(fps=10), cloth()
    first = ink(a)
    second = ink(a, first)
    whole = P.Group(second, *([first] if held == "all" else []), a).shift(P.UP)
    assert first.node.is_unplaced() and second.node.is_unplaced()
    s.add(*([] if held == "all" else [first]), whole)
    s.play(whole.animate.shift(P.RIGHT))
    if held == "all":
        other = whole.copy()
        assert other[0].rows.node.frame is other[1].node and other[1].rows.node.frame is other[2].node
        s.add(other)
        s.play(other.animate.shift(P.RIGHT))
    film = Film(s, tmp_path)
    for k in range(len(film.lines)):
        film.goes_along(k)


def test_lines_that_go_along_with_one_another_are_refused(ink):
    s, a = P.Scene(), cloth()
    first = ink(a)
    second = ink(a, first)
    second.node.add(a.node)
    s.add(first, second)
    s.wait(1)
    with pytest.raises(ValueError, match="Lines .*goes along with.*in a circle"):
        s.to_wire()


def test_who_wraps_the_table_by_hand_has_the_same_film(ink, tmp_path):
    along.ANY[0] = False  # as in a process that never made a P.Lines
    s, a = P.Scene(fps=10), cloth()
    rows = P.ShaderRows(tmp_path / "ink.slang", "Crease", count=2, range={"place": ((-1,) * 3, (1,) * 3), "weight": (0, 1)},
                        skin=a, frame=a, smile=0)
    s.add(a, P.Mobject(Lines(rows.rows.table, place="place")))
    s.play(a.animate.shift(P.UP))
    Film(s, tmp_path).goes_along()


def test_an_owner_of_both_carries_them_once(ink, tmp_path):
    s, a = P.Scene(fps=10), cloth()
    whole = owner(a, ink(a)).rotate(.3, axis=AXIS, about_point=P.ORIGIN).shift(P.UP)
    a.stretch(2, 0)
    s.add(whole)
    s.play(whole.animate.shift(P.RIGHT), a.animate.shift(P.UP))
    assert len({m.tobytes() for m in Film(s, tmp_path).goes_along()}) > 5


def test_what_an_updater_moves_and_a_part_of_an_actor(ink, actor, tmp_path):
    s, a, b, x = P.Scene(fps=10), cloth(), actor(), P.ValueTracker(0)
    a.add_updater(lambda m, dt: m.shift(dt * P.UP))
    b.shift(P.RIGHT).always.set_x(x.value)
    s.add(a, b, ink(a), ink(b, b["head"]), l := ink(b, b["head"]))
    b["head"].add(l)
    s.play(x.animate.set_value(3))
    film = Film(s, tmp_path)
    assert [len({m.tobytes() for m in film.goes_along(k)}) > 5 for k in range(3)] == [True] * 3


def test_the_place_of_their_own_is_in_the_space_of_the_thing(ink, tmp_path):
    s, a = P.Scene(fps=10), cloth()
    a.rotate(P.PI / 2).stretch(2, 0)
    l = ink(a).shift(P.UP)
    s.add(a, l)
    s.wait(.2)
    s.play(a.animate.shift(P.RIGHT))
    own = np.eye(4)
    own[1, 3] = 1
    Film(s, tmp_path).goes_along(own=own)


def test_they_come_and_go_by_themselves_and_show_nothing_else(ink, actor, tmp_path):
    for a in (cloth(), actor()):
        s, skin = P.Scene(fps=10), cloth()
        l = ink(skin, a)  # a mesh whose points are read has to be drawn; what they go along with needn't be
        s.add(a, skin)
        s.play(a.animate.shift(P.UP), run_time=.5)
        s.play(P.FadeIn(l), run_time=.5)
        s.play(P.FadeOut(a), run_time=.5)
        a.shift(P.RIGHT)
        s.wait(.5)
        s.remove(l)
        s.wait(.5)
        film = Film(s, tmp_path)
        film.goes_along()
        (_, lines), (_, thing) = film.lines[0], film.things[0]
        assert [lines[k] for k in (2, 7, 12, 17, 22)] == [False, True, True, True, False]
        assert [thing[k] for k in (2, 7, 12, 17, 22)] == [True, True, True, False, False]


def test_a_thing_that_is_not_in_the_scene_is_refused_and_not_shown(ink):
    s = P.Scene()
    s.add(ink(cloth()))
    s.wait(1)
    with pytest.raises(ValueError, match="not in the scene"):
        s.to_wire()


def test_lines_that_are_made_and_copied_later_in_the_film(ink, actor, tmp_path):
    s, a = P.Scene(fps=10), actor()
    s.add(a)
    s.play(a.animate.shift(P.UP))
    both = P.Group(a, ink(a))
    s.add(both)
    both.shift(P.RIGHT)
    other = both.copy()
    s.add(other)
    s.play(P.Rotate(other, 1, about_point=P.ORIGIN), a.animate.shift(P.LEFT))
    film = Film(s, tmp_path)
    one, two = (film.goes_along(k) for k in range(2))
    assert np.allclose(one[10], two[10]) and not np.allclose(one[-1], two[-1])


def test_what_holds_the_thing_may_come_later_and_have_time_of_its_own(ink, tmp_path):
    s, a = P.Scene(fps=10), cloth()
    l, own = ink(a), owner().rotate(.4, axis=AXIS)
    s.add(l)
    own.add(a)  # once the lines are made, and in the scene
    whole = owner(own)
    whole.node.own_time = .5 * P.time()  # as a layer has it
    s.add(whole)
    s.play(a.animate(rate_func=P.linear).shift(P.UP))
    s.play(whole.animate.shift(P.RIGHT), P.Rotate(own, 1, axis=P.OUT, about_point=P.ORIGIN))
    whole.shift(P.LEFT)
    s.wait(.3)
    thing = Film(s, tmp_path).goes_along()
    shifted = np.linalg.norm(thing[8, :3, 3] - thing[0, :3, 3])
    assert abs(shifted - .4) < 1e-6 and len({m.tobytes() for m in thing}) > 15


@pytest.mark.parametrize("played", [False, True])
def test_a_copy_of_both_is_of_its_own_and_of_the_lines_alone_goes_along_with_the_first(ink, actor, tmp_path, played):
    for a in (cloth(), actor()):
        s, l = P.Scene(fps=10), ink(a)
        both = P.Group(a, l, P.Lines(l.rows, color=P.RED))
        s.add(both)
        if played:
            s.play(l.rows.animate.set(smile=.5), a.animate.shift(P.UP))
        other, alone = both.copy(), l.copy()
        made = other[1].rows
        assert made is not l.rows and other[2].rows is made and alone.rows is l.rows and alone.node.table is l.node.table
        assert made.node.frame is other[0].node and l.rows.node.frame is a.node
        skin = made.node.points["skin"]
        assert (skin.parent if isinstance(a, P.Figure) else skin) is other[0].node
        s.add(other, alone)
        s.play(other.animate.shift(3 * P.RIGHT), a.animate.rotate(1))
        s.play(made.animate.set(smile=1))
        film = Film(s, tmp_path)
        assert len(film.lines) == 5
        maps = [film.goes_along(k) for k in range(5)]
        assert sum(np.allclose(m, maps[0]) for m in maps) == 3 and len(set(film.makers)) == 2
        moved = {film.w.nodes[n].Parent() for n, p in film.w.tracks if film.w.nodes[n].KindType() == fb.NodeKind.ShaderValue}
        assert len(moved) == 1 + played and film.w.fields(next(m for m in film.makers if m in moved))["smile", 0] in ((0,), (.5,))
        again = both.copy() if not played else other.copy()
        assert again[1].rows.node.frame is again[0].node


@pytest.mark.parametrize("thing_first", [False, True])
def test_copies_of_both_one_after_the_other_are_refused_by_name(ink, thing_first):
    import copy

    a = cloth()
    l = ink(a)
    with pytest.raises(ValueError, match="Group"):
        copy.deepcopy([a, l] if thing_first else [l, a])
    x, y = copy.deepcopy([P.Group(a, l), l])
    assert x[1] is y and y.rows.node.frame is x[0].node


def test_a_part_of_a_thing_is_copied_with_it(ink, tmp_path):
    s, a = P.Scene(fps=10), cloth()
    a.add(ink(a))
    s.add(a)
    b = a.copy().shift(P.RIGHT)
    s.add(b)
    s.play(b.animate.shift(P.UP))
    film = Film(s, tmp_path)
    assert len(set(film.makers)) == 2 and not np.allclose(film.goes_along(0), film.goes_along(1))


def test_the_wire_is_the_same_twice_and_one_frame_has_them(ink, tmp_path):
    from fractions import Fraction

    s, a = P.Scene(fps=10), cloth()
    s.add(a, l := ink(a))
    s.play(a.animate.shift(P.UP))
    assert s.to_wire() == s.to_wire() and l.node.parent is a.node.parent
    film = Film(s, tmp_path, at=Fraction(1, 2))
    assert film.goes_along()[5][1, 3] > .1


def test_what_would_put_them_elsewhere_is_refused_by_name(ink, actor):
    def says(s, *of):
        with pytest.raises(ValueError, match="goes along with.*".join(of)):
            s.to_wire()

    s, a = P.Scene(), cloth()  # an owner that moves them once more
    s.add(a, owner(ink(a)).shift(P.UP))
    s.wait(1)
    says(s, "Lines ", "Own besides.*translation")
    s, a, own = P.Scene(), cloth(), owner()  # and one that only begins to in the film
    own.add(ink(a))
    s.add(a, own)
    s.play(own.animate.shift(P.UP))
    says(s, "Lines ", "Own besides.*translation")
    s, b = P.Scene(), actor()
    b["head"].add(ink(b))
    s.add(b)
    s.wait(1)
    says(s, "Lines ", "at head.*frame=")
    s, a = P.Scene(), cloth()  # what is drawn many times
    s.add(P.Copies(a, P.Rows(place=np.eye(3))), ink(a))
    s.wait(1)
    says(s, "Lines ", "many times")


def test_lines_without_a_frame_and_of_plain_rows_stand_as_before(tmp_path):
    s, l = P.Scene(fps=10), P.Lines(P.Rows(place=np.eye(3)))
    g = P.Group(l, P.Sphere())
    g.shift(P.UP)
    s.add(g)
    s.wait(1)
    assert np.allclose(np.array(l.node.base("translation"), float), P.UP) and l.copy().rows is l.rows
    w = Wire(s)
    assert [w.nodes[n.Parent()].Parent() for n in w.nodes if n.KindType() == fb.NodeKind.Lines] == [-1]
