"""`P.FieldPaint`: what it takes of a field, and what its shader is given."""

import itertools
import json

import numpy as np
import pytest

import palladion as P
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

HEAT = np.arange(12.).reshape(3, 4)


def _given(paint, name):
    return [r.node.base("value")[:r.node.size] for r in paint.fields[name]][0]


def test_a_field_fills_the_shape_from_its_lesser_places_to_its_greater() -> None:
    paint = P.FieldPaint(P.Field(HEAT, y=(10, -10), x=(0, 30)))
    assert paint.reaches() == ((0, 30), (-10, 10)) and _given(paint, "span") == (0, 11)
    round_ = P.FieldPaint(P.Field(HEAT, y=(0, 2), x=(0, 360), wrap="x"))
    assert round_.reaches()[0] == (0, 360)
    line = P.FieldPaint(P.Field(np.arange(5.), x=(400, 700)))
    assert line.node.type_of == "FieldColours1" and line.reaches() == ((400, 700), None)
    deep = P.FieldPaint(P.Field(np.arange(5.), y=(0, 10)), y=(0, 5))
    assert deep.reaches() == (None, (0, 5)) and _given(deep, "upright") == (1,)
    with pytest.raises(ValueError, match="no axis x"):
        deep.set(x=(0, 1))


def test_places_without_a_number_count_for_nothing() -> None:
    there = HEAT < 6
    field = P.Field(dict(heat=np.where(there, HEAT, 0), there=there.astype(float)), y=(0, 1), x=(0, 1))
    paint = P.FieldPaint(field["heat"], shown=field["there"], missing="#ff0000")
    assert _given(paint, "span") == (0, 5) and _given(paint, "holes") == (1,) and _given(paint, "missing") == (1, 0, 0, 1)
    with pytest.raises(ValueError, match="same field"):
        P.FieldPaint(field["heat"], shown=P.Field(HEAT, y=(0, 1), x=(0, 1)))


def test_what_can_not_be_coloured_is_refused() -> None:
    with pytest.raises(TypeError, match="An array becomes one"):
        P.FieldPaint(HEAT)
    with pytest.raises(ValueError, match="a cut through it"):
        P.FieldPaint(P.Field(np.zeros((2, 2, 2)), z=(0, 1), y=(0, 1), x=(0, 1)))
    with pytest.raises(ValueError, match="one number"):
        P.FieldPaint(P.Field(np.zeros((2, 2, 3)), y=(0, 1), x=(0, 1)))
    with pytest.raises(ValueError, match="twice"):
        P.FieldPaint(P.Field(HEAT, y=(0, 1), x=(0, 1)), palette=[("#000000", 0), ("#ffffff", 5)], color_range=(0, 1))


def test_its_words_are_set_and_animated() -> None:
    gas = P.Field.from_samples(2, np.stack([HEAT, HEAT + 1]), y=(0, 1), x=(0, 1))
    paint = P.FieldPaint(gas, lines=2, line_color="#ff0000", line_opacity=1)
    plate = P.Rectangle(fill_color=paint, fill_opacity=1)
    paint.set(line_width=3, line_opacity=.25)
    assert _given(paint, "ink") == (1, 0, 0, 1) and _given(paint, "ink_opacity") == (.25,) and _given(paint, "width") == (.03,)
    scene = P.Scene()
    scene.add(plate)
    scene.play(paint.animate.set(color_range=(0, 5), x=(0, .5)), gas.animate.set(time=.5), run_time=1)
    assert paint.reaches() == ((0, .5), (0, 1))  # as the play leaves it
    assert paint.copy()._on[0]["numbers"] is gas
    scene.to_wire()
    with pytest.raises(ValueError, match="whole film"):
        paint.set(palette="magma")


def test_a_plot_of_a_field_lies_where_the_axes_have_its_places() -> None:
    axes = P.Axes([0, 10], [0, 5], x_length=5, y_length=5)
    sheet = axes.plot_field(P.Field(HEAT, y=(0, 5), x=(2, 14)), palette="magma")
    assert sheet.get_left()[0] == pytest.approx(axes.c2p(2, 0)[0]) and sheet.get_right()[0] == pytest.approx(axes.c2p(10, 0)[0])
    assert sheet.get_top()[1] == pytest.approx(axes.c2p(0, 5)[1])
    assert sheet.get_fill_color().reaches() == ((2, 10), (0, 5))
    paint = P.FieldPaint(P.Field(HEAT, y=(0, 5), x=(0, 10)))
    whole, part = axes.plot_field(paint), P.Axes([4, 6], [0, 5]).plot_field(paint)
    assert whole.get_fill_color() is paint and paint.reaches() == ((0, 10), (0, 5))  # another plot of it crops its own
    assert part.get_fill_color() is not paint
    band = P.Axes([400, 700], [0, 100], x_length=6, y_length=3).plot_field(P.Field(np.arange(5.), x=(400, 700)))
    assert band.height == pytest.approx(3)
    with pytest.raises(ValueError, match="show none"):
        axes.plot_field(P.Field(HEAT, y=(0, 5), x=(20, 30)))
    with pytest.raises(ValueError, match="turned"):
        axes.copy().rotate(.3).plot_field(P.Field(HEAT, y=(0, 5), x=(0, 10)))


