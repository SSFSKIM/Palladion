"""Golden: a `ReplacementTransform`'s source used again after the play, through the pinned
release's own scene loop (C3 V5, `REPLACED_SOURCE_REUSED`). Runs under the pinned release's
venv:

    <the pinned venv's python> -I tests/parity/generators/replaced_source.py [--check]

The runner is `_scene_loop.py` at 10 fps; every play is read at each frame's end and once
after it returns, every object of the scene watched, so each read holds what the scene
draws. Cases:

- the owner's S13_Rewind shape as written (a play icon replaced by a rewind icon, then the
  rewind icon replaced by the play icon again beside another animation, then both faded
  out in one group): Manim's second morph targets the play icon's replaced points, so the
  icon does not come back;
- the same with the remedy the build's refusal names (a copy of the rewind icon made
  before the plays, given in place of the play icon from the first replacement on): the
  generator refuses to write unless every read draws what the case as written draws;
- a source and a target made alike, then the source faded out: Manim's morph leaves the
  source as it was, so the fade draws the source as made (the build admits it).

Each case's `expect` is stated before it was recorded.
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

from _golden import write  # noqa: E402
from _scene_loop import record  # noqa: E402

FPS = 10
LINE = "REPLACED_SOURCE_REUSED: Manim's source holds the target's points and style after the play"
WHITE = {"color": "#FFFFFF"}
SOLID = {"color": WHITE, "fill_opacity": 1, "stroke_width": 0}
AT = [-0.6, -2.3, 0.0]


def icons(play: str = "g_icon", rewind: str = "g_rew") -> list:
    """The owner's `play_icon(scale=0.2)` and `rewind_icon(scale=0.2)`, both moved to `AT`."""
    return [["new", play, "Triangle", SOLID], ["do", play, "rotate", [-math.pi / 2]],
            ["do", play, "scale", [0.2]], ["do", play, "move_to", [{"point": AT}]],
            ["new", "t1", "Triangle", SOLID], ["do", "t1", "rotate", [math.pi / 2]],
            ["let", "t2", "t1", "copy", []], ["new", rewind, "VGroup", "$t1", "$t2"],
            ["do", rewind, "arrange", [{"point": [1.0, 0.0, 0.0]}], {"buff": -0.25}], ["do", rewind, "scale", [0.2]],
            ["do", rewind, "move_to", [{"point": AT}]]]


OTHER = [["new", "other", "Dot", [2.0, 0.0, 0.0]], ["new", "rq", "rate_ease_in_quad"]]


def s13(remedy: bool) -> dict:
    """The S13_Rewind shape: FadeIn(g_icon), ReplacementTransform(g_icon, g_rew), then
    other.animate.shift(UP) beside ReplacementTransform(g_rew, g_icon) (run time 1.4, rate
    ease_in_quad), then FadeOut(VGroup(other, g_icon)). With the remedy, `g_copy =
    g_rew.copy()` is made with the objects and stands for g_icon after the first play."""
    later = "g_copy" if remedy else "g_icon"
    steps = icons() + OTHER + ([["let", "g_copy", "g_rew", "copy", []]] if remedy else []) + [
        ["new", "f0", "FadeIn", "$g_icon", {"run_time": 0.6}],
        ["new", "r1", "ReplacementTransform", "$g_icon", "$g_rew", {"run_time": 0.3}]]
    third = [["let", "ob", "other", "animate", [], {"run_time": 1.4, "rate_func": "$rq"}],
             ["let", "up", "ob", "shift", [{"point": [0.0, 1.0, 0.0]}]],
             ["new", "r2", "ReplacementTransform", "$g_rew", f"${later}", {"run_time": 1.4, "rate_func": "$rq"}]]
    fourth = [["new", "grp", "VGroup", "$other", f"${later}"], ["new", "f1", "FadeOut", "$grp"]]
    watch = ["g_icon", "g_rew", "other"] + (["g_copy"] if remedy else [])

    def expect(r):
        if remedy:
            return True
        icon_as_rewind = np.allclose(r.box(1, "g_icon"), r.box(1, "g_rew"), atol=1e-9)
        stays = np.allclose(r.box(2, "g_icon"), r.box(1, "g_rew"), atol=1e-9)
        return True if icon_as_rewind and stays else f"icon_as_rewind={icon_as_rewind}, stays={stays}"

    name = "S13_Rewind shape, " + ("with the remedy: a copy of g_rew in g_icon's place" if remedy else "as written")
    return {"name": name, "line": LINE, "steps": steps, "add": ["other"],
            "plays": [["f0"], ["r1"], {"steps": third, "play": ["up", "r2"]}, {"steps": fourth, "play": ["f1"]}],
            "watch": watch, "expect": expect, "fps": FPS}


def alike() -> dict:
    """Square a and Square b made alike at one place; ReplacementTransform(a, b), then FadeOut(a)."""
    steps = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "move_to", [{"point": [1.0, 1.0, 0.0]}]],
             ["let", "b", "a", "copy", []], ["new", "r", "ReplacementTransform", "$a", "$b"],
             ["new", "f", "FadeOut", "$a"]]

    def expect(r):
        same = np.allclose(r.box(0, "a", 0), r.box(0, "a"), atol=1e-12) and \
            np.allclose(r.box(1, "a", 0), r.box(0, "a", 0), atol=1e-12)
        return True if same else "the source moved"

    return {"name": "a source and a target made alike, then FadeOut of the source", "line": LINE, "steps": steps,
            "add": ["a"], "plays": [["r"], ["f"]], "watch": ["a", "b"], "expect": expect, "fps": FPS}


CASES = [s13(False), s13(True), alike()]


if __name__ == "__main__":
    records = [record(**c) for c in CASES]
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from replaced_source_reads import pictures, same  # noqa: E402

    written, remedied = pictures(records[0]), pictures(records[1])
    if len(written) != len(remedied) or not all(same(a, b) for a, b in zip(written, remedied, strict=True)):
        sys.exit("the remedy does not draw what the case as written draws in Manim")
    if "--check" in sys.argv:
        print(f"{len(records)} cases agree with their predicates; the remedy draws the case as written")
    else:
        out = write("replaced_source", records, __file__)
        print(f"{out.name}: {len(records)} cases, {out.stat().st_size} bytes")
