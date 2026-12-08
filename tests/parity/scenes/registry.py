"""The composed parity set: what is registered for each scene (C3 composite, "Parity
registration"). Data only; imports nothing, so the generator (under the pinned Manim)
and the comparison (under Palladion) read the same registration.

A scene registers:
  frames      how many frames it has at 30 fps, and which are registered ("all", or a
              list). Frame 0 is the first frame; a play of n frames shows progress k/n
              on its k-th frame and the next leaf's first frame shows its end state.
  quantities  what `tests/parity/measure.py` reads at each registered frame: the ink of
              a colour, inside a window (x0, y0, x1, y1 in units) where one colour is
              worn by shapes read separately. A quantity with `level` also registers
              the code its ink reads (A3: a white shape at half opacity reads 128 +- 1).
  rows        the rows of the coverage table it exercises, by their Manim names.
  use         the owner count of its heaviest row: the order of the set.
  plays       (scenes of Manim's frame clock only) the frames of each play and wait.
  needs       the C3 milestones whose vocabulary its Palladion script is written in. A
              scene whose `needs` are all on trunk has its script in
              `composed_palladion.py`; a rendered comparison also needs K9.

At a frame where Manim's own frame gives a quantity no reading (ink fainter than
`measure.MIN_PLATEAU`, as on the first frame of a `FadeIn`), nothing is compared.
"""

RGB = ("red", "green", "blue")
STILL = {"count": 15, "registered": [0]}


def moving(count):
    return {"count": count, "registered": "all"}


def inks(*colours):
    return [{"colour": c} for c in colours]


SCENES = [
    # ------------------------------------------------------------------ placement
    {"scene": "MoveToAndShift", "use": 40530, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["move_to", "shift", "set_x", "set_y", "Square", "Circle", "Rectangle"], "needs": ["V3.M2", "V4"]},
    {"scene": "MoveToAlignedEdge", "use": 40530, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["move_to", "get_corner", "Rectangle", "Square", "Circle"], "needs": ["V3.M2", "V4"]},
    {"scene": "GroupPlacement", "use": 30009, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["VGroup", "move_to", "next_to", "get_center"], "needs": ["V3.M2", "V4"]},
    {"scene": "NextTo", "use": 18410, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["next_to"], "needs": ["V3.M2", "V4"]},
    {"scene": "NextToDiagonalAndPoint", "use": 18410, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["next_to"], "needs": ["V3.M2", "V4"]},
    {"scene": "AnimateMoveShiftScale", "use": 16383, "frames": moving(57), "quantities": inks(*RGB),
     "rows": ["animate", "move_to", "shift", "scale", "smooth", "linear"], "needs": ["V3.M3", "V4"]},
    {"scene": "AnimatePlacement", "use": 16383, "frames": moving(66), "quantities": inks(*RGB),
     "rows": ["animate", "next_to", "stretch_to_fit_width", "set_x", "to_edge", "stretch"],
     "needs": ["V3.M3", "V4"]},
    {"scene": "TrackerDrivesShapes", "use": 11992, "frames": moving(90), "quantities": inks(*RGB),
     "rows": ["ValueTracker", "get_value", "set_value", "always_redraw", "add_updater", "Dot", "Rectangle"],
     "needs": ["V3.M3", "V4 (expression parameters)"]},
    {"scene": "FollowersOfMovingShapes", "use": 7571, "frames": moving(81), "quantities": inks(*RGB),
     "rows": ["add_updater", "next_to", "always_redraw", "Line", "ValueTracker"],
     "needs": ["V3.M3", "V4 (expression parameters)"]},
    {"scene": "LineDotRectangle", "use": 7571, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["Line", "Dot", "Rectangle"], "needs": ["V4"]},
    {"scene": "Arrange", "use": 7398, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["arrange", "VGroup"], "needs": ["V3.M2", "V4"]},
    {"scene": "ArrangeDownAligned", "use": 7398, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["arrange", "to_corner"], "needs": ["V3.M2", "V4"]},
    {"scene": "ScaleAndStretch", "use": 2629, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["scale", "stretch", "stretch_to_fit_height"], "needs": ["V3.M2", "V4"]},
    {"scene": "AlignTo", "use": 2569, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["align_to"], "needs": ["V3.M2", "V4"]},
    {"scene": "CircleArrowDashedLine", "use": 2539, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["Circle", "Arrow", "DashedLine"], "needs": ["V4"]},
    {"scene": "SurroundingAndRounded", "use": 2058, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["SurroundingRectangle", "RoundedRectangle"], "needs": ["V4"]},
    {"scene": "PolygonArcSquare", "use": 1036, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["Polygon", "Arc", "move_arc_center_to", "Square"], "needs": ["V4"]},
    {"scene": "FitAndRotate", "use": 765, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["rotate", "scale_to_fit_width"], "needs": ["V3.M2", "V4"]},
    {"scene": "ToEdgeAndCorner", "use": 634, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["to_corner", "to_edge"], "needs": ["V3.M2", "V4"]},
    {"scene": "ElapsedTimeUpdaters", "use": 391, "frames": moving(60), "quantities": inks(*RGB),
     "rows": ["add_updater", "increment_value", "shift", "rotate", "always_redraw"],
     "needs": ["V1 (elapsed seconds)", "V5.M5"]},
    {"scene": "GroupsReduceDifferentPoints", "use": 382, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["Group", "VGroup", "VMobject", "next_to"], "needs": ["V3.M2"]},
    {"scene": "TriangleDoubleArrowEllipse", "use": 267, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["Triangle", "DoubleArrow", "Ellipse"], "needs": ["V4"]},
    {"scene": "ArrangeInGridAndMatch", "use": 78, "frames": STILL, "quantities": inks(*RGB),
     "rows": ["arrange_in_grid", "match_x", "match_width"], "needs": ["V3.M2", "V4"]},
    # ------------------------------------------------------------------ animations
    {"scene": "FadeWithShiftAndScale", "use": 40609, "frames": moving(72), "quantities": inks(*RGB),
     "rows": ["FadeIn", "FadeOut"], "needs": ["V5.M1", "V4"]},
    {"scene": "CreateShapes", "use": 14529, "frames": moving(66), "quantities": inks(*RGB),
     "rows": ["Create", "Line", "Square", "Circle"], "needs": ["V5.M2", "V4"]},
    {"scene": "IndicateShapes", "use": 11912, "frames": moving(36), "quantities": inks(*RGB),
     "rows": ["Indicate"], "needs": ["V5.M1", "V4"]},
    {"scene": "LaggedGroups", "use": 4059, "frames": moving(126), "quantities": inks(*RGB),
     "rows": ["LaggedStart", "AnimationGroup", "animate", "shift"], "needs": ["V3.M3", "V4"]},
    {"scene": "GrowShapes", "use": 2769, "frames": moving(36), "quantities": inks(*RGB),
     "rows": ["GrowArrow", "GrowFromCenter", "GrowFromEdge", "Arrow"], "needs": ["V5.M1", "V4"]},
    {"scene": "RotateAndMoveAlongPath", "use": 201, "frames": moving(66), "quantities": inks(*RGB),
     "rows": ["Rotate", "MoveAlongPath", "Arc"], "needs": ["V5.M1", "V4"]},
    # ------------------------------------------------------------------ opacity
    {"scene": "HalfOpacityOverBlack", "use": 1938, "frames": STILL,
     "quantities": [{"colour": "white", "window": (-6.0, -2.0, -2.0, 2.0), "level": 128, "name": "fill_opacity"},
                    {"colour": "white", "window": (-1.5, -2.0, 1.5, 2.0), "level": 128, "name": "set_opacity"},
                    {"colour": "white", "window": (2.5, -2.0, 6.5, 2.0), "level": 128, "name": "stroke_opacity"}],
     "rows": ["set_opacity", "Square", "Circle", "Line"], "needs": ["V3.M2", "V4"]},
]

