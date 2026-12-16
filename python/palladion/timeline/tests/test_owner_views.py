"""Manim CE 0.20.1 geometry and paint after replacement into a plain owner."""

import json
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests import golden
from palladion.animation.tests.morph_golden import compare_paint

DATA = Path(__file__).with_name("scenelist_gen") / "owner_views.jsonl"
ROWS = [json.loads(line) for line in DATA.read_text().splitlines()]
SUMMARY = ROWS.pop()


@pytest.mark.parametrize("name", SUMMARY["cases"])
def test_evaluated_owner_view_after_list_write(name, pld_ir):
    # The recorder makes its second item after the first play returns. The
    # tree form has to get the same result from items authored ahead of time.
    assert SUMMARY["manim"] == "0.20.1"
    scene = P.Scene(fps=SUMMARY["fps"])
    p = P.Square().shift(2 * P.LEFT)
    r = P.Circle().shift(3 * P.RIGHT)
    target = P.Triangle().shift(P.LEFT + 2 * P.UP)
    owner = P.VGroup(p, r)
    dot = P.Dot(2 * P.DOWN)
    p.node.key, r.node.key, target.node.key, dot.node.key = "p", "r", "target", "dot"
    scene.add(owner, dot)
    if name == "live":
        dot.always.next_to(owner, P.UP)
    action = {
        "fade": lambda: P.FadeOut(owner),
        "indicate": lambda: P.Indicate(owner),
        "write": lambda: P.Write(owner),
        "placement": lambda: dot.animate.next_to(owner, P.UP),
        "morph": lambda: P.ReplacementTransform(owner, P.VGroup(P.Square(), P.Triangle()), key="again"),
        "live": lambda: target.animate.shift(P.UP),
    }[name]()
    scene.timeline = P.Sequential(P.ReplacementTransform(p, target), action)
    ev = golden.Evaluated(pld_ir.exe, scene, pld_ir.tmp)
    rows = [row for row in ROWS if row["case"] == name]
    assert [row["frame"] for row in rows] == list(range(0 if name == "live" else 10, 20))
    assert list(owner.submobjects) == [p, r]
    keys = {"morph": ["again.morph.0", "again.morph.1"], "placement": ["dot"], "live": ["dot"]}
    for row in rows:
        f = row["frame"]
        for key, expected in zip(keys.get(name, ["target", "r"]), row["members"], strict=True):
            at = f"{name}: {key} at frame {f}"
            points = ev.points(key, f)
            bounds = np.r_[points.min(axis=0)[:2], points.max(axis=0)[:2]]
            np.testing.assert_allclose(bounds, expected["bounds"], atol=8 / 1080, rtol=0, err_msg=at)
            compare_paint(ev.style(key, f), np.array(expected["style"]), at)
            assert ev.visible(key, f), at
