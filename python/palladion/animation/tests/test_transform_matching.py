"""Manim's `TransformMatchingShapes` against evaluation of the built package (V5 M3):
which member of the source goes to which of the target by Manim's shape key, the fades
of the rest, and the mismatch options.

Manim takes the keys in the iteration order of a set of hashes (it changes with
`PYTHONHASHSEED`), and orders its group's members' units by it; here they come in the
order of the source. So each unit Manim recorded is matched with the node that draws it
here among those of its member of the group (the target's nodes a morph is drawn by, the
members a fade moves): the frames of each pair must be equal throughout, one to one, and
nothing else is seen."""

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


def _same(ev, node, case, i, first=1) -> bool:
    points, style = case["_points"][i], case["_style"]
    for k in range(case["frames"]):
        got = ev.points(node, first + k)
        if got.shape != points[k].shape or not np.allclose(got, points[k], rtol=0, atol=golden.TOL):
            return False
        try:
            morph_golden.compare_paint(ev.style(node, first + k), style[k, i], "")
        except AssertionError:
            return False
    return True


def _candidates(objs, anim) -> list[list]:
    """Per member of Manim's group, in its order, the nodes that may draw its units here
    (None: a faded copy, drawn by nothing)."""
    from palladion import FadeIn, FadeOut
    from palladion.morph.fade import FadeTransformPieces

    morphed, inner = anim._ready()
    keys = golden.drawers(anim) if morphed else []
    # the morphs: the common keys' pairs first (one Transform), then the mismatches' (another)
    slots = anim._morph._slots if morphed else []
    starts = [i for i, (j, _) in enumerate(slots) if j == 0]
    morphs = [keys[s:e] for s, e in zip(starts, [*starts[1:], len(keys)][:len(starts)], strict=True)]
    out = []
    for a in inner:
        if isinstance(a, (FadeIn, FadeOut)):
            out.append([m.node for m in a.mobject.family_members_with_points()])
        elif isinstance(a, FadeTransformPieces):  # the target's pieces drawn by the play's copy of them
            got = []
            for own in (a.mobject, a._copy):
                other = a._copy if own is a.mobject else a.mobject
                xs, ys = list(own.submobjects), list(other.submobjects)
                aligned = _family(_distribute([(m, False) for m in xs], max(0, len(ys) - len(xs))))
                got += [None if f else h.node for h, f in aligned if h._has_own_points()]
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
    for f in range(1, 1 + case["frames"]):
        assert morph_golden.seen(ev, f) <= {ev.index[id(k)] for k in everything}, f"{case['name']}: frame {f}"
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


@pytest.mark.parametrize("branch", ["key_map", "fade_transform_mismatches"])
def test_an_arc_over_fade_transformed_pieces_is_refused_and_without_one_builds(branch, pld_ir, tmp_path) -> None:
    """Manim's `FadeTransformPieces` moves each piece onto its partner's box along the arc,
    which no transform of a node holds (as `FadeTransform` refuses it)."""
    from palladion import RegularPolygon, Square, TransformMatchingShapes, Triangle, VGroup

    def scene(arc: float) -> Scene:
        s, t = Square(), Triangle()
        a, b = VGroup(s, t), VGroup(Square(2.0), RegularPolygon(5))
        kw = {"key_map": {t: b[1]}} if branch == "key_map" else {"fade_transform_mismatches": True}
        sc = Scene(fps=30)
        sc.add(a)
        sc.timeline = Sequential(Wait(1 / 30), TransformMatchingShapes(a, b, path_arc=arc, key="t", **kw),
                                 Wait(1 / 30))
        return sc

    with pytest.raises(NotImplementedError, match="path_arc carries the members a key_map pairs, or the mismatches"):
        scene(1.0).to_wire()
    ev = golden.Evaluated(pld_ir, scene(0.0), tmp_path)
    assert ev.visible("t.part.0.target.0", 15)  # the pieces' copy draws while it plays


