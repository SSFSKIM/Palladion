"""A group given to a layout is one item (C3 AD11).

What the layout keeps is told from the group itself: the places its members had to one another
before it was given, read outside any layout. Where the film is asked, the engine evaluates the
built package, which knows nothing of how the SDK reads a layout.
"""

import math
import random
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.item_checks import GroupItemWarning
from palladion.layout.tests.test_item_animations import centre, drawn, films, same_picture  # noqa: F401
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.timeline.owners import OwnerRefused

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


# -- any group in any layout -----------------------------------------------------------------------

class Cast:
    """Random groups, each a list of its leaves' keys beside it."""

    def __init__(self, seed: int, *, shapes=False):
        self.rng, self.n, self.shapes = random.Random(seed), 0, shapes

    def leaf(self):
        r, self.n = self.rng, self.n + 1
        key, size = f"k{self.n}", r.uniform(.2, 1.2)
        made = [lambda: P.Square(size, key=key), lambda: P.Rectangle(width=size, height=.3, key=key),
                lambda: P.Polygon((0, 0, 0), (size, .1, 0), (.2, .7, 0), key=key), lambda: P.Dot(radius=size / 4, key=key),
                lambda: P.VectorizedPoint((size, -size, 0), key=key)]
        if not self.shapes:
            made += [lambda: P.Text(r.choice(["a", "two words", "Mg"]), font_size=r.choice([24, 40]), key=key),
                     lambda: P.MathTex(r"\frac{a}{b}", font_size=36, key=key)]
        return r.choice(made)()

    def group(self, depth=0):
        r = self.rng
        inside = [self.group(depth + 1) if depth < 2 and r.random() < .25 else self.leaf() for _ in range(r.randint(1, 4))]
        g = (r.choice([P.VGroup, P.Group]) if all(m._VECTOR for m in inside) else P.Group)(*inside)
        way = r.random()
        if way < .5:
            g.arrange(r.choice([P.RIGHT, P.DOWN, P.UP]), buff=r.uniform(0, .4), aligned_edge=r.choice([P.ORIGIN, P.UL]))
        else:
            for m in inside:
                m.shift((r.uniform(-1, 1), r.uniform(-1, 1), 0))
        if r.random() < .5:
            g.scale(r.uniform(.5, 1.5)).shift((r.uniform(-5, 5), r.uniform(-3, 3), 0))
        if r.random() < .3:
            g.rotate(r.uniform(-1, 1) if self.shapes else P.PI / 2)
        return g

    def layout(self, depth=0):
        """`(layout, its groups with how large each is drawn)`."""
        r = self.rng
        items, groups = [], []
        for _ in range(r.randint(1, 4)):
            if depth == 0 and r.random() < .25:
                inner, held = self.layout(1)
                items.append(inner)
                groups += held
            elif r.random() < .75:
                items.append(self.group())
                groups.append(items[-1])
            else:
                items.append(self.leaf())
        align = r.choice(["start", "center", "end"])
        if r.random() < .6:
            box = P.Flex(*items, direction=r.choice(["row", "column"]), gap=r.uniform(0, .6), align=align,
                         padding=r.choice([0, .2]))
        else:
            box = P.Grid(*items, columns=r.randint(1, 3), column_gap=.3, row_gap=r.uniform(0, .5), align=align)
        return box, groups


def leaves(h):
    return [m for m in h.get_family() if m.node is not None and m.key is not None]


def places(leaves_) -> np.ndarray:
    """Where each stands from the first, and how wide each is (a point reads as .01 at any scale)."""
    at = np.array([centre(m) for m in leaves_])
    return np.column_stack([at[:, :2] - at[0, :2], [0 if isinstance(m, P.VectorizedPoint) else float(m.width) for m in leaves_]])


@pytest.mark.parametrize("seed", range(40))
def test_the_members_keep_their_places_to_one_another(seed) -> None:
    cast = Cast(seed)
    # The groups as their author left them, read before any layout has them.
    before: dict = {}
    given = P.Flex.__init__, P.Grid.__init__

    def reading(init):
        def made(self, *items, **more):
            before.update((id(g), places(leaves(g))) for g in items if g.node is None)
            init(self, *items, **more)
        return made

    with pytest.MonkeyPatch.context() as patch:
        patch.setattr(P.Flex, "__init__", reading(given[0]))
        patch.setattr(P.Grid, "__init__", reading(given[1]))
        box, groups = cast.layout()
    k = cast.rng.choice([1, 1, .6, 1.7])
    box.scale(k).shift((cast.rng.uniform(-2, 2), 1, 0))
    for g in groups:
        np.testing.assert_allclose(places(leaves(g)), before[id(g)] * k, atol=2e-6)


def boxes(ev, keys, frame=0) -> tuple:
    drawn = np.vstack([ev.points(key, frame) for key in keys])
    return drawn[:, :2].min(axis=0), drawn[:, :2].max(axis=0)


@pytest.mark.parametrize("seed", range(12))
def test_the_film_draws_each_group_whole_in_a_slot_as_large_as_it(seed, pld_ir, tmp_path) -> None:  # noqa: F811
    cast = Cast(seed, shapes=True)
    groups = [cast.group() for _ in range(3)]
    keys = [[m.key for m in leaves(g)] for g in groups]
    offsets = [places(leaves(g)) for g in groups]
    row, gap = cast.rng.random() < .5, cast.rng.uniform(.1, .5)
    box = P.Flex(*groups, direction="row" if row else "column", gap=gap)
    s = P.Scene(fps=10)
    s.add(box)
    s.wait(.2)
    ev = _run(s, tmp_path, pld_ir)
    for ks, expected in zip(keys, offsets, strict=True):
        middles = np.array([np.mean(boxes(ev, [k]), axis=0) for k in ks])
        np.testing.assert_allclose(middles - middles[0], expected[:, :2], atol=1e-5)
    ends = [boxes(ev, ks) for ks in keys]
    for (low, high), (low2, high2) in zip(ends, ends[1:]):  # `gap` from the end of one to the start of the next
        assert (low2[0] - high[0] if row else low[1] - high2[1]) == pytest.approx(gap, abs=1e-5)


