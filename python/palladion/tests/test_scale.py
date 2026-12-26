"""One scale from value to colour: what an author writes of it, what everything that wears it shows at each moment, and what is
refused at the line; and chance in a formula."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated
from palladion.core.tests.test_paints import nodes_of
from palladion.rate.tests.conftest import pld_ir_exe  # noqa: F401
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.palettes import PALETTES

LIGHT = np.array([[4.0767416621, -3.3077115913, .2309699292], [-1.2684380046, 2.6097574011, -.3413193965], [-.0041960863, -.7034186147, 1.7076147010]])


def ink(v):
    v = np.clip(v, 0, 1)
    return np.where(v <= .0031308, 12.92 * v, 1.055 * v ** (1 / 2.4) - .055)


def light(c):
    c = np.asarray(c, float)
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def mixed(stops, t, mix="oklab"):
    """The colour at place `t` among (colour, place) stops, by Ottosson's page alone."""
    t = min(max(t, 0), 1)
    k = max([i for i, (_, p) in enumerate(stops) if p <= t], default=0)
    (a, p), (b, q) = stops[k], stops[min(k + 1, len(stops) - 1)]
    s = (t - p) / (q - p) if q > p and t > p else 0
    if mix == "srgb":
        return np.array(a) + s * (np.array(b) - a)
    if mix == "linear":
        return ink(light(a) + s * (light(b) - light(a)))
    cones = np.linalg.inv(LIGHT)  # the page's other matrix is this one's inverse, to the digits it prints
    lab = lambda c: np.cbrt(cones @ light(c))
    return ink(LIGHT @ (lab(a) + s * (lab(b) - lab(a))) ** 3)  # OKLab is linear in the cones' cube roots


def built(scene, tmp_path, pld_ir_exe) -> Evaluated:
    return Evaluated(pld_ir_exe, scene, tmp_path)


def refused(match: str, code: str = "SCALE_INVALID"):
    return pytest.raises(DiagnosticError, match=f"(?s){code}.*{match}")


@pytest.mark.parametrize("name", PALETTES)
@pytest.mark.parametrize("log", (False, True))
def test_a_value_has_the_colour_of_its_place(name, log) -> None:
    scale = P.ColorScale(name, (1, 100), log=log)
    for v in (-3, .5, 1, 2, 9.99, 10, 50, 99, 100, 1e6):
        t = (math.log(v) / math.log(100) if v > 0 else None) if log else (v - 1) / 99
        got = scale.node.at(v, 1.0, 100.0)
        if t is None:
            assert np.isnan(got[:3]).all() and got[3] == 0
        else:
            assert np.allclose(got[:3], mixed(PALETTES[name], t), atol=2e-7) and got[3] == 1


def test_colours_by_their_values_names_and_steps() -> None:
    assert P.ColorScale({0: P.BLUE, 15: P.WHITE, 40: P.RED}).node.stops == ((tuple(P.BLUE), 0), (tuple(P.WHITE), .375), (tuple(P.RED), 1))
    assert P.ColorScale([(P.BLUE, 0), (P.RED, 40)]).base == (0, 40)
    assert P.ColorScale([P.BLUE, P.WHITE, P.RED], (3, 9)).base == (3, 9)
    assert [p for _, p in P.ColorScale({1: P.BLUE, 10: P.WHITE, 1000: P.RED}, log=True).node.stops] == pytest.approx([0, 1 / 3, 1])
    # Each colour holds up to the next, and the last as far as the one before it.
    steps = P.ColorScale({0: P.BLUE, 10: P.GREEN, 30: P.RED}, held=True)
    assert steps.base == (0, 50) and steps.held
    for v, c in ((-5, P.BLUE), (9.99, P.BLUE), (10, P.GREEN), (29, P.GREEN), (30, P.RED), (80, P.RED)):
        assert np.allclose(steps.node.at(v, *steps.base)[:3], tuple(c)), v
    down = P.ColorScale({0: P.BLUE, 10: P.GREEN, 30: P.RED}, (50, 0), held=True)
    for v, c in ((5, P.BLUE), (11, P.GREEN), (29, P.GREEN), (31, P.RED), (80, P.RED)):
        assert np.allclose(down.node.at(v, *down.base)[:3], tuple(c)), v
    assert P.ColorScale({1: P.BLUE, 10: P.RED}, log=True, held=True).base == (1, 100)
    eight = P.ColorScale("viridis", (0, 8), held=8)
    assert len(eight.node.stops) == 16
    for k in range(8):
        assert np.allclose(eight.node.at(k + .5, 0, 8)[:3], mixed(PALETTES["viridis"], k / 7), atol=2e-7)
    kind = P.ColorScale({"ill": P.RED, "well": P.BLUE, "gone": P.GRAY})
    assert kind.names == ("ill", "well", "gone") and kind.number("gone") == 2 and kind.number(["well", "ill"]).tolist() == [1, 0]
    for k, c in enumerate((P.RED, P.BLUE, P.GRAY)):
        assert np.allclose(kind.node.at(k, *kind.base)[:3], tuple(c))
    assert P.ColorScale("grey", missing=P.RED)(None) == P.RED


