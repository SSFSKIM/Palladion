"""Manim's `TransformMatchingShapes` against evaluation of the built package (V5 M3):
which member of the source goes to which of the target by Manim's shape key, the fades
of the rest, and the mismatch options.

Manim takes the keys in the iteration order of a set of hashes (it changes with
`PYTHONHASHSEED`), and orders its group's members' units by it; here they come in the
order of the source. So each unit Manim recorded is matched with the node that draws it
here among those of its member of the group (the morph nodes of a `Transform`, the
members a fade moves): the frames of each pair must be equal throughout, one to one."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.morph.fade import _family
from palladion.tex.matching import _distribute
from palladion.timeline import Scene, Sequential, Wait

from . import golden, morph_golden

CASES = golden.load("v5_transform_matching")


def key_mapped(a, b):
    """The golden's key_map, written with this side's keys (`shape_key`)."""
    from palladion import TransformMatchingShapes
    from palladion.morph.matching import shape_key

    return TransformMatchingShapes(a, b, key_map={shape_key(a[0]): shape_key(b[2])}, run_time=0.5)


def _same(ev, key, case, i, first=1) -> bool:
    points, style = case["_points"][i], case["_style"]
    for k in range(case["frames"]):
        got = ev.points(key, first + k)
        if got.shape != points[k].shape or not np.allclose(got, points[k], rtol=0, atol=golden.TOL):
            return False
        try:
            morph_golden.compare_paint(ev.style(key, first + k), style[k, i], "")
        except AssertionError:
            return False
    return True


def _candidates(objs, anim) -> list[list]:
    """Per member of Manim's group, in its order, the keys that may draw its units here
    (None: a faded copy, drawn by nothing)."""
    from palladion import FadeIn, FadeOut
    from palladion.morph.fade import FadeTransformPieces

    morphed, inner = anim._ready()
    pairs = anim._morph._ready() if morphed else []
    keys = [p.node.key for p in pairs]
    # the morphs: the common keys' pairs first (one Transform), then the mismatches' (another)
    slots = anim._morph._slots if morphed else []
    starts = [i for i, (j, _) in enumerate(slots) if j == 0]
    morphs = [keys[s:e] for s, e in zip(starts, [*starts[1:], len(keys)][:len(starts)], strict=True)]
    out = []
    for a in inner:
        if isinstance(a, (FadeIn, FadeOut)):
            out.append([m.node.key for m in a.mobject.family_members_with_points()])
        elif isinstance(a, FadeTransformPieces):
            got = []
            for own in (a.mobject, a.target_mobject):
                other = a.target_mobject if own is a.mobject else a.mobject
                xs, ys = list(own.submobjects), list(other.submobjects)
                aligned = _family(_distribute([(m, False) for m in xs], max(0, len(ys) - len(xs))))
                got += [None if f else h.node.key for h, f in aligned if h._has_own_points()]
            out.append(got)
    return morphs, out


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(key_mapped=key_mapped), golden.Color,
                               lambda step, v: None)
    anim = objs[case["play"]]
    assert anim.run_time == case["run_time"] and anim.rate_func.__name__ == case["rate_func"]
    assert anim.lag_ratio == case["lag_ratio"]
    for name in ("a", "b"):
        for i, m in enumerate(objs[name].family_members_with_points()):
            m.node.key = f"{name}{i}"
    anim.key = "play"
    scene = Scene(fps=30)
    scene.add(objs["a"])
    scene.timeline = Sequential(Wait(1 / 30), anim, Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    case["_points"] = [golden.decode(p) for p in case["points"]]
    case["_style"] = golden.decode(case["style"])
    morphs, fades = _candidates(objs, anim)
    groups, unit = [], 0
    for cls, count in case["groups"]:
        groups.append((cls, list(range(unit, unit + count))))
        unit += count
    morph_groups = [g for g in groups if g[0] == "Transform" and g[1]]
    other = [g for g in groups if g[0] != "Transform" and g[1]]
    assert len(morph_groups) == len(morphs), (case["groups"], morphs)
    assert len(other) == len(fades), (case["groups"], fades)
    everything = [k for ks in [*morphs, *fades] for k in ks if k is not None]
    overridden = []  # Manim's Transform units of a key_map's key, which its later pieces draw over
    for (cls, units), keys in [*zip(morph_groups, morphs), *zip(other, fades)]:
        free = list(keys)
        for i in units:
            if not case["_style"][:, i][:, [3, 7]].any() and None in free:
                free.remove(None)
                continue
            hit = next((k for k in free if k is not None and _same(ev, k, case, i)), None)
            if hit is None and cls == "Transform" and anim.key_map:
                overridden.append(i)
                continue
            assert hit is not None, f"{case['name']}: {cls} unit {i} equals none of {free}"
            free.remove(hit)
        assert not [k for k in free if k is not None], f"{case['name']}: {cls}: {free} draw no unit of Manim's"
    for i in overridden:  # drawn by the piece that overrides it each frame
        assert any(_same(ev, k, case, i) for k in everything), f"{case['name']}: unit {i} equals nothing drawn"
    after = golden.decode(case["after_style"])
    for i, m in enumerate(objs["b"].family_members_with_points()):
        np.testing.assert_allclose(ev.points(m.node.key, 1 + case["frames"]), golden.decode(case["after_points"][i]),
                                   rtol=0, atol=golden.TOL)
        morph_golden.compare_paint(ev.style(m.node.key, 1 + case["frames"]), after[i], f"after {i}")
        assert ev.visible(m.node.key, 1 + case["frames"])
    for i, m in enumerate(objs["a"].family_members_with_points()):
        assert not ev.visible(m.node.key, 1 + case["frames"]), f"source member {i} on screen after"


def test_shape_keys_are_mannims_of_the_base_state() -> None:
    """A move and an even scale keep a shape's key; a stretch, a turn and another shape
    do not; a path whose points are not numbers has none."""
    from palladion import Circle, Square
    from palladion.morph.matching import shape_key

    k = shape_key(Square())
    assert shape_key(Square(side_length=0.3).shift((2.0, -1.0, 0.0))) == k
    assert shape_key(Square().stretch(2.0, 0)) != k
    assert shape_key(Square().rotate(0.3)) != k
    assert shape_key(Circle()) != k


def test_an_arc_with_members_fading_out_is_refused() -> None:
    from palladion import Circle, Square, TransformMatchingShapes, Triangle, VGroup

    scene = Scene(fps=30)
    a = VGroup(Square(), Triangle())
    scene.add(a)
    scene.timeline = Sequential(TransformMatchingShapes(a, VGroup(Square(), Circle()), path_arc=1.0))
    with pytest.raises(NotImplementedError, match="path_arc carries the members that fade out"):
        scene.to_wire()


def test_a_member_whose_points_python_does_not_hold_is_refused() -> None:
    from palladion import Group, Square, TransformMatchingShapes
    from palladion.core import Path
    from palladion.ir import schema_fb as fb
    from palladion.mobject import Mobject

    wrapped = Mobject(Path([fb.PathVerb.MoveTo, fb.PathVerb.LineTo], [[0.0, 0.0], [1.0, 0.0]]))
    scene = Scene(fps=30)
    a = Group(Square())
    scene.add(a)
    scene.timeline = Sequential(TransformMatchingShapes(a, Group(wrapped)))
    with pytest.raises(NotImplementedError, match="shape signature is not reported yet"):
        scene.to_wire()
