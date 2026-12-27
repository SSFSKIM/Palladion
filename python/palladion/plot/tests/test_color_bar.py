"""The key of a color scale: which numbers stand on it, where each stands and how strong it is while the range moves, against
places worked out here from the range alone; and what every object goes through."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.plot.regions import at_base
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def point(p) -> np.ndarray:
    return np.array([float(at_base(v, "a test")) for v in p])


def refused(match: str):
    return pytest.raises(DiagnosticError, match=f"(?s)SCALE_INVALID.*{match}")


def at_rest(bar, ends) -> list:
    """(value, form) of the numbers that stand at a range, from the low end on; each is there whole."""
    out = []
    for m in bar._marks:
        at, much = bar._ways.at(np, *map(float, ends)).of(m)
        assert much < 1e-9 or much > 1 - 1e-9, (m.value, m.form, ends, much)
        if m.form is not None and much > .5:
            out.append((float(at), m.value, m.form))
    return [(v, f) for _, v, f in sorted(out)]


def values(bar, ends=None) -> list:
    return [v for v, _ in at_rest(bar, ends or bar.color_scale.base)]


@pytest.mark.parametrize("ends, want", [
    ((0, 40), [0, 10, 20, 30, 40]), ((0, 1), [0, .2, .4, .6, .8, 1]), ((-3, 3), [-2, 0, 2]), ((40, 0), [40, 30, 20, 10, 0]),
    ((3, 17), [5, 10, 15]), ((0, 12000), [0, 5000, 10000]), ((1.5, 1.75), [1.5, 1.55, 1.6, 1.65, 1.7, 1.75])])
def test_the_numbers_are_round_and_lie_evenly(ends, want) -> None:
    bar = P.ColorBar(P.ColorScale("viridis", ends))
    assert np.allclose(values(bar), want)
    assert len({f for _, f in at_rest(bar, ends)}) == 1  # with as many decimals, all of them
    assert len(bar.numbers) == len(bar.ticks) == len(want)


@pytest.mark.parametrize("ends, want", [
    ((1, 1000), [1, 10, 100, 1000]), ((1, 1e8), [1, 1e2, 1e4, 1e6, 1e8]), ((2, 50), [2, 5, 10, 20, 50]), ((.02, 5), [.02, .05, .1, .2, .5, 1, 2, 5]), ((.01, 1), [.01, .1, 1]),
    ((-100, -1), [-100, -10, -1]), ((30, 90), [30, 40, 50, 70]), ((110, 8025), [200, 500, 1000, 2000, 5000]), ((1, 1.9), [1, 1.2, 1.4, 1.6, 1.8]), ((1000, 1), [1000, 100, 10, 1])])
def test_a_scale_by_ratio_has_powers_of_ten_or_what_lies_between(ends, want) -> None:
    bar = P.ColorBar(P.ColorScale("viridis", ends, log=True))
    assert np.allclose(values(bar), want)
    assert len(bar.ticks) >= len(want)


def test_ranges_by_chance_have_between_two_and_seven_numbers_apart_from_each_other() -> None:
    rng = np.random.default_rng(8)
    for k in range(60):
        ratio = k % 2 == 1
        size = 10. ** rng.uniform(-4, 6)
        ends = [(size, size * 10. ** rng.uniform(.6, 9)) if ratio else tuple(size * (rng.uniform(-1, 1) + np.array([0, rng.choice([-1, 1]) * rng.uniform(.1, 2)]))) for _ in range(3)]
        up = k % 3 > 0
        bar = P.ColorBar(P.ColorScale("magma", ends[0], log=ratio), ranges=ends[1:], direction=P.UP if up else P.RIGHT, length=4 + k % 4)
        for e in ends:
            got = values(bar, e)
            low, high = e
            place = [math.log(v / low) / math.log(high / low) if ratio else (v - low) / (high - low) for v in got]
            assert 1 + up <= len(got) <= 9 and place == sorted(place) and -1e-6 < place[0] and place[-1] < 1 + 1e-6, (e, got)
            here = [m for v in got for m in bar._marks if m.value == v and m.form is not None and bar._ways.at(np, low, high).of(m)[1] > .5]
            assert len(here) == len(got)  # one form each
            sizes = [(m.number.height if up else m.number.width) for m in here]
            for (a, b), p, q in zip(zip(sizes, sizes[1:]), place, place[1:]):
                assert (q - p) * bar._length > (a + b) / 2 + .05, (e, got)


def test_it_follows_its_scale(tmp_path, pld_ir) -> None:  # noqa: F811
    scene = P.Scene(fps=20)
    heat = P.ColorScale("inferno", (0, 40))
    count = P.ColorScale("magma", (1, 1000), log=True)
    bars = [P.ColorBar(heat, unit="K"), P.ColorBar(count, "cases", direction=P.RIGHT, length=6)]
    scene.add(bars[0].to_edge(P.LEFT), bars[1])
    scene.play(heat.animate(rate_func=P.linear).set(range=(0, 1)), count.animate(rate_func=P.linear).set(range=(10, 1e6)), run_time=1)
    scene.play(bars[0].animate(rate_func=P.linear).shift(P.RIGHT).scale(.5), run_time=.5)
    heat.range = (-10, 10)
    scene.wait(.5)
    for i, bar in enumerate(bars):
        for k, m in enumerate(bar._marks):
            for part, what in ((m.tick, "tick"), (m.number, "number")):
                if part is not None:
                    part.node.key = f"{what}{i}.{k}"
        bar.strip.node.key = f"strip{i}"
    ev = _run(scene, tmp_path, pld_ir)
    ranges = [lambda s: (0, 40 - 39 * min(s, 1)) if s < 1.5 else (-10, 10), lambda s: (1 + 9 * min(s, 1), 1000 + 999000 * min(s, 1))]
    want = {0: ([0, 10, 20, 30, 40], [1, 10, 100, 1000]), 25: ([0, .2, .4, .6, .8, 1], [100, 1e4, 1e6]),
            35: ([-10, -5, 0, 5, 10], None)}
    for f in range(0, 40):
        for i, bar in enumerate(bars):
            low, high = ranges[i](f / 20)
            strip = ev.points(f"strip{i}", f)
            a, b = strip.min(axis=0), strip.max(axis=0)
            strong = []
            for k, m in enumerate(bar._marks):
                much = float.fromhex(ev.node(f"tick{i}.{k}", f)["opacity"]) if m.tick is not None else 0
                if much < .02:
                    continue
                place = (m.value - low) / (high - low) if i == 0 else math.log(m.value / low) / math.log(high / low)
                on = ev.points(f"tick{i}.{k}", f).mean(axis=0)
                axis = 1 - i
                assert abs(on[axis] - (a[axis] + min(max(place, 0), 1) * (b[axis] - a[axis]))) < 1e-6 and -.03 < place < 1.03, (f, i, m.value)
                if m.form is not None and much > (.98 if f in want else .45):
                    strong.append((place, m.value))
            if f in want and want[f][i] is not None:
                assert np.allclose([v for _, v in sorted(strong)], want[f][i]), (f, i)
            if f < 20:
                assert len({v for _, v in strong}) >= 2, (f, i)


def test_one_made_after_its_scale_has_moved_says_what_the_scale_is_then(tmp_path, pld_ir) -> None:  # noqa: F811
    scene = P.Scene(fps=10)
    heat = P.ColorScale("inferno", (0, 40))
    scene.add(P.Dot(key="dot", color=heat(20)))
    scene.play(heat.animate(rate_func=P.linear).set(range=(0, 80)), run_time=1)
    late = P.ColorBar(heat)
    note = P.Dot(key="note").move_to(late.n2p(80))
    late.strip.node.key = "strip"
    scene.add(late, note)
    scene.play(heat.animate(rate_func=P.linear).set(range=(0, 20)), run_time=1)
    for k, m in enumerate(late._marks):
        m.tick.node.key = f"tick{k}"
    ev = _run(scene, tmp_path, pld_ir)
    for f, high in ((10, 80), (15, 50), (19, 26)):
        strip = ev.points("strip", f)
        low, length = strip.min(axis=0)[1], np.ptp(strip, axis=0)[1]
        there = [(m.value, ev.points(f"tick{k}", f).mean(axis=0)[1]) for k, m in enumerate(late._marks) if float.fromhex(ev.node(f"tick{k}", f)["opacity"]) > .5]
        assert len(there) >= 3 and all(abs(y - low - v / high * length) < 1e-6 for v, y in there), (f, there)
    assert values(late, (0, 80)) == [0, 20, 40, 60, 80] and values(late, (0, 20)) == [0, 5, 10, 15, 20]
    before = P.ColorBar(P.ColorScale("inferno", (0, 40)))
    assert not before._live
    follows = P.ColorScale("inferno", (0, 40))
    follows.set(range=(0, P.ValueTracker(3).value))
    with refused("ranges="):
        P.ColorBar(follows)
    with refused("ranges="):
        scene.play(heat.animate.set(range=(0, P.ValueTracker(3).value)))


@pytest.mark.parametrize("route, log", [([(0, 1), (0, 1000)], False), ([(0, 1000), (0, 1)], False), ([(-5, 5), (100, 104)], False), ([(3, 7), (0, 2000), (20, 60)], False),
                                        ([(1, 10), (1, 1e9)], True), ([(1e-6, 1), (1, 3), (1, 1e6)], True)])
def test_every_range_on_the_way_has_its_numbers(route, log) -> None:
    """How long a range stays at one of them is not known: an easing, or the value it follows, may stop anywhere."""
    heat = P.ColorScale("inferno", route[0], log=log)
    bar = P.ColorBar(heat, ranges=route[1:])
    size = lambda low, high: abs(math.log(high / low)) if log else abs(high - low)
    for (a, b), (c, d) in zip(route, route[1:]):
        few = None  # where one step hands over to the next the numbers of both are gone, and for a little while there may be one alone
        for t in np.unique([*np.geomspace(1e-9, 1, 400), *(1 - np.geomspace(1e-9, 1, 400)), *np.linspace(0, 1, 100)]):
            low, high = a + (c - a) * t, b + (d - b) * t
            moment, shown = bar._ways.at(np, low, high), []
            for m in bar._marks:
                at, much = moment.of(m)
                if m.form is not None and much > .5:
                    shown.append((float(at), m.value))
            few = None if len(shown) >= 2 else few or (low, high)
            assert few is None or .8 < size(low, high) / size(*few) < 1.25, (t, low, high, shown)
            shown.sort()
            assert all(q - p > .15 for (p, _), (q, _) in zip(shown, shown[1:])), (t, shown)


def test_a_range_turned_round_has_the_middle_colour_for_a_moment_and_its_place(tmp_path, pld_ir) -> None:  # noqa: F811
    scene = P.Scene(fps=10)
    heat = P.ColorScale("inferno", (0, 10))
    bar = P.ColorBar(heat)
    notes = {v: P.Dot(key=f"note{v}", color=heat(v)).move_to(bar.n2p(v)) for v in (0, 5, 7)}
    bar.strip.node.key = "strip"
    scene.add(bar, *notes.values())
    scene.play(heat.animate(rate_func=P.linear).set(range=(10, 0)), run_time=1)
    for k, m in enumerate(bar._marks):
        m.tick.node.key = f"tick{k}"
    ev = _run(scene, tmp_path, pld_ir)
    strip = ev.points("strip", 5)
    length = np.ptp(strip, axis=0)[1]
    want = heat.node.at(5, 0, 10)[:3]
    for v in notes:
        assert abs(ev.points(f"note{v}", 5).mean(axis=0)[1] - (strip.min(axis=0)[1] + strip.max(axis=0)[1]) / 2) < 1e-6
        assert np.allclose(ev.prop(f"note{v}", "fill_color", 5), want, atol=1e-6)
    for f in range(10):
        there = sorted((ev.points(f"tick{k}", f).mean(axis=0)[1], m.value) for k, m in enumerate(bar._marks) if float.fromhex(ev.node(f"tick{k}", f)["opacity"]) > .02)
        assert all(b - a > .05 * length for (a, _), (b, _) in zip(there, there[1:])), (f, there)
        assert all(np.isfinite(y) for y, _ in there)
    moment = bar._ways.at(np, 5., 5.)
    assert [m.value for m in bar._marks if moment.beyond(m.value) < 0] == [m.value for m in bar._marks if m.value == 5]


def test_a_bar_of_names() -> None:
    kind = P.ColorScale({"ill": P.RED, "well": P.BLUE}, missing=P.GRAY)
    row, column = P.ColorBar(kind), P.ColorBar(kind, "people", missing="not asked", direction=P.DOWN)
    patch, word = row["ill"]
    assert patch.get_fill_color() == P.RED and word.text == "ill" and row["well"][0].get_fill_color() == P.BLUE
    assert patch.get_right()[0] < word.get_left()[0] < word.get_right()[0] < row["well"].get_left()[0]
    assert abs(row["ill"][0].get_y() - row["well"][0].get_y()) < 1e-9
    assert column["ill"].get_y() > column["well"].get_y() > column["not asked"].get_y() and column.title.get_bottom()[1] > column["ill"].get_top()[1]
    assert column["not asked"][0].get_fill_color() == P.GRAY
    with refused("ill"):
        row["dead"]
    for wrong in (dict(unit="K"), dict(length=3), dict(numbers=False), dict(ranges=[(0, 1)]), dict(side=P.LEFT), dict(direction=P.LEFT)):
        with refused("names"):
            P.ColorBar(kind, **wrong)


def test_its_parts_and_where_a_value_stands() -> None:
    heat = P.ColorScale("inferno", (0, 40), missing=P.GRAY)
    bar = P.ColorBar(heat, "temperature", unit="°C", missing="no data")
    assert np.allclose(bar.get_center(), 0, atol=1e-6)
    assert bar.title.text == "temperature (°C)" and bar.title.get_bottom()[1] > bar.numbers.get_top()[1]
    assert bar["no data"].get_top()[1] < bar.numbers.get_bottom()[1]
    assert bar.numbers.get_left()[0] > bar.ticks.get_right()[0] > bar.strip.get_right()[0]
    bar.shift(P.UP).scale(.5)
    assert np.allclose(point(bar.n2p(0)), bar.strip.get_corner(P.DR)) and np.allclose(point(bar.n2p(40)), bar.strip.get_corner(P.UR))
    assert np.allclose(point(bar.n2p(10))[1], .75 * bar.strip.get_bottom()[1] + .25 * bar.strip.get_top()[1])
    left = P.ColorBar(heat, side=P.LEFT)
    assert left.numbers.get_right()[0] < left.strip.get_left()[0]
    lying = P.ColorBar(heat, direction=P.RIGHT, side=P.UP, numbers={0: "ice", 40: "hot"})
    assert [n.text for n in lying.numbers] == ["ice", "hot"] and lying.numbers.get_bottom()[1] > lying.strip.get_top()[1]
    assert len(P.ColorBar(heat, numbers=False).numbers) == 0 and values(P.ColorBar(heat, numbers=[5, 35])) == [5, 35]
    twin = bar.copy().shift(P.RIGHT)
    assert np.allclose(point(twin.n2p(40)), point(bar.n2p(40)) + P.RIGHT) and twin.color_scale is heat


def test_it_fits_an_area() -> None:
    heat = P.ColorScale("inferno", (0, 40))
    for area, way in ((P.Area(2, -3, 4, 3), P.UP), (P.Area(-5, -3, 3, -1.8), P.RIGHT)):
        bar = P.ColorBar(heat, "temperature", within=area, direction=way)
        low, high = bar.get_corner(P.DL), bar.get_corner(P.UR)
        assert low[0] >= area.x0 - 1e-6 and low[1] >= area.y0 - 1e-6 and high[0] <= area.x1 + 1e-6 and high[1] <= area.y1 + 1e-6
        long = (high - low)[1 if way is P.UP else 0] / (area.height if way is P.UP else area.width)
        assert long > .9
    with refused("lays it down"):
        P.ColorBar(heat, within=P.Area(-5, 0, 5, .8))


@pytest.mark.parametrize("way", [P.UP, P.RIGHT])
def test_it_fits_an_area_after_its_scale_moved(way) -> None:
    """Numbers take room where they stand, and not where each is drawn, at the strip's low end."""
    heat, scene = P.ColorScale("inferno", (0, 40)), P.Scene(fps=10)
    scene.add(P.Dot(color=heat(3)))
    scene.play(heat.animate.set(range=(0, 6000)))
    area = P.Area(4.5, -3.5, 6.5, 3.5) if way is P.UP else P.Area(-5, -3, 3, -1.8)
    bar = P.ColorBar(heat, "warmth", unit="C", within=area, direction=way)
    low, high = bar.get_corner(P.DL), bar.get_corner(P.UR)
    assert low[0] >= area.x0 - 1e-6 and low[1] >= area.y0 - 1e-6 and high[0] <= area.x1 + 1e-6 and high[1] <= area.y1 + 1e-6
    assert (high - low)[1 if way is P.UP else 0] > .9 * (area.height if way is P.UP else area.width)


