"""A number in a container takes the room of the digits it draws, not of its raw equation.

Manim's arrangement places a number's digits by their ink, `digit_buff_per_font_unit`
apart and centred on the number's origin; the build lays an equation out from its
typeset box, which starts at that origin. The digits here are read from the package the
daemon built, against the slots and the neighbours it built with them."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = needs_daemon


@pytest.fixture
def measured(tmp_path, runtime):  # noqa: F811
    from palladion.client import Client, Roots
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure

    with Client(roots=Roots.for_project(tmp_path)) as client, using_measure_provider(DaemonMeasure(client.connect)):
        yield


def spaced(n, buff=.02):
    n.digit_buff_per_font_unit = buff
    return n.set_value(n.number)


def scene_of(*handles):
    s = P.Scene(fps=30)
    s.add(*handles)
    s.timeline = P.Wait(1 / 30)
    return s


def name(*numbers):
    """Names each glyph, so its evaluated node can be found."""
    for i, n in enumerate(numbers):
        n.node.key = f"number.{i}"
        for j, g in enumerate(n.declare_glyphs()):
            g.node.key = f"digit.{i}.{j}"


def ink(ev, n, f=0):
    """`[left, bottom, right, top]` of the number's evaluated glyphs, in the scene."""
    pts, em = [], n.node.style.font_size
    turn = np.array([float.fromhex(v) for v in ev.node(n.node.key, f)["world"]]).reshape(4, 4).T[:2, :2]
    for g in n.declare_glyphs():
        if g.item.ink is None:
            continue
        x0, y0, x1, y1 = (np.array(g.item.ink) - [*g.item.origin] * 2) * em
        origin = np.array([float.fromhex(v) for v in ev.node(g.node.key, f)["world"][12:14]])
        pts += [turn @ [x, y] + origin for x in (x0, x1) for y in (y0, y1)]
    return np.concatenate([np.min(pts, 0), np.max(pts, 0)])


def read(m):
    return np.concatenate([m.get_corner(P.DL)[:2], m.get_corner(P.UR)[:2]])


def inside(a, b, tol=1e-6):
    return np.all(a[:2] >= b[:2] - tol) and np.all(a[2:] <= b[2:] + tol)


NUMBERS = {
    "one digit": lambda: P.Integer(7),
    "grouped": lambda: P.Integer(1234),
    "narrow digits": lambda: P.Integer(1111),
    "wide digits": lambda: P.Integer(444444, group_with_commas=False),
    "signed decimal": lambda: P.DecimalNumber(-3.25),
    "plus": lambda: P.DecimalNumber(5.1, include_sign=True),
    "ellipsis": lambda: P.DecimalNumber(3.14, show_ellipsis=True),
    "percent": lambda: P.Integer(25, unit=r"\%"),
    "degrees": lambda: P.Integer(90, unit=r"^\circ"),
    "unit apart": lambda: P.DecimalNumber(3.25, unit=r"\text{ m}", unit_buff_per_font_unit=.02),
    "spaced at construction": lambda: P.Integer(1234, digit_buff_per_font_unit=.02),
    "spaced later": lambda: spaced(P.Integer(1234)),
    "overlapping": lambda: P.Integer(1234, digit_buff_per_font_unit=-.001),
    "scaled": lambda: spaced(P.Integer(1234)).scale(.6),
    "turned": lambda: spaced(P.Integer(1234)).rotate(P.PI / 2),
    "right edge kept": lambda: spaced(P.Integer(1234, edge_to_fix=P.RIGHT)),
}


@pytest.mark.parametrize("make", NUMBERS.values(), ids=NUMBERS)
def test_the_slot_holds_the_digits_and_the_neighbour_clears_them(make, measured, pld_ir, tmp_path):  # noqa: F811
    n, a, b = make(), P.Square(side_length=1, key="a"), P.Square(side_length=1, key="b")
    free = n.width
    name(n)
    row = P.Flex(a, n, b, gap=.1, key="row")
    said = read(n)
    slot = row.base_slots()[1][1]
    ev = _run(scene_of(row), tmp_path, pld_ir)
    drawn = ink(ev, n)
    np.testing.assert_allclose(drawn, said, atol=1e-5)  # the finished layout's read is the build's
    assert drawn[2] - drawn[0] == pytest.approx(free, abs=1e-5)
    assert inside(drawn, np.array(slot[:4]), 1e-5), (drawn, slot)
    assert ev.points("a", 0)[:, 0].max() + .1 <= drawn[0] + 1e-5
    assert drawn[2] + .1 <= ev.points("b", 0)[:, 0].min() + 1e-5
    # Reserved, not padded: no more air at either side than an equation's own side bearings.
    if n.node.base("angle") == 0:
        assert (slot.x1 - slot.x0) - (drawn[2] - drawn[0]) < .1


