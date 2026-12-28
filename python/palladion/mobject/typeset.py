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
import uuid
import weakref
from contextvars import ContextVar
from dataclasses import dataclass

import numpy as np

from palladion.ir import schema_fb as fb

from .frame import add, authored, frame_of, mapped_vector, matmul3
from .membership import scene_linear
from .handle import Mobject, _guard_edit, is_view, settling
from .slots import in_slot
from .stepping import guard_score
from .values import is_expr
from .vector import VectorFamily


@dataclass(frozen=True)
class TypesetRequest:
    """What a provider measures: the node's kind, source and face; for a Tex paragraph
    (kind "tex", an Equation in paragraph mode) also its environment and markers, which
    are as much its input as its source."""

    kind: str  # "math", "text" or "tex"
    source: str
    engine: str = "typst"
    font_family: str = ""
    weight: int = 400
    italic: bool = False
    environment: str = ""          # "tex": the environment as Manim writes it
    markers: tuple[int, ...] = ()  # "tex": sorted byte offsets of Manim's group markers


def node_request(node, kind: str) -> TypesetRequest:
    """The request a typeset node is measured by: `kind` ("math" for an Equation, "text" for a
    Text) and the node's source, engine and face, and an Equation in paragraph mode as a "tex"
    request with its environment and markers. The one reading of a node every measure makes,
    so that the build (which reads the same fields from the package) sets what was measured."""
    engine = "tex" if getattr(node, "engine", fb.TexEngine.Typst) == fb.TexEngine.Tex else "typst"
    st = node.style
    if kind == "math" and getattr(node, "mode", fb.EquationMode.Math) == fb.EquationMode.TexParagraph:
        return TypesetRequest("tex", node.source, engine, st.font_family, st.weight, st.italic, node.environment,
                              tuple(node.markers))
    return TypesetRequest(kind, node.source, engine, st.font_family, st.weight, st.italic)


def asks_still(node, kind: str, request: TypesetRequest) -> bool:
    """Whether `node_request(node, kind)` is `request`, without making another."""
    st, para = node.style, kind == "math" and getattr(node, "mode", fb.EquationMode.Math) == fb.EquationMode.TexParagraph
    return (request.source == node.source and request.kind == ("tex" if para else kind)
            and (request.engine == "tex") == (getattr(node, "engine", fb.TexEngine.Typst) == fb.TexEngine.Tex)
            and request.font_family == st.font_family and request.weight == st.weight and request.italic == st.italic
            and (not para or request.environment == node.environment and request.markers == tuple(node.markers)))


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
    guard_score("set_measure_provider")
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
    guard_score("register_default_measure_provider")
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


# Each provider a box was measured by, as plain data: this process's nonce and a serial per
# provider object. A typeset keeps the token beside its box, so a copy and a pickle carry no
# provider, and a box loaded into another process never matches that process's providers.
_NONCE = uuid.uuid4().hex
_SERIALS = itertools.count(1)
_TOKENS: dict[int, tuple] = {}  # id(provider) -> (reference to it, serial)
_TOKENS_LOCK = threading.Lock()


def _provider_token(provider) -> tuple[str, int]:
    """The token of `provider`: equal for the same object, in this process only."""
    entry = _TOKENS.get(id(provider))
    if entry is not None and entry[0]() is provider:
        return _NONCE, entry[1]
    with _TOKENS_LOCK:
        key = id(provider)
        entry = _TOKENS.get(key)
        if entry is not None and entry[0]() is provider:
            return _NONCE, entry[1]
        try:
            ref = weakref.ref(provider, lambda _r, key=key: _TOKENS.pop(key, None))
        except TypeError:  # not weakly referable: held for the process
            ref = (lambda p=provider: p)
        _TOKENS[key] = (ref, next(_SERIALS))
        return _NONCE, _TOKENS[key][1]


_grid = ContextVar("palladion_grid_measure", default=None)


def _grid_batch(provider, index):
    """`provider`'s state for the grid being laid out, `index(rows)` made at its first
    read; None outside a grid or for another provider."""
    grid = _grid.get()
    if grid is None or current_measure_provider() is not provider:
        return None
    rows, batches = grid
    if provider not in batches:
        batches[provider] = index(rows)
    return batches[provider]


