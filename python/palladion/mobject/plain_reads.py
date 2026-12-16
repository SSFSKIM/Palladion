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
call. What names it (`check`, once the compile has written every clip): a writer of
the geometry of the handle's node or of a node above it (translation, rotation, angle,
scale), or of any node of its family (those and its points), made before the read (by
the making order items and reads share, an item's taken when its construction ends;
an item with none by its line in the read's file, and one written in another file is
taken as made before), whose clip ends other
than where it starts or not on a number. An `.animate` chain that has a view of the
handle answers the read itself, as its chain leaves it: named where that differs from
the base by more than `TOLERANCE`. Any other writer may move it, and is named as such.
A chain never played writes no clip, and names nothing.

The check names a read and does not refuse: a read beside the animation in one play
reads the base in Manim too, and no rule here tells that one from a read after it.
"""

from __future__ import annotations

import functools
import itertools
import sys
import warnings
import weakref

import numpy as np

from palladion.expr import _internal

from . import stepping as _stepping

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

CODE = "PLAIN_READ_IS_BASE"
# Root I1's tolerance: 1 px at 1080p, at 135 px per unit (a frame 8 units high).
TOLERANCE = 1 / 135
# One count orders reads and `.animate` chains by when the script made them.
SEQ = itertools.count()
# The methods and properties that read a handle's geometry, as `Placement` names them
# (a subclass's override of one is recorded too, `install`).
READS = ("get_critical_point", "get_edge_center", "get_corner", "get_center", "get_bounding_box",
         "get_center_of_mass", "get_boundary_point", "get_midpoint", "get_top", "get_bottom", "get_right",
         "get_left", "get_zenith", "get_nadir", "length_over_dim", "get_width", "get_height", "get_depth",
         "get_coord", "get_x", "get_y", "get_z", "get_start", "get_end", "get_start_and_end")
PROPERTIES = ("width", "height", "depth")
# The play form's script state (`timeline/script_state.py`) answers these too, after a play, as
# it answers the geometry reads above: a colour read, a point the shape gives, and a copy (a
# copy is of the object as it stands at the line). Not recorded for the warning, which names
# geometry reads alone.
SCRIPT_READS = ("get_color", "get_colors", "get_fill_color", "get_fill_colors", "get_fill_opacity",
                "get_fill_opacities", "get_stroke_color", "get_stroke_colors", "get_stroke_width",
                "get_stroke_opacity", "get_stroke_opacities", "get_opacity", "get_sheen_direction",
                "get_sheen_factor", "get_style", "get_all_points", "get_anchors", "get_start_anchors",
                "get_end_anchors", "get_vertices", "get_arc_length", "point_from_proportion", "get_angle",
                "get_length", "get_vector", "get_unit_vector", "get_slope", "get_projection", "get_arc_center",
                "get_first_handle", "get_last_handle", "get_num_points", "c2p", "coords_to_point", "p2c",
                "point_to_coords", "n2p", "number_to_point", "p2n", "point_to_number", "i2gp",
                "input_to_graph_point", "get_origin", "copy")
PROPERTY_READS = ("color", "fill_color", "stroke_color")
# The play form's script state while a play-form scene answers reads (`script_state.ScriptState`),
# else None: set by the scene at its first play.
HOOK: list = [None]
_PLACING = ("translation", "rotation", "angle", "scale")  # a node above the handle moves it by these
_SHAPING = _PLACING + ("geometry",)  # a node of its family by these and its points

_READS: dict[int, tuple] = {}  # id(handle) -> (weakref to it, [Read])
_OFF = 0  # compiles running (`Compiler.compile`): their reads are the engine's, not the author's


class PlainReadWarning(UserWarning):
    """A plain read named at its line (`PLAIN_READ_IS_BASE`): `code`, and the message."""

    def __init__(self, code: str, message: str):
        self.code, self.text = code, message
        super().__init__(f"{code}: {message}")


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


def _holds_expr(value) -> bool:
    """Whether `value` holds an expression that varies (a constant one is its number)."""
    from palladion.expr import Expr

    def varies(v) -> bool:
        return isinstance(v, Expr) and bool(v.has_time or v.has_runtime_input or v.has_param or v.has_loop)

    if isinstance(value, Expr):
        return varies(value)
    if isinstance(value, (tuple, list)):
        return any(_holds_expr(v) for v in value)
    if isinstance(value, np.ndarray) and value.dtype == object:
        return any(varies(v) for v in value.ravel())
    return False


def _number(value, *, view: bool = False) -> np.ndarray | None:
    """The read's value as floats, or None where it is not numbers: an author's read of an
    expression that varies, which converting would refuse as a concrete read. A chain's
    view (`view`) answers in reads of the state it captured, which convert to where the
    chain leaves the object."""
    if not view and _holds_expr(value):
        return None
    try:
        if isinstance(value, tuple):
            value = [np.asarray(v, dtype=float) for v in value]
            return np.concatenate([v.ravel() for v in value])
        return np.asarray(value, dtype=float).ravel()
    except (TypeError, ValueError):
        return None


def note(handle, name: str, args: tuple, kwargs: dict, value, depth: int) -> None:
    """Records a read of `handle` made by the author's code: the frame `depth` above this
    call is the caller of the method that read (see the module's docstring). Nothing in the
    play form, where a read after a play answers the state the plays leave."""
    if _OFF or _IN_CALL or HOOK[0] is not None or "_real" in handle.__dict__:
        return
    caller = sys._getframe(depth)
    if _internal(caller.f_code.co_filename):
        return
    number = _number(value)
    if number is None:
        return
    entry = _READS.get(id(handle))
    if entry is None or entry[0]() is not handle:
        entry = _READS[id(handle)] = (weakref.ref(handle), [])
    entry[1].append(Read(next(SEQ), (caller.f_code.co_filename, caller.f_lineno), name, args, kwargs, number))


def _there(handle, name: str, depth: int):
    """In the play form, the handle a read of `handle` answers from at the script's line (its
    script state's shadow, `script_state.ScriptState.answer`), else None: outside a compile,
    the hand-over, a stepped bake's call and a view. The frame `depth` above this call is the
    read's caller: a read the package makes for the author's call (`SurroundingRectangle(a)`,
    `next_to(a)`) answers the state too, as Manim's reads where `a` stands; one inside an
    edit of the handle's own members (a number's `set_value` placing its new parts) reads
    the handle itself (`answer`'s `inside_edit`)."""
    state = HOOK[0]
    if state is None or _OFF or _IN_CALL or "_real" in handle.__dict__:
        return None
    return state.answer(handle, name, inside_edit=_internal(sys._getframe(depth).f_code.co_filename))


def _recorded(name: str, fn, *, record: bool = True):
    @functools.wraps(fn)
    def read(self, *args, **kwargs):
        there = _there(self, name, 2)
        if there is not None:
            return fn(there, *args, **kwargs)
        out = fn(self, *args, **kwargs)
        if record:
            note(self, name, args, kwargs, out, 2)
        return out

    read.plain_read = True
    return read


def install(cls) -> None:
    """Records the reads `cls` itself defines (`Placement`, and each subclass overriding one),
    and has the play form's script state answer them and `SCRIPT_READS` (`_there`)."""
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
        out.setdefault(id(n), (n, set()))[1].update(_PLACING)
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


def _fmt(v: np.ndarray) -> str:
    return "(" + ", ".join(f"{x:.3g}" for x in v) + ")" if v.size > 1 else f"{v[0]:.3g}"


def _call(read: Read) -> str:
    parts = [repr(a) if not isinstance(a, np.ndarray) else _fmt(np.asarray(a, dtype=float)) for a in read.args]
    parts += [f"{k}={v!r}" for k, v in read.kwargs.items()]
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
        writers = {}  # id(leaf) -> leaf, every writer whose clip moves what a read of h answers
        for node, props in _nodes(h):
            for prop in props:
                for leaf, _by, end, _begin in compiler.written.get((id(node), prop), ()):
                    if id(leaf) not in writers and _moves(compiler, node, prop, leaf, end):
                        writers[id(leaf)] = leaf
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
                view = w._views.views.get(id(h)) if isinstance(w, AnimationBuilder) else None
                if view is None:
                    may = may or w
                    continue
                try:
                    with Off():
                        there = _number(getattr(view, read.name)(*read.args, **read.kwargs)
                                        if read.name not in PROPERTIES else getattr(view, read.name), view=True)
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
