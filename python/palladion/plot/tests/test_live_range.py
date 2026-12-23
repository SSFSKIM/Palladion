"""Drawing, zooming and filling through the same moving map."""
import numpy as np
import pytest

import palladion as P
from palladion.plot.regions import at_base
from .test_regions import _hex


def paths(build, k):
    for d in build.snapshot_json(k)["overlay"]["steps"][0].get("draws", ()):
        g = d["geometry"]
        if g["type"] == "InlinePath":
            pts = np.array([[_hex(p["x"]), _hex(p["y"])] for p in g["value"]["points"]])
            m = np.array(list(map(_hex, d["transform"]["m"]))).reshape(3, 2)
            yield pts @ m[:2] + m[2]


def test_create_zoom_fill_and_return(pld_ir_build):
    view = P.LiveRange((0, 4), (1, 2))
    ax = P.Axes(view, (0, 8), x_length=8, y_length=4, tips=False, axis_config={"include_ticks": False})
    curve = ax.plot(lambda x: 2 * x)
    film = P.Scene(fps=30)
    film.add(ax)
    film.timeline = P.Sequential(P.Create(curve), view.to((1, 2), rate_func=P.linear),
                                 P.FadeIn(ax.get_area(curve)), view.to((0, 4)), P.Wait(.1))
    p = pld_ir_build(film)
    assert p.returncode == 0, p.stderr

    for k, start, end in [(15, (-4, -2), (0, 0)), (30, (-4, -2), (4, 2)),
                          (45, (-4, -4/3), (4, 2/3)), (60, (-4, -1), (4, 0))]:
        edge, = paths(pld_ir_build, k)
        np.testing.assert_allclose(edge[[0, -1]], [start, end], atol=1e-5)
    for k, top in [(90, 0), (120, 2)]:
        fill = max(paths(pld_ir_build, k), key=len)
        np.testing.assert_allclose(fill.min(axis=0), [-4, -2], atol=1e-5)
        np.testing.assert_allclose(fill.max(axis=0), [4, top], atol=1e-5)


def test_declared_stops_and_named_limits():
    from palladion.ir.diagnostics import DiagnosticError

    view = P.LiveRange((0, 1), (.24, .37))
    with pytest.raises(ValueError, match=r"0.24.*0.37"):
        view.to((1, 2))
    for make, why in [(lambda: P.NumberLine(view, scaling=P.LogBase()), "LogBase"),
                      (lambda: P.Axes(view, y_axis_config={"scaling": P.LogBase()}), "LogBase"),
                      (lambda: P.NumberPlane(view), "NumberPlane"),
                      (lambda: P.Axes(view, equal_units=True, within=P.Area(-4, -3, 4, 3)), "equal_units")]:
        with pytest.raises(ValueError, match=why):
            make()
    ax = P.Axes(view, tips=False)
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        float(ax.x_range[1])
    with pytest.raises(ValueError, match="Riemann"):
        ax.get_riemann_rectangles(ax.plot(lambda x: x))
    with pytest.raises(ValueError, match="samples"):
        ax.plot(lambda x: x, samples=10)
    with pytest.raises(ValueError, match="tick"):
        ax.x_axis.get_tick_range()


def test_a_shared_map_and_its_inverse(pld_ir_build):
    v = P.LiveRange((0, 1), (.25, .5), (.5, .75))
    line = P.NumberLine(v, length=8, key="line")
    ax = P.Axes(v, v, x_length=8, y_length=4, tips=False)
    film = P.Scene(fps=30)
    film.add(line, ax, P.Dot(line.n2p(.5)), P.Dot(ax.c2p(.5, .5)))
    film.timeline = P.Sequential(v.to(1), v.to((.5, .75)), v.to(0))
    p = pld_ir_build(film)
    assert p.returncode == 0, p.stderr
    for frame, x in [(0, 0), (30, 4), (60, -4), (90, 0)]:
        a, b = paths(pld_ir_build, frame)
        for points, y in ((a, 0), (b, x / 2)):
            center = (points.min(axis=0) + points.max(axis=0)) / 2
            np.testing.assert_allclose(center, [x, y], atol=1e-5)
    np.testing.assert_allclose(at_base(ax.p2c(ax.c2p(.3, .7)), "coords"), [.3, .7], atol=1e-12)


