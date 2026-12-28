"""Plain geometry reads that answer the base where an animation moves the object (C3 V3).

A plain read (`mob.get_left()`, `mob.width`, `next_to(mob)`) answers where `mob` is before
the timeline. Manim's script reads it where it stands after the plays its script ran
before the read, so a read written after an animation that moves the object answers
differently there. The SDK cannot tell which item consumes the number a read returns,
so it does not answer otherwise: it names the read (`PLAIN_READ_IS_BASE`, a warning at
the read's line) where the timeline holds an animation, made before the read, that
leaves the object's geometry other than the base beyond root `I1`'s tolerance. Writing
`mob.live.<read>()` (where it is as the timeline plays) or `mob.base.<read>()` (before
the timeline) states which is meant and is never named.

What is recorded: a read the author's code makes (its caller outside the package; its
tests count as outside), of a number (an expression already follows the engine), on a
handle and not a view (`.animate`'s, `.live`'s), outside a compile and a stepped bake's
call. Its value and its array arguments are copied as the read returns. What names it
(`check`, once the compile has written every clip): an author of a clip (the animation
the script made, not the group or holder the clip is written over) writing the geometry
of the handle's node or of a node above it (translation, rotation, angle, scale), or of
any node of its family (those and its points), made before the read (by
the making order items and reads share, an item's taken when its construction ends;
an item with none by its line in the read's file, and one written in another file is
taken as made before), whose clip ends other
than where it starts or not on a number. An `.animate` chain that has a view of the
handle answers the read itself, as its chain leaves it (the view's answer, in the boxes it
captured at the chain's start, taken at the base, `_at_base`), where that number is proved,
and is named with it where it differs from the base by more than `TOLERANCE`. Any other
writer may move it, and is named as such. A chain never played writes no clip, and names
nothing.

The warning states a number ("moves it to X") only where the number is proved, which is
three things together: the chain's change is known from the base (every box it read is one
the view captured at its start); every node whose box is substituted, the read handle's and
each operand's (its family and the nodes above it), holds its base when the chain's clip
starts; the chain's rate function, and each group's it plays in, reach 1 at its end; and
the chain is the clip's one author and staggers nothing (no `lag_ratio`).
Everywhere else it says the chain "may move it", which is never wrong. A move proved
within `TOLERANCE` is never named: the view's number, or the chain's own end where it is
the sole author of numeric translations from the base (`_within`).

The check names a read and does not refuse: a read beside the animation in one play
reads the base in Manim too, and no rule here tells that one from a read after it.
"""

from __future__ import annotations

import contextlib
import functools
import sys
import warnings
import weakref

import numpy as np

from palladion.core import PLACING
from palladion.expr import _internal

# Each import here names a module, never the package (`from . import x` waits on the package's
# init): a thread may run this body while another holds that init, which needs this module.
from .making_order import SEQ  # noqa: F401  (the making order; edits takes it from there)
from .stepping import register as _register

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_register(globals())

CODE = "PLAIN_READ_IS_BASE"
# Root I1's tolerance: 1 px at 1080p, at 135 px per unit (a frame 8 units high).
TOLERANCE = 1 / 135
# The methods and properties that read a handle's geometry, as `Placement` names them
# (a subclass's override of one is recorded too, `install`).
READS = ("get_critical_point", "get_edge_center", "get_corner", "get_center", "get_bounding_box",
         "get_center_of_mass", "get_boundary_point", "get_midpoint", "get_top", "get_bottom", "get_right",
         "get_left", "get_zenith", "get_nadir", "length_over_dim", "get_width", "get_height", "get_depth",
         "get_coord", "get_x", "get_y", "get_z", "get_start", "get_end", "get_start_and_end")
