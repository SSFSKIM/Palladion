"""What the classification files leave to the SDK, as a committed mapping `regen.py`
joins with them (C3 AD3; the coverage table, `docs/doperpowers/ledgers/p1-c3-coverage/`).

The classification says what each Manim name is. This file says, for C3's rows, which
child of C3 makes each one true (the design session's assignment of 2026-12-07 and its
rulings since), where in the SDK a name is written (its receiver), which `general`
names the SDK keeps rather than raises, and the form to write where a row's note names
a mechanism only. Every in-scope row ends with a check, a pending child or an exclusion
the classification makes; `regen.py` fails on a row this file cannot place. A row of the
classification changes only through the design session; a change here is the SDK's own.
"""

from __future__ import annotations

# -- who builds what ----------------------------------------------------------------------
# A family of the classification files (a class family's '# -- <family>' line, up to a
# parenthesis; a vocabulary family's id) to the child of C3 that builds its rows.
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
    ("mobjects", "OpenGL renderer: classes with no Cairo twin"): "V3",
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
    ("methods", "place"): "V3",
    ("methods", "read"): "V3",
    ("methods", "coords"): "V7",
    ("methods", "style"): "V3",
    ("methods", "tex"): "V6",
    ("methods", "tables"): "V6",
    ("methods", "lines"): "V4",  # each receiver's child is its class's: Angle V4, Flash V5
    ("methods", "graphs"): "V9",
    ("methods", "group"): "V3",
    ("methods", "copy"): "V3",
    ("methods", "path"): "V3",
    ("methods", "animate"): "V3-M3",
    ("methods", "tracker"): "V3-M3",
    ("methods", "layers"): "V3-M3",  # paint order by z_index, then by introduction: M3's paint slots
    ("methods", "scene-tree"): "V3",
    ("methods", "sections"): "V3-marks",
    ("methods", "sound"): "V3-marks",
    ("methods", "anim"): "V3-M3",
    ("methods", "camera2d"): "V7",
    ("methods", "background"): "V7",
    ("methods", "linear"): "V7",
    ("cameras", "Camera: background"): "V7",
    ("cameras", "MovingCamera: auto-zoom"): "V7",
    ("scenes", "Scene: tree"): "V3",
    ("scenes", "Scene: layers"): "V3-M3",
    ("scenes", "Scene: marks"): "V3-marks",  # sections, sounds, subcaptions: marks and assets M3 did not build
    ("scenes", "Scene: sound"): "V3-marks",
    ("scenes", "VectorScene: vectors"): "V7",
    ("scenes", "LinearTransformationScene: transforms"): "V7",
    ("animate", "animate-place"): "V3-M3",
    ("animate", "animate-style"): "V3-M3",
    ("animate", "animate-tracker"): "V3-M3",
    ("animate", "animate-data"): "V9",
    ("names", "directions"): "V3",
    ("names", "angles"): "V3",
    ("names", "buffers"): "V3",
    ("names", "colours"): "V3",
    ("names", "colour-type"): "V3-helpers",
    ("names", "stroke-enums"): "V3-helpers",
    ("names", "scales"): "V7",
    ("names", "numpy"): "V3",
    ("names", "rate-module"): "V3",
    ("names", "units"): "V3-helpers",
    ("names", "vectors"): "V3-helpers",
    ("names", "paths"): "V5",
    ("names", "labels-debug"): "V6",
    ("names", "det-text"): "V6",
    ("names", "sections-types"): "V3-marks",
}

# A name whose child is not its family's (or its receiver class's).
NAME_CHILD = {
    "Brace": "V4", "BraceBetweenPoints": "V4", "ArcBrace": "V4",
    "BarChart": "V9", "SampleSpace": "V9",
    "DashedVMobject": "V4",  # what DashedLine stands on (ruling of 2026-12-07)
    # Animations that stand on V6's numbers and syntax trees (composite 1ee59b2).
    "ChangingDecimal": "V6", "ChangeDecimalToValue": "V6", "TransformMatchingTex": "V6",
    # V3's own rows that need the timeline compile (M3): trackers, Manim's groups, anchoring.
    "ValueTracker": "V3-M3", "ComplexValueTracker": "V3-M3",
    "AnimationGroup": "V3-M3", "LaggedStart": "V3-M3", "LaggedStartMap": "V3-M3", "Succession": "V3-M3",
    "always": "V3-M3",
    # Graph layouts are V8's (the layout functions under V9's rows).
    "change_layout": "V8",
}

