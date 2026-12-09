"""Golden: Manim CE 0.20.1's `ChangeSpeed` (`animation/speedmodifier.py`), frame by frame
(C3 V5; the runner and the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_speedmodifier.py

A program's `speedinfo` step makes the dict `ChangeSpeed` takes from (node, speed)
pairs (a program's keywords have string keys); the test gives its side the same name.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402


def speedinfo(pairs) -> dict:
    return {float(k): float(v) for k, v in pairs}


EXTRA = {"speedinfo": speedinfo}

SQUARE = [["new", "sq", "Square", {"side_length": 1.0, "fill_opacity": 0.5}], ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
PAIR = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
        ["new", "b", "Triangle"], ["do", "b", "shift", [[1.5, -1.0, 0.0]]]]
# Two members on different objects: a recorded move of `a` and a turn of `b`.
MEMBERS = PAIR + [["let", "ab", "a", "animate", []], ["let", "ma", "ab", "shift", [[1.0, 1.0, 0.0]]],
                  ["new", "rb", "Rotate", "$b", {"angle": 1.0}]]


def info(*pairs) -> list:
    return [["new", "info", "speedinfo", {"list": [list(p) for p in pairs]}, {}]]


def case(name, frames, steps, watch, add, **kw):
    return dict(name=name, frames=frames, play="f", watch=list(watch), add=list(add), steps=steps, extra=EXTRA, **kw)


CASES = [
    case("ChangeSpeed of one animation by its defaults: slowed to half and back, the held rate function", 40,
         SQUARE + info((0.5, 0.5), (1.0, 1.0)) + [["new", "r", "Rotate", "$sq", {"angle": 1.5707963267948966}],
                                                  ["new", "f", "ChangeSpeed", "$r", "$info"]], ["sq"], ["sq"]),
    case("ChangeSpeed of a move: a speed that goes to zero and back", 60,
         SQUARE + info((0.5, 0.0), (1.0, 1.0)) + [["let", "bld", "sq", "animate", []],
                                                  ["let", "mv", "bld", "shift", [[2.0, -1.0, 0.0]]],
                                                  ["new", "f", "ChangeSpeed", "$mv", "$info"]], ["sq"], ["sq"]),
    case("ChangeSpeed of an AnimationGroup under a lag", 60,
         MEMBERS + info((0.5, 0.5), (1.0, 1.0)) + [["new", "g", "AnimationGroup", "$ma", "$rb", {"lag_ratio": 0.5}],
                                                   ["new", "f", "ChangeSpeed", "$g", "$info"]], ["a", "b"], ["a", "b"]),
    case("ChangeSpeed of a LaggedStart with a rate_func given: faster, then slower, the last speed held to the end", 48,
         MEMBERS + info((0.25, 2.0), (0.75, 0.5)) + [
             ["new", "g", "LaggedStart", "$ma", "$rb", {"lag_ratio": 0.5}], ["new", "sm", "rate_smooth"],
             ["new", "f", "ChangeSpeed", "$g", "$info", {"rate_func": "$sm"}]], ["a", "b"], ["a", "b"]),
    case("ChangeSpeed with a rate_func given over a held smooth Rotate: linear replaces it", 15,
         SQUARE + info((0.0, 2.0), (1.0, 2.0)) + [["new", "r", "Rotate", "$sq", {"angle": 1.0}],
                                                  ["new", "lin", "rate_linear"],
                                                  ["new", "f", "ChangeSpeed", "$r", "$info", {"rate_func": "$lin"}]],
         ["sq"], ["sq"]),
    case("ChangeSpeed of an introducer, its speed falling to zero at the end", 30,
         SQUARE + info((1.0, 0.0)) + [["new", "fi", "FadeIn", "$sq", {"run_time": 0.5, "shift": [0.0, 1.0, 0.0]}],
                                      ["new", "f", "ChangeSpeed", "$fi", "$info"]], ["sq"], []),
    # Manim's outer remap replaces the inner ChangeSpeed's rate function, which the inner
    # remap reads at each frame: the two compose (the inner keeps `affects_speed_updaters`
    # off, since Manim allows one such ChangeSpeed unplayed at a time).
    case("ChangeSpeed of a ChangeSpeed: the two remaps compose", 40,
         SQUARE + info((0.5, 0.5), (1.0, 1.0)) + [
             ["new", "r", "Rotate", "$sq", {"angle": 1.5707963267948966, "run_time": 0.75}],
             ["new", "inner", "ChangeSpeed", "$r", "$info", {"affects_speed_updaters": False}],
             ["new", "f", "ChangeSpeed", "$inner", "$info"]], ["sq"], ["sq"]),
    case("ChangeSpeed whose rate function is set after construction", 40,
         SQUARE + info((0.5, 0.5), (1.0, 1.0)) + [["new", "r", "Rotate", "$sq", {"angle": 1.5707963267948966}],
                                                  ["new", "lin", "rate_linear"],
                                                  ["new", "f", "ChangeSpeed", "$r", "$info"],
                                                  ["do", "f", "set_rate_func", ["$lin"]]], ["sq"], ["sq"]),
    # The held reveal plays at the remapped rate: its member progress is the wrapper's.
    case("ChangeSpeed of a linear Create, its speed rising from zero", 30,
         SQUARE + info((0.0, 0.0), (1.0, 2.0)) + [["new", "lin", "rate_linear"],
                                                  ["new", "c", "Create", "$sq", {"rate_func": "$lin"}],
                                                  ["new", "f", "ChangeSpeed", "$c", "$info"]], ["sq"], []),
    # Write's run time is its default (1 s for fewer than 15 members), and the wrapper's
    # is that under the speeds.
    case("ChangeSpeed of a Write by its defaults, faster as it goes", 15,
         PAIR + [["new", "g", "VGroup", "$a", "$b"]] + info((0.0, 1.0), (1.0, 3.0)) + [
             ["new", "w", "Write", "$g"], ["new", "f", "ChangeSpeed", "$w", "$info"]], ["g"], []),
    case("ChangeSpeed of a ShowIncreasingSubsets, its speed rising from zero", 30,
         PAIR + [["new", "g", "VGroup", "$a", "$b"]] + info((0.0, 0.0), (1.0, 2.0)) + [
             ["new", "lin", "rate_linear"], ["new", "s", "ShowIncreasingSubsets", "$g", {"rate_func": "$lin"}],
             ["new", "f", "ChangeSpeed", "$s", "$info"]], ["g"], ["g"]),
    # A Succession runs its own clock (each member hands off when the remapped time passes
    # its end): ChangeSpeed rebuilds it with the remapped rate function.
    case("ChangeSpeed of a Succession: its members hand off on the remapped clock", 30,
         MEMBERS + info((0.0, 1.0), (0.5, 3.0), (1.0, 1.0)) + [["new", "g", "Succession", "$ma", "$rb"],
                                                               ["new", "f", "ChangeSpeed", "$g", "$info"]],
         ["a", "b"], ["a", "b"]),
]

if __name__ == "__main__":
    generate("v5_speedmodifier", CASES, __file__)
