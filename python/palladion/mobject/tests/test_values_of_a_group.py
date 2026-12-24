"""A value belongs to the object it is added to: `girl.add(wave)`, and a copy of her has one of its own."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.animation.updaters import UpdaterRefused


def center(ev, key, frame):
    p = ev.points(key, frame)
    return ((p.min(0) + p.max(0)) / 2)[:2]


def figure(name="arm", out=None):
    """A part that follows the figure's own value in x, and one outside it in y."""
    wave = P.ValueTracker(1.)
    arm = P.Square(1., key=name).shift((wave.value, 0. if out is None else out.value, 0.)).rotate(wave.value)
    girl = P.VGroup(arm, P.Circle(.2))
    girl.add(wave)
    return girl, wave


def named(group, name):
    group[0].node.key = name
    return group


def test_a_value_is_no_part_of_what_it_is_added_to() -> None:
    girl, wave = figure()
    assert girl.trackers == (wave,) and len(girl) == 2 and wave not in girl.submobjects
    assert girl.add(wave).trackers == (wave,) and girl.remove(wave).trackers == ()
    both = P.Group(P.Square(1.), P.ValueTracker(0.))
    np.testing.assert_allclose(both.get_center(), 0, atol=1e-12)
    with pytest.raises(TypeError, match="a value is no part of an object: `group.add"):
        both.submobjects = [wave]


def test_a_copy_has_a_value_of_its_own_and_shares_what_is_outside(pld_ir) -> None:
    out = P.ValueTracker(0.)
    girl, wave = figure(out=out)
    girl.wave = wave
    twin = named(girl.copy(), "twin")
    assert twin.trackers[0] is not wave and twin.wave is twin.trackers[0]
    s = P.Scene(fps=10)
    s.add(girl, twin)
    s.play(wave.animate(run_time=.1).set_value(2.))
    s.play(twin.wave.animate(run_time=.1).set_value(-1.))
    s.play(out.animate(run_time=.1).set_value(3.))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame, arm, other in ((0, (1, 0), (1, 0)), (1, (2, 0), (1, 0)), (2, (2, 0), (-1, 0)), (3, (2, 3), (-1, 3))):
        np.testing.assert_allclose(center(ev, "arm", frame), arm, atol=1e-6)
        np.testing.assert_allclose(center(ev, "twin", frame), other, atol=1e-6)


def test_values_of_parts_and_values_of_values_go_with_the_copy(pld_ir) -> None:
    girl, wave = figure()
    twice = P.ValueTracker(2 * wave.value)
    hand = P.Dot(key="hand").shift((twice.value, 1., 0.))
    whole = P.VGroup(girl, P.VGroup(hand).add(twice))
    crowd = [whole.copy() for _ in range(2)]
    for i, w in enumerate(crowd):
        named(w[0], f"arm{i}")
        w[1][0].node.key = f"hand{i}"
    s = P.Scene(fps=10)
    s.add(whole, *crowd)
    s.play(*(w[0].trackers[0].animate(run_time=.1).set_value(v) for w, v in zip((whole, *crowd), (2., 3., 4.))))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for name, v in (("", 2.), ("0", 3.), ("1", 4.)):
        np.testing.assert_allclose(center(ev, "arm" + name, 1), (v, 0), atol=1e-6)
        np.testing.assert_allclose(center(ev, "hand" + name, 1), (2 * v, 1), atol=1e-6)


def test_a_grid_of_copies_is_a_crowd(pld_ir) -> None:
    girl, _ = figure()
    crowd = girl.get_grid(1, 3)
    assert len({id(g.trackers[0]) for g in crowd}) == 3


def test_a_copy_after_a_play_starts_where_the_value_stands(pld_ir) -> None:
    girl, wave = figure()
    s = P.Scene(fps=10)
    s.add(girl)
    s.play(wave.animate(run_time=.1).set_value(2.))
    twin = named(girl.copy(), "twin")
    s.play(P.FadeIn(twin, run_time=.1), wave.animate(run_time=.1).set_value(5.))
    s.play(twin.trackers[0].animate(run_time=.1).set_value(3.))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame, x in ((2, 2.), (3, 3.)):
        np.testing.assert_allclose(center(ev, "arm", frame), (5, 0), atol=1e-6)
        np.testing.assert_allclose(center(ev, "twin", frame), (x, 0), atol=1e-6)


def test_what_the_sdk_draws_beside_it_follows_the_one_value(pld_ir) -> None:
    girl, wave = figure()
    s = P.Scene(fps=10)
    s.add(girl)
    s.play(P.Broadcast(girl, n_mobs=2, run_time=.4), wave.animate(run_time=.4).set_value(2.))
    s.wait(.1)
    s.to_wire()
    trackers = {id(e.owner.node) for m in girl[0].node.parent.children for _, v in m.authored_exprs()
                for c in v for e in P.expr.leaves(c) if getattr(e.owner, "node", None) is not None}
    assert trackers == {id(wave.node)}


def test_a_function_that_holds_the_value_is_refused_at_the_copy() -> None:
    wave = P.ValueTracker(1.)
    arm = P.Square(1.)
    arm.add_updater(lambda m: m.set_x(wave.get_value()))
    girl = P.VGroup(arm).add(wave)
    with pytest.raises(UpdaterRefused, match=r"the updater of arm reads ValueTracker\(1.0\), a value that belongs to what is "
                                             r"copied"):
        girl.copy()
    girl.remove(wave)
    girl.copy()


def test_a_value_that_is_stepped_runs_with_what_it_belongs_to(pld_ir) -> None:
    girl, wave = figure()
    wave.add_updater(lambda m, dt: m.increment_value(dt))
    s = P.Scene(fps=10)
    s.add(girl)
    s.wait(1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert center(ev, "arm", 9)[0] == pytest.approx(1.9, abs=.11)
