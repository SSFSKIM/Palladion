"""`Scene.add` beside what the scene holds (`scene._Beside`): what it leaves is what the look at everything leaves, and it
costs what is added, not what is there."""

from __future__ import annotations

import gc
import random
import weakref

import pytest

from palladion.layout import Flex
from palladion.mobject import InWorld, Mobject, VGroup, VMobject, membership
from palladion.theme import ORIGIN, RIGHT, UP
from palladion.timeline import Scene
from palladion.timeline import scene as module


def tri(key: str) -> VMobject:
    return VMobject(key=key).set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN])


@pytest.fixture
def beside(monkeypatch) -> list:
    """Whether each `add` went beside what was there, as they come."""
    said, add = [], module._Beside.add
    monkeypatch.setattr(module._Beside, "add", lambda self, scene, mobjects: said.append(add(self, scene, mobjects)) or said[-1])
    return said


class Script:
    """A script of random edits of one scene and of what it holds, the same for the same seed."""

    def __init__(self, seed: int):
        self.r = random.Random(seed)
        self.s, self.made = Scene(), 0
        self.things: list = []
        self.things = [self.new() for _ in range(3)]

    def named(self, m, name: str):
        m.said_name = name
        return m

    def shape(self):
        self.made += 1
        return self.named(tri(f"t{self.made}"), f"t{self.made}")

    def new(self):
        self.made += 1
        name, kind = f"g{self.made}", self.r.random()
        some = [self.shape() for _ in range(self.r.randrange(3))]
        if kind < .5:
            return self.shape()
        if kind < .75:
            return self.named(VGroup(*some), name)
        if kind < .82:
            return self.named(VGroup(VGroup(*some), self.shape()), name)
        if kind < .9:
            return self.named(InWorld(*some, key=name), name)
        if kind < .95:
            return self.named(Flex(self.shape(), *some, key=name), name)
        nodes = [m.node for m in self.things if m.node is not None]
        return self.named(Mobject(self.r.choice(nodes)), name) if nodes else self.shape()  # a second handle on a node

    def step(self) -> None:
        r, s = self.r, self.s
        old, k = r.sample(self.things, min(len(self.things), r.randrange(1, 3))), r.random()
        if k < .6:
            fresh = [self.new() for _ in range(r.randrange(1, 3))]
            self.things += fresh
            s.add(*fresh, *fresh[:r.random() < .1])
        elif k < .7:
            s.add(*old)
        elif k < .75:
            s.add(*old, *old)
        elif k < .82:
            r.choice(old[0].get_family()).add(r.choice(self.things) if r.random() < .5 else self.shape())
        elif k < .85:
            old[0].remove(*old[0].submobjects[:1])
        elif k < .88:
            s.remove(*old)
        elif k < .9:
            s.bring_to_back(*old)
        elif k < .92:
            s.replace(old[0], self.shape())
        elif k < .94:
            s.root.add(tri(f"n{self.made}").node)
        elif k < .96 and s.root.children:
            s.root.children.pop(r.randrange(len(s.root.children))).parent = None
        elif k < .97:
            s.add_foreground_mobject(old[0])
        elif k < .98:
            s.remove_foreground_mobjects(*s.foreground_mobjects)
        else:
            s.clear()

    def state(self) -> list:
        s, name = self.s, lambda m: getattr(m, "said_name", type(m).__name__)
        return [[n.key for n in s.root.children], sorted(n.key for n in s.root.children if id(n) in s._placed),
                [n.parent is s.root for n in s.root.children], [name(m) for m in s._handles], [name(m) for m in s._foreground],
                [name(m) for m in s._manim.mobjects], [name(m) for m in s._manim.foreground], len(s._manim.members)]


def run(seed: int) -> list:
    script, said = Script(seed), []
    for _ in range(40):
        try:
            script.step()
            said.append("done")
        except Exception as e:
            said.append([type(e).__name__, str(e)])
        said.append(script.state())
    try:
        said.append(script.s.to_wire())
    except Exception as e:
        said.append([type(e).__name__, str(e)])
    return said


@pytest.mark.parametrize("seed", range(60))
def test_what_an_add_leaves_is_what_the_long_way_leaves(monkeypatch, beside, seed) -> None:
    quick = run(seed)
    monkeypatch.setattr(module._Beside, "of", staticmethod(lambda scene, reached: None))
    long = run(seed)
    for i, (a, b) in enumerate(zip(quick, long, strict=True)):
        assert a == b, i


def test_an_add_of_new_shapes_goes_beside_what_is_there(beside) -> None:
    s, group = Scene(), VGroup(tri("a"), tri("b"))
    for m in (tri("c"), group, tri("d"), InWorld(tri("e"), key="w"), tri("f")):
        s.add(m)
    s.add(tri("g"), VGroup(tri("h")))
    assert beside == [True] * 5
    assert [n.key for n in s.root.children] == ["c", "a", "b", "d", "w", "f", "g", "h"]


def after(change) -> list:
    """What the root holds after an `add`, a `change` of what the scene holds, and another `add`."""
    s, a, b = Scene(), tri("a"), tri("b")
    g = VGroup(a, b)
    s.add(tri("z"))
    s.add(g)
    change(s, g, a)
    s.add(tri("c"))
    return [n.key for n in s.root.children]