# A row whose child is not its name's or its receiver's: (receiver, name) -> (child, reason).
ROW_CHILD = {
    # `.animate`'s rows that M3's lowering does not build (review of M3, 2026-12-07).
    ("animate", "apply_function"): ("V5", "a pointwise map under `.animate` is a warp (AD8), V5's"),
    ("animate", "apply_complex_function"): ("V5", "a pointwise map under `.animate` is a warp (AD8), V5's"),
    ("animate", "set_angle"): ("V5", "a line's angle under `.animate`, V5's animation of a line's ends"),
    ("animate", "set_color_by_tex"): ("V6", "a method of MathTex's parts, V6's"),
    ("animate", "set_opacity_by_tex"): ("V6", "a method of MathTex's parts, V6's"),
    ("animate", "set_stroke_width"): ("C2+C5", "the method's own row is C2+C5's (OpenGL's stroke)"),
    ("animate", "change_bar_values"): ("V9", "a method of BarChart, V9's"),
    ("animate", "add_edges"): ("V9", "a method of Graph, V9's"),
    ("Animation", "path_arc"): ("V5", "a Transform's path, V5's"),
    ("Animation", "path_func"): ("V5", "a Transform's path, V5's"),
    ("Animation", "starting_mobject"): ("V5", "the copy a Transform interpolates from, V5's"),
}

# Camera and scene classes, which have no families: their child, and where their own
# methods (the cameras file's families) are written.
CAMERA_CHILD = {"Camera": "V7", "MovingCamera": "V7", "MovingCameraScene": "V7", "MappingCamera": "V3",
                "VectorScene": "V7", "LinearTransformationScene": "V7", "Scene": "V3"}
CAMERA_RECEIVER = {"Camera": "camera", "MovingCamera": "camera", "Scene": "Scene", "ZoomedScene": "subclass:Scene",
                   "VectorScene": "class:LinearTransformation", "LinearTransformationScene": "class:LinearTransformation"}

# -- where a name is written ---------------------------------------------------------------
# The SDK's receivers today: "top" (a name of `from palladion import *`), "Mobject" (every
# handle), "Scene", "Animation" (every timeline leaf), "config", and "subclass:<base>" (a
# hook a subclass defines). Receivers not built yet: "animate" (`.animate`'s builder, M3),
# "tracker" (M3), "camera" (the camera node, V7) and "class:<Name>" (a vocabulary class).
#
# A method's receivers come from the release (usage.json's method_owners, and the cameras
# file for Scene's own methods): Manim's Mobject and VMobject give "Mobject", Scene
# "Scene", Animation "Animation", and a name only a vocabulary class defines goes to the
# first such class by name (an OpenGL class read as its Cairo twin, a base read as below).
CLASS_ALIAS = {"TipableVMobject": "Line", "GenericGraph": "Graph", "ArrowTip": "ArrowTriangleTip",
               "VectorField": "ArrowVectorField"}