# -- what an author does with a group that is an item -------------------------------------------------

def lines(*more):
    return P.VGroup(P.Text("one", font_size=36), P.Text("two", font_size=36), *more).arrange(P.DOWN)


def test_the_star_gives_the_members_one_by_one() -> None:
    a, b, c = (P.Square(.5, key=k) for k in "abc")
    assert [n.key for n in P.Flex(*P.VGroup(a, b), c).node.children] == ["a", "b", "c"]
    g = P.VGroup(*(P.Square(.5) for _ in "ab"))
    row = P.Flex(g, P.Square(.5))
    assert row.submobjects[0] is row[0] is g and len(row) == 2 and g[0].node.parent.parent is row.node


def test_the_flows_methods_and_the_poses_count_a_group_once(pld_ir, tmp_path) -> None:  # noqa: F811
    a, b, c, d = (P.Square(.5, key=k) for k in "abcd")
    g = P.VGroup(a, b).arrange(P.DOWN, buff=.5)
    row = P.Flex(g, c, gap=.25)
    row.insert(1, d)
    row.reorder(c, g, d)
    assert row.submobjects == [c, g, d]
    row.sort(submob_func=lambda m: [g, d, c].index(m))
    assert row.submobjects == [g, d, c]
    s = P.Scene(fps=10)
    s.add(row)
    s.timeline = P.Sequential(row.animate(run_time=.5).reorder(d, c, g), row.animate(run_time=.5).layout(g, align="end"),
                              row.animate(run_time=.5).layout(gap=1), P.Wait(.1))
    ev = _run(s, tmp_path, pld_ir)
    for f in range(len(ev.frames)):
        assert np.mean(boxes(ev, "a", f), axis=0) - np.mean(boxes(ev, "b", f), axis=0) == pytest.approx([0, 1], abs=1e-6)
    order = [np.mean(boxes(ev, ks, len(ev.frames) - 1), axis=0)[0] for ks in ("d", "c", "ab")]
    assert np.diff(order) == pytest.approx([1.5, 1.5], abs=1e-6)


def test_a_group_joins_on_animate_and_leaves_as_one(pld_ir, tmp_path) -> None:  # noqa: F811
    a, b, c = (P.Square(.5, key=k) for k in "abc")
    g, row = P.VGroup(a, b).arrange(P.DOWN, buff=.5), P.Flex(c, gap=.25)
    s = P.Scene(fps=10)
    s.add(row)
    s.timeline = P.Sequential(P.Wait(.2), row.animate(run_time=.5).add(g), P.Wait(.2), row.animate(run_time=.5).remove(g),
                              P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)
    shown = [ev.node("a", f)["visible"] and ev.node("b", f)["visible"] for f in range(len(ev.frames))]
    assert shown == [7 <= f < 14 for f in range(len(ev.frames))]
    assert np.mean(boxes(ev, "a", 8), axis=0) - np.mean(boxes(ev, "b", 8), axis=0) == pytest.approx([0, 1], abs=1e-6)


@pytest.mark.parametrize("edit", [
    lambda row, a: row.add(a), lambda row, a: row.insert(0, a), lambda row, a: row.add_to_back(a),
    lambda row, a: row.remove(a), lambda row, a: row.layout(a, grow=1),
    lambda row, a: row.animate.layout(a, grow=1), lambda row, a: row.animate.remove(a), lambda row, a: row.animate.add(a)])
def test_a_member_named_as_an_item_is_told_which_item_holds_it(edit) -> None:
    g = P.VGroup(P.Square(key="a"), P.Square())
    row = P.Flex(g, P.Square())
    s = P.Scene(fps=10)
    s.add(row)
    with pytest.raises(ValueError, match=r"a' is a piece of VGroup of 2 \(test_group_items.py:\d+\), which Flex "
                                         "lays out as one item"):
        s.play(edit(row, g[0]))
        s.to_wire()
    assert row.submobjects[0] is g and len(row) == 2


def test_a_handle_has_one_place() -> None:
    a, b, c = P.Square(key="a"), P.Square(), P.Square()
    with pytest.raises(ValueError, match="'a' is a piece of VGroup of 2 .* and of VGroup of 2 .*one place"):
        P.Flex(P.VGroup(a, b), P.VGroup(a, c))
    with pytest.raises(ValueError, match="'a' is an item of Flex and a piece of VGroup of 2"):
        P.Flex(P.VGroup(a, b), a)
    row = P.Flex(g := P.VGroup(a, b), c)
    with pytest.raises(ValueError, match="is an item of Flex"):
        P.Flex(g)
    assert a.node.parent.parent is row.node
    with pytest.raises(ValueError, match=r"'a' is in VGroup, an item of Flex, which is not added with it: add the Flex"):
        P.Scene().add(g)
    with pytest.raises(ValueError, match="it is an item of a container, which places it"):
        P.Area(0, 0, 1, 1).place(g)


def test_a_layout_in_a_group_is_refused_with_what_to_write() -> None:
    inner, note = P.Flex(P.Square(), P.Square(), key="inner"), P.Text("note")
    with pytest.raises(TypeError, match=r"Group of 2 .* holds Flex 'inner'.*`P.Flex\(\*group, direction=\"column\"\)`"):
        P.Flex(P.Group(inner, note), P.Square())
    whole = P.Group(inner, note)
    P.Flex(P.Flex(*whole, direction="column"), P.Square())
    free = P.Group(P.Flex(P.Square(), P.Square()), P.Text("note"))
    row = P.Flex(P.Group(P.Square()), P.Square())
    with pytest.raises(TypeError, match="cannot hold a layout"):
        row[0].add(free[0])
    assert len(row[0]) == 1


