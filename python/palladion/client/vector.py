"""An SVG file's parts, a picture as shapes, and operations on filled shapes (C2): the jobs `import_svg`, `trace_picture`
and `shape`
(cpp/daemon/ipc/schema/measure.fbs), done by rust/palladion_vector.

`Client.import_svg`, `Client.trace_picture` and `Client.shape` ask the daemon, the same of `tool` ask `pld-measure`; the
answers are equal.

    picture = client.import_svg(Path("fox.svg").read_bytes(), height=3)
    picture.nodes[0]      # SvgNode(kind='Group', parent=-1, type_name='SVG'), the whole picture
    picture.nodes[4]      # SvgNode(kind='Path2D', parent=1, type_name='path', key='arm', label='arm',
                          #   element=SvgElement(name='path', line=12, id='arm', classes=('fur',)),
                          #   properties={'Translation': [0.4, 1.1, 0.0], 'FillColor': [1.0, 0.5, 0.0], ...}, outline=2)
    picture.outlines[2]   # Outline(verbs=array([0, 3, 3, 4]), points=array([[...]])), in the node's own space
    picture.hidden        # {9, 10, 11}: the nodes of what the file hides

    made = client.shape("round", [Path(verbs, points)], radii=[.2])
    made.outline, made.radii, made.corners
"""

from __future__ import annotations

import contextlib
import gc
import json
from collections.abc import Sequence
from dataclasses import dataclass, field
from functools import cached_property

import flatbuffers
import numpy as np

from . import wire_fb as w
from .protocol import ProtocolError


@dataclass(slots=True)
class SvgElement:
    """The element of the file that a node comes from. `label` is the name a drawing program shows
    (Inkscape's label, Illustrator's `data-name`, Affinity's id), `layer` whether it is one of
    Inkscape's layers, `text` what a `<text>` says."""

    name: str
    line: int
    id: str | None = None
    classes: tuple[str, ...] = ()
    label: str | None = None
    layer: bool = False
    text: str | None = None

    def __post_init__(self):
        self.classes = tuple(self.classes)


@dataclass(slots=True)
class PaintUse:
    """The paint of a fill or a stroke: a definition among the nodes, and the map (a, b, c, d, e, f) of
    its space into the path's."""

    node: int
    place: tuple[float, float, float, float, float, float]


@dataclass(slots=True)
class SvgNode:
    """A node as the package has it (cpp/ir/schema/package.fbs): names of kinds, parts, properties, modes,
    caps, joins and spreads are the schema's, and what is left out has the schema's default. A node
    comes after its parent. Definitions (gradients, lists of stops with their stops, blurred pictures,
    images) come after what is drawn."""

    kind: str  # Group, Path2D, LinearGradient, RadialGradient, StopList, GradientStop, SoftPicture, ImagePaint
    parent: int = -1  # -1 for the picture's root, which is node 0, and for definitions
    part: str = "Content"  # or Clip, Mask, Source: what it is to its parent
    type_name: str = ""  # the element's name, or what the import made it for: SVG, Edge, Clip, Mask, Blur, ...
    key: str | None = None  # the element's id, unless a node beside it has it already
    label: str | None = None
    element: SvgElement | None = None  # None where the import had to add a node
    properties: dict[str, list[float]] = field(default_factory=dict)  # "Visible": [0.0] on what the file hides
    isolate: bool = False
    blend: str = "Normal"
    luminance: bool = False  # its mask counts by luminance, not by alpha
    # Path2D
    outline: int | None = None  # in SvgPicture.outlines; None for the whole of the blurred picture that fills it
    even_odd: bool = False
    cap: str | None = None  # these three where it has a stroke
    join: str | None = None
    miter_limit: float | None = None
    fill_paint: PaintUse | None = None  # None for the colour of FillColor
    stroke_paint: PaintUse | None = None
    # Gradients: the StopList; interpolation in linear light and not of sRGB values (SoftPicture too)
    stops: int | None = None
    spread: str | None = None
    linear: bool = False
    # SoftPicture: the node whose picture it is
    source: int | None = None
    inverse: bool = False
    # ImagePaint, over the unit square: in SvgPicture.images
    image: int | None = None
    pixelated: bool = False
    tinted: bool = False  # only its alpha counts, in the colour of the fill (SoftPicture too)

    def __post_init__(self):
        if self.fill_paint is not None:
            self.fill_paint = PaintUse(self.fill_paint[0], tuple(self.fill_paint[1]))
        if self.stroke_paint is not None:
            self.stroke_paint = PaintUse(self.stroke_paint[0], tuple(self.stroke_paint[1]))

    @property
    def visible(self) -> bool:
        return "Visible" not in self.properties


@dataclass(slots=True)
class Outline:
    """A path's verbs (uint8: move, line, quadratic, cubic and close are 0 to 4) and points (float64, one
    row each), as `PathData` has them, and where its stroke's width changes along it that width at each
    point as a share of the stroke's (`data-widths`, as `P.trace` writes it). Not writable."""

    verbs: np.ndarray
    points: np.ndarray
    widths: np.ndarray | None = None


