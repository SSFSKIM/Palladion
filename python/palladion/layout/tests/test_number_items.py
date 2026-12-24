"""A number in a container takes the room of the digits it draws, not of its raw equation.

Manim's arrangement places a number's digits by their ink, `digit_buff_per_font_unit`
apart and centred on the number's origin, unlike an ordinary equation whose typeset
box starts at that origin. The digits here are read from the package the
daemon built, against the slots and the neighbours it built with them."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.wire import Package
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = needs_daemon


@pytest.fixture
def measured(tmp_path, runtime):  # noqa: F811
    from palladion.client import Client, Roots
    from palladion.mobject import using_measure_provider
    from palladion.runner.measure import DaemonMeasure

    with Client(roots=Roots.for_project(tmp_path)) as client, using_measure_provider(DaemonMeasure(client.connect)):
        yield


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


def inside(a, b, tol=1e-5):
    return np.all(a[:2] >= b[:2] - tol) and np.all(a[2:] <= b[2:] + tol)


def built_slot(ev, key):
    pkg = Package(ev.package.read_bytes())
    baked = pkg.pkg.Baked()
    for i in range(baked.LayoutLength()):
        b = baked.Layout(i)
        if pkg.keys[b.Node()] == key:
            return (b.Min().X(), b.Min().Y(), b.Max().X(), b.Max().Y(),
                    b.Origin().X(), b.Origin().Y(), b.Baseline())
    raise AssertionError(f"no slot for {key!r}")


@pytest.mark.parametrize("grid", [False, True], ids=["flex", "grid"])
@pytest.mark.parametrize("change", [False, True], ids=["made", "set_value"])
def test_a_slot_fits_the_digits_even_when_the_value_changes(grid, change, measured, tmp_path, pld_ir):  # noqa: F811
    cases = [(P.Integer, 1234, {}), (P.DecimalNumber, -3.25, {}), (P.DecimalNumber, 5.1, dict(include_sign=True)),
             (P.Integer, 1234, dict(digit_buff_per_font_unit=.02)), (P.Integer, 25, dict(unit=r"\%")),
             (P.Integer, 90, dict(unit=r"^\circ")), (P.DecimalNumber, 3.14, dict(show_ellipsis=True)),
             (P.DecimalNumber, 3.25, dict(unit=r"\text{ kg}", unit_buff_per_font_unit=.02))]
    numbers = [cls(7 if change else value, **kw) for cls, value, kw in cases]
    row = (P.Grid(*numbers, columns=len(numbers), column_gap=.1, align="start") if grid else P.Flex(*numbers, gap=.1))
    if change:
        row.base_slots()
        for n, (_, value, _) in zip(numbers, cases, strict=True):
            n.set_value(value)
    name(*numbers)
    slots = row.base_slots()
    said = [read(n) for n in numbers]
    ev = _run(scene_of(row), tmp_path, pld_ir)
    for (n, slot), expected in zip(slots, said, strict=True):
        drawn = ink(ev, n)
        assert built_slot(ev, n.node.key) == slot
        np.testing.assert_allclose(drawn, expected, atol=1e-5)
        np.testing.assert_allclose(drawn, slot[:4], atol=1e-5)


@pytest.mark.parametrize("edit", [lambda n: n.scale(1.5), lambda n: n.rotate(P.PI / 2),
                                  lambda n: n[-1].shift(P.RIGHT)], ids=["scale", "turn", "move digit"])
@pytest.mark.parametrize("joined", [False, True])
def test_base_edits_change_the_room(edit, joined, measured, tmp_path, pld_ir):  # noqa: F811
    n = P.Integer(1234, digit_buff_per_font_unit=.02)
    name(n)
    if not joined:
        edit(n)
    row = P.Flex(n, P.Square(key="square"), gap=.1)
    if joined:
        row.base_slots()
        edit(n)
    slot = row.base_slots()[0][1]
    expected = read(n)
    ev = _run(scene_of(row), tmp_path, pld_ir)
    assert built_slot(ev, n.node.key) == slot
    drawn = ink(ev, n)
    np.testing.assert_allclose(drawn, expected, atol=1e-5)
    # A transform about the number's centre can include an authored offset from the slot.
    offset = np.tile(n.node.base("translation")[:2], 2)
    np.testing.assert_allclose(drawn - offset, slot[:4], atol=1e-5)
    assert ev.points("square", 0)[:, 0].min() == pytest.approx(slot.x1 + .1, abs=1e-5)


def test_an_oblique_turn_maps_each_glyph_box_before_taking_the_union(measured, tmp_path, pld_ir):  # noqa: F811
    # base_slots reports layout boxes even where get_corner would need the
    # actual outline of a turned letter, not just its ink rectangle.
    n = P.DecimalNumber(-1.2, unit=r"^\circ")
    name(n)
    row = P.Flex(n, P.Square())
    n.rotate(.4)
    slot = row.base_slots()[0][1]
    ev = _run(scene_of(row), tmp_path, pld_ir)
    assert built_slot(ev, n.node.key) == slot
    assert slot.baseline == slot.y0
    offset = np.tile(n.node.base("translation")[:2], 2)
    np.testing.assert_allclose(ink(ev, n) - offset, slot[:4], atol=1e-5)


@pytest.mark.parametrize("make", [lambda: P.DecimalMatrix([[1.5, 2.25], [3, 4]]),
                                  lambda: P.IntegerMatrix([[1, 200], [3, 4]]),
                                  lambda: P.DecimalTable([[100, 123], [101, 122]]),
                                  lambda: P.VGroup(P.Integer(1234), P.DecimalNumber(1.5))],
                         ids=["decimal matrix", "integer matrix", "decimal table", "numbers"])
def test_numbers_beneath_a_group(make, measured, tmp_path, pld_ir):  # noqa: F811
    group = make()
    cells = list(group.get_entries() if hasattr(group, "get_entries") else group)
    name(*cells)
    row = P.Flex(group, P.Square(key="square"), gap=.1)
    slots = row.base_slots()
    said = [read(n) for n in cells]
    ev = _run(scene_of(row), tmp_path, pld_ir)
    for i, (n, expected) in enumerate(zip(cells, said, strict=True)):
        drawn = ink(ev, n)
        np.testing.assert_allclose(drawn, expected, atol=1e-5)
        slot = slots[0 if len(slots) == 2 else i][1]
        assert inside(drawn, np.array(slot[:4])), (drawn, slot)
    assert ev.points("square", 0)[:, 0].min() == pytest.approx(slots[-2][1].x1 + .1, abs=1e-5)


def test_the_digits_baseline_is_not_the_numbers_origin(measured, tmp_path, pld_ir):  # noqa: F811
    n = P.Integer(11)
    name(n)
    row = P.Flex(n, P.Text("figures"), P.MathTex("x"), align="baseline")
    number, words, formula = [s for _, s in row.base_slots()]
    ev = _run(scene_of(row), tmp_path, pld_ir)
    assert built_slot(ev, n.node.key) == number
    for g in n.declare_glyphs():
        y = float.fromhex(ev.node(g.node.key, 0)["world"][13]) - g.item.origin[1] * n.node.style.font_size
        np.testing.assert_allclose([number.baseline, words.baseline, formula.baseline], y, atol=1e-5)


def test_a_nested_row_remeasures_the_same_source_after_spacing_changes(measured, tmp_path, pld_ir):  # noqa: F811
    n = P.Integer(1234)
    row = P.Flex(n, key="row").scale(1.5)
    grid = P.Grid(row, P.Square(key="b"), columns=2, column_gap=.1)
    before = grid.width
    n.digit_buff_per_font_unit = .02
    n.set_value(1234)
    assert grid.width > before + 3
    name(n)
    slot = row.base_slots()[0][1]
    expected = read(n)
    ev = _run(scene_of(grid), tmp_path, pld_ir)
    assert built_slot(ev, n.node.key) == slot
    drawn = ink(ev, n)
    np.testing.assert_allclose(drawn, expected, atol=1e-5)
    assert drawn[2] + .1 == pytest.approx(ev.points("b", 0)[:, 0].min(), abs=1e-5)


def test_a_digit_animated_over_the_static_layout(measured, tmp_path, pld_ir):  # noqa: F811
    n = P.Integer(1234)
    name(n)
    row = P.Flex(n, P.Square())
    slot = row.base_slots()[0][1]
    s = scene_of(row)
    s.timeline = P.Sequential(n[0].animate(run_time=.2).shift(P.UP), P.Wait(1 / 30))
    ev = _run(s, tmp_path, pld_ir)
    assert built_slot(ev, n.node.key) == slot
    np.testing.assert_allclose(ink(ev, n), slot[:4], atol=1e-5)
    assert ink(ev, n, 6)[3] > slot.y1 + .9


def test_a_pose_puts_an_out_of_flow_number_in_its_slot(measured, tmp_path, pld_ir):  # noqa: F811
    n = P.Integer(1234, digit_buff_per_font_unit=.02)
    name(n)
    free = read(n)
    row = P.Flex(n, P.Square(key="b"), gap=.1)
    slot = row.base_slots()[0][1]
    row.layout(n, in_flow=False)
    assert len(row.base_slots()) == 1
    s = scene_of(row)
    np.testing.assert_allclose(ink(_run(s, tmp_path, pld_ir), n), free, atol=1e-5)
    s.timeline = P.Sequential(P.Wait(1 / 30), row.animate(run_time=.2).layout(n, in_flow=True), P.Wait(1 / 30))
    ev = _run(s, tmp_path, pld_ir)
    # A node that ever joins has a first box. Before that first pose it
    # already sits at that box (LayoutBox's before-first rule).
    np.testing.assert_allclose(ink(ev, n, 0), slot[:4], atol=1e-5)
    np.testing.assert_allclose(ink(ev, n, 7), slot[:4], atol=1e-5)


def test_a_variable_still_names_its_changing_value(measured):
    row = P.Flex(P.Variable(1, "x"), key="row")
    with pytest.raises(NotImplementedError, match="following.*Flex 'row'"):
        row.base_slots()
    with pytest.raises(NotImplementedError, match="following.*Flex 'row'"):
        scene_of(row).to_wire()


@pytest.mark.parametrize("kind", [P.DecimalNumber, P.Integer])
def test_a_variable_that_says_how_far_it_goes_keeps_the_room_of_its_widest_value(kind, measured, tmp_path,
                                                                                pld_ir):  # noqa: F811
    v = P.Variable(1, "x", var_type=kind, value_range=(0, 1000))
    name(v.value)
    s = P.Scene(fps=10)
    s.add(P.Flex(v, P.Square(key="after"), gap=.1))
    s.play(v.tracker.animate.set_value(1000))
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir)
    left = [ev.points("after", f)[:, 0].min() for f in (0, 5, 10)]
    np.testing.assert_allclose(left, left[0], atol=1e-6)

    def shown(f):  # the right edge of the digits drawn
        ends = []
        for g in v.value.declare_glyphs():
            at = ev.node(g.node.key, f)
            if at.get("visible", True) and g.item.ink is not None:
                ends.append(float.fromhex(at["world"][12]))
        return max(ends)

    assert shown(0) < shown(10) < left[0]


@pytest.mark.parametrize("make", [P.Text, P.MathTex])
def test_moving_a_letter_replaces_the_line_box_and_moving_it_back_restores_it(make, measured, tmp_path,
                                                                            pld_ir):  # noqa: F811
    text = make("HH", key="word")
    row = P.Flex(text, P.Square())
    original = row.base_slots()[0][1]
    glyphs = text.declare_glyphs()
    assert row.base_slots()[0][1] == original
    glyphs[-1].shift(P.RIGHT)
    moved = row.base_slots()[0][1]
    np.testing.assert_allclose(read(text), moved[:4], atol=1e-5)
    glyphs[-1].shift(P.LEFT)
    assert row.base_slots()[0][1] == original
    glyphs[-1].shift(P.RIGHT)
    ev = _run(scene_of(row), tmp_path, pld_ir)
    assert built_slot(ev, "word") == moved


def test_a_letter_placed_by_a_still_tracker_builds_as_if_the_value_were_written(measured, tmp_path, pld_ir):  # noqa: F811
    slots = []
    for i, tracked in enumerate((False, True)):
        text = P.Text("HH", key="word")
        t = P.ValueTracker(2.)
        text.declare_glyphs()[-1].shift([t.value if tracked else 2., 0, 0])
        s = scene_of(P.Flex(text, P.Square()))
        s.add(t)
        out = tmp_path / str(i)
        out.mkdir()
        slots.append(built_slot(_run(s, out, pld_ir), "word"))
    assert slots[0] == slots[1]