def test_what_wears_it_goes_along_with_its_range(tmp_path, pld_ir_exe) -> None:
    scene = P.Scene(fps=10)
    heat = P.ColorScale("inferno", (0, 40))
    x = P.ValueTracker(5)
    log = P.ColorScale("viridis", (1, 1000), log=True, missing=P.GRAY)
    dots = {"moving": P.Dot(key="moving", color=heat(x.value)), "still": P.Dot(key="still", color=heat(20)),
            "of_time": P.Dot(key="of_time", color=heat(40 * P.time())), "by_ratio": P.Dot(key="by_ratio", color=log(x.value * 10)),
            "none": P.Dot(key="none", color=log(-x.value))}
    twin = dots["moving"].copy()
    scene.add(*dots.values(), twin)
    scene.play(heat.animate(rate_func=P.linear).set(range=(0, 60)), x.animate(rate_func=P.linear).set_value(30), run_time=1)
    ev = built(scene, tmp_path, pld_ir_exe)
    for f in range(0, 10, 3):
        s = f / 10
        v, high = 5 + 25 * s, 40 + 20 * s
        want = {"moving": mixed(PALETTES["inferno"], v / high), "still": mixed(PALETTES["inferno"], 20 / high),
                "of_time": mixed(PALETTES["inferno"], 40 * s / high), "by_ratio": mixed(PALETTES["viridis"], math.log(10 * v) / math.log(1000)),
                "none": np.array(P.GRAY)}
        for k, c in want.items():
            assert np.allclose(ev.prop(k, "fill_color", f), c, atol=1e-6), (k, f)


def surfaces(scene) -> tuple:
    nodes, out = nodes_of(scene), []
    for i, n in enumerate(nodes):
        if n.KindType() == fb.NodeKind.Surface:
            s = fb.Surface()
            s.Init(n.Kind().Bytes, n.Kind().Pos)
            out.append(s)
    return nodes, out


def test_a_surface_wears_it_and_nothing_else_of_its_own() -> None:
    heat = P.ColorScale("inferno", (0, 40), missing=P.PINK)
    ground = P.ParametricSurface(lambda u, v: (u, v, u * v), palette=heat)
    mesh = P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)], color_by=[1, 2, 3], palette=heat)
    scene = P.Scene()
    scene.add(ground, mesh)
    scene.play(heat.animate.set(range=(0, 60)))
    nodes, (a, b) = surfaces(scene)
    at = a.ColorBy().Scale()
    assert nodes[at].KindType() == fb.NodeKind.ColorScale and b.ColorBy().Scale() == at
    assert (a.ColorBy().Value(), b.ColorBy().Value()) == (fb.SurfaceValue.Z, fb.SurfaceValue.Vertex)
    assert a.ColorBy().PaletteLength() == 0 and not a.ColorBy().Automatic()
    assert ground.color_by == "height"
    once = P.ParametricSurface(lambda u, v: (u, v, u * v), palette=heat)
    once.set_fill(P.RED)
    assert once.node.color_scale is None and once.get_fill_color() == P.RED


def test_a_copy_of_a_group_has_a_scale_of_its_own_where_the_group_has_it(tmp_path, pld_ir_exe) -> None:
    scene = P.Scene(fps=10)
    heat = P.ColorScale("inferno", (0, 40))
    dot, ground = P.Dot(color=heat(20)), P.ParametricSurface(lambda u, v: (u, v, 0), color_by="x", palette=heat)
    one = P.Group(dot, ground)
    one.add(heat)
    other = one.copy()
    beside = P.Group(P.Dot(color=heat(20))).copy()  # which has none: it goes along with the one there is
    dot.node.key, other[0].node.key, beside[0].node.key = "a", "b", "c"
    scene.add(one, other, beside)
    scene.play(other.trackers[0].animate.set(range=(0, 80)), run_time=1)
    scene.wait(.5)
    ev = built(scene, tmp_path, pld_ir_exe)
    for key, high in (("a", 40), ("b", 80), ("c", 40)):
        assert np.allclose(ev.prop(key, "fill_color", 12), mixed(PALETTES["inferno"], 20 / high), atol=1e-6), key
    assert other[1].node.color_scale is other.trackers[0].node is not heat.node
    alone = heat.copy()
    assert alone.base == (0, 40) and alone.node is not heat.node and alone(None) if alone.missing else True