def test_y_cut_during_create(pld_ir_build):
    y = P.LiveRange((0, 4), (1, 2))
    ax = P.Axes((0, 4), y, x_length=8, y_length=4, tips=False)
    curve = ax.plot(lambda x: x)
    film = P.Scene(fps=30)
    film.add(ax)
    film.timeline = P.Sequential(P.Parallel(y.to(1), P.Create(curve)), P.Wait(.1))
    p = pld_ir_build(film)
    assert p.returncode == 0, p.stderr
    edge, = paths(pld_ir_build, 30)
    np.testing.assert_allclose(edge[[0, -1]], [[-2, -2], [0, 2]], atol=1e-5)


def test_marks_follow_and_fade_when_they_leave(pld_ir_build):
    v = P.LiveRange((0, 4), (0, 1))
    ax = P.Axes(v, (0, 4), x_length=8, y_length=4, tips=False)
    p = ax.c2p(2, 2)
    dot = P.Dot(p)
    above = P.Dot().next_to(p, P.UP)
    row = P.LabelColumn([(p, P.Dot())], P.DOWN, leaders="always")
    film = P.Scene(fps=30)
    film.add(dot, above, row)
    film.timeline = P.Sequential(v.to(1), P.Wait(.2), v.to(0))
    result = pld_ir_build(film)
    assert result.returncode == 0, result.stderr

    def ink(k):
        return pld_ir_build.snapshot_json(k)["overlay"]["steps"][0].get("draws", [])
    assert len(ink(0)) == len(ink(66)) == 4
    assert not ink(31)


def test_fitted_numbers_stay_apart_and_in_their_area():
    from palladion.mobject import using_measure_provider
    from .test_fitted_axes import Letters

    with using_measure_provider(Letters()):
        view = P.LiveRange((0, 1), (.241, .369), (.29, .3))
        line = P.NumberLine(view, include_numbers=True, within=P.Area(-5, -1, 5, 1))
        reads = [[m.node.base("opacity"), m.get_left()[0], m.get_right()[0]] for m in line.numbers]
        shown = []
        for i in range(81):
            view._progress.set_value(i / 40)
            boxes = []
            for alpha, left, right in at_base(np.asarray(reads, dtype=object), "numbers"):
                if i % 40 == 0:
                    assert alpha in (0., 1.)
                if alpha > 0.:
                    assert -5.000001 <= left < right <= 5.000001
                    boxes.append((left, right))
            boxes.sort()
            assert all(b[0] > a[1] for a, b in zip(boxes, boxes[1:]))
            shown.append(len(boxes))
        assert min(shown) >= 2


def test_flight_to_live_point_keeps_following_it(pld_ir_build):
    view = P.LiveRange((0, 4), (1, 2))
    line = P.NumberLine(view, length=8, include_ticks=False)
    flight = P.ValueTracker(0.)
    dot = P.Dot().move_to(P.interpolate(P.UP, line.n2p(1.25), flight.value))
    film = P.Scene(fps=30)
    film.add(dot)
    film.timeline = P.Sequential(flight.animate.set_value(1), view.to(1), P.Wait(.1))
    result = pld_ir_build(film)
    assert result.returncode == 0, result.stderr
    d, = pld_ir_build.snapshot_json(60)["overlay"]["steps"][0]["draws"]
    assert _hex(d["transform"]["m"][4]) == -2.


def test_pan_nearly_equal_spans_and_marks_with_their_paint():
    view = P.LiveRange((.1, .3), (.4, .6))
    line = P.NumberLine(view, length=6, include_ticks=False)
    dot = P.Dot(line.n2p(.35))
    view._progress.set_value(.5)
    np.testing.assert_allclose(at_base([view.low, view.high], "pan"), [.25, .45], atol=1e-12)
    np.testing.assert_allclose(at_base(dot.get_center(), "mark"), P.ORIGIN, atol=1e-12)
    assert at_base([dot.node.base("opacity")], "mark")[0] == 1.


def test_tick_limit_is_named_and_inactive_stops_do_not_fill_the_interval():
    view = P.LiveRange((0, 1), (2000, 2001))
    with pytest.raises(ValueError, match="graduations"):
        P.NumberLine(view, length=8)
    P.NumberLine(view, length=8, include_ticks=False)
    # A zoom by a thousand needs a few scales, not ten thousand ticks.
    line = P.NumberLine(P.LiveRange((0, 1), (0, .001)), length=8)
    assert len(line.ticks) < 100


