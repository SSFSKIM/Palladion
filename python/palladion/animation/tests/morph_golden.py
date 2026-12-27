"""A morph's golden of aligned families against evaluation of the built package (C3 V5
M3; the Manim side is `tests/parity/generators/_v5_morph.py`).

`compare` runs the case's program on Palladion's classes, plays its animation (keyed
`play`) between two one-frame waits, builds and evaluates the package
(`golden.Evaluated`) and compares, within `golden.TOL`:

- while the play runs (frame 1 + k is Manim's `interpolate(k / frames)`), each aligned
  member's points and paint with the node that draws it then (`golden.drawers`), on
  screen;
- after it, the members of the case's `after` names with their own nodes, on screen;
- the run time, rate function and lag ratio, which are Manim's as executed.
"""

from __future__ import annotations

import numpy as np

from palladion.timeline import Scene, Sequential, Wait

from . import golden


def compare_paint(got: np.ndarray, want: np.ndarray, at: str, tol: float = golden.TOL) -> None:
    """Fill and stroke as drawn; a stroke whose width is 0 to within `tol` on both sides
    draws nothing, so its alpha is not compared; one drawn with a width where the release's
    has none is compared, alpha and width."""
    seen = [3] if want[8] <= tol and got[8] <= tol else [3, 7]
    np.testing.assert_allclose(got[seen], want[seen], rtol=0, atol=tol, err_msg=f"{at}: opacity")
    if want[3] > 0:
        np.testing.assert_allclose(got[:3], want[:3], rtol=0, atol=tol, err_msg=f"{at}: fill colour")
    if want[7] > 0 and want[8] > 0:
        np.testing.assert_allclose(got[4:7], want[4:7], rtol=0, atol=tol, err_msg=f"{at}: stroke colour")
    if want[7] > 0:
        np.testing.assert_allclose(got[8], want[8], rtol=0, atol=tol, err_msg=f"{at}: stroke width")


def shows(style, tol: float = golden.TOL) -> bool:
    """Whether what is painted so (`Evaluated.style`, or a row of a golden's) is seen."""
    return bool(style[3] > tol or style[7] > tol and style[8] > tol)


def seen(ev, frame: int) -> set:
    """The nodes whose outlines `frame` shows, by their place in the package."""
    out, up = set(), {-1: True}
    for i, n in enumerate(ev.nodes):
        f = ev.frames[frame][str(n["id"])]
        up[i] = f["visible"] and up[n["parent"]]
        if up[i] and (f.get("geometry") or {}).get("kind") in ("Path", "PathResource") and shows(ev.style_of(f)) \
                and len(ev.points_of(f)):
            out.add(i)
    return out


def compare(case: dict, pld_ir: str, tmp, *, objs: dict | None = None, timeline=None, first: int = 1,
            gone=(), after=None, stays=(), drawers=None, gone_after=()) -> tuple:
    """Compares `case` (the module's docstring) and returns the evaluation and the
    program's objects. `timeline`, given the objects and the animation, builds another
    timeline in which the play starts at frame `first`; `gone` names handles that must
    be off screen from the play's start on (a replaced source), `gone_after` handles off
    screen once it has ended, `stays` handles on screen throughout; `after` names on this side what is compared with the case's `after`
    (where Manim's `Transform` leaves its source wearing the target's shape and here the
    target takes its place). `drawers(objs)`, where no change of shape draws the aligned
    members, gives the handle whose own node draws each (or that node's key, for a node
    the animation makes), or None for a member Manim draws at opacity 0 throughout (a
    faded copy), which is not drawn here."""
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
    for name in (*gone, *gone_after, *stays):
        for i, m in enumerate(golden.resolve(objs, name).family_members_with_points()):
            m.node.key = m.node.key or f"{name}.{i}"
    if drawers is not None:
        handles = drawers(objs)
        assert len(handles) == case["pairs"], f"{len(handles)} drawers, Manim's {case['pairs']} members"
        for i, h in enumerate(handles):
            if h is not None and not isinstance(h, str):
                h.node.key = h.node.key or f"drawn{i}"
    anim.key = "play"
    scene = Scene(fps=fps)
    scene.add(*[objs[n] for n in case["add"]])
    scene.timeline = Sequential(Wait(1 / fps), anim, Wait(1 / fps)) if timeline is None else timeline(objs, anim)
    ev = golden.Evaluated(pld_ir, scene, tmp)
    style = golden.decode(case["style"])
    if drawers is None:
        keys = golden.drawers(anim)
        assert len(keys) == case["pairs"], f"{len(keys)} pairs, Manim's {case['pairs']}"
    else:
        keys = [h if h is None or isinstance(h, str) else h.node.key for h in handles]
        for i, h in enumerate(handles):
            if h is None:
                assert not style[:, i][:, [3, 7]].any(), f"{case['name']}: member {i} drawn by Manim"
    for i, key in enumerate(keys):
        if key is None:
            continue
        expected = golden.decode(case["points"][i])
        for k in range(frames):
            at = f"{case['name']}: pair {i}, frame {k}"
            assert ev.visible(key, first + k), f"{at}: off screen"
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
    for name in gone_after:
        for m in golden.resolve(objs, name).family_members_with_points():
            assert not ev.visible(m.node.key, first + frames), f"{name}: on screen after the play"
    for name in stays:
        for m in golden.resolve(objs, name).family_members_with_points():
            assert all(ev.visible(m.node.key, first + k) for k in range(-1, frames + 1)), f"{name}: off screen"
    return ev, objs