PROPERTIES = ("width", "height", "depth")
# The play form's script state (`timeline/script_state.py`) answers these too, after a play, as
# it answers the geometry reads above: a colour read, a point the shape gives (the control
# points themselves among them). Copies take their own path to keep the caller's memo.
# Not recorded for the warning, which names geometry reads alone.
SCRIPT_READS = ("get_color", "get_colors", "get_fill_color", "get_fill_colors", "get_fill_opacity",
                "get_fill_opacities", "get_stroke_color", "get_stroke_colors", "get_stroke_width",
                "get_stroke_opacity", "get_stroke_opacities", "get_opacity", "get_brightness", "get_sheen_direction",
                "get_sheen_factor", "get_style", "get_all_points", "get_anchors", "get_start_anchors",
                "get_end_anchors", "get_vertices", "get_arc_length", "point_from_proportion", "at", "get_angle",
                "get_length", "get_vector", "get_unit_vector", "get_slope", "get_projection", "get_arc_center",
                "get_first_handle", "get_last_handle", "get_num_points", "c2p", "coords_to_point", "p2c",
                "point_to_coords", "n2p", "number_to_point", "p2n", "point_to_number", "i2gp",
                "input_to_graph_point", "get_origin", "get_nth_curve_points", "get_subpaths",
                "get_anchors_and_handles", "get_points_defining_boundary", "get_last_point", "get_num_curves",
                "get_nth_curve_function", "get_nth_curve_function_with_length", "get_nth_curve_length",
                "get_nth_curve_length_pieces", "get_curve_functions", "get_curve_functions_with_lengths",
                "get_direction", "proportion_from_point", "get_subcurve", "get_gradient_start_and_end_points",
                "_plot_pose", "_plot_data", "_words_height")
PROPERTY_READS = ("color", "fill_color", "stroke_color", "points", "emission", "emission_strength", "roughness", "metalness", "motion_blur")
# The play form's script state while a play-form scene answers reads (`script_state.ScriptState`),
# else None: set by the scene at its first play.
HOOK: list = [None]
_SHAPING = PLACING + ("geometry",)  # a node of its family by these and its points

_READS: dict[int, tuple] = {}  # id(handle) -> (weakref to it, [Read])
_OFF = 0  # compiles running (`Compiler.compile`): their reads are the engine's, not the author's


class PlainReadWarning(UserWarning):
    """A plain read named at its line (`PLAIN_READ_IS_BASE`): `code`, and the message."""

    def __init__(self, code: str, message: str):
        self.code, self.text = code, message
        super().__init__(code, message)  # the args rebuild it (`type(w)(*w.args)`, as pytest-xdist does)

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


class Read:
    __slots__ = ("seq", "site", "name", "args", "kwargs", "value")

    def __init__(self, seq, site, name, args, kwargs, value):
        self.seq, self.site, self.name, self.args, self.kwargs, self.value = seq, site, name, args, kwargs, value


class Off:
    """While held, no read is recorded (a compile's own reads)."""

    def __enter__(self):
        global _OFF
        _OFF += 1

    def __exit__(self, *exc):
        global _OFF
        _OFF -= 1


_CUT: list = [None]  # the script state whose cut is being taken (`at_cut`)
_ASKED: list = [None]  # `(handle, name, the frame that reads it)` of the outermost read under way after a play


@contextlib.contextmanager
def at_cut(state, cut):
    """While held, a box that follows a value is read where the edit `cut` starts (`timeline/settled.py`)."""
    _CUT[0], state.cut = state, cut
    try:
        yield
    finally:
        _CUT[0] = state.cut = None


def line():
    """The script state that says what a value is where a box is now read, or None where the box is read as
    it was made: before any play, in a compile, in a stepped bake's call (`current` serves its values)."""
    state = _CUT[0] or HOOK[0]
    if state is None or _CUT[0] is None and (_OFF or _IN_CALL or not state.plays or state._scene() is None):
        return None
    return state


def asked() -> tuple | None:
    """The read under way, `(handle, name, whether the handle itself reads it, as it is put in its place)`."""
    if _ASKED[0] is None:
        return None
    handle, name, frame = _ASKED[0]
    return handle, name, frame is None or _internal(frame.f_code.co_filename) and frame.f_locals.get("self") is handle


