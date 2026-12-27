"""The timeline's compile (C3 AD5, AD7; owner V3): the timeline tree to the core's
intervals, constraints, clips, presence steps and paint order, at the hand-over.

It runs inside the core's transaction (`Scene.compiling(also=...)`), writes the wire,
and rolls everything back, so the scene is left as it was and can be emitted again.
The solve is the build's. The compile consults the same solver on its timing table once
the intervals and pins are written (`solve.solved_frames`, the solve page's B1 and B3),
where the scene-list model has a `Parallel` to order, and at its end asserts that the later
requirements moved no interval it read.

**Intervals.** A leaf is a beat of its length; `Sequential` and `Parallel` are the
core's groups. Native lagged groups give disjoint changes and simultaneous instant
edits separate intervals (`AnimationGroup._native_intervals`). A shared-clock group
is one leaf with a separate branch for each `Succession`, placed at its offset rounded
to a frame. A `Succession` is a `Sequential` of its members. An item
that stands for what it holds (`Item._stands_for`) is compiled as its stand-in (`played`).

**Anchors.** `.at(point)` is a constraint from the anchor to the item's start,
`.until(point)` one to its end. In a `Sequential` (and in a `Parallel`, and at the
root) a pinned item is preceded by an implicit hold. The hold is a *group's* hold,
which the solve shortens first, so elastic content before it stretches, when the pin
cannot move: its anchor is a time or a cue of a narration placed so, or an item's point
fixed by such pins and fixed lengths, and nothing before the hold in its chain is
placed by an anchor that can move. Otherwise it is a free wait, so the hold pulls on
no anchor (the solve trades holds against lengths, and a hold an anchor could shorten
would move it). Whatever fills the time before a pin, no group is held for it: an unpinned
item starts as soon as what precedes it ends (`group_ends.py`). In a `Sequential` a pin then
follows the item it names and never changes that item. In a `Parallel` it can: a pinned sibling that ends later than the group's
named child (the child with the latest preferred end) holds the group's end, and an
elastic named child stretches to it (C1 FD6's fill rule): the pin lengthens that child,
even a pin to the child's own start.

**Presence and paint order** are `presence.py`'s.
"""

from __future__ import annotations

import contextlib
import itertools
import sys
from dataclasses import dataclass, replace
from enum import Enum, auto
from fractions import Fraction
from functools import cached_property, cmp_to_key, partial

from palladion import expr as X
from palladion.claims import nodes_of
from palladion.core import FROM_CURRENT, Node, Shader
from palladion.core.nodes import ExprPath, FromCurrent, Path, Prop, deferring, outline_exprs
from palladion.core.properties import LINEAR, PLACING, linear_part, unit_quaternion
from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp, NodeKind

from .animation import _STAND_INS, TRANSFORM, Animation, Change, Hold, Item, Parallel, Sequential, TimePoint, _lasts, played
from .composition import AnimationGroup, Succession, _finish_of, _has_sequence, _reads_live, _written
from .fixed_points import FixedPoints
from . import whole
from .replacements import _ACTIVE as _REPLACEMENTS
from .replacements import Replacements
from . import group_ends
from . import late_cues
from . import mapped
from . import owners
from . import solve, stale
from . import footage, moments, moves, stepped, takeover, trails
from .presence import PresenceMixin, _at_line, _Event, _name
from .presence import _site as _item_site
from .stands import Stands, _about_out
from palladion.expr import Expr
from palladion.mobject import own_time, spin

INT64_MAX = T.INT64_MAX


class SuccessionClockRefused(DiagnosticError, TypeError):
    """A member that is not a value of its progress in a Succession whose clock maps its
    members' time (MANIM_FORM_UNSUPPORTED), at the group's line."""


class FollowingFunctionRefused(DiagnosticError, NotImplementedError):
    """A plot or a surface drawn from a function that reads what changes while an animation
    of it plays (MANIM_FORM_UNSUPPORTED), at the animation's line: Manim keeps it as it
    stands when the play starts (`Compiler._refuse_following_functions`)."""


class _Rollback(BaseException):
    """Raised inside `compiling()` once the wire is written, so the transaction puts the
    scene back as it was."""

    def __init__(self, wire: bytes):
        super().__init__()
        self.wire = wire


@dataclass(frozen=True, eq=False)
class Clock:
    """What an animation's own clips (`Animation._write_clips`) run on (C3 AD5,
    `Compiler.clock`): `interval`, whose linear progress p runs from 0 to 1, and the
    animation's window there, `start` to `end`, exact fractions of that progress. An
    animation on a clock of its own has the window (0, 1). `frames` is the whole number
    of frames the interval spans at the scene's rate, None where its authored length is not
    whole frames (the core then places the beat on the nearer frame at build) or is solved
    at build; a lagged group's clock counts as whole only where the group's length is
    fixed and whole frames. A lagged group's member runs on
    the group's clock, as `AnimationGroup.begin` begins every member at the group's start:
    what it captures is captured there, and its progress is Manim's member alpha.
    `Compiler.warp` and `Compiler.tween` take one as `during`."""

    interval: T.Interval
    start: Fraction = Fraction(0)
    end: Fraction = Fraction(1)
    frames: int | None = None  # the whole frames the authored length spans at the scene's rate; None where it is not whole

    def progress(self, p):
        """The animation's linear progress at the clock's progress `p` (an expression or a
        number): Manim's `clip((p - start) / (end - start), 0, 1)`; a window of no length
        is 0 before its start and 1 from it, as Manim's group finishes a member of no run
        time once begun."""
        if (self.start, self.end) == (0, 1):
            return p
        from palladion import expr as X

        s, e = float(self.start), float(self.end)
        if isinstance(p, X.Expr):
            if e == s:
                return X.where(p >= s, 1.0, 0.0)
            return X.minimum(X.maximum((p - s) / (e - s), 0.0), 1.0)
        if e == s:
            return 1.0 if p >= s else 0.0
        return min(max((p - s) / (e - s), 0.0), 1.0)


@dataclass
class _Place:
    """Where an item sits in the tree: its parent group and its index there."""

    parent: Item | None
    index: int


def wire(scene, *, for_build: bool = False, at=None, last: bool = False) -> bytes:
    """The scene's wire: the timeline compiled into its core scene, emitted, and rolled back.
    `for_build`: the compile refuses where its order needs a solver and none answers
    (`Compiler.order_route` would be "windows").
    `at`: seconds (a `Fraction`), for the wire of the frame on screen then and no other
    (`oneframe.py`). `last`: nothing uses the scene after it (`Scene.compiling`)."""
    token = _STAND_INS.set({})  # one stand-in per wrapper for the whole compile (`played`)
    view = scene.__dict__.get("_view")  # the camera's view group, before any hook may make it (`view.py`)
    replaced = None
    try:
        whole.place(scene)
        compiler = Compiler(scene, for_build=for_build)
        if at is not None:
            from .oneframe import OneFrame

            compiler.only = OneFrame(compiler, at)
        replaced = _REPLACEMENTS.set(compiler.replacements)  # presence's one answer per item (`replacements`)
        core = scene.core
        made = scene.__dict__.get("_view")  # as the indexing left it: a hook may have made or set it
        also = () if last else compiler.outside() + ([made] if made is not None else [])
        with core.compiling(also=also, last=last), \
                contextlib.nullcontext() if at is None else deferring():
            from palladion import light, maps
            from palladion.mobject import cuts
            from palladion.timeline import view as view_of_scene
            from palladion.paint import edge, grain
            from palladion.mobject.effects import gather, settle_shadows
            from palladion.rig import joined, sheet
            from palladion.theme import tokens

            light.place(core, compiler)
            tokens.place(scene)
            edge.place(core, compiler)
            view_of_scene.prepare(scene, compiler)
            compiler.compile()

            settle_shadows(core, compiler.shapes.in_place() if "shapes" in compiler.__dict__ else ())
            edge.settle(core)
            grain.settle(core)
            nets: dict = {}  # under what figures bend, for what is painted on it
            sheet.settle(core, nets)
            light.settle(core, nets)  # it takes the place of what the others settle
            light.lamp.settle(core, compiler)
            view_of_scene.emit(scene, compiler)
            if (held := sys.modules.get("palladion.figures.holding")) is not None and held._FIGURES:
                from palladion.figures import glints

                glints.settle(core)  # by the camera and the lamps as they are now
            if "shapes" in compiler.__dict__:
                compiler.shapes.bind_boxes()
            if compiler.traces():  # after the camera and the shapes have settled every read's node and frame
                trails.bind_boxes(core.root)
            gather(core)
            whole.settle(scene)
            maps.settle(core)
            joined.settle(core)
            moments.settle(compiler)  # last: every clip, and the frames each plays over
            if at is None:
                cuts.check(compiler)
            tokens.settle(scene, compiler)
            core._claims = [(c, tuple((n, *of) for x, *of in about for n in nodes_of(x))) for c, about in scene._claims]
            out = core.to_wire()
            compiler.check_solve(out)  # after presence and every other writer (the solve page's B3)
            compiler.__dict__["_compiled"] = True  # the table is rolled back from here: no solve to read
            raise _Rollback(out)
    except _Rollback as done:
        return done.wire
    finally:
        if replaced is not None:
            for it in compiler.items:
                vars(it).pop("_compiler", None)
            if "lens" in compiler.__dict__:
                compiler.lens.close()
            if "shapes" in compiler.__dict__:
                compiler.shapes.close()
            _REPLACEMENTS.reset(replaced)
        whole.done(scene)
        scene.__dict__.pop("_frame_stated", None)
        scene._view = view  # a group made during the compile, its indexing included, goes with it
        _STAND_INS.reset(token)


def _placed_at(parent, index: int, item):
    """Where `item` was placed as item `index` of `parent`: the line of the group that holds it,
    or of the `.add()` that added it; the item's own for the root."""
    if parent is None:
        return item.site
    site_of = getattr(parent, "_site_of", None)
    return site_of(index) if site_of is not None else parent.site


def _current(cur):
    """`begin(current)` of a clip that starts from the property's current value."""
    return cur


class _Write(Enum):
    MAP = auto()       # hold the map, not a sample of its input
    SKIP = auto()      # binding alone
    PERSIST = auto()   # retain the result after the clip
    OVERRIDE = auto()  # take over until release
    OFFSET = auto()    # add the local displacement to the binding until release
    SET = auto()       # the binding from here on (`mapped.Bindings`)
    KEEP = auto()      # persist, in the binding: a line gives the property another one later