def test_rows_read_it(tmp_path, pld_ir_exe) -> None:
    heat = P.ColorScale("magma", (0, 10))
    kind = P.ColorScale({"ill": P.RED, "well": P.BLUE})
    rows = P.Rows(place=[(k, 0, 0) for k in range(4)], heat=[0, 3, 7, 12], state=kind.number(["ill", "well", "well", "ill"]),
                  tint=lambda r: heat(r.heat))
    scene = P.Scene(fps=10)
    scene.add(P.Copies(lambda r: P.Sphere(color=heat(r.heat)), rows), P.Copies(lambda r: P.Cube(color=kind(r.state)), rows),
              P.Dot(key="third", color=heat(rows[2].heat)), P.Dot(key="tint", color=rows[2].tint))
    scene.play(heat.animate(rate_func=P.linear).set(range=(0, 20)), run_time=1)
    assert sum(n.KindType() == fb.NodeKind.ColorScale for n in nodes_of(scene)) == 2
    ev = built(scene, tmp_path, pld_ir_exe)
    for key in ("third", "tint"):
        assert np.allclose(ev.prop(key, "fill_color", 5), mixed(PALETTES["magma"], 7 / 15), atol=1e-6)


def test_a_range_that_follows_values_and_one_set_before_the_film(tmp_path, pld_ir_exe) -> None:
    scene = P.Scene(fps=10)
    top = P.ValueTracker(40)
    heat = P.ColorScale("inferno", (0, top.value))
    cold = P.ColorScale("inferno")
    assert cold.set(range=(0, 50)) is cold and cold.base == (0, 50)
    scene.add(P.Dot(key="a", color=heat(20)), P.Dot(key="b", color=cold(20)))
    scene.play(top.animate(rate_func=P.linear).set_value(80), run_time=1)
    ev = built(scene, tmp_path, pld_ir_exe)
    assert np.allclose(ev.prop("a", "fill_color", 5), mixed(PALETTES["inferno"], 20 / 60), atol=1e-6)
    assert np.allclose(ev.prop("b", "fill_color", 5), mixed(PALETTES["inferno"], 20 / 50), atol=1e-6)


def test_a_step_reads_the_colour_of_its_frame(tmp_path, pld_ir_exe) -> None:
    scene = P.Scene(fps=10)
    heat = P.ColorScale("inferno", (0, 40))
    x = P.ValueTracker(0)
    dot = P.Dot(key="d")
    dot.add_updater(lambda m: m.set_color(heat(x.get_value())))
    scene.add(dot)
    scene.play(x.animate(rate_func=P.linear).set_value(40), run_time=1)
    ev = built(scene, tmp_path, pld_ir_exe)
    assert np.allclose(ev.prop("d", "fill_color", 5), mixed(PALETTES["inferno"], .5), atol=1e-6)


@pytest.mark.parametrize("at, ends, log", [
    ([0, 5], (0, 25), False), ([0, 3, 7], (0, 11), False), ([0, .1, .3, .7], (0, 1), False), ([0, 100000, 700000], (0, 1e6), False),
    ([1, 10, 100], (1, 1000), True), ([-100, -3, -1.7], (-100, -1), True), ([0, 5, 12], (25, 0), False)])