@contextlib.contextmanager
def placing(handle):
    """While held, what is read is read to put `handle` in its place."""
    was, _ASKED[0] = _ASKED[0], (handle, "get_center", None)
    try:
        yield
    finally:
        _ASKED[0] = was


def _holds_expr(value) -> bool:
    """Whether `value` holds an expression that varies (a constant one is its number)."""
    from palladion.expr import Expr

    def varies(v) -> bool:
        return isinstance(v, Expr) and bool(v.has_time or v.has_param or v.has_loop)

    if isinstance(value, Expr):
        return varies(value)
    if isinstance(value, dict):
        return any(_holds_expr(v) for v in value.values())
    if isinstance(value, (tuple, list)):
        return any(_holds_expr(v) for v in value)
    if isinstance(value, np.ndarray) and value.dtype == object:
        return any(varies(v) for v in value.ravel())
    return False


def _number(value) -> np.ndarray | None:
    """The read's value as floats, or None where it is not numbers (an expression that
    varies, which converting would refuse as a concrete read)."""
    if _holds_expr(value):
        return None
    try:
        if isinstance(value, tuple):
            value = [np.asarray(v, dtype=float) for v in value]
            return np.concatenate([v.ravel() for v in value])
        return np.array(value, dtype=float).ravel()  # a copy: the caller may change the array it was given
    except (TypeError, ValueError):
        return None


def _held(a):
    """An argument as the read was given it: a mutable array copied, so a later change of the
    caller's array does not change the query the check replays."""
    if isinstance(a, np.ndarray):
        return a.copy()
    if isinstance(a, list):
        return [_held(x) for x in a]
    return a


def note(handle, name: str, args: tuple, kwargs: dict, value, depth: int) -> None:
    """Records a read of `handle` made by the author's code: the frame `depth` above this
    call is the caller of the method that read (see the module's docstring). Nothing in the
    play form, where a read after a play answers the state the plays leave."""
    if _OFF or _IN_CALL or HOOK[0] is not None or "_real" in handle.__dict__:
        return
    caller = sys._getframe(depth)
    if caller.f_code.co_filename.endswith("/mobject/at_line.py"):  # which stands before the method that read
        caller = caller.f_back
    if _internal(caller.f_code.co_filename):
        return
    number = _number(value)
    if number is None:
        return
    entry = _READS.get(id(handle))
    if entry is None or entry[0]() is not handle:
        entry = _READS[id(handle)] = (weakref.ref(handle), [])
    args, kwargs = tuple(_held(a) for a in args), {k: _held(v) for k, v in kwargs.items()}
    entry[1].append(Read(next(SEQ), (caller.f_code.co_filename, caller.f_lineno), name, args, kwargs, number))


def _there(handle, name: str, depth: int, *, copy_memo=None):
    """In the play form, the handle a read of `handle` answers from at the script's line (its
    script state's shadow, `script_state.ScriptState.answer`), else None: outside a compile,
    the hand-over, a stepped bake's call and a view. The frame `depth` above this call is the
    read's caller: a read the package makes for the author's call (`SurroundingRectangle(a)`,
    `next_to(a)`) answers the state too, as Manim's reads where `a` stands; one inside an
    edit of the handle's own members (a number's `set_value` placing its new parts) reads
    the handle itself (`answer`'s `inside_edit`)."""
    state = HOOK[0]
    if _OFF or _IN_CALL or "_real" in handle.__dict__:
        return None
    guard = handle.__dict__.get("_guard_plain_read")
    if state is None and guard is None:
        return None
    inside = copy_memo is None and _internal(sys._getframe(depth).f_code.co_filename)
    if guard is not None:
        guard(handle, name, state, inside)
    if state is not None:
        return state.answer(handle, name, inside_edit=inside, copy_memo=copy_memo)
    return None


