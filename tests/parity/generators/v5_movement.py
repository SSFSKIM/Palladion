"""Golden: Manim CE 0.20.1's movement animations, frame by frame (C3 V5; the runner and
the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_movement.py

`MoveAlongPath` reads the path as it is at each frame: the cases with a group play the
animation that moves the path first, so Manim's subject reads the path of the same
frame (a group interpolates its members in order). The runner runs the scene's updaters
after each frame's interpolation, as `Scene.play` does.
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _v5 import generate  # noqa: E402


def subpaths(segments, at=(0.0, 0.0, 0.0)):
    """A path of straight subpaths apart, moved by `at` (Palladion's counterpart,
    `golden.EXTRA`, puts `at` on the path's node: a base placement, not its points)."""
    path = manim.VMobject()
    for a, b in segments:
        path.start_new_path(np.array(a, dtype=float))
        path.add_line_to(np.array(b, dtype=float))
    return path.shift(np.array(at, dtype=float))


RING = [[math.cos(t) * 1.3 + 0.2, math.sin(t) * 0.8 - 0.1, 0.0] for t in np.linspace(0, 2 * math.pi, 9)]
RING[-1] = RING[0]
CORNERS = [[-2.0, -1.0, 0.0], [1.0, -1.0, 0.0], [1.0, -1.0, 0.0], [1.0, -0.5, 0.0], [-1.0, 1.0, 0.0]]

DOT = [["new", "dot", "Dot"], ["do", "dot", "shift", [[0.3, 1.2, 0.0]]]]
SQUARE = [["new", "sq", "Square", {"side_length": 0.5}], ["do", "sq", "shift", [[-1.0, 1.0, 0.0]]]]
LINE = [["new", "line", "Line", [-2.0, -1.0, 0.0], [2.0, 1.0, 0.0]]]
RINGED = [["new", "ring", "VMobject"], ["do", "ring", "set_points_smoothly", [RING]]]
CORNERED = [["new", "corners", "VMobject"], ["do", "corners", "set_points_as_corners", [CORNERS]]]
ARC = [["new", "arc", "Arc", {"radius": 1.5, "start_angle": 0.3, "angle": 2.5}],
       ["do", "arc", "shift", [[0.5, -0.5, 0.0]]]]
PAIR = [["new", "a", "Square", {"side_length": 0.6}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
        ["new", "b", "Circle", {"radius": 0.3}], ["do", "b", "shift", [[-1.0, -0.5, 0.0]]],
        ["new", "g", "VGroup", "$a", "$b"]]

# Two subpaths apart of exactly equal lengths (horizontal, one x range): proportion 1/2 is
# exactly their boundary, and Manim's walk takes the first (its end, not the second's start).
LEVEL = [[[-1.0, -1.0, 0.0], [1.0, -1.0, 0.0]], [[-1.0, 1.0, 0.0], [1.0, 1.0, 0.0]]]
# Two subpaths apart whose boundary Manim's table puts on the second's side at proportion
# 1/2 only once the points are moved by AT: the table of the points before the move puts
# it on the first's (a search over composed segments found them).
SKEW = [[[-0.01, -0.62, 0.0], [1.11, 0.87, 0.0]], [[0.43, 0.32, 0.0], [1.55, 1.81, 0.0]]]
AT = [0.23, -0.91, 0.0]


def placed(mob, at):
    """`mob` in a group moved by `at` (Palladion's counterpart, `golden.EXTRA`: a rigid
    owner whose node is placed at `at`, holding `mob` as built)."""
    return manim.VGroup(mob).shift(np.array(at, dtype=float))


def follower(tracker):
    """A dot whose updater sets its position outright from `tracker` every frame
    (Palladion's counterpart, `golden.EXTRA`: a position that follows the tracker)."""
    d = manim.Dot()
    d.add_updater(lambda m: m.move_to(np.array([tracker.get_value(), 1.0, 0.0])))
    return d


CASES = [
    dict(name="A dot along a line by the defaults", frames=30, play="m", watch=["dot"], add=["dot", "line"],
         steps=DOT + LINE + [["new", "m", "MoveAlongPath", "$dot", "$line"]]),
    dict(name="A square along a smooth ring off the scene, linear, in two seconds", frames=60, play="m",
         watch=["sq"], add=["sq"], steps=SQUARE + RINGED + [
             ["new", "lin", "rate_linear"],
             ["new", "m", "MoveAlongPath", "$sq", "$ring", {"run_time": 2, "rate_func": "$lin"}]]),
    dict(name="Along corners of unequal sides, one of no length, there and back", frames=45, play="m",
         watch=["dot"], add=["dot", "corners"], steps=DOT + CORNERED + [
             ["new", "tb", "rate_there_and_back"],
             ["new", "m", "MoveAlongPath", "$dot", "$corners", {"run_time": 1.5, "rate_func": "$tb"}]]),
    dict(name="A group about its one centre along an arc, rushing in", frames=30, play="m", watch=["g"],
         add=["g", "arc"], steps=PAIR + ARC + [
             ["new", "ri", "rate_rush_into"],
             ["new", "m", "MoveAlongPath", "$g", "$arc", {"rate_func": "$ri"}]]),
    dict(name="A member of a group at the root along a line", frames=30, play="m", watch=["g"], add=["g", "line"],
         steps=PAIR + LINE + [["new", "m", "MoveAlongPath", "$a", "$line"]]),
    dict(name="Along a ring the timeline turns beside it", frames=30, play="grp", watch=["dot", "ring"],
         add=["dot", "ring"], steps=DOT + RINGED + [
             ["new", "lin", "rate_linear"],
             ["new", "r", "Rotate", "$ring", {"angle": 1.2, "about_point": [0.5, 0.5, 0.0]}],
             ["new", "m", "MoveAlongPath", "$dot", "$ring", {"rate_func": "$lin"}],
             ["new", "grp", "AnimationGroup", "$r", "$m"]]),
    dict(name="Along corners the timeline stretches and moves beside it", frames=30, play="grp",
         watch=["dot", "corners"], add=["dot", "corners"], steps=DOT + CORNERED + [
             ["let", "chain", "corners", "animate", []],
             ["let", "chain", "chain", "stretch", [2.0, 0]],
             ["let", "chain", "chain", "shift", [[0.0, 0.5, 0.0]]],
             ["new", "m", "MoveAlongPath", "$dot", "$corners"],
             ["new", "grp", "AnimationGroup", "$chain", "$m"]]),
    # Linear over 60 frames lands on proportion 1/2 at frame 30.
    dict(name="Along subpaths apart on the scene, not moved, linear, landing on their boundary", frames=60,
         play="m", watch=["dot"], add=["dot", "apart"], extra={"Subpaths": subpaths}, steps=DOT + [
             ["new", "apart", "Subpaths", LEVEL], ["new", "lin", "rate_linear"],
             ["new", "m", "MoveAlongPath", "$dot", "$apart", {"run_time": 2, "rate_func": "$lin"}]]),
    dict(name="Along subpaths apart whose node carries a base placement, landing on their boundary", frames=60,
         play="m", watch=["dot"], add=["dot", "apart"], extra={"Subpaths": subpaths}, steps=DOT + [
             ["new", "apart", "Subpaths", SKEW, {"at": AT}], ["new", "lin", "rate_linear"],
             ["new", "m", "MoveAlongPath", "$dot", "$apart", {"run_time": 2, "rate_func": "$lin"}]]),
    # The four below read the path once, at the move's start (the compile knows nothing
    # moves it during the move): as built where it stands as built, else where it stands.
    dict(name="Along subpaths apart under an owner placed on the scene, landing on their boundary", frames=60,
         play="m", watch=["dot"], add=["dot", "own"], extra={"Subpaths": subpaths, "Placed": placed}, steps=DOT + [
             ["new", "apart", "Subpaths", SKEW], ["new", "own", "Placed", "$apart", AT], ["new", "lin", "rate_linear"],
             ["new", "m", "MoveAlongPath", "$dot", "$apart", {"run_time": 2, "rate_func": "$lin"}]]),
    # A turn about a point off the ring's centre moves it as well (`Rotate`: `.animate.rotate`
    # turns where Manim carries points along chords, a deviation V3 names).
    dict(name="Along a ring an earlier animation moved and turned", frames=60, play="s", watch=["dot", "ring"],
         add=["dot", "ring"], steps=DOT + RINGED + [
             ["new", "r", "Rotate", "$ring", {"angle": 0.7, "about_point": [0.5, 0.5, 0.0]}],
             ["new", "m", "MoveAlongPath", "$dot", "$ring"],
             ["new", "s", "Succession", "$r", "$m"]]),
    dict(name="Two dots along one ring, lagged", frames=45, play="ls", watch=["dot", "dot2"],
         add=["dot", "dot2", "ring"], steps=DOT + RINGED + [
             ["new", "dot2", "Dot"], ["do", "dot2", "shift", [[-0.5, -1.0, 0.0]]],
             ["new", "m", "MoveAlongPath", "$dot", "$ring"],
             ["new", "m2", "MoveAlongPath", "$dot2", "$ring"],
             ["new", "ls", "LaggedStart", "$m", "$m2", {"lag_ratio": 0.5}]]),
    dict(name="A short move in a group beside a longer turn of something else", frames=60, play="grp",
         watch=["dot", "sq"], add=["dot", "sq", "corners"], steps=DOT + SQUARE + CORNERED + [
             ["new", "r", "Rotate", "$sq", {"angle": 2.0, "run_time": 2}],
             ["new", "m", "MoveAlongPath", "$dot", "$corners"],
             ["new", "grp", "AnimationGroup", "$m", "$r"]]),
    # Played together (`play(m, chain)`, not a group, which would suspend the dot's
    # updater): Manim runs the dot's updater after the interpolations every frame, so the
    # dot stays where the changing tracker puts it, and the move is overwritten. Manim's own
    # default is written out: without it Palladion's move takes the dot off the tracker.
    dict(name="A dot whose position follows a tracker the timeline changes", frames=30, play=["m", "chain"],
         watch=["fol"], add=["fol", "line"], extra={"Follower": follower}, steps=LINE + [
             ["new", "tr", "ValueTracker", -1.0], ["new", "fol", "Follower", "$tr"],
             ["let", "chain", "tr", "animate", []], ["let", "chain", "chain", "set_value", [1.5]],
             ["new", "m", "MoveAlongPath", "$fol", "$line", {"suspend_mobject_updating": False}]]),
]

if __name__ == "__main__":
    generate("v5_movement", CASES, __file__)