def test_the_value_a_colour_is_put_at_has_it_whoever_asks(at, ends, log, tmp_path, pld_ir_exe) -> None:
    inks = [P.ManimColor(c) for c in ("#e62020", "#20c040", "#3050f0", "#f0d040")]
    scale = P.ColorScale(dict(zip(at, inks)), ends, held=True, log=log)
    x = P.ValueTracker(0)
    scene = P.Scene(fps=10)
    asked = {}
    for k, v in enumerate(at):
        before = float(np.nextafter(np.float32(v), np.float32(-1e30)))  # each colour holds from its value up to the next
        asked[f"at{k}"], asked[f"before{k}"] = (v, inks[k]), (before, inks[max(k - 1, 0)])
    rows = P.Rows(v=np.array([v for v, _ in asked.values()]))
    for k, (name, (v, _)) in enumerate(asked.items()):
        scene.add(P.Dot(key=name, color=scale(v)), P.Dot(key=f"row {name}", color=scale(rows[k].v)), P.Dot(key=f"live {name}", color=scale(v + 0 * x.value)))
    scene.wait(.1)
    ev = built(scene, tmp_path, pld_ir_exe)
    for name, (v, want) in asked.items():
        assert np.allclose(tuple(scale.node.at(v, *scale.base))[:3], tuple(want), atol=1e-6), (name, v)
        for key in (name, f"row {name}", f"live {name}"):
            assert np.allclose(ev.prop(key, "fill_color", 0), tuple(want), atol=1e-6), (key, v)