@dataclass(slots=True)
class SvgImage:
    """Red, green, blue and straight alpha, one byte each, rows from the top; and the PNG, JPEG, GIF or WebP file
    in the drawing that they are from."""

    width: int
    height: int
    pixels: bytes
    file: bytes


@dataclass(slots=True)
class SvgRemark:
    """Something of the file that the nodes don't have, or have otherwise, on the `lines` named. `code` is
    "refused" (the element is not there), "altered" (it is drawn otherwise) or a warning of
    cpp/ir/diagnostics/c2.toml, about the element, attribute or property `name`."""

    code: str
    name: str
    text: str
    lines: tuple[int, ...]
    id: str | None = None
    hidden: bool = False  # it is about what the file hides

    def __post_init__(self):
        self.lines = tuple(self.lines)

    def __str__(self) -> str:
        what = f"<{self.name}>" if self.code in ("refused", "altered") else self.name
        lines = ", ".join(map(str, self.lines[:5])) + (f" and {len(self.lines) - 5} more" if len(self.lines) > 5 else "")
        named = f" #{self.id}" if self.id else ""
        return f"{self.code} {what}{named}: {self.text} (line{'s' * (len(self.lines) > 1)} {lines})"


@dataclass
class SvgPicture:
    """An SVG file's picture, y up, with the middle of what is drawn at the origin. `drawing` and `page`
    are boxes (left, bottom, right, top) in the same units: of what is drawn and lies on the page,
    without strokes, shadows and glows, and of the page. Where the file draws past its page, the root
    has a Clip of type_name "Edge", which cuts there as a browser does."""

    nodes: list[SvgNode]
    outlines: list[Outline]
    images: list[SvgImage]
    drawing: tuple[float, float, float, float]
    page: tuple[float, float, float, float]
    remarks: list[SvgRemark]

    @cached_property
    def hidden(self) -> frozenset[int]:
        """The nodes that aren't shown: what the file hides, and everything in it."""
        out: set[int] = set()
        for i, n in enumerate(self.nodes):
            if n.parent in out or not n.visible:
                out.add(i)
        return frozenset(out)


@dataclass(slots=True)
class Path:
    """An operand of `shape`: a filled path, its verbs and its points (as many rows as the verbs take).
    An open part is closed by a line, as a fill closes it."""

    verbs: Sequence[int] | np.ndarray | bytes
    points: Sequence | np.ndarray
    even_odd: bool = False


@dataclass(slots=True)
class Shape:
    """What `shape` made: closed contours that don't cross, outer ones and holes in opposite directions,
    so both fill rules fill the same; without any where nothing is left. Of "round" also the radius
    that each corner got, at most the one asked for, and where each corner was, one row each."""

    outline: Outline
    radii: np.ndarray
    corners: np.ndarray


OPS = {"union": w.ShapeOp.Union, "intersection": w.ShapeOp.Intersection, "difference": w.ShapeOp.Difference,
       "exclusion": w.ShapeOp.Exclusion, "outset": w.ShapeOp.Outset, "round": w.ShapeOp.Round}
JOINS = {"round": w.ShapeJoin.Round, "bevel": w.ShapeJoin.Bevel, "miter": w.ShapeJoin.Miter}


def encode_import(width: float | None, height: float | None) -> bytes:
    if width is not None and height is not None:
        raise ValueError("a picture keeps its proportions: give a width or a height, not both")
    for name, v in (("width", width), ("height", height)):
        if v is not None and not 0 < v < float("inf"):
            raise ValueError(f"a {name} of {v}: a picture's is above 0")
    b = flatbuffers.Builder(64)
    w.SvgRequestStart(b)
    w.SvgRequestAddWidth(b, float(width or 0))
    w.SvgRequestAddHeight(b, float(height or 0))
    b.Finish(w.SvgRequestEnd(b))
    return bytes(b.Output())


def _outline(verbs: bytes, points: bytes) -> Outline:
    return Outline(np.frombuffer(verbs, np.uint8), np.frombuffer(points, "<f8").reshape(-1, 2))


@contextlib.contextmanager
def uncollected():
    """Where tens of thousands of objects are made that all stay: looking for garbage among them takes as long as
    making them."""
    collects = gc.isenabled()
    gc.disable()
    try:
        yield
    finally:
        if collects:
            gc.enable()


@uncollected()
def decode_import(resources: Sequence[bytes]) -> SvgPicture:
    try:
        return _picture(resources)
    except (ValueError, KeyError, TypeError, IndexError) as e:
        raise ProtocolError(f"import_svg's answer is not a picture: {e}") from e


