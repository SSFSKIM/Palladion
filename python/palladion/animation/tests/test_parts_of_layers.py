"""What follows another part of the layer that holds it goes along with the layer once, however that is moved."""

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError

LINEAR = {"rate_func": R.linear}


def corner(x=0., **kw):
    return P.Polygon((x, 0, 0), (x + 2, 0, 0), (x, 1, 0), **kw)


def box(ev, layer: str, key: str, f: int) -> np.ndarray:
    """The box of `key` in frame `f`, with what the layer has made since the start taken back: its part `ref` stands in it."""
    now, start = (np.c_[ev.points(layer + "ref", i)[:, :2], np.ones(len(ev.points(layer + "ref", i)))] for i in (f, 0))
    back = np.linalg.lstsq(now, start, rcond=None)[0]
    p = ev.points(layer + key, f)[:, :2]
    p = np.c_[p, np.ones(len(p))] @ back
    return np.array([p[:, :2].min(0), p[:, :2].max(0)])


WORDS = {"next_to": (lambda x, a: x.next_to(a, P.RIGHT, buff=.1), lambda b, m: (b[1][0] + .2, b.mean(0)[1])),
         "move_to": (lambda x, a: x.move_to(a), lambda b, m: b.mean(0)),
         "set_x": (lambda x, a: x.set_x(a.live.get_x()), lambda b, m: (b.mean(0)[0], m[1])),
         "a value": (lambda x, a: x.move_to(a.live.get_right() + .5 * P.UP), lambda b, m: (b[1][0], b.mean(0)[1] + .5))}
HELD = {"a layer": lambda a, x, ref: P.Layer(a, x, ref), "a layer in it": lambda a, x, ref: P.Layer(P.Layer(a, ref), x),
        "a layer that holds it": lambda a, x, ref: P.Layer(P.Layer(a, x), ref), "a group": lambda a, x, ref: P.Layer(P.VGroup(a, corner(5)), x, ref)}
MOVES = {"shift": lambda s, L, v: L.animate.shift(P.RIGHT + P.UP), "rotate": lambda s, L, v: L.animate.rotate(1.),
         "scale": lambda s, L, v: L.animate.scale(2), "stretch": lambda s, L, v: L.animate.stretch(2, 0),
         "move_to": lambda s, L, v: L.animate.move_to((1, 1, 0)), "at a line": lambda s, L, v: L.rotate(1.).shift(P.UP) and None,
         "by a value": lambda s, L, v: L.always.rotate(v.get_value()) and None}


@pytest.mark.parametrize("order", ("first", "after a play"))
@pytest.mark.parametrize("held", HELD)
def test_it_goes_along_once(pld_ir, tmp_path, held, order) -> None:
    s, v, its = P.Scene(fps=10), P.ValueTracker(0.), []
    s.add(v)
    for word in WORDS:
        for move in MOVES:
            name = f"{word}, {move}, "
            a, x = corner(key=name + "a"), P.Square(.2, key=name + "x").shift(2 * P.DOWN)
            L = HELD[held](a, x, corner(3, key=name + "ref"))
            s.add(L)
            its.append((name, word, move, a, x, L))
    if order != "first":
        s.wait(.1)
    for _, word, _, a, x, _ in its:
        WORDS[word][0](x.always, a)
    if order == "first":
        s.wait(.1)
    plays = [m.set_run_time(.3) if hasattr(m, "set_run_time") else m for _, _, move, _, _, L in its if (m := MOVES[move](s, L, v)) is not None]
    s.play(*plays, v.animate.set_value(1), run_time=.3)
    s.play(*(a.animate.shift(P.UP).scale(.5) for *_, a, _, _ in its), run_time=.2)  # and one part of it moves
    s.wait(.1)
    ev, wrong = Evaluated(pld_ir, s, tmp_path), []
    for name, word, *_ in its:
        for f in range(1, len(ev.frames)):
            b, m = box(ev, name, "a", f), box(ev, name, "x", f).mean(0)
            if np.abs(np.subtract(WORDS[word][1](b, m), m)).max() > 2e-5:
                wrong.append((name, f, *np.subtract(WORDS[word][1](b, m), m).round(3)))
                break
    assert not wrong


@pytest.mark.parametrize("held", HELD)
def test_a_line_between_two_parts_goes_along_once(pld_ir, tmp_path, held) -> None:
    s, v, its = P.Scene(fps=10), P.ValueTracker(0.), []
    s.add(v)
    for move in MOVES:
        a, ref = corner(key=move + "a"), corner(3, key=move + "ref")
        L = HELD[held](a, P.Line(a.live.get_center(), ref.live.get_center(), key=move + "x"), ref)
        s.add(L)
        its.append((move, a, L))
    s.wait(.1)
    s.play(*(m for move, _, L in its if (m := MOVES[move](s, L, v)) is not None), v.animate.set_value(1), run_time=.3)
    s.play(*(a.animate.shift(P.UP).scale(.5) for _, a, _ in its), run_time=.2)
    s.wait(.1)
    ev, wrong = Evaluated(pld_ir, s, tmp_path), []
    for move, *_ in its:
        for f in range(1, len(ev.frames)):
            ends = [box(ev, move, k, f).mean(0) for k in ("a", "ref")]
            if np.abs(np.sort(ends, axis=0) - box(ev, move, "x", f)).max() > 2e-5:
                wrong.append((move, f))
                break
    assert not wrong