# A name the release defines on no class (an instance attribute), or only on classes that
# are not C3's, to its receiver, or to a tuple of receivers where several classes set it.
ATTRIBUTE_RECEIVER = {
    "radius": "class:Circle", "start": "class:Line", "end": "class:Line", "tip": "class:Arrow",
    "label": "class:LabeledLine", "brace": "class:BraceLabel", "number": "class:DecimalNumber",
    "value": "class:ValueTracker", "x_axis": "class:Axes", "y_axis": "class:Axes", "z_axis": "class:ThreeDAxes",
    "axes": "class:Axes", "x_range": "class:Axes", "y_range": "class:Axes", "x_length": "class:Axes",
    "y_length": "class:Axes", "coordinate_labels": "class:NumberPlane", "background_lines": "class:NumberPlane",
    "faded_lines": "class:NumberPlane", "plane": "class:LinearTransformation",
    "underlying_function": "class:FunctionGraph", "t_min": "class:ParametricFunction",
    "t_max": "class:ParametricFunction", "func": "class:Surface",
    "z_index": "Mobject", "fill_opacity": "Mobject", "stroke_opacity": "Mobject", "stroke_width": "Mobject",
    "font_size": "class:MathTex",
    "tex_string": "class:SingleStringMathTex", "tex_strings": "class:MathTex",
    "lines": ("class:Angle", "class:Flash"), "brackets": "class:Matrix", "elements": "class:Matrix", "bars": "class:BarChart",
    "vertices": "class:Graph", "edges": "class:Graph", "get_edges": "class:Graph",
    "foreground_mobjects": "Scene", "sections": "Scene",
    "run_time": "Animation", "rate_func": "Animation", "lag_ratio": "Animation", "path_arc": "Animation",
    "path_func": "Animation", "mobject": "Animation", "starting_mobject": "Animation",
}
# The access a name's row checks where the release's method owners do not say it: Manim's
# `.points` is read freely on a static path (classification-vocabulary.txt:18), so its
# row is the write.
ACCESS = {
    "points": "set",
    # Properties of the pinned release's classes (read from its classes once; usage.json
    # lists them among methods), and `submobjects`, an attribute: read, not called.
    **dict.fromkeys(["always", "animate", "aspect_ratio", "background_color", "background_opacity", "base",
                     "camera", "color", "depth", "fill_color", "font_size", "frame_center", "frame_height",
                     "frame_width", "hash_seed", "height", "length", "n_points_per_curve", "path_arc",
                     "path_func", "run_time", "side_length", "stroke_color", "time", "tip_angle", "tip_point",
                     "vector", "width", "submobjects"], "get"),
}
# Where a family's names are written when the release gives no class.
FAMILY_RECEIVER = {
    "points": "Mobject", "state": "Mobject", "updaters": "Mobject",
    "timeline": "Scene", "scene": "Scene", "camera2d": "camera", "background": "camera",
    "linear": "class:LinearTransformation",
}
# Receivers that are not classes of the classification, to their child.
RECEIVER_CHILD = {"class:LinearTransformation": "V7", "camera": "V7", "animate": "V3-M3", "tracker": "V3-M3"}

# -- general rows the SDK keeps ------------------------------------------------------------
# (section, family or class row, name or None for every name of it) -> (child, reason).
# A kept row is checked to be at its receiver and not to raise.
KEPT = {
    ("scenes", "Scene", None): ("V3", "AD12's Scene: a scene is a value, and the Manim name stands for it"),
    ("scenes", "Scene: camera", None): ("V7", "`scene.camera` is the camera node, under Manim's name"),
    ("cameras", "Camera: frame", None): ("V7", "the camera node's frame keeps Manim's names"),
    ("cameras", "MovingCamera: frame", None): ("V7", "the camera node's frame keeps Manim's names"),
    ("methods", "camera2d", None): ("V7", "the 2D camera node keeps Manim's names: `camera.frame.animate...`"),
    ("names", "tex-templates", None): ("V6", "a template is honoured as written by `engine=\"tex\"` (V6)"),
    ("config", "frame-size", None): ("V3", "the frame's sizes read as the theme's constants"),
    ("hooks", "mobject-points", None): (
        "V3", "a shape class builds its points in `generate_points` (Z4), as Manim's do, and a class may define "
              "`init_points` and `add_tip` as Manim's Line and TipableVMobject do"),
    ("hooks", "scene-construct", "scene.setup"): ("V3", "set-up code is ordinary script code"),
    ("hooks", "scene-construct", "scene.tear_down"): ("V3", "ordinary script code"),
    ("hooks", "scene-construct", "scene.begin"): ("V3", "ordinary script code"),
    ("hooks", "scene-construct", "scene.finish"): ("V3", "ordinary script code"),
    ("scenes", "ZoomedScene: body", None): ("V3", "set-up code is ordinary script code"),
    ("scenes", "LinearTransformationScene: body", None): ("V7", "the plane node's set-up"),
    ("methods", "updaters", "add_updater"): (
        "V5", "V5's emitter (`animation/updaters.py`) builds the updater as step clips on what it writes, one step a "
              "frame from the scene's start while its object is on the scene; during the scene, `AddUpdater(mob, fn)`; a form it does not build it "
              "refuses when the scene is compiled, naming the updater"),
    ("methods", "updaters", "remove_updater"): (
        "V5", "the updater's step clips end at the scene's start; during the scene, `RemoveUpdater(mob, fn)`: "
              "V5's emitter"),
    ("methods", "updaters", "clear_updaters"): (
        "V5", "the step clips of the handle's updaters, and with `recursive` its members', end at the scene's start; "
              "during the scene, `ClearUpdaters(mob)`: V5's emitter"),
    ("methods", "updaters", "suspend_updating"): (
        "V5", "the handle's updaters take no step from the scene's start, unless `resume_updating` follows it: V5's "
              "emitter"),
    ("methods", "updaters", "resume_updating"): (
        "V5", "the handle's updaters step again from the scene's start, run once now with a zero step: V5's "
              "emitter"),
}