def deepcopy_at_line(handle, memo, own=None):
    """All handle copies read the whole pose and share one alias map per operation. Whether the copy has values of its
    `own` in the place of those that belong to it is asked of the caller where it isn't said: an author's has, and one the
    SDK draws beside the original follows what that does."""
    from palladion.core import Node
    from palladion.layout.measure import forget_plays

    from . import along
    from .copying import LATER, LINE, SHADOW, copy_placed, own_values, plans_in_copy, rebind_reads

    if _OFF or _IN_CALL or "_real" in handle.__dict__:
        return copy_placed(handle, memo)
    own = not _internal(sys._getframe(2).f_code.co_filename) if own is None else own
    memo.setdefault(LINE, line())
    values = own_values(handle, memo, own)
    LATER.append([] if own else None)
    try:
        there = _there(handle, "copy", 2, copy_memo=memo)
        result = copy_placed(handle, memo) if there is None else there
    finally:
        later = LATER.pop()
    if there is not None and HOOK[0].turned:
        from .copying import _handles
        from .turn_to import copied

        copied(HOOK[0], _handles(handle), memo)
    settle = [h._complete_copy(memo) for h in later or ()]
    if own and not SHADOW[0]:
        if along.ANY[0]:
            along.refuse_parted(memo)
        plans_in_copy(memo)
    rebind_reads(memo)
    for done in filter(None, settle):
        done()
    if own and not SHADOW[0]:
        from palladion.animation.captured import rebind_functions

        rebind_functions(memo, values)
    for v in () if SHADOW[0] else memo.values():
        if isinstance(v, Node):
            forget_plays(v)
    if not SHADOW[0]:
        from .world import copied

        copied(handle, memo)
    return result


def _passed() -> set:
    """The ids of the reads in what the author passed to the call that led here: the arguments of the
    outermost of the package's own calls, a method of the axes or a constructor as much as the read."""
    from palladion import expr as X
    from palladion.expr.containers import expressions

    call, above = None, sys._getframe(1)
    while above is not None and _internal(above.f_code.co_filename):
        call, above = above, above.f_back
    code = call.f_code
    count = code.co_argcount + code.co_kwonlyargcount + sum(bool(code.co_flags & bit) for bit in (0x04, 0x08))
    values = [call.f_locals.get(name) for name in code.co_varnames[:count]]
    return {id(x) for e in expressions(values, []) for x in X.leaves(e) if x.op == X.Op.Read}


def _at_line(state, value):
    """After a play a plain read describes the object as the plays left it, in
    numbers and not aliases to the trackers that supplied them. Where the
    author passes it a value that changes, the answer changes too, and then
    what the object itself follows (its trackers, its formula, its range) is
    read live as well: `ax.i2gp(x.value, curve)` stays on a curve that bends.
    Only where the object stands is the one the plays left; what also moves
    with the object is read of `.live`. The drawing itself (including an
    independent copy) keeps its authored relationships. Unproved bindings
    retain their I1 guards."""
    from palladion import expr as X
    from palladion.expr.containers import expressions, mapped

    from .values import fold, pack

    roots = expressions(value, [])
    held = state.resolve_controls(roots)
    numbers = {id(e): fold(new) for e, new in zip(roots, held, strict=True)}
    if any(isinstance(v, X.Expr) for v in numbers.values()):
        return value  # no hybrid of a literal prefix and a live dependency
    if _passed().intersection(id(x) for e in roots for x in X.leaves(e)):
        return value

    def concrete(v):
        # Repack numeric arrays inside composite getters too: they must
        # support the same NumPy operations as a top-level point.
        if type(v) in (tuple, list):
            return type(v)(concrete(x) for x in v)
        if type(v) is dict:
            return {key: concrete(x) for key, x in v.items()}
        out = mapped(v, numbers)
        return pack(out) if isinstance(out, np.ndarray) else out

    return concrete(value)


def for_decision(value):
    """A nested read consumed by Python before the enclosing getter can
    return. Prove just that choice; values returned in a composite stay
    symbolic until _at_line can prove the whole result."""
    state = HOOK[0]
    if state is None or not state.reading or _OFF or _IN_CALL or not _holds_expr(value):
        return value
    return _at_line(state, value)