def test_a_mapped_target_piece_moved_before_is_refused_and_one_moved_back_builds(pld_ir, tmp_path) -> None:
    """The pieces fade in a copy of their target as authored, inside the matching as on
    their own (`FadeTransformPieces`' check, run for the outer animation)."""
    from palladion import RIGHT, RegularPolygon, Square, TransformMatchingShapes, Triangle, VGroup

    def scene(back: bool) -> Scene:
        s, t = Square(), Triangle()
        a, b = VGroup(s, t), VGroup(Square(2.0), RegularPolygon(5))
        moves = [b[1].animate(run_time=1 / 30).shift(RIGHT)]
        if back:
            moves.append(b[1].animate(run_time=1 / 30).shift(-RIGHT))
        sc = Scene(fps=30)
        sc.add(a, b[1])
        sc.timeline = Sequential(*moves, TransformMatchingShapes(a, b, key_map={t: b[1]}, key="t"), Wait(1 / 30))
        return sc

    with pytest.raises(NotImplementedError, match=r"TransformMatchingShapes at .*changes translation of the target"):
        scene(back=False).to_wire()
    ev = golden.Evaluated(pld_ir, scene(back=True), tmp_path)
    assert ev.visible("t.part.0.target.0", 10)


def test_an_arc_with_members_fading_out_is_refused() -> None:
    from palladion import Circle, Square, TransformMatchingShapes, Triangle, VGroup

    scene = Scene(fps=30)
    a = VGroup(Square(), Triangle())
    scene.add(a)
    scene.timeline = Sequential(TransformMatchingShapes(a, VGroup(Square(), Circle()), path_arc=1.0))
    with pytest.raises(NotImplementedError, match="path_arc carries the members that fade out"):
        scene.to_wire()


def _expression_path():
    """A path whose points are expressions (one follows time): Python holds
    no numbers for its shape, so it has no shape key."""
    from palladion import RIGHT, UP
    from palladion.expr import time
    from palladion.mobject import VMobject, point

    return VMobject(expression_points=True).set_points_as_corners([point([time() + 1, 0, 0]), UP, RIGHT])