# -- forms ---------------------------------------------------------------------------------
# A form to write, added to (or, for an empty note, standing for) a raising row's note.
# Keyed by (section, family), or by (section, family, name) for one name.
EXAMPLES = {
    ("methods", "timeline"): "scene.timeline = Sequential(FadeIn(a), Wait(1), Parallel(FadeIn(b), FadeIn(c)))",
    ("scenes", "Scene: timeline"): "scene.timeline = Sequential(FadeIn(a), Wait(1), Parallel(FadeIn(b), FadeIn(c)))",
    ("scenes", "Scene: timeline", "wait_until"): (
        "under Manim's frame clock (`Scene(frame_clock=\"manim\")`), a `wait_until` that ran F frames is "
        "`Wait((F - 0.5) / fps, frozen_frame=False)`"),
    ("scenes", "Scene: timeline", "pause"): (
        "under Manim's frame clock (`Scene(frame_clock=\"manim\")`), `pause(d)` is `Wait(d, frozen_frame=True)`"),
    ("hooks", "scene-construct"): "scene = Scene(); scene.add(...); scene.timeline = Sequential(...); run(scene)",
    ("scenes", "Scene: body"): "scene = Scene(); scene.add(...); scene.timeline = Sequential(...); run(scene)",
    ("animations", "base and timing", "Animation"): (
        "a change of state is `mob.animate.<method>(...)`; a custom animation as a traced function of "
        "progress comes with V5's vocabulary"),
    ("config", "tex-key"): (
        "a LaTeX template belongs to one equation here: `MathTex(..., engine=\"tex\")` with its template (V6); "
        "in-process typesetting takes its fonts and macros from the theme"),
    ("animations", "updaters as animations", "UpdateFromFunc"): (
        "`dot.always.move_to(sq)` for `UpdateFromFunc(dot, lambda m: m.move_to(sq.get_center()))`, or "
        "`dot.move_to(sq.live.get_center())`; "
        "it follows from the line it is written, for the rest of the scene (Manim's stops with the animation)"),
    ("animations", "updaters as animations", "MaintainPositionRelativeTo"): (
        "`offset = dot.get_center() - sq.get_center(); dot.always.move_to(sq.live.get_center() + offset)` "
        "keeps `dot` at its offset from `sq` from the line it is written, for the rest of the scene (Manim's "
        "stops with the animation)"),
    ("methods", "updaters"): (
        "an updater is attached with `mob.add_updater(fn)` (at the scene's start) or `AddUpdater(mob, fn)` (during "
        "the scene); what is attached is not read back or stepped by hand"),
}

# A raising class row's counterpart where the classification's names a mechanism that is
# not the form (keyed by name).
COUNTERPART = {
    "UpdateFromFunc": "`always`, or a `.live` read",
    "MaintainPositionRelativeTo": "`always`, or a `.live` read",
}

# A Manim name the SDK has as a class of its own under another name: the decoy that
# raises answers isinstance and issubclass for that class.
DECOYS = {"Animation": "palladion.timeline.animation:Animation"}

# Hooks diagnosed where the subclass is used (an animation constructed, a scene handed
# over), the rest of their family being kept.
HOOKS_AT_USE = {"scene.construct", "animation.interpolate_mobject", "animation.interpolate_submobject",
                "animation.interpolate", "animation.begin", "animation.finish", "animation.clean_up_from_scene",
                "animation.create_target", "animation.create_starting_mobject"}

# -- rows AD3 diagnoses outside a general family --------------------------------------
# (section, family, name, receiver, child, form).
EXTRA = [
    ("methods", "tracker", "get_value()", "tracker", "V3-M3",
     "AD3: `get_value()` returns the expression `tracker.value`, so what is built from it follows the tracker; "
     "using it as a number raises, naming that form"),
]

