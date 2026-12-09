"""A morph's golden of aligned families against evaluation of the built package (C3 V5
M3; the Manim side is `tests/parity/generators/_v5_morph.py`).

`compare` runs the case's program on Palladion's classes, plays its animation (keyed
`play`) between two one-frame waits, builds and evaluates the package
(`golden.Evaluated`) and compares, within `golden.TOL`:

- while the play runs (frame 1 + k is Manim's `interpolate(k / frames)`), each aligned
  member's points and paint with the morph node that draws it: `play.morph` where there
  is one pair, else `play.morph.<i>` under the group node `play.morph`; the drawn node
  on screen then, and off before and after;
- after it, the members of the case's `after` names with their own nodes, on screen;
- the run time, rate function and lag ratio, which are Manim's as executed.
"""

from __future__ import annotations

import numpy as np

from palladion.timeline import Scene, Sequential, Wait

from . import golden


def drawn_keys(case: dict, key: str = "play") -> list[str]:
    n = case["pairs"]
    return [f"{key}.morph"] if n == 1 else [f"{key}.morph.{i}" for i in range(n)]


def compare_paint(got: np.ndarray, want: np.ndarray, at: str, tol: float = golden.TOL) -> None:
    np.testing.assert_allclose(got[[3, 7]], want[[3, 7]], rtol=0, atol=tol, err_msg=f"{at}: opacity")
    if want[3] > 0:
        np.testing.assert_allclose(got[:3], want[:3], rtol=0, atol=tol, err_msg=f"{at}: fill colour")
    if want[7] > 0 and want[8] > 0:
        np.testing.assert_allclose(got[4:7], want[4:7], rtol=0, atol=tol, err_msg=f"{at}: stroke colour")
    if want[7] > 0:
        np.testing.assert_allclose(got[8], want[8], rtol=0, atol=tol, err_msg=f"{at}: stroke width")


def compare(case: dict, pld_ir: str, tmp, *, objs: dict | None = None, timeline=None, first: int = 1,
            gone=(), after=None, stays=()) -> tuple:
    """Compares `case` (the module's docstring) and returns the evaluation and the
    program's objects. `timeline`, given the objects and the animation, builds another
    timeline in which the play starts at frame `first`; `gone` names handles that must
    be off screen from the play's start on (a replaced source), `stays` handles on screen
    throughout; `after` names on this side what is compared with the case's `after`
    (where Manim's `Transform` leaves its source wearing the target's shape and here the
    target takes its place)."""
    if objs is None:
        objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(), golden.Color, lambda step, v: None)
    anim = objs[case["play"]]
    assert anim.run_time == case["run_time"], f"run time {anim.run_time}, Manim's {case['run_time']}"
    assert anim.rate_func.__name__ == case["rate_func"], f"rate {anim.rate_func.__name__}, Manim's {case['rate_func']}"
    assert anim.lag_ratio == case["lag_ratio"], f"lag ratio {anim.lag_ratio}, Manim's {case['lag_ratio']}"
    fps, frames = case["fps"], case["frames"]
    arrived = [m for n in (case["after"] if after is None else after)
               for m in golden.resolve(objs, n).family_members_with_points()]
    for i, m in enumerate(arrived):
        m.node.key = m.node.key or f"after{i}"
    for name in (*gone, *stays):
        for i, m in enumerate(golden.resolve(objs, name).family_members_with_points()):
            m.node.key = m.node.key or f"{name}.{i}"
    anim.key = "play"
    scene = Scene(fps=fps)
    scene.add(*[objs[n] for n in case["add"]])
    scene.timeline = Sequential(Wait(1 / fps), anim, Wait(1 / fps)) if timeline is None else timeline(objs, anim)
    ev = golden.Evaluated(pld_ir, scene, tmp)
    keys = drawn_keys(case)
    stand = "play.morph"
    assert not ev.visible(stand, first - 1), "the morph is on screen before the play"
    assert not ev.visible(stand, first + frames), "the morph is on screen after the play"
    style = golden.decode(case["style"])
    for i, key in enumerate(keys):
        expected = golden.decode(case["points"][i])
        for k in range(frames):
            at = f"{case['name']}: pair {i}, frame {k}"
            assert ev.visible(stand, first + k), f"{at}: the morph off screen"
            got = ev.points(key, first + k)
            assert got.shape == expected[k].shape, f"{at}: {len(got)} points, Manim's {len(expected[k])}"
            np.testing.assert_allclose(got, expected[k], rtol=0, atol=golden.TOL, err_msg=at)
            compare_paint(ev.style(key, first + k), style[k, i], at)
    after = golden.decode(case["after_style"])
    for i, m in enumerate(arrived):
        at = f"{case['name']}: after, member {i}"
        assert ev.visible(m.node.key, first + frames), f"{at}: off screen"
        want = golden.decode(case["after_points"][i])
        np.testing.assert_allclose(ev.points(m.node.key, first + frames), want, rtol=0, atol=golden.TOL, err_msg=at)
        compare_paint(ev.style(m.node.key, first + frames), after[i], at)
    for name in gone:
        for m in golden.resolve(objs, name).family_members_with_points():
            assert all(not ev.visible(m.node.key, first + k) for k in range(frames + 1)), f"{name}: on screen"
    for name in stays:
        for m in golden.resolve(objs, name).family_members_with_points():
            assert all(ev.visible(m.node.key, first + k) for k in range(-1, frames + 1)), f"{name}: off screen"
    return ev, objs