def _recorded(name: str, fn, *, record: bool = True):
    @functools.wraps(fn)
    def read(self, *args, **kwargs):
        if HOOK[0] is None and "_guard_plain_read" not in self.__dict__:  # no play form: the read, noted
            out = fn(self, *args, **kwargs)
            if record:
                note(self, name, args, kwargs, out, 2)
            return out
        outermost = _ASKED[0] is None and HOOK[0] is not None and not _OFF
        if outermost:
            _ASKED[0] = self, name, sys._getframe(1)
        try:
            background = name.startswith("get_stroke_") and (args[0] if args else kwargs.get("background", False))
            there = _there(self, name.replace("get_", "get_background_") if background else name, 2)
            if there is not None:
                state = HOOK[0]
                if state.reading:
                    return fn(there, *args, **kwargs)
                state.reading = True  # resolve the complete result, apart from Python decisions
                try:
                    out = fn(there, *args, **kwargs)
                    return _at_line(state, out) if _holds_expr(out) else out
                finally:
                    state.reading = False
            out = fn(self, *args, **kwargs)
            if record:
                note(self, name, args, kwargs, out, 2)
            return out
        finally:
            if outermost:
                _ASKED[0] = None

    read.plain_read = True
    return read


def install(cls) -> None:
    """Records the reads `cls` itself defines (`Placement`, and each subclass overriding one),
    and has the play form's script state answer them and `SCRIPT_READS` (`_there`)."""
    from .constant_points import pin_reads

    for names, record in ((READS, True), (SCRIPT_READS, False)):
        for name in names:
            fn = cls.__dict__.get(name)
            if callable(fn) and not getattr(fn, "plain_read", False):
                setattr(cls, name, _recorded(name, fn, record=record))
    for names, record in ((PROPERTIES, True), (PROPERTY_READS, False)):
        for name in names:
            p = cls.__dict__.get(name)
            if isinstance(p, property) and p.fget is not None and not getattr(p.fget, "plain_read", False):
                setattr(cls, name, property(_recorded(name, p.fget, record=record), p.fset, p.fdel, p.__doc__))
    pin_reads(cls)


class Base:
    """`mob.base`: the handle's geometry as it is before the timeline, the plain read's
    answer, stated as meant: never named. Reads only."""

    __slots__ = ("_handle",)

    def __init__(self, handle):
        object.__setattr__(self, "_handle", handle)

    def __getattr__(self, name: str):
        h = object.__getattribute__(self, "_handle")
        if name in PROPERTIES:
            with Off():  # the base, never the play form's script state; not recorded
                return getattr(h, name)
        if name in READS:
            method = getattr(h, name)

            def read(*args, **kwargs):
                with Off():
                    return method(*args, **kwargs)

            return read
        raise AttributeError(f"`.base` reads where {h!r} is before the timeline: {', '.join(READS[:12])}, ... "
                             f"and {', '.join(PROPERTIES)}; {name} is not one of them (write `{name}` on the handle)")

    def __setattr__(self, name, value):
        raise AttributeError(f"`.base` only reads: set {name} on the handle itself")

    def __repr__(self) -> str:
        return f"{object.__getattribute__(self, '_handle')!r}.base"


# -- the check, once every clip is written ----------------------------------------------------
def _nodes(handle):
    """(node, properties) whose clips move what a read of `handle` answers."""
    out = {}
    node = getattr(handle, "node", None)
    n = node
    while n is not None:
        out.setdefault(id(n), (n, set()))[1].update(PLACING)
        n = n.parent
    for m in handle.get_family():
        mn = getattr(m, "node", None)
        if mn is not None:
            out.setdefault(id(mn), (mn, set()))[1].update(_SHAPING)
    return [(n, sorted(props)) for n, props in out.values()]


def _moves(compiler, node, prop: str, leaf, end) -> bool:
    """Whether the clip `leaf` wrote on `node.prop` ends other than where it starts, or not on numbers."""
    from palladion.timeline.compile import _numbers

    start = compiler.held(node, prop, at=leaf)
    if start is None or end is None:
        return True
    try:
        e = _numbers(end(start), getattr(type(node), prop).components)
    except (TypeError, ValueError, AttributeError, ArithmeticError):
        return True
    if e is None:
        return True
    return any(abs(a - b) > 1e-12 for a, b in zip(e, start, strict=True))