# -- refused until built ---------------------------------------------------------------------
# A Manim name whose counterpart is not built yet, refused by name where it is written rather
# than a NameError: (receiver, name) -> the form that builds today. Its row's check becomes
# `interim`: the name raises MANIM_FORM_UNSUPPORTED at the author's line, naming the form; the
# row keeps its classification and its child. The child that builds the counterpart removes
# the entry (two exports of one name are refused by the vocabulary, so the entry cannot linger
# beside the class).
# A name another child builds, which C3 has no row for, gets one where the classification places it
# (a class at `top`, a scene class's own method at `Scene`), its child that builder (regen `_places`).
# The 3D names C5 builds (ThreeDScene's camera, its axes and solids), as the forms that build today:
_CAMERA = ("the 3D camera is the core `Camera` node (`from palladion.core import Camera, Light`) placed as Manim's "
           "ThreeDCamera (focal distance 20, the frame 8 units high there, gamma 0): with `p, t = phi.get_value(), "
           "theta.get_value()` of two ValueTrackers holding phi and theta, and `a, b = (t + PI / 2) / 2, p / 2`, write "
           "`cam = Camera(); cam.vertical_fov = 2 * np.arctan(4 / 20); cam.translation = (20 * np.sin(p) * np.cos(t), "
           "20 * np.sin(p) * np.sin(t), 20 * np.cos(p)); cam.rotation = (np.cos(a) * np.sin(b), np.sin(a) * np.sin(b), "
           "np.sin(a) * np.cos(b), np.cos(a) * np.cos(b)); scene.add(Mobject(cam))`; and its light, Manim's light "
           "source (9 * DOWN + 7 * LEFT + 10 * OUT) as a sun beside an environment, without which a lit surface draws "
           "black: `s = normalize(9 * DOWN + 7 * LEFT + 10 * OUT); sun = Light(kind=\"directional\"); sun.rotation = "
           "tuple(normalize(np.array([-s[1], s[0], 0.0, 1 + s[2]]))); sun.illuminance = 1.5; sky = "
           "Light(kind=\"environment\"); sky.illuminance = 1.0; scene.add(Mobject(sun), Mobject(sky))`. The surfaces "
           "are lit physically, in linear light, where Manim's Cairo shading adds 0.5 (n.l)^3 to a face's sRGB colour "
           "(half that where it is negative), so their shades differ")
_TUBE = ("`ParametricSurface(lambda u, v: start + u * (end - start) + r * (np.cos(v) * a + np.sin(v) * b), "
         "u_range=(0, 1), v_range=(0, TAU), resolution=(1, 24), fill_color=c)`, a tube from `start` to `end` (numpy "
         "arrays) of radius `r` in colour `c`, with `a = normalize(np.cross(end - start, RIGHT if "
         "np.allclose(np.cross(end - start, OUT), 0) else OUT))` (across OUT, or across RIGHT for a line along OUT) "
         "and `b = normalize(np.cross(a, end - start))`, so that its normals face out")
