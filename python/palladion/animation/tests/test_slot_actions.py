"""An action addressed to a group reaches its current slots, not a stale selection."""

import numpy as np
import pytest

import palladion as P
from palladion.rate import linear

from .golden import Evaluated


@pytest.mark.parametrize("play", [True, False])
def test_the_next_group_action_reaches_the_new_occupant(play, pld_ir, tmp_path):
    old = P.Square(key="old")
    mate = P.Circle(key="mate").shift(3 * P.RIGHT)
    new = P.Triangle(key="new").shift(P.LEFT)
    row = P.VGroup(old, mate)
    selection = P.VGroup(old)
    s = P.Scene(fps=10)
    s.add(row)
    actions = [P.ReplacementTransform(old, new), row.animate(rate_func=linear).shift(P.UP),
               P.FadeOut(row, rate_func=linear), P.Wait(.2)]
    if play:
        for action in actions:
            s.play(action)
    else:
        s.timeline = P.Sequential(*actions)
    ev = Evaluated(pld_ir, s, tmp_path)
    assert row[0] is old and selection[0] is old
    for f in range(10, 32):
        assert not ev.visible("old", f)
        for key in ("new", "mate"):
            assert ev.visible(key, f) == (f < 30)
            delta = min((f - 10) / 10, 1.)
            if f < 30:
                np.testing.assert_allclose(ev.points(key, f), ev.points(key, 10) + P.UP * delta, atol=1e-6)
                assert ev.prop(key, "opacity", f)[0] == pytest.approx(min(1., (30 - f) / 10))


@pytest.mark.parametrize("case", ["plain", "nested", "chain", "read_after", "moved_after",
                                  "row3", "row9", "row17", "variadic", "both", "group_target"])
def test_projected_action_matches_explicit_current_members(case, pld_ir, tmp_path):
    """Compare actual evaluation, including fade interiors, with naming the new members."""
    from palladion.timeline.tests.test_owners import MAKERS, REFUSED

    make = MAKERS[case]
    s, handles, _ = make()
    native = Evaluated(pld_ir, s, tmp_path)
    assert s.to_wire() == s.to_wire()
    explicit = Evaluated(pld_ir, make(REFUSED[case][3])[0], tmp_path, "explicit")
    assert len(native.frames) == len(explicit.frames)
    keys = {h.node.key for h in handles.values() if h.node is not None and h.node.key}
    assert keys
    for f in range(len(native.frames)):
        assert native.drawn(f) == explicit.drawn(f)
        for key in keys:
            assert native.visible(key, f) == explicit.visible(key, f)
            if native.visible(key, f):
                for attr in ("world", "opacity"):
                    assert native.node(key, f)[attr] == explicit.node(key, f)[attr]


def test_an_owner_that_draws_itself_still_requires_restructuring():
    from palladion.timeline.owners import OwnerRefused

    a = P.Square()
    inner = P.VGroup(a, P.Dot())
    outer = P.Square().add(inner)
    s = P.Scene()
    s.add(outer)
    s.timeline = P.Sequential(P.ReplacementTransform(a, P.Circle()), P.FadeOut(outer))
    with pytest.raises(OwnerRefused) as error:
        s.to_wire()
    assert error.value.kind == "restructure" and outer in error.value.drawn