def test_it_goes_through_what_every_object_does(tmp_path, pld_ir) -> None:  # noqa: F811
    scene = P.Scene(fps=10)
    heat = P.ColorScale("inferno", (0, 40))
    bar = P.ColorBar(heat, unit="K", key="bar")
    scene.play(P.FadeIn(bar))
    twin = bar.copy()
    scene.play(P.Group(bar, twin).animate.arrange(P.RIGHT, buff=2))
    scene.play(heat.animate.set(range=(0, 80)))
    still = P.ColorBar(P.ColorScale("viridis", (0, 1)), unit="share", key="still").to_edge(P.LEFT)
    scene.play(P.Create(still))
    scene.play(P.Transform(still, P.ColorBar(P.ColorScale("magma", (1, 1000), log=True), "cases", direction=P.RIGHT).to_edge(P.DOWN)))
    scene.play(P.FadeOut(bar), P.FadeOut(twin), P.FadeOut(still))
    ev = _run(scene, tmp_path, pld_ir)
    assert ev.visible("bar", 25) and values(bar) == [0, 10, 20, 30, 40] and values(twin, (0, 80)) == [0, 20, 40, 60, 80] == values(bar, (0, 80))
    assert ev.visible("still", 35)


def test_a_frame_built_alone_and_a_scene_built_twice_are_the_same() -> None:
    def made():
        scene = P.Scene(fps=10)
        heat = P.ColorScale("inferno", (0, 40))
        scene.add(P.ColorBar(heat, unit="K"))
        scene.play(heat.animate.set(range=(0, 80)))
        return scene

    assert made().to_wire() == made().to_wire()
    assert made().to_wire(at=.5)