def test_moving_range_starts_as_the_ordinary_line():
    view = P.LiveRange((0, 1), (.24, .37))
    for kwargs in ({}, {"length": 9.}):
        line = P.NumberLine(view, **kwargs)
        expected = P.NumberLine((0, 1), **kwargs)
        points = [m.get_center() for m in line.ticks if at_base([m.node.base("opacity")], "tick")[0]]
        np.testing.assert_allclose(at_base(points, "ticks"), [m.get_center() for m in expected.ticks], atol=1e-12)


def test_departing_point_cannot_drag_other_labels_off_the_page():
    view = P.LiveRange((0, 4), (0, 1))
    ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
    stays, leaves = ax.c2p(.5, 1), ax.c2p(4, 3)
    label = P.Dot()
    P.LabelColumn([(stays, label), (leaves, P.Dot())], P.RIGHT, within=P.Area(4.5, -2, 6, 2))
    view._progress.set_value(1.)
    assert 4.5 < at_base(label.get_center(), "label")[0] < 6.


def test_an_explicit_domain_and_fill_intersect_the_window_in_either_direction():
    view = P.LiveRange((0, 4), (2, 3))
    ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
    curve = ax.plot(lambda x: x, x_range=(3.25, 1.5))
    area = ax.get_area(curve, x_range=(1, 2.5))
    view._progress.set_value(1.)
    points = area._base_vertices()
    np.testing.assert_allclose([points[:, 0].min(), points[:, 0].max()], [-4., 0.], atol=1e-10)


def test_round_steps_are_uniform_at_rest():
    from palladion.mobject import using_measure_provider
    from .test_fitted_axes import Letters

    with using_measure_provider(Letters()):
        view = P.LiveRange((0., .38), (.24, .38))
        line = P.NumberLine(view, within=P.Area(-6, -1, 6, 1), include_numbers=True)
        for i in (0, 1):
            view._progress.set_value(i)
            shown = [float(m.node.source) for m in line.numbers if at_base([m.node.base("opacity")], "label")[0]]
            assert len(shown) >= 3
            np.testing.assert_allclose(np.diff(shown), shown[1] - shown[0], atol=1e-12)


@pytest.mark.parametrize("stops", [((0, .38), (.24, .38)), ((0, 4), (1, 2), (0, 40)), ((0, 10), (90, 100))])
def test_every_number_and_tick_shows_plainly_somewhere_on_the_route(stops):
    from palladion.mobject import using_measure_provider
    from .test_fitted_axes import Letters

    with using_measure_provider(Letters()):
        view = P.LiveRange(*stops)
        line = P.NumberLine(view, within=P.Area(-6, -1, 6, 1), include_numbers=True)
        marks = [*line.numbers, *line.ticks]
        seen = set()
        for u in np.linspace(0, len(stops) - 1, 60 * (len(stops) - 1) + 1):
            view._progress.set_value(float(u))
            seen |= {i for i, m in enumerate(marks) if at_base([m.node.base("opacity")], "mark")[0] > .4}
        assert len(seen) == len(marks) and len(line.numbers) >= 6


def shown(dot):
    return float(at_base([dot.node.base("opacity")], "mark")[0])


@pytest.mark.parametrize("move", [lambda m, ax: m.move_to((1, 2, 0)), lambda m, ax: m.next_to((1, 2, 0)),
                                  lambda m, ax: m.center(), lambda m, ax: m.to_corner(P.UL), lambda m, ax: m.set_x(0),
                                  lambda m, ax: m.move_to(ax.c2p(.5, 2)), lambda m, ax: m.next_to(ax.c2p(.5, 2), P.UP)])
@pytest.mark.parametrize("copied", [False, True])
def test_a_mark_moved_off_a_plot_point_leaves_its_fade_there(move, copied):
    view = P.LiveRange((0, 4), (0, 1))
    ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
    dot = P.Dot(ax.c2p(2, 2))
    if copied:
        dot = dot.copy()
    move(dot, ax)
    view._progress.set_value(1.)
    assert shown(dot) == 1.
    dot.move_to(ax.c2p(3, 2))
    assert shown(dot) == 0.