# Rate functions through an animated coordinate, three to a scene in the order of use:
# the owner's count of the first of each three orders the scene.
RATE_USE = [3357, 142, 50, 18, 4, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0]
for _i, _use in enumerate(RATE_USE):
    SCENES.append({"scene": f"RateFunctions{_i + 1:02d}", "use": _use, "frames": moving(36),
                   "quantities": inks(*RGB[:3 if _i < 15 else 2]),
                   "rows": ["rate functions %d-%d of composed_manim.RATE_FUNCTIONS" % (3 * _i + 1, min(3 * _i + 3, 47)),
                            "animate", "shift"],
                   "needs": ["V3.M2 (rate functions)", "V3.M3", "V4"]})

SCENES.sort(key=lambda s: -s["use"])

# Manim's frame clock: run times that are not whole frames. `plays` is the number of
# frames the pinned release shows for each play and wait, in order; every frame is
# registered by its absolute index, and the comparison is made with
# `frame_clock="manim"` (composite AD5), under which a translation's plays and waits
# take these frames and a stepped value takes a zero step on the first frame of each.
CLOCK_SCENES = [
    {"scene": "FractionalPlayAndWaits", "use": 85924, "clock": "manim", "plays": [16, 15, 16, 42, 7],
     "frames": moving(96), "quantities": inks(*RGB),
     "rows": ["play", "wait", "run_time", "add_updater", "animate", "shift"],
     "needs": ["V3.M3 (frame_clock)", "V5.M5 (zero step)", "V4"]},
    {"scene": "ShortMemberInAPlay", "use": 85924, "clock": "manim", "plays": [39, 15],
     "frames": moving(54), "quantities": inks(*RGB),
     "rows": ["play", "run_time", "animate", "shift", "stretch"],
     "needs": ["V3.M3 (frame_clock)", "V4"]},
    {"scene": "TimeStepAcrossPlays", "use": 85924, "clock": "manim", "plays": [15, 30, 16, 12, 30],
     "frames": moving(103), "quantities": inks(*RGB),
     "rows": ["play", "wait", "add_updater", "increment_value", "always_redraw", "ValueTracker", "shift"],
     "needs": ["V3.M3 (frame_clock)", "V5.M5 (zero step)", "V1 (elapsed seconds)", "V4"]},
]
ALL = SCENES + CLOCK_SCENES
BY_NAME = {s["scene"]: s for s in ALL}
FPS = 30
