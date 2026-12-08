"""Manim's updater suspension (C3 AD7): while an animation plays, the properties of its
subjects' families that follow an expression (`always`, a `live` read) stop following
it, and follow it again from the animation's end. The lowering is V1's `Clip.release`:
the animation's clip of such a property is released (it holds nothing from its end), and
a property it does not write is held at its current value by a released clip over the
play (under the default frame clock, the animation's own interval: a direct member of a
Parallel is frozen over its own run, not the Parallel's). Not covered: a path whose
points follow an expression (its geometry would need holding), a named difference."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import timeline as TL
from palladion.ir import schema_fb as fb
from palladion.rate import linear
from palladion.theme import constants as C
from palladion.theme.colors import BLUE, RED
from palladion.timeline.animation import Animation, Change

from .test_animate import Played, _affine, _draws, square
from .wiremodel import Model

P = fb.PropertyId


def pair():
    """`a` kept above `b` by an updater, `b` at (3.5, 0.5): `a` at (3.5, 1.75)."""
    a = square().set_fill(RED, opacity=1.0).set_stroke(width=0)
    b = square(at=(3.0, 0.0)).set_fill(BLUE, opacity=1.0).set_stroke(width=0)
    a.always.next_to(b, C.UP)
    return a, b


def keyed(anim, key: str):
    anim.key = key
    return anim


def releases(scene, a, prop) -> list[bool]:
    model = Model(scene.to_wire())
    pl_order = Played(scene).order
    return [c.release for c in model.clips(pl_order.index(a.node), prop)]


def centres(pld_ir, scene, a, b, frames, *leaves, spans=None) -> dict:
    """The engine's centre of `a` at each frame, in scene units (the view fitted at frame 0
    on the model's points of `a` and `b`; intervals laid out back to back from `leaves`, or
    at `spans`, label -> frames)."""
    p = pld_ir.build(scene)
    assert p.returncode == 0, p.stderr
    pl = Played(scene, *leaves).watch(a, b)
    for label, span in (spans or {}).items():
        pl.spans[pl.model.labels.index(label)] = span

    def engine(frame):
        return [(np.c_[pl.local[id(h)][:, :2], np.ones(len(pl.local[id(h)]))] @ _affine(d).T)[:, :2]
                for d, h in zip(_draws(pld_ir, frame), (a, b), strict=True)]

    m0 = np.concatenate([pl.points(h, 0)[:, :2] for h in (a, b)])
    e0 = np.concatenate(engine(0))
    V, *_ = np.linalg.lstsq(np.c_[e0, np.ones(len(e0))], m0, rcond=None)  # frame units -> scene
    out = {}
    for f in frames:
        ea = engine(f)[0]
        pa = np.c_[ea, np.ones(len(ea))] @ V
        out[f] = tuple((pa.min(axis=0) + pa.max(axis=0)) / 2)
    return out


def near(got: dict, want: dict) -> None:
    """The engine's centres against exact ones, within f32's reach in frame units."""
    assert got.keys() == want.keys()
    for f in want:
        np.testing.assert_allclose(got[f], want[f], atol=1e-4, err_msg=f"frame {f}")


def three_steps(second):
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b1"),
                               keyed(a.animate(rate_func=linear).shift(C.LEFT), "a1"),
                               keyed(second(a, b), "x2"))
    return s, a, b


def test_the_clip_of_a_property_that_follows_an_expression_is_released() -> None:
    s, a, _ = three_steps(lambda a, b: b.animate(rate_func=linear).shift(C.DOWN))
    assert releases(s, a, P.Translation) == [True]


def test_a_released_property_follows_its_expression_again_from_the_clips_end(pld_ir) -> None:
    s, a, b = three_steps(lambda a, b: b.animate(rate_func=linear).shift(C.DOWN))
    got = centres(pld_ir, s, a, b, (15, 45, 60, 75), "b1", "a1", "x2")
    # before: above b; during: from where it was, a metre left over the play; from its end,
    # above b again (b at (4.5, 0.5) at 60, (4.5, 0) at 75)
    near(got, {15: (4.0, 1.75), 45: (4.0, 1.75), 60: (4.5, 1.75), 75: (4.5, 1.25)})


def test_a_second_released_clip_starts_from_the_expression_not_the_first_clips_end(pld_ir) -> None:
    s, a, b = three_steps(lambda a, b: a.animate(rate_func=linear).shift(C.DOWN))
    assert releases(s, a, P.Translation) == [True, True]
    got = centres(pld_ir, s, a, b, (75, 90), "b1", "a1", "x2")
    near(got, {75: (4.5, 1.25), 90: (4.5, 1.75)})


def test_a_chain_releases_only_the_property_that_follows_an_expression() -> None:
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(a.animate.shift(C.LEFT).set_fill(opacity=0.5))
    assert releases(s, a, P.Translation) == [True] and releases(s, a, P.FillOpacity) == [False]


@pytest.mark.parametrize("group", [TL.Parallel, TL.AnimationGroup])
def test_a_property_the_animation_does_not_write_is_held_over_the_play(pld_ir, group) -> None:
    # Manim suspends the subject's updaters for the play (an AnimationGroup: for the group's)
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = group(keyed(a.animate(run_time=0.5).set_fill(opacity=0.5), "a0"),
                       keyed(b.animate(rate_func=linear).shift(C.RIGHT), "b0"))
    assert releases(s, a, P.Translation) == [True]
    got = centres(pld_ir, s, a, b, (10, 20, 30), spans={group.__name__: (0, 30)} if group is TL.AnimationGroup
                  else {"a0": (0, 15), "b0": (0, 30)})
    held, follows = (3.5, 1.75), {20: (3.5 + 20 / 30, 1.75), 30: (4.5, 1.75)}
    near(got, {10: held, 20: follows[20] if group is TL.Parallel else held, 30: follows[30]})


def test_an_animation_that_does_not_suspend_updating_writes_no_release() -> None:
    class Follow(Animation):
        suspend_mobject_updating = False  # as Manim's UpdateFromFunc, ChangingDecimal, MoveAlongPath

        def changes(self):
            return [Change(n, "opacity", lambda p, cur: (p,)) for n in self.subjects()]

    assert Animation.suspend_mobject_updating is True and TL.AnimationGroup.suspend_mobject_updating is True
    a, b = pair()
    s = TL.Scene(fps=30)
    s.add(a, b)
    s.timeline = TL.Sequential(Follow(a))
    assert releases(s, a, P.Translation) == [] and releases(s, a, P.Opacity) == [False]
