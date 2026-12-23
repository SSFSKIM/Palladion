"""Manim's names that Palladion does not have yet: what a script that uses one is told.

The table (`table.py`) holds the names whose work is done another way. These are not built,
or are found in another place, so each says so and gives the nearest form, if there is one.
`idioms.top_level` exports a stand-in for each, which raises MANIM_IDIOM where it is called or
subclassed, and `idioms.install` reads the methods. Building a name here is adding it to a
subpackage's `__all__`: the vocabulary then refuses the pair until its line here is gone.
"""

from __future__ import annotations

from .row import Row

_IMAGE = ("no picture file can be drawn in a scene. Draw it from shapes; for an array of numbers, make a `VGroup` of "
          "small `Rectangle`s, each filled with `interpolate_color(low, high, value)`")
_SVG = ("an SVG file cannot be read. Build the outline from its points, with `Polygon(...)`, `Polygram(...)` or a "
        "`VMobject` and `set_points_smoothly`")
_THREE_D = ("of 3D, this library has `ParametricSurface(...)`; `examples/expr_surface/scene.py` shows it with a camera "
            "and lights. A flat drawing needs its corners projected by hand")
_TYPING = "use `Write(text)`, or `LaggedStart(*(FadeIn(c) for c in text.chars), lag_ratio=1)` letter by letter"
_DOTS = "use a `VGroup` of `Dot`s"
_REGION = ("shapes are not combined. For a hole, use `Cutout(shape, hole)`; for the area two curves bound, "
           "`axes.get_area(curve, bounded_graph=other)`; otherwise write the outline as a `Polygon` or a `VMobject`")
_HELD = ("to hold an object where it stands on screen while the camera moves, write `mob.fix_in_frame()` where it is "
         "made, and add or play it as any other")
_INSET = ("there is no second view of a scene inside its frame. Zoom the whole view with "
          "`scene.camera.frame.animate.scale(.4).move_to(point)`, or draw the detail a second time, larger, beside the "
          "first; for a plot, a `LiveRange` zooms the axes and leaves the rest")

_TOP = {
    "ImageMobject": _IMAGE,
    "ImageMobjectFromCamera": _INSET,
    "SVGMobject": _SVG,
    "VMobjectFromSVGPath": _SVG,
    "ZoomedScene": _INSET,
    "ThreeDScene": _THREE_D, "SpecialThreeDScene": _THREE_D, "ThreeDAxes": _THREE_D, "Surface": _THREE_D,
    "Sphere": _THREE_D, "Cube": _THREE_D, "Prism": _THREE_D, "Cylinder": _THREE_D, "Cone": _THREE_D,
    "Torus": _THREE_D, "Line3D": _THREE_D, "Arrow3D": _THREE_D, "Dot3D": _THREE_D, "Polyhedron": _THREE_D,
    "Union": _REGION, "Difference": _REGION, "Intersection": _REGION, "Exclusion": _REGION,
    "Graph": "it is not in `from palladion import *`: write `from palladion.chart import Graph`",
    "DiGraph": "it is not in `from palladion import *`: write `from palladion.chart import DiGraph`",
    "SampleSpace": "draw its parts as `Rectangle`s, or use `BarChart`",
    "Code": "use `Text(code, font=\"monospace\", line_spacing=.6)`, and colour its letters through `text.chars[i:j]`",
    "register_font": "a font file needs no registering: `Text(words, font=\"fonts/Name.ttf\")`, the file beside the script",
    "Paragraph": "use one `Text` with its line breaks (`\\n`), or a `VGroup` of `Text`s and `.arrange(DOWN)`",
    "MarkupText": "use `Text`, and colour its letters through `text.chars`",
    "AddTextLetterByLetter": _TYPING, "AddTextWordByWord": _TYPING, "TypeWithCursor": _TYPING,
    "RemoveTextLetterByLetter": "use `Unwrite(text)`", "UntypeWithCursor": "use `Unwrite(text)`",
    "StreamLines": "use `ArrowVectorField(func)` for the field, or a `ParametricFunction` for each line you computed",
    "AnimatedBoundary": "use `Circumscribe(mob)` or `ShowPassingFlash(outline)`",
    "DotCloud": _DOTS, "PMobject": _DOTS, "PGroup": _DOTS, "PointCloudDot": _DOTS, "TrueDot": _DOTS,
}

_SCENE = {
    **dict.fromkeys(("activate_zooming", "get_zoom_factor", "get_zoom_in_animation", "zoomed_camera", "zoomed_display",
                     "get_zoomed_display_pop_out_animation"), _INSET),
    **dict.fromkeys(("set_camera_orientation", "move_camera", "begin_ambient_camera_rotation",
                     "stop_ambient_camera_rotation", "begin_3dillusion_camera_rotation",
                     "add_fixed_orientation_mobjects"), _THREE_D),
    "add_fixed_in_frame_mobjects": _HELD,
}


def _rows(names: dict, receiver: str) -> dict[str, Row]:
    return {n: Row(n, "missing", "", "missing", "", "raise", receiver, "construct", "", form, "")
            for n, form in names.items()}


MISSING = {"top": _rows(_TOP, "top"), "Scene": _rows(_SCENE, "Scene")}

__all__ = ["MISSING"]