def test_a_group_may_hold_what_is_one_object_and_an_empty_one_takes_no_room() -> None:
    table = P.Table([["a", "b"], ["c", "d"]])
    both = P.VGroup(table, P.BraceLabel(table, "w"))
    before = centre(both[1]) - centre(both[0])
    row = P.Flex(both, P.Square())
    np.testing.assert_allclose(centre(both[1]) - centre(both[0]), before, atol=1e-6)
    empty = P.VGroup()
    row = P.Flex(P.Square(1), empty, P.Square(1), gap=.5)
    assert centre(row[2])[0] - centre(row[0])[0] == pytest.approx(2)
    empty.add(P.Square(1), P.Square(1).shift(P.UP))
    assert centre(row[2])[0] - centre(row[0])[0] == pytest.approx(3)
    assert centre(empty[1])[1] - centre(empty[0])[1] == pytest.approx(1)


@pytest.mark.parametrize("holder", [
    lambda g: P.Flex(P.Square(), g, gap=.5), lambda g: P.Grid(P.Square(), g, columns=2, row_gap=.2),
    lambda g: P.Flex(P.Square(), P.Flex(g, P.Square(), direction="column"), gap=.2).scale(.5).shift(P.UP)])
def test_a_line_added_below_the_group_stays_below_it_and_one_removed_stays_where_it_was(holder) -> None:
    g = lines()
    holder(g)
    for make in (lambda: P.Text("three"), lambda: P.Square(.4), lambda: P.VGroup(P.Square(.3), P.Text("c")).arrange()):
        new = make().next_to(g, P.DOWN, buff=.2)
        below = centre(new) - centre(g[0])
        g.add(new)
        np.testing.assert_allclose(centre(new) - centre(g[0]), below, atol=1e-6)
    gone = g[1]
    at = centre(gone)
    g.remove(gone)
    np.testing.assert_allclose(centre(gone), at, atol=1e-6)


def test_a_group_of_an_open_layout_and_one_out_of_the_flow_grow_in_their_own_coordinates() -> None:
    with P.Flex(gap=.5) as row:
        g = P.VGroup(P.Square(1))
        row.add(g, P.Square(1))
        g.add(P.Square(1).shift(2 * P.RIGHT))
    assert centre(g[1])[0] - centre(g[0])[0] == pytest.approx(2)
    row.layout(g, in_flow=False)
    g.add(P.Square(1).shift(4 * P.RIGHT))
    row.layout(g, in_flow=True)
    assert centre(g[2])[0] - centre(g[0])[0] == pytest.approx(4)


def four():
    return P.VGroup(P.Text("one"), P.Square(.7), P.MathTex("x^2"), P.VGroup(P.Dot(), P.Text("d"), P.Square()))


@pytest.mark.parametrize("arrange", [
    lambda g: g.arrange(P.DOWN, buff=.3), lambda g: g.arrange_in_grid(2, 2, buff=.2), lambda g: g.arrange(P.UP, center=False)])
def test_a_group_is_arranged_in_the_layout_as_before_it(arrange) -> None:
    free, held = four(), four()
    row = P.Flex(P.Square(2), held, gap=.5)
    arrange(free)
    arrange(held)
    np.testing.assert_allclose([centre(m) - centre(held[0]) for m in held], [centre(m) - centre(free[0]) for m in free],
                               atol=1e-6)
    assert abs(float(held.get_left()[0]) - (centre(row[0])[0] + 1.5)) < .1  # and stands in its slot


@pytest.mark.parametrize("edit", [lambda m: m.scale(1.7), lambda m: m.stretch(2, 0), lambda m: m.scale(.5, about_edge=P.UL),
                                  lambda m: m.rotate(P.PI / 2), lambda m: P.VGroup(m, m[0]).scale(.8)])
def test_a_group_sized_or_turned_in_a_layout_keeps_its_shape(edit) -> None:
    def made():
        return P.VGroup(P.Square(.7), P.Text("one"), P.Polygon((0, 0, 0), (1, 0, 0), (0, 1, 0)))

    free, held = made().arrange(P.DOWN), made().arrange(P.DOWN)
    P.Flex(P.Square(2), held, direction="column", align="center", gap=.5).shift(P.UP)
    edit(free)
    edit(held)
    np.testing.assert_allclose(places(held), places(free), atol=2e-6)


class Edits:
    """The same random edits of a group, whatever holds it."""

    def __init__(self, seed: int):
        self.seed = seed

    def each(self, g):
        r = random.Random(self.seed)
        side = lambda: r.choice([P.UP, P.DOWN, P.LEFT, P.RIGHT])  # noqa: E731

        def new():
            size = r.uniform(.3, 1)
            return r.choice([lambda: P.Square(size), lambda: P.Text("ab", font_size=60 * size),
                             lambda: P.VGroup(P.Dot(), P.Square(size)).arrange(P.RIGHT)])()

        def one():
            return g[r.randrange(len(g))]

        edits = [
            lambda: g.add(new().next_to(g, side())), lambda: g.add(new().next_to(one(), side(), buff=.1)),
            lambda: g.add(a := new().next_to(g, side()), new().next_to(a, side())),
            lambda: g.add_to_back(new().align_to(one(), P.UL)), lambda: g.remove(one()) if len(g) > 2 else None,
            lambda: g.scale(r.uniform(.7, 1.3)), lambda: g.scale(.9, about_edge=side()), lambda: g.rotate(P.PI / 2),
            lambda: one().shift((r.uniform(-.5, .5), r.uniform(-.5, .5), 0)), lambda: one().scale(r.uniform(.7, 1.3)),
            lambda: g[0].next_to(g[-1], side()), lambda: g[-1].match_y(g[0]), lambda: g.arrange(side(), buff=r.uniform(0, .5)),
            lambda: g.arrange_in_grid(cols=2, buff=r.uniform(0, .5)), lambda: g.shift((r.uniform(-1, 1), 1, 0)),
            lambda: g.insert(1, new().next_to(g[0], side())), lambda: g.sort(lambda p: np.round(p[0], 3)), lambda: g.invert(),
            lambda: g.__setitem__(0, new().move_to(g[0])), lambda: g.move_to((1, 1, 0)),
        ]
        for _ in range(8):
            k = r.randrange(len(edits))
            edits[k]()
            yield k