class _NotNumbers(Exception):
    pass


def _elements(v) -> list:
    from palladion.expr import Expr

    if isinstance(v, (Expr, int, float, np.floating, np.integer)):
        return [v]
    if isinstance(v, np.ndarray) and v.dtype != object:
        return list(v.ravel())
    try:
        return [x for e in v for x in _elements(e)]
    except TypeError:
        raise _NotNumbers from None


def _drawing(h) -> list:
    """Whose geometry the engine's box of `h`'s node is over: a layout container's is what its
    items draw, where a plain read of it (`get_center`) answers the room it was laid out in."""
    from palladion.layout.measure import flowing

    from .membership import held, is_item_group

    if not getattr(h, "LAYS_OUT", False):
        return [h]
    return [x for m in held(h) if flowing(m.node) or is_item_group(h) for x in _drawing(m)]


def _stays_in_its_room(item) -> bool:
    """Whether what `item`, a number in an item of a layout, draws is inside the room that goes with it
    (`layout.rooms.NumberRoom`) at every value it takes, so that the room alone says how far the two reach."""
    from palladion.layout.fitting import _box, _kept_room

    from .membership import owner_of

    room = next((r for r in getattr(owner_of(item), "rooms", ()) if r.number is item), None)
    if room is None:
        return False
    needed, kept = _kept_room(item), _box(room)
    return bool(np.all(needed[:2] >= kept[:2] - 1e-6) and np.all(needed[2:] <= kept[2:] + 1e-6))


def _box_groups(h, channel: str) -> list:
    """What placement reads reduce for handle `h` at its base, over its anchors ("anchor_box") or every point
    ("points_box")."""
    from .membership import steady

    groups = []
    with steady():
        for m in _drawing(h):
            try:
                groups += [g for g in m._placed_groups(channel == "anchor_box") if len(g[0])]
            except _NotNumbers:
                if not _stays_in_its_room(m):
                    raise
    if not groups:
        raise _NotNumbers
    return groups


def _box_component(h, channel: str, component: int, groups: list | None = None):
    """Component (0-2 min x, y, z; 3-5 max) of the box of `_box_groups` (`groups`, where the caller has them): what
    the engine's box read of its node, captured where a clip starts from the base, answers."""
    from palladion.mobject.placement import _end
    from palladion.mobject.values import lin_reduce

    if groups is None:
        groups = _box_groups(h, channel)
    d, low = component % 3, component < 3
    return lin_reduce([_end(a, off, d, low) for a, off in groups], low).value()


def _base_box(h, channel: str, component: int) -> float:
    v = _box_component(h, channel, component)
    if isinstance(v, (int, float, np.floating, np.integer)):
        return float(v)
    raise _NotNumbers


def _ends_at_one(x) -> bool:
    """Whether `x`'s rate function (none: the identity) reaches 1 at its end, so what it
    animates ends where the requested change puts it."""
    from palladion import expr as X

    rate = getattr(x, "rate_func", None)
    if rate is None:
        return True
    try:
        v = rate(1.0)
        v = X._evaluate(v) if isinstance(v, X.Expr) else float(v)
    except Exception:  # noqa: BLE001 - a rate not evaluated here: not proved
        return False
    return abs(v - 1.0) <= 1e-9


