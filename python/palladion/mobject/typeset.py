"""Typeset handles: an equation or a text as one node, measured by a provider (C3 AD2, AD11; Z4).

Python never typesets: a typeset handle's ink box comes from a **measure provider**,
asked at first need (a read, a placement, or the hand-over of the scene, since Manim
centres an equation or a text at construction). A provider is an object with one
method per question it answers about a typesetting request; M2 asks one,
`ink_box(request)`: the ink box `(x0, y0, x1, y1)` of a `TypesetRequest` in em, y up,
in the node's own coordinates as the build draws it at the identity transform (V6
adds the structure of `AD9` as further methods). The default provider is the
daemon's `measure` once K9 wires the client; until then, and in unit tests, a
provider of recorded boxes (`RecordedBoxes`) stands in. Asking with none set raises,
naming what to set.

A typeset handle's base edits compose onto its node's transform (`frame.py`): Manim
transforms the glyphs' points, and a node's translation, turn and scale do the same
to what the build draws. Reads reduce the ink box's corners under that transform, for
both of Manim's point sets. A typeset node inside a layout container is placed by the
layout (AD11): it is not centred, and its box is the layout's to read (V8).
"""

from __future__ import annotations

import contextlib
import itertools
import math
import threading
from dataclasses import dataclass

import numpy as np

from palladion.ir import schema_fb as fb

from .frame import frame_of
from .membership import scene_linear
from .handle import Mobject
from .vector import VectorFamily


@dataclass(frozen=True)
class TypesetRequest:
    """What a provider measures: the node's kind, source and face."""

    kind: str  # "math" or "text"
    source: str
    engine: str = "typst"
    font_family: str = ""
    weight: int = 400
    italic: bool = False


class MeasureProvider:
    """Answers questions about a typesetting request, one method each: here
    `ink_box(request)`, the ink box `(x0, y0, x1, y1)` in em."""

    def ink_box(self, request: TypesetRequest) -> tuple[float, float, float, float]:
        raise NotImplementedError


class RecordedBoxes(MeasureProvider):
    """Boxes recorded beforehand, by request or by source (math or text alike);
    `default` answers what was not recorded, else asking for it raises."""

    def __init__(self, boxes: dict | None = None, *, default=None):
        self.boxes = dict(boxes or {})
        self.default = default

    def ink_box(self, request: TypesetRequest):
        for k in (request, (request.kind, request.source), request.source):
            if k in self.boxes:
                return tuple(float(v) for v in self.boxes[k])
        if self.default is not None:
            return tuple(float(v) for v in self.default)
        raise KeyError(f"no recorded box for {request.kind} {request.source!r}")


class MeasureProviderUnset(RuntimeError):
    """A measurement needs a provider, and none is set nor registered as the default."""


class MeasureProviderUnavailable(RuntimeError):
    """The registered default provider cannot be made now (no daemon); its message says why."""


class TypesetMeasureError(RuntimeError):
    """A typeset node's measurement was refused: names the node's line and source, and
    chains the provider's (or the slot's) own error."""


_provider: MeasureProvider | None = None
_factory = None  # makes the default provider at first need (the runner registers it)


def _check(provider) -> None:
    if not callable(getattr(provider, "ink_box", None)):
        raise TypeError("a measure provider answers ink_box(request)")


def set_measure_provider(provider: MeasureProvider | None) -> MeasureProvider | None:
    """Sets the provider typeset handles ask for their ink boxes; returns the previous one.
    A provider set here always wins over the registered default."""
    global _provider
    if provider is not None:
        _check(provider)
    previous, _provider = _provider, provider
    return previous


_MAKING = threading.Lock()  # the default provider is made once, by one first read


def register_default_measure_provider(factory):
    """Registers `factory() -> MeasureProvider`, which makes the default provider at the
    first measurement that needs one while none is set; returns the previous factory (None
    clears it). Registering calls nothing. The factory raises MeasureProviderUnavailable
    when it cannot make one; a failure is not kept, and the next need calls it again."""
    global _factory
    previous, _factory = _factory, factory
    return previous


def current_measure_provider() -> MeasureProvider | None:
    """The provider set now, creating nothing (for code that must not connect)."""
    return _provider


def measure_provider() -> MeasureProvider:
    """The provider set, if any; else the default, made from the registered factory once it
    succeeds and kept as the set provider from then on. Raises MeasureProviderUnset when
    there is neither, and the factory's MeasureProviderUnavailable when it cannot make one."""
    global _provider
    if _provider is not None:
        return _provider
    with _MAKING:  # one default per process, however many first reads overlap
        if _provider is not None:
            return _provider
        return _make_default()


def _make_default() -> MeasureProvider:
    global _provider
    if _factory is None:
        raise MeasureProviderUnset(
            "a typeset size is measured by a provider, and none is set: set one before the first read with "
            "palladion.mobject.set_measure_provider(provider) (RecordedBoxes in tests); importing palladion "
            "registers the daemon's as the default once the runner provides it")
    provider = _factory()
    _check(provider)
    _provider = provider
    return provider