def test_its_box_stays_while_its_numbers_come_and_go(tmp_path, pld_ir) -> None:  # noqa: F811
    heat = P.ColorScale("inferno", (0, 40))
    bar = P.ColorBar(heat, "heat", ranges=[(0, 40), (0, 12000)])
    note = P.Dot(key="note")
    note.always.next_to(bar, P.RIGHT, buff=.2)
    box = [*bar.get_corner(P.DL), *bar.get_corner(P.UR)]
    scene = P.Scene(fps=10)
    scene.add(bar, note)
    scene.play(heat.animate.set(range=(0, 12000)))
    assert np.allclose(box, [*bar.get_corner(P.DL), *bar.get_corner(P.UR)])
    ev = _run(scene, tmp_path, pld_ir)
    at = np.array([ev.points("note", f).mean(axis=0) for f in range(10)])
    assert np.ptp(at, axis=0).max() < 1e-9 and abs(at[0, 0] - box[3] - .2 - P.Dot().width / 2) < 1e-6


def test_what_it_cannot_do_is_refused_where_it_is_written() -> None:
    x = P.ValueTracker(40)
    heat = P.ColorScale("inferno", (0, 40))
    follows = P.ColorScale("inferno", (0, x.value))
    with refused(r"ranges=\[\(0, 40\)"):
        P.ColorBar(follows)
    bar = P.ColorBar(follows, ranges=[(0, 40), (0, 90)])
    assert values(bar, (0, 40)) == [0, 10, 20, 30, 40] and values(bar, (0, 90)) == [0, 20, 40, 60, 80]
    P.ColorBar(heat)
    with refused("ranges="):
        heat.set(range=(0, x.value))
    with refused("not 'inferno'"):
        P.ColorBar("inferno")
    with refused("missing=P.GRAY"):
        P.ColorBar(P.ColorScale("viridis"), missing="none")
    with refused("P.UP or P.RIGHT"):
        P.ColorBar(P.ColorScale("viridis"), direction=P.DOWN)
    with refused("right or left"):
        P.ColorBar(P.ColorScale("viridis"), side=P.DOWN)
    with refused("asks for 3"):
        P.ColorBar(P.ColorScale("viridis"), numbers=[0, 3])
    with refused("leave one out"):
        P.ColorBar(P.ColorScale("viridis"), within=P.Area(0, 0, 2, 4), length=3)


def test_a_range_set_before_the_film_is_the_one_it_has() -> None:
    heat = P.ColorScale("inferno", (0, 40))
    bar = P.ColorBar(heat)
    heat.set(range=(0, 6))
    assert values(bar) == [0, 2, 4, 6] and np.allclose(point(bar.n2p(6)), bar.strip.get_corner(P.UR))
