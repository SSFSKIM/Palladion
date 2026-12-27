"""`P.at_opening`: a value held as the frame's shutter opens, among a shader's numbers, which otherwise follow each instant."""

from __future__ import annotations

import pytest

import palladion as pl
from palladion import expr as X
from palladion.ir import schema_fb as fb

from .test_effects import LOOK, Wire, smear


class Held(Wire):
    """The trackers of a wire that are worked out at a frame's opening, and the reads of them."""

    def opening(self, i) -> bool:
        while i >= 0:
            if self.nodes[i].AtOpening():
                return True
            i = self.nodes[i].Parent()
        return False

    def held(self) -> list[int]:
        return [i for i, n in enumerate(self.nodes) if n.KindType() == fb.NodeKind.Tracker and self.opening(i)]

    def read(self) -> set[int]:
        return {self.comp.Reads(i).Node() for i in range(self.comp.ReadsLength())}


def effect(**fields):
    s = pl.Scene(fps=10)
    e = smear(**fields)
    s.camera.add_effects(e)
    return s, e


def test_a_number_is_what_it_was():
    two = X.lift(2.0)
    assert pl.at_opening(3.5) == 3.5 and pl.at_opening(two) is two
    assert pl.at_opening((1, 2)) == (1, 2)


def test_a_shader_reads_a_tracker_of_the_opening_that_the_author_never_adds():
    s, e = effect(radius=pl.at_opening(X.sin(X.time())))
    s.wait(1)
    w = Held(s)
    (one,) = w.held()
    assert one in w.read()


def test_a_point_has_a_tracker_for_each_of_its_numbers_that_changes():
    x, y, z = pl.at_opening((X.time(), 2.0, X.time() * 2))
    assert y == 2.0 and x.owner.node is not z.owner.node


def test_one_held_value_is_taken_of_another_and_of_what_the_timeline_says():
    s, x = pl.Scene(fps=10), pl.ValueTracker(0)
    e = smear()
    s.camera.add_effects(e)
    dot = pl.Dot()
    s.add(dot)
    e.set(radius=pl.at_opening(pl.at_opening(x.value) + X.ago(X.sin(X.time()), .2) + X.time(since=.5)))
    s.play(dot.animate.shift(pl.UP), x.animate.set_value(1))
    w = Held(s)
    assert len(w.held()) == 2 and set(w.held()) <= w.read()


def test_what_is_so_or_not_is_held_too():
    before = pl.at_opening(X.time() < 1)
    assert before.type == X.Type.Bool
    s, e = effect(radius=X.where(before, .1, .2))
    s.wait(1)
    assert len(Held(s).held()) == 1


def test_a_value_of_a_formulas_place_is_refused_where_it_is_written():
    with pytest.raises(ValueError, match="at_opening.*parameter"):
        X.trace(lambda u: (pl.at_opening(u * X.time()),), 1)


@pytest.mark.parametrize("of", ["handle", "node"])
def test_of_a_thing_it_is_taken_in_that_things_time(of):
    s = pl.Scene(fps=10)
    late = pl.Square()
    s.add(late)
    late.node.own_time = lambda t: t - .2
    radius = pl.at_opening(X.time(), of=late if of == "handle" else late.node)
    e = smear(radius=radius)
    s.camera.add_effects(e)
    late.add(pl.Circle())  # which keeps it
    s.wait(1)
    assert radius.owner.node.parent is late.node
    w = Held(s)
    (one,) = w.held()
    at = w.nodes[one].Parent()
    while at and w.nodes[at].OwnTime() is None:
        at = w.nodes[at].Parent()
    assert at, "it stands under the group, whose time is its own"


def test_what_would_go_on_changing_unheld_is_refused():
    with pytest.raises(TypeError, match="value"):
        pl.at_opening(pl.ValueTracker(1))


def test_of_takes_a_thing_that_has_a_node():
    with pytest.raises(TypeError, match="of="):
        pl.at_opening(X.time(), of=3)
    with pytest.raises(ValueError, match="node of its own"):
        pl.at_opening(X.time(), of=pl.VGroup(pl.Square()))


# -- the sea's foam: which moment is drawn of what folded is chosen as the shutter opens --------------------------------------
def sea_scene(*more):
    s = pl.Scene(fps=10)
    sea = pl.Sea(wind=6, size=(40, 40))
    s.add(sea, *more)
    s.wait(1)
    return s, sea


def reads_of(e) -> tuple[list, bool]:
    """The trackers an expression reads, and whether it takes the time itself too."""
    leaves = list(X.leaves(e))
    return [n.owner.node for n in leaves if n.op == X.Op.Read], any(n.op == X.Op.Time for n in leaves)


def test_the_sea_holds_which_moment_and_not_the_time_since(monkeypatch):
    s, sea = sea_scene()
    seen = []
    from palladion.water import sea as module

    made = module.ShaderMaterial
    monkeypatch.setattr(module, "ShaderMaterial", lambda *a, **kw: seen.append(kw["values"]["clock"]) or made(*a, **kw))
    s.to_wire()
    (since, every), = seen
    reads, live = reads_of(since)
    held, = {id(n): n for n in reads}.values()
    assert live and held.at_opening
    assert held.base("value")[0].op == X.Op.Floor


def test_the_sea_is_handed_over_twice_alike_and_leaves_nothing_behind():
    s, sea = sea_scene()
    before = list(sea.node.children)
    first = s.to_wire()
    assert list(sea.node.children) == before
    assert s.to_wire() == first
    assert Held(s).held()


def test_each_sea_has_a_moment_of_its_own_and_a_copy_is_not_made_again():
    other = pl.Sea(wind=8, size=(40, 40), at=(100, 0))
    s, sea = sea_scene(other)
    copy = sea.copy()
    assert len(Held(s).held()) == 2 and len(Held(s).held()) == 2
    assert not copy.node.children and not other.node.children


def test_a_late_sea_counts_its_moments_in_its_own_time():
    s, sea = sea_scene()
    sea.node.own_time = lambda t: t - .2
    w = Held(s)
    (one,) = w.held()
    assert w.nodes[w.nodes[one].Parent()].OwnTime() is not None