@pytest.mark.parametrize("seed", range(30))
def test_a_group_edited_in_a_layout_is_the_group_edited_outside_it(seed) -> None:
    def made():
        return P.VGroup(P.Square(.7), P.Text("one"), P.VGroup(P.Dot(), P.MathTex("x"))).arrange(P.DOWN)

    free, held = made(), made()
    holder = random.Random(seed).choice([
        lambda: P.Flex(P.Square(1), held, P.Text("b"), gap=.3), lambda: P.Grid(P.Text("a"), P.Square(), held, columns=2),
        lambda: P.Flex(P.Square(), P.Flex(held, P.Text("b"), direction="column"), align="center").shift((2, 1, 0))])
    holder()
    for done in zip(Edits(seed).each(free), Edits(seed).each(held), strict=True):
        a, b = ([m for m in g.get_family() if m.node is not None] for g in (free, held))
        np.testing.assert_allclose(places(b), places(a), atol=5e-6, err_msg=str(done))


def test_a_part_of_a_group_is_arranged_where_it_stands() -> None:
    held, alone = four().arrange(), four()[3].arrange(P.DOWN)
    P.Flex(P.Square(), held)
    at = centre(held[3]) - centre(held[0])
    held[3].arrange(P.DOWN)
    np.testing.assert_allclose(centre(held[3]) - centre(held[0]), at, atol=1e-6)
    np.testing.assert_allclose([centre(m) - centre(held[3]) for m in held[3]], [centre(m) - centre(alone) for m in alone],
                               atol=1e-6)


def test_a_group_is_arranged_anew_in_motion_and_stays_in_its_slot(pld_ir, tmp_path) -> None:  # noqa: F811
    a, b = P.Square(.5, key="a"), P.Square(1, key="b")
    g = P.VGroup(a, b).arrange(P.RIGHT, buff=.5)
    row = P.Flex(P.Square(3), g, gap=.5)
    at = centre(g)
    s = P.Scene(fps=10)
    s.add(row)
    s.play(g.animate.arrange(P.DOWN, buff=.25))
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir)
    (low, high), last = boxes(ev, "ab", len(ev.frames) - 1), len(ev.frames) - 1
    np.testing.assert_allclose((low + high) / 2, at[:2], atol=1e-5)
    assert (np.mean(boxes(ev, "a", last), axis=0) - np.mean(boxes(ev, "b", last), axis=0)) == pytest.approx([0, 1], abs=1e-5)


def test_a_group_of_items_moves_as_its_items_do() -> None:
    row = P.Flex(lines(), P.Square(), P.Table([["a", "b"]]), gap=.5)
    all_, at = P.VGroup(row[0], row[1], row[2], row[0][1]), [centre(m) for m in row]
    all_.shift((1, 2, 0))
    np.testing.assert_allclose([centre(m) for m in row], np.array(at) + (1, 2, 0), atol=1e-6)


# -- in an area ------------------------------------------------------------------------------------------

LONG = "a line of words far too long for the room there is"


def test_a_group_with_text_too_wide_says_what_breaks_it() -> None:
    area = P.Area(0, 0, 4, 4)
    grouped = area.place(P.Flex(P.VGroup(P.Text(LONG, font_size=40)), P.Text("b"), direction="column"))
    s = P.Scene()
    s.add(grouped)
    with pytest.raises(DiagnosticError, match=r"VGroup of 1 \(test_group_items.py:\d+\) in it, .* wide .*In a group a text "
                                              r"keeps its lines: `P.Flex\(\*group"):
        s.to_wire()
    s = P.Scene()
    s.add(P.Area(0, 0, 4, 4).place(P.VGroup(P.Text(LONG, font_size=40), P.Text("b")).arrange(P.DOWN)))
    with pytest.raises(DiagnosticError, match="In a group a text keeps its lines"):
        s.to_wire()
    s = P.Scene()
    s.add(P.Area(0, 0, 4, 4).place(P.Flex(P.Text(LONG, font_size=40), P.Text("b"), direction="column")))
    s.to_wire()
    s = P.Scene()  # nothing to break
    s.add(P.Area(0, 0, 4, 4).place(P.Flex(P.VGroup(P.Square(6), P.Square()))))
    with pytest.raises(DiagnosticError) as said:
        s.to_wire()
    assert "keeps its lines" not in str(said.value)


@pytest.mark.parametrize("show", [lambda s, ms: [s.play(P.Write(m)) for m in ms], lambda s, ms: s.play(P.FadeIn(*ms)),
                                  lambda s, ms: s.add(*ms)], ids=["one by one", "at once", "added"])
def test_the_members_of_a_placed_group_are_placed_and_fitted_when_they_are_shown_without_it(show) -> None:
    said = [P.Text("words", font_size=40), P.Text("a few more words", font_size=40)]
    said[1].scale_to_fit_width(4.4)
    with pytest.warns(UserWarning, match="In a group a text keeps its lines"):
        P.Area(1, 1, 5, 3).place(P.VGroup(*said).arrange(P.DOWN))  # the group itself is not kept
    for m in said:
        assert float(m.get_left()[0]) > .99 and float(m.get_right()[0]) < 5.01 and float(m.get_top()[1]) < 3.01
    s = P.Scene()
    show(s, said)
    s.to_wire()
    long = [P.Text("words"), P.Text(LONG)]
    P.Area(1, 1, 5, 3).place(P.VGroup(*long).arrange(P.DOWN))
    s = P.Scene()
    show(s, long)
    with pytest.raises(DiagnosticError, match="AREA_MISFIT"):
        s.to_wire()