def test_changing_the_spacing_changes_the_room(measured, pld_ir, tmp_path):  # noqa: F811
    """The review's example: measured, spaced out, measured again."""
    n, sq = P.Integer(1234), P.Square(side_length=1, key="b")
    row = P.Flex(n, sq, gap=.1, key="row")
    before = row.width
    spaced(n)
    name(n)
    assert row.width > before + 3
    assert n.get_right()[0] + .1 <= sq.get_left()[0] + 1e-5
    ev = _run(scene_of(row), tmp_path, pld_ir)
    assert ink(ev, n)[2] + .1 <= ev.points("b", 0)[:, 0].min() + 1e-5


def test_a_shift_and_a_new_value_move_nothing_else(measured, pld_ir, tmp_path):  # noqa: F811
    """An item's shift is an offset from its slot, and a value set in the container is laid
    out in its new slot with that offset kept."""
    n, m = P.Integer(12), P.Integer(98765)
    for k in (n, m):
        P.Flex(k, P.Square(side_length=1), key=f"row{k.number}")
    n.shift(.5 * P.UP)
    n.set_value(98765)
    np.testing.assert_allclose(read(n), read(m) + [0, .5, 0, .5], atol=1e-6)


def test_out_of_the_container_a_number_is_centred_again(measured):
    n = spaced(P.Integer(1234)).move_to(P.ORIGIN).shift(P.RIGHT)
    free, source = read(n), n.node.source
    row = P.Flex(n, P.Square(side_length=1), key="row")
    row.width
    row.remove(n)
    np.testing.assert_allclose(read(n), free, atol=1e-9)
    assert n.node.source == source


def test_a_copy_stands_where_the_number_is_drawn(measured):
    n = spaced(P.Integer(1234))
    row = P.Flex(P.Square(side_length=1), n, key="row").shift(P.UP)
    out, whole = n.copy(), row.copy()
    np.testing.assert_allclose(read(out), read(n), atol=1e-9)
    np.testing.assert_allclose(read(whole[1]), read(n), atol=1e-9)
    import copy

    for pair in ([n, row], [row, n]):  # one deep copy that reaches the number and its row, in either order
        np.testing.assert_allclose(read(copy.deepcopy(pair)[pair.index(row)][1]), read(n), atol=1e-9)
    assert out.node.source == P.Integer(1234).node.source


def test_a_live_read_made_before_the_number_joined_follows_it_into_its_slot(measured, pld_ir, tmp_path):  # noqa: F811
    n = spaced(P.Integer(1234))
    dot = P.Dot(n.live.get_right(), key="dot")
    name(n)
    row = P.Flex(P.Square(side_length=1), n, key="row")
    ev = _run(scene_of(row, dot), tmp_path, pld_ir)
    assert ev.points("dot", 0).mean(0)[0] == pytest.approx(ink(ev, n)[2], abs=1e-4)


def test_numbers_in_a_grid_and_a_digit_that_moves(measured, pld_ir, tmp_path):  # noqa: F811
    numbers = [P.Integer(7), spaced(P.Integer(1234)), P.DecimalNumber(-12.5), P.MathTex("x")]
    name(*numbers[:3])
    grid = P.Grid(*numbers, columns=2, column_gap=.1, row_gap=.1, key="grid")
    s = scene_of(grid)
    s.timeline = P.Sequential(numbers[1][0].animate(run_time=.2).shift(P.UP), P.Wait(1 / 30))
    slots = [np.array(b[:4]) for _, b in grid.base_slots()]
    ev = _run(s, tmp_path, pld_ir)
    for n, slot in zip(numbers[:3], slots):
        assert inside(ink(ev, n), slot, 1e-5)
    first, last = (np.array([float.fromhex(v) for v in ev.node("digit.1.0", f)["world"][12:14]]) for f in (0, 6))
    np.testing.assert_allclose(last - first, [0, 1], atol=1e-6)