def _at_base(compiler, h, w, answer) -> np.ndarray | None:
    """A chain's view's answer in numbers, where it is proved (the module's docstring): the
    view answers in the boxes it captured at the chain's start, each taken here at its
    handle's base, which is what the engine reads there where every node whose box is taken
    (the read handle's and each operand's: its family and the nodes above it) holds its
    base when the chain starts, and the chain's rate, and each group's it plays in, reach 1
    at its end. Else None: it may move it."""
    from palladion import expr as X
    from palladion.timeline.compile import _numbers

    leaves = []  # the leaves the chain's clips are written over: what it is ordered by
    for node, props in _nodes(h):
        for prop in props:
            for leaf, by, _e, _b in compiler.written.get((id(node), prop), ()):
                if any(a is w for a in by):
                    if len(by) > 1:  # a clip another author writes too: its end is not this chain's view
                        return None
                    if all(leaf is not x for x in leaves):
                        leaves.append(leaf)
    if not leaves or not _ends_at_one(w) or not all(_ends_at_one(x) for x in leaves):
        return None
    if any(getattr(x, "lag_ratio", 0) for x in (w, *leaves)):  # staggered: a member's end is not proved
        return None

    def at_base(handle) -> bool:
        for node, props in _nodes(handle):
            for prop in props:
                if not compiler.written.get((id(node), prop)) and not node.clips(prop):
                    continue  # nothing animates it: it holds its base
                base = _numbers(node.base(prop), getattr(type(node), prop).components)
                if base is None:
                    return False
                for leaf in leaves:
                    start = compiler.held(node, prop, at=leaf)
                    if start is None or any(abs(a - b) > 1e-12 for a, b in zip(start, base, strict=True)):
                        return False
        return True

    handles = {id(v._real.node): v._real for v in w._views.views.values() if getattr(v._real, "node", None) is not None}
    proved: dict = {}

    class Base(X._Eval):
        def value(self, e, frame):
            if e.op != X.Op.Read:
                return super().value(e, frame)
            t = e.owner
            h = handles.get(id(t.node))
            if not t.captured or t.frame is not None or t.channel not in ("anchor_box", "points_box") or h is None:
                raise _NotNumbers
            if id(h) not in proved:
                proved[id(h)] = at_base(h)
            if not proved[id(h)]:
                raise _NotNumbers
            v = self.memo.get(id(e))
            if v is None:
                v = self.memo[id(e)] = np.float64(_base_box(h, t.channel, t.component))
            return v

    ev = Base()
    try:
        with np.errstate(all="ignore"):
            return np.array([float(ev.value(x, None)) if isinstance(x, X.Expr) else float(x)
                             for x in _elements(answer)])
    except (_NotNumbers, TypeError, ValueError, KeyError, AttributeError):
        return None


def _within(compiler, h, w) -> bool:
    """Whether `w`'s clips, of which it is the sole author, are each a numeric translation
    from the base whose end moves what a read of `h` answers by at most `TOLERANCE` (its
    length, through the largest scale of the nodes above it at their base): a move proved
    within 1 px, never named."""
    from palladion.timeline.compile import _numbers

    found = False
    for node, props in _nodes(h):
        for prop in props:
            for leaf, by, end, _b in compiler.written.get((id(node), prop), ()):
                if not any(a is w for a in by):
                    continue
                if len(by) > 1 or prop != "translation" or end is None:
                    return False
                start = compiler.held(node, prop, at=leaf)
                base = _numbers(node.base(prop), 3)
                if start is None or base is None or any(abs(a - b) > 1e-12 for a, b in zip(start, base, strict=True)):
                    return False
                try:
                    e = _numbers(end(start), 3)
                except (TypeError, ValueError, AttributeError, ArithmeticError):
                    return False
                if e is None:
                    return False
                factor, n = 1.0, node.parent
                while n is not None:
                    sc, lean = _numbers(n.base("scale"), 3), _numbers(n.base("skew"), 3)
                    if sc is None or lean is None:
                        return False
                    factor *= max(abs(c) for c in sc) * (1.0 + sum(abs(c) for c in lean))
                    n = n.parent
                if float(np.linalg.norm(np.subtract(e, start))) * factor > TOLERANCE:
                    return False
                found = True
    return found


def _made_before(w, read: Read) -> bool:
    made = getattr(w, "_made_seq", None)
    if made is not None:
        return made < read.seq
    site = getattr(w, "site", None)
    if not site or site[0] != read.site[0]:
        return True  # made in another file (or where no line is known): taken as made before
    return site[1] < read.site[1]