def test_the_rounding_of_its_numbers_is_told_to_the_shader_that_draws_lines() -> None:
    def grain(v, **kw):
        return _given(P.FieldPaint(P.Field(v, x=(0, 2)), lines=100, **kw), "grain")[0]

    assert grain([101325., 101324.99, 7.]) == np.spacing(np.float32(101325)) == 2 ** -7
    assert grain(np.array([200.5, 3, 1], np.float16)) == .125
    for whole in ([101325, 101400, 3], np.array([255, 3, 1], np.uint8), np.array([101325., 7, 0], np.float32)):
        assert grain(whole) == 0
    far = P.Field(dict(heat=[1., .5, 1e9 + .5], there=[1., 1, 0]), x=(0, 2))
    assert _given(P.FieldPaint(far["heat"], shown=far["there"]), "grain") == (2 ** -23,)  # what isn't there says nothing
    assert _given(P.FieldPaint(P.Field(np.zeros(3), x=(0, 2))), "grain") == (0,)


def test_a_palette_keeps_its_colours_opacity() -> None:
    row = P.FieldPaint(P.Field(HEAT, y=(0, 1), x=(0, 1)), palette=["#ff000000", "#ff0000"]).node.textures["palette"]
    assert row[0, 0].tolist() == [255, 0, 0, 0] and row[0, -1].tolist() == [255, 0, 0, 255] and abs(int(row[0, 512, 3]) - 128) < 2


def test_coarser_copies_are_means_of_what_is_there_and_go_with_the_field() -> None:
    from palladion.shader.coarser import coarser

    rows, cols = 90, 130
    v = np.random.default_rng(1).normal(size=(3, rows, cols))
    there = np.ones((rows, cols), np.float32)
    there[:, :40] = 0
    v[:, :, :40] = 1e9  # whatever stands where there is nothing
    gas = P.Field.from_samples(2, dict(heat=v, velocity=np.ones((3, rows, cols, 2))), y=(0, 89), x=(0, 130), wrap="x", time=.5)
    paint = P.FieldPaint(gas["heat"])
    less = paint._on[0]["numbers4"].of
    axes = less.node.axes
    assert [a.count for a in axes] == [33, 23] and axes[0].past == "repeat" and less.node.flow == "flow"
    assert [a.count for a in paint._on[0]["numbers16"].of.node.axes] == [9, 6]
    assert np.ptp(less.node.samples[0].values["flow"]) == pytest.approx(0)
    assert less.node.samples[0].values["numbers"].reshape(3, -1).mean(1) == pytest.approx(v.mean((1, 2)), rel=1e-6)
    assert less["numbers"](65, 44.5) == pytest.approx(less["numbers"](65, 44.5, at=.5))  # at its field's moment
    assert axes[0].first + axes[0].step * (axes[0].count - 1) / 2 == pytest.approx(129 / 2)
    still = P.Field(dict(heat=v[0], there=there), y=(0, 89), x=(0, 129))
    less = coarser(still, still["heat"], still["there"], 4)
    got = less.node.columns[0].values.reshape(23, 33)
    assert np.abs(got).max() < 5 and not got[:, :10].any() and less.node.columns[1].values.reshape(23, 33)[:, :10].max() == 0
    small = P.FieldPaint(P.Field(HEAT, y=(0, 1), x=(0, 1)))
    assert small._on[0]["numbers4"] is small._on[0]["numbers"]


def test_beside_a_gap_the_numbers_go_on_straight() -> None:
    x, y = np.meshgrid(np.arange(12.), np.arange(9.))
    there = np.ones(x.shape, bool)
    there[2:7, 3:9], there[8, 11] = False, False
    ramp = 3 * x + 2 * y
    for mask, dtype in itertools.product((there, there.astype(np.float32)), (float, np.float16)):
        given = P.Field(dict(heat=np.where(there, ramp, 1e4).astype(dtype), there=mask), y=(0, 8), x=(0, 11))
        node = P.FieldPaint(given["heat"], shown=given["there"])._on[1].field
        numbers, shown = node.columns[node.column("numbers").index], node.columns[node.column("shown").index]
        got = numbers.values.reshape(9, 12)
        assert numbers.values.dtype == dtype and [(c.kind, c.between) for c in (numbers, shown)] == [("number", "curve")] * 2
        assert (shown.values.reshape(9, 12) == there).all()
        deep = np.zeros(there.shape, bool)
        deep[4, 5:7] = True  # farther than two samples from any
        np.testing.assert_allclose(got[~deep], ramp[~deep], atol=1e-9)
        assert ramp[there].min() <= got.min() and got.max() <= ramp.max()
    folded = P.Field(dict(heat=ramp, there=there * 1.), corners=True, y=(0, 8), x=(0, 11))
    assert [c.between for c in P.FieldPaint(folded["heat"], shown=folded["there"])._on[1].field.columns] == ["straight", "straight"]
    moves = P.Field.from_samples(1, dict(heat=np.stack([ramp] * 2), there=np.stack([there, ~there])), corners={"heat": True}, y=(0, 8), x=(0, 11))
    assert [(c.kind, c.between) for c in P.FieldPaint(moves["heat"], shown=moves["there"])._on[1].field.columns] == [("number", "straight")] * 2
    use = P.Field(dict(use=np.where(there, 3, 0), there=there), smooth=False, y=(0, 8), x=(0, 11))
    assert P.FieldPaint(use["use"], shown=use["there"])._on[0]["numbers"].of is use  # a class has no numbers between two