@contextlib.contextmanager
def _grid_measurements(rows):
    """Offer co-located requests at the first real ink read. Nothing here
    creates a provider, centres a cell or forces glyphs to be declared."""
    token = _grid.set((rows, {}))
    try:
        yield
    finally:
        _grid.reset(token)


_CONTAINERS = (fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer)


_OWN = object()


_UPRIGHT = [[1.0, 0.0], [0.0, 1.0], [0.0, 0.0]]


def refuse_turned(handle, M: np.ndarray, what: str, above=_OWN) -> None:
    """Refuses a read of the extent of ink given as an upright box, mapped by `M` in
    `handle`'s frame (a typeset's whole ink, or one glyph's). Manim reduces the glyphs'
    outline points; the provider gives the upright ink box. Its corners give the
    glyphs' extremes along each scene axis exactly when each axis reads one of the
    box's two axes (a quarter turn, a flip, a turn about an axis in its plane), and not
    after any other turn, where a corner sticks out past every glyph: such a read is
    refused, not answered with the corners. `what` names the thing in the message (a
    typeset: its class and source), or makes that name when called: only a refusal
    formats it. `above` is the handle's `scene_linear`, where the caller has it."""
    A = scene_linear(handle) if above is _OWN else above
    C = np.asarray(M if A is None else matmul3(A, M))[:, :2]
    if C.dtype == object:
        if not any(all(is_expr(v) or v != 0 for v in row) for row in C):
            return
        name = what() if callable(what) else what
        raise TypeError(
            f"{name}: its turn follows a value, and what a turned text covers is that of its letters' outlines, which "
            "only the engine has. Place and measure it before you turn it, turn it about a point you name "
            "(`about_point=...`), or read it where it is needed as the scene plays, by `.live` (`x.live.get_center()`)")
    if C.dtype == float:  # numbers: read one by one, which for six of them is quicker
        rows = C.tolist()
        if rows == _UPRIGHT:
            return
        tol = 1e-12 * max([abs(v) for row in rows for v in row])
        if not any([abs(x) > tol and abs(y) > tol for x, y in rows]):
            return
    tol = 1e-12 * float(np.max(np.abs(C)))
    if np.any((np.abs(C[:, 0]) > tol) & (np.abs(C[:, 1]) > tol)):
        raise NotImplementedError(
            f"{what() if callable(what) else what} is turned, not by a quarter turn, or leaned, so its extent is that of its glyphs' outlines, which the "
            "measure provider does not give yet (only the upright ink box): place and measure it before turning "
            "it, and turn it about an explicit about_point")


def _edited(handle):
    """The typeset whose outline `handle` draws (itself, or a glyph's or a selection's
    equation) when an edit before the timeline maps that outline (`Typeset._base_warp`),
    else None. A view reads the engine's state, which knows where the outline is."""
    eq = handle if isinstance(handle, Typeset) else getattr(handle, "_equation", None)
    if not isinstance(eq, Typeset) or eq.__dict__.get("_base_warp") is None or is_view(handle):
        return None
    return eq


def refuse_bent_read(handle) -> None:
    """Refuses a read of geometry that an edit of the outline before the timeline changed
    (`apply_function`, `make_smooth`): the typeset's own, or its glyphs'. The build alone
    knows where the edited outline lies; the measurements taken before it stay the
    typeset's own (`Typeset._ink_box`)."""
    eq = _edited(handle)
    if eq is None:
        return
    how = "smoothed by make_smooth" if eq._base_warp[0] is None else "bent by apply_function"
    raise NotImplementedError(f"{type(eq).__name__} {eq.node.source!r} has its outline {how} before the timeline: "
                              "where its points are, only the build knows, so a read that needs them (a centre, a "
                              "box, an edge, a size, a glyph's) is not available after it: read it before the edit, "
                              "or give an about_point; on the timeline, reads of it are the engine's")