def _name(w) -> str:
    from .animate import AnimationBuilder

    what = "the `.animate` chain" if isinstance(w, AnimationBuilder) else type(w).__name__
    key = f" {w.key!r}" if getattr(w, "key", None) is not None else ""
    site = getattr(w, "site", None)
    where = f" at {_where(site)}" if site and site[1] > 0 else ""
    return what + key + where


def _where(site) -> str:
    return f"{site[0].rsplit('/', 1)[-1]}:{site[1]}"


def _fmt(v) -> str:
    v = np.asarray(v, dtype=float).ravel()
    return "(" + ", ".join(f"{x:.3g}" for x in v) + ")" if v.size != 1 else f"{v[0]:.3g}"


def _arg(a) -> str:
    """An argument as the message writes it: an array as its numbers (any shape the read
    takes, `[[1, 0, 0]]` as `(1, 0, 0)`), anything else as written."""
    if isinstance(a, np.ndarray):
        try:
            return _fmt(a)
        except (TypeError, ValueError):
            pass
    return repr(a)


def _call(read: Read) -> str:
    parts = [_arg(a) for a in read.args]
    parts += [f"{k}={_arg(v)}" for k, v in read.kwargs.items()]
    return f"{read.name}({', '.join(parts)})" if read.name not in PROPERTIES else read.name


def check(compiler) -> None:
    """Names, at its line, each recorded read of a handle the scene reaches that an
    animation made before it moves (the module's docstring)."""
    from .animate import AnimationBuilder

    if getattr(compiler.s, "_plays", None):
        return  # the play form: a read after a play answered the state the plays leave
    named = set()
    for h in compiler._declaring_handles():
        entry = _READS.get(id(h))
        if entry is None or entry[0]() is not h:
            continue
        # id(author) -> author: every item that authored a clip moving what a read of h answers.
        # The clip's leaf is what it is written over (a group, a folded clip's holder); its
        # authors are the animations the script made, which order against the read.
        writers, moving = {}, set()
        for node, props in _nodes(h):
            for prop in props:
                for leaf, by, end, _begin in compiler.written.get((id(node), prop), ()):
                    if id(leaf) in moving and all(id(a) in writers for a in by):
                        continue
                    if _moves(compiler, node, prop, leaf, end):
                        moving.add(id(leaf))
                        for a in by or (leaf,):
                            writers.setdefault(id(a), a)
        if not writers:
            continue
        for read in entry[1]:
            key = (read.site, id(h), read.name)
            if key in named:
                continue
            made = [w for w in writers.values() if _made_before(w, read)]
            if not made:
                continue
            moved, may = None, None
            for w in made:
                if _within(compiler, h, w):
                    continue
                view = w._views.views.get(id(h)) if isinstance(w, AnimationBuilder) else None
                if view is None:
                    may = may or w
                    continue
                try:
                    with Off():
                        there = _at_base(compiler, h, w, getattr(view, read.name)(*read.args, **read.kwargs)
                                         if read.name not in PROPERTIES else getattr(view, read.name))
                except Exception:  # noqa: BLE001 - a view that cannot answer: the chain may move it
                    there = None
                if there is None or there.shape != read.value.shape:
                    may = may or w
                elif np.max(np.abs(there - read.value)) > TOLERANCE:
                    moved = moved or (w, there)
            if moved is None and may is None:
                continue
            named.add(key)
            call = _call(read)
            if moved is not None:
                w, there = moved
                how = f"{_name(w)} moves it to {_fmt(there)}"
            else:
                how = f"{_name(may)} may move it"
            message = (f"{h!r}.{call} reads {_fmt(read.value)}, where {h!r} is before the timeline; {how}, and "
                       f"Manim reads it where it stands after that play when the read comes after it. Write "
                       f"{h!r}.live.{call} for where it is as the timeline plays, or {h!r}.base.{call} for where "
                       "it is before the timeline")
            warnings.warn_explicit(PlainReadWarning(CODE, message), PlainReadWarning, read.site[0], read.site[1])