def test_type_made_smaller_for_an_area_takes_the_group_with_it() -> None:
    def made():
        return P.VGroup(P.Text("a card"), P.VGroup(P.Square(.6), P.MathTex("x"))).arrange(P.DOWN, buff=.4)

    free, g = made(), made()
    stack = P.Flex(P.Text("Unbreakable", font_size=60), g, direction="column", gap=.3)
    area = P.Area(0, 0, float(stack.width) * .92, 5)
    with pytest.warns(UserWarning, match="is set at 0.9"):
        area.place(stack)
    for _ in range(2):
        k = float(g[1][0].width) / .6
        assert k == pytest.approx(area.type_scale)
        np.testing.assert_allclose(places(leaves_of(g)), places(leaves_of(free)) * k, atol=2e-6)
        area.place(stack)  # again: from the size its author gave it


def leaves_of(g):
    return [m for m in g.get_family() if m.node is not None and not isinstance(m, P.VGroup)][:3]


def test_a_background_and_a_frame_fit_a_group_in_a_layout() -> None:
    row = P.Flex(P.Square(2), g := lines(), gap=.5).shift(P.UP)
    frame = P.SurroundingRectangle(g, buff=.1)
    np.testing.assert_allclose(centre(frame), centre(g), atol=1e-6)
    before = centre(g[0]) - centre(g[1])
    g.add_background_rectangle()
    np.testing.assert_allclose(centre(g[1]) - centre(g[2]), before, atol=1e-6)
    np.testing.assert_allclose(centre(g[0])[:2], centre(P.VGroup(*g[1:]))[:2], atol=1e-6)
    assert len(row.node.children) == 2


def test_a_dict_of_named_parts_is_one_item() -> None:
    d = P.VDict({"a": P.Square(1), "b": P.Square(1).shift(2 * P.RIGHT)})
    row = P.Flex(P.Square(1), d, gap=.5)
    d["b"] = P.Square(1).next_to(d["a"], P.UP, buff=0)
    np.testing.assert_allclose(centre(d["b"]) - centre(d["a"]), P.UP, atol=1e-6)
    assert len(row.node.children) == 2 and centre(d["a"])[0] - centre(row[0])[0] == pytest.approx(1.5)


def test_a_group_with_a_layout_in_it_is_placed_whole() -> None:
    row = P.Flex(P.Text("left"), P.Text("right"), gap=.4)
    g = P.Group(row, P.Square(.5).next_to(row, P.DOWN))
    apart = centre(g[1]) - centre(g[0])
    P.Area(1, 1, 6, 3).place(g)
    np.testing.assert_allclose(centre(g[1]) - centre(g[0]), apart, atol=1e-5)
    assert float(g.get_left()[0]) == pytest.approx(1, abs=.1)


# -- a group that is probably not meant as one item, and what no layout can place ------------------------------

def handed(*mobs):
    s = P.Scene()
    s.add(*mobs)
    s.to_wire()


@pytest.mark.parametrize("make", [lambda g: P.Flex(g, gap=.3), lambda g: P.Grid(g, columns=2)])
def test_a_lone_group_never_arranged_is_warned_of(make) -> None:
    kind = type(make(P.VGroup(P.Square()))).__name__
    with pytest.warns(GroupItemWarning, match=rf"VGroup of 3 .*the one item of {kind}.*on one another.*`P.{kind}\(\*group\)`"):
        handed(make(P.VGroup(*(P.Text(t) for t in "abc"))))
    with warnings.catch_warnings():
        warnings.simplefilter("error", GroupItemWarning)
        handed(make(P.VGroup(*(P.Text(t) for t in "abc")).arrange()))  # one card, of a list that may hold more
        handed(make(P.VGroup(P.Square(), P.Text("a"))))
        handed(P.Flex(P.VGroup(P.Text("a"), P.Text("b")), P.Square()))


def test_a_group_wider_than_the_width_stated_is_warned_of() -> None:
    with pytest.warns(GroupItemWarning, match=r"VGroup of 1 .* wide in Flex 'card', which has 3.60 for it. In a group"):
        handed(P.Flex(P.VGroup(P.Text(LONG)), P.Text("b"), direction="column", width=4, padding=.2, key="card"))
    with warnings.catch_warnings():
        warnings.simplefilter("error", GroupItemWarning)
        handed(P.Flex(P.VGroup(P.Text("ab")), P.Text(LONG), direction="column", width=4))


FOLLOWING = {
    "a dot": lambda x: P.Dot((x.value, 1, 0), key="it"), "a line": lambda x: P.Line((0, 0, 0), (x.value, 1, 0), key="it"),
    "a text": lambda x: P.Text("t", key="it").move_to((x.value, 1, 0)),
    "a size": lambda x: P.Rectangle(width=x.value, height=1, key="it"),
}


@pytest.mark.parametrize("make", FOLLOWING.values(), ids=list(FOLLOWING))
def test_a_member_that_follows_a_value_is_refused_by_name(make) -> None:
    x = P.ValueTracker(1.5)
    with pytest.raises(DiagnosticError, match=r"LAYOUT_UNSUPPORTED: \w+ 'it' in VGroup of 2 .*which is one item of Flex.*"
                                              r"follows a value.*Leave it out of the layout"):
        handed(P.Flex(P.VGroup(P.Line(P.LEFT, P.RIGHT), make(x)), P.Square()))


def test_what_follows_a_value_beside_the_finished_layout_builds(films) -> None:  # noqa: F811
    x = P.ValueTracker(0)
    line = P.Line(P.LEFT, P.RIGHT)
    row = P.Flex(P.VGroup(line, P.Text("0").next_to(line, P.DOWN)), P.Square(), gap=.5)
    dot = P.Dot(P.interpolate(line.get_start(), line.get_end(), x.value))
    film = films(x.animate.set_value(1), row, dot)
    assert len(film.frames[0].items) == 4