def film(word=lambda x, a: x.next_to(a, P.RIGHT, buff=.1)):
    s, a, x, ref = P.Scene(fps=10), corner(key="a"), P.Square(.2, key="x").shift(2 * P.DOWN), corner(3, key="ref")
    s.add(L := P.Layer(a, x, ref))
    return s, a, x, L, word


def test_what_leaves_the_layer_follows_in_the_scene_again(pld_ir, tmp_path) -> None:
    s, a, x, L, word = film()
    word(x.always, a)
    L.shift(P.UP)
    L.remove(x)
    s.add(x)
    L.shift(P.RIGHT)
    s.play(a.animate.shift(P.UP), run_time=.3)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(1, len(ev.frames)):
        b, m = (np.array([p.min(0), p.max(0)]) for p in (ev.points(k, f)[:, :2] for k in "ax"))
        np.testing.assert_allclose(m.mean(0), (b[1][0] + .2, b.mean(0)[1]), atol=2e-5)


def test_a_copy_of_the_layer_goes_by_its_own_part(pld_ir, tmp_path) -> None:
    s, a, x, L, word = film()
    word(x.always, a)
    L.rotate(.5)
    M = L.copy()
    for m, k in zip(M, "axr"):
        m.node.key = "2" + k
    s.add(M.shift(3 * P.UP))
    s.play(M.animate.rotate(-.5), M[0].animate.shift(P.UP), run_time=.3)
    ev = Evaluated(pld_ir, s, tmp_path)
    f = len(ev.frames) - 1
    b, m = (np.array([p.min(0), p.max(0)]) for p in (ev.points(k, f)[:, :2] for k in ("2a", "2x")))
    np.testing.assert_allclose(m.mean(0), (b[1][0] + .2, b.mean(0)[1]), atol=2e-5)


def test_the_script_reads_it_where_the_film_has_it(pld_ir, tmp_path) -> None:
    s, a, x, L, word = film()
    s.wait(.1)
    word(x.always, a)
    s.play(L.animate.rotate(1.), run_time=.2)
    s.play(a.animate.shift(P.UP), run_time=.2)
    said = P.Dot(x.get_center(), key="said")
    s.add(said)
    s.wait(.1)
    ev = Evaluated(pld_ir, s, tmp_path)
    p, q = (ev.points(k, len(ev.frames) - 1)[:, :2] for k in ("x", "said"))
    np.testing.assert_allclose((p.min(0) + p.max(0)) / 2, (q.min(0) + q.max(0)) / 2, atol=2e-5)


@pytest.mark.parametrize("turned", ("made so", "by a play"))
def test_a_box_said_in_a_turned_layer_cannot_go_with_it(turned) -> None:
    """It lies along the scene's axes. The layer standing still, it is followed there."""
    for moves in (False, True):
        s, a, x, L, word = film()
        s.play(L.animate.rotate(.4)) if turned == "by a play" else L.rotate(.4)
        word(x.always, a)
        if not moves:
            s.wait(.1)
            s.to_wire()
            continue
        with pytest.raises((DiagnosticError, NotImplementedError), match="goes by the box of .*said while the layer was turned.* before the layer is turned"):
            L.shift(P.UP)
            s.wait(.1)
            s.to_wire()


def test_a_place_said_in_a_turned_layer_goes_with_it(pld_ir, tmp_path) -> None:
    """A point is one, however the layer lies."""
    s, a, x, L, _ = film()
    s.play(L.animate.rotate(.4), run_time=.1)
    x.always.move_to(a.live.get_vertices()[1])
    s.play(L.animate.rotate(.6).shift(P.UP), run_time=.3)
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in range(2, len(ev.frames)):
        p, corners = ev.points("x", f)[:, :2], ev.points("a", f)[:, :2]
        assert np.linalg.norm(corners - (p.min(0) + p.max(0)) / 2, axis=1).min() < 2e-5


def test_a_play_that_has_it_go_by_a_part_beside_the_layer_s_move_is_refused() -> None:
    s, a, x, L, word = film()
    s.play(word(x.animate, a.live), L.animate.rotate(1.))
    with pytest.raises(DiagnosticError, match="goes by the place of .*Play one after the other") as e:
        s.to_wire()
    assert e.value.code == "MANIM_FORM_UNSUPPORTED"
    s, a, x, L, word = film()
    s.play(word(x.animate, a.live))
    s.play(L.animate.rotate(1.))
    s.to_wire()
