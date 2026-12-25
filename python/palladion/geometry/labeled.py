"""Labels in a box and a frame, and lines, arrows and polygons that carry one (C3 V4; AD4).

Ported from `manim/mobject/geometry/labeled.py` of Manim CE 0.20.1 (MIT; licences in
this directory, NOTICE.md), operation for operation. A label is a typeset node
(`MathTex` or `Text`) measured by the measure provider (`palladion.mobject.typeset`);
its box and frame are a `BackgroundRectangle` and a `SurroundingRectangle` sized from
that measurement. A `LabeledLine` centres its label at `label_position` along the line;
a `LabeledPolygram` centres it at the polygon's pole of inaccessibility (`_polylabel.py`,
Manim's), which it keeps as `pole` with its distance to the edges as `radius`.

Generated pieces are keyed from the parent's key (Z4): a `Label`'s typeset string
`child_key("label")`, its box `"box"` and its frame `"frame"`; the `Label` a labelled
shape makes is that shape's `child_key("label")`. A label the author passes in keeps
its own key.
"""

from __future__ import annotations

import numpy as np

from palladion.mobject import VGroup
from palladion.mobject.style import STROKE_FORMS, STYLE_KEYWORDS
from palladion.tex import MathTex
from palladion.text import Text
from palladion.theme.colors import WHITE
from palladion.theme.constants import DEFAULT_FONT_SIZE

from ._params import classified
from ._polylabel import polylabel
from .line import Arrow, Line
from .polygram import Polygram
from .shape_matchers import BackgroundRectangle, SurroundingRectangle


_MATHTEX_KEYWORDS = {"font_size", "color", "engine", "arg_separator", "key"}


class Label(VGroup):
    """A label (a string, typeset as `MathTex`, or a `MathTex` or `Text`) over a filled
    box and inside a frame, each `buff` wider than it."""

    @classified(targets=("label",), inert=("label_config", "box_config", "frame_config", "key"))
    def __init__(self, label, label_config: dict | None = None, box_config: dict | None = None,
                 frame_config: dict | None = None, *, key: str | None = None, **kwargs) -> None:
        self._key = key
        super().__init__()
        unknown = set(kwargs) - {*STYLE_KEYWORDS, *STROKE_FORMS, "z_index"}
        if unknown:
            raise TypeError(f"Label got unexpected keyword arguments {sorted(unknown)}")
        # As Manim's VGroup takes them: the group's own style, which its pieces do not take.
        if "z_index" in kwargs:
            self.z_index = kwargs.pop("z_index")
        if kwargs.get("color") is not None:
            self.set_color(kwargs["color"], family=False)
        self.set_fill(kwargs.get("fill_color"), kwargs.get("fill_opacity"), family=False)
        self.set_stroke(kwargs.get("stroke_color"), kwargs.get("stroke_width"), kwargs.get("stroke_opacity"),
                        family=False)
        label_config = {"color": WHITE, "font_size": DEFAULT_FONT_SIZE} | (label_config or {})
        box_config = {"color": None, "buff": 0.05, "fill_opacity": 1, "stroke_width": 0.5} | (box_config or {})
        frame_config = {"color": WHITE, "buff": 0.05, "stroke_width": 0.5} | (frame_config or {})
        if isinstance(label, str):
            pending = sorted(set(label_config) - _MATHTEX_KEYWORDS)
            if pending:
                raise NotImplementedError(f"label_config {pending} is not available yet: MathTex takes "
                                          f"{sorted(_MATHTEX_KEYWORDS)}, and Manim's other keywords wait for V6")
            self.rendered_label = MathTex(label, **{"key": self.child_key("label"), **label_config})
        elif isinstance(label, (MathTex, Text)):
            self.rendered_label = label
        else:
            raise TypeError("Unsupported label type. Must be MathTex, Tex, or Text.")
        self.background_rect = BackgroundRectangle(self.rendered_label, **{"key": self.child_key("box"), **box_config})
        self.frame = SurroundingRectangle(self.rendered_label, **{"key": self.child_key("frame"), **frame_config})
        self.add(self.background_rect, self.rendered_label, self.frame)
        self._init_stroke_form(*map(kwargs.get, STROKE_FORMS))  # of its frame

    @property
    def key(self) -> str | None:
        return self._key

    def child_key(self, role: str) -> str | None:
        return None if self._key is None else f"{self._key}.{role}"


class LabeledLine(Line):
    """A line with a `Label` centred at `label_position` (0 its start, 1 its end); the
    line's own arguments follow the label's, as in Manim."""

    @classified(
        expression=("label_position",),
        targets=("label",),
        passed=("args",),
        inert=("label_config", "box_config", "frame_config"),
    )
    def __init__(self, label, label_position: float = 0.5, label_config: dict | None = None,
                 box_config: dict | None = None, frame_config: dict | None = None, *args, **kwargs) -> None:
        super().__init__(*args, **kwargs)
        self.label = Label(label=label, label_config=label_config, box_config=box_config, frame_config=frame_config,
                           key=self.child_key("label"))
        line_start, line_end = self.get_start_and_end()
        new_vec = (line_end - line_start) * label_position
        label_coords = line_start + new_vec
        self.label.move_to(label_coords)
        self.add(self.label)


class LabeledArrow(LabeledLine, Arrow):
    """An arrow with a `Label`: the tip is made first, and the label placed along the
    line from its start to the tip's base."""

    @classified(passed=("args",))
    def __init__(self, *args, **kwargs) -> None:
        super().__init__(*args, **kwargs)


class LabeledPolygram(Polygram):
    """A polygram with a `Label` at its pole of inaccessibility, found to `precision`."""

    @classified(
        structural={
            "vertex_groups": "where the label goes (its pole is found by a search)",
            "precision": "where the label goes (its pole is found by a search)",
        },
        targets=("label",),
        inert=("label_config", "box_config", "frame_config"),
    )
    def __init__(self, *vertex_groups, label, precision: float = 0.01, label_config: dict | None = None,
                 box_config: dict | None = None, frame_config: dict | None = None, **kwargs) -> None:
        super().__init__(*vertex_groups, **kwargs)
        self.label = Label(label=label, label_config=label_config, box_config=box_config, frame_config=frame_config,
                           key=self.child_key("label"))
        # Each ring closed: its first point repeated at its end unless it is there already.
        rings = [group if np.array_equal(group[0], group[-1]) else list(group) + [group[0]]
                 for group in vertex_groups]
        cell = polylabel(rings, precision=precision)
        self.pole, self.radius = np.pad(cell.c, (0, 1), "constant"), cell.d
        self.label.move_to(self.pole)
        self.add(self.label)


__all__ = ["Label", "LabeledLine", "LabeledArrow", "LabeledPolygram"]
