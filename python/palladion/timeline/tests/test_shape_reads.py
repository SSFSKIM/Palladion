"""What a line reads of an object after a play in which it changed its shape while other animations moved, turned, sized
or painted it: where the film has it, or a refusal."""

import random

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError


class Cast:
    """Random objects, each outline with a key of its own."""

    def __init__(self, rng):
        self.rng, self.n = rng, 0

    def outline(self):
        r = self.rng
        self.n += 1
        make = r.choice([lambda k: P.Square(r.uniform(.3, 1.5), key=k), lambda k: P.Triangle(key=k), lambda k: P.Star(key=k),
                         lambda k: P.Rectangle(width=r.uniform(.3, 2), height=.5, key=k)])
        return make(f"k{self.n}").shift((r.uniform(-2, 2), r.uniform(-2, 2), 0)).rotate(r.choice([0, r.uniform(-2, 2)]))

    def thing(self):
        return self.outline() if self.rng.random() < .6 else P.VGroup(*[self.outline() for _ in range(self.rng.randint(1, 3))])


def edit(r, x):
    kw = {"run_time": r.choice([.5, 1.]), "rate_func": r.choice([R.linear, R.smooth])}
    p, s = (r.uniform(-2, 2), r.uniform(-2, 2), 0), r.uniform(.5, 2)
    return r.choice([
        lambda: x.animate(**kw).shift(p), lambda: x.animate(**kw).scale(s), lambda: x.animate(**kw).rotate(s),
        lambda: P.Rotate(x, s, **kw), lambda: x.animate(**kw).scale(s, about_point=p),
        lambda: P.Rotate(x, s, about_point=p, **kw), lambda: x.animate(**kw).move_to(p),
        lambda: x.animate(**kw).to_edge(P.UP), lambda: x.animate(**kw).shift(p).scale(s), lambda: x.animate(**kw).set_width(s),
        lambda: x.animate(**kw).set_color(P.RED)])()


def drawn_box(ev, handles) -> np.ndarray:
    """The box of what the last frame draws of `handles`, by the ends of its curves."""
    keys = {m.node.key for h in handles for m in h.get_family() if m.node is not None}
    mine, up, ends = set(), {-1: True}, []
    for i, n in enumerate(ev.nodes):
        if n.get("key") in keys or n["parent"] in mine:
            mine.add(i)
        f = ev.frames[len(ev.frames) - 1][str(n["id"])]
        up[i] = f["visible"] and up[n["parent"]]
        g = f.get("geometry", {})
        if i in mine and up[i] and g.get("kind") in ("Path", "PathResource") and (g["kind"] != "Path" or g["verbs"]):
            ends.append(ev.points_of(f).reshape(-1, 4, 3)[:, [0, 3], :2].reshape(-1, 2))
    z = np.concatenate(ends)
    return np.array([*z.min(0), *z.max(0)])


def box(h) -> np.ndarray:
    return np.array([*h.get_corner(P.DL)[:2], *h.get_corner(P.UR)[:2]], float)


@pytest.mark.parametrize("change", [P.Transform, P.ReplacementTransform])
def test_a_read_after_a_shape_changed_beside_other_plays_is_what_is_drawn(change, pld_ir, tmp_path) -> None:  # noqa: F811
    answered = 0
    for seed in range(40):
        rng = random.Random(seed)
        cast, s = Cast(rng), P.Scene(fps=10)
        a, b, c = cast.thing(), cast.thing(), cast.outline()
        whole = P.VGroup(a, c) if rng.random() < .5 else None
        s.add(whole or a)
        plays = [change(a, b, run_time=rng.choice([.5, 1.])),
                 *[edit(rng, rng.choice([a, whole or a])) for _ in range(rng.choice([1, 1, 2]))]]
        rng.shuffle(plays)
        s.play(*plays)
        now, said = b if change is P.ReplacementTransform else a, []
        for asked, holds in ((now, [now]), *(((whole, [now, c]), (c, [c])) if whole else ())):
            try:
                said.append((box(asked), holds))
            except DiagnosticError:  # it reads what nothing here knows, and says so
                continue
        s.wait(.2)
        try:
            ev = Evaluated(pld_ir, s, tmp_path, name=f"s{seed}")
        except DiagnosticError:  # two plays that take one thing to two places
            continue
        for at, holds in said:
            np.testing.assert_allclose(at, drawn_box(ev, holds), atol=1e-6, err_msg=f"seed {seed}")
        answered += len(said)
    assert answered >= 12


def test_a_label_put_beside_what_moved_as_it_changed_shape_is_there(pld_ir, tmp_path) -> None:  # noqa: F811
    """The plainest of these: the read is the target's place and the shift."""
    for change in (P.Transform, P.ReplacementTransform):
        s = P.Scene(fps=10)
        a, b = P.Square(1.), P.Circle(1.).shift(2 * P.RIGHT)
        s.add(a)
        s.play(change(a, b), a.animate.shift(P.UP))
        np.testing.assert_allclose((a if change is P.Transform else b).get_center(), (2, 1, 0), atol=1e-9)


@pytest.mark.parametrize("change", [P.ReplacementTransform, P.FadeTransform, P.TransformMatchingShapes, P.TransformFromCopy, P.Transform])
@pytest.mark.parametrize("arc, start", [(0, 0.), (0, .4), (2., .4)])
def test_a_label_goes_to_where_a_target_will_stand_from_the_start_or_later(change, arc, start, pld_ir, tmp_path) -> None:  # noqa: F811
    if arc and change is not P.ReplacementTransform:
        return
    s = P.Scene(fps=10)
    a, label = P.Circle(1.).shift(2 * P.LEFT), P.Triangle(key="label").scale(.2)
    b = P.VGroup(P.Square(.5), P.Circle(.3).next_to((.4, 0, 0), P.RIGHT)).move_to((3, 1, 0))
    s.add(a, label)
    shape = change(a, b, **({"path_arc": arc} if arc else {}))
    s.play(shape, label.animate.next_to(b, P.UP).at(shape.start + start))
    s.wait(.2)
    at = drawn_box(Evaluated(pld_ir, s, tmp_path), [label])
    np.testing.assert_allclose(((at[0] + at[2]) / 2, at[1]), (3, 1.3 + P.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER), atol=1e-9)


def test_a_group_sized_between_two_changes_on_one_line_goes_by_the_first(pld_ir, tmp_path) -> None:  # noqa: F811
    a, b, s = P.Square(1., key="a").shift(2 * P.LEFT), P.Square(1., key="b").shift(P.RIGHT), P.Scene(fps=10)
    g = P.VGroup(a, b)
    s.add(g)
    s.wait(.1)
    b.become(P.Square(1.).shift(3 * P.RIGHT))
    g.scale(2)  # about (.5, 0)
    b.become(P.Square(1.).shift(5 * P.RIGHT))
    s.wait(.1)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(drawn_box(ev, [a]), (-5.5, -1, -3.5, 1), atol=1e-6)
    np.testing.assert_allclose(drawn_box(ev, [b]), (4.5, -.5, 5.5, .5), atol=1e-6)
