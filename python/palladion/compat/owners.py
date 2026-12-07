"""What the classification files leave to the SDK, as a committed mapping `regen.py`
joins with them (C3 AD3; the coverage table, `docs/doperpowers/ledgers/p1-c3-coverage/`).

The classification says what each Manim name is. This file says, for C3's rows, which
child of C3 makes it true (the design session's assignment of 2026-12-07), where a
`general` row's name lives in the SDK, and which `general` rows do not raise because
the SDK keeps the Manim name for its counterpart. Each exception carries its reason.
A row of the classification changes only through the design session; a change here is
the SDK's own.
"""

from __future__ import annotations

# -- who builds what ----------------------------------------------------------------------
# A class family of classification-classes.txt (its '# -- <family>' line, up to a
# parenthesis) to the child of C3 that builds it.
FAMILY_CHILD = {
    ("mobjects", "base types and grouping"): "V3",
    ("mobjects", "frame"): "V4",
    ("mobjects", "arcs"): "V4",
    ("mobjects", "labelled shapes"): "V4",
    ("mobjects", "lines"): "V4",
    ("mobjects", "polygons"): "V4",
    ("mobjects", "shape matchers"): "V4",
    ("mobjects", "arrow tips"): "V4",
    ("mobjects", "graphs"): "V9",
    ("mobjects", "coordinate systems and plots"): "V7",
    ("mobjects", "logo"): "V3",
    ("mobjects", "matrices and tables"): "V6",
    ("mobjects", "braces"): "V6",
    ("mobjects", "LaTeX"): "V6",
    ("mobjects", "numbers"): "V6",
    ("mobjects", "vector fields"): "V7",
    ("mobjects", "things that change with time"): "V7",
    ("mobjects", "3D"): "V7",  # the coordinate logic of ThreeDAxes and ParametricSurface; C5 draws them
    ("mobjects", "OpenGL renderer: classes with no Cairo twin"): "V3",  # the twins of two base types
    ("animations", "base and timing"): "V5",
    ("animations", "creation"): "V5",
    ("animations", "fading"): "V5",
    ("animations", "growing"): "V5",
    ("animations", "indication"): "V5",
    ("animations", "movement"): "V5",
    ("animations", "numbers"): "V5",
    ("animations", "rotation"): "V5",
    ("animations", "specialized"): "V5",
    ("animations", "transforms"): "V5",
    ("animations", "updaters as animations"): "V5",
    ("rate_functions", ""): "V3",
}

# A name whose child is not its family's.
NAME_CHILD = {
    "Brace": "V4", "BraceBetweenPoints": "V4", "ArcBrace": "V4",
    "BarChart": "V9", "SampleSpace": "V9",
    # Animations that stand on V6's numbers and syntax trees (composite 1ee59b2).
    "ChangingDecimal": "V6", "ChangeDecimalToValue": "V6", "TransformMatchingTex": "V6",
    # V3's own rows that need the timeline compile (M3): the trackers and Manim's groups.
    "ValueTracker": "V3-M3", "ComplexValueTracker": "V3-M3",
    "AnimationGroup": "V3-M3", "LaggedStart": "V3-M3", "LaggedStartMap": "V3-M3", "Succession": "V3-M3",
}

# Camera and scene classes, which have no families, to their child.
CAMERA_CHILD = {
    "Camera": "V7", "MovingCamera": "V7", "MovingCameraScene": "V7", "MappingCamera": "V5",
    "VectorScene": "V7", "LinearTransformationScene": "V7", "Scene": "V3",
}