def test_a_plots_curve_in_a_group_is_refused_with_the_page_named() -> None:
    ax = P.Axes(x_range=(0, 2), y_range=(0, 2), x_length=3, y_length=3)
    with pytest.raises(DiagnosticError, match=r"ParametricFunction in VGroup of 2 .*is a curve.*within=page.area"):
        handed(P.Flex(P.VGroup(ax, ax.plot(lambda t: t)), P.Text("note")))


# -- played -----------------------------------------------------------------------------------------------

def alike(make, act, films, **more):  # noqa: F811
    """The film of a layout holding the group, and of the same objects standing where it put them."""
    def stage():
        return P.Text("first", font_size=36), make(), P.Rectangle(width=1.5, height=.5)

    first, g, last = stage()
    box = P.Flex(first, g, last, direction="column", gap=.3).shift((-1.5, .3, 0))
    at = [centre(first), centre(g), centre(last)]
    free = [m.move_to(p) for m, p in zip(stage(), at, strict=True)]
    whole = P.VGroup(*free)
    same_picture(films(act(g, box), box), films(act(free[1], whole), whole), **more)


def target(m, tex="z"):
    return P.MathTex(tex, font_size=44).move_to(centre(m) + (.2, .1, 0))


PLAYED = {
    "a member replaced, then the group": lambda g, w: P.Sequential(
        P.ReplacementTransform(g[0], target(g[0])), g.animate.shift(P.RIGHT).scale(.7), P.FadeOut(g)),
    "a member replaced, then the whole": lambda g, w: P.Sequential(
        P.ReplacementTransform(g[1], target(g[1])), w.animate.shift(P.RIGHT).scale(.7), P.FadeOut(w)),
    "a member morphed, then the whole": lambda g, w: P.Sequential(
        P.Transform(g[1], target(g[1])), w.animate.scale(.7), P.Indicate(g)),
    "an equation rewritten": lambda g, w: P.Sequential(
        P.TransformMatchingTex(g[0], P.MathTex("a", "+", "c").move_to(centre(g[0]))), w.animate.shift(P.UP)),
    "a member moved and the group turned": lambda g, w: P.Sequential(
        g[1].animate.shift(.3 * P.RIGHT), P.Rotate(g, .5), g[0].animate.set_color(P.RED)),
    "members one after another": lambda g, w: P.LaggedStart(*[P.FadeIn(m, shift=.2 * P.UP) for m in g], lag_ratio=.5),
    "the group into another": lambda g, w: P.Transform(g, P.VGroup(P.Circle(.5), P.Square(.4)).move_to((3, 1, 0))),
    "a copy flies off": lambda g, w: P.TransformFromCopy(g[0], g[0].copy().shift(2 * P.RIGHT)),
}


@pytest.mark.parametrize("act", PLAYED.values(), ids=list(PLAYED))
def test_a_group_plays_in_a_layout_as_it_does_outside(act, films) -> None:  # noqa: F811
    alike(lambda: P.VGroup(P.MathTex("a", "+", "b"), P.Square(.5)).arrange(P.RIGHT, buff=.4), act, films)


def test_what_follows_a_group_follows_it_in_a_layout(films) -> None:  # noqa: F811
    def act(g, w):
        return P.Sequential(g[1].animate.scale(2), g.animate.shift(P.UP), P.FadeOut(w))

    def stage():
        return P.Text("first"), lines()

    box = P.Flex(*stage(), direction="column", gap=.3)
    free = P.VGroup(*[m.move_to(centre(x)) for m, x in zip(stage(), box, strict=True)])
    found = []
    for whole in (box, free):
        note = P.Dot()
        note.always.next_to(whole[1], P.RIGHT)
        found.append(films(act(whole[1], whole), whole, note))
    same_picture(*found)


def any_plays(seed: int, s, g, w) -> None:
    """A few plays of the group, of its members and of the whole."""
    r = random.Random(seed)
    for _ in range(r.randint(2, 4)):
        m = g[r.randrange(len(g))]
        t, v = r.choice([g, w, m]), (r.uniform(-1, 1), r.uniform(-1, 1), 0)
        k, a, time = r.uniform(.5, 1.6), r.uniform(-1, 1), r.choice([.25, .5, 0])
        r.choice([
            lambda: s.play(t.animate(run_time=time).shift(v)), lambda: s.play(t.animate(run_time=time).scale(k)),
            lambda: s.play(P.Rotate(t, a, run_time=.5)), lambda: s.play(P.Indicate(t, run_time=.5)),
            lambda: s.play(P.Transform(m, P.Circle(.3).move_to(m), run_time=.5)),
            lambda: s.play(t.animate(run_time=.5).set_color(P.RED), P.FadeIn(P.Dot().next_to(m, P.RIGHT))),
            lambda: s.play(t.animate(run_time=.5).scale(k, about_edge=P.UL).shift(v)),
            lambda: s.play(m.animate(run_time=.5).next_to(w[2], P.UP)),
            lambda: (s.play(P.FadeOut(m, run_time=.25)), s.play(P.FadeIn(m, run_time=.25)))])()
    s.play(P.FadeOut(w, run_time=.5))