INTERIM = {
    ("top", "TransformMatchingTex"): (
        "not built yet; write `TransformMatchingShapes(a, b)`, which morphs each glyph of `a` into a glyph of `b` "
        "of the same shape and fades the rest out and in (Manim's `TransformMatchingShapes`, which pairs glyphs by "
        "shape where `TransformMatchingTex` pairs them by their TeX strings)"),
    ("top", "ThreeDScene"): f"not built yet; a scene is a `Scene` (`scene = Scene()`), and {_CAMERA}",
    ("top", "ThreeDAxes"): (
        "not built yet; with its `x_range`, `y_range` and `z_range` (Manim's defaults `(-6, 6, 1)`, `(-5, 5, 1)` and "
        "`(-4, 4, 1)`), its points and its three axes are `(x_min, x_max), (y_min, y_max), (z_min, z_max) = "
        "x_range[:2], y_range[:2], z_range[:2]; x0, y0, z0 = (min(max(0, lo), hi) for lo, hi in ((x_min, x_max), "
        "(y_min, y_max), (z_min, z_max))); c2p = lambda x, y, z: np.array([(x - (x_min + x_max) / 2) * 10.5 / (x_max "
        "- x_min), (y - (y_min + y_max) / 2) * 10.5 / (y_max - y_min), (z - z0) * 6.5 / (z_max - z_min)]); ends = "
        "[(c2p(x_min, y0, z0), c2p(x_max, y0, z0)), (c2p(x0, y_min, z0), c2p(x0, y_max, z0)), (c2p(x0, y0, z_min), "
        "c2p(x0, y0, z_max))]` (Manim's ThreeDAxes: the x and y axes centred on the middle of their ranges, each "
        "axis through the other ranges' 0, or a range's end nearest 0 where it does not hold 0; lengths 10.5, 10.5 "
        "and 6.5, which its `x_length`, `y_length` and `z_length` replace). Draw each axis, `start, end = ends[i]`, "
        "as a tube of radius `r = 0.01` in `c = WHITE` (Manim's axis is a NumberLine stroke of width 2, 0.02 units "
        f"across): {_TUBE}. The tubes draw no ticks or tips, are shaded as surfaces where Manim's strokes carry a "
        "sheen, and narrow with distance where Manim's strokes keep their width on the screen"),
    ("top", "Line3D"): (
        f"not built yet; draw {_TUBE}, with `r` its thickness (Manim's 0.02) and `c` its colour (BLUE_D when none "
        "is given, where Manim alternates BLUE_D and BLUE_E faces). It leaves out Manim's end discs (Line3D is a "
        "Cylinder with its ends shown) and its faces' outlines"),
    ("top", "Cylinder"): (
        "not built yet; draw its side and its two ends as surfaces whose normals face out: for Manim's "
        "`Cylinder(radius=r, height=h)` along OUT, `Group(ParametricSurface(lambda u, v: (r * np.cos(u), r * "
        "np.sin(u), v), u_range=(0, TAU), v_range=(-h / 2, h / 2), resolution=(24, 24), fill_color=c), "
        "ParametricSurface(lambda s, v: (s * r * np.cos(v), s * r * np.sin(v), h / 2), v_range=(0, TAU), "
        "resolution=(1, 24), fill_color=c), ParametricSurface(lambda s, v: (s * r * np.cos(v), -s * r * np.sin(v), "
        "-h / 2), v_range=(0, TAU), resolution=(1, 24), fill_color=c))` with `c` its colour (BLUE_D when none is "
        "given, where Manim alternates BLUE_D and BLUE_E faces), its faces' outlines left out; for another "
        "`direction`, write the axis into the functions"),
    ("Scene", "set_camera_orientation"): (
        f"not built yet; the camera's orientation is the camera node's, built from trackers holding phi and theta: "
        f"{_CAMERA}"),
    ("Scene", "move_camera"): (
        "not built yet; `move_camera(phi=phi1, theta=theta1, run_time=r)` is a play of the camera's trackers, "
        "`Parallel(phi.animate(run_time=r).set_value(phi1), theta.animate(run_time=r).set_value(theta1))` on the "
        f"timeline, the camera built from them as follows: {_CAMERA}"),
    ("Scene", "add_fixed_in_frame_mobjects"): (
        "not built yet; content outside an `InWorld` is drawn on the screen over the 3D content, fixed in the frame: "
        "`scene.add(*mobjects)`"),
    ("Scene", "add_fixed_orientation_mobjects"): (
        "not built yet; Manim moves such a mobject by its centre's projection and nothing else: with `R = "
        "rotation_matrix(-phi, RIGHT) @ rotation_matrix(-theta - PI / 2, OUT)` at the camera's phi and theta "
        "(numbers) and `q = R @ mob.get_center()`, write `mob.move_to(np.array([q[0], q[1], 0]) * 20 / (20 - q[2]))` "
        "and `scene.add(mob)`, drawn on the screen (it stays there when the camera moves)"),
}

# Texts the generated table exports beside its rows, by name, for a raiser outside the table
# (V7's `CameraFrame` raises SAVE_STATE_FRAME for `save_state` and `Restore`: the general
# `Restore` row's text speaks of a mobject on screen and a copy, which the frame has neither).
TEXTS = {
    "SAVE_STATE_FRAME": "`save_state` and `Restore` on the camera frame raise MANIM_IDIOM. Keep the centre and height "
                        "to come back to (`c, h = frame.get_center(), frame.height`) and play "
                        "`frame.animate.move_to(c).set(height=h)`.",
}