# -- where a general row's name lives -----------------------------------------------------
# The SDK's receivers today: "top" (a name of `from palladion import *`), "Mobject" (every
# handle), "Scene", "Animation" (every timeline leaf), "config", and "subclass:<base>" (a
# hook a subclass defines). A receiver that is not built yet is "animate" (`.animate`'s
# builder, M3), "tracker" (M3), "camera" (the camera node, V7) or "class:<Name>" (a class
# of the vocabulary a child builds); its rows are pending on that child.
#
# A method's receivers come from the release (usage.json's method_owners, and the cameras
# file for Scene's own methods): Manim's Mobject and VMobject give "Mobject", Scene
# "Scene", Animation "Animation", and a name only a vocabulary class defines goes to that
# class. A name the release defines on no class (an instance attribute) or only on a class
# that is itself an idiom takes its family's receiver here.
FAMILY_RECEIVER = {
    "points": "Mobject", "state": "Mobject", "updaters": "Mobject",
    "timeline": "Scene", "scene": "Scene", "camera2d": "camera",
}
# Read or assigned rather than called: the diagnostic is raised on that access.
ATTRIBUTES = {"points": "set", "target": "get", "saved_state": "get", "updaters": "get", "mobjects": "get",
              "time": "get", "camera": "get", "frame": "get", "frame_center": "get", "frame_height": "get",
              "frame_width": "get"}

# -- general rows the SDK keeps -----------------------------------------------------------
# (section, family or class row, name or None for every name of it) -> (child, reason).
# A kept row is checked to be at its receiver and not to raise.
KEPT = {
    ("scenes", "Scene", None): ("V3", "AD12's Scene: a scene is a value, and the Manim name stands for it"),
    ("scenes", "Scene: camera", None): ("V7", "`scene.camera` is the camera node, under Manim's name"),
    ("methods", "camera2d", None): ("V7", "the 2D camera node keeps Manim's names: `camera.frame.animate...`"),
    ("methods", "updaters", "always"): (
        "V3-M3", "AD2: `mob.always.<placement>(...)` is continuous anchoring, under Manim's own name (M3's `always`)"),
    ("methods", "scene", "clear"): (
        "V3-M3", "classification-cameras.txt lists Scene.clear in `Scene: tree` (same) and the vocabulary in "
                 "`scene` (general): the design session rules which; until then it neither raises nor exists"),
    ("names", "tex-templates", None): ("V6", "a template is honoured as written by `engine=\"tex\"` (V6)"),
    ("config", "frame-size", None): ("V3", "the frame's sizes read as the theme's constants"),
    ("hooks", "mobject-points", None): (
        "V3", "a shape class builds its points in `generate_points` (Z4), as Manim's do, and a class may define "
              "`init_points` and `add_tip` as Manim's Line and TipableVMobject do"),
    ("mobjects", "vector fields", "VectorField"): (
        "V7", "classification-classes.txt has VectorField both general (the base) and root I1's name of "
              "ArrowVectorField: the design session rules which"),
}

# Names of a general family the SDK answers nowhere, with the reason.
SKIP = {
    ("methods", "timeline", "duration"): "no class of the release defines it (an attribute name scenes read on "
                                         "their own objects), and AD3's speech duration is `narration.duration`",
}

# -- concrete forms ---------------------------------------------------------------------
# A line to write, added to the row's note where the note names the mechanism only.
EXAMPLES = {
    ("methods", "timeline"): "scene.timeline = Sequential(FadeIn(a), Wait(1), Parallel(FadeIn(b), FadeIn(c)))",
    ("scenes", "Scene: timeline"): "scene.timeline = Sequential(FadeIn(a), Wait(1), Parallel(FadeIn(b), FadeIn(c)))",
    ("hooks", "scene-construct"): "scene = Scene(); scene.add(...); scene.timeline = Sequential(...); run(scene)",
    ("scenes", "Scene: body"): "scene = Scene(); scene.add(...); scene.timeline = Sequential(...); run(scene)",
}

# -- rows AD3 diagnoses outside a general family --------------------------------------
# (section, family, name, receiver, child, form).
EXTRA = [
    ("methods", "tracker", "get_value", "tracker", "V3-M3",
     "AD3: `get_value()` returns the expression `tracker.value`, so what is built from it follows the tracker; "
     "using it as a number raises, naming that form"),
]