def test_a_gap_is_led_on_into_round_an_end_and_across_a_corner() -> None:
    from palladion.core.fields import Axis
    from palladion.shader.coarser import _led_on

    def led(v, axes, there):
        v, there = (np.asarray(a).reshape(1, *(a.count for a in reversed(axes)), 1) for a in (v, there))
        return _led_on(np.where(there, v, 99.), there, axes)[0, ..., 0].tolist()

    row = [0., 1, 2, 3, 0, 0, 0, 0, 0]
    assert led(row, (Axis(9, 0, 1),), [1, 1, 1, 1, 0, 0, 0, 0, 0]) == [0, 1, 2, 3, 4, 5, 5, 5, 5]
    assert led(row, (Axis(9, 0, 1, "repeat"),), [1, 1, 1, 1, 0, 0, 0, 0, 0]) == [0, 1, 2, 3, 4, 5, 5, -2, -1]
    assert led(row, (Axis(9, 0, 1),), [0, 0, 0, 1, 0, 0, 0, 0, 0]) == [3] * 9
    one = np.zeros((4, 4))
    one[0, 0] = 7
    assert led(one, (Axis(4, 0, 1), Axis(4, 0, 1)), one > 0) == np.full((4, 4), 7.).tolist()


def test_a_copy_of_a_field_goes_between_its_places_as_the_field_does() -> None:
    rng = np.random.default_rng(0)
    for kw, how in (({}, "curve"), (dict(corners=True), "straight")):
        data = dict(heat=rng.normal(size=(2, 90, 90)), there=np.ones((2, 90, 90)), velocity=np.zeros((2, 90, 90, 2)))
        data["there"][1, :20] = 0
        gas = P.Field.from_samples(1, data, y=(0, 89), x=(0, 89), **kw)
        for paint in (P.FieldPaint(gas["heat"]), P.FieldPaint(gas["heat"], shown=gas["there"])):
            for of in {id(g.of): g.of for g in (paint._on[0][n] if hasattr(paint._on[0][n], "of") else gas["heat"] for n in ("numbers", "numbers4", "numbers16"))}.values():
                assert {c.between for c in of.node.columns} == {how}
        still = P.Field(dict(heat=data["heat"][0], there=data["there"][1]), y=(0, 89), x=(0, 89), **kw)
        assert {c.between for c in P.FieldPaint(still["heat"], shown=still["there"])._on[0]["numbers4"].of.node.columns} == {how}


def test_a_number_that_goes_and_comes_keeps_its_colour() -> None:
    there = np.ones((4, 90, 90), bool)
    there[1], there[2:, :, 45:] = False, False
    heat = np.where(there, 300., 0.)
    field = P.Field.from_samples(1, dict(heat=heat, there=there), y=(0, 89), x=(0, 89), time=0)
    grids = P.FieldPaint(field["heat"], shown=field["there"])._on[0]
    for at in (0, .25, .75, 1.25, 2.5, 3):
        for x in (20, 70):
            full, much = (grids[n](x, 50, at=at) for n in ("numbers", "shown"))
            part, less = (grids[n](x, 50, at=at) for n in ("numbers4", "shown4"))
            assert full == pytest.approx(300) and less == pytest.approx(much) and part == pytest.approx(300 * much)


@needs_daemon
def test_a_mac_takes_these_paints_over_a_whole_frame(tmp_path, runtime) -> None:  # noqa: F811
    """The build says so of a shader that a Mac may refuse there, by the most that a pixel could take (cpp/shaderc `Work::kAdvised`)."""
    scene = P.Scene()
    plane = P.Field.from_samples(1, dict(heat=np.ones((2, 9, 9)), velocity=np.zeros((2, 9, 9, 2))), y=(-80, 80), x=(-160, 160))
    line = P.Field(np.arange(5.), x=(0, 1))
    scene.add(P.WorldMap(ground=P.FieldPaint(plane["heat"], shown=plane["heat"], color_range=(0, 1))),
              *(P.Square(fill_color=P.FieldPaint(f), fill_opacity=1) for f in (plane["heat"], line)))
    assert P.run(scene, ["--build", "--out", str(tmp_path / "out")], script=tmp_path / "s.py") in (None, 0)
    [build] = json.loads((tmp_path / "out" / "report.json").read_text())["jobs"]
    assert build["ok"] and not build["diagnostics"]