def _picture(resources: Sequence[bytes]) -> SvgPicture:
    told, verbs, points, *pictures = resources
    told = json.loads(told)
    many = len(told["images"])
    pixels, files = pictures[:many], pictures[many:]
    every = _outline(verbs, points)
    outlines, v, p = [], 0, 0
    for verb_count, point_count in told["outlines"]:
        outlines.append(Outline(every.verbs[v:v + verb_count], every.points[p:p + point_count]))
        v, p = v + verb_count, p + point_count
    for which, widths in told.get("widths", ()):
        outlines[which].widths = np.array(widths, np.float32)
    elements = [SvgElement(**e) for e in told["elements"]]
    nodes = [SvgNode(**n) for n in told["nodes"]]
    for n in nodes:
        if n.element is not None:
            n.element = elements[n.element]
    images = [SvgImage(*size, data, file) for size, data, file in zip(told["images"], pixels, files, strict=True)]
    remarks = [SvgRemark(**r) for r in told["remarks"]]
    return SvgPicture(nodes, outlines, images, tuple(told["drawing"]), tuple(told["page"]), remarks)


def encode_trace(*, lines: bool | None = None, colors: int | Sequence[tuple[int, int, int]] | None = None,
                 ground: tuple[int, int, int] | None = None, crop: tuple[int, int, int, int] | None = None,
                 tolerance: float = .6, parts: Sequence[tuple[str, tuple]] = ()) -> bytes:
    """`parts` are a name and three numbers, a colour, or four, a box."""
    b = flatbuffers.Builder(256)
    bytes_ = lambda v: b.CreateNumpyVector(np.array(v, np.uint8).reshape(-1))  # noqa: E731
    made = []
    for name, at in parts:
        name_off = b.CreateString(name)
        at_off = bytes_(at) if len(at) == 3 else b.CreateNumpyVector(np.array(at, "<f8"))
        w.TracePartStart(b)
        w.TracePartAddName(b, name_off)
        (w.TracePartAddColor if len(at) == 3 else w.TracePartAddArea)(b, at_off)
        made.append(w.TracePartEnd(b))
    w.TraceRequestStartPartsVector(b, len(made))
    for off in reversed(made):
        b.PrependUOffsetTRelative(off)
    parts_off = b.EndVector()
    colors_off = bytes_(() if colors is None or isinstance(colors, int) else colors)
    ground_off = bytes_(ground or ())
    crop_off = b.CreateNumpyVector(np.array(crop or (), "<u4"))
    w.TraceRequestStart(b)
    w.TraceRequestAddLines(b, {None: 0, True: 1, False: 2}[lines])
    w.TraceRequestAddMostColors(b, colors if isinstance(colors, int) else 0)
    w.TraceRequestAddColors(b, colors_off)
    w.TraceRequestAddGround(b, ground_off)
    w.TraceRequestAddCrop(b, crop_off)
    w.TraceRequestAddTolerance(b, float(tolerance))
    w.TraceRequestAddParts(b, parts_off)
    b.Finish(w.TraceRequestEnd(b))
    return bytes(b.Output())


def decode_trace(resources: Sequence[bytes]) -> bytes:
    if len(resources) != 1:
        raise ProtocolError(f"trace_picture's answer is {len(resources)} files, not one")
    return bytes(resources[0])


def encode_shape(op: str, paths: Sequence[Path], *, distance: float = 0.0, join: str = "round",
                 miter_limit: float = 4.0, radii: float | Sequence[float] = ()) -> bytes:
    for what, name, names in (("operation", op, OPS), ("join", join, JOINS)):
        if name not in names:
            raise ValueError(f"no {what} {name!r}: it is one of {', '.join(names)}")
    b = flatbuffers.Builder(1024)
    offsets = []
    for path in paths:
        verbs = b.CreateNumpyVector(np.frombuffer(bytes(path.verbs), np.uint8))
        points = b.CreateNumpyVector(np.asarray(path.points, "<f8").reshape(-1))
        w.ShapePathStart(b)
        w.ShapePathAddVerbs(b, verbs)
        w.ShapePathAddPoints(b, points)
        w.ShapePathAddEvenOdd(b, path.even_odd)
        offsets.append(w.ShapePathEnd(b))
    w.ShapeRequestStartPathsVector(b, len(offsets))
    for off in reversed(offsets):
        b.PrependUOffsetTRelative(off)
    paths_off = b.EndVector()
    radii_off = b.CreateNumpyVector(np.atleast_1d(np.asarray(radii, "<f8")))
    w.ShapeRequestStart(b)
    w.ShapeRequestAddOp(b, OPS[op])
    w.ShapeRequestAddPaths(b, paths_off)
    w.ShapeRequestAddDistance(b, float(distance))
    w.ShapeRequestAddJoin(b, JOINS[join])
    w.ShapeRequestAddMiterLimit(b, float(miter_limit))
    w.ShapeRequestAddRadii(b, radii_off)
    b.Finish(w.ShapeRequestEnd(b))
    return bytes(b.Output())


def decode_shape(resources: Sequence[bytes]) -> Shape:
    try:
        verbs, points, radii, corners = resources
        return Shape(_outline(verbs, points), np.frombuffer(radii, "<f8"), np.frombuffer(corners, "<f8").reshape(-1, 2))
    except ValueError as e:
        raise ProtocolError(f"shape's answer is not one: {e}") from e


__all__ = ["JOINS", "OPS", "Outline", "PaintUse", "Path", "Shape", "SvgElement", "SvgImage", "SvgNode", "SvgPicture",
           "SvgRemark"]