@pytest.mark.parametrize(("change", "want"), [
    (lambda s, g, a: g.add(tri("x")), ["z", "a", "b", "x", "c"]),
    (lambda s, g, a: a.add(tri("x")), ["z", "a", "x", "b", "c"]),
    (lambda s, g, a: g.remove(a), ["z", "b", "c"]),
    (lambda s, g, a: setattr(g, "submobjects", [a]), ["z", "a", "c"]),
    (lambda s, g, a: s.remove(a), ["z", "b", "c"]),
    (lambda s, g, a: s.add_foreground_mobject(a), ["z", "b", "c", "a"]),
    (lambda s, g, a: s.clear(), ["c"]),
], ids=["a member more", "a member's member", "a member less", "other members", "removed", "in the foreground", "cleared"])
def test_what_changed_since_the_last_add_is_looked_at(beside, change, want) -> None:
    assert after(change) == want and beside[0] is True


@pytest.mark.parametrize("before", [0, 5000])
def test_more_changes_than_are_kept_are_looked_at(before) -> None:
    def many(s, g, a):
        for i in range(5001):
            if i == before:
                g.add(tri("x"))
            VGroup(a)

    assert after(many) == ["z", "a", "b", "x", "c"]


def test_what_a_container_places_is_asked() -> None:
    """A container's members are computed: nothing tells of a change of them."""
    s, item = Scene(), tri("i")
    row = Flex(item, key="row")
    s.add(row)
    assert not membership.followed(row) and s._beside.asked and membership.followed(item)
    group = VGroup(tri("j"))
    row.add(group)
    s.add(tri("k"))
    assert [n.key for n in s.root.children] == ["row", "k"] and group[0].node.parent is not None


def test_members_that_are_computed_are_asked_for() -> None:
    class Shown(VGroup):
        more = ()

        def _placed_members(self):
            return [*self._submobjects, *self.more]

    s, shown = Scene(), Shown(tri("a"))
    s.add(shown)
    shown.more = (tri("b"),)
    s.add(tri("c"))
    assert [n.key for n in s.root.children] == ["a", "c"] and s._beside.known >= {id(shown.more[0])}


def test_a_node_changed_for_another_by_hand_is_noticed() -> None:
    s = Scene()
    for key in "ab":
        s.add(tri(key))
    s.root.children.pop().parent = None
    s.root.add(tri("n").node)
    s.add(tri("c"))
    assert [n.key for n in s.root.children] == ["n", "a", "b", "c"]


def test_a_node_put_on_the_root_by_hand_goes_on_it_once() -> None:
    s, a = Scene(), tri("a")
    s.root.add(a.node)
    s.add(tri("b"))
    s.add(a)
    s.add(Mobject(a.node))  # a second handle of it
    assert [n.key for n in s.root.children] == ["b", "a"]


def test_what_manim_still_lists_is_not_new(beside) -> None:
    """Manim dissolves an owner a member is taken from, so its lists hold what the owner has let go of since."""
    s, a, b = Scene(), tri("a"), tri("b")
    w = InWorld(a, b, key="w")
    s.add(w)
    s.remove(b)
    w.remove(a)
    s.add(tri("c"))
    s.add(a)
    assert [m.key for m in s._manim.mobjects] == ["c", "a"] and not any(beside)


def test_an_equation_of_an_external_tex_is_looked_at_by_every_add(beside) -> None:
    s, eq, glyph = Scene(), tri("e"), tri("g")
    eq._external_tex, glyph._equation = True, eq
    s.add(tri("a"))
    s.add(glyph)
    s.add(tri("b"))
    s.add(eq)
    s.add(tri("c"))
    assert beside == [False]  # the first; there was none to ask after it


def test_what_leaves_the_scene_is_not_held() -> None:
    s = Scene()
    s.add(row := Flex(tri("i"), key="row"))
    gone = weakref.ref(row)
    s.clear()
    del row
    gc.collect()
    assert gone() is None


def test_a_member_whose_owner_is_not_added_is_refused_as_ever(beside) -> None:
    s, item, other = Scene(), tri("i"), tri("o")
    row = Flex(item, key="row")
    s.add(other)
    for m in (item, VGroup(tri("x"), item)):
        with pytest.raises(ValueError, match="member of Flex 'row'"):
            s.add(m)
    assert [n.key for n in s.root.children] == ["o"] and s._handles == [other] and item.node.parent is row.node
    with pytest.raises(ValueError, match="on another scene"):
        Scene().add(tri("y")).add(other)
    assert beside == [False] * len(beside)


def test_an_add_costs_what_it_adds(monkeypatch, beside) -> None:
    asked, placed = [], Mobject._placed_members
    monkeypatch.setattr(Mobject, "_placed_members", lambda self: asked.append(self) or placed(self))
    monkeypatch.setattr(membership, "_FOLLOWED", {VMobject: True})  # the stand-in above is not `Mobject`'s
    cost = []
    s = Scene()
    for i in range(400):
        del asked[:]
        s.add(tri(f"t{i}"))
        cost.append(len(asked))
    assert all(beside) and len(set(cost[1:])) == 1
