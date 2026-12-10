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
both of Manim's point sets. Difference, named: those corners are the glyphs' extremes
along the scene's axes only while the box is upright or turned by quarter turns, so a
read of a node turned otherwise is refused (Manim reads the glyphs' outlines), until
the provider answers for a turned box. A typeset node inside a layout container is placed by the
layout (AD11): it is not centred, and its box is the layout's to read (V8). Difference,
named: Manim's glyphs are members, so a member put at the back is drawn beneath them;
here they are one node drawn before every member, so `add_to_back` and
`add_background_rectangle` are refused, naming the group that draws the member first,
until V2's glyph nodes.
"""

from __future__ import annotations

import contextlib
import itertools
import math
import threading
from dataclasses import dataclass

import numpy as np

from palladion.ir import schema_fb as fb

from .frame import add, authored, frame_of
from .membership import scene_linear
from .handle import Mobject
from .values import is_expr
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
    """The registered default provider cannot be made in this process (it was not started
    on a scene script); its message says why and names set_measure_provider."""


class TypesetMeasureError(RuntimeError):
    """A typeset node's measurement was refused: names the node's line and source, and
    chains the provider's (or the slot's) own error. `site` is the measured node's
    `(file, line)` (None when it has none), so a runner reports where the node was
    written without parsing the message."""

    def __init__(self, message: str, site: tuple[str, int] | None = None):
        super().__init__(message)
        self.site = site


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


def refuse_turned(handle, M: np.ndarray, what: str) -> None:
    """Refuses a read of the extent of ink given as an upright box, mapped by `M` in
    `handle`'s frame (a typeset's whole ink, or one glyph's). Manim reduces the glyphs'
    outline points; the provider gives the upright ink box. Its corners give the
    glyphs' extremes along each scene axis exactly when each axis reads one of the
    box's two axes (a quarter turn, a flip, a turn about an axis in its plane), and not
    after any other turn, where a corner sticks out past every glyph: such a read is
    refused, not answered with the corners. `what` names the thing in the message (a
    typeset: its class and source), or makes that name when called: only a refusal
    formats it."""
    A = scene_linear(handle)
    C = (M if A is None else A @ M)[:, :2]
    tol = 1e-12 * float(np.max(np.abs(C)))
    if np.any((np.abs(C[:, 0]) > tol) & (np.abs(C[:, 1]) > tol)):
        raise NotImplementedError(
            f"{what() if callable(what) else what} is turned, not by a quarter turn, so its extent is that of its glyphs' outlines, which the "
            "measure provider does not give yet (only the upright ink box): place and measure it before turning "
            "it, and turn it about an explicit about_point")


class Typeset(VectorFamily, Mobject):
    """The base of `MathTex` and `Text` while each is one node (until V2's glyph nodes)."""

    _BOUNDARY_ANCHORS = True
    _VECTOR = True
    _KIND = "math"
    _READ_SETTLED = ("_correction", "_ink")  # a read centres it at first need, and keeps its ink box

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
                                          f"{e}", site=tuple(site) if site else None) from e
            self._ink = box
        return box

    def _in_container(self) -> bool:
        p = self.node.parent
        return p is not None and p.KIND in _CONTAINERS

    def _typeset_frame(self):
        """The node's transform, centred on the ink box at first need, as Manim centres.
        An item of a layout container is placed by the layout, so not centred (a centring
        given before it joined is taken off: `_uncentre`); reading where it is goes
        through the container's `_member_groups`, as every member's does."""
        if self._in_container():
            self._uncentre()
        else:
            self._center_on_ink()
        return frame_of(self)

    # The centring is the handle's, apart from what was authored: `_correction` holds the
    # vector it added to the node's translation, as later edits have mapped it, with the
    # translation the node stored after the handle last wrote it. A direct assignment to
    # the node's translation replaces the vector, so a translation that is not the object
    # recorded drops it, whatever its numbers; a turn or a scale assigned leaves it in the
    # translation, where it still is. No `_correction` at all: not centred yet; None:
    # centred, nothing to undo.
    def _mark(self):
        return authored(self.node, "translation")

    def _correction_now(self):
        """The centring vector the node's translation holds now, or None."""
        c = self.__dict__.get("_correction")
        if c is None:
            return None
        vector, t = c
        if t is not self._mark():
            self._correction = None
            return None
        return vector

    def _center_on_ink(self) -> None:
        """Centres the node on its ink box, once: before any edit it was given (Manim
        centres at construction), so the centring is composed beneath them. A failed
        measurement changes nothing, and the next need asks again."""
        if "_correction" in self.__dict__:
            return
        from .handle import settling

        x0, y0, x1, y1 = self.ink_box()
        f = frame_of(self)
        vector = -(f.M @ np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.0]))
        with settling():  # Manim's construction, not an edit of the author's
            f.edit(np.identity(3), None, vector)
        self._correction = (vector, self._mark())

    def _centring_pending(self) -> bool:
        """Whether the node is still to be centred on its ink box (at its first need)."""
        return "_correction" not in self.__dict__

    def _waive_centring(self) -> None:
        """Never centres the node on its ink (Manim's `should_center=False`): what
        holds now stays, with no centring vector to take off later; a layout's
        uncentring leaves the waiver."""
        self._correction = None
        self._centring_waived = True

    def _uncentre(self) -> None:
        """Takes off the centring of `_center_on_ink` that the translation still holds: a
        layout places an item by its ink box, so the item's translation is then its
        authored offset from its slot alone, whether or not a read centred it before.
        It reads no frame: an item never centred has nothing to take off."""
        if "_correction" not in self.__dict__ or self.__dict__.get("_centring_waived"):
            return
        vector = self._correction_now()
        del self._correction
        if vector is not None:
            t = authored(self.node, "translation")  # beneath any clips, which start from it
            self.node.translation = tuple(add(t[i], -vector[i]) for i in range(3))

    def _edit(self, L, about, v) -> None:
        """A base edit composed onto the node; the centring vector maps with it."""
        f = self._typeset_frame()
        vector = self._correction_now()
        f.edit(L, about, v)
        if vector is not None:
            self._correction = (vector if v is not None else L @ vector, self._mark())

    def _hand_over(self) -> None:
        if self._in_container():
            self._uncentre()
        else:
            self._center_on_ink()

    def _has_own_points(self) -> bool:
        return True

    def _point_groups(self, anchors: bool) -> list:
        x0, y0, x1, y1 = self.ink_box()
        corners = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]])
        f = self._typeset_frame()
        self._refuse_turned(f.M)
        return f.map_groups([(corners, (None, None, None))])

    def _refuse_turned(self, M: np.ndarray) -> None:
        refuse_turned(self, M, lambda: f"{type(self).__name__} {self.node.source!r}")

    def _shift_own(self, v) -> None:
        from .handle import _guard_edit

        _guard_edit(self)
        self._edit(np.identity(3), None, v)

    def _affine_own(self, func, L, about) -> None:
        from .handle import _guard_edit

        _guard_edit(self)
        if L is None:
            raise TypeError(f"{type(self).__name__}: a map that is not linear bends the glyphs: a warp does (C3 AD8)")
        self._edit(L, about, None)

    def get_num_points(self) -> int:
        return 4

    @property
    def font_size(self) -> float:
        """Manim's: the size it was made at times its height now over its height when made
        (a turn changes it, as it changes the height); setting it scales about the
        centre, as Manim's setter does. Alone, its height is the ink box's under the
        node's and the owners' linear parts, which a position does not change: where the
        scene's y reads the box's y alone, the ratio is that scale and needs no box. With
        members of its own (Manim's family), the height is the family's."""
        M = frame_of(self).M
        A = scene_linear(self)  # the owners above scale it too, on screen
        C = M if A is None else A @ M
        if not self._submobjects and abs(C[1, 0]) <= 1e-12 * float(np.max(np.abs(C[:, :2]))):  # as `_refuse_turned`
            return self._font_size * abs(float(C[1, 1]))
        x0, y0, x1, y1 = self.ink_box()
        if y1 == y0:
            raise ValueError(f"{type(self).__name__} {self.node.source!r} has no height, so it has no font size to "
                             "read (Manim divides by its height when made)")
        if self._submobjects:
            return self._font_size * float(self.height) / (y1 - y0)
        self._refuse_turned(M)
        ys = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]]) @ C[1]
        return self._font_size * float(np.max(ys) - np.min(ys)) / (y1 - y0)

    @font_size.setter
    def font_size(self, value) -> None:
        if value <= 0:
            raise ValueError("font_size must be greater than 0.")
        self.scale(value / self.font_size)

    # Manim's glyphs are the typeset mobject's members, so a member put at the back is
    # drawn beneath them. While the glyphs here are one node, drawn before every member,
    # a member at the back would be drawn over them, and both are refused; a subclass
    # whose glyphs are its member nodes says so (`_glyphs_are_members`), and Manim's apply.
    def _glyphs_are_members(self) -> bool:
        return False

    def add_to_back(self, *mobjects):
        if not mobjects:  # Manim's: adding none changes nothing
            return self
        if self._glyphs_are_members():
            return super().add_to_back(*mobjects)
        raise NotImplementedError(
            f"{type(self).__name__} {self.node.source!r}.add_to_back: its glyphs are one node until V2's glyph nodes, "
            "drawn before its members, so a member at the back would be drawn over them: group them instead, "
            "the member first (VGroup(member, t))")

    def add_background_rectangle(self, color=None, opacity: float = 0.75, **kwargs):
        from .handle import _guard_edit

        _guard_edit(self, membership=True)  # an edit of its members: refused before the frame is read
        # Sized off the extent: refused off a quarter turn, as a read of it is, before the
        # glyphs are asked (their corners stick out past the outlines as the box's do).
        self._refuse_turned(self._typeset_frame().M)
        if self._glyphs_are_members():
            return super().add_background_rectangle(color, opacity, **kwargs)
        raise NotImplementedError(
            f"{type(self).__name__} {self.node.source!r}.add_background_rectangle: its glyphs are one node until V2's "
            "glyph nodes, drawn before its members, so the rectangle would be drawn over them: group them instead, "
            "the rectangle first (VGroup(BackgroundRectangle(t), t))")


__all__ = ["TypesetRequest", "MeasureProvider", "RecordedBoxes", "set_measure_provider", "measure_provider",
           "using_measure_provider", "register_default_measure_provider", "current_measure_provider",
           "MeasureProviderUnset", "MeasureProviderUnavailable", "TypesetMeasureError", "Typeset", "refuse_turned"]