class Compiler(PresenceMixin):
    def __init__(self, scene, *, for_build: bool = False):
        self.s, self.core = scene, scene.core
        self.for_build = for_build
        self.root_item = scene.timeline
        if self.root_item is not None and not isinstance(self.root_item, Item):
            raise TypeError(f"scene.timeline is a Sequential, Parallel or animation, not "
                            f"{type(self.root_item).__name__}: wrap it in one")
        self.places: dict[int, _Place] = {}
        self.items: list[Item] = []
        self.stood: dict[int, Item] = {}  # a wrapper's id -> the stand-in played in its place (`played`)
        if self.root_item is not None:
            self._index(self.root_item, None, 0)
        # Each item's replacements, resolved once for the compile and judged as the SDK's own
        # or not (`replacements`): presence and the proof of the live reads of points read it.
        self.replacements = Replacements(core=self.core)
        self.replacements.admit([*self.items, *self.__dict__.get("_wrappers", ())])
        self.intervals: dict[int, T.Interval] = {}
        self.cues: dict[tuple, T.Cue] = {}
        self.pinned: list[late_cues.Pin] = []
        self.slips: dict[int, int] = {}  # id(item) -> how many Flicks after its `.at` it starts
        self.brief: set[int] = set()  # intervals of a fixed length that rounds to no frames
        self.instant_ivs: dict[int, object] = {}  # intervals of length 0: their start is their end
        self.fixed_flicks: dict[int, int] = {}  # interval id -> its fixed length in flicks (`beat`)
        self.predicates: dict[int, Node] = {}  # node id -> the tracker of its authored visibility predicate
        self.leaf_writers: dict[tuple, list] = {}  # (node id, property) -> the leaves whose clips write it
        self.absolute_writers: dict[tuple, list] = {}  # (node id, property) -> the leaves of its absolute clips
        self.authors: dict[tuple, list] = {}  # (node id, property) -> the animations that write it (`writers`)
        self.maps = mapped.Maps()
        self.moves = moves.Moves()
        self.properties = takeover.Properties()
        self.bindings = mapped.Bindings(self)
        self.only = None  # the one frame this compile writes (`oneframe.OneFrame`); None: the scene
        self._linear_changes: dict[tuple, set] = {}  # (writer id, node id) -> channels sharing a pivot
        self.written: dict[tuple, list] = {}  # (node id, property) -> (leaf, authors, end, begin) per clip
        self.bound: dict[tuple, int] = {}  # (node id, property) -> how many of `written` are edits of a binding, no clip
        self.freezes: list = []  # (item, node, property, interval): a followed property its animation holds
        self.order = 0  # the timeline's order of events, for paint slots
        self.current: Item | None = None

    @cached_property
    def lens(self):
        from .lens import Lens

        return Lens(self)

    @cached_property
    def _reshapes(self) -> bool:
        """Whether an animation changes a shape."""
        return any(getattr(item, "_changes_shape", False) for item in self.items)

    @cached_property
    def shapes(self):
        """The changes of shape on the timeline (`shapes.py`)."""
        from .shapes import Shapes

        return Shapes(self)

    @property
    def owners(self) -> owners.Owners:
        """Which owners have been edited by each item's start and what they
        hold then (`owners.py`). The compile makes it once the solve is read (`compile`, step
        4) for `owners.refuse` and the lens; asked of a compiler that has not
        compiled, it is made then, from the tree alone."""
        got = self.__dict__.get("_owners")
        if got is None:
            got = self.__dict__["_owners"] = owners.table(self)
        return got

    def _will_solve(self) -> bool:
        """Whether step 3 reads a solve: something only solved frames order (`_needs_solve`), and a
        solver to ask."""
        return _needs_solve(self.root_item) and solve.tool() is not None

    def _solve_now(self) -> None:
        """Step 3 of the compile: the solve of the timing table. What is held to a share of how long something lasts goes, once
        that is solved, by the frames it takes then, till a solve leaves those as they were."""
        shared = [p for p in self.pinned if getattr(p.point, "_shares", ())]
        written = len(self.core.constraints())
        waits = self._solve_table(bool(shared))
        for _ in range(8 if shared else 0):  # two are enough, but where what lasts so long is itself held to the share
            self.__dict__["_shared"] = self.model_frames() or {}
            at = {id(p): int(self.point(p.point)[1]) for p in shared}
            if all(p.offset == at[id(p)] and p.constraint.lo == p.constraint.hi for p in shared):
                break
            self.core.release(written)  # what the solve that was had added
            self.slips.clear()
            for p in self.pinned:
                p.offset = at.get(id(p), p.offset)
                p.constraint.lo = p.constraint.hi = T.Flicks(p.offset)
            waits = self._solve_table(True)
        if waits:
            late_cues.warn(self, self._solved)

    def _solve_table(self, ordering: bool) -> bool:
        """The solve of the timing table as it stands. Where no order depends on it, ask only to check what is held to a
        moment and the groups' ends, and leave the on-time compile alone. Whether something waits past its moment."""
        ordering = ordering or _needs_solve(self.root_item)
        if not ordering and not self.pinned and not group_ends.could_hold(self):
            return False
        warn = False
        try:
            if not ordering:
                got = self._ask_solver(self.core.timing_wire)
                if got is not None:
                    group_ends.settle(self, got)
                elif self.for_build:
                    raise solve.NoSolverAnswered(solve.why_missing())
                return False
            self.__dict__["_asked_solve"] = True
            got = self._read_solve(self.core.timing_wire)
        except solve.SolveRefused as error:
            if not ordering and not self.pinned:  # asked for the groups' ends alone: the build says it
                self.__dict__.pop("_solve_refused", None)
                return False
            if not self.pinned or error.code not in ("TIMING_CONFLICT", "GRID_INFEASIBLE"):
                raise
            late_cues.recover(self, error)
            self.__dict__.pop("_solve_refused", None)
            got = self._read_solve(self.core.timing_wire)
            warn = True
        if got is not None:
            settled = group_ends.settle(self, got)
            if settled is not got:
                got = self._read_solve(self.core.timing_wire)
            self.__dict__["_model_solved"] = {k: got.intervals[i] for k, i in self._interval_indices().items()}
        elif self.for_build:
            raise solve.NoSolverAnswered(solve.why_missing())
        return warn and got is not None

    @property
    def order_route(self) -> str:
        """How the scene-list model orders this compile's `Parallel`s: "solved" (the solver
        answered at step 3), "windows" (an order needed the solve and no solver was found,
        so the model answered from the tree's proved windows, as before the solve was
        asked), "refused" (the solver answered with a refusal, `solve.SolveRefused`, which
        the compile raises), or "none" (no `Parallel` asked an order, or the compile has not
        reached step 3)."""
        if "_solve_refused" in self.__dict__:  # any read of the solve, step 3's, a later one or the end check's
            return "refused"
        if self.model_frames() is not None:
            return "solved"
        return "windows" if self.__dict__.get("_asked_solve") else "none"

    def _interval_indices(self) -> dict:
        """`id(item) -> its interval's index in the core's table`, for every item with one."""
        index = {id(iv): i for i, iv in enumerate(self.core.intervals())}
        return {k: index[id(iv)] for k, iv in self.intervals.items() if id(iv) in index}

    def _ask_solver(self, wire):
        """The solver's answer for `wire` (bytes, or a callable that writes them, so nothing is
        written where no solver is found), classified as every read of the solve classifies
        it: None where no solver is found; `solve.NoSolverAnswered` in a build where the
        solver cannot read the wire (`solve.unreadable`); any other refusal `SolveRefused`,
        with `order_route` "refused". Stores nothing else."""
        if solve.tool() is None:
            return None
        try:
            return self.table_frames() if wire == self.core.timing_wire else solve.solved_frames(wire)
        except solve.SolverMissing:
            return None
        except solve.SolveRefused as e:
            if self.for_build and solve.unreadable(e):  # a solver that cannot read the wire answers nothing
                self.__dict__["_asked_solve"] = True
                raise solve.NoSolverAnswered(solve.why_missing(refused=e.code)) from e
            self.__dict__["_solve_refused"] = e.code
            raise

    def table_frames(self) -> solve.SolvedFrames:
        """The solve of the core's timing table as it stands (`solve.solved_frames`), asked again only where the
        table has changed since: what a wire of it is written from (`_Emitter.timing`), but for its names and lines,
        which only a refusal reads, and a refusal is not kept."""
        stands, kept = self.core.timing_state(), self.__dict__.get("_table_solved")
        if kept is None or kept[0] != stands:
            kept = self.__dict__["_table_solved"] = stands, solve.solved_frames(self.core.timing_wire())
        return kept[1]

    def known_frames(self) -> tuple | None:
        """The last `table_frames` as `core.reach.interval_frames` takes it, where the table is that one with
        intervals and constraints appended; else None."""
        if (kept := self.__dict__.get("_table_solved")) is None:
            return None
        (*was, ivs, cons), (*now, ivs_now, cons_now) = kept[0], self.core.timing_state()
        if was != now or ivs != ivs_now[:len(ivs)] or cons != cons_now[:len(cons)]:
            return None
        return {v[0]: x for v, x in zip(ivs, kept[1].intervals, strict=True)}, kept[1].frames, len(cons)

    def _read_solve(self, wire):
        """The solve of `wire` (the core's table as it stands; a callable that writes it, so
        nothing is written where no solver is found), kept for every later read and for the
        check at the end (`check_solve`); None where no solver is found."""
        got = self._ask_solver(wire)
        if got is None:
            self.__dict__["_solver_missing"] = True
            return None
        ivs = self.core.intervals()
        n = len(ivs)
        if len(got.intervals) != n:
            raise RuntimeError(f"internal: the solve gave {len(got.intervals)} intervals for a table of {n}")
        self.__dict__["_solved"] = got
        self.__dict__["_solved_ivs"] = list(ivs)  # what was read, by index (the transaction rolls the
        # core's table back)
        self.__dict__["_solved_index"] = {id(iv): i for i, iv in enumerate(ivs)}
        return got

    def model_frames(self) -> dict | None:
        """The solved frames the scene-list model orders by: `id(item) -> (start, end)` of
        every item with an interval, from the compile's step-3 solve; None where none was
        read (no `Parallel` to order, no solver, or not compiling)."""
        return self.__dict__.get("_model_solved")

    def _frames(self, need: bool = True):
        """The solve read in this compile (`solve.SolvedFrames`), read now from the table as
        it stands where step 3 asked none (the end check covers it as well). Without a
        solver: `solve.SolverMissing` where `need`, else None."""
        got = self.__dict__.get("_solved")
        if got is None and not self.__dict__.get("_solver_missing"):
            if self.__dict__.get("_compiled"):
                raise RuntimeError("internal: the solve is read after the compile rolled its table back (ask "
                                   "solved_frame while compiling)")
            got = self._read_solve(self.core.timing_wire)
        if got is None:
            # a lazy read that finds no solver: the windows route (`order_route`), and a
            # build is refused as at step 3 (a backstop: `_needs_solve` should have asked)
            self.__dict__["_asked_solve"] = True
            if self.for_build:
                raise solve.NoSolverAnswered(solve.why_missing())
        if got is None and need:
            raise solve.SolverMissing("solved_frame reads the build's solve, and no pld-ir is found: build the "
                                      "release preset, or set PALLADION_PLD_IR")
        return got

    def _interval_frames(self, iv, got) -> tuple | None:
        """`iv`'s solved `(start, end)` from the solve `got`, or from a span made after it
        (`_gap`); None where neither holds it."""
        span = self.__dict__.get("_span_frames", {}).get(id(iv))
        if span is not None:
            return span
        i = self.__dict__.get("_solved_index", {}).get(id(iv))
        return None if i is None else got.intervals[i]

    def require_solve(self) -> "solve.SolvedFrames":
        """The build's solve of the table as it stands, read now where this compile has read
        none (through the same read as step 3's, so the end check covers it), for a caller
        that needs the solver's frames and no windows answer (V5's bake). After it returns,
        `solved_frame` answers from the solver alone. With no solver it raises
        `solve.SolverMissing`, or `solve.NoSolverAnswered` in a build; asked again, it
        returns the same solve."""
        got = self.__dict__.get("_solved")
        if got is not None:
            return got
        if self.__dict__.get("_compiled"):
            raise RuntimeError("internal: require_solve is asked after the compile rolled its table back (ask it "
                               "while compiling)")
        got = None if self.__dict__.get("_solver_missing") else self._read_solve(self.core.timing_wire)
        if got is None:
            if self.for_build:
                raise solve.NoSolverAnswered(solve.why_missing())
            raise solve.SolverMissing("require_solve reads the build's solve, and no pld-ir is found: build the "
                                      "release preset, or set PALLADION_PLD_IR")
        return got

    def solved_frame(self, item, at: str) -> int:
        """The solved frame of `item`'s "start" or "end" (the solve page's B6): any item
        with an interval on the core, or an interval `suspension_spans` gave. Asked from
        step 3 of the compile on (the intervals and pins written); raises
        `solve.SolverMissing` where no solver is found."""
        if at not in ("start", "end"):
            raise ValueError(f"solved_frame: `at` is 'start' or 'end', not {at!r}")
        if isinstance(item, T.Interval):
            iv = item
        else:
            ivs = self.__dict__.get("intervals", {})
            iv = ivs.get(id(item)) or ivs.get(id(self.stood.get(id(item), item)))
            if iv is None:
                raise ValueError(f"solved_frame: {type(item).__name__} has no interval on the core (a member of a "
                                 "lagged group, or an item not on this timeline)")
        got = self._frames(need=False)
        if got is None:
            return self._windows_frame(item, iv, at)
        span = self._interval_frames(iv, got)
        if span is None:
            raise RuntimeError("internal: solved_frame is asked of an interval made after the solve was read")
        return span[0] if at == "start" else span[1]

    def _windows_frame(self, item, iv, at: str) -> int:
        """`solved_frame` with no solver (the windows route): the frame the tree proves for
        the point, where it proves exactly one (`_proved_frames`); else
        `solve.WindowsRouteUnanswered`, naming the point."""
        proved = self.__dict__.get("_proved")
        if proved is None:
            proved = self.__dict__["_proved"] = _proved_frames(self.root_item, self.core.frame)
        got = None if isinstance(item, T.Interval) else proved.get(id(self.stood.get(id(item), item)))
        lo, hi = (None, None) if got is None else got[0 if at == "start" else 1]
        if lo is None or lo != hi:
            what = iv.label if isinstance(item, T.Interval) else type(item).__name__
            site = getattr(item, "site", None) or getattr(iv, "site", None)
            where = f" at {site[0]}:{site[1]}" if site else ""
            raise solve.WindowsRouteUnanswered(
                f"solved_frame({what}{where}, {at!r}): no solver was found, and on the windows route the tree proves "
                "no single frame for this point")
        return lo

    def check_solve(self, wire: bytes) -> None:
        """The end check (the solve page's B3): the final table solved again through the same
        seam, and every interval read earlier in the compile on the same frames; an internal
        error naming the first that moved. Nothing to check where nothing was read. `wire` is
        the compile's whole wire, which hooks read; what is solved is the timing table alone
        (`Scene.timing_wire`), as step 3 solves it, so a refusal of the package that is not
        the timing's (a node key, a property) stays the build's."""
        got = self.__dict__.get("_solved")
        if got is None:
            return
        # classified as the first read was; `_solved` is left as read
        after = self._ask_solver(self.core.timing_wire)
        if after is None:
            if self.for_build:
                raise solve.NoSolverAnswered(solve.why_missing())
            raise solve.SolverMissing("the end check reads the build's solve again, and no pld-ir is found: build "
                                      "the release preset, or set PALLADION_PLD_IR")
        for i, before in enumerate(got.intervals):
            now = after.intervals[i] if i < len(after.intervals) else None
            if now == before:
                continue
            iv = self.__dict__["_solved_ivs"][i]
            item = self.item_of.get(id(iv))
            what = type(item).__name__ if item is not None else (iv.label or "an interval")
            site = (item.site if item is not None else None) or getattr(iv, "site", None)
            where = f"{site[0]}:{site[1]}" if site else "an unknown line"
            c, d = now if now is not None else ("?", "?")
            raise RuntimeError(f"Internal error: the solve placed {what} at {where} on frames {before[0]}–{before[1]} "
                               f"before the compile's later requirements and on {c}–{d} after them; the scene-list "
                               "model ordered it by the first.")

    # -- the nodes the transaction restores --------------------------------------------
    def outside(self) -> list[Node]:
        """Every node outside the scene's root that the compile may attach and write, for
        the transaction to put back: the trees of the nodes the timeline names, and, in
        turn, of every node that a node of the scene's tree or of one of those trees reads
        through its authored values or its clips' expressions (a tracker a hook made and
        bound a subject to, which no item lists)."""
        from palladion.expr import Expr
        from palladion.mobject.membership import reachable

        from .presence import _read_targets, _stated_exprs, _subtree

        root = self.core.root
        out, seen = [], {id(root)}

        def top_of(n):
            while n.parent is not None:
                n = n.parent
            if id(n) not in seen:
                seen.add(id(n))
                out.append(n)

        handles = [m for it in self.items for m in it._handles()] + self._explicit_groups()
        for h in reachable(handles):
            if getattr(h, "node", None) is not None:
                top_of(h.node)
        view = self.s.__dict__.get("_view")  # the camera's group, put in only at the end (`view.py`)
        trees, k = [root] + ([view] if view is not None else []), 0
        while trees := trees + out[k:]:  # each tree walked once, those its reads bring in after it
            k, exprs = len(out), []  # an expression many trees share is walked once
            for tree in trees:
                for n in _subtree(tree):
                    exprs.extend(_stated_exprs(n))
                    for c in n.clips():
                        for v in (c.start, c.end, c.expr, c.rate, c.spring):
                            exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
            trees = []
            for r in _read_targets(exprs):
                top_of(r.node)
        return out

    def _index(self, item: Item, parent: Item | None, index: int) -> None:
        stand = played(item)
        # Publish the same interval tree to timing, presence, owner lookup and
        # references to the authored group's start/end for this compile only.
        cache = _STAND_INS.get()
        if cache is not None and isinstance(stand, AnimationGroup):
            native = stand._native_intervals()
            if native is not stand:
                cache[id(stand)] = (stand, native)
                stand = native
        for x in (item, stand) if stand is not item else (item,):
            if id(x) in self.places:
                placed_twice = getattr(x, "placed_twice", None)  # a generated video: its own diagnostic
                if placed_twice is not None:
                    first = self.places[id(x)]
                    raise placed_twice(_placed_at(first.parent, first.index, x), _placed_at(parent, index, x))
                raise ValueError(f"a {type(x).__name__} appears twice in the timeline: write a second animation "
                                 "for the second time")
            self.places[id(x)] = _Place(parent, index)
        if stand is not item:  # the wrapper's place, anchors and interval are its stand-in's
            self.stood[id(item)] = stand
            self.__dict__.setdefault("_wrappers", []).append(item)
            item = stand
        self.items.append(item)
        for k, c in enumerate(getattr(item, "items", ())):
            self._index(c, item, k)
        if isinstance(item, AnimationGroup):
            for k, c in enumerate(item.animations):
                if (c._at is not None or c._until is not None) and not isinstance(item, Succession):
                    raise ValueError(f"{type(c).__name__} is a member of a {type(item).__name__}, which places it by "
                                     "its lag inside one interval: anchor the group, or write the members in a "
                                     "Sequential or Parallel to anchor them")
                self._index(c, item, k)

    def _explicit_groups(self) -> list:
        """The groups given to animation groups (`AnimationGroup(group=...)`): what they
        suspend, which the compile may write and the transaction restores. One on another
        scene is refused here, before anything is written."""
        from palladion.mobject.handle import family_nodes

        out = []
        for it in self.items:
            g = getattr(it, "group", None) if isinstance(it, AnimationGroup) else None
            if g is None:
                continue
            for n in family_nodes([g], type(it).__name__):
                top = n
                while top.parent is not None:
                    top = top.parent
                if top is not self.core.root and top.type_name == "Scene":
                    raise ValueError(f"{type(it).__name__}(group=...) holds {n.key or n.type_name!r}, which is on "
                                     "another scene: the group a scene's animation suspends is its own; give it "
                                     "this scene's objects")
            out.append(g)
        return out

    # -- the compile ---------------------------------------------------------------------
    def compile(self) -> None:
        from palladion.mobject import plain_reads

        with plain_reads.Off():  # the compile's own reads, and the author's code it runs, are not the author's script
            self._compile()

    def _compile(self) -> None:
        from palladion.mobject import plain_reads

        root = self.root_item
        footage.anchor(self)
        self.touched: dict[int, tuple] = {}  # node id -> (node, the animation that writes it)
        self.stands = Stands(self)  # what every change of a turn, a lean and a size leaves a node as
        self.extra_exprs: list = []  # expressions of the clips written, for the trackers they read
        self.stood_at: list = []  # (item, interval): from where an object stands otherwise before the camera
        if root is None:  # a still scene: what it reads must still be on it
            self._emit_base_warps()
            from palladion.mobject import constant_points

            constant_points.check(self)  # the live reads of points served as constant geometry (V3)
            self._settle_forms()
            self._check_conditioning()
            self.still_order()
            self._stand()
            self._flows()
            own_time.lower(self)  # what stands on the layer itself is outside its time
            self.trackers()
            if self.s._sounds:
                raise ValueError("%s:%d: add_sound: the scene plays nothing, so it has no time for a sound: wait or play"
                                 % self.s._sounds[0].site[:2])
            if self.only is not None:
                self.only.leave_the_rest()
            return
        # The solve page's B1: where the solve is read, the owners' table (the model's first
        # order question) and its refusal come after it (below); where none is read (nothing
        # to order, no solver), they come first, so a refusal of the owners' table keeps its
        # precedence over the intervals'.
        self.classify_sub_frame_plays()
        solving = self._will_solve()
        if self.for_build and not solving and _needs_solve(self.root_item):
            # a build whose order needs the solve, with no solver: refused before the owners'
            # table, which on the windows route could tell the author to change a valid scene
            self.__dict__["_asked_solve"] = True
            raise solve.NoSolverAnswered(solve.why_missing())
        if not solving:
            self.__dict__["_owners"] = owners.table(self)
            owners.refuse(self)
        self.present = self._present_now()
        self.leaves: list = []  # (animation, interval) whose emit writes its clips
        self._fractional_groups: list = []  # (group, beat, windows at its shorter and longer legal lengths)
        self._member_edges: dict = {}  # (member id, edge) -> the group edge its offset follows
        self._pending_holds: list[tuple[Item, T.Interval]] = []
        self.remapped: list = []  # a Succession's members under a rate function other than linear
        self.fold_of: dict[int, tuple] = {}  # a remapped member -> (Succession, its run, its index there)
        self.runs = 0  # runs of members finishing at one frame, numbered for the compile
        self.member_clips: list = []  # (member, its own interval): a lagged group's member that writes its own clips
        self.member_span: dict[int, tuple] = {}  # member id -> (first frame, end frame, the group's frames)
        self.member_clock: dict[int, Clock] = {}  # member id -> the outermost lagged group's clock, its window
        self.member_group: dict[int, AnimationGroup] = {}  # member id -> the outermost lagged group holding it
        self.clock_writes: list = []  # (node, property, member, its group): a clip on a lagged group's clock
        self.item_of: dict[int, Item] = {}  # core interval id -> the item it is
        self.gave_way: dict[int, tuple] = {}  # (`presence.choose`)
        iv = self.item(root)
        root = played(root)
        if root._at is not None:
            iv = self.at(root, self.core.seq(self.hold(root), iv, label="hold", site=root.site))
        self.core.timeline = iv
        self._emit_base_warps()
        for wid, stand in self.stood.items():  # a pin to a wrapper is one to its stand-in
            if id(stand) in self.intervals:
                self.intervals[wid] = self.intervals[id(stand)]
        self.pins()
        # The solve page's B1: the solve of the table as it stands, then the owners' table (the
        # model's first order question) and its refusal.
        late_cues.keep_lengths(self)
        self._solve_now()
        for group, beat, short, long in self._fractional_groups:
            start, end = self._interval_frames(beat, self.require_solve())
            n = end - start
            self._member_clocks(group, beat, n, short if n * self.core.frame == beat.min else long)
        self.returns = takeover.Returns(self)
        if solving:
            self.__dict__["_owners"] = owners.table(self)
            owners.refuse(self)
        for h in self._declaring_handles():  # what stays live under an animation, before any clip is written
            declare = getattr(h, "_declare_live", None)
            if declare is not None:
                declare(self)
        if self.only is None:
            stale.refuse(self)
        self._assign_during()
        self._hooks("_plan")
        self._check_member_targets()
        self._write_generated()
        self._updaters("_plan_updaters")
        if "shapes" in self.__dict__:
            self.shapes.even()
        self.emit_leaves()
        self.properties.make_one(self)  # the clips that overlap, before anything reads them
        if "shapes" in self.__dict__:
            self.shapes.write()  # on what the others have made of the object
        self.stands.settle()  # what is written at length, for a node that may not stand as its short changes need
        self.moves.make_one(self)  # which measures copies of what the others have painted
        self._updaters("_emit_updaters")
        self._check_clocked()
        self._check_bends()
        if self.only is None:
            self.stands.check()
        spin.refuse_deep(self._declaring_handles() if self.stands.writes else (), self.stands.tilters)
        self._hooks("_check")
        if "lens" in self.__dict__:
            # Presence needs authored operands. Resolve holds first, while
            # builders and nested groups still name their planned subjects;
            # freeze_unwritten can be the first reader of a held channel.
            for item, _ in self.suspending:
                self._expression_holds(item)
            self.lens.restore_operands()
        if self.only is None:
            plain_reads.check(self)  # every clip written: the plain reads an animation made before them moves
            self._check_following()
        from palladion.mobject import constant_points

        constant_points.check(self)  # the live reads of points served as constant geometry (V3); the wire asks for it
        self._settle_forms()
        self.maps.apply(self)  # after inspecting authored poses, before presence and trails
        self._check_conditioning()
        self.presence_items: list = []
        self.presence_methods: dict[int, frozenset] = {}  # a group's own presence methods, layered on its members
        self.presence_trackers: list = []
        self._walk_presence(root, None)
        self.presence()
        self.freeze_unwritten()  # after presence: a frozen visibility predicate is the author's, not presence
        self._flows()  # after presence, which says when one is there, and before a trail, which may be of one of them
        stepped.emit(self)
        if self.traces():
            trails.emit(self)  # after presence, which says when a trail starts, and every clip its point reads
        footage.emit(self)  # after presence too, with which a video begins
        self.never_on_screen()
        self._say_what_comes_back()
        self._hooks("_check_placed")  # on the tree the wire writes (a morph's end another scene holds)
        self._stand()
        own_time.lower(self)  # every clip is written, and what the frame reaches goes by it
        self.trackers()
        if self.s._sounds and self.only is None:
            from palladion.sound import write_sounds

            write_sounds(self)
        if self.only is not None:
            self.only.leave_the_rest()
        elif "lens" in self.__dict__ or self.owners:
            self.lens.check_live()
        if self.only is None:
            self.properties.refuse(self)
            self.returns.refuse()

    def traces(self) -> bool:
        """Whether the scene reaches a `TracedPath` (`trails.py`)."""
        return any(isinstance(h.node, trails.TraceNode) for h in self.__dict__.get("_reached", ()))

    # The root's children (B2): the root `Sequential`'s, with every `Sequential` reached only
    # through `Sequential`s from the root flattened into them (plays in sequence); a root that
    # is not a `Sequential` is one child. Each as played.
    def _stand(self) -> None:
        """How each object stands before the camera, copies on what they lie on, how finely what is round is cut, what is bent, and the lamps by the solids, once every
        clip is written (`mobject/world.py`, `three_d/roundness.py`, `mobject/bending.py`, `three_d/laid.py`, `light/lamp.py`)."""
        from palladion import light
        from palladion.mobject import bending, membership
        from palladion.mobject.world import place

        if membership.HELD[0]:
            from palladion.figures import holding

            holding.place(self)
        place(self)
        if "palladion.three_d.strewn" in sys.modules:
            sys.modules["palladion.three_d.strewn"].stand(self)
        if "palladion.three_d.roundness" in sys.modules:
            sys.modules["palladion.three_d.roundness"].refine(self)
        bending.place(self)
        if "palladion.three_d.laid" in sys.modules:
            sys.modules["palladion.three_d.laid"].lie(self)
        light.stand(self)

    def _flows(self) -> None:
        """How far what flows along a line has gone, once every clip is written (`flow/settle.py`)."""
        from palladion.flow.settle import settle

        settle(self)

    def _root_children(self) -> tuple[list, set]:
        """`(children, flattened)`: the root children in order, and the ids of the root and
        of each `Sequential` flattened into them (as played)."""
        got = self.__dict__.get("_root_kids")
        if got is None:
            kids: list = []
            flat: set = set()

            def walk(seq) -> None:
                flat.add(id(seq))
                for c in seq.items:
                    c = played(c)
                    if isinstance(c, Sequential):
                        walk(c)
                    else:
                        kids.append(c)

            if self.root_item is not None:
                root = played(self.root_item)
                if isinstance(root, Sequential):
                    walk(root)
                else:
                    kids.append(root)
            got = self.__dict__["_root_kids"] = (kids, flat)
        return got

    def root_child(self, item: Item) -> Item:
        """The root child that holds `item` (as played): the root `Sequential`'s child, with a
        `Sequential` reached only through `Sequential`s from the root flattened into its
        children (B2); the root where it is not a `Sequential`. The root, or a flattened
        `Sequential`, answers its first root child. It walks `places` upward, so it answers
        from the compiler's construction on."""
        kids, flat = self._root_children()
        x = played(item)
        if id(x) in flat:
            while id(x) in flat and x.items:
                x = played(x.items[0])
            return x
        while True:
            place = self.places.get(id(x))
            if place is None:
                raise ValueError(f"{type(item).__name__} is not an item of this scene's timeline")
            if place.parent is None or id(place.parent) in flat:
                return x
            x = place.parent

    def _record_changes(self, x, changes) -> None:
        """Retain the transforms sharing a pivot with this writer."""
        # Only the same writer's scale or turn can own a pivot translation.
        # A sibling's independent offset (e.g. a shifted fade) has no such dependency.
        for c in changes:
            if c.prop in LINEAR and not c.silent:
                for writer in c.by or (x,):
                    self._linear_changes.setdefault((id(writer), id(c.node)), set()).add(c.prop)

    def _declaring_handles(self) -> list:
        """Every handle the scene and its timeline reach, in Manim's update order: the one read of
        the family for what declares before the clips are written."""
        from palladion.mobject.membership import reachable

        return reachable(list(self.s._handles) + self.s._timeline_handles())

    @staticmethod
    def at(item: Item, made):
        made.site = item.site
        return made

    # -- intervals -----------------------------------------------------------------------
    def item(self, item: Item) -> T.Interval:
        from palladion.narration.narration import Narration

        item = played(item)
        site = item.site
        if isinstance(item, Sequential):
            parts = []
            for c in item.items:
                ivc = self.item(c)
                if c._at is not None:
                    parts.append(self.hold(c))
                parts.append(ivc)
            iv = self.core.seq(*parts, label="Sequential", site=site)
        elif isinstance(item, Parallel):
            parts = []
            for c in item.items:
                ivc = self.item(c)
                parts.append(self.core.seq(self.hold(c), ivc, label="hold", site=c.site) if c._at is not None
                             else ivc)
            iv = self.core.par(*parts, label="Parallel", site=site)
        elif isinstance(item, Narration):
            iv = self.narration(item)
        elif getattr(item, "_native_beat", False):
            iv = self.beat(item)
            self._bind_group(item, iv)
        elif isinstance(item, Succession):
            iv = self.succession(item)
        elif isinstance(item, AnimationGroup) and item._branches():
            iv = self.lagged_with_branches(item)
        elif isinstance(item, Animation):
            iv = self.leaf(item)
        else:
            raise TypeError(f"{type(item).__name__} is not a timeline item: give the timeline animations, "
                            "Sequentials, Parallels or narrations")
        self.intervals[id(item)] = iv
        self.item_of[id(iv)] = item
        return iv

    def beat(self, a: Animation, *, label: str | None = None, length=None) -> T.Interval:
        label = label or a.key or type(a).__name__
        kind = a.length if length is None else length
        if kind[0] == "fixed":
            iv = self.core.beat(kind[1], label=label, site=a.site)
            self._record_length(iv, T.to_flicks(kind[1]))
            return iv
        _, lo, hi = kind
        return self.core.beat(lo, min=lo, max=T.Flicks(INT64_MAX) if hi is None else hi, weight=a.weight,
                              label=label, site=a.site)

    def _record_length(self, iv: T.Interval, flicks: int) -> None:
        self.fixed_flicks[id(iv)] = flicks
        if flicks == 0:
            self.instant_ivs[id(iv)] = iv
        if T.rounds_away(flicks, self.core.frame):
            self.brief.add(id(iv))

    def leaf(self, a: Animation) -> T.Interval:
        iv = self.beat(a)
        self.leaves.append((a, iv))
        return iv

    def narration(self, item) -> T.Interval:
        from palladion.narration.narration import UnboundSpeech

        self.own(item)
        e = item.entry
        if e is None:
            raise UnboundSpeech([item])
        speech = e["speech"]
        # A rehearsal's estimated words place its events; they are no measurement for a check to trust.
        measured = speech["timestamps"]["trust"] == "cue" and speech["timestamps"]["source"] != "estimate"
        return self.core.narration(e["blob"].removeprefix("sha256:"), size=e["size"],
                                   duration_flicks=e["media"]["duration_flicks"], key=item.key, text=item.text,
                                   words=[(w["c0"], w["c1"], w["t0"], w["t1"]) for w in speech["words"]],
                                   cue_grade=measured,
                                   label=item.key or item.asset_id, site=item.site)

    def _bind_group(self, g: AnimationGroup, beat: T.Interval) -> None:
        """Bind all real member intervals before pins, including nested branches.

        A fixed beat can take at most two adjacent frame counts. At the longer
        length each boundary either stays put relative to the start or advances
        one frame with the end (rounding a fraction of the length, or crossing
        a monotone rate threshold). Thus a hard offset from one edge describes
        BOTH choices. The members carry no duration preferences or group holds.
        """
        f = self.core.frame
        lo, hi = beat.min // f, beat.max // f
        sequence = isinstance(g, Succession)
        branches = [] if sequence else self._checked_branches(g)

        def windows(n):
            if sequence:
                _, bounds = g.clock(f, frames=n)
                return list(zip(g._played(), bounds[:-1], bounds[1:], strict=True))

            total = T.to_flicks(g.max_end_time)

            def at(t):
                return (2 * T.to_flicks(t) * n + total) // (2 * total) if total else 0

            spans = []
            for a, s, e in branches:
                if isinstance(a, Succession):
                    # An independent sequence owns its rounded duration. Only
                    # branches reaching the enclosing end follow its pin;
                    # rounding a longer sibling must not retime shorter ones.
                    start = min(n, self.core.frame_offset(T.to_flicks(s)) // f)
                    length = self.core.frame_offset(T.to_flicks(a.run_time)) // f
                    end = n if total and T.to_flicks(e) == total else min(n, start + length)
                    spans.append((a, start, end))
                else:
                    spans.append((a, at(s), at(e)))  # a clip on the shared clock
            return spans

        short = windows(lo)
        long = short if lo == hi else windows(hi)
        for (a, s, e), (_, u, v) in zip(short, long, strict=True):
            lengths = ((e - s) * f, (v - u) * f)
            iv = self.core.beat(T.Flicks(min(lengths)), max=T.Flicks(max(lengths)), weight=0,
                                label=a.key or type(a).__name__, site=a.site)
            self.intervals[id(a)] = iv
            self.item_of[id(iv)] = a
            for which, first, last in (("start", s, u), ("end", e, v)):
                assert last - first in (0, 1)
                anchor = g.start if first == last else g.end
                self._member_edges[id(a), which] = anchor
                offset = T.Flicks((first if first == last else first - lo) * f)
                self.core.constrain(getattr(beat, anchor.which), getattr(iv, which), lo=offset, hi=offset,
                                    label="member", site=a.site)
            if isinstance(a, Succession) or (sequence and isinstance(a, AnimationGroup) and a._branches()):
                self._bind_group(a, iv)

        if not sequence:
            self.leaves.append((g, beat))
            for a, start, end in branches:
                if not isinstance(a, Succession):
                    self._member_clip(g, beat, a, self.intervals[id(a)], start, end, lo if lo == hi else None)
        if lo == hi:
            self._member_clocks(g, beat, lo, short)
        else:
            self._fractional_groups.append((g, beat, short, long))

    def _member_clocks(self, g, beat, n, windows) -> None:
        """Only progress, folded runs and clip metadata depend on the chosen length."""
        for a, start, end in windows:
            self._record_length(self.intervals[id(a)], (end - start) * self.core.frame)
            if id(a) in self.member_clock:
                self.member_span[id(a)] = (start, end, n)
        if isinstance(g, Succession):
            self.succession(g, beat=beat, bounds=[0, *(end for _, _, end in windows)])

    def succession(self, g: Succession, *, beat=None, bounds=None) -> T.Interval:
        """A `Sequential` of the members on one clock, the group's: its run time in whole
        frames, and member k from the first frame at which the group's time (its rate
        function of its linear progress, times its members' total) reaches the end of the
        member before it, as Manim's `Succession.interpolate` hands off. Each member's
        progress is the group's time over its own window (from its lagged start: under a
        lag_ratio below 1 it begins part-way, as Manim's does), so rounding a boundary to a frame never
        rescales a member: the frames show the group's time. Where every boundary is the
        member's own run time in whole frames, the member is its own leaf."""
        name = g.key or "Succession"
        if g.length[0] != "fixed":
            raise NotImplementedError(f"{g.key or 'Succession'} has an elastic run_time: its members run on a clock of "
                                      "whole frames fixed at build, which cannot stretch with the solve; give it a "
                                      "fixed run_time, or write the members in a Sequential (an elastic member "
                                      "stretches there)")
        for a in g._played():
            if a._at is not None or a._until is not None:
                raise ValueError(f"{type(a).__name__} is a member of a Succession, which places it after the one "
                                 "before it: anchor the Succession, or write the members in a Sequential")
        f = self.core.frame
        if bounds is not None:
            N = bounds[-1]
        else:
            N, bounds = g.clock(f)
        exact = g._linear() and T.to_flicks(g.run_time) == T.to_flicks(g.max_end_time)
        members = g._played()
        # Members whose windows close on one frame (a lag of 0, a long member outlasting short
        # ones, those a rate never reaches) finish there in member order: their clips are
        # folded into one step per property (`_emit_folded`), as two simultaneous clips of one
        # property have no order the engine can take.
        runs, k = [], 0
        while k < len(members):
            j = k
            while j < len(members) and bounds[j + 1] == bounds[j]:
                j += 1
            if j - k >= 2:
                runs.append(range(k, j))
            k = max(j, k + 1)
        folded = {m for r in runs for m in r}
        tokens = [self._new_run() for _ in runs]  # a run's name for the whole compile
        parts = []
        for k, a in enumerate(members):
            frames = bounds[k + 1] - bounds[k]
            # its own leaf where its boundaries are its own run time, compared as the emitter writes it
            own = exact and k not in folded and \
                T.to_flicks(g.timings[k][1]) - T.to_flicks(g.timings[k][0]) == frames * f \
                and T.to_flicks(g.timings[k][0]) == bounds[k] * f
            if k in folded and (not a._groupable() or a._writes_own_clips()
                                or isinstance(a, (Succession, AnimationGroup)) and (isinstance(a, Succession)
                                                                                     or a._branches())):
                names = ", ".join(f"{i + 1} ({type(members[i]).__name__})" for r in runs if k in r for i in r)
                raise NotImplementedError(
                    f"{name}: members {names} finish at one frame (Manim finishes them there in "
                    f"member order), and {type(a).__name__} is not a value of its progress, so its finish cannot be "
                    "folded with the others into one step: write the members in a Sequential, or give them windows "
                    "of their own (a lag_ratio of 1)")
            if isinstance(a, (Succession, AnimationGroup)) and (isinstance(a, Succession) or a._branches()):
                if not own:
                    raise NotImplementedError(_sampled_group(g, k, a, exact, f, bounds[k], bounds[k + 1]))
                if beat is None:
                    parts.append(self.item(a))
                continue
            if not own and (not a._groupable() or a._writes_own_clips()):
                members_text = ", ".join(_written(m) for m in members)
                raise SuccessionClockRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{type(a).__name__} in a Succession that maps its members' time (a rate function other than "
                    "linear, a run time of its own, a lag_ratio below 1, or members that are not whole frames): its "
                    "motion is not a value of its progress, so the group's clock cannot be applied. Write the members "
                    f"in a Sequential: `Sequential({members_text})` in place of `Succession({members_text})`, each "
                    "member as written, which plays each for its own run time one after another",
                    *_item_site(g))
            if beat is not None:
                ivk = self.intervals[id(a)]
            else:
                ivk = self.beat(a, length=("fixed", T.Flicks(frames * f)))
                self.intervals[id(a)] = ivk
                self.item_of[id(ivk)] = a
            if own:
                self.leaves.append((a, ivk))
            else:
                self.remapped.append((g, k, (bounds[k], bounds[k + 1], N), a, ivk))
                if k in folded:
                    self.fold_of[id(a)] = (g, tokens[next(i for i, r in enumerate(runs) if k in r)], k)
            parts.append(ivk)
        if beat is not None:
            return beat
        return self.core.seq(*parts, label=g.key or "Succession", site=g.site)

    @staticmethod
    def _checked_branches(g: AnimationGroup) -> list:
        found = g._branches()
        retimed = Fraction(g.run_time) != Fraction(g.max_end_time)
        if not g._linear() or (retimed and _has_sequence(found)):
            raise NotImplementedError(f"{type(g).__name__} with a Succession, or a member that writes clips of its "
                                      "own, among its members and a rate function other than linear (or a Succession "
                                      "and a run time other than its members'), is left to Manim's frame sampling, "
                                      "which V5 registers: give the group a linear rate (and, around a Succession, "
                                      "its members' run time), or write it as a Parallel of Sequentials")
        return found

    def _member_clip(self, g, iv, a, ivm, start, end, whole) -> None:
        start, end, total = Fraction(start), Fraction(end), Fraction(g.max_end_time)
        self.member_clips.append((a, ivm))
        self.member_clock[id(a)] = (Clock(iv, start / total, end / total, whole) if total
                                    else Clock(iv, Fraction(0), Fraction(0), whole))
        self.member_group[id(a)] = g

    def lagged_with_branches(self, g: AnimationGroup) -> T.Interval:
        """A lagged group with members on intervals of their own (`_branches`): the
        group's composed changes as one leaf, each `Succession` a `Sequential` from its
        offset, rounded to a frame, and each member that writes clips of its own a beat from
        its start to its end on the group's clock (its run time in whole frames, which the
        group's own beat then is; a uniform linear retiming scales the windows): its
        `_write_clips` written there, its changes still composed into the group's clip. Its
        clock (`clock`) is the group's, its window its exact start and end there."""
        found = self._checked_branches(g)
        f = self.core.frame
        M = Fraction(g.max_end_time)
        R = Fraction(g.run_time)
        N = (2 * T.to_flicks(R) + f) // (2 * f)  # the group's clock: its run time in whole frames
        # `Clock.frames`: N only where the group's length is fixed and whole frames (an
        # elastic group's run time is its lower bound)
        whole = N if g.length[0] == "fixed" and T.to_flicks(R) == N * f else None

        def frame_at(x) -> int:  # a time of the group's own, as a frame of its clock
            return min(N, (2 * T.to_flicks(Fraction(x) / M * R) + f) // (2 * f)) if M else 0

        clocked = any(not isinstance(a, Succession) for a, _, _ in found)
        iv = self.beat(g, length=("fixed", T.Flicks(N * f))) if clocked else self.beat(g)
        self.leaves.append((g, iv))
        branches = [iv]
        for a, start, end in found:
            if isinstance(a, Succession):
                offset = float(start) / float(M) * float(R) if M else 0.0
                flicks = T.to_flicks(offset)
                wait = self.core.beat(T.Flicks((2 * flicks + f) // (2 * f) * f), label="lag", site=a.site)
                branches.append(self.core.seq(wait, self.item(a), label="lagged Succession", site=a.site))
                continue
            b0, b1 = frame_at(start), frame_at(end)
            wait = self.core.beat(T.Flicks(b0 * f), label="lag", site=a.site)
            ivm = self.beat(a, length=("fixed", T.Flicks((b1 - b0) * f)))
            self.intervals[id(a)] = ivm
            self.item_of[id(ivm)] = a
            self._member_clip(g, iv, a, ivm, start, end, whole)
            self.member_span[id(a)] = (b0, b1, N)
            branches.append(self.core.seq(wait, ivm, label="lagged member", site=a.site))
        return self.core.par(*branches, label=g.key or type(g).__name__, site=g.site)

    # -- anchors -------------------------------------------------------------------------
    def hold(self, item: Item) -> T.Interval:
        """The implicit hold before a pinned `item` (see the module's docstring)."""
        iv = self.core.seq(label="hold", site=item.site)
        self._pending_holds.append((item, iv))
        return iv

    def pins(self) -> None:
        # An anchor can name a member in a later branch. Only now do we
        # know which beat edge it follows. A free leaf, unlike an empty
        # sequence, cannot pull a movable handoff earlier to shorten a wait.
        fixed = FixedPoints(self)
        for item, iv in self._pending_holds:
            if not fixed.anchor(item._at) or fixed.moved_before(item):
                iv.group = T.LEAF
        for it in self.items:
            if id(it) not in self.intervals:
                continue
            iv = self.intervals[id(it)]
            for point, edge, what in ((it._at, iv.start, "at"), (it._until, iv.end, "until")):
                if point is None:
                    continue
                anchor, offset = self.point(point, it.site)
                most = offset
                if getattr(point, "_shares", ()):  # till `_solve_now` knows how long what it has a share of lasts
                    offset, most = (self.core.frame_offset(n + (getattr(point, "offset", None) or 0)) for n in point._reach(self.core.frame))
                pin = self.core.constrain(anchor, edge, lo=offset, hi=most, label=f"{type(it).__name__}.{what}",
                                          site=it.site)
                self.pinned.append(late_cues.Pin(it, point, what, pin, int(offset)))

    def point(self, p, site=None):
        """The anchor a pin is written from and its offset in Flicks, on the frame grid."""
        from palladion.narration.narration import NarrationCue

        if isinstance(p, (TimePoint, NarrationCue)):
            at, offset = self.instant(p)
            return at, self.core.frame_offset(offset)
        return self.cue(f"t={p}", T.to_flicks(p), site), T.Flicks(0)

    def instant(self, p) -> tuple:
        """The edge an item's point or a narration's word is measured from, and its exact offset."""
        if isinstance(p, TimePoint):
            footage.find(self, p)
            iv = self.intervals.get(id(p.item))
            if iv is None:
                place = self.places.get(id(p.item))
                if place is not None and isinstance(place.parent, AnimationGroup) \
                        and not isinstance(place.parent, Succession):
                    raise ValueError(f"{p!r}: a member of a {type(place.parent).__name__} has no start or end of its "
                                     "own (the solve cannot name a time inside an interval): anchor to the group, or "
                                     "write the members in a Sequential or Parallel")
                raise ValueError(f"{p!r}: anchored to an item that is not in this scene's timeline: put the item in "
                                 "the timeline, or anchor to one that is")
            return (iv.start if p.which == "start" else iv.end), self.after(p)
        n = self.own(p.narration)
        if id(n) not in self.intervals:
            raise ValueError(f"{p!r}: narration {n.asset_id!r} is not in this scene's timeline; add it, "
                             "so the speech plays where its words are cued")
        return self.intervals[id(n)].start, p.offset + self.after(p)

    def after(self, p) -> int:
        """How many Flicks a point is later than the edge or the word it names. A share of how long something lasts is one of
        the frames that takes, once they are known."""
        if not p._shares:
            return T.to_flicks(p.later)
        spans = self.__dict__.get("_shared") or self.model_frames() or {}

        def took(item):
            span = spans.get(id(item))  # none of what shares the clock of a group, or never plays
            return _lasts(item)[0] if span is None else Fraction((span[1] - span[0]) * self.core.frame, T.FLICKS_PER_SECOND)

        return p._reach(self.core.frame, took)[0]

    def anchor_key(self, p, site=None, item=None) -> tuple:
        """A point's instant as the tree names it, by what persists: an item's interval and
        edge, a narration's interval and offset, or a time's cue (one per frame); as late as `item` is."""
        from palladion.narration.narration import NarrationCue

        _, offset = self.point(p, site)  # checks the point as the pin does
        offset = int(offset) + self.slips.get(id(item), 0)
        if isinstance(p, TimePoint):
            return ("item", id(self.intervals[id(p.item)]), p.which, offset)
        if isinstance(p, NarrationCue):
            return ("narration", id(self.intervals[id(self.own(p.narration))]), offset)
        return ("time", int(self.core.frame_offset(T.to_flicks(p))) + offset)

    def cue(self, name: str, flicks: int, site) -> T.Cue:
        """The cue of a time on the frame grid (visual events are on it), one per frame
        whatever its spelling, named and placed by the first pin to it."""
        key = int(self.core.frame_offset(flicks))
        if key not in self.cues:
            self.cues[key] = self.core.cue(name, T.Flicks(key), site=site)
        return self.cues[key]

    def own(self, narration):
        if narration.scene is not self.s:
            raise ValueError(f"narration {narration.asset_id!r} belongs to another scene: declare it with this "
                             "scene's narrate()")
        return narration

    def _fixed_length(self, item: Item) -> bool:
        """Whether `item`'s own length is a whole number of frames nothing changes (`fixed_points`)."""
        from palladion.narration.narration import Narration

        if isinstance(item, Narration):
            return True
        place = self.places.get(id(item))
        if place is not None and isinstance(place.parent, Succession):
            return True  # whole frames on the group's clock
        if isinstance(item, Animation):
            if item.length[0] != "fixed":
                return False
            return T.to_flicks(item.length[1]) % self.core.frame == 0
        return False

    # -- clips ---------------------------------------------------------------------------
    # Expression bindings are live by default. A writer of a bound property
    # releases it at its end; other channels follow uninterrupted. Keep this
    # separate from stepped callbacks, whose suspension scope is the whole
    # subject family (suspended).
    def _expression_holds(self, item: Item) -> dict[int, Node]:
        """The subtrees whose unwritten bindings the leaf holds over its clip."""
        from .presence import _subtree

        cache = self.__dict__.setdefault("_expression_holds_of", {})
        if id(item) not in cache:
            cache[id(item)] = {id(n): n for root in played(item)._expression_hold_roots() for n in _subtree(root)}
        return cache[id(item)]

    def frozen(self, item: Item) -> list[Node]:
        """The nodes whose followed properties `item` suspends while it plays: the item's
        answer (`Animation._suspends_nodes`; a group's, the whole group's, less every
        Succession's members at any depth)."""
        return played(item)._suspends_nodes()

    def suspended(self, item: Item) -> list[Node]:
        """Every node whose followed properties `item` suspends: the frozen nodes and what
        they draw (an owner's members' nodes), where `frozen` gives the roots alone."""
        from .presence import _subtree

        cache = self.__dict__.setdefault("_suspended", {})
        if id(item) not in cache:
            out: dict[int, Node] = {}
            for top in self.frozen(item):
                for n in _subtree(top):
                    out.setdefault(id(n), n)
            cache[id(item)] = out
        return list(cache[id(item)].values())

    @cached_property
    def _holds_by_play(self) -> dict:
        """Index deliberate holds once. Different root plays are already ordered."""
        holds = {}
        for item, iv in self.suspending:
            if self._suspends(iv):
                for nid in self._expression_holds(item):
                    holds.setdefault((id(self.root_child(item)), nid), []).append((item, iv))
        return holds

    def _held_for_write(self, node: Node, prop: str, interval, *, absolute: bool) -> bool:
        """A matching hold supplies the captured base, including across Parallel.
        A disjoint hold still needs its own freeze; a partial overlap would need
        a split clip with two different captures. Never silently drop that hold."""
        item = self.current
        held = False
        for other, iv in self._holds_by_play.get((id(self.root_child(item)), id(node)), ()):
            if self._is_live(node, prop, other) or (other is not item and self._ordered(item, other)):
                continue
            if interval is not iv and not (self.member_group.get(id(item)) is other and self._spans(item)):
                pair = self._solved_pair(interval, iv)
                if pair is not None and (pair[0][1] <= pair[1][0] or pair[1][1] <= pair[0][0]):
                    continue
                if pair is None or pair[0] != pair[1]:
                    raise NotImplementedError(
                        f"{type(item).__name__} writes {_name(node)}'s {prop} while {type(other).__name__} "
                        "suspends its updating over a different or unproved window. Give them the same window or play "
                        "them in a Sequential")
            if absolute:  # an additive clip needs the freeze beneath it, as does a hold with no writer
                self._covered_holds.add((id(node), prop, id(other)))
            held = True
        return held

    def _write_mode(self, node: Node, prop: str, interval, *, by: tuple | None = None,
                    absolute: bool = True) -> _Write:
        """Resolve the binding at the writer, not its enclosing group's updater
        default. `by` names the contributors of a Change, None for a direct
        clip. Only an actual absolute write discharges a matching hold."""
        item = self.current
        if item is not None and self._is_live(node, prop, item):
            return _Write.SKIP
        said = None if item is None else self.bindings.at(node, prop, item)
        if said is not None and (said.sets or not said.live):
            return _Write.SET if said.sets else _Write.KEEP if said.later else _Write.PERSIST
        if said is None and (item is None or not resumes_binding(node, prop)):
            return _Write.PERSIST
        mode = self._live_mode(node, prop, interval, by, absolute)
        if mode in (_Write.OVERRIDE, _Write.OFFSET, _Write.SKIP) and self.maps.took_off(self, node, prop, item):
            # Nothing is left for the hold to give back: what is written lasts, as that of any number does.
            writers = by or (item,)
            return _Write.MAP if by is not None and len(writers) == 1 and prop in writers[0]._mapped_props else _Write.KEEP
        return mode

    def _live_mode(self, node: Node, prop: str, interval, by: tuple | None, absolute: bool) -> _Write:
        """The mode of a write to what follows a value."""
        item = self.current
        writers = by or (item,)
        moves = by is not None and any(mapped.maps(w, prop) for w in writers)
        maps = moves and len(writers) == 1

        if id(interval) in self.brief:
            # A hold gives the binding back at its end, which is where an instant is.
            # A Succession's members each hold for their own time.
            held = any(id(node) in self._expression_holds(x) for x in (item, *self._ancestors(item))
                       if isinstance(x, Animation) and not isinstance(x, Succession))
            if held or not moves:
                return _Write.SKIP
            return _Write.MAP if maps else self._one_step(node, prop, writers)
        if self._held_for_write(node, prop, interval, absolute=absolute):
            return _Write.OVERRIDE
        if moves:
            return _Write.MAP if maps else self._one_step(node, prop, writers)

        def intent(writer):
            if by is not None and prop == "translation" and writer._local_translation(node):
                return _Write.OFFSET
            return _Write.OVERRIDE if writer.suspend_mobject_updating or writer._takes_over else _Write.SKIP

        modes = {intent(a) for a in by or (item,)}
        if len(modes) != 1:
            raise NotImplementedError(
                f"{type(item).__name__} combines incompatible writes to {_name(node)}'s live {prop}: "
                "one clip cannot mix offsets, overrides or a writer that leaves the binding live. "
                "Play the writers in a Sequential")
        return modes.pop()

    @staticmethod
    def _one_step(node: Node, prop: str, writers: tuple) -> None:
        raise NotImplementedError(
            f"{', '.join(_written(w) for w in writers)} finish on one frame of a Succession, and each moves "
            f"{_name(node)}'s live {prop}: one step cannot be made of them. Write them in a Sequential")

    def released(self, node: Node, prop: str, interval, *, additive: bool = False) -> bool | None:
        """A direct clip may be skipped, released or persistent, never an offset."""
        mode = self._write_mode(node, prop, interval, absolute=not additive)
        return None if mode is _Write.SKIP else mode is _Write.OVERRIDE

    def _suspender_ids(self, node: Node) -> set:
        cache = self.__dict__.setdefault("_suspender_ids_of", {})
        if id(node) not in cache:
            cache[id(node)] = {id(o) for o in self._suspenders(node)}
        return cache[id(node)]

    def _ancestors(self, item: Item) -> list:
        out, x = [], self.places[id(item)].parent
        while x is not None:
            out.append(x)
            x = self.places[id(x)].parent
        return out

    def _suspended_ids(self, item: Item) -> set:
        cache = self.__dict__.setdefault("_suspended_ids_of", {})
        if id(item) not in cache:
            cache[id(item)] = {id(n) for n in self.suspended(item)}
        return cache[id(item)]

    def suspenders(self, node: Node, prop: str | None = None) -> list[tuple[Item, T.Interval]]:
        """The items whose updater suspension holds `node` (AD7: it is a node of a frozen
        subject's subtree, `suspended`), each with the span it suspends over, in the
        compile's order of leaves. Answers from `Animation._plan` on: the leaves and a
        Succession's remapped members are known once the timeline's intervals are made.

        A span is the core interval the item's clips are written over: the animation's own
        (a leaf's, or a remapped Succession member's), not its play's. Its `start` and `end`
        are the solver's anchors, which a clip placed against them follows (`during=`), not
        numbers: no time is solved while the compile runs. `prop` is accepted and not yet read: today an item suspends every
        followed property of the nodes it holds (`frozen`, per node). The answer is taken
        from the families as they stand when it is first asked in a compile, so an item
        that grows a frozen subject's subtree in a later `_plan` or `emit` is not seen by
        an earlier ask; nothing does that today. What a stepped property's split goes
        around is `suspension_spans`, these leaves clustered as the freeze clusters them,
        not these spans one by one."""
        del prop  # per node until the live and frozen rule makes it per property (AD7)
        spans = self.__dict__.get("_suspender_spans")
        if spans is None:
            spans = self.__dict__["_suspender_spans"] = dict(self._suspending())
        return [(a, spans[id(a)][1]) for a in self._suspenders(node)]

    def on_lists(self, handle):
        """Where Manim's scene list holds `handle`, as the scene-list model plays the timeline
        (C3 AD17's model, `listpresence.entries`): each `Span(on, off)` over which the handle
        is in the family of the list's entries (Manim's `get_mobject_family_members`, the
        objects whose updaters Manim calls), each end an `Edge(child, item, at)`. It
        comes on at a play's "begin" (after the play's own additions: its introducers, an
        absent animated object's add), a `Succession` member's "setup" mid-play, a play's
        "end" (a replacement's target), or the root's "begin" for a handle listed before
        the timeline; it goes off at a play's "end" (the item whose clean-up it is: a
        remover's play, a `Succession`'s or a lagged group's play for a member, Manim
        cleaning members up at the group's end), where a replace edits it out of a listed
        owner among them. `off` None: to the scene's end. Each `Edge.child` is the root
        child as `root_child` names it (a `Sequential` reached only through `Sequential`s
        from the root flattened). Asked once the intervals are made: the model reads the tree,
        the authored handles and flags and the scene's frame, never an interval.

        Where the model stops (`stop`, a `listpresence.ModelStops` whose `fact` is the stop
        as a clause), the spans are right up to the stop and nothing after it is known: a
        span open at the stop ends `STOPPED`. The model is run for this at the first ask,
        from authored handles and flags; `presence` runs it again as before, and every
        answer given here is checked against that run (`_check_on_lists`), an internal
        error where they part, until the lens's contract 6 (the model never sees planning)
        makes the second run unneeded. The lens's `at` does not subsume it: `at` answers
        which nodes a handle stands for, this when Manim's lists hold the authored handle;
        a read needing both calls both."""
        if "leaves" not in self.__dict__:
            raise RuntimeError("internal: on_lists is asked before the timeline's intervals are made (ask from "
                               "Animation._plan on)")
        if id(handle) in (belongs := self.__dict__.get("_belongs") or {}):  # a value is there while what it belongs to is
            handle = belongs[id(handle)][1]
        run = self.__dict__.get("_on_lists_run")
        if run is None:
            from . import listpresence as LP

            run = self.__dict__["_on_lists_run"] = LP.entries(self)
        got = self._on_lists_of(run, handle)
        self.__dict__.setdefault("_on_lists_asked", {})[id(handle)] = (handle, got)
        return got

    def _on_lists_of(self, run, handle):
        """`on_lists`' answer for `handle` from one run of the model (`listpresence.entries`)."""
        from . import listpresence as LP

        verdicts, spans = run

        def entry(where):
            item, edge = where
            return LP.Edge(self.root_child(item), item, edge)

        if isinstance(getattr(handle, "node", None), Shader):  # on no list of objects: it keeps time all through
            return LP.OnLists((LP.Span(entry((played(self.root_item), "begin")), None),), None)
        stop = None if verdicts.stop is None else LP.ModelStops(verdicts.fact or verdicts.stop, verdicts.stop)
        out = tuple(LP.Span(entry(on), entry(off) if off is not None else (LP.STOPPED if stop else None))
                    for on, off in spans.get(id(handle), ()))
        return LP.OnLists(out, stop)

    def _check_on_lists(self, run) -> None:
        """Every answer `on_lists` gave, against the same read on `presence`'s run of the
        model: an internal error naming the handle where they part (a stop's place
        included)."""
        def same(x, y) -> bool:
            if not (isinstance(x, tuple) and isinstance(y, tuple)):
                return x is y  # an item, None or STOPPED (an `Edge` against STOPPED included)
            return len(x) == len(y) and all(a is b or (isinstance(a, str) and a == b) or same(a, b)
                                            for a, b in zip(x, y))

        for handle, early in self.__dict__.get("_on_lists_asked", {}).values():
            late = self._on_lists_of(run, handle)
            if not same(early.spans, late.spans) or (early.stop is None) != (late.stop is None) or (
                    early.stop is not None and str(early.stop) != str(late.stop)):
                name = _name(handle.node) if hasattr(handle, "node") else repr(handle)
                raise RuntimeError(f"internal: on_lists({name}) answered {early!r} while planning and {late!r} at "
                                   "presence: the scene-list model read something planning changed")

    def _suspending(self) -> list:
        """`(id(item), (item, interval))` for every leaf whose clips may suspend a node:
        the leaves, then a Succession's remapped members (what `emit_leaves` writes)."""
        if "leaves" not in self.__dict__:
            raise RuntimeError("internal: the suspending leaves are read before the timeline's intervals are made "
                               "(ask from Animation._plan on)")
        return [(id(a), (a, iv)) for a, iv in self.leaves] + [(id(a), (a, iv)) for *_, a, iv in self.remapped]

    def _suspenders(self, node: Node) -> list:
        """The suspending leaves whose suspension holds `node`, indexed once per compile."""
        index = self.__dict__.get("_suspenders_of")
        if index is None:
            index = self.__dict__["_suspenders_of"] = {}
            for _, (a, _iv) in self._suspending():
                for nid in self._suspended_ids(a):
                    index.setdefault(nid, []).append(a)
        return index.get(id(node), [])

    def _spans(self, item: Item) -> bool:
        """Whether `item` runs over the whole window of the lagged group that holds it: a
        member writing on its own interval from the group's first frame to its last (the
        outermost group's clock, `member_span`)."""
        span = self.member_span.get(id(item))
        return span is not None and span[0] == 0 and span[1] == span[2]

    def stepped(self, node: Node, prop: str) -> None:
        """Declares that the updater emitter writes `node.prop` as a stepped track (AD13's
        step clip): the step clip is that property's writer for AD7, so `freeze_unwritten`
        writes no hold on it. Called by the emitter, for each property it steps, from
        `Animation._plan` on and before `freeze_unwritten` plans its holds (a later call is
        an internal error).

        What follows is the emitter's: Manim's suspension of the object is the emitter's
        split of its step clip around `suspension_spans(node, prop)`, each piece's end
        value held until the next piece starts (AD7: a clip's end value is held), which is
        the object frozen and resuming."""
        if self.__dict__.get("_freeze_planned"):
            raise RuntimeError(f"internal: {_name(node)}'s {prop} was declared stepped after freeze_unwritten "
                               "planned its holds; declare it from Animation._plan on, before the freeze")
        self.__dict__.setdefault("_stepped", set()).add((id(node), prop))

    def live(self, node: Node, prop: str | None, item: Item) -> None:
        """Declares that while `item` plays, `node.prop` stays live (AD7's live case: the
        animation's copies are live and an updater writes the property through its
        argument, so Manim shows the updater's value and not the animation's). `item`'s
        own clips of that property are not written (`released` answers that it writes
        nothing there), a member's of `item` included, the freeze holds nothing on it for
        `item`, and `item` is no suspension of it (`suspension_spans`). Called by the
        updater emitter, only by declaration (the compile never infers it), from
        `Animation._plan` on and before the leaves' clips are written (a later call is an
        internal error); a declaration for an item that does not write the property
        changes nothing but its suspension.

        With `prop` None, the declaration is the carrier's: the updaters `node` carries run
        through `item` (its copies run them), so `item` is no suspension in
        `suspension_spans(node, None)`, the split of a step that writes something else;
        `released` and the freeze, which ask of a property, do not read it. A declaration
        for a property says as much of the carrier (live copies run all its updaters), so
        `suspension_spans(node, None)` drops that item too."""
        if self.__dict__.get("_leaves_emitting"):
            what = "updaters" if prop is None else prop
            raise RuntimeError(f"internal: {_name(node)}'s {what} was declared live for {type(item).__name__} after "
                               "the leaves' clips began to be written; declare it from Animation._plan on, before "
                               "emit_leaves")
        self.__dict__.setdefault("_live", set()).add((id(node), prop, id(item)))

    def _is_live(self, node: Node, prop: str | None, item: Item) -> bool:
        """Whether `item`, or an item that holds it, declared `node.prop` live (`live`); with
        `prop` None, any property of `node`."""
        live = self.__dict__.get("_live")
        if not live:
            return False
        scope = {id(x) for x in (item, *self._ancestors(item))}
        if prop is None:
            return any(nid == id(node) and xid in scope for nid, _, xid in live)
        return any((id(node), prop, xid) in live for xid in scope)

    def followed(self, node: Node, item: Item) -> list[str]:
        """The properties of `node` that follow an expression when `item` plays: those it was made with (`_followed`),
        unless a line has given them another value since or a placement took them off it (`mapped.Maps.took_off`), and
        those a line gave one to follow (`mapped.Bindings`)."""
        made = _followed(node)
        given = [p for (nid, p) in self.bindings.of if nid == id(node)]
        said = {p: self.bindings.at(node, p, item) for p in dict.fromkeys([*made, *given])}
        return [p for p, at in said.items() if (p in made if at is None else at.live) and not (
            self.maps.took_off(self, node, p, item))]

    def freeze_unwritten(self) -> None:
        """Holds the followed properties a suspending leaf's frozen nodes have and it does
        not write, planned over all leaves together so each property has one writer at any
        instant (`_freeze_plan`), each a released hold over its gap (`_gaps`). A property
        declared `stepped` is not held: its freeze is the emitter's split around
        `suspension_spans`.

        The plan: each suspending leaf of a frame or more that holds the node (the leaves
        `suspension_spans` takes) freezes the followed properties (`_followed`; `z_index`
        never) unless a writer covers the hold (`_held_for_write`), or the emitter
        declared it `live` for that leaf. For a tracker's assignments, an unordered writer
        precludes the freeze. Leaves the tree does not order against one another are grouped (connected groups, after
        the leaves above are dropped): one leaf's gap is its own interval; a group whose
        leaves provably start together shares one gap from that start to the latest of
        their ends (an interval the solve puts at the earliest it may); a group whose
        starts the tree does not prove equal has no gap (the property follows its
        expression meanwhile, a named difference)."""
        self.__dict__["_freeze_planned"] = True
        self._refuse_following_functions()
        stepped = self.__dict__.get("_stepped", set())  # the emitter's split is their freeze (`stepped`)
        for (nid, prop), (n, holds) in self._freeze_plan().items():
            if (nid, prop) in stepped:
                continue
            target, tprop = (self.predicates[nid], "value") if prop == "visible" and nid in self.predicates \
                else (n, prop)
            for items, during in self._gaps(n, prop, holds):
                if prop == "geometry" and self._frame_unproved(n, items):
                    continue  # no hold where it could hold nothing (`_frame_unproved` names the difference)
                self.current = items[0]
                self._enroll(target)  # a hold is not an authored change (`_wrote`), but its node is restored
                if prop == "geometry":  # a path's following points: the identity warp holds those captured at its start
                    self._exprs(target.warp(_held_point, during=during, release=True, site=items[0].site))
                else:
                    self._exprs(target.progress(tprop, lambda p, *cur: cur, during=during, release=True,
                                                site=items[0].site))
        self.current = None

    def _refuse_following_functions(self) -> None:
        """Refuses a function curve (a traced plot) or a surface drawn from a function that
        would follow what it reads while an animation that suspends it plays: Manim keeps it
        as it stands when the play starts (AD7), and the freeze holds a path's points
        (`_held_point`) but not a function. Refused where the freeze would hold it were it a
        path: a suspending leaf of a frame or more holds the node (`_suspends`), the emitter
        neither steps its geometry nor declared it live for that leaf, no warp of it holds it
        from the leaf's start on (`_warp_holds`: a warp holds what it captured), and what its
        function reads changes while the leaf suspends it (`_moves_during` asked for a
        refusal, `span`). Where nothing it reads changes, following is holding, and nothing
        is refused."""
        from palladion.core.nodes import ParametricCurve, Prop, Surface

        stepped = self.__dict__.get("_stepped", set())
        live = self.__dict__.get("_live", set())
        for item, iv in self.suspending:
            if not self._suspends(iv):
                continue
            for n in self._expression_holds(item).values():
                if not isinstance(n, (ParametricCurve, Surface)) or getattr(n, "components", None) is None:
                    continue
                if (id(n), "geometry") in stepped or (live and self._is_live(n, "geometry", item)):
                    continue
                warps = n.clips("geometry") if isinstance(getattr(type(n), "geometry", None), Prop) else ()
                if any(self._warp_holds(c, item, iv) for c in warps if c.kind == "warp"):
                    continue
                if not self._moves_during(n, item, span=iv):
                    continue
                what, kind = type(item).__name__, "plot" if isinstance(n, ParametricCurve) else "surface"
                reads = _function_reads(n)
                example = (", `ax.plot(lambda x: 1.0 * x**2)` for `ax.plot(lambda x: a.get_value() * x**2)` where `a` "
                           "holds 1.0 then" if kind == "plot" else "")
                other = ("" if self._reads_time(n) else
                         f"; or change what it reads in a play of its own, before or after {what}, in a Sequential")
                why = (f"An explicit hold cannot capture a changing {kind} function. Omit "
                       f"suspend_mobject_updating=True to keep the {kind} live.")
                raise FollowingFunctionRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{what} at {_line(item)} animates {_name(n)}, a {kind} whose function reads {', '.join(reads)}, "
                    f"which changes while {what} plays. {why} "
                    f"Play {what} on a {kind} of numbers in its place: the same {kind} with each value its "
                    f"function reads written as the number it holds as the play starts{example}{other}",
                    *_item_site(item))

    def _warp_holds(self, clip, item: Item, span) -> bool:
        """Whether a warp `clip` of a function's node holds the node over `item`'s suspension
        (`span`): the item's own, or one written over the suspension's interval (a lagged
        group's clock); else one that starts by the suspension's start, as the tree proves
        (ordered before it, or a start at the same instant) or the solved frames do where
        the solve was read, and, where it is released (an animation's warp of a function,
        `released`; or a core warp written so), that the solved frames show lasting to the
        suspension's end: from its end the node follows its function again."""
        if clip.interval is span:  # written over the suspension's own interval (a lagged group's clock)
            return True
        w = self.item_of.get(id(clip.interval))
        if w is item:
            return True
        frames = self._solved_pair(clip.interval, span)
        if getattr(clip, "release", False):  # it holds nothing from its end: it must last the suspension out
            return frames is not None and frames[0][0] <= frames[1][0] and frames[0][1] >= frames[1][1]
        if w is not None and id(w) in self.places and self._before(w, item):
            return True
        if w is not None and (self.canonical(_Event(1.0, clip.interval, "start", w, 0))
                              == self.canonical(_Event(1.0, span, "start", item, 0))):
            return True
        return frames is not None and frames[0][0] <= frames[1][0]

    def _clip_meets(self, clip, item: Item, span) -> bool:
        """Whether `clip`, on a property a function reads, may change it while `item`'s
        suspension (`span`) lasts: unless the tree orders the clip's item (its interval's,
        the group's on a lagged clock) before or after `item`, or the solved frames, where
        read, put the two apart. A clip whose interval is no item's (a raw core tween's
        own, or presence's) is placed by the solved frames alone."""
        w = self.item_of.get(id(clip.interval))
        if w is not None and w is not item and id(w) in self.places and (self._before(w, item)
                                                                        or self._before(item, w)):
            return False
        frames = self._solved_pair(clip.interval, span)
        if frames is None:
            return True
        (cs, ce), (ss, se) = frames
        return cs < se and ss < ce if ce > cs else ss < cs < se

    def _solved_pair(self, a, b) -> tuple | None:
        """The solved `(start, end)` frames of intervals `a` and `b` where this compile has
        read the solve, else None (no solve is read for this: a scene the tree cannot order,
        `_needs_solve`, has it read at step 3 where a solver is found)."""
        got = self.__dict__.get("_solved")
        if got is None:
            return None
        fa, fb = self._interval_frames(a, got), self._interval_frames(b, got)
        return None if fa is None or fb is None else (fa, fb)

    def _reads_time(self, node: Node) -> bool:
        """Whether what a function's components read is driven by the scene's time: the time
        itself, or a property that reads it through its base expression or that an updater
        steps, read by read. Such a change cannot be moved into a play of its own."""
        from palladion.core.nodes import Prop
        from palladion.expr import Expr, Op

        stepped = self.__dict__.get("_stepped", set())
        stack, seen = [c for c in node.components if isinstance(c, Expr)], set()
        while stack:
            x = stack.pop()
            if id(x) in seen:
                continue
            seen.add(id(x))
            if x.op == Op.Time:
                return True
            if x.op == Op.Read and x.owner.channel == "property":
                t = x.owner
                prop = next((k for cls in type(t.node).__mro__ for k, v in vars(cls).items()
                             if isinstance(v, Prop) and v.pid == t.property), None)
                if prop is not None:
                    if (id(t.node), prop) in stepped:
                        return True
                    base = t.node.base(prop)
                    stack.extend(v for v in (base if isinstance(base, tuple) else (base,)) if isinstance(v, Expr))
            stack.extend(x.args)
        return False

    def suspension_spans(self, node: Node, prop: str | None = None) -> list[tuple[tuple[Item, ...], T.Interval]]:
        """Where Manim's suspension holds `node`'s updaters still (AD7), clustered: each
        span with the suspending items it stands for, in timeline order (each cluster by
        its first item; leaves of two clusters are ordered by the tree, `_before`). What
        the emitter splits a step clip of `node.prop` around (`stepped`), and, with `prop`
        None, the step of an updater `node` carries that writes something else (another
        object, or a value kept in Python).

        The leaves: every suspending leaf of a frame or more whose suspension holds the
        node (`suspenders`), the leaves that write the property included, less those the emitter
        declared `live` for `node.prop` (with `prop` None, for any property of the node).
        They are clustered by the freeze's own code (`_clusters`, `_gap`): one leaf's span
        is its own interval; leaves the tree does not order against one another that
        provably start together share one span from that start to the latest of their
        ends; a cluster whose starts the tree does not prove equal has no span. The freeze
        (`freeze_unwritten`) is the same leaves under its own filter (a followed property
        the leaf does not write, `z_index` never), clustered by the same code.

        Asked from `emit_leaves` on, once `live` is closed: it reads no writer, so any
        hook after that may ask it. The same span is the same interval each time it is
        asked; an interval of its own, not the freeze's (a stepped property has no hold)."""
        if not self.__dict__.get("_leaves_emitting"):
            raise RuntimeError("internal: suspension_spans is asked before `live` is closed (ask it from "
                               "emit_leaves on: Animation.emit, Mobject._emit_updaters, Animation._check)")
        ids = self._suspender_ids(node)
        holds = [(a, iv) for a, iv in self.suspending
                 if id(a) in ids and self._suspends(iv) and not self._is_live(node, prop, a)]
        spans = list(self._clustered(("suspension", id(node), prop), holds))
        # `_clustered` gives the clusters as they close and `suspending` lists a remapped
        # Succession's members last: neither is the timeline's order, which a split needs.
        # Where the solve was read, the runs come in solved chronological order (runs split
        # across branches the tree leaves unordered are not ordered by `_before`). Nothing
        # here asks for a solve: leaves of two clusters are ordered by the tree (`_clusters`),
        # and a cluster splits into several spans only where `_gap` read the solve.
        got = self.__dict__.get("_solved") if len(spans) > 1 else None
        if got is not None:
            frames = [self._interval_frames(iv, got) for _, iv in spans]
            if None not in frames:
                order = sorted(range(len(spans)), key=lambda k: (frames[k], k))
                return [spans[k] for k in order]
        return sorted(spans, key=cmp_to_key(lambda x, y: -1 if self._before(x[0][0], y[0][0]) else 1))

    def _suspends(self, iv) -> bool:
        """Whether a suspending leaf over `iv` takes part in its suspension: an interval of a frame or
        more. The leaves `suspension_spans` and the freeze both start from."""
        return id(iv) not in self.brief

    def _gaps(self, node: Node, prop: str, holds: list):
        """The freeze's gaps for one property's `[(item, interval)]` (`_clustered`), one
        group at a time: the freeze writes each hold before the next group's interval is
        made, as it did before the plan was shared; an interval per property."""
        return self._clustered((id(node), prop), holds)

    def _clustered(self, key: tuple, holds: list):
        """`[(item, interval)]` in connected groups of leaves the tree does not order against
        one another (`_clusters`), each group's spans (`_gap`) with the leaves each stands
        for, lazily, the intervals made once per compile for `key` and the group's leaves; a
        group with none is skipped."""
        made = self.__dict__.setdefault("_freeze_gaps", {})
        for cluster in _clusters(holds, lambda x, y: not self._ordered(x[0], y[0])):
            k = (*key, *(id(item) for item, _ in cluster))
            if k not in made:
                made[k] = self._gap(cluster)
            yield from made[k]

    def _ordered(self, x: Item, y: Item) -> bool:
        return self._before(x, y) or self._before(y, x)

    def _freeze_plan(self) -> dict:
        """`(id(node), prop) -> (node, [(item, interval)])`: the suspending leaves that
        freeze each followed property, in the order of `suspending` (`freeze_unwritten`).
        Asked once the leaves' writers are all written, as the freeze is."""
        live = self.__dict__.get("_live", set())
        plan: dict[tuple, tuple] = {}
        for item, iv in self.suspending:
            if not self._suspends(iv):
                continue
            for n in self._expression_holds(item).values():
                for prop in self.followed(n, item):
                    if prop == "z_index" or (live and self._is_live(n, prop, item)):
                        continue
                    if prop == "geometry" and not self._moves_during(n, item):
                        continue  # what its points read stands still while the item plays: following is holding
                    if prop == "value":
                        writers = self.leaf_writers.get((id(n), prop), ())
                        if any(w is item for w in writers) or any(not self._ordered(w, item) for w in writers):
                            continue
                    elif (id(n), prop, id(item)) in self._covered_holds:
                        continue
                    plan.setdefault((id(n), prop), (n, []))[1].append((item, iv))
        return plan

    def _frame_unproved(self, node: Node, items: tuple) -> bool:
        """Whether the build cannot prove, for each of `items` (one gap's leaves, which start
        together), that the frame the identity warp captures `node`'s points in as it starts
        can be inverted. The warp carries the points into that frame and back (path_ops.cpp
        `apply_warp`), and where its x-y part has no inverse it holds nothing. So such a path
        is not held: it follows what it reads during the play, as before the hold, and a
        warning names that difference at each item's line, once.

        The frame is the one the engine takes (captures.cpp `embedding_frame`): under the
        view group the nodes below it, on an in-world card those below the card's root, else
        the world. Its nodes' rotation, angle and scale are read as the gap starts (`held`:
        each clip the tree orders before it, in order; the clips of the gap's leaves start
        with the warp, and the engine leaves them out of its capture; a clip still running,
        or a released one, is not proved). Proved: each is numbers, and the x-y part of their
        product is not singular, nor near enough to it that carrying points there and back
        loses them."""
        chain = self._warp_frame(node)
        unproved = []
        for item in items:
            m = ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))
            for k in chain:  # bottom up: the frame is the top node's local times ... times node's
                vals = [self.held(k, prop, at=item, alongside=items) for prop in LINEAR]
                local = None if None in vals else linear_part(vals[0], vals[1][0], *vals[2:])
                if local is None:
                    m = None
                    break
                m = tuple(tuple(sum(local[r][j] * m[j][c] for j in range(3)) for c in range(3)) for r in range(3))
            if m is None or not _invertible_xy(m):
                unproved.append(item)
        warned = self.__dict__.setdefault("_frame_warned", set())
        for item in unproved:
            if (id(node), id(item)) in warned:
                continue
            warned.add((id(node), id(item)))
            import warnings

            warnings.warn(PointsNotHeldWarning(
                f"{type(item).__name__} at {_line(item)}: {_name(node)} follows what it reads while "
                f"{type(item).__name__} plays, where Manim keeps it frozen until the play ends: as the play starts, "
                "its transform or one above it is not one the build can prove keeps its plane (a scale of zero or "
                "near it, a rotation that turns it edge-on, a value that is not a number, or an animation of them "
                "still running), so its points cannot be held. To have it held, give it and each group above it, "
                "settled before the play starts, a scale and a rotation that are numbers and keep it flat in x and y: "
                "scales well away from zero and turns about z only (scale 1 and no rotation, set as numbers and not "
                "animated before the play, always do)."),
                stacklevel=2)
        return bool(unproved)

    def _warp_frame(self, node: Node) -> list:
        """The nodes, `node` first, whose local transforms make the frame a warp of `node`
        captures its points in (captures.cpp `embedding_frame`): those below the view group
        when it is above `node`; else, where `node`'s embedding resolves to PlanarInWorld,
        those below its card's root (the nearest that sets it); else all, the world."""
        up = []
        m = node
        while m is not None:
            up.append(m)
            m = m.parent
        view = getattr(self.core, "view_group", None)
        for k, a in enumerate(up[1:], 1):
            if a is view:
                return up[:k]
        planar = Node.EMBEDDINGS["planar_in_world"]
        own = next((a.embedding for a in up if a.embedding != Node.EMBEDDINGS["inherit"]), None)
        if own == planar:
            return up[:next(k for k, a in enumerate(up) if a.embedding == planar)]
        return up

    def _gap(self, cluster: list) -> list:
        """The spans one group of unordered suspending leaves freezes over (`_clustered`), each
        `(leaves, interval)`. One leaf's span is its own interval. Where the tree proves the
        leaves' starts equal, one span from that start to the latest end. Otherwise, where
        the solve was read, the union of the leaves' solved intervals: one span per run of
        leaves that overlap in time, from the run's first solved start to its latest end
        (the solve page's B6); with no solve to read, none."""
        if len(cluster) == 1:
            return [((cluster[0][0],), cluster[0][1])]
        got = self._frames(need=False)
        starts = {self.canonical(_Event(1.0, iv, "start", item, 0)) for item, iv in cluster}
        if len(starts) == 1:
            return [(tuple(item for item, _ in cluster), self._span(cluster, got))]
        if got is None:
            return []
        frames = [self._interval_frames(iv, got) for _, iv in cluster]
        if None in frames:
            raise RuntimeError("internal: a suspending leaf's interval was made after the solve was read")
        out, run, end = [], [], None
        for k in sorted(range(len(cluster)), key=lambda k: (frames[k][0], k)):
            if run and frames[k][0] > end:
                out.append(run)
                run = []
            run.append(k)
            end = frames[k][1] if len(run) == 1 else max(end, frames[k][1])
        out.append(run)
        spans = []
        for r in out:
            leaves = [cluster[k] for k in r]
            iv = leaves[0][1] if len(leaves) == 1 else self._span(leaves, got)
            spans.append((tuple(item for item, _ in leaves), iv))
        return spans

    def _span(self, leaves: list, got):
        """An interval of its own over `leaves` (`[(item, interval)]`, the first the earliest to
        start): its start the first's, its end at least each leaf's end, at no cost, so the
        earliest solve ends it at the latest. Its solved frames are kept where the solve was
        read (`solved_frame`)."""
        site = leaves[0][0].site
        during = self.core.beat(0, min=0, max=T.Flicks(INT64_MAX), weight=0, label="suspension", site=site)
        self.core.constrain(leaves[0][1].start, during.start, lo=0, hi=0, label="suspension", site=site)
        for _, iv in leaves:  # the latest end: the earliest solve puts it there
            self.core.constrain(iv.end, during.end, lo=0, label="suspension", site=site)
        if got is not None:
            frames = [self._interval_frames(iv, got) for _, iv in leaves]
            if None not in frames:
                self.__dict__.setdefault("_span_frames", {})[id(during)] = \
                    (frames[0][0], max(f[1] for f in frames))
        return during

    def stand_for(self, interval, item) -> None:
        """Has what asks whose clip one over `interval` is, and what that comes before, told of an item that lasts as long,
        as `item` else: no place in the tree orders it, so its solved frames do."""
        stands = object.__new__(type(item))
        vars(stands).update(vars(item), _at=None, _until=None)
        self.places[id(stands)], self.intervals[id(stands)] = _Place(None, 0), interval
        self.item_of[id(interval)] = stands

    def _pivot_mode(self, c: Change, interval, mode: _Write) -> _Write:
        """A pivot correction is part of the scale or turn, not a move in its own
        right. A composed translation cannot be split if only some edits run."""
        # A stepped updater can own the final position outright (e.g. it
        # pins a spinning shape to a point). That is a declared replacement
        # of the whole translation, not a partly suppressed affine change.
        if mode is _Write.SKIP and self._is_live(c.node, c.prop, self.current):
            return mode
        writers = c.by or (self.current,)
        runs = {self._write_mode(c.node, p, interval, by=(w,), absolute=False) is not _Write.SKIP
                for w in writers for p in self._linear_changes.get((id(w), id(c.node)), ())}
        if not runs or runs == {mode is not _Write.SKIP}:
            return mode
        if runs == {False} and len(writers) == 1 and c.chain is not None and c.chain._local_translation(c.node) \
                and mode in (_Write.PERSIST, _Write.OFFSET):
            return _Write.SKIP
        raise NotImplementedError(
            f"{type(self.current).__name__} cannot apply only part of {_name(c.node)}'s transform about a pivot. "
            "Use suspend_mobject_updating=True or separate the edits in a Sequential")

    def _whole_mode(self, c: Change, interval, mode: _Write) -> _Write:
        """A map written at length says each of a node's turn, lean and size by all of them, so where a value drives one,
        the change of every one goes as that one's does."""
        live = {self._write_mode(c.node, p, interval, by=c.by) for p in LINEAR if resumes_binding(c.node, p)}
        return mode if not live or c.prop not in LINEAR else _Write.MAP if _Write.MAP in live else live.pop()

    def change(self, c: Change, interval) -> None:
        """Writes `c` over `interval`: a tween where it is one, else a clip of progress and
        of the value at the start (AD7), at the author's line of the animation; released
        where it suspends a followed property."""
        node = c.node
        if _draws_nothing(node):
            return
        self._note(node, c.prop, lambda n, prop=c.prop: self.change(replace(c, node=n, prop=prop), interval))
        if c.form is not None:
            self.stands.note(self.current, c, interval)
        if c.silent:
            return
        self._touch(node)
        given = c
        if c.prop in TRANSFORM and not (self._reshapes and self.shapes.gave_its_own(node, c.by or (self.current,))) and (
                c := mapped.left_to(c, c.by or (self.current,), Node.base, self.held,
                                    self.__dict__.setdefault("_outlines", {}) if self.s._script is None else self.s._script.outlines)) is None:
            return
        # A scale about a captured centre can write translation even for an
        # accent that never asked to move the object. Apply only the displacement
        # from the captured pose to the live binding. Do this after group
        # composition so a lagged member's offset, not its position, is clamped.
        mode = self._write_mode(node, c.prop, interval, by=c.by)
        writers = c.by or (self.current,)
        if mode is _Write.PERSIST and self.current is not None and any(
                mapped.moves_what_swings(w, c) for w in writers):
            mode = _Write.MAP if len(writers) == 1 else self._one_step(node, c.prop, writers)
        elif mode is _Write.PERSIST and c.prop == "translation" and mapped.swings(node) and \
                mapped.ends_as_it_starts(c):
            mode = _Write.OVERRIDE  # an entrance, an accent: it leaves the place to what moves it by its middle later
        if c.prop == "translation":
            mode = self._pivot_mode(c, interval, mode)
        elif c.form is not None and c.form.general:
            mode = self._whole_mode(c, interval, mode)
        if c.prop in _PAINT and (
                mode is _Write.OVERRIDE or mode is _Write.SKIP and id(interval) in self.brief):
            self._comes_back(c)
        if mode is _Write.SKIP:
            return
        relative = mode is _Write.OFFSET
        release = mode is not _Write.PERSIST
        self._wrote(node, c.prop, by=c.by)
        self.stands.wrote(self.current, c, given)
        site = self.current.site if self.current is not None else None
        inside = mode in (_Write.MAP, _Write.SET, _Write.KEEP)  # the edit is the binding's, no clip
        goes = self._reshapes and c.prop in TRANSFORM

        def aimed(what):
            if not goes:
                return what
            if isinstance(what, tuple):
                return self.shapes.aimed(writers, interval, what)
            self.shapes.aims(what, writers, interval)

        if c.tween is not None and not relative and not inside:
            start, end, rate = c.tween
            clip = node.tween(c.prop, start=start, to=end, during=interval, rate=rate, release=release, site=site)
            self._exprs(clip)
            aimed(clip)
            if not release and c.prop in TRANSFORM:
                self.moves.record(self, c, interval, clip, lambda p, *cur: aimed(tuple(c.value(p, cur))))
            elif c.prop in TRANSFORM:
                self.moves.record(self, c, interval, clip, lambda p, *cur: aimed(tuple(c.value(p, cur))), mode.name)
            record = self._clip_written(node, c.prop, c.by, None if release else _tween_end(start, end, rate, c.prop),
                                        begin=_tween_at(FROM_CURRENT if start is None else start, end, rate, c.prop, 0.0))
            if c.prop not in TRANSFORM:
                self.properties.record(self, c, interval, clip, release, record)
            return
        prop = getattr(type(node), c.prop)
        n = prop.components

        finish = c.finish

        delta = [None]

        def edit(p, *cur):
            out = tuple(c.value(p, cur))
            if finish is not None:  # the clip ends on what finish() leaves (its end value is at p = 1)
                out = tuple(_select_end(p, f, v) for f, v in zip(finish(cur), out, strict=True))
            return aimed(out)

        def fn(p, *cur):
            out = edit(p, *cur)
            if relative:
                delta[0] = tuple(v - start for v, start in zip(out, cur, strict=True))
                out = tuple(b + d for b, d in zip(node.base(c.prop), delta[0], strict=True))
            if len(out) != n:
                raise ValueError(f"{type(self.current).__name__}: a change of {c.prop} has {n} component(s), not "
                                 f"{len(out)}")
            return out

        if inside:
            self.maps.record(self, c, interval, fn, mode.name)
            self.bound[id(node), c.prop] = self.bound.get((id(node), c.prop), 0) + 1
        else:
            clip = self._exprs(node.progress(c.prop, fn, during=interval, release=release, site=site))
            aimed(clip)
            if c.form is not None:
                self.stands.drew(given, clip, fn, delta if relative else None)
            if relative:
                self.maps.offsets.append((node, clip, clip.expr and delta[0]))  # `fn` leaves it where it is traced
        record = self._clip_written(node, c.prop, c.by, None if release and mode is not _Write.KEEP else (
            lambda cur: fn(1.0, *cur)))
        if c.prop in TRANSFORM:
            self.moves.record(self, c, interval, None if inside else clip, edit, None if mode is _Write.PERSIST else mode.name)
        elif not inside:
            self.properties.record(self, c, interval, clip, release, record)

    def _note(self, node: Node, prop: str, again) -> None:
        """What is written on a leaf a `Transform` gave a part with no partner is written on that too (`shapes.py`)."""
        if "shapes" in self.__dict__:
            self.shapes.note(node, prop, again)

    def _comes_back(self, c: Change) -> None:
        """Notes that a paint which follows a value shows it again when `c` ends (`_say_what_comes_back`), where
        `c` does not end as it started, or never shows, where `c` takes no time."""
        if mapped.ends_as_it_starts(c):
            return
        for item in c.by or (self.current,):
            if getattr(item, "suspend_mobject_updating", True):  # else it says that the value wins
                self._note_back(item, c.node, c.prop)

    def _note_back(self, item, node, what) -> None:
        self.__dict__.setdefault("_back", {}).setdefault((id(item), id(node)), (item, node, []))[2].append(what)

    def _say_what_comes_back(self) -> None:
        import warnings

        said = {}  # one warning for an animation, naming the first of what it changes alike
        for item, node, noted in self.__dict__.get("_back", {}).values():
            props = [p if isinstance(p, str) else "outline" for p in noted if isinstance(p, str) or _bends_at_its_end(p)]
            if props:
                said.setdefault((id(item), *props), (item, props, []))[2].append(node)
        for item, props, nodes in said.values():
            what = " and the ".join(p.replace("_", " ") for p in props)
            lasts = "takes no time, so what it sets never shows" if id(self.intervals.get(id(item))) in self.brief else \
                "holds only while it plays: at its end the drawing goes back, at once, to what the value then gives"
            who = _name(nodes[0]) + (f" and {len(nodes) - 1} more" if len(nodes) > 1 else "")
            warnings.warn_explicit(PaintComesBackWarning(
                f"{who}: the {what} {'follows' if len(props) == 1 else 'follow'} a value, and {_written(item)} at "
                f"{_line(item)} {lasts}. To change the drawing for good, animate the value: "
                "`scene.play(tracker.animate.set_value(...))`"),
                PaintComesBackWarning, *_item_site(item))

    def _moves_during(self, node: Node, item: Item, *, span=None) -> bool:
        """Whether what `node`'s following points (a curve's components) read may change while
        `item` plays. Each
        read is taken to what the evaluator computes it from (`each_source`,
        cpp/eval/src/reads.cpp): a property's value; a world transform's nodes below its
        frame, each where the layout may move it; a box's nodes, each with its path operations,
        its own geometry's expressions and its transform below the frame (a warp's up to the
        world, a curve's linear part above the frame too). A value moves where an updater
        steps it, an animation or a presence step the tree does not order against `item` (or
        `item` itself) writes it, or what its own expressions read moves, read by read; the
        scene's time always moves, and so do a trail's drawn window and an item of a flex or
        grid (its flow's lengths and poses), an avoiding node where a pose re-chooses it.
        Asked for a refusal, with `span` the suspension's interval: a value moves where a
        clip of it, whoever wrote it, may change it within the span (`_clip_meets`, by the
        clip's own interval). The freeze asks without `span`: a hold where nothing moves is harmless.
        Where nothing moves, following is holding (`_freeze_plan` writes no warp)."""
        from palladion.core import nodes as N
        from palladion.expr import Expr, Op

        from .presence import _subtree

        stepped = self.__dict__.get("_stepped", set())
        presence = self.__dict__.get("_presence_writers", {})
        poses = getattr(self.core, "_layout_poses", ())
        stack: list = []
        values: set = set()

        def has(n, prop) -> bool:
            return isinstance(getattr(type(n), prop, None), N.Prop)

        def push(v) -> None:
            stack.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))

        def settled(clip) -> bool:
            # An absolute assignment holds its endpoint; subsequent releases
            # return to that endpoint, never to the tracker's original driver.
            if clip.release or clip.additive:
                return False
            writer = self.item_of.get(id(clip.interval))
            if writer is not None and id(writer) in self.places and self._before(writer, item):
                return True
            frames = self._solved_pair(clip.interval, span)
            return frames is not None and frames[0][1] <= frames[1][0]

        def value(n, prop) -> bool:
            if prop is None or not has(n, prop) or (id(n), prop) in values:
                return False
            values.add((id(n), prop))
            if (id(n), prop) in stepped:
                return True
            leaves, steps = self.leaf_writers.get((id(n), prop), ()), presence.get((id(n), prop), ())
            if span is not None:  # a refusal's: each clip of the property, by its own interval
                if any(self._clip_meets(c, item, span) for c in n.clips(prop)):
                    return True
                # Only this check accounted for raw node clips as well as registered writers.
                if prop == "value" and any(settled(c) for c in n.clips(prop)):
                    return False  # no writer overlaps, and the base no longer contributes
            elif any(w is item or id(w) not in self.places or not self._ordered(w, item) for w in (*leaves, *steps)):
                return True
            elif prop == "visible" and not leaves and len(n.clips(prop)) > len(steps):
                return True  # a visibility clip neither an animation nor presence wrote (a core tween)
            if prop != "geometry":
                push(n.base(prop))
            return False

        def geometry(n) -> bool:
            push(outline_exprs(n))
            return isinstance(n, (N.StepTrail, trails.TraceNode))

        def placed(n) -> bool:  # the evaluator's own rule: a flow's lengths and poses move its items
            if n.avoid is not None:
                return any(q.container is n and not q.sets for q in poses)
            return isinstance(n.parent, N._Container)

        def world(n, frame) -> bool:
            while n is not None and n is not frame:
                if any(value(n, k) for k in PLACING) or (isinstance(n, N.Glyph) and value(n, "choice")):
                    return True
                if placed(n):
                    return True
                n = n.parent
            return False

        def box(t) -> bool:
            return drawing(t.node, t.frame)

        def drawing(node, frame) -> bool:
            curve = False
            for m in _subtree(node):
                if any(value(m, k) for k in _GEOMETRY_PROPS):
                    return True
                if geometry(m) or world(m, frame):
                    return True
                if has(m, "geometry") and any(c.kind == "warp" for c in m.clips("geometry")) and world(m, None):
                    return True
                curve = curve or any(isinstance(x, N.ParametricCurve) for x in (m, *getattr(m, "alternates", ())))
            m = frame if curve else None
            while m is not None:
                if any(value(m, k) for k in LINEAR) or (isinstance(m, N.Glyph) and value(m, "choice")):
                    return True
                m = m.parent
            return False

        def prop_of(n, pid):
            return next((k for cls in type(n).__mro__ for k, v in vars(cls).items()
                         if isinstance(v, N.Prop) and v.pid == pid), None)

        push(outline_exprs(node))
        seen: set = set()
        while stack:
            x = stack.pop()
            if id(x) in seen:
                continue
            seen.add(id(x))
            if x.args:
                stack.extend(x.args)
            elif x.op == Op.Time:
                return True
            elif x.op == Op.Read:
                t = x.owner
                if (value(t.node, prop_of(t.node, t.property)) if t.channel == "property" else
                        world(t.node, t.frame) if t.channel == "world" else box(t)):
                    return True
        return False

    def tween(self, node: Node, prop: str, **kw):
        """A tween on `node` for the animation being compiled, at its author's line.
        `during` is an interval or a `Clock`: on a clock, the tween is written over its
        interval, its rate given the animation's progress there (`Clock.progress`)."""
        clock = kw["during"] if isinstance(kw["during"], Clock) else None
        if clock is not None:
            kw["during"], kw["rate"] = clock.interval, _rate_on(clock, kw.get("rate"))
        if _draws_nothing(node):
            return None
        self._note(node, prop, lambda n, prop=prop: self.tween(n, prop, **kw))
        self._touch(node)
        additive = bool(kw.get("additive"))
        release = self.released(node, prop, kw["during"], additive=additive)
        if release is None:
            return None
        self._wrote(node, prop, additive=additive)
        self.stands.turned(self.current, node, prop, _about_out(kw.get("start")) and _about_out(kw.get("to")))
        clip = self._exprs(node.tween(prop, site=self.current.site, release=release, **kw))
        if clock is not None:
            self._on_clock(clock, node, prop, clip, additive=additive)
        self._clip_written(node, prop, (), None if release or additive
                           else _tween_end(clip.start, clip.end, kw.get("rate"), prop),
                           begin=None if additive else _tween_at(clip.start, clip.end, kw.get("rate"), prop, 0.0))
        return clip

    def spring(self, node: Node, prop: str, **kw):
        if _draws_nothing(node):
            return None
        self._note(node, prop, lambda n: self.spring(n, prop, **kw))
        self._touch(node)
        release = self.released(node, prop, kw["during"])
        if release is None:
            return None
        self._wrote(node, prop)
        self.stands.turned(self.current, node, prop, False)
        clip = self._exprs(node.spring(prop, site=self.current.site, release=release, **kw))
        self._clip_written(node, prop, (), None)  # where a spring settles is the build's
        return clip

    def warp(self, node: Node, fn, *, during, **kw):
        """A warp of `node`'s geometry (`fn(p, x, y) -> (x', y')`, the core's `warp`) for
        the animation being compiled, at its author's line: recorded as `tween` and
        `spring` record theirs, released where it suspends followed geometry, nothing
        written over an interval of no frames. A node with no geometry is refused, naming
        the animation. `during` is an interval or a `Clock`: on a clock, the warp is
        written over its interval (the points captured at its start) and `fn` is given
        the animation's progress there (`Clock.progress`)."""
        clock, again = during if isinstance(during, Clock) else None, (fn, during)
        if clock is not None:
            during, fn = clock.interval, _on(clock, fn)
        if not hasattr(node, "warp"):
            raise TypeError(f"{type(self.current).__name__}: a {node.type_name} node has no geometry to warp")
        if _draws_nothing(node):
            return None
        self._note(node, "geometry", lambda n: self.warp(n, again[0], during=again[1], **kw))
        self._touch(node)
        release = self.released(node, "geometry", during)
        if release is None:
            return None
        self._wrote(node, "geometry")
        clip = self._exprs(node.warp(fn, during=during, release=release, site=self.current.site, **kw))
        if clock is not None:
            self._on_clock(clock, node, "geometry", clip)
        self._clip_written(node, "geometry", (), None)
        if release:
            self._note_back(self.current, node, clip)
        return clip

    def _on_clock(self, clock: Clock, node: Node, prop: str, clip, additive: bool = False) -> None:
        """Checks `clip`, written on a lagged group's clock, as the core built it. One whose
        window is not the whole clock reading live state (a read not captured, the scene's
        time) is refused: Manim holds what the member wrote outside its window, which a
        clip over the group's interval evaluating its reads at every instant cannot read
        back, as a group's change refuses (`AnimationGroup._holds`). A capture is offered
        where the clip can hold one (a warp's map; a tween's endpoint cannot). A member's
        absolute clip on its group's clock is recorded, to be checked against every other
        clip of the property once all are written (`_check_clocked`)."""
        from .composition import _reads_live

        item = self.current
        exprs = [x for v in (clip.start, clip.end, clip.rate, *clip.expr) for x in _values(v)] \
            if self.only is None and (clock.start, clock.end) != (0, 1) else []
        if _reads_live(exprs):
            capture = ("read the value captured (`node.read(prop, component, captured=True)`, its value at the "
                       "group's start), or " if clip.kind == "warp" else "")
            raise NotImplementedError(
                f"{type(item).__name__} writes {_name(node)}'s {prop} on its lagged group's clock from state it reads "
                "live, and Manim holds what a member wrote outside its window (before it, what it wrote at the "
                "group's start; after, what it wrote last), which a clip over the group's interval cannot read back: "
                f"{capture}give the member the group's whole window, or put it beside the group in a Parallel")
        if not additive and id(item) in self.member_group and clock.interval is not self.intervals.get(id(item)):
            self.clock_writes.append((node, prop, item, self.member_group[id(item)]))

    def _check_clocked(self) -> None:
        """Refuses an absolute clip of a property that overlaps a member's clip of it on its
        lagged group's clock, which covers the group's whole interval whatever the member's
        window: a sibling member's, the group's own (its members' changes), another clip of
        the member's, or a writer the tree does not order against the group. The engine
        holds one absolute clip of a property at a time (PROPERTY_CONFLICT)."""
        for node, prop, m, g in self.clock_writes:
            writers = self.absolute_writers.get((id(node), prop), [])
            mine = sum(1 for w in writers if w is m)
            for w in [m] * (mine - 1) + [w for w in writers if w is not m]:
                if w is m or not (self.before(w, g) or self.before(g, w)):
                    raise NotImplementedError(
                        f"{type(m).__name__} writes {_name(node)}'s {prop} on its lagged group's clock, a clip over "
                        f"the group's whole interval whatever its window, and {type(w).__name__} writes it too while "
                        "that interval lasts, where the engine holds one clip of a property at a time: play them one "
                        "after the other in a Succession or a Sequential, so each has its own interval")

    def _check_bends(self) -> None:
        """Refuses two animations that bend one outline at the same time (a wave, a homotopy), which the engine does by one
        clip at a time."""
        for (nid, prop), writers in self.absolute_writers.items():
            if prop != "geometry" or len(writers) < 2 or nid not in self.touched:
                continue
            node, its = self.touched[nid][0], list({id(w): w for w in writers}.values())
            for i, b in enumerate(its):
                for a in its[:i]:
                    if self.before(a, b) or self.before(b, a):
                        continue
                    spans = self._solved_pair(self._timed(a), self._timed(b))
                    if spans is None or max(s for s, _ in spans) >= min(e for _, e in spans):
                        continue
                    raise DiagnosticError(
                        "PROPERTY_CONFLICT", f"{_written(a)} and {_written(b)} bend the outline of {_name(node)} at once, and one "
                        "outline is bent by one at a time.", *b.site[:2], fix=f"{self.put_in_order(a, b)}. Or make the two one, "
                        "`P.Homotopy(lambda x, y, z, t: ..., mob)`, whose function does both.")

    def _assign_during(self) -> None:
        """Each animation's own interval (`Animation.during`), before any is asked anything."""
        # A compile result, not an edit to a played animation's parameters.
        for it in self.items:
            if isinstance(it, Animation):
                vars(it)["during"] = None
        for a, iv in self.leaves:
            vars(a)["during"] = iv
        for *_, a, iv in self.remapped:
            vars(a)["during"] = iv
        for a, iv in self.member_clips:
            vars(a)["during"] = iv

    def _clip_written(self, node: Node, prop: str, by: tuple, end, begin=_current) -> tuple:
        """Records a clip written on `node.prop` for `held`: the leaf it is written over,
        its authors, `end(current) -> components` (None where its end is not known at
        compile), and `begin(current)`, the value it starts from (the current value by
        default; a tween's under its rate; None where it is not known: an additive tween's)."""
        record = self.current, tuple(by) or (self.current,), end, begin
        self.written.setdefault((id(node), prop), []).append(record)
        return record

    # -- what an animation's hooks ask (`Animation._plan`, `Animation._check`) ------------
    def _hooks(self, name: str) -> None:
        """Asks every animation of the tree, each lagged group and each of its members, in
        authored order, its hook `name` with this compiler."""
        if name == "_plan":
            self._planned: set[int] = set()
        for it in self.items:
            if isinstance(it, Animation):
                self.plan(it) if name == "_plan" else getattr(it, name)(self)

    def plan(self, item) -> None:
        """`item`'s `_plan`, once: at its turn, or when one listed before it but played after it
        needs what it gives (`Lens._version`). Nothing before the plans begin (`_hooks`)."""
        planned = self.__dict__.get("_planned")
        if planned is None or id(item) in planned:
            return
        planned.add(id(item))
        if "_placements" in vars(item):
            vars(item)["_compiler"] = self  # which says how what it puts back is written (`mobject.pose`), until `wire` ends
        if item.__dict__.get("_deferred"):
            self.lens.prepare(item)
        item._plan(self)

    def _updaters(self, name: str) -> None:
        """Hands the updater emitter every handle the scene and its timeline reach, in
        Manim's update order (`reachable`: the scene's handles in `scene.mobjects` order,
        each after the values that belong to it and before its members), once per compile per phase, through the handle class's
        hook `name` (`Mobject._plan_updaters`, before the leaves' clips are written, where
        `stepped` and `live` are declared; `Mobject._emit_updaters`, after them, where
        `writers` is known). The SDK's hooks do nothing; the emitter fills them, so the
        timeline imports nothing of it."""
        from palladion.mobject.handle import Mobject
        from palladion.mobject.membership import reachable

        handles = self.__dict__.get("_reached")
        if handles is None:
            handles = reachable(list(self.s._handles) + self.s._effect_handles() + self.s._timeline_handles())
            known = {id(h) for h in handles}
            belongs = {id(t): (t, h) for h in reversed(handles) for t in h.trackers if id(t) not in known}
            if belongs:
                handles = list({id(m): m for h in handles for m in (*(t for t in h.trackers if id(t) in belongs), h)}.values())
            self.__dict__.update(_reached=handles, _belongs=belongs)
        getattr(Mobject, name)(self, list(handles))

    def _settle_forms(self) -> None:
        """Asks each handle the scene reaches that settles its form once the clips are
        written (`_settle_form(compiler)`: a NumberPlane picks its lattice or Manim's fixed
        lines, V7), once per compile, in `reachable` order, before presence reads the
        authored bases. The contract: `_settle_form` sets only base values of nodes the
        handle already owns (their visibility, their opacity, which of its existing children
        draw); it adds no node, writes no clip and changes no membership. It runs inside
        `wire`'s transaction, so what it sets goes with the compile."""
        from palladion.mobject.membership import reachable

        for h in reachable(list(self.s._handles) + self.s._timeline_handles()):
            settle = getattr(h, "_settle_form", None)
            if settle is not None:
                settle(self)

    def _check_following(self) -> None:
        """What the following numbers' slots refuse of the timeline, once every animation's
        `_check` has run and `writers` is known (`tex.changing.check_following`: a slot
        animated apart from its number, a per-glyph reveal a write of the value may
        precede). Every compile asks it: the writer may be any animation, step or clip."""
        from palladion.tex.changing import check_following

        check_following(self)

    def _check_conditioning(self) -> None:
        """The scene's generated requests' conditioning frames against the timeline (anchors
        placed, frames on the grid, no ring the structure proves): `generation`'s."""
        if getattr(self.s, "generated", None):
            from palladion.generation.generation import check_conditioning

            check_conditioning(self)

    def _write_generated(self) -> None:
        """The placed generated videos' records, in declaration order: `generation`'s."""
        if getattr(self.s, "generated", None):
            from palladion.generation.generation import write_records

            write_records(self)

    def before(self, a: Item, b: Item) -> bool:
        """Whether `a` ends no later than `b` starts: by the timeline's structure (`_before`),
        else by the solve this compile read, so an anchor (`b.at(a.end)`, two cues) orders two
        animations of one play as a Sequential does. A member of a lagged group is where its
        group is. Two instants on one frame are in no order but the structure's."""
        if self._before(a, b):
            return True
        if self._before(b, a) or self._holds(a, b) or self._holds(b, a):
            return False
        first, second = self._timed(a), self._timed(b)
        frames = None if first is second else self._solved_pair(first, second)
        return frames is not None and frames[0][1] <= frames[1][0] and frames[1][1] > frames[0][0]

    def no_later(self, a: Item, b: Item) -> bool:
        """Whether `a` is known to start no later than `b`: by the solve this compile read, or as two of one play."""
        first, second = self._timed(a), self._timed(b)
        if frames := None if first is second else self._solved_pair(first, second):
            return frames[0][0] <= frames[1][0]
        group = self.places[id(a)].parent
        return type(group) is Parallel and group is self.places[id(b)].parent and a._at is None and b._at is None

    def put_in_order(self, a: Item, b: Item) -> str:
        """What to write where `a` and `b` play at the same time and may not: a sentence for a
        refusal, with their times where the solve gave them."""
        spans = self._solved_pair(self._timed(a), self._timed(b))
        first, second, said = a, b, ""
        if spans is not None:
            f = self.core.frame / T.FLICKS_PER_SECOND
            said = "; ".join(f"{_written(x)} plays from {s * f:.2f} to {e * f:.2f} s"
                             for x, (s, e) in zip((a, b), spans)) + ". "
            if spans[1][0] < spans[0][0]:
                first, second = b, a
        return (f"{said}Put the two in a Sequential, in the order they should play, or write "
                f"`{_written(second)}.at(first.end)`, `first` being the {_written(first)}")

    def listed(self, item: Item) -> int:
        """Where the script writes `item` among the others."""
        places = self.__dict__.get("_listed")
        if places is None:
            places = self.__dict__["_listed"] = {id(x): i for i, x in enumerate(self.items)}
        return places.get(id(item), len(places))

    def _timed(self, item: Item) -> T.Interval | None:
        """`item`'s interval, or that of the innermost group holding it that has one."""
        while item is not None:
            iv = self.intervals.get(id(item))
            if iv is not None:
                return iv
            item = self.places[id(item)].parent
        return None

    def clock(self, item: Item) -> Clock:
        """The clock `item`'s own clips run on (`Clock`): for a member of a lagged group
        that writes clips of its own (its `_write_clips` is handed its own interval), the
        outermost group's, with the member's exact window on it; else `item`'s own
        interval, with the window (0, 1). Pass it as `during` to `warp` and `tween`; what is
        captured at its start is captured at `clock.interval`'s."""
        got = self.member_clock.get(id(item))
        if got is not None:
            return got
        iv = self.intervals[id(item)]
        flicks, f = self.fixed_flicks.get(id(iv)), self.core.frame
        return Clock(iv, frames=None if flicks is None or flicks % f else flicks // f)

    def may_change_during(self, node: Node, item: Item) -> bool:
        """Whether `node` may change while `item` plays, decided from the tree before any
        clip is written, conservatively: True when another animation the tree does not
        prove to end before `item` starts or to start after it ends carries `node`, or a
        node that draws it, among its subjects' families' nodes, or when a transform
        property of `node` or of a node that draws it follows an expression (`always`, a
        live read); else False. `item`'s own groups and members are not "another". For a
        member of a lagged group the window runs from the group's start, where its captured
        reads are taken (one clip of the group), to its end: every other member of the group
        counts, whatever its lag; a `Succession`'s member starts its own clip, after the one
        before it."""
        chain = []
        n = node
        while n is not None:
            chain.append(n)
            n = n.parent
        if any(p in _PLACE for x in chain for p in self.followed(x, item)):
            return True
        ids = {id(x) for x in chain}
        mine = set()  # item, the groups that hold it and the members it holds
        x = item
        while x is not None:
            mine.add(id(x))
            x = self.places[id(x)].parent
        subjects = self.__dict__.setdefault("_subject_ids", {})
        for other in self.items:
            if not isinstance(other, Animation) or id(other) in mine or self._holds(item, other) \
                    or self._before(other, item) or self._before(item, other):
                continue
            if id(other) not in subjects:
                subjects[id(other)] = {id(x) for x in other.subjects()}
            if subjects[id(other)] & ids:
                return True
        return False

    def _holds(self, outer: Item, inner: Item) -> bool:
        x = self.places[id(inner)].parent
        while x is not None:
            if x is outer:
                return True
            x = self.places[id(x)].parent
        return False

    def writers(self, node: Node, prop: str) -> list[Animation]:
        """The animations whose clips write `node.prop`, in the order they were emitted: a
        leaf's own, and of a lagged group's clip the members whose changes it composes.
        Known once every clip is written (in `Animation._check`); presence and paint order,
        written after, are not among them."""
        return list(dict.fromkeys(self.authors.get((id(node), prop), ())))

    def records(self, node: Node, prop: str) -> list:
        """What `node.prop` is made of in time, `(leaf, authors, end, begin)` each: the records of its clips
        (`_clip_written`), with those that overlap made one, also of those written so far while the compile still writes.
        What asks what a property holds goes by these."""
        records = self.written.get((id(node), prop), [])
        return (self.moves if prop in TRANSFORM else self.properties).as_one(self, node, prop, records)

    def recorded(self, node: Node, prop: str) -> bool:
        """Whether every clip on this property was recorded by the timeline,
        including clips written inside a group but not a raw core tween."""
        key = id(node), prop
        return len(node.clips(prop)) == len(self.written.get(key, ())) - self.bound.get(key, 0)

    def stepped_over(self, clip, clock, start, end, site) -> None:
        """An updater's clip runs from `start` to `end`, points of its schedule (`clock`)."""
        self.__dict__.setdefault("_stepped_over", {})[id(clip)] = clock, start, end, site

    def steps_about(self, node: Node, prop: str, at: Item) -> tuple[list, list] | None:
        """The updaters' clips on `node.prop` as `at` meets them (in `Animation._check`), `(clip, clock, end,
        site)` each: those that may run before it ends, and those that start after it. None where one runs all
        through it, so that the property is that updater's before, during and after."""
        from palladion.animation.schedule import _Pt

        met, after = [], []
        start, end = _Pt(at, "start"), _Pt(at, "end")
        for c in node.clips(prop):
            if (got := self.__dict__.get("_stepped_over", {}).get(id(c))) is None:
                continue
            clock, a, b, site = got
            if clock.le(end, a):
                after.append((c, clock, b, site))
            elif c.kind == "step" and clock.le(a, start) and clock.le(end, b):
                return None
            else:
                met.append((c, clock, b, site))
        return met, after

    def held_since(self, node: Node, prop: str, steps: list, *, at: Item) -> tuple[float, ...] | None:
        """`held`, where updaters' clips (`steps`, `steps_about`'s) come first: the number the clips after them
        leave whatever the updaters left; None where they do not say one."""
        from palladion.animation.schedule import _Pt

        recs = [(leaf, end) for leaf, by, end, _ in self.records(node, prop)
                if leaf is not at and by != (at,) and not self.before(at, leaf)]
        since = [r for r in recs if all(clock.le(b, _Pt(r[0], "start")) for _, clock, b, _ in steps)]
        # not `sort`, which empties the list its key reads
        since = sorted(since, key=lambda r: sum(1 for o in since if o is not r and self.before(o[0], r[0])))
        chain = [*(r for r in recs if r not in since), *since, (at, None)]
        if not since or not all(self.before(r[0], since[0][0]) for r in chain[:-len(since) - 1]) or not all(
                a[0] is b[0] or self.before(a[0], b[0]) for a, b in zip(since, chain[-len(since):])):
            return None
        ends = []
        for value in (0.,), (1.,):  # whatever stood before
            value *= getattr(type(node), prop).components
            for _, end in since:
                try:
                    value = None if end is None else _numbers(end(value), len(value))
                except (TypeError, ValueError, AttributeError, ArithmeticError):
                    return None
                if value is None:
                    return None
            ends.append(value)
        return ends[0] if ends[0] == ends[1] else None

    def held(self, node: Node, prop: str, *, at: Item, base=_current,
             alongside: tuple = (), beyond: int = 0, frame: int | None = None) -> tuple[float, ...] | None:
        """The components `node.prop` holds when `at` starts, read from the clips written
        (in `Animation._check`): the base, then the end of each clip that ends
        before `at` starts (`before`), in that order. None when that is not a number known at compile:
        an expression, a clip in no order against `at` or against another one
        before it, a clip whose end is not a number (a spring, an additive tween, a value
        reading the engine's state), or a clip on the property this compile did not write.
        `beyond` such clips are known to come after `at`.
        `at`'s own clips (and a group's clip `at` alone writes) are not before it, nor are
        those of the leaves `alongside`, which the tree proves start with `at`, when they
        last (a warp's capture leaves those out; one of no length it takes). `frame`: the one on which `at` starts,
        where that is known: a clip that begins on a later one has no part in it, and clips go by their own frames where
        the animations that wrote them overlap (one is cut short where the other begins).
        A caller whose starting value is not the node's authoring default passes its `base`."""
        written, p = self.written.get((id(node), prop), []), getattr(type(node), prop)
        clips = node.clips(prop)
        if len(clips) != len(written) + beyond:  # a clip this compile did not write
            return None
        if (recs := self.records(node, prop)) is not written:  # some of them are one, or have nothing to say here
            of = {id(r): clip for r, clip in zip(written, clips)}
            clips = [of.get(id(r)) for r in recs]
        first = value = _numbers(node.base(prop) if base is _current else base, p.components)
        if value is None:
            return None
        # What the first records come to, as an earlier question found it, where they are all before `at` again.
        kept, done = self.__dict__.setdefault("_held_first", {}), 0
        if (got := kept.get((id(node), prop))) is not None and got[0] == first and recs[:len(got[1])] == got[1] and (
                self.before(got[2], at) or None not in (frame, got[4]) and got[4][0] < frame >= got[4][1]):
            done, value = len(got[1]), got[3]
        before = []
        own = (at, *alongside)
        solved, spans = None if frame is None else self.__dict__.get("_solved"), {}
        for k, (leaf, by, end, _) in enumerate(recs[done:], done):
            clip, during = clips[k], clips[k].interval if clips[k] is not None else self._timed(leaf)
            spans[k] = span = solved and self._interval_frames(during, solved)
            if span is not None and span[0] > frame:
                continue
            if span is not None and span[0] < frame >= span[1]:
                before.append((k, leaf, end))
                continue
            if alongside and clip is not None and during.max == 0 and (any(leaf is x for x in own) or
                                                                      all(any(b is x for x in own) for b in by)):
                return None  # in force at the instant the capture is taken: not proved
            if leaf is at or by == (at,) or (alongside and (any(leaf is x for x in own) or
                                                            all(any(b is x for x in own) for b in by))):
                continue
            if self.before(leaf, at):
                before.append((k, leaf, end))
            elif not self.before(at, leaf) and (prop in TRANSFORM or not self.returns.after(leaf, at)):
                return None

        def ordered(a, b) -> bool:
            (i, x, _), (j, y, _) = a, b
            s, t = spans[i], spans[j]
            return x is y or (s[1] <= t[0] and s != t if s and t else self.before(x, y))

        before.sort(key=cmp_to_key(lambda a, b: 0 if a[1] is b[1] else -1 if ordered(a, b) else 1))
        if done and before:
            spans[-1] = got[4]
        chain = [*([(-1, got[2], None)] if done else ()), *before]
        if any(not ordered(a, b) for a, b in zip(chain, chain[1:])):  # two in no order
            return None

        def left(end, stood):
            """What a clip leaves of `stood`; of None, what is not known, where that has no part in it."""
            try:
                ends = [_numbers(end(x), p.components) for x in ([stood] if stood is not None else
                                                                 [(0.,) * p.components, (1.,) * p.components])]
            except (TypeError, ValueError, AttributeError, ArithmeticError):
                return None  # a value that needs the engine's state, not numbers
            return ends[0] if ends[0] == ends[-1] else None

        whole = sorted(k for k, *_ in before) == [*range(done, done + len(before))]
        for k, _, end in before:
            if clips[k] is not None and (clips[k].additive or clips[k].release):  # what it adds goes on, or goes when it ends
                if end is None or (value := value and left(end, value)) is None:
                    return None
            else:
                value = None if end is None else left(end, value)
        if whole and before and value is not None:
            kept[id(node), prop] = first, recs[:done + len(before)], before[-1][1], value, spans[before[-1][0]]
        return value

    def beside(self, node: Node, prop: str, *, at: Item) -> list[tuple[tuple, tuple | None, tuple | None]]:
        """The clips written on `node.prop` that the tree orders neither before nor after
        `at` (in `Animation._check`): each as `(authors, start, end)`, the components it
        starts from (`held` at its leaf) and those it ends on, each None where that is not
        a number known at compile: each end as the clip writes it (a tween's under its rate),
        from the value held when it starts where it reads that. A clip that starts no earlier than
        `at` is still at its start as `at` starts, and that is both its ends here. `at`'s own clips
        are not among them."""
        out = []
        components = getattr(type(node), prop).components

        def known(f, cur):  # an end that does not read the current value is known without it
            if f is None:
                return None
            try:
                return _numbers(f(cur), components)
            except (TypeError, ValueError, AttributeError, ArithmeticError):
                return None  # a value that needs the engine's state, or the current value that is not known

        for leaf, by, end, begin in self.records(node, prop):
            if leaf is at or by == (at,) or self.before(leaf, at) or self.before(at, leaf):
                continue
            cur = self.held(node, prop, at=leaf)
            first = known(begin, cur)
            out.append((by, first, first if self.no_later(at, leaf) else known(end, cur)))
        return out

    def _touch(self, node: Node) -> None:
        if id(node) not in self.touched or _at_line(self.touched[id(node)][1]):
            self.touched[id(node)] = node, self.current
        self._enroll(node)

    def _enroll(self, node: Node) -> None:
        """Before a clip is written on `node`: its tree joins the transaction (`Scene.enroll`),
        so what the compile writes there goes when the wire is done: a node only the
        compile's own clips reach, which `outside()` could not list before they were
        written. A tree the transaction holds already is left as it is."""
        top = node
        while top.parent is not None:
            top = top.parent
        self.core.enroll(top)

    def _wrote(self, node: Node, prop: str, by: tuple = (), additive: bool = False) -> None:
        """Who writes a node's property."""
        if "_follows" in node.__dict__ and prop in TRANSFORM:
            stepped.refuse_joint(node, (by or (self.current,))[0])
        self.leaf_writers.setdefault((id(node), prop), []).append(self.current)
        if not additive:
            self.absolute_writers.setdefault((id(node), prop), []).append(self.current)
        self.authors.setdefault((id(node), prop), []).extend(by or (self.current,))

    def _check_member_targets(self) -> None:
        """Refuses a `.animate` chain that edits the members of a layout container which a
        chain before it in the timeline's order (Manim's statements) adopts into or releases
        from it: each chain is written before any of them runs, so it holds the members as
        they were, where Manim's target copy, made when its statement runs, holds those the
        earlier one left. A chain beside it (Parallel: one statement) holds them as they
        were in Manim too."""
        changers = [a for a in self.items if getattr(a, "_layout_calls", None) and a._changes_members()]
        for a in changers:
            container = a.mobjects[0]
            for b in self.items:
                if b is a or not hasattr(b, "_edits_members_of") or not self._before(a, b):
                    continue
                if b._edits_members_of(container):
                    where = f" (at {a.site[0]}:{a.site[1]})" if a.site[1] > 0 else ""
                    raise NotImplementedError(
                        f"{b!r} edits the members of {container!r}, whose members {a!r}{where} changes before it: "
                        "a chain is written before any animation runs, so it holds the members as they were, where "
                        "Manim's would hold those the earlier chain left. Put the edit in the adopting chain "
                        "(`container.animate.add(x).set_opacity(...)`), or address the member directly "
                        "(`x.animate.set_opacity(...)`)")

    def _before(self, a: Item, b: Item) -> bool:
        """Whether `a` ends before `b` begins by the timeline's structure alone: their
        nearest common item is a Sequential or Succession, and `a`'s branch is listed
        before `b`'s."""
        paths = self.__dict__.setdefault("_paths", {})

        def path(item):  # (item, its index in its parent), from the root down
            got = paths.get(id(item))
            if got is None:
                out, x = [], item
                while x is not None:
                    place = self.places[id(x)]
                    out.append((x, place.index))
                    x = place.parent
                got = paths[id(item)] = out[::-1]
            return got

        pa, pb = path(a), path(b)
        k = 0
        while k + 1 < min(len(pa), len(pb)) and pa[k + 1][0] is pb[k + 1][0]:
            k += 1
        if k + 1 >= len(pa) or k + 1 >= len(pb):
            return False  # one holds the other
        common = pa[k][0]
        return isinstance(common, (Sequential, Succession)) and pa[k + 1][1] < pb[k + 1][1]

    def _emit_base_warps(self) -> None:
        """A typeset node's control-point edits before the timeline (`apply_function`,
        `make_smooth`; `Typeset._base_warp_entry`), as one warp clip of length 0 at the
        scene's first instant: the outline drawn from the first frame is the edited one,
        and a clip that starts there (a `Homotopy`) starts from it. An equation drawn by
        its glyph nodes has the warp on each glyph, Manim's members."""
        from palladion.core import Glyph
        from palladion.mobject.membership import reachable

        work = []
        for h in reachable(list(self.s._handles) + self.s._timeline_handles()):
            got = getattr(h, "_base_warp_scene", None)
            got = got() if got is not None else None
            if got is not None:
                glyphs = [c for c in h.node.children if isinstance(c, Glyph)]
                work.append((glyphs or [h.node], *got, h._base_warp_site))
        if not work:
            return
        site = work[0][3]  # the first edit's line, never the compile's caller's: the package is the scene's alone
        start = self.core.beat(0, label="the edits of outlines before the timeline", site=site)
        root = self.core.timeline
        self.core.timeline = start if root is None else self.core.par(start, root, label="the scene", site=site)
        for nodes, fn, smooth, site in work:
            for node in nodes:
                self._exprs(node.warp(fn, during=start, smooth_handles=smooth, site=site))

    def _exprs(self, clip):
        if self.only is not None:
            return clip  # read where the frame reaches it (`oneframe.py`)
        for v in (clip.start, clip.end, clip.expr, (clip.rate,)):
            if isinstance(v, tuple):
                self.extra_exprs.extend(x for x in v if isinstance(x, Expr))
        return clip

    def _new_run(self) -> int:
        self.runs += 1
        return self.runs

    def _emit_folded(self, g, run: list, changes: dict) -> None:
        """Members `run` ((index, member, its interval), in member order) of Succession `g`
        whose windows close on one frame: per node and property, one step on the interval
        of the last member that writes it, its value each writer's finish in member order
        from the value before (Manim's `finish()` of each, in turn); a property one member
        writes is its own. A step whose value reads captured state is refused
        (`_refuse_read_in_fold`)."""
        writers: dict[tuple, list] = {}
        for index, a, iv in run:
            for c in changes[id(a)]:
                if not c.silent:
                    writers.setdefault((id(c.node), c.prop), []).append((index, a, iv, c))
        for ws in writers.values():
            _, a, iv, last = ws[-1]
            finishes = [_finish_of(c) for *_, c in ws]

            def composed(cur, finishes=finishes):
                for fin in finishes:
                    cur = tuple(fin(cur))
                return cur

            self._refuse_read_in_fold(g, run, ws)
            self.current = a
            self.change(Change(last.node, last.prop, lambda p, cur, fn=composed: fn(cur), finish=composed,
                               stretches=any(c.stretches for *_, c in ws), from_scene=any(c.from_scene for *_, c in ws),
                               chain=last.chain if all(c.chain is last.chain for *_, c in ws) else None,
                               deepens=any(c.deepens for *_, c in ws), rigid=any(c.rigid for *_, c in ws),
                               level=all(c.level for *_, c in ws), places=last.places, keeps=last.keeps,
                               by=tuple(dict.fromkeys(m for _, x, _, c in ws for m in (c.by or (x,))))), iv)
        self.current = None

    def _refuse_read_in_fold(self, g, run: list, ws: list) -> None:
        """Refuses the step of one property that a folded run writes (its writers `ws`,
        `(index, member, interval, change)` in member order) where the value it emits reads
        a node captured at the step's start (a box, a world transform, a property): the
        engine captures a step of no length after every step at its instant, where Manim's
        member reads what the members before it left, and which of the run's writes such a
        read depends on is the engine's to know. The value is composed as the step emits
        it, each finish from what the one before returned, and the member whose finish
        brings the read in is named. A finish that chains through the value before it (a
        relative edit) or is a constant folds."""
        from palladion import expr as X
        from palladion.ir.schema_fb import ExprOp as Op

        def captured(values):
            stack, seen = [x for x in values if isinstance(x, X.Expr)], set()
            while stack:
                e = stack.pop()
                if id(e) in seen:
                    continue
                seen.add(id(e))
                if e.op == Op.Read and e.owner.captured:
                    return e.owner.node
                stack.extend(e.args)
            return None

        c0 = ws[0][3]
        cur = tuple(X.param(i) for i in range(getattr(type(c0.node), c0.prop).components))
        for index, a, _, c in ws:
            cur = tuple(_finish_of(c)(cur))
            node = captured(cur)
            if node is not None:
                raise NotImplementedError(
                    f"{g.key or 'Succession'}: members {run[0][0] + 1} to {run[-1][0] + 1} finish at one frame "
                    f"(Manim finishes them there in member order), and member {index + 1} ({type(a).__name__}) "
                    f"ends on a value that reads {_name(node)} captured when that step starts, which is not the "
                    "state the members before it leave. Write their edits as one `.animate` chain in member order "
                    "(`a.animate.shift(...).move_to(...)`), which reads each edit's result, or give the members "
                    "windows of their own (a lag_ratio of 1)")

    def emit_leaves(self) -> None:
        for a, _ in self.leaves:
            _rate_traces(a)
        for g, _, _, a, _ in self.remapped:
            _rate_traces(g)
            _rate_traces(a)
        self.__dict__["_leaves_emitting"] = True  # `live` is declared before this
        self.suspending = [pair for _, pair in self._suspending()]
        self._covered_holds: set[tuple] = set()  # (node id, property, holding item id) supplied by a writer
        steps = [((a,), lambda a=a, iv=iv: a.emit(self, iv)) for a, iv in self.leaves]
        changes = {}

        def asked() -> dict:  # each member once
            if not changes:
                changes.update((id(a), a.changes()) for *_, a, _ in self.remapped)
                for *_, a, _ in self.remapped:
                    self._record_changes(a, changes[id(a)])
            return changes

        def member(g, k, span, a, iv):
            for c in asked()[id(a)]:
                # it ends on its finish, not on the last sample of the group's clock
                self.change(replace(c, value=g.member_value(k, span, c), finish=_finish_of(c), tween=None,
                                    destination=None), iv)

        runs: dict[int, tuple] = {}
        for g, k, span, a, iv in self.remapped:
            if id(a) in self.fold_of:
                group, token, index = self.fold_of[id(a)]
                runs.setdefault(token, (group, []))[1].append((index, a, iv))
                continue
            steps.append(((a,), partial(member, g, k, span, a, iv)))
        for group, run in runs.values():
            steps.append((tuple(a for _, a, _ in run), lambda group=group, run=run: self._emit_folded(group, run, asked())))
        for a, iv in self.member_clips:  # a lagged group's member, on its own interval
            steps.append(((a,), lambda a=a, iv=iv: a._write_clips(self, iv)))
        for items, write in self._in_turn(steps):
            self.current = items[0]
            write()
        self.current = None

    def _in_turn(self, steps: list):
        """`steps`, `(items, what writes them)`, as listed, but for a move of what follows a value: that is written before
        any of the same object that the film plays after it, which is written by what the move left (`Maps.took_off`)."""
        def subjects(items) -> dict:
            return {id(n): n for a in items for n in type(a).subjects(a)}  # an author's own may keep something else by that name

        def moves(items) -> set:
            todo, props = list(items), set()
            while todo:
                a = todo.pop()
                props.update(p for p in TRANSFORM if mapped.maps(a, p))
                todo.extend(getattr(a, "animations", ()))
            return {i for i, n in subjects(items).items() if any(resumes_binding(n, p) for p in props)} if props else set()

        play = {id(x): i for i, x in enumerate(self._root_children()[0])}  # each play of the root begins as the last is over

        def nth(items) -> int:
            return play.get(id(self.root_child(items[0])), 0)

        live = sorted(((nth(items), k, items, of) for k, (items, _) in enumerate(steps) if k and (of := moves(items))),
                      key=lambda x: x[:2], reverse=True)
        done = set()

        def write(k):
            if k in done:
                return
            done.add(k)
            while live and live[-1][1] in done:
                live.pop()
            items = steps[k][0]
            if live and live[-1][0] <= (here := nth(items)):
                its = subjects(items).keys()
                for _, j, first, of in list(itertools.takewhile(lambda x: x[0] <= here, reversed(live))):
                    if j not in done and of & its and any(self.before(x, a) for x in first for a in items):
                        yield from write(j)
            yield steps[k]

        for k in range(len(steps)):
            yield from write(k)


def _seconds(x) -> str:
    return f"{round(float(x), 6):g}"


def _sampled_group(g: Succession, k: int, a, exact: bool, f: int, first: int, last: int) -> str:
    """The refusal of member k of `g`, a group with intervals of its own that cannot be its
    own leaf (`succession`'s `own`): the measured facts of each cause that holds (the
    group's rate or run time maps its members' time; the member's window is not whole
    frames; or, its window whole frames, the group hands it control at another frame than
    its time gives, `first` to `last` on the group's clock, as under a lag_ratio below 1),
    then the one remedy."""
    s, e = g.timings[k]
    fps = Fraction(T.FLICKS_PER_SECOND, f)
    facts = []
    if not exact:
        rate = None if g._linear() else getattr(g.rate_func, "__name__", None)
        mapped = [] if g._linear() else ["a rate other than linear" if rate in (None, "<lambda>") else f"the rate {rate}"]
        if T.to_flicks(g.run_time) != T.to_flicks(g.max_end_time):
            mapped.append(f"a run time of {_seconds(g.run_time)} s where its members total "
                          f"{_seconds(g.max_end_time)} s")
        facts.append(f"in a Succession whose rate or run time maps its members' time ({' and '.join(mapped)})")
    length, start = T.to_flicks(e) - T.to_flicks(s), T.to_flicks(s)
    if length % f or start % f:
        n = f"{_seconds(Fraction(length, f))} frames"
        at = f" from frame {_seconds(Fraction(start, f))}" if start % f else ""
        window = f"not whole frames ({n}{at} at {_seconds(fps)} fps)"
        facts.append(f"and its window there is {window}" if facts else f"whose window in the Succession is {window}")
    elif exact and (start, length) != (first * f, (last - first) * f):
        facts.append(f"whose window in the Succession runs frames {first} to {last} where its members' times give "
                     f"{start // f} to {(start + length) // f}")
    assert facts, f"member {k + 1} of {g.key or 'Succession'} is refused with no cause"
    where = f" at {a.site[0]}:{a.site[1]}" if getattr(a, "site", None) and a.site[1] > 0 else ""
    return (f"{g.key or 'Succession'}: {type(a).__name__}{where} is a group with intervals of its own "
            f"{', '.join(facts)}, which Manim samples frame by frame: write the Succession as a Sequential.")


def _proved_frames(root, frame: int) -> dict:
    """The windows route's frames (`Compiler.solved_frame` with no solver): `id(item) ->
    ((lo, hi), (hi_lo, hi_hi))`, each edge's window of frames from the scene's start, for
    every item whose edge the tree alone places, as `scenelist._windows` proves a timed
    `Parallel`'s from its start. Only a tree with no anchor, no `.until` and no empty
    group anywhere (`scenelist._pinned`: nothing the solve holds a group for) is proved;
    in it, plain `Sequential`s and `Parallel`s place their children, and an item of a
    fixed length (no narration) ends a length later. An edge after anything else (an
    elastic item, a narration) is not proved, and nothing inside a lagged group is; nor is
    the end of a group that places members on intervals of its own (`_placed_inside`), or
    any edge after it."""
    from palladion.narration.narration import Narration

    from .scenelist import _frames, _pinned, _plain

    out: dict = {}
    if root is None or _pinned(root):
        return out

    def walk(it, lo, hi):
        """Places `it` at [lo, hi] (None: not proved); returns its end's window or None."""
        it = played(it)
        start = (lo, hi) if lo is not None else (None, None)
        if isinstance(it, (Sequential, Parallel)) and not _plain(it):
            out[id(it)] = (start, (None, None))
            return None
        if isinstance(it, Sequential):
            cur = (lo, hi)
            for c in it.items:
                cur = walk(c, *cur) if cur is not None else walk(c, None, None)
            end = cur
        elif isinstance(it, Parallel):
            ends = [walk(c, lo, hi) for c in it.items]
            end = None if lo is None or any(e is None for e in ends) else \
                (max((e[0] for e in ends), default=lo), max((e[1] for e in ends), default=hi))
        elif isinstance(it, Animation) and not isinstance(it, Narration) and it.length[0] == "fixed" \
                and lo is not None and not _placed_inside(it):
            a, b = _frames(it.length[1], frame)
            end = (lo + a, hi + b)
        else:
            end = None
        out[id(it)] = (start, end if end is not None else (None, None))
        return end

    root_ = played(root)
    walk(root_, 0, 0)
    return out


def _placed_inside(a) -> bool:
    """Whether the compile places members of `a` on intervals of their own (a `Succession`,
    or a group whose `_branches` are any), each rounded to the frame grid where it starts:
    the group's end is then theirs, which its nominal length need not give (a lag of 1.5
    frames rounds to 2)."""
    if isinstance(a, Succession):
        return True
    if not isinstance(a, AnimationGroup):
        return False
    try:
        return bool(a._branches())
    except NotImplementedError:
        return True  # refused where the compile places it

def _needs_solve(root) -> bool:
    """Whether the scene-list model has something only solved frames order (the solve
    page's B6): a `Parallel` whose plays the model takes as two or more (`scenelist.
    from_timeline`: leaves of one fixed length with no anchor are one play, a narration or
    a call between plays none), so its branches must be related; or one whose leaves are
    all one play of several, whose clean-up sits on the `Parallel` only where the solve
    ends both on one frame (`listpresence._together`); or a group with members on intervals
    of their own beside others, whose leaves the tree leaves unordered (`_gap`)."""
    from palladion.narration.narration import Narration

    from .scenelist import _no_play

    def plays(it) -> bool:
        it = played(it)
        if _no_play(it) or isinstance(it, Narration):
            return False
        if isinstance(it, (Sequential, Parallel)):
            return any(plays(c) for c in it.items)
        return isinstance(it, Animation)

    stack = [root] if root is not None else []
    while stack:
        it = played(stack.pop())
        if isinstance(it, AnimationGroup):
            # members on intervals of their own (`_branches`: a Succession, a member writing
            # clips of its own) beside other members: their leaves are unordered by the tree,
            # and a suspension cluster across them (`_gap`) spans their solved frames
            members = [a for a in it._played() if not _no_play(a)]
            if not isinstance(it, Succession) and len(members) > 1:
                try:
                    if it._branches():
                        return True
                except NotImplementedError:
                    pass  # refused where the compile places the group
            stack.extend(members)
            continue
        if isinstance(it, Parallel):
            lengths, merged, other = {}, 0, 0
            for c in it.items:
                c = played(c)
                if _no_play(c):
                    continue
                if isinstance(c, Animation) and c._at is None and c._until is None and c.length[0] == "fixed":
                    lengths[c.length[1]] = lengths.get(c.length[1], 0) + 1
                elif plays(c):
                    other += 1
            merged = sum(1 for n in lengths.values() if n > 1)
            if len(lengths) + other > 1 or merged:
                return True
        if isinstance(it, (Sequential, Parallel)):
            stack.extend(it.items)
    return False


def _values(v) -> list:
    """The expressions among a clip's values (an expression, or components of one: a
    tuple, a list, an array)."""
    import numpy as np

    if isinstance(v, (tuple, list, np.ndarray)):
        return [x for c in (v.reshape(-1) if isinstance(v, np.ndarray) else v) for x in _values(c)]
    return [v] if isinstance(v, X.Expr) else []


def _trivial(clock: Clock) -> bool:
    """Whether `clock`'s progress is the animation's own (no window)."""
    return (clock.start, clock.end) == (0, 1)


def _on(clock: Clock, fn):
    """`fn(p, x, y)` of the animation's progress, as a map of `clock`'s progress."""
    if _trivial(clock):
        return fn
    return lambda p, x, y: fn(clock.progress(p), x, y)


def _rate_on(clock: Clock, rate):
    """A tween's rate of the animation's progress (None: linear), as a rate of `clock`'s."""
    if _trivial(clock):
        return rate
    if rate is None:
        return clock.progress
    return lambda p: rate(clock.progress(p))


def _draws_nothing(node: Node) -> bool:
    """Whether `node` draws nothing and holds nothing at any instant: a path of no control
    points (its points are fixed at build; a clip never adds one) with no children (a
    handle's `VMobject()` with no points, a Table's dummy corner). Manim interpolates such a
    mobject to no effect, so the compile writes nothing on it: no clip, and it is not an
    object the animation acts on (`never_on_screen`). A read of one of its properties sees
    its base (a named difference: Manim's colour of it changes, which draws nothing)."""
    if isinstance(node, trails.TraceNode):  # its line is drawn under it, at the compile
        return False
    return isinstance(node, (Path, ExprPath)) and len(node.points) == 0 and not node.children and not node.drawings


def _tween_end(start, end, rate, prop: str):
    """`end(current)` of a tween clip: where the engine holds it, its value at its rate's end,
    `start + (end - start) · rate(1)` (`start` FROM_CURRENT reads the current value; no rate
    is linear). A turn (`rotation`) that stops short of its target is the engine's slerp,
    not that blend: not known here (a TypeError, which `held` reads as None)."""
    return _tween_at(start, end, rate, prop, 1.0)


def _tween_at(start, end, rate, prop: str, p: float):
    """`value(current)` of a tween clip at linear progress `p` (0 or 1): `start + (end -
    start) · rate(p)`, as `_tween_end` reads its end; a turn is known only where the rate is
    at one of its ends (0 or 1)."""
    def at(cur):
        if rate is None:
            r = p
        else:
            got = _numbers(rate(p), 1)
            if got is None:
                raise TypeError("a rate whose value there is not a number at compile")
            r = got[0]
        s = cur if isinstance(start, FromCurrent) else start
        s, e = (tuple(v) if isinstance(v, tuple) else (v,) for v in (s, end))
        if prop == "rotation":
            if r == 0.0:
                return s
            if r != 1.0:
                raise TypeError("a turn stopped short of its target is a slerp")
            return _turn_end(s, e)
        if r == 1.0:
            return e
        if r == 0.0:
            return s
        return tuple(a + (b - a) * r for a, b in zip(s, e, strict=True))

    return at


def _turn_end(start, end) -> tuple:
    """Where the evaluator holds a turn's tween at its end: the target normalized (the
    identity for one of no length), on the shortest arc from the start (the negated
    quaternion where the two lie more than a half turn apart: the same turn)."""
    s, e = _numbers(start, 4), _numbers(end, 4)
    if s is None or e is None:
        raise TypeError("a turn between values that are not numbers at the compile")  # held: None
    s, e = unit_quaternion(s), unit_quaternion(e)
    return tuple(0.0 - c for c in e) if sum(a * b for a, b in zip(s, e, strict=True)) < 0 else e


def _numbers(v, components: int) -> tuple[float, ...] | None:
    """A property's value as its components when each is a number, else None."""
    from palladion.expr import Expr

    items = tuple(v) if isinstance(v, tuple) else (v,)
    out = []
    for x in items:
        if isinstance(x, Expr):
            if x.op != ExprOp.Const:
                return None
            x = x.value
        if isinstance(x, bool) or not isinstance(x, (int, float)):
            return None
        out.append(float(x))
    return tuple(out) if len(out) == components else None


def _one_chain(a: object, b: object) -> bool:
    """Whether two changes came from one `.animate` chain (`Change.chain`), wherever they sit."""
    return a is not None and a is b


def _clusters(xs: list, linked) -> list[list]:
    """`xs` split into the connected groups of `linked`, each in the order of `xs`."""
    groups: list[list] = []
    for x in xs:
        joined = [g for g in groups if any(linked(x, y) for y in g)]
        merged = [y for g in joined for y in g] + [x]
        groups = [g for g in groups if not any(g is j for j in joined)] + [merged]
    return [sorted(g, key=lambda y: next(i for i, z in enumerate(xs) if z is y)) for g in groups]


_GRADIENTS = (NodeKind.LinearGradient, NodeKind.RadialGradient, NodeKind.GradientStop, NodeKind.ImagePaint)


def resumes_binding(node: Node, prop: str) -> bool:
    """Whether this channel has a binding for the writer to respect.

    A transform maps it; a temporary override releases it. Tracker
    assignments instead take over from their driver.
    """
    if prop == "z_index" or prop == "value" and node.takes_over:
        return False
    if node.KIND in _GRADIENTS:  # one paint, which follows a value where a number of it does
        from palladion.paint.node import whole

        return any(_followed(n) for n in whole(node))
    return _follows(node, prop) or (prop == "geometry" and _function_follows(node))


def _follows(node: Node, prop: str) -> bool:
    """Whether `node.prop`'s authored value follows an expression of live state (`always`,
    a `live` read, the scene's time): what Manim keeps by an
    updater. A path's `geometry` follows one when its control points do (an expression
    path's points)."""
    if prop == "geometry":
        v = getattr(node, "points", None)
        v = v if isinstance(v, tuple) else ()
    else:
        v = node.stored(prop)  # None: not stated, so numbers
        v = v if isinstance(v, tuple) else (v,)
    exprs = [x for x in v if isinstance(x, Expr)]
    return bool(exprs) and _reads_live(exprs)


def _function_follows(node: Node) -> bool:
    """Whether `node` is drawn from a function (a traced curve, or a surface of one) whose
    components read live state: what Manim keeps by an updater that
    redraws it (`always_redraw`). Not a followed property (`_follows`): the freeze does not
    hold it, and its suspension is the following-function refusal's."""
    from palladion.core.nodes import ParametricCurve, Surface
    from palladion.expr import Expr

    from .composition import _reads_live

    if not isinstance(node, (ParametricCurve, Surface)) or getattr(node, "components", None) is None:
        return False
    exprs = [x for x in node.components if isinstance(x, Expr)]
    return bool(exprs) and _reads_live(exprs)


def _followed(node: Node) -> list[str]:
    """The animatable properties of `node` that follow an expression, by name; a path's
    points that follow one among them, as `geometry` (an expression path's), which the
    freeze holds by an identity warp (`_held_point`), so a frozen object is held whole."""
    live = {k for k, es in node.authored_exprs() if _reads_live(es)}
    if isinstance(getattr(type(node), "geometry", None), Prop) and _follows(node, "geometry"):
        live.add("geometry")
    if len(live) < 2:
        return list(live)
    names = [k for cls in type(node).__mro__ for k, v in vars(cls).items() if isinstance(v, Prop)]
    return [k for k in dict.fromkeys(names) if k in live]


def _function_reads(node: Node) -> list[str]:
    """What a function curve's or surface's components read, as a refusal names it: each object's
    property, place or box it reads directly, and the scene's time, in the order first met."""
    from palladion.core.nodes import Prop
    from palladion.expr import Op

    out: list[str] = []
    stack, seen = list(reversed([c for c in node.components if hasattr(c, "op")])), set()
    while stack:
        x = stack.pop()
        if id(x) in seen:
            continue
        seen.add(id(x))
        if x.op == Op.Time:
            got = "the scene's time"
        elif x.op == Op.Read:
            t = x.owner
            if t.channel == "property":
                prop = next((k for cls in type(t.node).__mro__ for k, v in vars(cls).items()
                             if isinstance(v, Prop) and v.pid == t.property), "a property")
                got = f"the {prop} of {_name(t.node)}"
            else:
                got = f"the {'place' if t.channel == 'world' else 'box'} of {_name(t.node)}"
        else:
            stack.extend(reversed(x.args))
            continue
        if got not in out:
            out.append(got)
    return out or ["what it reads"]


_PLACE = frozenset(PLACING)


def _bends_at_its_end(warp) -> bool:
    """Whether a warp leaves points elsewhere than it found them."""
    some = mapped._Some(0)
    end = mapped._numbers(warp.expr, lambda e: 1. if e.op == X.Op.Param and e.index == 0 else some.leaf(e))
    return bool(mapped._apart(end, [some.leaf(X.param(i)) for i in (1, 2)]).any())


class PaintComesBackWarning(UserWarning):
    """An animation sets a paint, or bends an outline, that follows a value, which shows again when the animation ends."""


class PointsNotHeldWarning(UserWarning):
    """A path whose points follow an expression, left following under a play that animates
    it, where Manim keeps it frozen (`Compiler._frame_unproved` names why)."""


def _invertible_xy(m) -> bool:
    """Whether the x-y part of the linear part `m` (rows) can carry points there and back
    (path_ops.cpp `apply_warp` refuses a determinant of zero) without losing them: its smaller
    stretch, which |det| / its norm gives within a factor of √2, at least 1e-6. The trip
    through a translation loses a point's part along a smaller stretch to rounding (about
    2e-16 of the translation over the stretch), which shows once the frame opens again."""
    import math

    a, c, b, d = m[0][0], m[0][1], m[1][0], m[1][1]
    det, norm = a * d - b * c, math.sqrt(a * a + b * b + c * c + d * d)
    return math.isfinite(det) and math.isfinite(norm) and norm > 0 and abs(det) >= 1e-6 * norm


# What a read is computed from (cpp/eval/src/reads.cpp): a world transform its nodes' transform
# properties, a curve's sampling their linear part, a box also each node's path operations
# (`_moves_during`).
_PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")
_GEOMETRY_PROPS = ("trim_start", "trim_end", "dash_offset", "choice", "geometry")


def _held_point(p, x, y):
    """A warp's identity map: each point as the warp captured it at its start (package.fbs
    WarpClip), so the path is held there while the clip lasts."""
    return (x, y)


def _select_end(p, at_end, inside):
    from palladion.timeline.composition import _ge, _where

    return _where(_ge(p, 1.0), at_end, inside)


def _rate_traces(a: Item) -> None:
    """Refuses, naming the form to write, an animation (or a member of it) whose
    `rate_func` does not trace: a Python branch on its argument."""
    from palladion.expr import trace

    members = a._played() if isinstance(a, AnimationGroup) else getattr(a, "animations", ())
    for x in [a, *members]:  # the members as they play: a wrapper's stand-in, under the rate it gives
        rate = getattr(x, "rate_func", None)
        if rate is None:
            continue
        if x is not a:
            _rate_traces(x)
            continue
        try:
            trace(rate)
        except TypeError as e:
            name = getattr(rate, "__name__", repr(rate))
            where = f" (at {x.site[0]}:{x.site[1]})" if x.site[1] > 0 else ""
            raise TypeError(
                f"{type(x).__name__}{where}: its rate_func {name} does not trace: it branches on its argument (an "
                "`if`, a comparison, `min` or `max`), and the argument is an expression of progress, not a number. "
                "Write the branch with `where(condition, a, b)` (and `minimum`, `maximum`), which the engine "
                "evaluates. A rate function that cannot be traced will be sampled at build instead (C3 AD13's "
                f"`Sampled`, which C1 builds as K1.h) once that lands. ({e})") from None


def _line(item) -> str:
    """Where `item` was written, as a refusal names it."""
    site = getattr(item, "site", None)
    return f"{site[0]}:{site[1]}" if site is not None and site[1] > 0 else "an unknown line"


__all__ = ["Clock", "Compiler", "wire"]
_ = FROM_CURRENT, Hold
