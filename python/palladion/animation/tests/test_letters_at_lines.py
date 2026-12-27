"""One letter of an equation or a text at a line of the script, after a play has moved the whole or changed its shape."""

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError

from .ink import corners, ink, run
from .test_transform_typeset_build import daemon, release  # noqa: F401 (fixtures)


def equation():
    return P.MathTex("x", "+", "y"), P.MathTex("a", "=", "y").shift(P.UP)


def text():
    return P.Text("abc"), P.Text("xyz").shift(P.UP)


@pytest.mark.parametrize("made", (equation, text))
@pytest.mark.parametrize("changed", (False, True))
@pytest.mark.parametrize("edit, does", (
    (lambda x: x.scale(2), lambda q, m: m + 2 * (q - m)), (lambda x: x.shift(P.UP), lambda q, m: q + (0, 1)),
    (lambda x: x.rotate(np.pi / 2), lambda q, m: m + (q - m)[:, ::-1] * (-1, 1))))
def test_a_letter_is_sized_turned_and_moved_at_a_line(release, pld_ir, tmp_path, made, changed, edit, does) -> None:
    def drawn(edited):
        s, (a, b) = P.Scene(fps=10), made()
        s.add(a)
        s.play(P.Transform(a, b) if changed else a.animate.shift(P.RIGHT), run_time=.2)
        (edit if edited else lambda x: x.shift(1e-7 * P.UP))(a[0])  # (either way each letter is drawn by itself)
        s.wait(.1)
        ev = run(s, tmp_path, pld_ir)
        return [np.asarray(p)[:, :2] for _, p, _ in ink(ev, len(ev.frames) - 1, a)]

    was, now = drawn(False), drawn(True)
    assert len(was) == len(now) == 3
    first = min(range(3), key=lambda k: was[k][:, 0].min())
    for k, (p, q) in enumerate(zip(was, now, strict=True)):
        box = corners(np.c_[p, 0 * p[:, 0]])[:, :2]
        assert np.allclose(q, does(p, box.mean(0)) if k == first else p, atol=1e-5)


@pytest.mark.parametrize("made", (equation, text))
def test_where_a_letter_lies_is_not_read_as_it_was_before_the_whole_became_another(release, made) -> None:
    s, (a, b) = P.Scene(fps=10), made()
    s.add(a)
    s.play(P.Transform(a, b), run_time=.2)
    assert np.allclose(a.get_center(), b.get_center())
    for read in (lambda: a[0].get_center(), lambda: a[2].width, lambda: a[2].get_fill_color()):
        with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
            read()


@pytest.mark.parametrize("made", (equation, text))
def test_the_whole_is_not_read_as_it_was_before_a_letter_of_what_it_became_moved(release, made) -> None:
    s, (a, b) = P.Scene(fps=10), made()
    s.add(a)
    s.play(P.Transform(a, b), run_time=.2)
    s.play(a[0].animate.shift(P.UP), run_time=.2)
    with pytest.raises(DiagnosticError, match="acts on a part of"):
        a.get_center()