@contextlib.contextmanager
def using_measure_provider(provider: MeasureProvider):
    previous = set_measure_provider(provider)
    try:
        yield provider
    finally:
        set_measure_provider(previous)


_CONTAINERS = (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer)


class Typeset(VectorFamily, Mobject):
    """The base of `MathTex` and `Text` while each is one node (until V2's glyph nodes)."""

    _BOUNDARY_ANCHORS = True
    _VECTOR = True
    _KIND = "math"

    def _request(self) -> TypesetRequest:
        node = self.node
        engine = "tex" if getattr(node, "engine", fb.TexEngine.Typst) == fb.TexEngine.Tex else "typst"
        st = node.style
        return TypesetRequest(self._KIND, node.source, engine, st.font_family, st.weight, st.italic)

    def ink_box(self) -> tuple[float, float, float, float]:
        """The ink box in the node's own coordinates, in units (the provider's em box times the em)."""
        box = self.__dict__.get("_ink")
        if box is None:
            em = self.node.style.font_size
            try:
                got = measure_provider().ink_box(self._request())
                if not isinstance(got, (str, bytes)):
                    got = tuple(itertools.islice(got, 5))  # any iterable of four; a fifth item refuses it
                if not isinstance(got, tuple) or len(got) != 4:
                    raise ValueError(f"the provider gave {got!r}, not an ink box (x0, y0, x1, y1)")
                x0, y0, x1, y1 = (float(c) for c in got)
                if not all(math.isfinite(c) for c in (x0, y0, x1, y1)) or x0 > x1 or y0 > y1:
                    raise ValueError(f"the provider gave {got!r}, not an ink box of four finite, ordered coordinates")
                box = (x0 * em, y0 * em, x1 * em, y1 * em)
            except Exception as e:
                site = getattr(self.node, "site", None)
                where = f"{site[0]}:{site[1]}: " if site else ""
                raise TypesetMeasureError(f"{where}{type(self).__name__} {self.node.source!r} could not be measured: "
                                          f"{e}") from e
            self._ink = box
        return box

    def _in_container(self) -> bool:
        p = self.node.parent
        return p is not None and p.KIND in _CONTAINERS

    def _typeset_frame(self):
        """The node's transform, centred on the ink box at first need, as Manim centres.
        An item of a layout container is placed by the layout, so not centred; reading
        where it is goes through the container's `_member_groups`, as every member's does."""
        if not self._in_container():
            self._center_on_ink()
        return frame_of(self)

    def _center_on_ink(self) -> None:
        """Centres the node on its ink box, once: before any edit it was given (Manim
        centres at construction), so the centring is composed beneath them. A failed
        measurement changes nothing, and the next need asks again."""
        if self.__dict__.get("_centred"):
            return
        from .handle import settling

        x0, y0, x1, y1 = self.ink_box()
        f = frame_of(self)
        c = f.M @ np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.0])
        with settling():  # Manim's construction, not an edit of the author's
            f.edit(np.identity(3), None, -c)
        self._centred = True

    def _hand_over(self) -> None:
        if not self._in_container():
            self._typeset_frame()

    def _has_own_points(self) -> bool:
        return True

    def _point_groups(self, anchors: bool) -> list:
        x0, y0, x1, y1 = self.ink_box()
        corners = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]])
        return self._typeset_frame().map_groups([(corners, (None, None, None))])

    def _shift_own(self, v) -> None:
        from .handle import _guard_edit

        _guard_edit(self)
        self._typeset_frame().edit(np.identity(3), None, v)

    def _affine_own(self, func, L, about) -> None:
        from .handle import _guard_edit

        _guard_edit(self)
        if L is None:
            raise TypeError(f"{type(self).__name__}: a map that is not linear bends the glyphs: a warp does (C3 AD8)")
        self._typeset_frame().edit(L, about, None)

    def get_num_points(self) -> int:
        return 4

    @property
    def font_size(self) -> float:
        """The size it was made at times the scale base edits have given it (Manim reads it
        off the height); setting it scales about the centre, as Manim's setter does."""
        M = frame_of(self).M
        A = scene_linear(self)  # the owners above scale it too, on screen
        return self._font_size * float(np.linalg.norm((M if A is None else A @ M)[:, 1]))

    @font_size.setter
    def font_size(self, value) -> None:
        if value <= 0:
            raise ValueError("font_size must be greater than 0.")
        self.scale(value / self.font_size)


__all__ = ["TypesetRequest", "MeasureProvider", "RecordedBoxes", "set_measure_provider", "measure_provider",
           "using_measure_provider", "register_default_measure_provider", "current_measure_provider",
           "MeasureProviderUnset", "MeasureProviderUnavailable", "TypesetMeasureError", "Typeset"]