def refuse_bent_glyph_edit(handle) -> None:
    """Refuses a base edit of a glyph's own place after its equation's outline was bent
    before the timeline: the bend mapped the glyph where it stood, and the warp the
    compile writes maps it where it stands at the scene's start."""
    eq = _edited(handle)
    if eq is None or eq is handle or eq._base_warp[0] is None:
        return
    raise NotImplementedError(f"{handle!r}: its {type(eq).__name__} {eq.node.source!r} was bent by apply_function "
                              "before the timeline, which mapped each glyph where it stood: a glyph's own move after "
                              "the bend is not available: move the glyph before the bend, or move the whole equation")


class Typeset(VectorFamily, Mobject):
    """The base of `MathTex` and `Text` while each is one node (until V2's glyph nodes)."""

    _BOUNDARY_ANCHORS = True
    _VECTOR = True
    _KIND = "math"
    _READ_SETTLED = ("_correction", "_centred_ink", "_ink", "_ink_for")

    def _request(self) -> TypesetRequest:
        return node_request(self.node, self._KIND)

    def ink_box(self) -> tuple[float, float, float, float]:
        """The ink box in the node's own coordinates, in units (the provider's em box times the em);
        refused once an edit before the timeline maps the outline (`refuse_bent_read`)."""
        refuse_bent_read(self)
        return self._ink_box()

    def _ink_box(self) -> tuple[float, float, float, float]:
        """The ink box as measured, whatever edit of the outline followed. It is kept with
        what it was measured from (`_ink_for`: the box, the request and em, the provider's
        token), and measured again once the request or the em differs, or a provider other
        than the one that answered would answer now (the one set, else the default; with
        neither, nothing says it is stale). A box with no such record, or another box than
        the one recorded, was set by hand: it stays."""
        box = self.__dict__.get("_ink")
        if box is not None and self._ink_current(box):
            return box
        em = self.node.style.font_size
        try:
            request = self._request()
            provider = measure_provider()
            got = provider.ink_box(request)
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
            what = getattr(self, "tex_string", self.node.source)
            raise TypesetMeasureError(f"{where}{type(self).__name__} {what!r} could not be measured: "
                                      f"{e}", site=tuple(site) if site else None) from e
        self._ink = box
        self._ink_for = (box, (request, em), _provider_token(provider))
        return box

    def _ink_current(self, box) -> bool:
        """Whether the kept `box` still answers: set by hand, or measured from what holds now."""
        made = self.__dict__.get("_ink_for")
        if made is None or made[0] != box:
            return True
        request, em = made[1]
        try:
            same = (asks_still(self.node, self._KIND, request) if type(self)._request is Typeset._request
                    else self._request() == request) and em == self.node.style.font_size
        except Exception:
            return False  # measured again, which reports it
        provider = current_measure_provider()
        if provider is None and _factory is not None:  # the default would answer: made as a read makes it
            try:
                provider = measure_provider()
            except (MeasureProviderUnset, MeasureProviderUnavailable):
                provider = None
        return bool(same) and (provider is None or made[2] == _provider_token(provider))

    def _check_layout_item(self, container) -> None:
        """Called before a layout request describes this typeset in `container`'s layout
        (core node; as an item, or beneath a group item): a typeset no layout can place at
        build refuses here."""

    def _in_container(self) -> bool:
        """Whether a layout says where this stands: an item out of the flow stands by itself, unless
        a pose puts it in the flow, whose slot it has from the start (`slots.to_slot`)."""
        p = self.node.parent
        if p is None or p.KIND not in _CONTAINERS:
            return False
        item = self.node.layout_item
        return item is None or item.get("in_flow", True) or in_slot(self)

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
        centring, t = c
        if t is not self._mark():
            self._correction = None
            return None
        return centring

    def _center_on_ink(self) -> None:
        """Compose the automatic centring beneath authored edits. A different
        measurement replaces only the vector we last put there."""
        if not self._centring_pending():
            return
        ink = self._ink_box()
        previous = self._correction_now()
        if previous is not None and self.__dict__.get("_centred_ink") == ink:
            return
        x0, y0, x1, y1 = ink
        f = frame_of(self)
        to_origin = -mapped_vector(f.M, np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.0]))
        with settling():  # Manim's construction, not an edit of the author's
            f.edit(None, None, to_origin if previous is None else to_origin - previous)
        self._correction = (to_origin, self._mark())
        self._centred_ink = ink

    def _centring_pending(self) -> bool:
        """A first measurement or an automatic correction whose ink has changed."""
        if "_correction" not in self.__dict__:
            return True
        if self._correction_now() is None:  # waived or explicitly positioned
            return False
        ink = self.__dict__.get("_ink")
        return self.__dict__.get("_ink_for") is not None and (
            self.__dict__.get("_centred_ink") != ink or not self._ink_current(ink))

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
        centring = self._correction_now()
        del self._correction
        if centring is not None:
            t = authored(self.node, "translation")  # beneath any clips, which start from it
            self.node.translation = tuple(add(t[i], -centring[i]) for i in range(3))

    def _leave_container(self, item) -> None:
        """Called on the copy of `item`, an item of a layout container, before it is put where
        that item is drawn: the slot's place counts as a centred one, though nothing moves."""
        if "_correction" in self.__dict__:
            return
        x0, y0, x1, y1 = ink = self._ink_box()
        self._correction = (-mapped_vector(frame_of(self).M, np.array([(x0 + x1) / 2, (y0 + y1) / 2, 0.0])), self._mark())
        self._centred_ink = ink

    def _join_container(self):
        """Called on a copy of an item as it becomes an item again; returns the undo, or None."""
        return None

    def _edit(self, L, about, v) -> None:
        """A base edit composed onto the node; the centring vector maps with it."""
        f = self._typeset_frame()
        centring = self._correction_now()
        f.edit(L, about, v)
        if centring is not None:
            self._correction = (centring if v is not None else mapped_vector(L, centring), self._mark())

    def _hand_over(self) -> None:
        if self._in_container():
            self._uncentre()
        else:
            self._center_on_ink()

    def _has_own_points(self) -> bool:
        return True

    def _placement_ink(self):
        return self._ink_box()

    def _point_groups(self, anchors: bool) -> list:
        refuse_bent_read(self)
        x0, y0, x1, y1 = self._placement_ink()
        corners = np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]])
        f = self._typeset_frame()
        self._refuse_turned(f.M)
        return f.map_groups([(corners, (None, None, None))])

    def _refuse_turned(self, M: np.ndarray) -> None:
        refuse_turned(self, M, lambda: f"{type(self).__name__} {self.node.source!r}")

    def _shift_own(self, v) -> None:
        _guard_edit(self)
        self._edit(None, None, v)

    def _affine_own(self, func, L, about) -> None:
        _guard_edit(self)
        if L is None:
            raise TypeError(f"{type(self).__name__}: a map that is not linear bends the glyphs: a warp does (C3 AD8)")
        self._edit(L, about, None)

    # -- control-point edits as a warp at the scene's start (C3 AD8; V5 M4) -----------------
    # `apply_function` and `make_smooth` reach the outlines the build draws: each is kept
    # here as a map of the node's own coordinates (where the outline is, beneath the node's
    # transform), so a later base edit of the transform composes after it as Manim's does
    # after its points are bent; the compile writes the composition as one warp at the
    # scene's first instant (`Compiler._emit_base_warps`). The engine carries each handle
    # with its anchor through the whole composition, which is Manim's carrying through each
    # function in turn: `f(a) + 0.01 d` is `f(a + 0.01 d0)` by the same step. Its smoothing
    # comes once, after the map, so a function after `make_smooth` is refused. An equation
    # drawn by its glyph nodes is edited as one: each glyph stands in the equation's
    # coordinates under its own transform, so the one map bends every glyph where it stood,
    # and the compile writes it on each glyph node. After the edit a read of the outline is
    # refused (`refuse_bent_read`), and after a bend so is a glyph's own move
    # (`refuse_bent_glyph_edit`).
    def _base_warp_entry(self, function, what: str):
        """The edit `what` (`function`, or None for `make_smooth`) as a map of the node's
        own coordinates: params 0 and 1, the point there now. Refuses before anything
        changes."""
        from .handle import _guard_edit, is_view

        if is_view(self):
            self._refuse_on_view(what)
        _guard_edit(self)
        name = f"{what} on {type(self).__name__} {self.node.source!r}"
        if self._in_container():
            raise NotImplementedError(f"{name}, an item of a layout: the layout places it at build, so where its "
                                      "outline stands when the edit maps it is not known here; edit it before it "
                                      "joins the layout")
        if function is None:
            return None
        done = self.__dict__.get("_base_warp")
        if done is not None and done[1]:
            raise NotImplementedError(f"{name} after make_smooth: the warp at the scene's start smooths the handles "
                                      "once, after its map; apply the functions first")
        from palladion import expr as X
        from palladion.animation.pointwise import traced_point_map

        C2, d2, z = self._frame_in(name, scene=True)
        for g in self.__dict__.get("_glyphs") or ():
            f = frame_of(g)
            if any(is_expr(v) for v in [*np.asarray(f.M).reshape(-1), *f.t]):
                raise NotImplementedError(f"{name}: its glyph {g!r} is placed by an expression, so where it stands "
                                          "when the function maps it is not one point; on the timeline, "
                                          "ApplyPointwiseFunction maps it where it stands then")
            M = np.asarray(f.M, dtype=float)
            if abs(float(f.t[2])) > 1e-9 or np.any(np.abs(M[2, :2]) > 1e-12 * float(np.max(np.abs(M)))):
                # the function reads the equation's one depth, which this glyph's points do not share
                raise NotImplementedError(f"{name}: its glyph {g!r} is moved off the equation's plane (a depth or a "
                                          "tilt of its own), and the function reads one depth for every glyph, the "
                                          "equation's; a glyph's own move and a bend cannot be combined (its move "
                                          "after the bend is refused too): move the whole equation instead")
        fx, fy = traced_point_map(function, name, z)  # refused where it would move z at that depth
        inv = np.linalg.inv(C2)
        x, y = X.param(0), X.param(1)
        sx, sy = C2[0, 0] * x + C2[0, 1] * y + d2[0], C2[1, 0] * x + C2[1, 1] * y + d2[1]
        qx, qy = X.substitute((fx, fy), {0: sx, 1: sy, 3: z})  # the function reads the plane's depth as z
        qx, qy = qx - d2[0], qy - d2[1]
        return inv[0, 0] * qx + inv[0, 1] * qy, inv[1, 0] * qx + inv[1, 1] * qy

    def _refuse_on_view(self, what: str) -> None:
        """An edit of the outline on a view: `.animate` records a change of progress and
        `.live` reads the engine's state, and neither is an outline's base."""
        from .animate import _LiveView

        call = f"{what}(...)" if what == "apply_function" else f"{what}()"
        kind = type(self._real).__name__
        if isinstance(self, _LiveView):
            raise TypeError(f"`.live`.{what} edits {self._real!r} through a read of the engine's state: write "
                            f"{call} before the timeline, on the {kind} itself")
        raise NotImplementedError(f"{what} under `.animate` edits the outline of {self._real!r}, which is not a "
                                  f"change of progress: write {call} before the timeline, on the {kind} itself, or "
                                  "on the timeline as a warp (ApplyPointwiseFunction, SmoothedVectorizedHomotopy)")

    def _add_base_warp(self, entry) -> None:
        """Composes an entry of `_base_warp_entry` after the edits kept before it; the
        first edit's line is the warp's (`_base_warp_site`)."""
        from palladion import expr as X

        done = self.__dict__.get("_base_warp")
        if done is None:
            site = X.call_site()
            self._base_warp_site = site if site[1] > 0 else getattr(self.node, "site", None)
        if entry is None:  # make_smooth: once, after the map
            self._base_warp = (None if done is None else done[0], True)
        elif done is None or done[0] is None:
            self._base_warp = (entry, False)
        else:
            self._base_warp = (X.substitute(entry, {0: done[0][0], 1: done[0][1]}), False)

    def _frame_in(self, what: str, *, scene: bool):
        """`(C, d, z)`: `x = C u + d` for a point `u` of the node's own plane (2x2 and 2),
        at the depth `z`, as it stands now; numbers only. `x` is in the scene's coordinates,
        where the author's function maps it (`scene`), else in those of the node's
        embedding, where the engine's warp hands its map a point: the scene's, and on an
        in-world card the card's own (`membership.embedding_affine`)."""
        from .membership import embedding_affine, scene_affine

        f = self._typeset_frame()
        M, t = np.asarray(f.M), list(f.t)
        chain = scene_affine(self) if scene else embedding_affine(self)
        A, b = (np.identity(3), [0.0, 0.0, 0.0]) if chain is None else (np.asarray(chain[0]), list(chain[1]))
        if any(is_expr(v) for v in [*M.reshape(-1), *t, *A.reshape(-1), *b]):
            when = ("so where its outline stands when the edit maps it is not one point" if scene else
                    "after its outline was edited before the timeline, and the warp at the scene's start is "
                    "written for an outline placed by numbers")
            raise NotImplementedError(f"{what}: its place is an expression (it follows a value), {when}: give the "
                                      "edit on the timeline instead, as ApplyPointwiseFunction, which maps the outline "
                                      "where it stands then, or place it by numbers")
        C = A.astype(float) @ M.astype(float)
        d = A.astype(float) @ np.asarray(t, dtype=float) + np.asarray(b, dtype=float)
        tol = 1e-12 * float(np.max(np.abs(C)))  # a flip's roundoff, as `refuse_turned`'s
        if abs(C[2, 0]) > tol or abs(C[2, 1]) > tol:
            raise NotImplementedError(f"{what}: it is turned out of the scene's plane; a warp maps a plane's two "
                                      "coordinates")
        return C[:2, :2], d[:2], float(d[2])

    def _base_warp_scene(self):
        """What the compile writes at the scene's start: `(fn(p, x, y), smooth)` in the
        coordinates of the node's embedding, from the node's own map through its place as
        handed over; None where no edit was given."""
        done = self.__dict__.get("_base_warp")
        if done is None:
            return None
        from palladion import expr as X

        local, smooth = done
        if local is None:
            return (lambda p, x, y: (x, y)), smooth
        C2, d2, _ = self._frame_in(f"{type(self).__name__} {self.node.source!r}'s edits of its outline", scene=False)
        inv = np.linalg.inv(C2)
        x, y = X.param(0), X.param(1)
        lx, ly = x - d2[0], y - d2[1]
        ox, oy = X.substitute(local, {0: inv[0, 0] * lx + inv[0, 1] * ly, 1: inv[1, 0] * lx + inv[1, 1] * ly})
        mapped = (C2[0, 0] * ox + C2[0, 1] * oy + d2[0], C2[1, 0] * ox + C2[1, 1] * oy + d2[1])
        return (lambda p, x, y: X.substitute(mapped, {0: x, 1: y})), smooth

    def get_num_points(self) -> int:
        return 4

    @property
    def font_size(self) -> float:
        """Manim's: the size it was made at times its height now over its height when made
        (a turn changes it, as it changes the height); setting it scales about the
        centre, as Manim's setter does. Alone, its height is the ink box's under the
        node's and the owners' linear parts, which a position does not change: where the
        scene's y reads the box's y alone, the ratio is that scale and needs no box. With
        members of its own (Manim's family), the height is the family's extent along y."""
        refuse_bent_read(self)
        M = frame_of(self).M
        A = scene_linear(self)  # the owners above scale it too, on screen
        C = np.asarray(M if A is None else matmul3(A, M))
        if C.dtype == object:
            self._refuse_turned(M)
            if self._submobjects or not (is_expr(C[1, 1]) or C[1, 1] != 0):
                x0, y0, x1, y1 = self._ink_box()
                return self._font_size * self._picture_height() / (y1 - y0)
            return self._font_size * abs(C[1, 1])
        if not self._submobjects and abs(C[1, 0]) <= 1e-12 * float(np.max(np.abs(C[:, :2]))):  # as `_refuse_turned`
            return self._font_size * abs(float(C[1, 1]))
        x0, y0, x1, y1 = self._ink_box()
        if y1 == y0:
            raise ValueError(f"{type(self).__name__} {self.node.source!r} has no height, so it has no font size to "
                             "read (Manim divides by its height when made)")
        if self._submobjects:
            return self._font_size * float(self._picture_height()) / (y1 - y0)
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
           "MeasureProviderUnset", "MeasureProviderUnavailable", "TypesetMeasureError", "Typeset", "refuse_turned",
           "refuse_bent_read", "refuse_bent_glyph_edit"]