@pytest.mark.parametrize("seed", [*range(24), 105, 135, 150])  # (the last: letters that became nothing, then a turn of the whole)
def test_any_plays_of_a_group_are_the_same_in_a_layout_and_outside(seed, films) -> None:  # noqa: F811
    def stage():
        g = P.VGroup(P.Text("ab"), P.VGroup(P.Square(.5), P.MathTex("x")), P.Polygon((0, 0, 0), (.6, 0, 0), (0, .5, 0)))
        return P.Square(.6), g.arrange(P.RIGHT if seed % 2 else P.DOWN), P.Text("last", font_size=30)

    box = P.Flex(*stage(), direction="column", gap=.2, align="center").shift((-1, .3, 0))
    free = P.VGroup(*[x.move_to(centre(m)) for x, m in zip(stage(), box, strict=True)])
    found = []
    for whole in (box, free):
        s = P.Scene(fps=8)
        s.add(whole)
        try:
            any_plays(seed, s, whole[1], whole)
            found.append(films.of(s))
        except (NotImplementedError, DiagnosticError) as e:  # a read of a text left turned: refused in both
            found.append(str(e).split(":")[0].split(" at ")[0] if isinstance(e, NotImplementedError) else e.code)
            assert found[-1] != "PLAY_READ_UNKNOWN" or any(why in str(e) for why in (
                "is turned, not by a quarter turn", "holds an object an earlier play left unknown")), e
    if isinstance(found[0], str) or isinstance(found[1], str):
        assert found[0] == found[1]
    else:
        same_picture(*found)


@pytest.mark.parametrize("again", [False, True], ids=["once", "changed again"])
@pytest.mark.parametrize("label", [lambda: P.MathTex("x"), lambda: P.Text("ab")], ids=["tex", "text"])
def test_letters_that_became_nothing_are_no_part_of_their_groups_middle(label, again, films) -> None:  # noqa: F811
    def middle(k):
        p = drawn(film, k)
        return (p[:, :2].min(axis=0) + p[:, 2:4].max(axis=0)) / 2

    whole = P.VGroup(P.Square(1.), P.VGroup(P.Square(.5), label())).arrange(P.DOWN).shift((-3, 1, 0))
    s = P.Scene(fps=8)
    s.add(whole)
    s.play(P.Transform(whole[1], P.Circle(.3).move_to(whole[1])))
    if again:  # the letters are taken up again, and gone once more
        s.play(P.Transform(whole[1], P.VGroup(P.Square(.4), P.Text("cde")).arrange(P.RIGHT).move_to((-3, 0, 0))))
        s.play(whole.animate.scale(.5))
        s.play(P.Transform(whole[1], P.Circle(.2).move_to((-2, 0, 0))))
    s.wait(.25)
    s.play(whole.animate.scale(.5))
    s.wait(.25)
    film = films.of(s)
    at = len(film.frames) - 11  # the last frame before the whole is sized
    np.testing.assert_allclose(middle(at + 10), middle(at), atol=1e-4)


@pytest.mark.parametrize("morph", [P.Transform, P.ReplacementTransform])
def test_a_pose_after_a_members_morph_says_what_to_write(morph) -> None:
    row = P.Flex(P.Square(), g := P.VGroup(P.Square(.5), P.Dot()).arrange(P.DOWN), gap=.2)
    s = P.Scene(fps=8)
    s.add(row)
    s.timeline = P.Sequential(morph(g[0], P.Circle(.4).move_to(centre(g[0]))), row.animate.layout(gap=1))
    with pytest.raises((NotImplementedError, OwnerRefused), match=r"`item.animate.shift\(...\)`"):
        s.to_wire()


@pytest.mark.parametrize("play", [
    lambda s, g, w: s.play(P.ReplacementTransform(g[0], target(g[0]))),
    lambda s, g, w: s.play(g[1].animate.scale(1.5)), lambda s, g, w: s.play(g.animate.shift(P.UP)),
    lambda s, g, w: (s.play(w.animate.scale(.5)), s.play(P.Rotate(g[1], math.pi / 2)))])
def test_a_read_after_a_play_finds_the_group_where_it_is_drawn(play, films) -> None:  # noqa: F811
    found = []

    def stage():
        return P.Square(.4), P.VGroup(P.MathTex("a+b", font_size=50), P.Square(.5)).arrange(P.RIGHT), P.Text("under")

    box = P.Flex(*stage(), direction="column", gap=.3).shift((-1.5, .3, 0))
    free = P.VGroup(*[x.move_to(centre(m)) for x, m in zip(stage(), box, strict=True)])
    for whole in (box, free):
        s = P.Scene(fps=8)
        s.add(whole)
        play(s, whole[1], whole)
        s.play(P.FadeIn(P.Dot().next_to(whole[1][1], P.RIGHT)), P.FadeIn(P.Dot().next_to(whole[2], P.RIGHT)))
        found.append(films.of(s))
    same_picture(*found)


# -- a place is not an offset from the slot ----------------------------------------------------------------

PUT = {
    "arranged": lambda a, b: P.VGroup(a, b).arrange(P.DOWN),
    "arranged, sized and moved": lambda a, b: P.VGroup(a, b).arrange(P.DOWN).move_to((3, 2, 0)),
    "in a grid": lambda a, b: P.VGroup(a, b).arrange_in_grid(2, 1),
    "beside the other": lambda a, b: b.next_to(a.move_to((2, 1, 0)), P.UP),
    "in a corner": lambda a, b: (a.to_corner(P.UR), b.to_edge(P.LEFT), b.set_y(2)),
    "in an area": lambda a, b: P.Area(1, 1, 5, 3).place(P.VGroup(a, b).arrange(P.DOWN)),
}


@pytest.mark.parametrize("put", PUT.values(), ids=list(PUT))
@pytest.mark.parametrize("make", [lambda: P.Text("ab"), lambda: P.MathTex("x^2"), lambda: P.Square(.7),
                                  lambda: P.Flex(P.Text("in"), P.Dot())], ids=["text", "equation", "path", "layout"])