def test_a_hole_in_the_data_has_the_colour_of_what_is_missing(tmp_path, pld_ir_exe) -> None:
    heat, bare = P.ColorScale("inferno", (0, 4), missing=P.PINK), P.ColorScale("inferno", (0, 4))
    corners = [(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]
    whole = P.Mesh(*corners, color_by=[1, np.nan, 3], palette=heat)
    assert np.isnan(whole.node.values).tolist() == [False, True, False] == np.isnan(P.Mesh(*corners, color_by=[1, None, 3], palette=heat).node.values).tolist()
    for palette in (bare, "inferno", None):
        with refused("vertex 1 has no number.*missing=P.GRAY", "SURFACE_COLOR_INVALID"):
            P.Mesh(*corners, color_by=[1, np.nan, 3], palette=palette)
    with refused("not finite", "MESH_INVALID|INVALID"):
        P.Mesh(*corners, color_by=[1, np.inf, 3], palette=heat)
    rows = P.Rows(place=[(k, 0, 0) for k in range(3)], depth=[1, np.nan, 3], wind=np.array([[1, 2], [np.nan, 3], [4, 5.]]), tint=lambda r: heat(r.depth))
    scene = P.Scene(fps=10)
    scene.add(whole, P.Copies(lambda r: P.Sphere(color=heat(r.depth)), rows), *(P.Dot(key=f"{k}", color=heat(rows[k].depth)) for k in range(3)),
              P.Dot(key="tint", color=rows[1].tint), *(P.Dot(key=f"wind{k}", color=heat(rows[1].wind[k])) for k in range(2)))
    scene.wait(.1)
    ev = built(scene, tmp_path, pld_ir_exe)
    for key, want in (("0", mixed(PALETTES["inferno"], 1 / 4)), ("1", P.PINK), ("2", mixed(PALETTES["inferno"], 3 / 4)), ("tint", P.PINK), ("wind0", P.PINK),
                      ("wind1", mixed(PALETTES["inferno"], 3 / 4))):
        assert np.allclose(ev.prop(key, "fill_color", 0), tuple(want), atol=1e-6), key
    assert rows.columns() == ["place", "tint", "depth", "wind"] or set(rows.columns()) == {"place", "tint", "depth", "wind"}
    with refused("some of whose rows have no value.*missing=P.GRAY"):
        P.Copies(lambda r: P.Sphere(color=bare(r.depth)), rows)
    for name, a, says in (("size", [1, np.nan], "needs its size"), ("place", [(0, 0, 0), (0, np.nan, 0)], "needs its place"), ("depth", [1, np.inf], "row 1 has inf")):
        with refused(says, "TABLE_INVALID"):
            P.Rows(**{name: a})
    with refused("there=np.isfinite", "TABLE_INVALID"):
        P.Rows.from_samples(10, dict(depth=[[1, 2], [3, np.nan]]))


def test_a_value_too_large_to_be_one_is_none(tmp_path, pld_ir_exe) -> None:
    heat = P.ColorScale("inferno", (0, 4), missing=P.PINK)
    x = P.ValueTracker(2)
    scene = P.Scene(fps=10)
    scene.add(P.Dot(key="large", color=heat(x.value * 1e30)), P.Dot(key="endless", color=heat(x.value / 0.0)), P.Dot(key="beyond", color=heat(x.value * 1e20)))
    scene.wait(.1)
    ev = built(scene, tmp_path, pld_ir_exe)
    assert np.allclose([ev.prop(k, "fill_color", 0) for k in ("large", "endless")], tuple(P.PINK), atol=1e-6)
    assert np.allclose(ev.prop("beyond", "fill_color", 0), mixed(PALETTES["inferno"], 1), atol=1e-6)


def test_what_is_not_a_scale_is_refused_where_it_is_written() -> None:
    heat, kind = P.ColorScale("inferno", (0, 40)), P.ColorScale({"ill": P.RED, "well": P.BLUE})
    x = P.ValueTracker(2)
    f = lambda u, v: (u, v, 0)
    for match, says in (
        ("no palette 'infernal'", lambda: P.ColorScale("infernal")),
        ("two values that differ", lambda: P.ColorScale("inferno", (3, 3))),
        ("no 0 in it", lambda: P.ColorScale("inferno", (0, 3), log=True)),
        ("both ends are above 0", lambda: P.ColorScale("inferno", (-1, 3), log=True)),
        ("as two numbers", lambda: P.ColorScale("inferno", 3)),
        ("finite", lambda: P.ColorScale("inferno", (0, math.inf))),
        ("held=8", lambda: P.ColorScale("inferno", held=True)),
        ("held=True", lambda: P.ColorScale({0: P.RED, 1: P.BLUE}, held=3)),
        ("1 or more", lambda: P.ColorScale("inferno", held=0)),
        ("1 or more", lambda: P.ColorScale("inferno", held=-2)),
        ("widen the range", lambda: P.ColorScale({0: P.RED, 9: P.BLUE}, (0, 5))),
        ("between two numbers", lambda: P.ColorScale({0: P.RED, 9: P.BLUE}, (0, x.value))),
        ("has no range|have no range", lambda: P.ColorScale({"a": P.RED}, (0, 5))),
        ("all of them names", lambda: P.ColorScale({"a": P.RED, 3: P.BLUE})),
        ("lets light through", lambda: P.ColorScale([P.RED, P.ManimColor([1, 0, 0, .5])])),
        ("stand still", lambda: P.ColorScale([P.RED, P.interpolate_color(P.RED, P.BLUE, x.value)])),
        ("a palette's name", lambda: P.ColorScale(P.RED)),
        ("which is no value.*missing=", lambda: heat(math.nan)),
        ("its `.value`", lambda: heat(x)),
        ("for v in values", lambda: heat([1, 2])),
        ("no 'sick': it has 'ill', 'well'", lambda: kind("sick")),
        ("values and no names", lambda: heat.number("ill")),
        ("no range to change", lambda: kind.set(range=(0, 3))),
        ("range of two values", lambda: heat.increment_value(3)),
        ("stands still", lambda: heat.set(log=True)),
        ("stands still", lambda: setattr(heat, "missing", P.RED)),
        ("the range of its own", lambda: P.ParametricSurface(f, palette=heat, color_range=(0, 3))),
    ):
        with refused(match, "INVALID"):
            says()


def test_chance_is_the_shaders_and_holds_still(tmp_path, pld_ir_exe) -> None:
    n = 100_000
    a = np.array([X._random(4, (k,)) for k in range(n)])
    assert a.min() >= 0 and a.max() < 1 and len(np.unique(a)) > .99 * n
    counts = np.histogram(a, 100, (0, 1))[0]
    assert ((counts - n / 100) ** 2 / (n / 100)).sum() < 150  # chi squared of 99, once in a thousand
    for lag in (1, 2, 7, 100):
        assert abs(np.corrcoef(a[:-lag], a[lag:])[0, 1]) < .015
    assert float(X.random(4, 3)) == X._random(4, (3,)) and float(X.random(4, 3, 5)) == X._random(4, (3, 5)) != float(X.random(4, 5, 3))
    assert float(X.random(5, 3)) != float(X.random(4, 3))
    scene = P.Scene(fps=10)
    k = P.ValueTracker(0)
    scene.add(P.Dot(key="a").move_to((X.random(4, X.floor(k.value)), X.random(4, 7, k.value), 0)))
    scene.play(k.animate(rate_func=P.linear).set_value(10), run_time=1)
    ev = built(scene, tmp_path, pld_ir_exe)
    for f in range(10):
        assert ev.prop("a", "translation", f)[:2] == [float(X.random(4, f)), float(X.random(4, 7, f))]
    for match, says in (("whole number", lambda: X.random(1.5, 3)), ("whole number", lambda: X.random(-1, 3)), ("whole numbers, `random", lambda: X.random(4)),
                        ("X.floor", lambda: X.random(4, 2.5)), ("not of 4", lambda: X.random(4, 1, 2, 3, 4)), ("whole number", lambda: X.random(k.value, 3))):
        with pytest.raises(ValueError, match=match):
            says()