def test_a_member_with_no_shape_key_is_refused_unless_key_map_pairs_it(pld_ir, tmp_path) -> None:
    """AD8: a shape whose base points are expressions has no key and pairs only by
    `key_map`, which names it by its handle; unpaired, it is refused."""
    from palladion import Square, TransformMatchingShapes, Triangle, VGroup
    from palladion.morph.matching import _Unkeyed

    scene = Scene(fps=30)
    a = VGroup(Square())
    scene.add(a)
    scene.timeline = Sequential(TransformMatchingShapes(a, VGroup(_expression_path())))
    with pytest.raises(NotImplementedError, match=r"has no shape key: .*Pair it in key_map by its handle"):
        scene.to_wire()
    scene = Scene(fps=30)
    square, triangle = Square(), Triangle()
    a, b = VGroup(square, triangle), VGroup(Square(2.0), _expression_path())
    t = TransformMatchingShapes(a, b, key_map={triangle: b[1]}, key="t")
    scene.add(a)
    scene.timeline = Sequential(Wait(1 / 30), t, Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert ev.visible("t.part.0.target.0", 15) and not ev.visible("t.part.0.target.0", 31)
    morphed, inner = t._ready()
    assert morphed and [type(x).__name__ for x in inner] == ["FadeTransformPieces"]
    assert [m for g in inner[0].mobject.submobjects for m in g.submobjects] == [triangle]
    assert _Unkeyed(b[1]) == _Unkeyed(b[1]) and _Unkeyed(b[1]) != _Unkeyed(square)


def test_a_key_map_by_handle_of_a_keyed_member_names_its_key() -> None:
    """A handle in `key_map` names the key of the member it is (Manim's map is of keys):
    the same package as the key itself."""
    from palladion import Circle, Group, RegularPolygon, Square, TransformMatchingShapes, Triangle
    from palladion.morph.matching import shape_key

    def wire(by_handle: bool) -> bytes:
        s, t = Square(), Triangle()
        a, b = Group(s, t), Group(Circle(), RegularPolygon(5))
        for i, m in enumerate((s, t, *b.submobjects)):
            m.node.key = f"m{i}"
        km = {s: b[1]} if by_handle else {shape_key(s): shape_key(b[1])}
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(TransformMatchingShapes(a, b, key_map=km, key="t"))
        return scene.to_wire()

    assert wire(True) == wire(False)


def test_a_key_map_naming_equations_by_handle_is_refused_and_dropped_builds() -> None:
    """An equation, a group of glyphs, has no key of its own, so `{a: b}` names no key of
    either side: Manim skips such an entry; here an entry that names no key of its side
    is refused (C3's ruling, wave 4), and the remedy as worded, the entry dropped, builds
    (the glyphs matched by shape). The control: a handle of a shape names its shape key,
    so `{a[0]: b[0]}` pairs both squares with both circles (Manim's members of those
    keys)."""
    from palladion import Circle, MathTex, Square, TransformMatchingShapes, VGroup
    from palladion.mobject import using_measure_provider

    from .signed import signed

    with using_measure_provider(signed()):
        for km in ("equations", None):
            a, b = MathTex("x^2 + y"), MathTex("y + x^2")
            scene = Scene(fps=30)
            scene.add(a)
            scene.timeline = Sequential(TransformMatchingShapes(a, b, key_map={a: b} if km else None, key="t"),
                                        Wait(1 / 30))
            if km:
                with pytest.raises(NotImplementedError, match=r"key_map pairs <MathTex> with <MathTex>, and the "
                                                              r"source has no member of that key .*drop the entry"):
                    scene.to_wire()
            else:
                assert scene.to_wire()

    a = VGroup(Square(), Square().shift([2.0, 0.0, 0.0]))
    b = VGroup(Circle(), Circle().shift([0.0, 2.0, 0.0]))
    scene = Scene(fps=30)
    scene.add(a)
    t = TransformMatchingShapes(a, b, key_map={a[0]: b[0]}, key="t")
    scene.timeline = Sequential(t, Wait(1 / 30))
    scene.to_wire()
    morphed, inner = t._ready()
    assert not morphed and [type(x).__name__ for x in inner] == ["FadeTransformPieces"]
    assert [m for g in inner[0].mobject.submobjects for m in g.submobjects] == list(a.submobjects)
    assert [m for g in inner[0].target_mobject.submobjects for m in g.submobjects] == list(b.submobjects)


def _signed(source: str):
    """A structure for `source` (one item per character, 0.5 em apart) whose items carry
    a shape signature, as the daemon's `measure` reports it: one per character."""
    from palladion.tex.structure import Item, Structure, SyntaxNode

    syntax = [SyntaxNode(None, 0, len(source), "ScopeRoot")]
    items = []
    for i, ch in enumerate(source):
        syntax.append(SyntaxNode(0, i, i + 1, "Char"))
        items.append(Item(source=(i, i + 1), node=i + 1, ink=(0.5 * i + 0.05, 0.0, 0.5 * i + 0.45, 0.6),
                          origin=(0.5 * i, 0.0), glyph=ord(ch), font="Fake", shape=ch.encode()))
    return Structure(tuple(items), tuple(syntax))


def test_equations_pair_their_glyphs_by_the_signature_measure_returns() -> None:
    """Two equations whose structure reports each item's shape signature: the glyphs of
    one signature morph into each other (`x` into `x`, `y` into `y`), the rest fade."""
    from palladion import MathTex, TransformMatchingShapes
    from palladion.mobject import using_measure_provider
    from palladion.tex.structure import RecordedStructure

    with using_measure_provider(RecordedStructure({"x+y": _signed("x+y"), "y-x": _signed("y-x")})):
        a, b = MathTex("x+y"), MathTex("y-x")
        scene = Scene(fps=30)
        scene.add(a)
        t = TransformMatchingShapes(a, b)
        scene.timeline = Sequential(t)
        scene.to_wire()
    assert [(s.item.source, u.item.source, sf or tf) for s, sf, u, tf in golden.pairs(t)] == [
        ((0, 1), (2, 3), False), ((2, 3), (0, 1), False)]


def _unmatched_in(rate: str, on_screen: bool):
    """A square matched into a square and a circle, the circle (`c`) faded in; under
    `rate`, with the target already on screen where `on_screen`."""
    from palladion import Circle, Square, TransformMatchingShapes, VGroup
    from palladion import rate as R

    a, b = VGroup(Square()), VGroup(Square(), Circle().shift([2.0, 0.0, 0.0]))
    b[1].node.key = "c"
    sc = Scene(fps=30)
    sc.add(a, *([b] if on_screen else []))
    sc.timeline = Sequential(TransformMatchingShapes(a, b, rate_func=getattr(R, rate)), Wait(1 / 30))
    return sc, getattr(R, rate)


@pytest.mark.parametrize("rate", ["smooth", "there_and_back"])
def test_an_unmatched_part_of_the_target_fades_in_and_stays(rate, pld_ir, tmp_path) -> None:
    """Manim's clean-up adds the target itself: after the play the circle is drawn at its own
    opacity, under a rate that ends where it began as under one that ends at 1."""
    scene, r = _unmatched_in(rate, on_screen=False)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in range(30):
        assert abs(ev.style("c", k)[7] - r(k / 30)) <= golden.TOL, k
    assert ev.visible("c", 30) and abs(ev.style("c", 30)[7] - 1.0) <= golden.TOL


@pytest.mark.parametrize("rate", ["smooth", "there_and_back"])
def test_an_unmatched_part_of_a_target_already_on_the_screen_stays_on_it(rate, pld_ir, tmp_path) -> None:
    """In Manim it is drawn all along, a copy of it fading in beside it."""
    ev = golden.Evaluated(pld_ir, _unmatched_in(rate, on_screen=True)[0], tmp_path)
    for k in (0, 1, 15, 30):
        assert ev.visible("c", k) and abs(ev.style("c", k)[7] - 1.0) <= golden.TOL, k


def test_an_unmatched_arrow_fades_in_with_its_tip(pld_ir, tmp_path) -> None:
    from palladion import Arrow, Square, TransformMatchingShapes, VGroup

    a, b = VGroup(Square()), VGroup(Square(), Arrow())
    shaft, tip = b[1].family_members_with_points()
    sc = Scene(fps=30)
    sc.add(a)
    sc.timeline = Sequential(TransformMatchingShapes(a, b), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, sc, tmp_path)
    for k in (15, 30):
        assert {ev.index[id(m.node)] for m in (shaft, tip)} < morph_golden.seen(ev, k)
        np.testing.assert_allclose([ev.style(shaft.node, k)[7], ev.style(tip.node, k)[3]], k / 30, atol=golden.TOL)


def test_an_unmatched_target_moved_before_fades_in_where_it_then_stands(pld_ir, tmp_path) -> None:
    from palladion import RIGHT, Circle, FadeOut, Square, TransformMatchingShapes, VGroup

    a, c = VGroup(Square()), Circle().shift([2.0, 0.0, 0.0])
    c.node.key = "c"
    sc = Scene(fps=30)
    sc.add(a, c)
    sc.timeline = Sequential(c.animate(run_time=1 / 30).shift(RIGHT), FadeOut(c, run_time=1 / 30),
                             TransformMatchingShapes(a, VGroup(Square(), c)), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, sc, tmp_path)
    for k in (10, 32):
        assert ev.visible("c", k) and abs(np.ptp(ev.points("c", k)[:, 0]) - 2) < .01
        assert abs(ev.points("c", k)[:, 0].max() - 4) <= golden.TOL