def test_a_layout_takes_the_place_its_items_were_given_before_it(put, make) -> None:
    def row(change):
        a, b = make(), make()
        if isinstance(a, P.Flex):
            a, b = P.Group(a), P.Group(b)
            change = {PUT["arranged"]: lambda a, b: P.Group(a, b).arrange(P.DOWN)}.get(change, change)
        change(a, b)
        a, b = (m[0] if type(m) is P.Group else m for m in (a, b))
        return [centre(m) for m in P.Flex(a, b, gap=.5)]

    if isinstance(make(), P.Flex) and put not in (PUT["arranged"], PUT["beside the other"], PUT["in a corner"]):
        pytest.skip("a VGroup holds no layout")
    np.testing.assert_allclose(row(put), row(lambda a, b: None), atol=1e-6)


LETTERS = {"text": lambda: P.Text("ab"), "equation": lambda: P.MathTex("x^2"), "layout": lambda: P.Flex(P.Text("in"), P.Dot())}


@pytest.mark.parametrize("make", LETTERS.values(), ids=list(LETTERS))
@pytest.mark.parametrize("seed", range(25))
def test_an_item_stands_in_its_slot_but_for_what_its_author_shifted_it_since_it_was_put(seed, make) -> None:
    """Any history before, in and between layouts: `at` is where the item stands on its own, `by`
    its author's shifts since it was last put somewhere, `k` its size."""
    r = random.Random(seed)
    item, at, by, k = make(), np.zeros(3), np.zeros(3), 1.
    said = []

    def vector():
        return np.array([r.uniform(-3, 3), r.uniform(-2, 2), 0.])

    def shift():
        nonlocal at, by
        v = vector()
        item.shift(v)
        at, by = at + v, by + v

    def put():
        nonlocal at, by
        at, by = vector(), np.zeros(3)
        item.move_to(at)

    def size():
        nonlocal k
        f = r.uniform(.7, 1.3)
        item.scale(f)
        k *= f

    def size_about():
        nonlocal at, by, k
        f, about = r.uniform(.7, 1.3), vector()
        P.Group(item, P.Dot()).scale(f, about_point=about)
        at, by, k = about + f * (at - about), f * by, k * f

    def copied():
        nonlocal item
        item = item.copy()

    def through():
        """In a layout and out of it, or a copy of it there."""
        nonlocal item, at, by
        row = P.Flex(P.Square(.5), item).shift(vector())
        if r.random() < .5:
            v = vector()
            item.shift(v)
            at, by = at + v, by + v
        if r.random() < .3:
            row = row.copy()
            item = row[1]
        if r.random() < .5:
            row.remove(item)
        else:
            item = row[1].copy()
            at = centre(item)

    def beneath():
        """In a group that is an item, then taken out of it or copied from it."""
        nonlocal item, at, by
        if isinstance(item, P.Flex):
            return
        g = P.VGroup(P.Square(.5), item).arrange(P.DOWN)
        row = P.Flex(g, P.Square(1)).shift(vector())
        by = np.zeros(3)
        if r.random() < .5:
            g.remove(item)
        elif r.random() < .5:
            item = g[1].copy()
        else:
            row.remove(g)
        at = centre(item)

    for _ in range(7):
        act = r.choice([shift, put, size, size_about, copied, through, beneath])
        said.append(act.__name__)
        act()
        np.testing.assert_allclose(centre(item), at, atol=1e-6, err_msg=str(said))
    slot = P.Flex(make().scale(k), P.Square(1), gap=.3)[0]
    row = P.Flex(item, P.Square(1), gap=.3)
    np.testing.assert_allclose(centre(row[0]), centre(slot) + by, atol=1e-5, err_msg=str(said))


@pytest.mark.parametrize("make", [*LETTERS.values(), lambda: P.Square(.5), lambda: P.VGroup(P.Text("a"), P.Square(.5))],
                         ids=[*LETTERS, "path", "group"])
def test_an_item_out_of_the_flow_stands_where_it_was_put(make, films) -> None:  # noqa: F811
    def film(edit):
        s, item = P.Scene(fps=8), make().move_to((3, 2, 0))
        s.add(edit(item))
        s.play(P.Wait(.25))
        return films.of(s)

    def in_a_row(item):
        row = P.Flex(P.Square(1), P.Square(1), item)
        row.layout(item, in_flow=False)
        return row

    def there_and_back(item):
        row = in_a_row(item).layout(item, in_flow=True).layout(item, in_flow=False)
        return row

    alone = film(lambda item: P.Group(P.Flex(P.Square(1), P.Square(1)), item))
    same_picture(film(in_a_row), alone)
    same_picture(film(there_and_back), alone)


def test_an_item_a_pose_puts_in_the_flow_has_its_slot_from_the_start(films) -> None:  # noqa: F811
    def film(put):
        s, note = P.Scene(fps=8), P.Text("new")
        put(note)
        row = P.Flex(P.Square(1), P.Square(1), note)
        row.layout(note, in_flow=False)
        s.add(row)
        s.play(row.animate.layout(note, in_flow=True))
        return films.of(s)

    same_picture(film(lambda note: note.move_to((3, 2, 0))), film(lambda note: note))


@pytest.mark.parametrize("play", [lambda t: t.animate.move_to((-3, 2, 0)), lambda t: t.animate.set_opacity(.5)])
def test_a_copy_made_after_a_play_joins_in_its_slot(play) -> None:
    s, t = P.Scene(fps=8), P.Text("o").move_to((3, 0, 0))
    s.add(t)
    s.play(play(t))
    assert centre(P.Flex(t.copy(), P.Square(1))[0]) == pytest.approx(centre(P.Flex(P.Text("o"), P.Square(1))[0]), abs=1e-6)


def test_a_group_keeps_its_offset_when_it_leaves_the_layout() -> None:
    for make in (lambda: P.VGroup(P.Square(1), P.Text("a")), lambda: P.Square(1), lambda: P.Table([["a", "b"]])):
        item = make()
        at = centre(item)
        row = P.Flex(item, P.Square(1)).shift(P.RIGHT)
        item.shift((0, 2, 0))
        row.remove(item)
        assert centre(item) == pytest.approx(at + (0, 2, 0), abs=1e-6)
