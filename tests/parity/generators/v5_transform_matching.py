"""Golden: Manim CE 0.20.1's `TransformMatchingShapes`, frame by frame (C3 V5 M3; the
runner and the golden's fields are `_v5_morph.py`'s, its members' units in turn): which
member of the source goes to which of the target by shape, what fades, and the
mismatch options.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_matching.py

**Hash order.** The release iterates the two families' keys through sets of hashes, so
which of two keys comes first (a square's and a circle's, under a lag) follows
`PYTHONHASHSEED`. The generator re-runs itself under one pinned seed (without `-I`,
which would drop the variable; `-s -P` keep its isolation from the user's site and the
working directory), so the golden records one order: seed 2, under which the release
iterates the keys in the source's order, the order this side pairs and lags them in (a
named difference; under seed 0 the two lagged cases' first two keys come the other way).
"""

from __future__ import annotations

import os
import sys
from pathlib import Path

SEED = "2"
if os.environ.get("PYTHONHASHSEED") != SEED or sys.flags.ignore_environment:  # `-I` drops the variable
    os.execve(sys.executable, [sys.executable, "-s", "-P", __file__, *sys.argv[1:]],
              {**os.environ, "PYTHONHASHSEED": SEED})

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _v5_morph import generate  # noqa: E402

BLUE, RED, YELLOW, GREEN = ({"color": c} for c in ("#58C4DD", "#FC6255", "#FFFF00", "#83C167"))


def at(name, x, y):
    return ["do", name, "shift", [[x, y, 0.0]]]


# A square, a circle and a triangle into a larger square elsewhere, a circle, and a
# pentagon: the square and the circle match (a move and an even scale keep the key).
SOURCE = [["new", "s0", "Square", {"side_length": 1.0}], at("s0", -2.5, 1.5),
          ["new", "s1", "Circle", {"radius": 0.5}], at("s1", -2.5, -0.5), ["do", "s1", "set_color", [RED]],
          ["new", "s2", "Triangle"], ["do", "s2", "scale", [0.6]], at("s2", -1.0, -2.0),
          ["new", "a", "VGroup", "$s0", "$s1", "$s2"]]
TARGET = [["new", "t0", "Circle", {"radius": 1.0, "fill_opacity": 0.5}], at("t0", 2.0, 1.5),
          ["do", "t0", "set_color", [YELLOW]],
          ["new", "t1", "Square", {"side_length": 2.0}], at("t1", 1.5, -1.0),
          ["new", "t2", "RegularPolygon", {"n": 5}], ["do", "t2", "scale", [0.7]], at("t2", -1.0, 2.5),
          ["do", "t2", "set_color", [GREEN]],
          ["new", "b", "VGroup", "$t0", "$t1", "$t2"]]
# Two squares into one: the key's members align with the target's repeated.
TWO_SQUARES = [["new", "s0", "Square", {"side_length": 1.0}], at("s0", -2.5, 1.5),
               ["new", "s1", "Square", {"side_length": 0.5}], at("s1", -2.5, -1.0),
               ["new", "s2", "Circle", {"radius": 0.4}], at("s2", -1.0, 0.0),
               ["new", "a", "VGroup", "$s0", "$s1", "$s2"]]
ONE_SQUARE = [["new", "t0", "Square", {"side_length": 1.5}], at("t0", 2.0, 0.5),
              ["new", "t1", "Circle", {"radius": 0.8}], at("t1", 2.0, -2.0), ["do", "t1", "set_color", [BLUE]],
              ["new", "b", "VGroup", "$t0", "$t1"]]
NOTHING_ALIKE = [["new", "t0", "Triangle"], at("t0", 2.0, 0.0), ["new", "b", "VGroup", "$t0"]]


def case(name, steps, kwargs=None, frames=15):
    return dict(name=name, frames=frames, play="f", add=["a"], after=["b"], group=True,
                steps=steps + [["new", "f", "TransformMatchingShapes", "$a", "$b",
                                {"run_time": frames / 30, **(kwargs or {})}]])


def key_mapped(a, b):
    """A key_map pairing the source's square with the target's pentagon (Manim's keys)."""
    key = manim.TransformMatchingShapes.get_mobject_key
    return manim.TransformMatchingShapes(a, b, key_map={key(a[0]): key(b[2])}, run_time=0.5)


CASES = [
    case("the matching shapes morph, the rest fade toward the target's", SOURCE + TARGET),
    case("transform_mismatches: the rest morph too", SOURCE + TARGET, {"transform_mismatches": True}),
    case("fade_transform_mismatches: the rest fade-transform", SOURCE + TARGET, {"fade_transform_mismatches": True}),
    case("two members of one key into one: the target's repeated", TWO_SQUARES + ONE_SQUARE),
    case("nothing alike: everything fades, the source toward the target's centre", SOURCE[:-1] +
         [["new", "a", "VGroup", "$s0", "$s1"]] + NOTHING_ALIKE),
    case("a lag and an arc, given to the members, the mismatches morphing", SOURCE + TARGET,
         {"lag_ratio": 0.2, "path_arc": 1.0, "transform_mismatches": True}),
    case("a lag given to the members, the rest fading", SOURCE + TARGET, {"lag_ratio": 0.5}),
    case("transform_mismatches with nothing left in the target: the rest shrink to the origin",
         SOURCE + TARGET[:-1] + [["new", "b", "VGroup", "$t0", "$t1"]], {"transform_mismatches": True}),
    dict(name="a key_map: the square fade-transforms onto the pentagon", frames=15, play="f", add=["a"], after=["b"],
         group=True, extra={"key_mapped": key_mapped}, steps=SOURCE + TARGET + [["new", "f", "key_mapped", "$a", "$b"]]),
]

if __name__ == "__main__":
    generate("v5_transform_matching", CASES, __file__)
