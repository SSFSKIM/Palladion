"""Golden: Manim CE 0.20.1's `.animate` of a line's ends, frame by frame (C3 V5, M1: the
rows `.animate.put_start_and_end_on` and `.animate.set_angle`; the runner and the
golden's fields are `_v5.py`'s, which builds a chain as `play` does).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_animate.py

Manim interpolates every control point of the line along the chord to its target; the
points of a `Line` stay on the line between its interpolated ends. (Two `.animate`
chains of one object written before either plays share Manim's one `target`, so a
`Succession` of them is not a case: the earlier animation is a `Rotate`.)
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

LINE = [["new", "ln", "Line", [-1.0, 0.0, 0.0], [1.0, 0.5, 0.0]]]
TURNED = [["new", "ln", "Line", [0.0, 0.0, 0.0], [2.0, 1.0, 0.0], {"buff": 0.25}],
          ["do", "ln", "rotate", [0.4]], ["do", "ln", "shift", [[-1.0, 0.5, 0.0]]]]


def chain(*calls) -> list:
    steps = [["let", "c", "ln", "animate", []]]
    return steps + [["let", "c", "c", name, args] for name, args in calls]


CASES = [
    dict(name="A line's ends put on others", frames=30, play="c", watch=["ln"], add=["ln"],
         steps=LINE + chain(("put_start_and_end_on", [[0.0, -1.0, 0.0], [2.5, 1.0, 0.0]]))),
    dict(name="A line's ends swapped: it collapses half way", frames=30, play="c", watch=["ln"], add=["ln"],
         steps=LINE + chain(("put_start_and_end_on", [[1.0, 0.5, 0.0], [-1.0, 0.0, 0.0]]))),
    dict(name="A turned line with a buff put on ends, linear, in two seconds", frames=60, play="c", watch=["ln"],
         add=["ln"], steps=TURNED + [["new", "lin", "rate_linear"],
                                     ["let", "c", "ln", "animate", [], {"run_time": 2, "rate_func": "$lin"}],
                                     ["let", "c", "c", "put_start_and_end_on", [[1.0, 1.0, 0.0], [-0.5, -2.0, 0.0]]]]),
    dict(name="A line set to an angle about its start", frames=30, play="c", watch=["ln"], add=["ln"],
         steps=TURNED + chain(("set_angle", [2.0]))),
    dict(name="A line set to an angle about a point", frames=30, play="c", watch=["ln"], add=["ln"],
         steps=LINE + chain(("set_angle", [-1.0], ))[:1] + [
             ["let", "c", "c", "set_angle", [-1.0], {"about_point": [0.5, -1.0, 0.0]}]]),
    dict(name="A line's ends put on others after a turn on the timeline", frames=60, play="s", watch=["ln"],
         add=["ln"], steps=LINE + [
             ["new", "first", "Rotate", "$ln", {"angle": 0.8}],
             ["let", "then", "ln", "animate", []],
             ["let", "then", "then", "put_start_and_end_on", [[-2.0, -1.0, 0.0], [0.0, 0.5, 0.0]]],
             ["new", "s", "Succession", "$first", "$then"]]),
    # Manim's target is one planar similarity of the family, and a chord blend toward it
    # is a similarity at every instant: points off the line are exact too.
    dict(name="An arced line's ends put on others", frames=30, play="c", watch=["ln"], add=["ln"],
         steps=[["new", "ln", "Line", [-1.0, 0.0, 0.0], [1.0, 0.5, 0.0], {"path_arc": 1.2}]] + chain(
             ("put_start_and_end_on", [[0.0, -1.0, 0.0], [2.5, 1.0, 0.0]]))),
    dict(name="An arced line set to an angle", frames=30, play="c", watch=["ln"], add=["ln"],
         steps=[["new", "ln", "Line", [-1.0, 0.0, 0.0], [1.0, 0.5, 0.0], {"path_arc": -0.8}]] + chain(
             ("set_angle", [2.5]))),
    dict(name="An arrow set to an angle: its tip turns with it", frames=30, play="c", watch=["ln"], add=["ln"],
         steps=[["new", "ln", "Arrow", [-1.0, 0.0, 0.0], [1.5, 0.5, 0.0]]] + chain(("set_angle", [2.0]))),
]

if __name__ == "__main__":
    generate("v5_animate", CASES, __file__)
