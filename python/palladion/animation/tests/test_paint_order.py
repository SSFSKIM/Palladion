"""Visible paint order through the built package, bottom first, at every frame.

The initial placement, explicit foreground and introductions determine order;
selecting several drawings for one effect does not place them again. The
threshold (alpha > 0.004) excludes effectively transparent marks. A copy's
stand-in uses the target's name and a matched piece its source's name.
"""

from __future__ import annotations

import json
import struct
import subprocess

import pytest

import palladion.timeline as TL
from palladion import (Circle, Dot, FadeIn, FadeOut, Indicate, Square, Star, TransformFromCopy,
                       TransformMatchingShapes, Triangle, VGroup)
from palladion.timeline import AnimationGroup, Sequential, Succession

def keyed(**kinds) -> dict:
    out = {}
    for k, cls in kinds.items():
        out[k] = cls()
        out[k].node.key = k
    return out


def _f32(s: str) -> float:
    return struct.unpack(">f", bytes.fromhex(s.split(":")[1]))[0]


def drawn(pld_ir: str, scene, tmp_path, frames: int, names: dict) -> dict:
    """Frame -> the names drawn there, bottom first (`names` renames an animation's node's
    key; a node with no name of its own is its type's name and "?")."""
    wire, pkg = tmp_path / "scene.wire", tmp_path / "scene.pldn"
    wire.write_bytes(scene.to_wire())
    built = subprocess.run([pld_ir, "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr

    def run(*args):
        return json.loads(subprocess.run([pld_ir, *args], capture_output=True, text=True, check=True).stdout)

    dump = run("dump", str(pkg))
    nodes, ents = dump["composition"]["nodes"], dump["entities"]
    out = {}
    for f in range(frames + 1):
        steps = run("snapshot", str(pkg), "--frame", str(f))["overlay"].get("steps") or [{}]
        order = []
        for d in steps[0].get("draws", []):
            alpha = _f32(d["paint"]["value"]["color"]["w"]) * _f32(d.get("opacity", "f32:3f800000"))
            if alpha <= 0.004:
                continue
            n = nodes[ents[d["entity"]]["node"]]
            key = n.get("key")
            name = names.get(key, key if key is not None and "." not in key else f"{n['type_name']}?")
            if not order or order[-1] != name:
                order.append(name)
        out[f] = order
    return out


def check(pld_ir, scene, tmp_path, expected: list, names: dict | None = None) -> None:
    """`expected`: (first frame, last frame, order) runs covering the play."""
    got = drawn(pld_ir, scene, tmp_path, expected[-1][1], names or {})
    want = {f: order for a, b, order in expected for f in range(a, b + 1)}
    runs: list = []  # the frames that differ, a run of one difference on one line
    for f in (f for f in want if got[f] != want[f]):
        if runs and runs[-1][1] == f - 1 and runs[-1][2:] == [want[f], got[f]]:
            runs[-1][1] = f
        else:
            runs.append([f, f, want[f], got[f]])
    if runs:
        pytest.fail("\n".join(f"frames {a}-{b}: expected {w}, got {g}" for a, b, w, g in runs), pytrace=False)


def scene_of(*added) -> TL.Scene:
    s = TL.Scene(fps=30)
    s.add(*added)
    return s


# -- the SDK matches Manim here (regressions) ---------------------------------------------

def test_a_copy_comes_on_at_the_top(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, c=Triangle, b=Circle)
    s = scene_of(h["a"], h["c"])
    s.timeline = Sequential(TransformFromCopy(h["a"], h["b"], key="k"))
    check(pld_ir, s, tmp_path, [(0, 30, ["a", "c", "b"])], {"k.morph": "b"})


def test_a_copy_of_a_source_added_last_comes_on_above_it(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, c=Triangle, b=Circle)
    s = scene_of(h["c"], h["a"])
    s.timeline = Sequential(TransformFromCopy(h["a"], h["b"], key="k"))
    check(pld_ir, s, tmp_path, [(0, 30, ["c", "a", "b"])], {"k.morph": "b"})


def test_a_copy_of_a_faded_out_source_comes_on_at_the_top(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, c=Triangle, b=Circle)
    s = scene_of(h["a"], h["c"])
    s.timeline = Sequential(FadeOut(h["a"]), TransformFromCopy(h["a"], h["b"], key="k"))
    check(pld_ir, s, tmp_path, [(0, 28, ["a", "c"]), (29, 29, ["c"]), (30, 60, ["c", "b"])], {"k.morph": "b"})


def test_a_copy_comes_on_above_what_a_fade_in_brought_on(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, c=Triangle, b=Circle)
    s = scene_of(h["a"])
    s.timeline = Sequential(FadeIn(h["c"]), TransformFromCopy(h["a"], h["b"], key="k"))
    check(pld_ir, s, tmp_path, [(0, 1, ["a"]), (2, 29, ["a", "c"]), (30, 60, ["a", "c", "b"])], {"k.morph": "b"})


def test_a_copy_of_a_leaf_comes_on_above_an_earlier_copys_result(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, x=Star, c=Triangle, b=Circle)
    s = scene_of(h["a"], h["x"])
    s.timeline = Sequential(TransformFromCopy(h["x"], h["c"], key="j"), TransformFromCopy(h["a"], h["b"], key="k"))
    check(pld_ir, s, tmp_path, [(0, 29, ["a", "x", "c"]), (30, 60, ["a", "x", "c", "b"])],
          {"j.morph": "c", "k.morph": "b"})


TMS_NAMES = {"k.morph.0": "q", "k.morph.1": "Dot?"}  # Manim repeats q against u and v (a dot keys as a circle)


def test_matched_pieces_come_on_at_the_top(pld_ir, tmp_path) -> None:
    h = keyed(p=Square, q=Dot, c=Triangle, u=Circle, v=Dot)
    s = scene_of(VGroup(h["p"], h["q"]), h["c"])
    s.timeline = Sequential(TransformMatchingShapes(VGroup(h["p"], h["q"]), VGroup(h["u"], h["v"]), key="k"))
    check(pld_ir, s, tmp_path, [(0, 1, ["c", "q", "p"]), (2, 28, ["c", "q", "Dot?", "p"]), (29, 29, ["c", "q", "Dot?"]),
                                (30, 30, ["c", "u", "v"])], TMS_NAMES)


def test_matched_pieces_come_on_above_what_a_fade_in_brought_on(pld_ir, tmp_path) -> None:
    h = keyed(p=Square, q=Dot, c=Triangle, u=Circle, v=Dot)
    g = VGroup(h["p"], h["q"])
    s = scene_of(g)
    s.timeline = Sequential(FadeIn(h["c"]), TransformMatchingShapes(g, VGroup(h["u"], h["v"]), key="k"))
    check(pld_ir, s, tmp_path, [(0, 1, ["p", "q"]), (2, 29, ["p", "q", "c"]), (30, 31, ["c", "q", "p"]),
                                (32, 58, ["c", "q", "Dot?", "p"]), (59, 59, ["c", "q", "Dot?"]),
                                (60, 60, ["c", "u", "v"])], TMS_NAMES)


# A fade of several subjects alongside a new arrival.

def fade_beside_a_fade_in(timeline) -> TL.Scene:
    h = keyed(a=Square, b=Triangle, c=Dot)
    s = scene_of(h["a"], h["b"])
    s.timeline = timeline(FadeIn(h["c"]), FadeOut(h["a"], h["b"]))
    return s


def test_a_fade_out_of_several_beside_a_fade_in_paints_below_it(pld_ir, tmp_path) -> None:
    s = fade_beside_a_fade_in(lambda i, o: Sequential(TL.Parallel(i, o)))
    check(pld_ir, s, tmp_path, [(0, 1, ["a", "b"]), (2, 28, ["a", "b", "c"]), (29, 30, ["c"])])


def test_a_fade_out_of_several_written_before_a_fade_in_paints_below_it(pld_ir, tmp_path) -> None:
    s = fade_beside_a_fade_in(lambda i, o: Sequential(TL.Parallel(o, i)))
    check(pld_ir, s, tmp_path, [(0, 1, ["a", "b"]), (2, 28, ["a", "b", "c"]), (29, 30, ["c"])])


def test_a_fade_out_of_several_beside_a_fade_in_in_a_group_paints_below_it(pld_ir, tmp_path) -> None:
    s = fade_beside_a_fade_in(lambda i, o: Sequential(AnimationGroup(i, o)))
    check(pld_ir, s, tmp_path, [(0, 1, ["a", "b"]), (2, 28, ["a", "b", "c"]), (29, 30, ["c"])])


def test_a_fade_out_of_several_after_a_fade_in_in_a_succession_paints_below_it(pld_ir, tmp_path) -> None:
    """Manim's play adds the `Succession`'s members' groups at its start: during the second
    member the fade's subjects are still drawn below what the first brought on."""
    s = fade_beside_a_fade_in(lambda i, o: Sequential(Succession(i, o)))
    check(pld_ir, s, tmp_path, [(0, 1, ["a", "b"]), (2, 58, ["a", "b", "c"]), (59, 60, ["c"])])


def test_a_repeated_selection_does_not_reorder_a_fade_in(pld_ir, tmp_path) -> None:
    h = keyed(x0=Square, x1=Triangle, x2=Dot)
    g0 = VGroup(h["x1"], h["x2"], h["x0"])
    s = scene_of(h["x1"], h["x2"], h["x0"], g0)
    s.timeline = Sequential(FadeIn(g0, h["x2"]))
    check(pld_ir, s, tmp_path, [(0, 1, []), (2, 30, ["x1", "x2", "x0"])])


def test_a_fade_in_places_only_the_new_subject(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, b=Triangle, c=Dot)
    s = scene_of(h["a"], h["b"])
    s.timeline = Sequential(FadeIn(h["c"], h["a"]))
    check(pld_ir, s, tmp_path, [(0, 1, ["b"]), (2, 30, ["a", "b", "c"])])


def test_a_fade_out_keeps_the_original_order(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, b=Triangle, c=Dot)
    s = scene_of(h["a"], h["b"], h["c"])
    s.timeline = Sequential(FadeOut(h["b"], h["a"]))
    check(pld_ir, s, tmp_path, [(0, 28, ["a", "b", "c"]), (29, 30, ["c"])])


def test_a_fade_in_of_several_leaves_the_foreground_in_its_order(pld_ir, tmp_path) -> None:
    """Manim's `Scene.add` adds the foreground mobjects again after the group."""
    h = keyed(x0=Square, x1=Triangle, x2=Dot)
    g0 = VGroup(h["x1"], h["x2"], h["x0"])
    s = scene_of(h["x1"], h["x2"], h["x0"], g0)
    s.add_foreground_mobjects(VGroup(g0))
    s.timeline = Sequential(FadeIn(g0, h["x2"]))
    check(pld_ir, s, tmp_path, [(0, 1, []), (2, 30, ["x1", "x2", "x0"])])


def test_a_selection_preserves_foreground_and_background(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, b=Triangle, c=Dot, d=Star)
    s = scene_of(h["a"], h["b"], h["c"], h["d"])
    s.add_foreground_mobjects(h["b"])
    s.timeline = Sequential(FadeOut(VGroup(h["a"], h["b"]), h["c"]))
    check(pld_ir, s, tmp_path, [(0, 28, ["a", "c", "d", "b"]), (29, 30, ["d"])])


# -- a copy whose target is off screen (presence's slot cycle) -----------------------------

def test_a_copy_of_a_source_a_matching_transform_used_up_comes_on_at_the_top(pld_ir, tmp_path) -> None:
    """B: the fade of `a` places a node again, and the copy and `b` take each other's slot."""
    h = keyed(a=Square, c=Triangle, d=Star, b=Circle)
    s = scene_of(h["a"], h["c"])
    s.timeline = Sequential(TransformMatchingShapes(h["a"], h["d"], key="j"), TransformFromCopy(h["a"], h["b"], key="k"))
    check(pld_ir, s, tmp_path, [(0, 1, ["c", "a"]), (2, 28, ["c", "a", "Star?"]), (29, 29, ["c", "Star?"]),
                                (30, 60, ["c", "d", "b"])], {"k.morph": "b"})


def test_matched_pieces_come_on_above_an_earlier_copys_result(pld_ir, tmp_path) -> None:
    """C: no node is placed twice, and the copy and `t1` go above all that comes on later."""
    h = keyed(x0=Square, x3=Triangle, t1=Dot, t3=Square)
    g0, t2 = VGroup(h["x0"]), VGroup(h["t3"])
    s = scene_of(h["x0"], g0)
    s.timeline = Sequential(TransformFromCopy(h["x3"], h["t1"], key="j"), TransformMatchingShapes(g0, t2, key="k"),
                            FadeIn(h["x3"]))
    check(pld_ir, s, tmp_path, [(0, 29, ["x0", "t1"]), (30, 59, ["t1", "x0"]), (60, 61, ["t1", "t3"]),
                                (62, 90, ["t1", "t3", "x3"])], {"j.morph": "t1", "k.morph": "x0"})


def test_a_copy_beside_a_group_comes_on_above_its_members(pld_ir, tmp_path) -> None:
    """D: the matching transform's fade of `p` places a node again; the copy takes rank 0."""
    h = keyed(p=Square, q=Dot, x=Star, c=Triangle, u=Circle, v=Dot)
    g = VGroup(h["p"], h["q"])
    s = scene_of(g)
    s.timeline = Sequential(TransformFromCopy(h["x"], h["c"], key="j"),
                            TransformMatchingShapes(g, VGroup(h["u"], h["v"]), key="k"), FadeIn(h["x"]))
    check(pld_ir, s, tmp_path, [(0, 29, ["p", "q", "c"]), (30, 31, ["c", "q", "p"]), (32, 58, ["c", "q", "Dot?", "p"]),
                                (59, 59, ["c", "q", "Dot?"]), (60, 61, ["c", "u", "v"]), (62, 90, ["c", "u", "v", "x"])],
          {"j.morph": "c", **TMS_NAMES})


def test_a_fade_in_of_a_copys_source_comes_on_above_the_copys_result(pld_ir, tmp_path) -> None:
    """E: the copies and their targets go above the later fade-in of `x`."""
    h = keyed(a=Square, x=Star, c=Triangle, b=Circle)
    s = scene_of(h["a"])
    s.timeline = Sequential(TransformFromCopy(h["x"], h["c"], key="j"), TransformFromCopy(h["a"], h["b"], key="k"),
                            FadeIn(h["x"]))
    check(pld_ir, s, tmp_path, [(0, 29, ["a", "c"]), (30, 61, ["a", "c", "b"]), (62, 90, ["a", "c", "b", "x"])],
          {"j.morph": "c", "k.morph": "b"})


# -- group effects keep the original placements ---------------------------

def test_a_fade_out_keeps_its_slot_below_a_new_copy(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, c=Triangle, b=Circle)
    s = scene_of(h["a"], h["c"])
    s.timeline = Sequential(AnimationGroup(TransformFromCopy(h["a"], h["b"], key="k"), FadeOut(h["c"])))
    check(pld_ir, s, tmp_path, [(0, 28, ["a", "c", "b"]), (29, 30, ["a", "b"])], {"k.morph": "b"})


def test_parallel_accents_keep_their_subjects_in_place(pld_ir, tmp_path) -> None:
    h = keyed(a=Square, c=Triangle)
    s = scene_of(h["c"], h["a"])
    s.timeline = Sequential(AnimationGroup(Indicate(h["a"]), Indicate(h["c"])))
    check(pld_ir, s, tmp_path, [(0, 30, ["c", "a"])])
