"""The dvisvgm SVG reader: a locked page's paths in paint order, y up, with exact ink."""

from __future__ import annotations

import dataclasses
from pathlib import Path

import pytest

from palladion.ir import schema_fb as fb
from palladion.tex.dvi_svg import Outline, decode

M, L, Q, C, Z = fb.PathVerb.MoveTo, fb.PathVerb.LineTo, fb.PathVerb.QuadTo, fb.PathVerb.CubicTo, fb.PathVerb.Close
FRAC = Path(__file__).with_name("dvisvgm_frac.svg")  # dvisvgm 3.6, Manim's part groups: sqrt{x^2+1} = a/b


def page(defs: str, body: str) -> bytes:
    return (
        "<?xml version='1.0' encoding='UTF-8'?>\n"
        "<svg version='1.1' xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' "
        "width='10pt' height='10pt' viewBox='0 0 10 10'>\n"
        f"<defs>\n{defs}\n</defs>\n<g id='page1'>\n{body}\n</g>\n</svg>\n"
    ).encode()


def test_use_translates_and_flips_y():
    (o,) = decode(page("<path id='g0-1' d='M1 2L3 2L3 4Z'/>", "<use x='10' y='-5' xlink:href='#g0-1'/>"))
    assert o.verbs == (M, L, L, Z)
    assert o.points == ((11.0, 3.0), (13.0, 3.0), (13.0, 1.0))
    assert o.origin == (10.0, 5.0)
    assert o.ink == (11.0, 1.0, 13.0, 3.0)
    assert o.groups == ("page1",) and o.rule is False


def test_outline_is_immutable():
    (o,) = decode(page("<path id='a' d='M0 0L1 1Z'/>", "<use x='0' y='0' xlink:href='#a'/>"))
    with pytest.raises(dataclasses.FrozenInstanceError):
        o.rule = True  # type: ignore[misc]
    assert isinstance(o, Outline) and isinstance(o.verbs, tuple) and isinstance(o.points, tuple)


def test_rule_is_a_closed_rectangle():
    (o,) = decode(page("", "<rect x='1' y='-3' height='.5' width='4'/>"))
    assert o.rule is True
    assert o.verbs == (M, L, L, L, Z)
    assert o.points == ((1.0, 3.0), (5.0, 3.0), (5.0, 2.5), (1.0, 2.5))
    assert o.origin == (1.0, 3.0)
    assert o.ink == (1.0, 2.5, 5.0, 3.0)


def test_cubic_ink_is_the_curve_extremum_not_the_control_hull():
    # control points reach y=4 but the curve's top is at 3 (t=1/2: 0.125*0 + 0.375*4*2 ... = 3)
    (o,) = decode(page("<path id='a' d='M0 0C0 -4 4 -4 4 0Z'/>", "<use x='0' y='0' xlink:href='#a'/>"))
    assert o.verbs == (M, C, Z)
    x0, y0, x1, y1 = o.ink
    assert (x0, y0, x1) == (0.0, 0.0, 4.0)
    assert y1 == pytest.approx(3.0, abs=1e-12)


def test_quadratic_and_smooth_commands():
    d = "M0 0Q1 -2 2 0T4 0C4 1 5 1 5 0S6 -1 6 0Z"
    (o,) = decode(page(f"<path id='a' d='{d}'/>", "<use x='0' y='0' xlink:href='#a'/>"))
    assert o.verbs == (M, Q, Q, C, C, Z)
    # T reflects (1,-2) about (2,0): control (3,2) in SVG, (3,-2) y up
    assert o.points[3] == (3.0, -2.0)
    # S reflects the previous second control (5,1) about (5,0): (5,-1) in SVG
    assert o.points[8] == (5.0, 1.0)
    assert o.ink[1] == pytest.approx(-1.0) and o.ink[3] == pytest.approx(1.0)


def test_h_v_and_implicit_lines_and_subpaths_close():
    (o,) = decode(page("<path id='a' d='M0 0H2V2L0 2M5 5 6 6'/>", "<use x='0' y='0' xlink:href='#a'/>"))
    assert o.verbs == (M, L, L, L, Z, M, L, Z)
    assert o.points[:4] == ((0.0, 0.0), (2.0, 0.0), (2.0, -2.0), (0.0, -2.0))


def test_dvisvgm_number_syntax():
    (o,) = decode(page("<path id='a' d='M3.716065-3.765878L.398506-1.484433.946451 .109589Z'/>",
                       "<use x='0' y='0' xlink:href='#a'/>"))
    assert o.points == ((3.716065, 3.765878), (0.398506, 1.484433), (0.946451, -0.109589))


def test_paint_order_and_nested_groups():
    svg = page("<path id='a' d='M0 0L1 0L1 1Z'/>",
               "<use x='1' y='0' xlink:href='#a'/><g id='part0'><rect x='0' y='0' width='1' height='1'/>"
               "<g><g id='inner'><use x='2' y='0' xlink:href='#a'/></g></g></g><use x='3' y='0' xlink:href='#a'/>")
    out = decode(svg)
    assert [o.origin[0] for o in out] == [1.0, 0.0, 2.0, 3.0]
    assert [o.groups for o in out] == [("page1",), ("page1", "part0"), ("page1", "part0", "inner"), ("page1",)]
    assert [o.rule for o in out] == [False, True, False, False]