def test_a_mark_keeps_the_fade_of_what_it_still_follows():
    view = P.LiveRange((0, 4), (0, 1))
    ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
    lone = P.Dot(ax.c2p(2, 2)).set_y(1)
    lone.node.opacity = .5  # the author's from here on
    lone.move_to(ax.c2p(.5, 2)).move_to(P.ORIGIN)
    kept = P.Dot(ax.c2p(2, 2)).set_y(1).move_to((0, 2, 0), coor_mask=(0, 1, 0))
    held = P.Dot(ax.c2p(2, 2))
    P.VGroup(ax, held).move_to(P.UP)
    grouped = P.Dot(ax.c2p(.5, 2))
    group = P.VGroup(grouped, P.Dot(ax.c2p(.6, 2))).move_to(ax.c2p(3, 1))
    view._progress.set_value(1.)
    assert shown(lone) == .5 and shown(kept) == shown(held) == shown(grouped) == 0.
    group.move_to(P.ORIGIN)
    assert shown(grouped) == 1.


@pytest.mark.parametrize("chain", [lambda a, ax: a.move_to((1, 1, 0)), lambda a, ax: a.move_to(ax.c2p(3, 1)).move_to((1, 1, 0))])
def test_a_played_move_off_a_plot_point_leaves_its_fade_there(chain, pld_ir_build):
    view = P.LiveRange((0, 4), (0, 1))
    ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
    dot = P.Dot(ax.c2p(2, 2))
    film = P.Scene(fps=30)
    film.add(dot)
    film.timeline = P.Sequential(chain(dot.animate, ax), view.to(1), P.Wait(.1))
    result = pld_ir_build(film)
    assert result.returncode == 0, result.stderr
    mark, = paths(pld_ir_build, 60)
    np.testing.assert_allclose((mark.min(axis=0) + mark.max(axis=0)) / 2, [1, 1], atol=1e-6)


def fill_of(pld_ir_build, k):
    """The points of what is drawn at frame `k` with the most points, where it draws any."""
    return max(paths(pld_ir_build, k), key=len, default=np.zeros((0, 2)))


@pytest.mark.parametrize("domain, given", [(None, (2, 3)), (None, (3, 2)), ((2, 3), None)])
def test_a_fill_outside_the_window_draws_nothing_and_comes_back(domain, given, pld_ir_build):
    view = P.LiveRange((0, 4), (0, 1))
    ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
    curve = ax.plot(lambda x: x, x_range=domain)
    area = ax.get_area(curve, x_range=given)
    film = P.Scene(fps=30)
    film.add(area)
    film.timeline = P.Sequential(view.to(1), P.Wait(.2), view.to(0), P.Wait(.1))
    result = pld_ir_build(film)
    assert result.returncode == 0, result.stderr
    assert not len(fill_of(pld_ir_build, 32))
    for k in (0, 66):
        np.testing.assert_allclose(fill_of(pld_ir_build, k).max(axis=0), [2, 1], atol=1e-5)


@pytest.mark.parametrize("end", [1., "tracker"])
def test_a_fill_keeps_the_step_it_is_given(end):
    view = P.LiveRange((0, 1), (.4, .6))
    ax = P.Axes(view, (0, 1), x_length=8, y_length=4, tips=False)
    curve = ax.plot(lambda x: P.expr.exp(-((x - .5035) / .001) ** 2), x_range=(0, 1, .0005))
    assert curve.t_step == .0005
    u = P.ValueTracker(1.)
    area = ax.get_area(curve, x_range=(0, u.value if end == "tracker" else end))
    for stop in (0., 1.):
        view._progress.set_value(stop)
        assert area._base_vertices()[:, 1].max() > -2 + 4 * .9
    plain = ax.get_area(ax.plot(lambda x: x))
    assert len(plain._base_vertices()) == 131


def test_a_fill_of_a_graph_moved_off_its_axes_is_refused_and_one_moved_with_them_is_under_it():
    view = P.LiveRange((0, 4), (0, 1))
    for move in (lambda m: m.shift(.5 * P.UP), lambda m: m.scale(.5, about_point=P.UP),
                 lambda m: m.rotate(.1, about_point=P.ORIGIN)):
        ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
        curve = ax.plot(lambda x: 0 * x + 1)
        move(curve)
        with pytest.raises(NotImplementedError, match="moved.*VGroup"):
            ax.get_area(curve)
    ax = P.Axes(view, (0, 4), x_length=8, y_length=4, tips=False)
    curve = ax.plot(lambda x: 0 * x + 1)
    u = P.ValueTracker(0.)
    P.VGroup(ax, curve).scale(.5, about_point=P.ORIGIN).shift(u.value * P.UP).rotate(P.PI / 2, about_point=P.ORIGIN)
    top = ax.get_area(curve)._base_vertices()[1:-1]
    np.testing.assert_allclose(top[:, 0].astype(float), .5, atol=1e-9)