def test_a_number_a_pose_puts_into_the_flow(measured, pld_ir, tmp_path):  # noqa: F811
    n, sq = spaced(P.Integer(1234)), P.Square(side_length=1, key="b")
    name(n)
    row = P.Flex(sq, key="row")
    s = scene_of(row)
    s.timeline = P.Sequential(P.Wait(1 / 30), row.animate(run_time=.2).insert(0, n), P.Wait(1 / 30))
    ev = _run(s, tmp_path, pld_ir)
    assert ink(ev, n, 8)[2] <= ev.points("b", 8)[:, 0].min() + 1e-5


def test_a_number_out_of_the_flow_stays_where_the_author_put_it(measured, pld_ir, tmp_path):  # noqa: F811
    """No slot places it, so it takes no room: about its own origin, until a pose brings it in."""
    n, sq = P.Integer(1234), P.Square(side_length=1, key="b")
    name(n)
    free = read(n)
    row = P.Flex(n, sq, gap=.1, key="row")
    row.width  # laid out as an item first
    row.layout(n, in_flow=False)
    s = scene_of(row)
    np.testing.assert_allclose(ink(_run(s, tmp_path, pld_ir), n), free, atol=1e-5)
    s.timeline = P.Sequential(P.Wait(1 / 30), row.animate(run_time=.2).layout(n, in_flow=True), P.Wait(1 / 30))
    ev = _run(s, tmp_path, pld_ir)
    assert ink(ev, n, 8)[2] + .1 <= ev.points("b", 8)[:, 0].min() + 1e-5


def test_a_unit_that_leaves_the_line_is_refused_by_name(measured):
    """Manim's arrangement stands a unit on the digits' line, so one with a descender is
    lifted out of the equation's box: no reserved room is right, so it says so."""
    n = P.Integer(5, unit=r"\text{ kg}")
    row = P.Flex(n, P.Square(side_length=1), key="row")
    with pytest.raises(NotImplementedError, match=r"Integer showing 5.*unit.*Flex 'row'.*MathTex"):
        row.width
    with pytest.raises(NotImplementedError, match=r"unit.*Flex 'row'"):
        scene_of(row).to_wire()
    out = P.Integer(5, unit=r"\text{ kg}")
    row = P.Flex(out, P.Square(side_length=1), key="row")
    row.layout(out, in_flow=False)
    scene_of(row).to_wire()
    scene_of(P.Flex(P.Integer(5), P.MathTex(r"\text{kg}"), gap=.1)).to_wire()


# -- beneath a group item: a table, a matrix ------------------------------------------------
def test_a_table_whose_lines_hold_its_numbers_is_an_item(measured, pld_ir, tmp_path):  # noqa: F811
    t = P.IntegerTable([[1, 22], [333, 4]], include_outer_lines=True)
    cells = list(t.get_entries())
    name(*cells)
    sq = P.Square(side_length=1, key="b")
    row = P.Flex(t, sq, gap=.1, key="row")
    said = t.get_right()[0]
    assert sq.get_left()[0] == pytest.approx(said + .1, abs=1e-5)
    ev = _run(scene_of(row), tmp_path, pld_ir)
    for n in cells:
        np.testing.assert_allclose(ink(ev, n), read(n), atol=1e-5)
    assert ev.points("b", 0)[:, 0].min() == pytest.approx(said + .1, abs=1e-5)


def test_a_group_whose_box_a_number_would_misplace_is_refused(measured):
    """The build takes a number beneath a group for its equation's box, off to the right of
    the digits: refused wherever that box would show, read or not."""
    def wide():
        return P.IntegerMatrix([[12345678], [1]])

    row = P.Flex(wide(), P.Square(side_length=1), key="row")
    with pytest.raises(NotImplementedError, match=r"Integer showing 12345678.*beneath.*Flex 'row'.*next_to"):
        row.width
    with pytest.raises(NotImplementedError, match=r"beneath.*Flex 'row'"):
        scene_of(P.Flex(wide(), P.Square(side_length=1), key="row")).to_wire()
    small = P.Flex(P.IntegerMatrix([[1, 2], [3, 4]]), P.Square(side_length=1), key="row")
    small.width
    out = wide()
    row = P.Flex(out, P.Square(side_length=1), key="row")
    row.layout(out, in_flow=False)
    s = scene_of(row)
    s.to_wire()
    s.timeline = P.Sequential(row.animate.layout(out, in_flow=True))
    with pytest.raises(NotImplementedError, match=r"beneath.*Flex 'row'"):
        s.to_wire()