def test_actual_dvisvgm_page():
    out = decode(FRAC.read_bytes())
    # sqrt, x, 2, +, 1, its rule; =, a, fraction bar, b
    assert len(out) == 10
    assert [o.rule for o in out] == [False, True, False, False, False, False, False, False, True, False]
    assert [o.groups for o in out] == [("page1", "part0")] * 6 + [("page1", "part1")] * 4
    x = out[2]
    assert x.origin == (152.706024, 6.833885)
    assert x.points[0] == pytest.approx((152.706024 + 3.327522, 6.833885 + 3.008717))
    for o in out:
        x0, y0, x1, y1 = o.ink
        xs = [p[0] for p in o.points]
        ys = [p[1] for p in o.points]
        assert min(xs) <= x0 <= x1 <= max(xs) and min(ys) <= y0 <= y1 <= max(ys)
        assert o.verbs[0] == M and o.verbs[-1] == Z
    # the whole equation's ink sits inside dvisvgm's exact bounding box (the viewBox), y flipped
    vx, vy, vw, vh = 143.839259, -17.977174, 55.932931, 18.086747
    eps = 1e-5
    assert min(o.ink[0] for o in out) >= vx - eps and max(o.ink[2] for o in out) <= vx + vw + eps
    assert min(o.ink[1] for o in out) >= -(vy + vh) - eps and max(o.ink[3] for o in out) <= -vy + eps
    # --exact-bbox makes the viewBox the ink's bounds, so the extremes meet it
    assert min(o.ink[0] for o in out) == pytest.approx(vx, abs=eps)
    assert max(o.ink[3] for o in out) == pytest.approx(-vy, abs=eps)


@pytest.mark.parametrize("body, defs, needle", [
    ("<g fill='#f00'><use x='0' y='0' xlink:href='#a'/></g>", "", "fill"),
    ("<g transform='rotate(30)'><use x='0' y='0' xlink:href='#a'/></g>", "", "transform"),
    ("<path d='M0 0L1 1Z'/>", "", "path"),
    ("<text x='0' y='0'>a</text>", "", "text"),
    ("<image xlink:href='x.png'/>", "", "image"),
    ("<use x='0' y='0' xlink:href='other.svg#a'/>", "", "other.svg#a"),
    ("<use x='0' y='0' xlink:href='#missing'/>", "", "missing"),
    ("<use x='0' y='0' xlink:href='#b'/>", "<path id='b' d='M0 0l1 1z'/>", "relative"),
    ("<use x='0' y='0' xlink:href='#b'/>", "<path id='b' d='M0 0A1 1 0 0 1 2 2Z'/>", "'A'"),
    ("<use x='0' y='0' xlink:href='#b'/>", "<path id='b' d='M0 0L1e-5 1Z'/>", "e-5"),
    ("<use x='0' y='0' xlink:href='#b'/>", "<path id='b' d='M0 0ZL1 1Z'/>", "after Z"),
    ("<use x='0' y='0' xlink:href='#b'/>", "<path id='b' d='L1 1Z'/>", "before M"),
    ("<use x='0' y='0' xlink:href='#b'/>", "<path id='b' d='M0 0L1Z'/>", "L"),
    ("<use x='0' y='0' xlink:href='#b'/>", "<path id='b' d='M0 0L1 1Z' fill='red'/>", "fill"),
    ("<use x='0' y='0' xlink:href='#b' opacity='.5'/>", "<path id='b' d='M0 0L1 1Z'/>", "opacity"),
    ("<rect x='0' y='0' width='1' height='1' stroke='red'/>", "", "stroke"),
    ("<use x='0' y='0' xlink:href='#c'/>", "<symbol id='c'/>", "symbol"),
])
def test_refuses_unsupported_content(body, defs, needle):
    with pytest.raises(ValueError) as err:
        decode(page(defs + "<path id='a' d='M0 0L1 1Z'/>", body))
    assert needle in str(err.value)


def test_refuses_doctype_and_foreign_root():
    with pytest.raises(ValueError, match="DOCTYPE"):
        decode(b"<?xml version='1.0'?><!DOCTYPE svg [<!ENTITY e SYSTEM 'file:///etc/passwd'>]>"
               b"<svg xmlns='http://www.w3.org/2000/svg'>&e;</svg>")
    with pytest.raises(ValueError, match="svg"):
        decode(b"<html/>")
    with pytest.raises(ValueError):
        decode(b"<svg")


def _sampled_bounds(o: Outline, n: int = 400):
    xs, ys, k, cur = [], [], 0, None
    for v in o.verbs:
        arity = {M: 1, L: 1, Q: 2, C: 3, Z: 0}[v]
        seg = o.points[k:k + arity]
        k += arity
        if v in (Q, C):
            ctrl = (cur,) + seg
            for i in range(n + 1):
                t = i / n
                if v == Q:
                    w = ((1 - t) ** 2, 2 * (1 - t) * t, t * t)
                else:
                    w = ((1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t * t, t ** 3)
                xs.append(sum(wi * p[0] for wi, p in zip(w, ctrl)))
                ys.append(sum(wi * p[1] for wi, p in zip(w, ctrl)))
        if seg:
            cur = seg[-1]
            xs.append(cur[0])
            ys.append(cur[1])
    return min(xs), min(ys), max(xs), max(ys)


def test_ink_matches_dense_sampling_on_the_actual_page():
    for o in decode(FRAC.read_bytes()):
        sx0, sy0, sx1, sy1 = _sampled_bounds(o)
        x0, y0, x1, y1 = o.ink
        # the extrema bound every sample, and sampling at 1/400 comes within a hair of them
        assert x0 <= sx0 + 1e-12 and y0 <= sy0 + 1e-12 and x1 >= sx1 - 1e-12 and y1 >= sy1 - 1e-12
        assert max(sx0 - x0, sy0 - y0, x1 - sx1, y1 - sy1) < 1e-4
