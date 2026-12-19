"""The timeline's compile (C3 AD5, AD7; owner V3): the timeline tree to the core's
intervals, constraints, clips, presence steps and paint order, at the hand-over.

It runs inside the core's transaction (`Scene.compiling(also=...)`), writes the wire,
and rolls everything back, so the scene is left as it was and can be emitted again.
The solve is the build's. On the default clock the compile consults the same solver on
its timing table once the intervals and pins are written (`solve.solved_frames`, the
solve page's B1 and B3), where the scene-list model has a `Parallel` to order, and at its
end asserts that the later requirements moved no interval it read.

**Intervals.** A leaf is a beat of its length; `Sequential` and `Parallel` are the
core's groups; a lagged group (`AnimationGroup`, `LaggedStart`, `LaggedStartMap`) is
one leaf, and a `Succession` among its members a `Sequential` placed at the member's
offset, rounded to a frame; a `Succession` is a `Sequential` of its members. An item
that stands for what it holds (`Item._stands_for`) is compiled as its stand-in (`played`).

**Anchors.** `.at(point)` is a constraint from the anchor to the item's start,
`.until(point)` one to its end. In a `Sequential` (and in a `Parallel`, and at the
root) a pinned item is preceded by an implicit hold. The hold is a *group's* hold,
which the solve shortens first, so elastic content before it stretches, when the pin
cannot move: its anchor is a time or a cue of a narration placed so, or an item's point
fixed by such pins and fixed lengths, and nothing before the hold in its chain is
placed by an anchor that can move. Otherwise it is a free wait, so the hold pulls on
no anchor (the solve trades holds against lengths, and a hold an anchor could shorten
would move it). In a `Sequential` a pin then follows the item it names and never changes
that item. In a `Parallel` it can: a pinned sibling that ends later than the group's
named child (the child with the latest preferred end) holds the group's end, and an
elastic named child stretches to it (C1 FD6's fill rule): the pin lengthens that child,
even a pin to the child's own start.

**Presence and paint order** are `presence.py`'s.
"""

from __future__ import annotations

from dataclasses import dataclass
from fractions import Fraction
from functools import cached_property, cmp_to_key

from palladion import expr as X
from palladion.core import FROM_CURRENT, Node
from palladion.core.nodes import FromCurrent
from palladion.core import timing as T
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp

from .animation import _STAND_INS, Animation, Change, Hold, Item, Parallel, Sequential, TimePoint, Wait, played
from .composition import AnimationGroup, Succession, _finish_of, _written
from .replacements import _ACTIVE as _REPLACEMENTS
from .replacements import Replacements
from . import owners
from .clock_fallback import clock_only
from . import solve
from .presence import PresenceMixin, _Event, _name
from .presence import _site as _item_site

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
    `Compiler.warp` and `Compiler.tween` take one as `during` (a morph's progress clip is
    a tween of `morph_progress`; its `Morph` node is made `during=clock.interval`).

    Under `Scene(frame_clock="manim")` (F1, the frame-clock plan's B4) a play's leaf, or a
    lagged group, runs on its root child's frames: `interval` is the child's (the leaf's
    own where it spans the child), `frames` the child's count, and the clock's progress
    `p` is first taken to Manim's alpha, `p · scale` with `scale` = the child's length in
    seconds over the animation's run time, unclamped (the rate function clamps where its
    decorator does), and exactly 1 at `p` = 1 for a leaf (`snap`: Manim's `finish()`);
    `own` is then the animation's own interval, what presence and the freeze read. Under
    the default clock `scale` is None and `own` None."""

    interval: T.Interval
    start: Fraction = Fraction(0)
    end: Fraction = Fraction(1)
    frames: int | None = None  # the whole frames the authored length spans at the scene's rate; None where it is not whole
    scale: float | None = None  # F1: the child's length over the run time (math.inf for a run time of 0)
    snap: bool = False  # F1: alpha is 1 at progress 1 (a leaf's, never a group's)
    own: T.Interval | None = None  # F1: the animation's own interval, where `interval` is the child's
    member: bool = False  # F1: a group member's clock, whose progress Manim clips to [0, 1] (`progress`)

    def alpha(self, p):
        """Manim's alpha at the clock's progress `p` (F1; `p` itself without a scale)."""
        if self.scale is None:
            return p
        if self.scale == float("inf"):
            return 1.0
        from palladion import expr as X

        if isinstance(p, X.Expr):
            a = p * self.scale
            return X.where(X.eq(p, 1.0), 1.0, a) if self.snap else a
        return 1.0 if self.snap and p == 1 else p * self.scale

    def progress(self, p):
        """The animation's linear progress at the clock's progress `p` (an expression or a
        number): Manim's `clip((p - start) / (end - start), 0, 1)`; a window of no length
        is 0 before its start and 1 from it, as Manim's group finishes a member of no run
        time once begun. Under F1, of the clock's alpha (`alpha`)."""
        p = self.alpha(p)
        if (self.start, self.end) == (0, 1) and not (self.member and self.scale is not None):
            return p  # a leaf played alone keeps its unclipped alpha (Manim's `interpolate(t / run_time)`)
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


def wire(scene, arm=None, *, for_build: bool = False) -> bytes:
    """The scene's wire: the timeline compiled into its core scene, emitted, and rolled back.
    `arm`: which presence draws the scene (`presence.PresenceMixin.presence`); None, the
    default, is the scene-list model's (C3 AD17 stage C), the tree's where the model stops.
    `for_build`: the compile refuses where its order needs a solver and none answers
    (`Compiler.order_route` would be "windows"), and a build's wire is the model's arm's: on the
    tree's arms (the harnesses' reference, with no PLAY_READD_UNKNOWN) it raises once compiled."""
    token = _STAND_INS.set({})  # one stand-in per wrapper for the whole compile (`played`)
    view = scene.__dict__.get("_view")  # the camera's view group, before any hook may make it (`view.py`)
    replaced = None
    try:
        compiler = Compiler(scene, arm, for_build=for_build)
        replaced = _REPLACEMENTS.set(compiler.replacements)  # presence's one answer per item (`replacements`)
        core = scene.core
        made = scene.__dict__.get("_view")  # as the indexing left it: a hook may have made or set it
        with core.compiling(also=compiler.outside() + ([made] if made is not None else [])):
            compiler.compile()
            from .view import emit

            emit(scene, compiler)
            out = core.to_wire()
            compiler.check_solve(out)  # after presence and every other writer (the solve page's B3)
            compiler.__dict__["_compiled"] = True  # the table is rolled back from here: no solve to read
            raise _Rollback(out)
    except _Rollback as done:
        from . import listpresence

        if for_build and compiler.arm is not listpresence.MODEL:  # the tree's arms are the harnesses' reference
            raise ValueError(f"a build compiles on the model's arm, not {compiler.arm!r}: the tree's arms are the "
                             "reference the harnesses compare against, which draws what a build refuses "
                             "(PLAY_READD_UNKNOWN)") from None
        return done.wire
    finally:
        if replaced is not None:
            if "lens" in compiler.__dict__:
                compiler.lens.close()
            _REPLACEMENTS.reset(replaced)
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


def default_clock_remedy(scene) -> str:
    """The remedy of a refusal under Manim's frame clock that the exact clock serves, as the
    scene's author can apply it: dropping the clock they chose, or choosing the exact one
    where the play form took Manim's (`clock_fallback` names this where it cannot fall back)."""
    if getattr(scene, "_clock_given", True):
        return "Use the default clock: drop frame_clock=\"manim\""
    return "Use the exact clock: give Scene(frame_clock=\"exact\")"


class Compiler(PresenceMixin):
    def __init__(self, scene, arm=None, *, for_build: bool = False):
        from . import listpresence

        self.s, self.core = scene, scene.core
        self.arm = listpresence.MODEL if arm is None else arm  # the default: the model's arm (AD17 stage C)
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
        self.brief: set[int] = set()  # intervals of a fixed length that rounds to no frames
        self.instant_ivs: dict[int, object] = {}  # intervals of length 0: their start is their end
        self.fixed_flicks: dict[int, int] = {}  # interval id -> its fixed length in flicks (`beat`)
        self.predicates: dict[int, Node] = {}  # node id -> the tracker of its authored visibility predicate
        self.leaf_writers: dict[tuple, list] = {}  # (node id, property) -> the leaves whose clips write it
        self.absolute_writers: dict[tuple, list] = {}  # (node id, property) -> the leaves of its absolute clips
        self.authors: dict[tuple, list] = {}  # (node id, property) -> the animations that write it (`writers`)
        self.written_by: dict[int, dict] = {}  # animation id -> {node id: node} its clips write
        self.changes_of: dict[int, dict] = {}  # animation id -> {node id: node} its changes() named when emitted
        self.written: dict[tuple, list] = {}  # (node id, property) -> (leaf, authors, end, begin) per clip
        self.freezes: list = []  # (item, node, property, interval): a followed property its animation holds
        self.order = 0  # the timeline's order of events, for paint slots
        self.current: Item | None = None

    @cached_property
    def lens(self):
        from .lens import Lens

        return Lens(self)

    @property
    def owners(self) -> owners.Owners:
        """Per timeline item, which owners Manim's clean-up has written into by its start and
        what each holds then (`owners.py`): the timeline as authored, played once through
        Manim's scene lists. The compile makes it once the solve is read (`compile`, step
        4) for `owners.refuse` and the lens; asked of a compiler that has not
        compiled, it is made then, from the tree alone."""
        got = self.__dict__.get("_owners")
        if got is None:
            got = self.__dict__["_owners"] = owners.table(self)
        return got

    # -- the build's solve (the solve page; `solve.py`) -----------------------------------
    def _manim_clock(self) -> bool:
        """Whether the scene runs on Manim's frame clock (`frame_clock`), where no solve is
        asked (the solve page's B1)."""
        return self.frame_clock == "manim"

    def _will_solve(self) -> bool:
        """Whether step 3 reads a solve: the default clock, something only solved frames order
        (`_needs_solve`), and a solver to ask."""
        return not self._manim_clock() and _needs_solve(self.root_item) and solve.tool() is not None

    def _solve_now(self) -> None:
        """Step 3 of the compile on the default clock: the solve of the timing table as it
        stands, asked once, where the scene-list model has something only solved frames
        order (`_needs_solve`). Without a solver the model answers from the tree, as
        before the solve was asked (`solve.py`)."""
        if self._manim_clock() or not _needs_solve(self.root_item):
            return
        self.__dict__["_asked_solve"] = True
        got = self._read_solve(self.core.timing_wire)
        if got is not None:
            self.__dict__["_model_solved"] = {k: got.intervals[i] for k, i in self._interval_indices().items()}
        elif self.for_build:
            raise solve.NoSolverAnswered(solve.why_missing())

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
            return solve.solved_frames(wire() if callable(wire) else wire)
        except solve.SolverMissing:
            return None
        except solve.SolveRefused as e:
            if self.for_build and solve.unreadable(e):  # a solver that cannot read the wire answers nothing
                self.__dict__["_asked_solve"] = True
                raise solve.NoSolverAnswered(solve.why_missing(refused=e.code)) from e
            self.__dict__["_solve_refused"] = e.code
            raise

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
        read (no `Parallel` to order, Manim's frame clock, no solver, or not compiling)."""
        return self.__dict__.get("_model_solved")

    def _frames(self, need: bool = True):
        """The solve read in this compile (`solve.SolvedFrames`), read now from the table as
        it stands where step 3 asked none (the end check covers it as well). Without a
        solver: `solve.SolverMissing` where `need`, else None. Under Manim's frame clock no
        solve is read (the solve page's B1): None, as with no solver."""
        if self._manim_clock():
            if need:
                raise RuntimeError("internal: the solve is asked under Manim's frame clock, which reads none")
            return None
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
        returns the same solve. Under Manim's frame clock no solve is read (the solve page's
        B1), and it raises."""
        if self._manim_clock():
            raise NotImplementedError("require_solve under Manim's frame clock: no solve is read there; its frames "
                                      "are the frame clock's own arithmetic, which the frame-clock plan gives")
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
        step 3 of the compile on (the intervals and pins written), on the default clock;
        raises `solve.SolverMissing` where no solver is found."""
        if at not in ("start", "end"):
            raise ValueError(f"solved_frame: `at` is 'start' or 'end', not {at!r}")
        if self._manim_clock():  # no solve under it; no caller asks it there yet
            raise NotImplementedError("solved_frame under Manim's frame clock answers from its arithmetic times, "
                                      "which the frame-clock plan gives")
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
        k, trees, walked = 0, [root] + ([view] if view is not None else []), set()  # an expression many trees
        # share is walked once
        while k < len(trees) + len(out):  # each tree walked once, those its reads bring in after it
            tree = trees[k] if k < len(trees) else out[k - len(trees)]
            k += 1
            exprs = []
            for n in _subtree(tree):
                exprs.extend(_stated_exprs(n))
                for c in n.clips():
                    for v in (c.start, c.end, c.expr, c.rate, c.spring):
                        exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
            for r in _read_targets(exprs, walked):
                top_of(r.node)
        return out

    def _index(self, item: Item, parent: Item | None, index: int) -> None:
        stand = played(item)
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
        self.touched: dict[int, tuple] = {}  # node id -> (node, the animation that writes it)
        self.turners: dict[int, list] = {}  # node id -> the animations that turn it
        self.tilters: dict[int, list] = {}  # node id -> (node, animation, chain) that may turn it out of the plane
        self.stretchers: dict[int, list] = {}  # node id -> (node, animation) that stretch it unevenly
        self.deepeners: dict[int, list] = {}  # node id -> (animation, chain) that scale it unevenly in depth alone
        self.scene_turners: dict[int, list] = {}  # node id -> (animation, chain) that turn it from the scene's coordinates
        self.frame_turners: dict[int, list] = {}  # node id -> (animation, chain) that turn it
        self.frame_stretchers: dict[int, list] = {}  # node id -> (node, animation, chain) that stretch it unevenly
        self.extra_exprs: list = []  # expressions of the clips written, for the trackers they read
        if root is None:  # a still scene: what it reads must still be on it
            self._emit_base_warps()
            from palladion.mobject import constant_points

            constant_points.check(self)  # the live reads of points served as constant geometry (V3)
            self._settle_forms()
            self._check_conditioning()
            self.trackers()
            return
        # The solve page's B1: where the solve is read, the owners' table (the model's first
        # order question) and its refusal come after it (below); where none is read (nothing
        # to order, no solver, Manim's frame clock), they come first, as before the solve was
        # asked, so a refusal of the owners' table keeps its precedence over the intervals'.
        self.classify_sub_frame_plays()  # once, before the declaration pass on either route (presence)
        solving = self._will_solve()
        if self.for_build and not solving and not self._manim_clock() and _needs_solve(self.root_item):
            # a build whose order needs the solve, with no solver: refused before the owners'
            # table, which on the windows route could tell the author to change a valid scene
            self.__dict__["_asked_solve"] = True
            raise solve.NoSolverAnswered(solve.why_missing())
        if not solving:
            self.__dict__["_owners"] = owners.table(self)
            owners.refuse(self)
        self._check_frame_clock()
        self.present = self._present_now()
        if not solving:  # where a solve is read, the declaration pass follows it (B1's step 5, below)
            self._declare()
        self.leaves: list = []  # (animation, interval) whose emit writes its clips
        self.remapped: list = []  # a Succession's members under a rate function other than linear
        self.fold_of: dict[int, tuple] = {}  # a remapped member -> (Succession, its run, its index there)
        self.runs = 0  # runs of members finishing at one frame, numbered for the compile
        self.member_clips: list = []  # (member, its own interval): a lagged group's member that writes its own clips
        self.member_span: dict[int, tuple] = {}  # member id -> (first frame, end frame, the group's frames)
        self.member_clock: dict[int, Clock] = {}  # member id -> the outermost lagged group's clock, its window
        self.member_group: dict[int, AnimationGroup] = {}  # member id -> the outermost lagged group holding it
        self.clock_writes: list = []  # (node, property, member, its group): a clip on a lagged group's clock
        self.item_of: dict[int, Item] = {}  # core interval id -> the item it is
        self._f1_items: list = []  # (play, its own interval) whose clock F1 resolves (`_f1_resolve`)
        iv = self.item(root)
        root = played(root)
        if root._at is not None:
            iv = self.at(root, self.core.seq(self.hold(root), iv, label="hold", site=root.site))
        self.core.timeline = iv
        if self._f1_items:
            self._f1_resolve()
        if self.frame_clock == "manim":
            self._f1_cowrites()  # every root play, read on its own (not through `_f1_items`)
            self._f1_counts()
        self._emit_base_warps()
        for wid, stand in self.stood.items():  # a pin to a wrapper is one to its stand-in
            if id(stand) in self.intervals:
                self.intervals[wid] = self.intervals[id(stand)]
        self.pins()
        # The solve page's B1: on the default clock the solve of the table as it stands, then
        # the owners' table (the model's first order question) and its refusal.
        # Manim's frame clock asks no solve (`_will_solve`).
        self._solve_now()
        if solving:
            self.__dict__["_owners"] = owners.table(self)
            owners.refuse(self)
            self._declare()  # on the default clock no count waits on it (`frames` and `static` are the option's)
        self._assign_during()
        self._hooks("_plan")
        self._check_member_targets()
        self._write_generated()
        self._updaters("_plan_updaters")
        self.emit_leaves()
        self._updaters("_emit_updaters")
        self._check_clean_ups()
        self._check_clocked()
        self._check_stretches()
        self._check_tilts()
        self._hooks("_check")
        if "lens" in self.__dict__:
            self.lens.restore_operands()
        plain_reads.check(self)  # every clip written: the plain reads an animation made before them moves
        self._check_following()
        from palladion.mobject import constant_points

        constant_points.check(self)  # the live reads of points served as constant geometry (V3)
        self._settle_forms()
        self._check_conditioning()
        self.presence_items: list = []
        self.presence_methods: dict[int, frozenset] = {}  # a group's own presence methods, layered on its members
        self.presence_trackers: list = []
        self._walk_presence(root, None)
        self.presence()
        if self.frame_clock == "manim":
            self._guard()  # once the declarations and `stepped` are closed (G2)
        self.freeze_unwritten()  # after presence: a frozen visibility predicate is the author's, not presence
        self.never_on_screen()
        self._hooks("_check_placed")  # on the tree the wire writes (a morph's end another scene holds)
        self.trackers()
        if "lens" in self.__dict__ or self.owners:
            self.lens.check_live()
        if self.frame_clock != "manim":
            from . import cowrites

            cowrites.warn_composed(self)

    # -- the frame clock (`Scene(frame_clock=...)`; C3's frame-clock plan) ---------------
    @property
    def frame_clock(self) -> str:
        """The scene's frame clock, `"exact"` (the default: the engine's true time) or
        `"manim"` (Manim's frame loop for a translation: each root child a whole number of
        Manim's frames, `frames`, and a shorter animation on Manim's progress to its play's
        end), as `Scene(frame_clock=...)` set it."""
        return self.s.frame_clock

    def _check_frame_clock(self) -> None:
        """What the scene's frame clock refuses of the timeline, before anything is made.
        Under the default clock: a `Wait(frozen_frame=...)`, which means something under
        Manim's frame clock alone (B8: never accepted and ignored). Under Manim's (F2):
        what has no fixed count of Manim's frames, or no place in its frame loop: a speech
        asset, an elastic length, `.at`, `.until`, and a `Sequential` below a `Parallel` or
        a group. Each names the facts and one thing to do."""
        for it in self.items:  # a group's timings follow the clock (`_manim_timings` under Manim's)
            if isinstance(it, AnimationGroup):
                it._frame_clock = self.frame_clock
        if self.frame_clock != "manim":
            for it in self.items:
                if isinstance(it, Wait) and it.frozen_frame is not None:
                    if not getattr(self.s, "_clock_given", True) and getattr(self.s, "_plays", None):
                        # The play form chose the exact clock for what only it places, which
                        # Manim's refuses: no clock takes both, so no clock is offered.
                        raise ValueError(
                            f"Wait(frozen_frame={it.frozen_frame!r}) at {_line(it)}: `Wait(frozen_frame=...)` takes "
                            "effect only under Manim's frame clock, and this scene plays on the exact clock because "
                            "it holds what only that clock places (a narration, an elastic run time, .at or .until), "
                            "which Manim's frame clock refuses. A scene holds a frozen wait or those, not both.")
                    raise ValueError(f"Wait(frozen_frame={it.frozen_frame!r}) at {_line(it)}: `Wait(frozen_frame=...)` "
                                     "takes effect only under Manim's frame clock; this scene uses the default clock. "
                                     "Set `Scene(frame_clock=\"manim\")`.")
            return
        clock = "Manim's frame clock (Scene(frame_clock=\"manim\"))"
        for n in self.s.narrations:
            raise NotImplementedError(
                f"the narration {n.asset_id!r} at {_line(n)} is a speech asset, whose length the build reads from the "
                f"asset; {clock} plays a translation of Manim's scenes, each child of the root Sequential a fixed "
                "count of Manim's frames. Build the narrated scene with the default clock: drop "
                "frame_clock=\"manim\".")
        _, flat = self._root_children()
        for it in self.items:
            name = type(it).__name__
            if isinstance(it, Animation) and it.length[0] == "elastic":
                if isinstance(it, Hold):
                    raise NotImplementedError(
                        f"Hold() at {_line(it)} is elastic: the solve stretches it, and under {clock} every child of "
                        "the root Sequential plays a fixed count of Manim's frames. Write a Wait of the seconds it "
                        "holds in its place.")
                _, lo, hi = it.length
                raise NotImplementedError(
                    f"{name} at {_line(it)} has an elastic run_time ({lo}, {hi}): the solve stretches it, and under "
                    f"{clock} every animation plays a fixed count of Manim's frames. Give it a fixed run_time.")
            if it._at is not None:
                raise NotImplementedError(
                    f"{name} at {_line(it)} is placed by .at({it._at!r}), which the solve resolves; under {clock} each "
                    "child of the root Sequential starts where the one before it ends. Remove the .at(...) and put "
                    "a Wait of the gap before it.")
            if it._until is not None:
                raise NotImplementedError(
                    f"{name} at {_line(it)} is ended by .until({it._until!r}), which the solve resolves; under "
                    f"{clock} every animation plays a fixed count of Manim's frames. Remove the .until(...) and give "
                    "it the run_time that ends it there.")
            if isinstance(it, Sequential) and id(it) not in flat:
                parent = self.places[id(it)].parent
                items = ", ".join(_as_member(c) for c in it.items)
                raise NotImplementedError(
                    f"the Sequential at {_line(it)} sits below a {type(parent).__name__} (at {_line(parent)}): its "
                    "later items begin after its root child does, and under " + clock + " every animation of a "
                    "root child runs on Manim's progress from the child's start. Write it as "
                    f"`Succession({items})`.")
        self._admitted_shapes()

    # The groups a play may hold under Manim's frame clock, by exact class (C3's ruling of
    # 2026-12-12): the four the author composes, and the library's composites each pinned at its
    # own default parameters by admitted_shapes.out (Blink, whose default is two writers of one
    # object, is not among them).
    _ADMITTED_GROUPS = ("AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession", "Flash",
                        "ShowPassingFlashWithThinningStrokeWidth", "Circumscribe", "Broadcast")

    def _admitted_shapes(self) -> None:
        """Under Manim's frame clock, the closed list of what a play may be (C3's rulings of
        2026-12-12; the frame-clock plan's section 10, page v8), read through `played`, each
        pinned against the release by admitted_shapes.out: a leaf (a Wait included); a
        `Parallel` of two leaves or more; an `AnimationGroup`, `LaggedStart` or
        `LaggedStartMap` of leaves; a `Succession` of leaves in which a remover (`removes()`)
        is at most its last member; and up to two of these groups as items of that `Parallel`
        (every pair of the four kinds pinned). A library composite counts as the group it is
        only where `_ADMITTED_GROUPS` names its class. Everything else is refused by name,
        failing closed: a group or `Parallel` holding a group or a `Parallel`, another group
        class, a `Parallel` of three groups or more, a `Parallel` of no item or of one, an
        empty group, and a `Succession` member before the last that removes or whose removals
        cannot be read. The first three name the default clock as the way to build the scene
        today; the next three name the form to write instead; the last names none, since the default clock
        draws a remover restored at a hand-off too (section 10's known differences, issue #2)."""
        clock = "Manim's frame clock (Scene(frame_clock=\"manim\"))"
        today = default_clock_remedy(self.s).replace(":", " to build the scene today:", 1) + "."

        def refuse(outer, inner):
            raise clock_only(NotImplementedError(
                f"{type(outer).__name__} at {_line(outer)} holds the {type(inner).__name__} at {_line(inner)}: this "
                f"build does not yet draw this nesting under {clock}. {today}"))

        def admitted(g) -> None:
            name = type(g).__name__
            if name not in self._ADMITTED_GROUPS or not type(g).__module__.startswith("palladion."):
                raise clock_only(NotImplementedError(
                    f"{name} at {_line(g)}: this build does not yet draw a {name} under {clock}; the groups it draws "
                    f"there are {', '.join(self._ADMITTED_GROUPS)}. {today}"))
            if not g.animations:  # before its members are read (the seventh read's finding 3)
                raise NotImplementedError(
                    f"{name} at {_line(g)} holds no animation: this build does not draw an empty group under "
                    f"{clock}, where the release refuses to play one. Give it its animations, or leave it out.")
            members = [played(m) for m in g.animations]
            for m in members:
                if isinstance(m, (AnimationGroup, Parallel, Sequential)):
                    refuse(g, m)
            if isinstance(g, Succession):
                for k, m in enumerate(members[:-1]):
                    try:
                        gone = list(m.removes())
                    except Exception:
                        gone = None
                    if gone is None or gone:
                        h = None if not gone else gone[0]
                        what = ("its removals cannot be read" if gone is None else
                                f"it removes {_name(h.node)}" if getattr(h, "node", None) is not None else
                                f"it removes {type(h).__name__}" if h is not None else "it removes an object it makes")
                        raise NotImplementedError(
                            f"{type(m).__name__} at {_line(m)}, member {k + 1} of the {name} at {_line(g)}, is not its "
                            f"last member and {what}: under {clock} this build does not yet draw a remover inside "
                            f"a {name} the way the release does (the release keeps what that member removed off "
                            "the scene from its hand-off on; this build draws it again until the play's end).")
        for child in self._root_children()[0]:
            x = played(child)
            tops = [played(c) for c in x.items] if isinstance(x, Parallel) else [x]
            if isinstance(x, Parallel) and not tops:  # a play of no animations
                raise NotImplementedError(
                    f"Parallel at {_line(x)} holds no item: a Parallel of no item is not among the plays this build "
                    f"draws under {clock} (Manim refuses a play of no animations). Give it its items, or leave it "
                    "out.")
            if isinstance(x, Parallel) and len(tops) == 1:  # the seventh read's finding 1
                t = tops[0]
                raise NotImplementedError(
                    f"Parallel at {_line(x)} holds one item, the {type(t).__name__} at {_line(t)}: a Parallel of one "
                    f"item is not among the plays this build draws under {clock} (Manim plays a lone animation as "
                    f"itself, and a lone Wait in a Parallel would come out a frame longer). Write the "
                    f"{type(t).__name__} itself in place of the Parallel.")
            for t in tops:
                if isinstance(t, (Parallel, Sequential)):
                    refuse(x, t)
                if isinstance(t, AnimationGroup):
                    admitted(t)
            groups = [t for t in tops if isinstance(t, AnimationGroup)]
            if len(groups) > 2:  # every pair of the four kinds is pinned (admitted_shapes.out); three are not
                raise clock_only(NotImplementedError(
                    f"Parallel at {_line(x)} holds {len(groups)} animation groups ("
                    + ", ".join(f"the {type(t).__name__} at {_line(t)}" for t in groups)
                    + f"): this build draws at most two groups in one play under {clock}. {today}"))

    # The root's children (B2): the root `Sequential`'s, with every `Sequential` reached only
    # through `Sequential`s from the root flattened into them (plays in sequence); a root that
    # is not a `Sequential` is one child. Each as played.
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

    def _child_index(self, child, what: str) -> int:
        kids, _ = self._root_children()
        c = played(child)
        for k, x in enumerate(kids):
            if x is c:
                return k
        raise ValueError(f"{what}: {type(child).__name__} is not a root child of the scene's timeline (a child of "
                         "the root Sequential, with a Sequential reached only through Sequentials flattened into its "
                         "children)")

    def _period(self) -> float:
        """Manim's frame period: `1 / fps` with `fps` the float Manim's config holds."""
        return 1.0 / float(self.s.frame_rate)

    def _run_time(self, item) -> float | None:
        """Manim's run time of a play (B2): an animation's own, a `Parallel`'s the largest of
        its children's (Manim's `play` of them), a `Sequential`'s their sum; None where the
        length is not fixed (an elastic one, a narration's)."""
        item = played(item)
        if isinstance(item, Parallel):
            got = [self._run_time(c) for c in item.items]
            return None if None in got else max(got, default=0.0)
        if isinstance(item, Sequential):
            got = [self._run_time(c) for c in item.items]
            return None if None in got else sum(got, 0.0)
        if self.frame_clock == "manim" and isinstance(item, AnimationGroup):
            return _manim_timings(item)[3]  # the release's float sums, not the exact ones
        if isinstance(item, Animation) and item.length[0] == "fixed":
            return float(item.length[1])
        return None

    def _positive(self, child) -> bool:
        """Whether a root child has positive length (an unfixed one counts as positive)."""
        return self._run_time(child) != 0

    @staticmethod
    def _is_wait(child) -> bool:
        """A root child that is Manim's wait: a lone `Wait` (`Scene.wait` plays one alone)."""
        return isinstance(played(child), Wait)

    def _count(self, run_time: float) -> int:
        """Manim's frames of a play of `run_time` seconds (B2): `len(np.arange(0, R, 1/fps))`,
        R raised to one frame where shorter (`validate_run_time`); 0 for no length."""
        return _count_at(run_time, self._period())

    def _on_play(self, item) -> bool:
        """Whether `item` is a play of its root child (F1): the child itself, or on a branch
        of `Parallel`s below it (each beginning at the child's start)."""
        _, flat = self._root_children()
        x = played(item)
        while True:
            parent = self.places[id(x)].parent
            if parent is None or id(parent) in flat:
                return True
            if not isinstance(parent, Parallel):
                return False
            x = parent

    def _own_frames(self, item) -> int:
        """The frames of a play's own interval under Manim's frame clock: a root child's
        count (`frames`), a branch's its play count, `len(np.arange(0, R, 1/fps))` (F1: the
        frame on which its alpha reaches 1)."""
        R = self._run_time(item)
        if R and any(k is played(item) for k in self._root_children()[0]):
            return self.frames(item)
        return self._count(R)

    def _f1_resolve(self) -> None:
        """F1's clocks (B4), once every interval is made: each play's leaf and lagged group
        runs on its root child's frames, alpha `p · N·T / R` (a leaf's exactly 1 at `p` = 1),
        over the child's interval (its own where that spans the child), its own interval
        kept for presence and the freeze (`Clock.own`); a lagged group's members that write
        clips of their own run on the group's, windowed. A clip whose alpha is its own
        progress keeps the default clock."""
        f, T_ = self.core.frame, self._period()
        clocks = self.__dict__.setdefault("_f1", {})
        for a, iv in self._f1_items:
            child = self.root_child(a)
            R = self._run_time(a)
            if R is None or not self._positive(child):
                continue
            N = self.frames(child)
            civ = iv if self.fixed_flicks[id(iv)] == N * f else self.intervals[id(child)]
            scale = float("inf") if R == 0 else (N * T_) / R
            if civ is iv and scale == 1.0:
                continue
            clocks[id(a)] = Clock(civ, frames=N, scale=scale, snap=not isinstance(a, AnimationGroup), own=iv)
        for mid, g in self.member_group.items():
            gc = clocks.get(id(g))
            if gc is not None:
                old = self.member_clock[mid]
                self.member_clock[mid] = Clock(gc.interval, old.start, old.end, gc.frames, scale=gc.scale,
                                               member=True)

    # The rate functions this build takes as holding their end values outside [0, 1] and rising
    # monotonically from 0 to 1 within it (`unit_interval` in `palladion.rate`, checked by a test),
    # matched by identity: a short item that lags several parts is admitted only under one of
    # these and a positive lag (`_guard`'s G4, short_lagged.out).
    _PROVED_RATES = ("linear", "smooth", "smoothstep", "smootherstep", "smoothererstep", "rush_into", "rush_from",
                     "slow_into", "double_smooth", *(f"ease_{w}_{k}" for w in ("in", "out", "in_out")
                                                    for k in ("sine", "quad", "cubic", "quart", "quint", "expo",
                                                              "circ")))

    @staticmethod
    def _footprint(x, changes: bool = True) -> dict:
        """`node id -> node` that leaf `x` writes under the co-write rule: the family of each
        handle the class names as its receiver (`_grouped_mobjects`: the release's `mobject`,
        `TransformFromCopy`'s target), of each it puts on or takes off screen or replaces (a
        morph's target, which this build reads at the end where the release copies it at the
        start), and the nodes its changes name. What it only reads (a source it copies, an
        argument, a path) is not in it. Empty only for a leaf with no receiver (a Wait).
        test_frame_clock.py's exported-class ratchet holds each class to what the release
        writes. `changes=False` leaves its changes uncalled (after the checks, where the
        nodes its clips wrote stand for them)."""
        out = {}

        def put(hs):
            for m in hs:
                for n in (m.family_nodes() if hasattr(m, "family_nodes") else ()):
                    out[id(n)] = n

        put(x._grouped_mobjects())
        for hook in ("introduces", "removes"):
            try:
                put(list(getattr(x, hook)()))
            except Exception:  # known only once it is prepared
                pass
        for hook in ("introduces_at_end", "replaces"):
            try:
                put([h for pair in getattr(x, hook)() for h in pair if h is not None])
            except Exception:
                pass
        if not changes:
            return out
        try:
            for c in x.changes():
                out[id(c.node)] = c.node
        except Exception:  # its changes are known only once it is planned: the handles above are its footprint
            pass
        return out

    def _cowrite_remedy(self, first, last) -> str:
        """Only for a bare pair whose CE begin-copies and replacement spelling are known.

        The second animation starts *after* the first has interpolated at zero.
        Dropping the first is faithful for an ordinary scale followed by the
        longer fade, not for Write: FadeIn has already copied a collapsed path.
        """
        from palladion.animation.creation import Write
        from palladion.animation.fading import FadeIn, FadeOut
        from palladion.animation.updaters import _UpdaterItem, _events
        from palladion.geometry.arc import Dot
        from palladion.mobject.animate import AnimationBuilder
        from palladion.rate import linear, smooth

        if (type(first), type(last)) not in ((AnimationBuilder, FadeOut), (Write, FadeIn)):
            return ""
        obj = first.mobject
        if obj is not last.mobject or last.rate_func is not smooth or last.reverse_rate_function or last.lag_ratio:
            return ""
        if last.shift_vector is not None or last.point_target or type(last.scale_factor) not in (int, float) \
                or last.scale_factor != 1 or not last.suspend_mobject_updating or not first.suspend_mobject_updating:
            return ""
        if any(isinstance(it, _UpdaterItem) for it in self.items) or any(_events(h) for h in self._declaring_handles()):
            return ""
        if type(first) is AnimationBuilder:
            if first.rate_func is not smooth or first.lag_ratio or last.run_time < first.run_time \
                    or len(first._calls) != 1 or first._calls[0][0] != "scale":
                return ""
            fact = " Manim shows the fade without the scale. Keep FadeOut alone at the play's run time."
        else:
            if type(obj) is not Dot or first.rate_func is not linear or first.reverse or first.reverse_rate_function:
                return ""
            fact = " FadeIn copies the point left by Write at its start. In Manim the dot stays collapsed and invisible."
        return fact

    def _f1_cowrites(self) -> None:
        """Part 1's co-written objects (the frame-clock plan's section 10; page v6): under
        Manim's frame clock the build draws no object two leaves of one play write. Each root
        play is read on its own (never through `_f1_items`, which holds only a play's own
        leaves and lagged groups: f1_items_path.out), before any clip is written. Refused by
        name, with a separate-plays remedy for direct co-writes and the release's
        behaviour for the two pairs checked against it:

        - a `ChangeSpeed` anywhere in a play's tree, wrappers included (the release's frames
          for one depend on its speed profile's float rounding and its held rate's return
          type: changespeed_short.out, writers_edge.out C1-C8);
        - two `.animate` builders of one receiver in one play, in any placement (they share one
          target in the release: writers_partition.out 906, 924, 1056; builders_order.out);
        - two leaves whose footprints share a family (one node, or one above the other) where
          both write it (`_footprint`), whatever properties each writes and however they are
          scheduled, a Succession's members in turn included. What a leaf only reads is no
          write: a reader beside a writer of what it reads builds (read_rows.out,
          read_rows_build.out; C3's ruling of 2026-12-12). In the release each leaf of a play writes its
          whole object on every frame from its begin copy toward its target, so the last one
          listed is what is drawn (writers_partition.out, writers_edge.out,
          writers_adversarial.out); members of a group start on the copy taken when the group
          begins (F2a, R6), a builder's target is made when the builder is (F5a, 5e), and a
          later member puts its object on the scene from the play's start (absent_writer.out).
          succession_turns.out's five pairs, which a table once admitted, are refused here."""
        from palladion.animation.speedmodifier import ChangeSpeed
        from palladion.mobject.animate import AnimationBuilder
        from .cowrites import refuse

        clock_text = "under Manim's frame clock (Scene(frame_clock=\"manim\"))"

        def tree(x, seen):
            """Every item under `x`, through groups, wrappers and what each stands for."""
            if id(x) in seen:
                return
            seen.add(id(x))
            yield x
            for c in [*getattr(x, "items", ()), *getattr(x, "animations", ())]:
                yield from tree(c, seen)
            held = x._stands_for() if isinstance(x, Item) else None
            if held is not None:
                yield from tree(held, seen)

        roots = self._root_children()[0]
        seen: set = set()
        for top in [*roots, *self.items, *self.__dict__.get("_wrappers", ())]:
            for it in tree(top, seen):
                if isinstance(it, ChangeSpeed):
                    raise NotImplementedError(
                        f"ChangeSpeed at {_line(it)} {clock_text}: this build does not draw a ChangeSpeed under "
                        "Manim's frame clock; the release's frames for one depend on its speed profile's float "
                        "rounding and on the return type of its held animation's rate function.")
        units, family = self._cowrite_units, self._cowrite_family

        for child in roots:
            if not self._positive(child):
                continue
            us: list = []
            units(child, us)
            play = f"the play at {_line(child)}"
            builders = [u for u in us if isinstance(u["x"], AnimationBuilder)]
            for i, u in enumerate(builders):
                for w in builders[i + 1:]:
                    same = [h for h in u["x"].mobjects if any(h is g for g in w["x"].mobjects)]
                    if same:
                        h = same[0]
                        n = _name(h.node) if getattr(h, "node", None) is not None else type(h).__name__
                        refuse(
                            f"AnimationBuilder at {_line(u['x'])} and AnimationBuilder at {_line(w['x'])} are two "
                            f".animate builders of {n} in {play}: {clock_text} this build does not draw them (in the "
                            "release the builders of one object share one target).")
            for i, u in enumerate(us):
                for w in us[i + 1:]:
                    hit = family(u, w)
                    if hit is None:
                        continue
                    n, m, rel = hit
                    common = None
                    for g, h in zip(u["chain"], w["chain"]):
                        if g is not h:
                            break
                        common = g
                    A, B = type(u["x"]).__name__, type(w["x"]).__name__
                    la, lb = _line(u["x"]), _line(w["x"])
                    who = (f"{A} at {la} and {B} at {lb} both write {_name(n)}" if rel == "" else
                           f"{A} at {la} writes {_name(n)} and {B} at {lb} its {rel} {_name(m)}")
                    if common is not None:
                        refuse(
                            f"{who}, members of the {type(common).__name__} at {_line(common)} in {play}: {clock_text} "
                            "this build does not draw an object two members of one group write.")
                    if not u["chain"] or not w["chain"]:
                        pair = len(us) == 2 and not (u["chain"] or w["chain"])
                        remedy = self._cowrite_remedy(u["x"], w["x"]) if pair else ""
                        refuse(
                            f"{who} in {play}: {clock_text} this build does not draw an object two animations of one "
                            f"play write on one frame.{remedy} To show both animations, put them in separate plays, "
                            "one after the other in a root Sequential. This changes the frames.")
                    refuse(
                        f"{who} in {play}, on two of its branches: {clock_text} this build has no order between "
                        "animations on two branches of a play, so it does not draw an object both write.")

    def _record_changes(self, x, changes) -> None:
        """On the exact clock, the nodes `x.changes()` named where the compile asked it
        (`Animation.emit`, the remapped members of `emit_leaves`), before any filtering, for
        the nested co-write's footprint after the checks (`_cowrite_units`). A group's own
        changes are split by the members each composes (`Change.by`, which
        `AnimationGroup.changes` sets to its members at any depth), so each member's entry is
        exactly the nodes its changes named, from the one call the compile made; a member
        that names none (a morph, whose clips are its own) has an empty entry. Where that
        attribution cannot be trusted (C3's ruling of 2026-12-17: fail safe), every member
        has the group's whole footprint, so any overlap among them is warned: a group, at any
        depth, whose `changes` is not `AnimationGroup.changes` (one that rebuilds its
        changes may drop `by`), a change without `by`, or a `by` naming what is not a member
        (a member's change borrowed from a helper group)."""
        if self.frame_clock == "manim":
            return
        whole = {id(c.node): c.node for c in changes}
        self.changes_of[id(x)] = whole
        if not isinstance(x, AnimationGroup):
            return
        split: dict[int, dict] = {}
        trusted = True
        stack = [x]
        while stack:  # every member the group composes, at any depth (a Succession's are its own leaves)
            g = stack.pop()
            trusted = trusted and type(g).changes is AnimationGroup.changes
            for m in g._played():
                if isinstance(m, Succession):
                    continue
                if isinstance(m, AnimationGroup):
                    stack.append(m)
                else:
                    split[id(m)] = {}
        members = set(split)
        trusted = trusted and all(c.by and all(id(m) in members for m in c.by) for c in changes)
        for c in changes if trusted else ():
            for m in c.by:
                split[id(m)][id(c.node)] = c.node
        self.changes_of.update(split if trusted else {k: dict(whole) for k in split})

    def _cowrite_units(self, x, out: list, chain: tuple = (), written: bool = False) -> None:
        """Each leaf under `x` (a root child, a play): its footprint (`_footprint`) and the
        containers above it from the play down (a Parallel's branches are at its own level).
        `written`: after the checks, where its changes are not called again: the nodes they
        named when the compile asked them (`changes_of`, `_record_changes`), or, for a leaf
        whose changes the compile never asked (an `emit` of its own, as a spring's), the
        nodes its clips wrote (`written_by`)."""
        p = played(x)
        if isinstance(p, Parallel):
            for c in p.items:
                self._cowrite_units(c, out, chain, written)
            return
        if isinstance(p, Sequential):
            for c in p.items:
                self._cowrite_units(c, out, chain + (p,), written)
            return
        if not isinstance(p, Animation):
            return
        if isinstance(p, AnimationGroup):  # a Succession too
            for m in p.animations:
                self._cowrite_units(m, out, chain + (p,), written)
            return
        if isinstance(p, Wait):
            return
        if written:
            asked = self.changes_of.get(id(p))
            fp = {**self._footprint(p, changes=False),
                  **(asked if asked is not None else self.written_by.get(id(p), {}))}
        else:
            fp = self._footprint(p)
        out.append({"x": p, "fp": fp, "chain": chain})

    @staticmethod
    def _cowrite_family(u: dict, w: dict):
        """The first node both units write, `(n, m, relation)`: `m` against `n` is "" (the same
        node), "ancestor" or "descendant"; None where they write no node of one family."""

        def ancestors(n):
            q = n.parent
            while q is not None:
                yield q
                q = q.parent

        for n in u["fp"].values():
            for m in w["fp"].values():
                if n is m:
                    return n, m, ""
                if any(a is m for a in ancestors(n)):
                    return n, m, "ancestor"
                if any(a is n for a in ancestors(m)):
                    return n, m, "descendant"
        return None

    @staticmethod
    def _whole_object_writers() -> tuple:
        """The SDK classes whose Manim counterpart writes its whole object on every frame from
        a copy taken at its own begin (points and style: `Transform.interpolate_mobject`,
        `DrawBorderThenFill.interpolate_submobject`, `Rotating`'s `become`), by class identity:
        where such a writer is listed after another of the same object in one play, Manim draws
        it alone. A writer that changes only what it touches (`MoveAlongPath`'s `move_to`,
        `Homotopy`'s `apply_function`, `ShowPartial`'s points) composes as here."""
        from palladion.animation.creation import DrawBorderThenFill, Unwrite, Write
        from palladion.animation.fading import FadeIn, FadeOut
        from palladion.animation.growing import (GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint,
                                                 SpinInFromNothing)
        from palladion.animation.indication import Indicate
        from palladion.animation.pointwise import ApplyComplexFunction, ApplyMatrix, ApplyPointwiseFunction
        from palladion.animation.rotation import Rotate, Rotating
        from palladion.animation.transform import CyclicReplace, FadeToColor, ScaleInPlace, ShrinkToCenter, Swap
        from palladion.mobject.animate import AnimationBuilder
        from palladion.morph.fade import FadeTransform, FadeTransformPieces
        from palladion.morph.kin import ClockwiseTransform, CounterclockwiseTransform, TransformFromCopy
        from palladion.morph.transform import ReplacementTransform, Transform

        return (
            Transform, ReplacementTransform, TransformFromCopy, ClockwiseTransform,  # Manim: Transform
            CounterclockwiseTransform, FadeTransform, FadeTransformPieces,  # FadeTransform(Transform)
            ScaleInPlace, ShrinkToCenter, FadeToColor, CyclicReplace, Swap,  # Transform subclasses
            ApplyMatrix, ApplyPointwiseFunction, ApplyComplexFunction,  # ApplyMethod(Transform)
            Rotate,  # Rotate(Transform)
            Rotating,  # Rotating: `become(starting_mobject)` every frame
            Indicate,  # Indicate(Transform)
            FadeIn, FadeOut,  # _Fade(Transform)
            GrowFromPoint, GrowFromCenter, GrowFromEdge, GrowArrow, SpinInFromNothing,  # GrowFromPoint(Transform)
            AnimationBuilder,  # `.animate`: _MethodAnimation(MoveToTarget(Transform))
            DrawBorderThenFill, Write, Unwrite,  # DrawBorderThenFill
        )

    def _nested_cowrites(self, skip=frozenset()) -> list:
        """The nested co-write on the exact clock (C3's rulings of 2026-12-17; AD18's named
        difference, PLAY_COWRITE_COMPOSED): two leaves of one play whose spans overlap and that
        write one family, one of them at least inside a group or a branch of the play, are named
        at the play, once a play, as `(play, message)`; the scene builds (`cowrites.warn_composed`
        warns; Manim's frame clock refuses through `_f1_cowrites`). `skip`: the ids of plays
        already warned on. In the release each
        whole-object writer (`_whole_object_writers`) writes its object on every frame from the
        copy taken at its begin, so where one is listed after another writer of the same object
        and the two overlap it is drawn alone (`_f1_cowrites`' facts); this build
        draws the two together, property by property, so the frames differ (S03_Triples'
        LaggedStart of `.animate.set_fill` beside a FadeIn of the cells: the release keeps the
        fill at 0, this build fills them). Two leaves that are siblings in one container
        (the play's own level included) are the flat form, which this does not read: its
        proofs and its texts serve them. Spans are the play's authored lengths from its start
        (`_play_spans`); where one is not fixed, two leaves overlap unless the timeline's
        structure orders them (`_before`). The remedy plays the two branches of their nearest
        common container one after the other, which builds and changes the picture: no frame
        draws both, and the container is longer."""
        found: list = []
        for child in self._root_children()[0]:
            if not self._positive(child) or id(played(child)) in skip:
                continue
            us: list = []
            self._cowrite_units(child, us, written=True)
            if len(us) < 2:
                continue
            spans = self._play_spans(child)

            def span(x):
                got = spans.get(id(x))
                return got if got is not None and None not in got else None

            reach: dict = {}  # node id -> the units writing it or a node under it (a pair shares one)
            for k, u in enumerate(us):
                for n in u["fp"].values():
                    q = n
                    while q is not None and q is not self.core.root:
                        reach.setdefault(id(q), set()).add(k)
                        q = q.parent
            pairs = sorted({(min(j, k), max(j, k)) for k, w in enumerate(us) for n in w["fp"].values()
                            for j in reach.get(id(n), ()) if j != k})
            whole = self._whole_object_writers()
            for i, j in pairs:
                u, w = us[i], us[j]  # `w` the later-listed: Manim interpolates a play's animations in order
                if u["chain"] == w["chain"]:
                    continue  # siblings of one container: the flat form's (`cowrites._difference`)
                if type(w["x"]) not in whole:
                    continue  # it changes only what it touches: Manim composes the two, as here
                hit = self._cowrite_family(u, w)
                if hit is None:
                    continue
                a, b = span(u["x"]), span(w["x"])
                if a is not None and b is not None:
                    if min(a[1], b[1]) <= max(a[0], b[0]):
                        continue
                elif self._before(u["x"], w["x"]) or self._before(w["x"], u["x"]):
                    continue
                found.append((played(child), self._nested_cowrite_text(child, u, w, hit, a, b)))
                break  # one warning a play
        return found

    def _play_spans(self, child) -> dict:
        """`id(item) -> (start, end)` in seconds from the play's start for every item of root
        child `child` whose span its authored lengths fix: a Parallel's children together, a
        Sequential's in turn, a group's members at its own timings (`AnimationGroup.timings`,
        Manim's `build_animations_with_timings`), scaled where its run time was given;
        `(None, None)` from an elastic length or an anchor (`at`, `until`) on."""
        out: dict = {}

        def walk(x, t, k: float = 1.0):
            p = played(x)
            if t is not None and (p._at is not None or p._until is not None):
                t = None
            if isinstance(p, Parallel):
                ends = [walk(c, t) for c in p.items]
                end = None if t is None or None in ends else max(ends, default=t)
            elif isinstance(p, Sequential):
                end = t
                for c in p.items:
                    end = walk(c, end)
            elif isinstance(p, AnimationGroup):
                rt = self._run_time(p)
                inner = k * rt / float(p.max_end_time) if rt is not None and p.max_end_time else None
                for a, (s, _) in zip(p.animations, p.timings):
                    walk(a, None if t is None or inner is None else t + float(s) * inner, inner or 1.0)
                end = None if t is None or rt is None else t + rt * k
            elif isinstance(p, Animation):
                rt = self._run_time(p)
                end = None if t is None or rt is None else t + rt * k
            else:
                end = t
            out[id(p)] = (t, end)
            return end

        walk(child, 0.0)
        return out

    def _nested_cowrite_text(self, child, u: dict, w: dict, hit, a, b) -> str:
        from palladion.mobject.animate import AnimationBuilder

        def written(x) -> str:  # as the author wrote it
            return ".animate" if isinstance(x, AnimationBuilder) else type(x).__name__

        n, m, rel = hit
        A, B = written(u["x"]), written(w["x"])
        la, lb = _line(u["x"]), _line(w["x"])
        who = (f"{A} at {la} and {B} at {lb} both write {_name(n)}" if rel == "" else
               f"{A} at {la} writes {_name(n)} and {B} at {lb} its {rel} {_name(m)}")
        when = (f" (from {max(a[0], b[0]):.4g} s to {min(a[1], b[1]):.4g} s of it)"
                if a is not None and b is not None else "")
        common, k = None, 0  # the nearest container holding both, and the depth below it
        while k < min(len(u["chain"]), len(w["chain"])) and u["chain"][k] is w["chain"][k]:
            common, k = u["chain"][k], k + 1
        holder = played(child) if common is None else common
        bu = u["chain"][k] if k < len(u["chain"]) else u["x"]
        bw = w["chain"][k] if k < len(w["chain"]) else w["x"]
        how = "Succession" if isinstance(holder, AnimationGroup) else "Sequential"
        place = (f"the {type(holder).__name__} at {_line(holder)}" if holder is not played(child)
                 else f"the play at {_line(child)}")
        X, Y = written(bu), written(bw)

        def code(x, name) -> str:
            return "x.animate…" if name == ".animate" else f"{name}(...)"

        return (f"{who} at once in the play at {_line(child)}{when}. Manim draws only the later-listed {B} there, "
                "its whole object from the copy it takes at its own start; this build draws the two together. To "
                f"draw each in turn, put the {X} at {_line(bu)} and the {Y} at {_line(bw)} one after the other: "
                f"{how}({code(bu, X)}, {code(bw, Y)}) in place of the two, in {place}. This changes the picture: no "
                f"frame draws the two at once, and {place} gets longer.")

    def _f1_counts(self) -> None:
        """The option's frame-count property (C3's rulings of 2026-12-12): under Manim's frame
        clock every root child of positive length comes out exactly Manim's count for it
        (`frames`), and so does each item on its play (a leaf's or a lagged group's own count,
        `_own_frames`; a `Succession`'s its frames by Manim's loop, `_f1_bounds`) and each
        member with an interval of its own (a `Succession`'s from hand-off to hand-off, a
        lagged group's from its first frame to its last, `member_span`). Every length is fixed
        under the option (F2 refuses an elastic one and an anchor), so an interval is a tree
        of fixed beats whose length is its sequences' sums and its parallels' maxima. It fails
        closed: a length it cannot read, or one that differs, is this build's error, stopped by
        name before any clip is written (nested_frames.out)."""
        f = self.core.frame
        clock = "Manim's frame clock (Scene(frame_clock=\"manim\"))"

        def unreadable(x, why):
            raise RuntimeError(f"internal error: cannot read the length of {type(x).__name__} at {_line(x)} under "
                               f"{clock} ({why}), so this build cannot show that it is Manim's count. Report it with "
                               "the scene.")

        def length(iv, x) -> int:
            if iv.group == T.LEAF:
                if iv.min != iv.max:
                    unreadable(x, "a beat of it is not of a fixed length")
                return iv.min
            got = [length(c, x) for c in iv.children]
            return sum(got) if iv.group == T.SEQUENTIAL else max(got, default=0)

        def check(x, want: int, what: str = "Manim's count for it") -> None:
            iv = self.intervals.get(id(played(x)))
            if iv is None:
                iv = self.intervals.get(id(x))
            if iv is None:
                unreadable(x, "it has no interval")
            got = length(iv, x)
            if got != want * f:
                raise RuntimeError(
                    f"internal error: {type(x).__name__} at {_line(x)} under {clock} comes out {got / f:g} frames "
                    f"long, where {what} is {want}; this build would shift every later play. Report it with the "
                    "scene.")

        for child in self._root_children()[0]:
            if not self._positive(child):
                continue
            check(child, self.frames(child))
            top = played(child)
            for p in ([played(c) for c in top.items] if isinstance(top, Parallel) else [top]):
                if isinstance(p, Succession):
                    n, bounds, _, _ = self._f1_bounds(p, None)
                    if p is not top:
                        check(p, n)
                    for k, m in enumerate(p._played()):
                        check(m, bounds[k + 1] - bounds[k], f"Manim's count from its hand-off to the next "
                                                           f"(frames {bounds[k]} to {bounds[k + 1]})")
                    continue
                if p is not top and self._run_time(p):
                    check(p, self._own_frames(p))
                if isinstance(p, AnimationGroup):
                    for m in p.animations:
                        span = self.member_span.get(id(played(m)))
                        if span is not None:
                            check(m, span[1] - span[0], f"Manim's count from its first frame to its last "
                                                        f"(frames {span[0]} to {span[1]})")

    def _guard(self) -> None:
        """Part 1's guard (the frame-clock plan, section 4): under Manim's frame clock, a
        play's item whose own interval ends before its root child's (a leaf, a lagged group,
        a `Succession`, each on a branch of the child) is refused where what is drawn
        between its end and the child's would differ from Manim's: Manim keeps the play's
        animations suspended and on screen until the play ends, and this build acts at the
        item's own end (part 2 moves that end to the child's).

        - G1: a node it suspends or writes has a property that follows an expression (Manim
          keeps it frozen to the play's end; here it would follow again from the item's end,
          half frozen).
        - G2: a node it suspends or writes, or one below either, has a step declared over
          the child (`declare_steps`) or a property declared stepped (`stepped`).
        - G3: it introduces or places something at its end, or removes something it does
          not leave invisible (`Animation._ends_invisible`), or that its rate function draws
          again from its end on (`_turns_back`).
        - G4 (checked first): a leaf of it, at any depth, groups giving no exemption, lags
          more than one part (`_parts`: its handles' family members that paint) under a lag other
          than a positive one, or under a rate function, as authored, not in `_PROVED_RATES`:
          the release applies it past its end at each part's own progress
          (short_lagged.out).

        A `Succession`, and a `Succession`'s member at any depth, is not refused by G1 or G2:
        the release finishes each member at its hand-off and the last where the time reaches
        its end, and finish resumes its updating there (resume.out: frame 12 of 30 for a
        0.4 s Succession, inside an AnimationGroup too), which is its own end here; its
        clean-up is still the play's (G3). Each refusal states the facts and one remedy
        (`_short_remedy`)."""
        from .presence import _subtree

        from palladion import rate as RATE

        f = self.core.frame
        items = [(a, self.fixed_flicks[id(iv)] // f) for a, iv in self._f1_items] + \
            list(self.__dict__.get("_f1_successions", ()))
        stepped = self.__dict__.get("_stepped", set())
        proved = {id(getattr(RATE, n)) for n in self._PROVED_RATES}
        rate_name = {id(getattr(RATE, n)): n for n in dir(RATE) if callable(getattr(RATE, n, None))}
        for a, own in items:
            child = self.root_child(a)
            if not self._positive(child) or own >= self.frames(child):
                continue
            # G4: a short item's leaf, at any depth, that lags several parts (short_lagged.out)
            for x in _played_leaves(a):
                if isinstance(x, AnimationGroup) or not isinstance(x, Animation):
                    continue
                lag = getattr(x, "lag_ratio", 0) or 0
                n = _parts(x)
                if n > 1 and lag != 0 and not (lag > 0 and id(x.rate_func) in proved):
                    rf = x.rate_func
                    X = type(x).__name__
                    self._refuse_short(
                        a, child, f"{X} at {_line(x)} lags its {n} parts (lag_ratio {lag!r}) under the rate function "
                                  f"{rate_name.get(id(rf), getattr(rf, '__name__', repr(rf)))}, and each part would "
                                  f"hold from {type(a).__name__}'s end what it shows there",
                        f"Manim applies {X} past its end on each frame to the play's end, each part at its own "
                        "progress, and only a positive lag under a rate function that holds its ends keeps every "
                        "part at its end")
            # G5: a short item holding what another leaf of its play writes (the sixth read's finding 4)
            self._short_reader(a, child)
            # a Succession's members are finished at its hand-offs and its last one where the time
            # reaches its end, its own end here, and finish resumes updating (resume.out): G1 and
            # G2 read only what the item suspends outside every Succession
            nodes: dict[int, Node] = {} if isinstance(played(a), Succession) else \
                {id(n): n for n in self.suspended(a)}
            mine = {id(x) for x in _suspending_leaves(a)}
            for (nid, _prop), ws in self.leaf_writers.items():
                if any(id(w) in mine for w in ws) and nid in self.touched:
                    nodes.setdefault(nid, self.touched[nid][0])
            for n in list(nodes.values()):
                # a path's points count where what they read may move during the item (else no warp holds them)
                if any(p != "z_index" and (p != "geometry" or self._moves_during(n, a)) for p in _followed(n)):
                    self._refuse_short(
                        a, child, f"what {_name(n)} follows and {type(a).__name__} does not write would follow "
                                  f"again from {type(a).__name__}'s end, while what it writes holds",
                        f"Manim keeps {_name(n)}, rebuilt by always_redraw or written through a captured name, "
                        "frozen until the play ends")
            below = {id(m): m for n in nodes.values() for m in _subtree(n)}
            for n in below.values():
                if self._declared_over(n, child) or any(nid == id(n) for nid, _ in stepped):
                    self._refuse_short(a, child, f"{_name(n)}'s step would part from Manim's at "
                                                 f"{type(a).__name__}'s end",
                                       f"Manim runs {_name(n)}'s updater to the play's end")
            ends = _end_presence(a)
            x = played(a)
            if ends is None and not isinstance(x, AnimationGroup) and self._turns_back(x, child):
                ends = "returns", list(x.removes())[0]  # gap_edges.out R1: drawn again past its end
            if ends is not None:
                what, h = ends
                n = _name(h.node) if getattr(h, "node", None) is not None else type(h).__name__
                differs = {"introduces": f"{n} would come on screen at {type(a).__name__}'s end",
                           "places": f"{n} would take its paint order at {type(a).__name__}'s end",
                           "removes": f"{n} would leave the screen at {type(a).__name__}'s end, still drawn",
                           "returns": f"{n} would leave the screen at {type(a).__name__}'s end, where its rate "
                                      "function, at progress 1 and past it, gives a value other than 1"}[what]
                manim = {"introduces": f"Manim puts {n} on screen when the play ends",
                         "places": f"Manim places {n} in the paint order when the play ends",
                         "removes": f"Manim keeps {n} on screen to the play's end",
                         "returns": f"Manim applies {type(a).__name__} at its progress past 1 on each frame to "
                                    f"the play's end and keeps {n} in the scene until then"}[what]
                self._refuse_short(a, child, differs, manim, at_end=True)

    def _short_reader(self, a, child) -> None:
        """G5: short item `a` (a leaf or a lagged group; not into a `Succession`, whose
        members the release finishes at its hand-offs) refused where a handle a leaf of it
        holds (`_handles`: its subjects, a path, a source, an argument) is in the family of a
        node another leaf of its play writes (`_footprint`), or below one. The release applies
        the short item past its end on each frame to the play's end, reading the object as
        the play's order leaves it on that frame; this build ends it at its own end
        (seventh_read_items.out, "sibling reader"). Read from the handles, failing closed: a
        leaf whose handles cannot be read is refused as one that reads. Every leaf of the
        play but the reader itself counts as a writer, its siblings in the short item
        included (the seventh read's finding 2: a MoveAlongPath reading a path its group's
        other leaf moves)."""
        writers: list = []
        stack = [played(child)]
        while stack:
            y = played(stack.pop())
            if isinstance(y, Parallel):
                stack.extend(y.items)
            elif isinstance(y, AnimationGroup):
                stack.extend(y.animations)
            elif isinstance(y, Animation) and not isinstance(y, Wait):
                writers.append((y, self._footprint(y)))
        for x in _suspending_leaves(a):
            if isinstance(x, AnimationGroup) or not isinstance(x, Animation) or isinstance(x, Wait):
                continue
            written: dict[int, tuple] = {}
            for y, foot in writers:
                if y is not x:
                    for nid, n in foot.items():
                        written.setdefault(nid, (n, y))
            if not written:
                continue
            X = type(x).__name__
            try:
                hs = list(x._handles())
            except Exception:
                self._refuse_short(a, child, f"what {X} at {_line(x)} reads cannot be read, and another animation "
                                             "of its play writes",
                                   f"Manim applies {X} past its end on each frame to the play's end")
            for h in hs:
                for n in (h.family_nodes() if hasattr(h, "family_nodes") else ()):
                    q = n
                    while q is not None and id(q) not in written:
                        q = q.parent
                    if q is None:
                        continue
                    m, w = written[id(q)]
                    W = type(w).__name__
                    self._refuse_short(
                        a, child, f"{X} at {_line(x)} reads {_name(n)}, which {W} at {_line(w)} writes in the play "
                                  f"(its {_name(m)}), and would stop reading it at {type(a).__name__}'s end",
                        f"Manim applies {X} past its end on each frame to the play's end, reading {_name(n)} as the "
                        "play's order leaves it on that frame")

    def _turns_back(self, x, child) -> bool:
        """Whether remover `x`, a leaf of its play that leaves its subjects invisible at its end
        (`_ends_invisible`), is applied past its end at a value other than its end's: the
        release applies it at its progress 1 and past it on each frame to the play's end, each
        part at its own progress under a lag (lag_subalpha.out), and a rate function whose value there is not 1 leaves its subjects
        in another state than its end's (gap_edges.out R1: `t * (2 - t)` draws them again;
        past_end.out: `t -> t` takes the opacity below 0, drawn as none). Under a positive lag
        and a rate function of `_PROVED_RATES` (as authored) it is not asked: such a rate holds
        1 past 1, so every part is at its end from its own end on (the proof is the rates'
        test, test_rate_functions_taken_as_proved_hold_their_ends_and_rise), where the float
        sub-alpha at the play's frames can land a hair below 1 (`1.4 - 0.4`; nested_frames.out,
        "rigid carrier, lag 0.4")."""
        from palladion import rate as RATE

        if not list(x.removes()) or not x._ends_invisible():
            return False
        if (getattr(x, "lag_ratio", 0) or 0) > 0 and \
                any(x.rate_func is getattr(RATE, n) for n in self._PROVED_RATES):
            return False
        R, T_ = self._run_time(x), self._period()
        if not R:
            return False
        n = max(_parts(x), 1)
        try:
            return any(float(x.alpha(k * T_ / R, i, n)) != 1.0 for k in range(self.frames(child))
                       if k * T_ / R >= 1 for i in range(n))
        except (TypeError, ValueError):
            return True

    def _refuse_short(self, a, child, differs: str, manim: str, at_end: bool = False) -> None:
        """The guard's refusal (section 4's message): what differs, the lengths, what Manim
        does, and the one remedy (`_short_remedy`)."""
        name, R = type(a).__name__, self._run_time(child)
        facts = (f"{name} at {_line(a)} under Manim's frame clock (Scene(frame_clock=\"manim\")): {differs}. "
                 f"{name} lasts {self._run_time(a)!r} s and its play {R!r} s ({self.frames(child)} frames); {manim}.")
        e = NotImplementedError(facts + " " + self._short_remedy(a, child, at_end))
        e.facts = facts  # where its remedy begins: the play form's fallback states the facts alone
        raise e

    def _short_remedy(self, a, child, at_end: bool) -> str:
        """The guard's one remedy, its text in this one place. A leaf or a group: the play's
        run time, which changes the item's length. A `Succession` (refused for its end, G3),
        or a lagged group around one (whose run time of its own the build refuses): a `Wait`
        appended, so that it ends with its play and its
        members keep their lengths (its own `run_time` dropped first: where that is not its
        members', which it paced, the message says their frames move), printed only where the `Succession` it makes ends with the
        play in the compile's arithmetic: the release's float timings (`_manim_timings`), the
        play's count unchanged, and its last member finishing on the play's last frame
        (`_handoffs`); else the property alone, as the folded finish states it."""
        import numpy as np

        name, R, N = type(a).__name__, self._run_time(child), self.frames(child)
        g = played(a)
        # a run time of its own would rescale a Succession, or a lagged group around one, which
        # the build refuses: a Wait appended lengthens it at its members' pace instead
        branched = isinstance(g, AnimationGroup) and not isinstance(g, Succession) and \
            any(isinstance(x, Succession) for x, _, _ in g._branches())
        if not (isinstance(g, Succession) or branched):
            return (f"Taking the remedy changes {name}'s length, so its frames move. "
                    f"Give `{name}` its play's run time, `run_time={R!r}`.")
        if isinstance(g, Succession) and g.animations:
            last = played(g.animations[-1])
            try:
                gone = bool(list(last.removes()))
            except Exception:
                gone = True
            if gone:  # a Wait appended would leave it a remover before the last member (`_admitted_shapes`)
                return (f"No Wait appended builds: it would leave {type(last).__name__}, which removes, before the "
                        f"{name}'s last member, and this build does not yet draw a remover inside a {name} the way "
                        "the release does.")
        _, _, M, Rg = _manim_timings(g)
        given = getattr(g, "_run_time_given", False)
        # a Wait appended lengthens it, its run time dropped where it has one
        rts = np.array([_manim_run_time(m) for m in g.animations], dtype=np.float64)
        start = float(np.add.accumulate(rts * g.lag_ratio)[-1]) if len(rts) else 0.0
        w = R - start
        if w > 0:
            rts = np.append(rts, w)
            starts = np.zeros(len(rts))
            starts[1:] = np.add.accumulate(rts[:-1] * g.lag_ratio)
            ends = [float(x) for x in starts + rts]
            M2 = max(ends)
            T_ = self._period()
            if isinstance(g, Succession):
                end = _handoffs(g.rate_func, M2, ends, lambda k: (k * T_) / M2, N, finish_in_loop=True)[-1]
            else:  # a lagged group's own frames
                end = self._count(M2)
            if self._count(max(M2, R)) == N and end == N:
                drop = f"Drop its `run_time={g.run_time!r}` and append" if given else "Append"
                # a run time other than its members' paces them; dropped, they play at their own
                pace = (f"Taking the remedy changes the {name}'s pace (its members' {M!r} s, not {Rg!r} s), so "
                        "their frames move. ") if given and Rg != M else ""
                return f"{pace}{drop} `Wait({w!r})` to the {name}, so that it ends with its play."
        return (f"End the {name} with its play: give it a last member, a Wait, that makes its run time "
                f"take the play's {N} frames.")

    def _f1_of(self, during):
        """The F1 clock of the animation being compiled where `during` is its own interval
        (what `emit` and `_write_clips` hand on), else None."""
        if self.current is None:
            return None
        got = self.__dict__.get("_f1", {}).get(id(self.current))
        return got if got is not None and during is got.own else None

    def frames(self, child) -> int:
        """Manim's frames of a root child of positive length (B2): `len(np.arange(0, R,
        1/fps))` for a play, and for a wait a declared span covers (`static` false);
        `int(d / (1/fps))` for a static wait. R is Manim's: a play's largest run time among
        its animations, a wait's duration, each raised to one frame where shorter. A play's
        count answers from the declaration pass on, a wait's once the declarations are
        closed (from `Animation._plan` on). Under the option it is the child's length in
        frames; under the default clock it is Manim's count beside the solve's length."""
        what = "frames"
        k = self._child_index(child, what)
        child = self._root_children()[0][k]
        R = self._run_time(child)
        if R is None:
            raise ValueError(f"{what}: {type(child).__name__} at {_line(child)} has no fixed length: its frames are "
                             "the solve's")
        if R == 0:
            raise ValueError(f"{what}: {type(child).__name__} at {_line(child)} has no length: a root child of zero "
                             "length takes no frame and has no count")
        if self._is_wait(child) and not self.__dict__.get("_declared"):
            raise RuntimeError("internal: frames of a wait is asked before the frame clock's declarations are closed "
                               "(its count depends on whether a declared span covers it; ask it from "
                               "Animation._plan on)")
        if self._is_wait(child) and self.static(child):
            return int(max(R, self._period()) / self._period())
        return self._count(R)

    def first_frame(self, child) -> int:
        """The frame a root child starts on under `Scene(frame_clock="manim")`: the sum of
        `frames` over the root children before it (one of zero length takes none). It
        answers under the option alone, where every child is a fixed length (F2); under the
        default clock the solve places the children, and it raises."""
        if self.frame_clock != "manim":
            raise ValueError("first_frame answers under Scene(frame_clock=\"manim\") alone: under the default clock "
                             "the solve places the root children")
        kids, _ = self._root_children()
        k = self._child_index(child, "first_frame")
        return sum(self.frames(c) for c in kids[:k] if self._positive(c))

    def static(self, wait) -> bool:
        """Whether a root child that is a wait is Manim's static wait (`Scene.should_update_mobjects`
        false, so no updater steps and its count is `int(d / (1/fps))`): the wait's
        `frozen_frame` where that is not None (Manim's argument), else true iff no span
        declared by `declare_steps` covers it. Asked once the declarations are closed (from
        `Animation._plan` on)."""
        if not self.__dict__.get("_declared"):
            raise RuntimeError("internal: static is asked before the frame clock's declarations are closed (ask it "
                               "from Animation._plan on)")
        k = self._child_index(wait, "static")
        child = self._root_children()[0][k]
        if not self._is_wait(child):
            raise ValueError(f"static: {type(child).__name__} at {_line(child)} is not a wait (a root child that is "
                             "a lone Wait)")
        if child.frozen_frame is not None:
            return child.frozen_frame
        return not any(i <= k <= j for _, spans in self.__dict__.get("_steps", {}).values() for i, j in spans)

    def declare_steps(self, node, span) -> None:
        """Declares that an updater with a parameter named `dt` steps `node` over `span`
        (B3), from a handle's `_declare_steps(compiler)` in the declaration pass (`_declare`;
        a call outside the pass is an internal error). `span` is
        `(start, end)`, each a root child as `root_child` names it, both covered; `end`
        None is the scene's end.

        - Both ends are covered: the span is every root child from `start` to `end`.
        - Q4's move is made here and nowhere else: a start on a child of zero length moves
          to the next child of positive length, an end to the previous one. The caller
          passes the root child `on_lists` gives it (an `AddUpdater`, a `RemoveUpdater`
          included) and moves nothing.
        - A span empty after the move (no child of positive length between its ends)
          declares nothing and does not raise.
        - One span has one form: an `end` of None and the same span ended at the last root
          child are one span, wherever `static` and the guard compare spans.

        A start after the end is refused (a caller's error)."""
        if not self.__dict__.get("_declaring"):
            raise RuntimeError("internal: declare_steps is called outside the frame clock's declaration pass (call it "
                               "from a handle's _declare_steps(compiler), in the declaration pass)")
        start, end = span
        kids, _ = self._root_children()
        i = self._child_index(start, "declare_steps")
        j = len(kids) - 1 if end is None else self._child_index(end, "declare_steps")
        if i > j:
            raise ValueError(f"declare_steps: the span starts at root child {i + 1} ({type(kids[i]).__name__}) after "
                             f"it ends at root child {j + 1} ({type(kids[j]).__name__})")
        while i < len(kids) and not self._positive(kids[i]):
            i += 1
        while j >= 0 and not self._positive(kids[j]):
            j -= 1
        if i > j:
            return
        self.__dict__.setdefault("_steps", {}).setdefault(id(node), (node, []))[1].append((i, j))

    def _declared_over(self, node, child) -> bool:
        """Whether a declared span on `node` covers the root child `child` (the guard's G2)."""
        got = self.__dict__.get("_steps", {}).get(id(node))
        if got is None:
            return False
        k = self._child_index(child, "the guard")
        return any(i <= k <= j for i, j in got[1])

    def _declare(self) -> None:
        """The declaration pass (B3): asks each handle the scene reaches that declares steps
        (`_declare_steps(compiler)`, which calls `declare_steps`), once per compile, in
        `reachable` order. Where no solve is read (Manim's frame clock included) it runs
        before any interval is made, so a wait's count (`frames`, `static`) is known when its
        interval is; where one is read (the default clock) it follows the solve and the
        owners' table (the solve page's B1, step 5), so `on_lists` gives the solved answer,
        and no count waits on it there. From its start `on_lists` answers; once it ends no
        span is declared."""
        self.__dict__["_declaration_begun"] = True  # on_lists' guard (and model_reached's, once on this branch)
        self.__dict__["_declaring"] = True
        try:
            for h in self._declaring_handles():
                declare = getattr(h, "_declare_steps", None)
                if declare is not None:
                    declare(self)
        finally:
            self.__dict__["_declaring"] = False
        self.__dict__["_declared"] = True

    def _declaring_handles(self) -> list:
        """The declaration pass's one family read: every handle the scene and its timeline
        reach, in Manim's update order. The lens's sixth use, `declare`, reads it through
        `authoring(handle, "declare")` once the lens is on this branch, here and nowhere else."""
        from palladion.mobject.membership import reachable

        return reachable(list(self.s._handles) + self.s._timeline_handles())

    def child_bound(self, edge) -> str | None:
        """Whether an `on_lists` edge's instant is its root child's start ("begin") or end
        ("end") in every solve, or None: inside the child, or not decidable before the
        solve (V3's contract, the frame-clock plan's B3). A declared span's caller maps an
        `on` at "end" to the next child and an `off` at "begin" to the previous one, and
        otherwise covers `Edge.child`, so None costs at most one extra child: exact for
        `static` (a wait has no edge inside it), and safe for a step while the guard's G2
        refuses a declared step on what a short item suspends or writes. It reads the tree,
        fixed lengths and the frame rate, never the solve, so it answers from the
        declaration pass on. It follows the scene-list model as it stands, where a
        `Parallel`'s leaves of different lengths are plays of their own.

        - A root child of zero length: "begin" (Q4's move in `declare_steps` places it).
        - The root's own begin: "begin".
        - The begin or end of a play that is the whole child (a leaf, a group, a
          `Succession`, a `Parallel` that `_together` returns): "begin" or "end".
        - A play on a `Parallel` branch below the child, with no `.at` or `.until` on it or
          its path: "begin" at its begin. Its end, under the option alone, is "end" exactly
          when its frames equal the child's (every branch then a fixed length from the
          child's start); else None. A branch's frames are a play's count (`_count`), a
          `Wait` among them too: Manim's static count is a lone `Wait`'s alone.
        - A `Succession` member's set-up: member 0's answers as its `Succession`'s own begin
          (no member-0 set-up edge is emitted today: member 0 is set up at the
          `Succession`'s begin, which the rules above answer; this keeps the read total);
          a later member's is None.
        - Anything else: None."""
        child, item, at = edge
        if not self._positive(child):
            return "begin"
        x = played(item)
        if at == "begin" and self.root_item is not None and x is played(self.root_item):
            return "begin"
        if at == "setup":
            parent = self.places[id(x)].parent
            return self.child_bound((child, parent, "begin")) if isinstance(parent, Succession) \
                and played(parent.animations[0]) is x else None
        if x is played(child):
            return at if at in ("begin", "end") else None
        path, y = [x], x  # the play and every group between it and the child, all Parallels
        while True:
            parent = self.places[id(y)].parent
            if parent is None or parent is played(child):
                break
            if not isinstance(parent, Parallel):
                return None
            path.append(parent)
            y = parent
        if parent is None or any(z._at is not None or z._until is not None for z in path):
            return None
        if at == "begin":
            return "begin"
        if at == "end" and self.frame_clock == "manim":
            R = self._run_time(x)
            return "end" if R is not None and self._count(R) == self.frames(child) else None
        return None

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
            self.fixed_flicks[id(iv)] = T.to_flicks(kind[1])
            if T.to_flicks(kind[1]) == 0:  # its start and its end are one instant
                self.instant_ivs[id(iv)] = iv
            if int(self.core.frame_offset(T.to_flicks(kind[1]))) == 0:  # rounds to no frames
                self.brief.add(id(iv))
            return iv
        _, lo, hi = kind
        return self.core.beat(lo, min=lo, max=T.Flicks(INT64_MAX) if hi is None else hi, weight=a.weight,
                              label=label, site=a.site)

    def leaf(self, a: Animation) -> T.Interval:
        if self.frame_clock == "manim" and self._on_play(a):  # F1: Manim's frames, its clock resolved later
            iv = self.beat(a, length=("fixed", T.Flicks(self._own_frames(a) * self.core.frame)))
            self._f1_items.append((a, iv))
        else:
            iv = self.beat(a)
        self.leaves.append((a, iv))
        return iv

    def narration(self, item) -> T.Interval:
        from palladion.narration.narration import UnboundSpeech

        self.own(item)
        e = item.entry
        if e is None:
            raise UnboundSpeech([item])
        return self.core.narration(e["blob"].removeprefix("sha256:"), size=e["size"],
                                   duration_flicks=e["media"]["duration_flicks"], key=item.key,
                                   label=item.key or item.asset_id, site=item.site)

    def succession(self, g: Succession) -> T.Interval:
        """A `Sequential` of the members on one clock, the group's: its run time in whole
        frames, and member k from the first frame at which the group's time (its rate
        function of its linear progress, times its members' total) reaches the end of the
        member before it, as Manim's `Succession.interpolate` hands off. Each member's
        progress is the group's time over its own window (from its lagged start: under a
        lag_ratio below 1 it begins part-way, as Manim's does), so rounding a boundary to a frame never
        rescales a member: the frames show the group's time. Where every boundary is the
        member's own run time in whole frames, the member is its own leaf.

        Under `Scene(frame_clock="manim")` (B4) the group's clock is its play's frames: its
        alpha at frame k is `k · T / R` (unclamped, no snap: a group's), its time
        `rate(alpha) · total`, and each hand-off the first frame at which that time reaches
        the end of the member before, in Manim's frame loop; a member's progress there is
        `(tau − start) / run_time`. Its refusals then name a remedy that builds under that
        clock, or the clock as the cause."""
        manim = self.frame_clock == "manim"
        name = g.key or "Succession"
        # The two refusals below are the default clock's alone: under Manim's, F2 refuses an
        # elastic length and an anchor first (`_check_frame_clock`).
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
        ctx = self.__dict__.get("_succession_ctx", {}).get(id(g)) if manim else None
        if manim:
            N, bounds, c, shift = self._f1_bounds(g, ctx)
            if ctx is None and self._on_play(g):
                self.__dict__.setdefault("_f1_successions", []).append((g, N))
        else:
            N, bounds = g.clock(f)
        exact = g._linear() and T.to_flicks(g.run_time) == T.to_flicks(g.max_end_time) and \
            (ctx is None or ctx[0] == "own")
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
        default_clock = default_clock_remedy(self.s)

        def window(k, a) -> str:  # the facts of a member whose window under Manim's clock is not its own
            return (f"under Manim's frame clock (Scene(frame_clock=\"manim\")) its window, frames {bounds[k]} to "
                    f"{bounds[k + 1]} of the play, where Manim's progress hands off to it and from it, is not its "
                    f"own run time of {float(a.run_time)!r} s in whole frames from a frame")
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
                if manim:
                    run = next(r for r in runs if k in r)
                    names = ", ".join(f"{i + 1} ({type(members[i]).__name__}, run_time {float(members[i].run_time)!r} s)"
                                      for i in run)
                    raise NotImplementedError(
                        f"{name}: members {names} take no frame of their own under Manim's frame clock "
                        f"(Scene(frame_clock=\"manim\")), whose frames are 1/{_fps_text(self.s.frame_rate)} s, so they finish "
                        "at one frame in member order, and " f"{type(a).__name__} is not a value of its progress, "
                        "so its finish cannot be folded with the others into one step. Give "
                        f"{type(a).__name__} a window of its own: its whole run time on frames of the play, "
                        "from a frame on.")
                names = ", ".join(f"{i + 1} ({type(members[i]).__name__})" for r in runs if k in r for i in r)
                raise NotImplementedError(
                    f"{name}: members {names} finish at one frame (Manim finishes them there in "
                    f"member order), and {type(a).__name__} is not a value of its progress, so its finish cannot be "
                    "folded with the others into one step: write the members in a Sequential, or give them windows "
                    "of their own (a lag_ratio of 1)")
            if isinstance(a, (Succession, AnimationGroup)) and (isinstance(a, Succession) or a._branches()):
                if not own:
                    if manim:
                        raise clock_only(NotImplementedError(
                            f"{name}: its member {k + 1} ({type(a).__name__}) is a group with intervals of its own, "
                            f"and {window(k, a)}, so its intervals cannot be placed there. {default_clock}."))
                    raise NotImplementedError(_sampled_group(g, k, a, exact, f, bounds[k], bounds[k + 1]))
                if manim:  # its own clock: the window is its run time, from a frame
                    self.__dict__.setdefault("_succession_ctx", {})[id(a)] = ("own", frames)
                parts.append(self.item(a))
                continue
            if not own and (not a._groupable() or a._writes_own_clips()):
                if manim:
                    raise clock_only(TypeError(
                        f"{type(a).__name__} in {name}: {window(k, a)}, and its motion is not a value of its "
                        f"progress, so the group's clock cannot be applied to it. {default_clock}."))
                members_text = ", ".join(_written(m) for m in members)
                raise SuccessionClockRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{type(a).__name__} in a Succession that maps its members' time (a rate function other than "
                    "linear, a run time of its own, a lag_ratio below 1, or members that are not whole frames): its "
                    "motion is not a value of its progress, so the group's clock cannot be applied. Write the members "
                    f"in a Sequential: `Sequential({members_text})` in place of `Succession({members_text})`, each "
                    "member as written, which plays each for its own run time one after another",
                    *_item_site(g))
            ivk = self.beat(a, length=("fixed", T.Flicks(frames * f)))
            self.intervals[id(a)] = ivk
            self.item_of[id(ivk)] = a
            if own:
                self.leaves.append((a, ivk))
            else:
                span = (bounds[k] + shift, bounds[k + 1] + shift, 1.0 / c) if manim else (bounds[k], bounds[k + 1], N)
                self.remapped.append((g, k, span, a, ivk))
                if k in folded:
                    self.fold_of[id(a)] = (g, tokens[next(i for i, r in enumerate(runs) if k in r)], k)
            parts.append(ivk)
        if manim and N > bounds[-1]:  # its last member finished: nothing written to its own end
            parts.append(self.core.beat(T.Flicks((N - bounds[-1]) * f), label="Succession's end", site=g.site))
            # its last member ends before the play: a restoring remover there is refused (`_check_clean_ups`)
            self.__dict__.setdefault("_f1_padded", {})[id(g)] = (bounds[-1], N)
        return self.core.seq(*parts, label=g.key or "Succession", site=g.site)

    def _f1_bounds(self, g: Succession, ctx) -> tuple:
        """`(n, bounds, c, shift)` of a `Succession` under Manim's frame clock: its frames
        `n`, and `bounds[k]` the frame member k is set up at, by Manim's frame loop in Manim's
        arithmetic (the release's float64 timings, `_manim_timings`; `t = k · T` over
        `np.arange`, alpha `t / R`, time `rate(alpha) · max_end_time`, a hand-off where the
        time reaches the active member's end, `_handoffs`); the last bound is the frame its
        last member finishes, and `n` that, or for a play's own its own count where that is
        later (its play lasts it: play_length.out). Its alpha at frame k is `(k + shift) · c` for the members'
        values. A play's own runs over the play's frames with its alpha unclipped (the
        release's `update_to_time` passes `t / run_time`), so its members run on past its
        own length while the time has not reached the last one's end, which then finishes
        there, or at the play's clean-up. `ctx` places one that is not a play's own:
        `("own", frames)` inside another `Succession`'s window that is its own run time;
        `("branch", k0, start, R_group, total_group, window, N)` inside a linear lagged group,
        from its frame k0, its alpha the group's time over its window (the group clips it),
        within the group's play of N frames: it ends by the play's last frame even where the
        float time has not reached its window's end there (the play's clean-up finishes it;
        nested_frames.out)."""
        T_ = self._period()
        _, ends, M, R = _manim_timings(g)
        play = ctx is None and self._on_play(g)
        if ctx is None or ctx[0] == "own":
            if ctx is None:
                n = self.frames(self.root_child(g)) if play else self._count(R)
            else:
                n = ctx[1]

            def alpha_of(k):
                return (k * T_) / R if R else 1.0
            c, shift = (T_ / R if R else 1.0), 0.0
        else:
            _, k0, start, Rg, Mg, Rm, limit = ctx

            def alpha_of(k):
                return min(max(((k0 + k) * T_ / Rg * Mg - start) / Rm, 0.0), 1.0) if Rm else 1.0
            c, shift = (T_ * Mg / (Rg * Rm), k0 - start * Rg / (Mg * T_)) if Rm else (1.0, 0.0)
            n = 0
            while alpha_of(n) < 1.0 and n < limit - k0:
                n += 1
        # a play's own may finish its last member before the play's end; inside a window
        # given from outside (`ctx`), the window's end is the last member's (the one around
        # it finishes it there)
        bounds = _handoffs(g.rate_func, M, ends, alpha_of, n, finish_in_loop=play)
        # a play's own lasts its own count at least, where its last member finishes before it
        # (a rate past 1, an end a hair below the count's last frame: play_length.out)
        return (max(bounds[-1], self._own_frames(g)) if play else bounds[-1]), bounds, c, shift

    def lagged_with_branches(self, g: AnimationGroup) -> T.Interval:
        """A lagged group with members on intervals of their own (`_branches`): the
        group's composed changes as one leaf, each `Succession` a `Sequential` from its
        offset, rounded to a frame, and each member that writes clips of its own a beat from
        its start to its end on the group's clock (its run time in whole frames, which the
        group's own beat then is; a uniform linear retiming scales the windows): its
        `_write_clips` written there, its changes still composed into the group's clip. Its
        clock (`clock`) is the group's, its window its exact start and end there."""
        found = g._branches()
        retimed = Fraction(g.run_time) != Fraction(g.max_end_time)
        if not g._linear() or (retimed and any(isinstance(a, Succession) for a, _, _ in found)):
            raise NotImplementedError(f"{type(g).__name__} with a Succession, or a member that writes clips of its "
                                      "own, among its members and a rate function other than linear (or a Succession "
                                      "and a run time other than its members'), is left to Manim's frame sampling, "
                                      "which V5 registers: give the group a linear rate (and, around a Succession, "
                                      "its members' run time), or write it as a Parallel of Sequentials")
        f = self.core.frame
        M = Fraction(g.max_end_time)
        R = Fraction(g.run_time)
        manim = self.frame_clock == "manim" and self._on_play(g)
        if manim:  # F1: its play's frames, and a member's frames where Manim's group time reaches its window
            N = whole = self._own_frames(g)
            starts_f, ends_f, Mf, Rf = _manim_timings(g)  # the release's float64 timings
            T_ = self._period()
            placed = {id(played(a)): (starts_f[k], ends_f[k]) for k, a in enumerate(g.animations)}
            for a, _, _ in found:  # one inside a nested group: the release divides twice to reach it
                if id(played(a)) not in placed:
                    inner = self.places[id(played(a))].parent
                    raise clock_only(NotImplementedError(
                        f"{type(a).__name__} at {_line(a)} is inside the {type(inner).__name__} at {_line(inner)}, a "
                        f"member of the {type(g).__name__} at {_line(g)}: under Manim's frame clock "
                        "(Scene(frame_clock=\"manim\")) the release reaches it through the outer group's time over the "
                        "inner group's window and then the inner group's own time, two divisions this build does not "
                        f"place. {default_clock_remedy(self.s)}."))

            def frame_at(x) -> int:  # the first frame at which the group's time, k · T / R · total, reaches x
                if not M or (N * T_) / Rf * Mf < float(x):
                    return N if M else 0
                lo, hi = 0, N
                while lo < hi:
                    mid = (lo + hi) // 2
                    if (mid * T_) / Rf * Mf >= float(x):
                        hi = mid
                    else:
                        lo = mid + 1
                return lo
        else:
            N = (2 * T.to_flicks(R) + f) // (2 * f)  # the group's clock: its run time in whole frames
            # `Clock.frames`: N only where the group's length is fixed and whole frames (an
            # elastic group's run time is its lower bound)
            whole = N if g.length[0] == "fixed" and T.to_flicks(R) == N * f else None

            def frame_at(x) -> int:  # a time of the group's own, as a frame of its clock
                return min(N, (2 * T.to_flicks(Fraction(x) / M * R) + f) // (2 * f)) if M else 0

        clocked = any(not isinstance(a, Succession) for a, _, _ in found)
        iv = self.beat(g, length=("fixed", T.Flicks(N * f))) if clocked or manim else self.beat(g)
        if manim:
            self._f1_items.append((g, iv))
        self.leaves.append((g, iv))
        branches = [iv]
        for a, start, end in found:
            if isinstance(a, Succession):
                if manim:  # its alpha at its own frame j: the group's time over its window (`_f1_bounds`)
                    s0, e0 = placed[id(played(a))]  # its window in the release's floats
                    k0 = frame_at(s0)
                    self.__dict__.setdefault("_succession_ctx", {})[id(a)] = ("branch", k0, s0, Rf, Mf, e0 - s0, N)
                    wait = self.core.beat(T.Flicks(k0 * f), label="lag", site=a.site)
                else:
                    offset = float(start) / float(M) * float(R) if M else 0.0
                    flicks = T.to_flicks(offset)
                    wait = self.core.beat(T.Flicks((2 * flicks + f) // (2 * f) * f), label="lag", site=a.site)
                branches.append(self.core.seq(wait, self.item(a), label="lagged Succession", site=a.site))
                continue
            if manim:  # its window in the release's floats
                start, end = placed[id(played(a))]
            b0, b1 = frame_at(start), frame_at(end)
            wait = self.core.beat(T.Flicks(b0 * f), label="lag", site=a.site)
            ivm = self.beat(a, length=("fixed", T.Flicks((b1 - b0) * f)))
            self.intervals[id(a)] = ivm
            self.item_of[id(ivm)] = a
            self.member_clips.append((a, ivm))
            self.member_span[id(a)] = (b0, b1, N)
            if manim:
                self.member_clock[id(a)] = (Clock(iv, start / Mf, end / Mf, whole) if Mf
                                            else Clock(iv, Fraction(0), Fraction(0), whole))
            else:
                self.member_clock[id(a)] = (Clock(iv, Fraction(start) / M, Fraction(end) / M, whole) if M
                                            else Clock(iv, Fraction(0), Fraction(0), whole))
            self.member_group[id(a)] = g
            branches.append(self.core.seq(wait, ivm, label="lagged member", site=a.site))
        return self.core.par(*branches, label=g.key or type(g).__name__, site=g.site)

    # -- anchors -------------------------------------------------------------------------
    def hold(self, item: Item) -> T.Interval:
        """The implicit hold before a pinned `item` (see the module's docstring)."""
        if self.fixed_anchor(item._at) and not self.moved_before(item):
            return self.at(item, self.core.seq(label="hold", site=item.site))
        return self.at(item, self.core.beat(0, min=0, max=T.Flicks(INT64_MAX), weight=0, label="hold",
                                            site=item.site))

    def pins(self) -> None:
        for it in self.items:
            if id(it) not in self.intervals:
                continue
            iv = self.intervals[id(it)]
            for point, edge, what in ((it._at, iv.start, "at"), (it._until, iv.end, "until")):
                if point is None:
                    continue
                anchor, offset = self.point(point, it.site)
                self.core.constrain(anchor, edge, lo=offset, hi=offset, label=f"{type(it).__name__}.{what}",
                                    site=it.site)

    def point(self, p, site=None):
        """The anchor a pin is written from and its offset in Flicks."""
        from palladion.narration.narration import NarrationCue

        if isinstance(p, TimePoint):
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
            return (iv.start if p.which == "start" else iv.end), T.Flicks(0)
        if isinstance(p, NarrationCue):
            n = self.own(p.narration)
            if id(n) not in self.intervals:
                raise ValueError(f"{p!r}: narration {n.asset_id!r} is not in this scene's timeline; add it, "
                                 "so the speech plays where its words are cued")
            return self.intervals[id(n)].start, self.core.frame_offset(p.offset)
        return self.cue(f"t={p}", T.to_flicks(p), site), T.Flicks(0)

    def anchor_key(self, p, site=None) -> tuple:
        """A point's instant as the tree names it, by what persists: an item's interval and
        edge, a narration's interval and offset, or a time's cue (one per frame)."""
        from palladion.narration.narration import NarrationCue

        _, offset = self.point(p, site)  # checks the point as the pin does
        if isinstance(p, TimePoint):
            return ("item", id(self.intervals[id(p.item)]), p.which, int(offset))
        if isinstance(p, NarrationCue):
            return ("narration", id(self.intervals[id(self.own(p.narration))]), int(offset))
        return ("time", int(self.core.frame_offset(T.to_flicks(p))))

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

    # Whether a point's time is fixed by pins and fixed lengths alone (so a hold before a
    # pin to it can stretch what precedes without moving it), and whether the start of a
    # pinned item's hold is placed by an anchor that can move.
    def fixed_anchor(self, p, depth: int = 0) -> bool:
        from palladion.narration.narration import NarrationCue

        if isinstance(p, TimePoint):
            return self._fixed_start(p.item, depth) if p.which == "start" else self._fixed_end(p.item, depth)
        if isinstance(p, NarrationCue):
            return id(p.narration) in self.places and self._fixed_start(p.narration, depth)
        return True

    def _fixed_start(self, item: Item, depth: int = 0) -> bool:
        if depth > len(self.items):
            return False  # a cycle of anchors: the solve reports it
        item = played(item)
        if item._at is not None:
            return self.fixed_anchor(item._at, depth + 1)
        place = self.places.get(id(item))
        if place is None:
            return False
        parent = place.parent
        if parent is None:
            return True
        if isinstance(parent, Succession) and place.index > 0:
            return self._fixed_end(parent.animations[place.index - 1], depth + 1)
        if isinstance(parent, Sequential) and place.index > 0:
            return self._fixed_end(parent.items[place.index - 1], depth + 1)
        return self._fixed_start(parent, depth + 1)

    def _fixed_end(self, item: Item, depth: int = 0) -> bool:
        if depth > len(self.items):
            return False
        item = played(item)
        if item._until is not None:
            return self.fixed_anchor(item._until, depth + 1)
        if isinstance(item, Sequential):
            return bool(item.items) and self._fixed_end(item.items[-1], depth + 1)
        if isinstance(item, Parallel):
            return all(self._fixed_end(c, depth + 1) for c in item.items)
        if isinstance(item, Succession):
            return bool(item.animations) and self._fixed_end(item.animations[-1], depth + 1)
        return self._fixed_length(item) and self._fixed_start(item, depth + 1)

    def _fixed_length(self, item: Item) -> bool:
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

    def moved_before(self, item: Item) -> bool:
        """Whether what precedes `item`'s hold in its chain is placed by an anchor that can move."""
        place = self.places.get(id(item))
        while place is not None and place.parent is not None:
            parent = place.parent
            if isinstance(parent, Sequential):
                for sib in parent.items[:place.index]:
                    if self._moved_within(sib):
                        return True
            if parent._at is not None and not self.fixed_anchor(parent._at):
                return True
            place = self.places.get(id(parent))
        return False

    def _moved_within(self, item: Item) -> bool:
        item = played(item)
        if item._at is not None and not self.fixed_anchor(item._at):
            return True
        if item._until is not None and not self.fixed_anchor(item._until):
            return True
        return any(self._moved_within(c) for c in getattr(item, "items", ()))

    # -- clips ---------------------------------------------------------------------------
    # -- updater suspension (AD7): Manim's `suspend_mobject_updating` ---------------------
    # While an animation that suspends updating plays, the properties of its frozen nodes
    # whose authored value follows an expression stop following it: a clip the animation
    # writes there is released (V1's `Clip.release`: from its end the expression is back,
    # as Manim's `finish` resumes updating with `update(0)`), and a followed property it
    # does not write is held at its start value by a released clip. Under the default
    # frame clock ("exact") a freeze lasts the animation's own interval. An interval
    # guaranteed to solve to no frames (a fixed length that rounds to 0) writes nothing on
    # a followed property: the expression overrides it at once. Not frozen: `z_index`
    # (paint ranks are written there), and of `visible` only the author's predicate, never
    # presence. An animation that does not suspend the node's updating (Manim's
    # `suspend_mobject_updating=False`: `MoveAlongPath`, `UpdateFromFunc`) writes no clip on
    # a followed property: Manim runs the updater after the animation's frame, so the
    # expression keeps the property during the play and after it. Whether a property
    # follows is decided for the whole property (`_follows`: any component).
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

    def released(self, node: Node, prop: str, interval) -> bool | None:
        """Whether the animation being compiled writes `node.prop` as a released clip (see
        above); None where it writes nothing there (an interval of no frames, or a followed
        property no suspension it may overlap holds). The conservative rule: a writer that
        suspends the node writes a released clip, refused where a lagged group holding it
        suspends the node beyond its own window; one that does not suspend it writes
        nothing where every suspending leaf on the node is proved disjoint from it
        (`_before` either way), a released clip where those it may overlap are groups
        holding it and it spans their window, and is refused otherwise, naming the
        rewrite (`_refuse_uncovered`)."""
        if self.current is not None and self._is_live(node, prop, self.current):
            return None  # the updater's value shows, not the animation's (`live`)
        if self.current is None or prop == "z_index" or not (
                _follows(node, prop) or (prop == "geometry" and _function_follows(node))):
            return False  # a function's warp is released: Manim redraws it from its function at the play's end
        item = self.current
        suspenders = self._suspenders(node)
        # A clip on its lagged group's clock (`clock`) covers that group's whole window, and
        # so the window of any suspender at or below it, not of one above it.
        clock = self.member_clock.get(id(item))
        if clock is not None and interval is clock.interval:
            above = {id(x) for x in self._ancestors(self.member_group[id(item)])}

            def spans(x) -> bool:
                return id(x) not in above
        else:
            def spans(x) -> bool:
                return self._spans(item)
        if id(node) in self._suspended_ids(item):  # it suspends the node itself
            ids = self._suspender_ids(node)
            groups = [x for x in self._ancestors(item) if id(x) in ids]
            uncovered = [x for x in groups if not spans(x)]
            if uncovered:
                self._refuse_uncovered(node, prop, item, uncovered[0])
        else:  # a writer that does not suspend: only inside a suspension proved to span it
            overlapping = [o for o in suspenders if o is not item and not self._before(o, item)
                           and not self._before(item, o)]
            if not overlapping:
                return None  # Manim's updater runs after the animation's frame: the expression keeps it
            if not all(spans(o) and self._holds(o, item) for o in overlapping):
                self._refuse_uncovered(node, prop, item, overlapping[0])
        return None if id(interval) in self.brief else True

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

        A span is the core interval the item's clips are written over: under the default
        frame clock the animation's own interval (a leaf's, or a remapped Succession
        member's), not its play's. Its `start` and `end` are the solver's anchors, which a
        clip placed against them follows (`during=`), not numbers: no time is solved while
        the compile runs. `prop` is accepted and not yet read: today an item suspends every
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

    def on_lists(self, handle) -> listpresence.OnLists:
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
        from the root flattened), whose start or end the edge's instant is where
        `child_bound` says so. Asked from the frame clock's declaration pass on (`_declare`):
        the model reads the tree, the authored handles and flags and the scene's frame,
        never an interval.

        Where the model stops (`stop`, a `listpresence.ModelStops` whose `fact` is the stop
        as a clause), the spans are right up to the stop and nothing after it is known: a
        span open at the stop ends `STOPPED`. The model is run for this at the first ask,
        from authored handles and flags; `presence` runs it again as before, and every
        answer given here is checked against that run (`_check_on_lists`), an internal
        error where they part, until the lens's contract 6 (the model never sees planning)
        makes the second run unneeded. The lens's `at` does not subsume it: `at` answers
        which nodes a handle stands for, this when Manim's lists hold the authored handle;
        a read needing both calls both."""
        if not self.__dict__.get("_declaration_begun"):
            raise RuntimeError("internal: on_lists is asked before the frame clock's declaration pass (ask it from "
                               "a handle's _declare_steps(compiler) on)")
        run = self.__dict__.get("_on_lists_run")
        if run is None:
            from . import listpresence as LP

            run = self.__dict__["_on_lists_run"] = LP.entries(self)
        got = self._on_lists_of(run, handle)
        self.__dict__.setdefault("_on_lists_asked", {})[id(handle)] = (handle, got)
        return got

    def model_reached(self, item: Item, at: str = "begin") -> bool:
        """Whether the scene-list model's run applied the instant `at` ("begin", "setup" or
        "end", `listpresence.Edge`'s) of the timeline item `item` (as played: a wrapper's
        stand-in), in the model's own order: True where the model played the whole timeline
        (no stop), or where its run applied that instant before it stopped, an event that
        changed no list included (a `Remove` of what the lists do not hold). False at the
        stop's own instant and past it, and where it stopped before the timeline (an unported
        class, an owner edit, a `Remove`'s place, the frame limit, two edits with no proven
        order: nothing is applied). While it
        stopped, False also means "the model keys no event to this item": the instants it
        keys are a play's "begin" and "end" at the play's own item, the items of the play's
        direct animations and the item `on_lists`' edges sit on (every `(item, at)` an
        `on_lists` `Edge` can name), a `Succession` member set up mid-play (at a frame) at
        "setup", and the timeline's root at "begin" (where the root is a play itself, that
        play's begin); not a `Succession`'s first member's or a finish-only member's
        "setup", not a member nested deeper in a group (an
        `AnimationGroup`'s members' own begins), a call between plays or a narration. V5's
        `Remove` is always keyed where the model plays it (its own play, a child of the
        root `Sequential`); anywhere else the model stops before the timeline. A read of
        `on_lists` that must tell a stop before an item from one after it asks this, never
        orders items itself. The run is `on_lists`', and every answer is checked against
        `presence`'s as `on_lists`' are (`_check_on_lists`). Asked from `Animation._plan`
        on."""
        from . import listpresence as LP

        if at not in ("begin", "setup", "end"):
            raise ValueError(f"model_reached: `at` is 'begin', 'setup' or 'end', not {at!r}")
        if "leaves" not in self.__dict__:
            raise RuntimeError("internal: model_reached is asked before the timeline's intervals are made (ask it "
                               "from Animation._plan on)")
        run = self.__dict__.get("_on_lists_run")
        if run is None:
            run = self.__dict__["_on_lists_run"] = LP.entries(self)
        got = self._reached_of(run, item, at)
        self.__dict__.setdefault("_reached_asked", {})[(id(item), at)] = (item, at, got)
        return got

    @staticmethod
    def _reached_of(run, item, at: str) -> bool:
        verdicts, _ = run
        return verdicts.stop is None or (id(played(item)), at) in verdicts.reached

    def _on_lists_of(self, run, handle):
        """`on_lists`' answer for `handle` from one run of the model (`listpresence.entries`)."""
        from . import listpresence as LP

        verdicts, spans = run

        def entry(where):
            item, edge = where
            return LP.Edge(self.root_child(item), item, edge)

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
        for item, at, early in self.__dict__.get("_reached_asked", {}).values():
            late = self._reached_of(run, item, at)
            if early != late:
                raise RuntimeError(f"internal: model_reached({type(item).__name__}, {at!r}) answered {early} while "
                                   f"planning and {late} at presence: the scene-list model read something planning "
                                   "changed")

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

    def _refuse_uncovered(self, node: Node, prop: str, item: Item, other: Item) -> None:
        """Refuses a clip of a followed property that a suspension the tree does not prove
        to match may outlast or overlap in part: Manim holds the property while the
        suspension lasts, which neither a released clip (the expression is back from its
        end) nor the suspender's hold (left out beside a writer it does not order) writes."""
        raise NotImplementedError(
            f"{type(item).__name__} writes {_name(node)}'s {prop}, which follows an expression, while "
            f"{type(other).__name__} suspends its updating over a window the timeline's structure does not "
            f"prove to be the writer's: Manim holds the property while the suspension lasts. Write the two in a "
            f"Sequential, or give {type(item).__name__} the whole window of the group that suspends the node, or "
            "let it suspend updating itself")

    def stepped(self, node: Node, prop: str) -> None:
        """Declares that the updater emitter writes `node.prop` as a stepped track (AD13's
        step clip): the step clip is that property's writer for AD7, so `freeze_unwritten`
        writes no hold on it. Called by the emitter, for each property it steps, from
        `Animation._plan` on and before `freeze_unwritten` plans its holds (a later call is
        an internal error).

        What follows is the emitter's: Manim's suspension of the object is the emitter's
        split of its step clip around `suspension_spans(node, prop)`, each piece's end
        value held until the next piece starts (AD7: a clip's end value is held), which is
        the object frozen and resuming.

        Beside the frame clock's planned `declare_steps(node, span)` (frame_clock="manim",
        part 1 of its plan; not built yet): the same emitter will declare the same
        updaters twice, per node and span before the intervals are made (what makes a
        wait step), and per property here, at planning (what the freeze leaves to it)."""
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

    def freeze_unwritten(self) -> None:
        """Holds the followed properties a suspending leaf's frozen nodes have and it does
        not write, planned over all leaves together so each property has one writer at any
        instant (`_freeze_plan`), each a released hold over its gap (`_gaps`). A property
        declared `stepped` is not held: its freeze is the emitter's split around
        `suspension_spans`.

        The plan: each suspending leaf of a frame or more that holds the node, unless the
        node is read-only and the leaf is not its owner's (`_suspends`, the leaves
        `suspension_spans` takes), freezes the followed properties (`_followed`; `z_index`
        never) of that node that it does not write, unless an author's clip of the property
        is not ordered against it, or the emitter declared it `live` for that leaf. Leaves
        the tree does not order against one another are grouped (connected groups, after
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
            for n in self.suspended(item):
                if not isinstance(n, (ParametricCurve, Surface)) or getattr(n, "components", None) is None:
                    continue
                if not self._suspends(item, iv, n):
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
                raise FollowingFunctionRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{what} at {_line(item)} animates {_name(n)}, a {kind} whose function reads {', '.join(reads)}, "
                    f"which changes while {what} plays. Manim keeps an object it animates as it stands when the play "
                    f"starts until the play ends (its redraw is suspended), and here a {kind} follows what it reads in "
                    f"every frame. Play {what} on a {kind} of numbers in its place: the same {kind} with each value its "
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
        read the solve on the default clock, else None (no solve is read for this: a scene
        the tree cannot order, `_needs_solve`, has it read at step 3 where a solver is found)."""
        got = None if self._manim_clock() else self.__dict__.get("_solved")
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
        node (`suspenders`), the leaves that write the property included, unless the node
        is read-only and the leaf is not its owner's (`_suspends`), less those the emitter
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
        holds = [(a, iv) for a, iv in self.suspending if id(a) in ids and self._suspends(a, iv, node)
                 and not self._is_live(node, prop, a)]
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

    # -- the release's suspension, from the play's run (the release-spans page; `run.py`) -----------------
    def release_run(self):
        """The play's run (`run.run`), made once per compile at the first ask: the events the pinned release applies,
        on the solved frames. Asked from `Animation._plan` on (the intervals made) and while compiling."""
        got = self.__dict__.get("_release_run")
        if got is None:
            if "leaves" not in self.__dict__:
                raise RuntimeError("internal: the play's run is asked before the timeline's intervals are made (ask "
                                   "from Animation._plan on)")
            from . import run as play_run

            got = self.__dict__["_release_run"] = play_run.run(self)
        return got

    def release_spans(self, node: Node, prop: str | None = None):
        """`[(start_frame, end_frame, opener, closer)]`: the frames on which the pinned release's suspension flag holds
        `node` at the scene's update pass, as half-open runs in solved frames, in time order, each with the item whose
        begin opened it and the item whose finish closed it; or `run.Unknown`, with its reason (the release-spans
        page). The flag is the object's, whatever property is asked (`prop`): presence, live copies and zero-step
        calls are not suspension (the page's item 3)."""
        del prop
        return self.release_run().spans(node)

    def release_calls(self, handle):
        """`run.Calls`: the frames on which the pinned release calls `handle`'s updaters on the object itself (its flag
        clear, the object in the family of the scene's list as `on_lists` places it) and on an animation's copies of
        it, with each play's first frame, where every call's dt is 0 (the release-spans page's item 3). From the same
        run as `release_spans`; asked from the declaration pass on."""
        from . import run as play_run

        return play_run.calls(self, self.release_run(), handle)

    def release_parity(self, node: Node, prop: str | None = None) -> list:
        """`[run.Parity]`, one for each span `suspension_spans(node, prop)` gives: "proved" where the release's flag
        holds `node` over exactly that span's solved frames, "differs" where it does not, "unknown" where the run
        or the route cannot tell (`why` says which); with the item that closes, and the frame that ends, the
        release's span holding the compile's span's first frame (None where none does). From the same run as
        `release_spans`, for refusal messages and cost."""
        from . import run as play_run

        spans = self.release_spans(node, prop)
        out = []
        for items, iv in self.suspension_spans(node, prop):
            if isinstance(spans, play_run.Unknown):
                out.append(play_run.Parity(items, iv, "unknown", None, None, spans.reason))
                continue
            try:
                s, e = self.solved_frame(iv, "start"), self.solved_frame(iv, "end")
            except solve.WindowsRouteUnanswered as x:
                out.append(play_run.Parity(items, iv, "unknown", None, None, str(x)))
                continue
            holding = next((x for x in spans if x[0] <= s < x[1]), None)
            proved = holding is not None and holding[0] == s and holding[1] == e
            out.append(play_run.Parity(items, iv, "proved" if proved else "differs",
                                       None if holding is None else holding[3],
                                       None if holding is None else holding[1], None))
        return out

    def _suspends(self, item: Item, iv, node: Node) -> bool:
        """Whether `item`, a suspending leaf over `iv` that holds `node` (`suspended`), takes
        part in its suspension: an interval of a frame or more, and the node not read-only
        unless the leaf writes as its owner (`_foreign_to`: its follow is the owner's to
        hold). The leaves `suspension_spans` and the freeze both start from."""
        return id(iv) not in self.brief and not self._foreign_to(node, item)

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
            for n in self.suspended(item):
                if not self._suspends(item, iv, n):  # brief, or a read-only node's follow (its owner's)
                    continue
                for prop in _followed(n):
                    if prop == "z_index" or (live and self._is_live(n, prop, item)):
                        continue
                    if prop == "geometry" and not self._moves_during(n, item):
                        continue  # what its points read stands still while the item plays: following is holding
                    writers = self.leaf_writers.get((id(n), prop), ())
                    if any(w is item for w in writers) or any(not self._ordered(w, item) for w in writers):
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
                vals = [self.held(k, prop, at=item, alongside=items) for prop in _LINEAR_PROPS]
                local = None if None in vals else _linear(*vals)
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

    def change(self, c: Change, interval) -> None:
        """Writes `c` over `interval`: a tween where it is one, else a clip of progress and
        of the value at the start (AD7), at the author's line of the animation; released
        where it suspends a followed property."""
        node = c.node
        if _draws_nothing(node):
            return
        key = (id(node), c.prop)
        self._touch(node)
        release = self.released(node, c.prop, interval)  # the animation's own interval, under either clock
        if release is None:
            return
        clock = self._f1_of(interval)  # F1: over its root child, on Manim's alpha
        if clock is not None:
            interval = clock.interval
        self._wrote(node, c.prop, c.stretches, c.from_scene, c.chain, deepens=c.deepens,
                    planar=c.tween is not None and _about_out(c.tween[0]) and _about_out(c.tween[1]), by=c.by)
        site = self.current.site if self.current is not None else None
        if c.tween is not None:
            start, end, rate = c.tween
            if clock is not None:
                rate = _rate_on(clock, rate)
            clip = node.tween(c.prop, start=start, to=end, during=interval, rate=rate, release=release, site=site)
            self._exprs(clip)
            self._clip_written(node, c.prop, c.by, None if release else _tween_end(start, end, rate, c.prop),
                               begin=_tween_at(FROM_CURRENT if start is None else start, end, rate, c.prop, 0.0))
            return
        prop = getattr(type(node), c.prop)
        n = prop.components

        finish = c.finish

        alpha = clock.alpha if clock is not None else (lambda p: p)

        def fn(p, *cur):
            out = tuple(c.value(alpha(p), cur))
            if finish is not None:  # the clip ends on what finish() leaves (its end value is at p = 1)
                out = tuple(_select_end(p, f, v) for f, v in zip(finish(cur), out, strict=True))
            if len(out) != n:
                raise ValueError(f"{type(self.current).__name__}: a change of {c.prop} has {n} component(s), not "
                                 f"{len(out)}")
            return out

        self._exprs(node.progress(c.prop, fn, during=interval, release=release, site=site))
        self._clip_written(node, c.prop, c.by, None if release else (lambda cur: fn(1.0, *cur)))

    def _remover_families(self, leaf) -> frozenset:
        """The ids of the nodes `leaf` takes off at its end (`removes()` and their subtrees),
        once per leaf and compile; empty for a declaration that does not answer here."""
        from palladion.mobject.handle import family_nodes

        from .presence import _subtree

        cache = self.__dict__.setdefault("_remover_cache", {})
        got = cache.get(id(leaf))
        if got is not None and got[0] is leaf:
            return got[1]
        try:
            removed = frozenset(id(z) for top in family_nodes(list(leaf.removes()), type(leaf).__name__)
                                for z in _subtree(top))
        except Exception:  # noqa: BLE001 (a declaration that does not answer here: nothing it takes off)
            removed = frozenset()
        cache[id(leaf)] = (leaf, removed)
        return removed

    def _check_clean_ups(self) -> None:
        """Refuses, by name, a remover with a `Succession` between it and the outermost group
        whose Manim clean-up restores its object, unless the structure alone puts its end on
        the play's (C3's structural ruling). Manim finishes a Succession's member at its
        hand-off and runs every member's `clean_up_from_scene` only when the play ends
        (`AnimationGroup.clean_up_from_scene`): until then the object stays in the play as the
        remover leaves it, and a later member draws it from there; this build writes the
        restore at the remover's own end (its removal waits for the outer clean-up), so the
        picture between may differ.
        Refused where (a) the remover's class restores at clean-up (`restores.restores`: a
        closed list by class identity, a class on none taken as restoring) and the structure
        does not put its end on the play's (`_ends_the_play`; on Manim's frame clock with every
        group of the path under `linear` or `smooth`, as the release's rows show it). No
        frame, clock span or time decides it. Nothing is evaluated and nothing is matched by
        subject, so a scene whose two draws agree anyway (a remover beside a sibling that
        ends with it, a restore equal to the end state, an object never listed) is refused
        too: the accepted fail-closed cost. A group with no Succession between (an AnimationGroup or
        LaggedStart member ending early) is not held to it. Each leaf's path and families are
        read once per compile."""
        from .restores import restores

        found: dict = {}  # id(outermost group) -> (group, [(leaf, path)])
        movers: dict = {}  # id(outermost group) -> [(leaf, path)], every restoring remover in it
        for leaf in self.items:
            if not isinstance(leaf, Animation) or isinstance(leaf, AnimationGroup):
                continue
            path, x = [], leaf
            while True:
                place = self.places.get(id(x))
                parent = played(place.parent) if place is not None and place.parent is not None else None
                if not isinstance(parent, AnimationGroup):
                    break
                path.append((parent, place.index))
                x = parent
            if not path or not self._remover_families(leaf) or not restores(leaf):
                continue
            top = path[-1][0]
            movers.setdefault(id(top), []).append((leaf, path))  # the remedy moves each, Succession or not
            if not any(isinstance(g, Succession) for g, _ in path):
                continue  # no hand-off between the remover and the play's clean-up
            if self._ends_the_play(path):
                continue  # the structure puts its end on the play's
            found.setdefault(id(top), (top, []))[1].append((leaf, path))
        for key, (top, offenders) in found.items():
            raise NotImplementedError(self._clean_up_message(top, offenders, movers[key]))

    def _ends_the_play(self, path) -> bool:
        """Whether the structure alone ends the remover with the play (C3's ruling, checked
        against Manim CE 0.20.1's `Succession.interpolate`, which hands off only when
        `rate_func(alpha) * max_end_time` reaches the active member's end, so under linear
        or smooth its last member ends at alpha 1, and `finish()` closes any hair at the
        play's end): at every level of `path` (innermost first) the remover's branch is the
        container's last member, the container having one member, or being of a class on a
        closed list (`Succession`, and `Circumscribe`, which overrides none of its timing; an
        author's subclass may, so it is not on it; never an AnimationGroup given lag 1) with
        lag_ratio exactly 1 and the rate function `linear` or `smooth` itself; and the
        outermost group ends the play: a play of its own (a root child), or a member of a
        root child `Parallel` whose members all have fixed lengths, its run time at least
        each of theirs as the release computes them in float64 (`_manim_run_time`; Manim's
        play runs `max(run_time)`, `Scene.get_run_time`, and cleans up at its end). A length
        the solve sets (elastic, `.until`) or a placement (`.at`) anywhere in the timeline
        refuses (`_slack`; the low read: a pin on a `Sequential` the root's children flatten
        hides from the path, and the solve could still give the group slack past the
        remover's end). On Manim's frame clock every group of the path, one-member groups
        included, is under `linear` or `smooth` itself as well: there a rate that reaches 1
        early, even on a one-member group, hands the remover off before the play's end (a
        squished Circumscribe draws its frame restored from half-way, where the release draws
        the ended flash: `tests/parity/goldens/clean_up_single.json`); and no `Succession` of
        the path is one whose last member this compile finishes before the group's own end
        (`_f1_padded`: Manim's loop hands it off early, and the build writes its restore there
        while the release keeps the object listed to the play's end). The container rules are
        `_path_holds`'s."""
        if self._path_holds(path) is not None:
            return False
        if self._slack() is not None:
            return False  # a pin or an elastic length anywhere: the solve may give a group slack
        top = path[-1][0]
        kids = self._root_children()[0]
        if any(c is top for c in kids):
            return True  # `_path_holds` held it fixed
        place = self.places.get(id(top))
        par = played(place.parent) if place is not None and place.parent is not None else None
        if not isinstance(par, Parallel) or all(c is not par for c in kids) or not _pinless(par):
            return False  # a pinned Parallel's length is the solve's, not its longest member's
        members = [played(m) for m in par.items]
        if not all(_fixed(m) for m in members):
            return False
        R = _manim_run_time(top)
        return all(R >= _manim_run_time(m) for m in members)

    def _slack(self):
        """The first item of the timeline the solve may give or take time from (a placement,
        `.at`; an end the solve meets, `.until`; an elastic length), else None. Read on the
        items as written, every one of them, so no flattening hides one."""
        return next((x for x in self.items if not _pinless(x)
                     or isinstance(x, Animation) and x.length[0] == "elastic"), None)

    def _path_holds(self, path) -> str | None:
        """Why the structure of `path` (innermost first) does not end the remover with its
        outermost group, else None: at each level the remover's branch is the container's
        last member; a container of more than one member is a `Succession` or `Circumscribe`
        by identity with lag_ratio exactly 1 under `linear` or `smooth` itself; every
        container has a fixed length and no placement (`.at`, `.until`), so the solve gives
        it no slack; on Manim's frame clock each is under `linear` or `smooth` itself, and no
        `Succession` of it is one this compile finished early (`_f1_padded`)."""
        from palladion.animation.indication import Circumscribe
        from palladion.rate import linear, smooth

        manim, padded = self._manim_clock(), self.__dict__.get("_f1_padded", {})
        for g, k in path:
            G, n = f"the {type(g).__name__} at {_line(g)}", len(g.animations)
            straight = g.rate_func is linear or g.rate_func is smooth
            if manim and not straight:
                return f"{G} is not under linear or smooth, which Manim's frame clock needs here"
            if k != n - 1:
                return f"the remover is not in the last member of {G}"
            if n > 1 and not (type(g) in (Succession, Circumscribe) and g.lag_ratio == 1 and straight):
                return (f"{G} has more than one member and is not a Succession or Circumscribe with lag_ratio 1 "
                        "under linear or smooth")
            if not _fixed(g):
                return f"{G} has a length the solve sets or a placement (.at, .until)"
            if manim and id(g) in padded:
                return f"{G} finishes its last member before its own end under Manim's frame clock"
        return None

    def _clean_up_message(self, top, offenders, movers) -> str:
        """The refusal of `_check_clean_ups`: the facts of the first remover (where this build
        writes the restore and where Manim does), and the remedy where C3's closed list offers
        one (`_no_moved_form`): every remover in the group whose clean-up restores plays as a
        play of its own right after the group, with no group above it, each as written (inside
        the authored composite that holds it, under its wrapper), the rest keeping its
        grouping. Elsewhere it says no form builds yet, and why."""
        from palladion.mobject.handle import family_nodes

        from .restores import entry_of

        leaf, path = offenders[0]
        W, G = type(leaf).__name__, type(top).__name__
        try:
            tops = family_nodes(list(leaf.removes()), W)
            name = _name(tops[0]) if tops else "object"
        except Exception:  # noqa: BLE001 (a declaration that does not answer here)
            name = "object"
        kind, entry = entry_of(leaf)
        if kind == "delegating" and getattr(leaf, "anim", None) is not None:
            kind, entry = entry_of(leaf.anim)
        how = (f"Manim CE's {entry.clean_up}" if entry is not None else
               f"{W} is not among the animations this build knows to restore or not, so its clean-up is taken as "
               "restoring")
        facts = (f"{W} at {_line(leaf)} removes the {name} inside the {G} at {_line(top)}, and its clean-up restores "
                 f"it ({how}). This build writes that restore at {W}'s own end; Manim CE writes it only at the {G}'s "
                 "clean-up, when the play ends. Between the two, the picture may differ")
        units = []
        for x, p in movers:
            unit = self._moved_unit(x, p)
            if all(u is not unit for u in units):
                units.append(unit)
        why = self._no_moved_form(top, movers)
        if why is not None:
            return (f"{facts}. No form of this builds yet: this build does not yet hold that restore until the "
                    f"{G}'s clean-up, and the remedy that moves the remover out is not offered here ({why}).")
        names = [f"{type(u).__name__} at {_line(u)}" for u in units]
        listed = names[0] if len(names) == 1 else ", ".join(names[:-1]) + " and " + names[-1]
        one = len(names) == 1
        return (f"{facts}. To build: take {listed} out of the {G} at {_line(top)} and play "
                f"{'it as a play' if one else 'each as a play'} of its own right after it, in the order written, with "
                f"no group above {'it' if one else 'them'} (drop a group left empty). This changes the scene's "
                f"timing: {'the remover' if one else 'each remover'} then plays on its own, not alongside its old "
                f"siblings, so this form does not keep the authored choreography.")  # nothing downstream adds a period

    def _moved_unit(self, leaf, path):
        """What the remedy moves for `leaf`: the outermost authored composite below the
        outermost group that holds it (a library group such as Circumscribe, kept whole), else
        `leaf`, each named by its wrapper where it stands in for one (a ChangeSpeed)."""
        return self._moved_unit_at(leaf, path)[0]

    def _moved_unit_at(self, leaf, path):
        """`(unit, k)`: `_moved_unit`'s unit and the index in `path` of the first group above it."""
        from .composition import LaggedStart, LaggedStartMap

        plain = (AnimationGroup, Succession, LaggedStart, LaggedStartMap)
        unit, at = leaf, 0
        for j, (g, _) in enumerate(path[:-1]):
            if type(g) not in plain:
                unit, at = g, j + 1
        wrapped = self._wrapped()
        while id(unit) in wrapped:
            unit = wrapped.pop(id(unit))
        return unit, at

    def _wrapped(self) -> dict:
        """`{id(stand-in): wrapper}` of every wrapper played through its stand-in (a ChangeSpeed)."""
        return {id(self.stood[id(w)]): w for w in self.__dict__.get("_wrappers", ()) if id(w) in self.stood}

    def _no_moved_form(self, top, movers) -> str | None:
        """Why the clean-up refusal's remedy is not offered for `top`, else None. C3's closed
        list offers the move only where it is known to build as worded: `top` is a play of
        its own (a root child, so no Parallel is left with one member and no wrapper holds
        it), a group the author composed (not a library animation such as Circumscribe), and
        no group above a moved unit is a map constructor (LaggedStartMap: its members are
        made, not written), stands in for a wrapper (a ChangeSpeed of a group), or has a
        run_time given (the move would retime it); a moved unit, played on its own, passes
        the refusal's container rules (`_path_holds` over the groups it keeps), so the move
        does not leave a scene refused again; and nothing in the timeline is placed or
        pinned (`.at`, `.until`), which the plays the move adds after the group would shift
        or leave unsolvable."""
        from .composition import LaggedStart, LaggedStartMap

        G = type(top).__name__
        kids, _ = self._root_children()
        if all(k is not top for k in kids):
            return f"the {G} at {_line(top)} is not a play of its own"
        if type(top) not in (AnimationGroup, Succession, LaggedStart):
            return (f"the {G} at {_line(top)} is not a plain group (AnimationGroup, Succession or LaggedStart), "
                    "so its members are not moved out")
        wrapped = self._wrapped()
        for leaf, path in movers:
            unit, at = self._moved_unit_at(leaf, path)
            for g, _ in path[at:]:
                if isinstance(g, LaggedStartMap):
                    return f"the remover is one the LaggedStartMap at {_line(g)} makes"
                if id(g) in wrapped:
                    w = wrapped[id(g)]
                    return f"the {type(w).__name__} at {_line(w)} holds a group above the remover"
                if getattr(g, "_run_time_given", False):
                    return f"the {type(g).__name__} at {_line(g)} has a run_time given, which the move would change"
            kept = path[:at]
            if any(isinstance(g, Succession) for g, _ in kept):
                why = self._path_holds(kept)
                if why is not None:
                    return (f"moved out as a play of its own, the {type(unit).__name__} at {_line(unit)} would be "
                            f"refused again: {why}")
        why = self._remainder_holds(top, movers)
        if why is not None:
            return why
        pins = [x for x in self.items if not _pinless(x)]
        if pins:
            p = pins[0]
            return (f"the {type(p).__name__} at {_line(p)} is placed ({'.at' if p._at is not None else '.until'}), "
                    f"and the plays the move adds after the {G} would shift what it is placed against")
        return None

    def _remainder_holds(self, top, movers) -> str | None:
        """Why what the move leaves is not known to build, else None (the low read: a kept
        member's window moved off the frame grid). The compile refuses a group with intervals
        of its own inside a `Succession` whose window there is not whole frames
        (`_sampled_group`); so in every `Succession` the move takes a member from (or
        shortens one of), each kept member that is a group, where the move changes its start
        or its length, still has a window of whole frames in the Succession's own time. The groups' own timings, exactly as Manim
        builds them (`_build_timings`); nothing is solved or evaluated. A kept leaf, and the
        lengths the root's plays take, are as any play's (the compile places them)."""
        from .composition import _exact

        f = self.core.frame
        units: dict = {}
        on_path: set = set()
        for leaf, path in movers:
            unit, at = self._moved_unit_at(leaf, path)
            units[id(unit)] = unit
            on_path |= {id(g) for g, _ in path[at:]}

        def whole(t) -> bool:
            return T.to_flicks(t) % f == 0

        def left(g) -> tuple:
            """(the length `g` is left, why not known to build)."""
            lag, t, ends = _exact(g.lag_ratio), 0, []
            for m, (s, e) in zip(g.animations, g.timings, strict=True):
                if id(m) in units:
                    continue
                length = _exact(m.run_time)
                if id(m) in on_path:
                    length, why = left(m)
                    if why is not None:
                        return None, why
                    if length is None:
                        continue  # left empty: dropped
                if isinstance(g, Succession) and isinstance(m, AnimationGroup) and (t, t + length) != (s, e) \
                        and not (whole(t) and whole(length)):
                    return None, (f"the {type(m).__name__} at {_line(m)} would run {_seconds(t)} s to "
                                  f"{_seconds(t + length)} s into the {type(g).__name__} at {_line(g)}, not whole "
                                  f"frames (written: {_seconds(s)} s to {_seconds(e)} s)")
                ends.append(t + length)
                t = t + length * lag
            return (max(ends) if ends else None), None

        _, why = left(top)
        return None if why is None else f"what the move leaves would not build as written: {why}"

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
        scene's time and a runtime input always move, and so do a trail's drawn window and an
        item of a flex or grid (its flow's lengths and poses), an avoiding node where a pose
        re-chooses it.
        Asked for a refusal, with `span` the suspension's interval: a runtime input is fixed
        for the render and does not move, and a value moves where a clip of it, whoever wrote
        it, may change it within the span (`_clip_meets`, by the clip's own interval). The
        freeze asks without `span`: a hold where nothing moves is harmless.
        Where nothing moves, following is holding (`_freeze_plan` writes no warp, G1 counts
        nothing)."""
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
            elif any(w is item or id(w) not in self.places or not self._ordered(w, item) for w in (*leaves, *steps)):
                return True
            elif prop == "visible" and not leaves and len(n.clips(prop)) > len(steps):
                return True  # a visibility clip neither an animation nor presence wrote (a core tween)
            if prop != "geometry":
                push(n.base(prop))
                return isinstance(n, N.Morph) and prop in _MORPH_STYLE_PROPS and value(n, "morph_progress")
            return False

        def geometry(n) -> bool:
            for k in ("points", "components"):
                push(getattr(n, k, ()))
            return isinstance(n, N.StepTrail)

        def placed(n) -> bool:  # the evaluator's own rule: a flow's lengths and poses move its items
            if n.avoid is not None:
                return any(q.container is n and not q.sets for q in poses)
            return isinstance(n.parent, N._Container)

        def world(n, frame) -> bool:
            while n is not None and n is not frame:
                if any(value(n, k) for k in _TRANSFORM_PROPS) or (isinstance(n, N.Glyph) and value(n, "choice")):
                    return True
                if placed(n):
                    return True
                n = n.parent
            return False

        def box(t) -> bool:
            curve = False
            for m in _subtree(t.node):
                if any(value(m, k) for k in _GEOMETRY_PROPS) or (isinstance(m, N.Glyph) and value(m, "choice")):
                    return True
                if geometry(m) or world(m, t.frame):
                    return True
                if has(m, "geometry") and any(c.kind == "warp" for c in m.clips("geometry")) and world(m, None):
                    return True
                curve = curve or isinstance(m, N.ParametricCurve)
            m = t.frame if curve else None
            while m is not None:
                if any(value(m, k) for k in _LINEAR_PROPS) or (isinstance(m, N.Glyph) and value(m, "choice")):
                    return True
                m = m.parent
            return False

        def prop_of(n, pid):
            return next((k for cls in type(n).__mro__ for k, v in vars(cls).items()
                         if isinstance(v, N.Prop) and v.pid == pid), None)

        for k in ("points", "components"):
            push(getattr(node, k, ()))
        seen: set = set()
        while stack:
            x = stack.pop()
            if id(x) in seen:
                continue
            seen.add(id(x))
            if x.args:
                stack.extend(x.args)
            elif x.op == Op.Time or (x.op == Op.RuntimeInput and span is None):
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
        clock = kw["during"] if isinstance(kw["during"], Clock) else self._f1_of(kw["during"])
        if clock is not None:
            kw["during"], kw["rate"] = clock.interval, _rate_on(clock, kw.get("rate"))
        if _draws_nothing(node):
            return None
        self._touch(node)
        release = self.released(node, prop, clock.own if clock is not None and clock.own is not None else kw["during"])
        if release is None:
            return None
        self._wrote(node, prop, planar=_about_out(kw.get("start", FROM_CURRENT)) and _about_out(kw.get("to")),
                    additive=bool(kw.get("additive")))
        clip = self._exprs(node.tween(prop, site=self.current.site, release=release, **kw))
        if clock is not None:
            self._on_clock(clock, node, prop, clip, additive=bool(kw.get("additive")))
        self._clip_written(node, prop, (), None if release or kw.get("additive")
                           else _tween_end(clip.start, clip.end, kw.get("rate"), prop),
                           begin=None if kw.get("additive") else _tween_at(clip.start, clip.end, kw.get("rate"), prop,
                                                                           0.0))
        return clip

    def spring(self, node: Node, prop: str, **kw):
        if _draws_nothing(node):
            return None
        self._touch(node)
        release = self.released(node, prop, kw["during"])
        if release is None:
            return None
        self._wrote(node, prop)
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
        clock = during if isinstance(during, Clock) else self._f1_of(during)
        if clock is not None:
            during, fn = clock.interval, _on(clock, fn)
        if not hasattr(node, "warp"):
            raise TypeError(f"{type(self.current).__name__}: a {node.type_name} node has no geometry to warp")
        if _draws_nothing(node):
            return None
        self._touch(node)
        release = self.released(node, "geometry", clock.own if clock is not None and clock.own is not None else during)
        if release is None:
            return None
        self._wrote(node, "geometry")
        clip = self._exprs(node.warp(fn, during=during, release=release, site=self.current.site, **kw))
        if clock is not None:
            self._on_clock(clock, node, "geometry", clip)
        self._clip_written(node, "geometry", (), None)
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
        exprs = [x for v in (clip.start, clip.end, clip.rate, *clip.expr) for x in _values(v)]
        if (clock.start, clock.end) != (0, 1) and _reads_live(exprs):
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
                if w is m or not (self._before(w, g) or self._before(g, w)):
                    raise NotImplementedError(
                        f"{type(m).__name__} writes {_name(node)}'s {prop} on its lagged group's clock, a clip over "
                        f"the group's whole interval whatever its window, and {type(w).__name__} writes it too while "
                        "that interval lasts, where the engine holds one clip of a property at a time: play them one "
                        "after the other in a Succession or a Sequential, so each has its own interval")

    def _assign_during(self) -> None:
        """Each animation's own interval (`Animation.during`), before any is asked anything."""
        for it in self.items:
            if isinstance(it, Animation):
                it.during = None
        for a, iv in self.leaves:
            a.during = iv
        for *_, a, iv in self.remapped:
            a.during = iv
        for a, iv in self.member_clips:
            a.during = iv

    def _clip_written(self, node: Node, prop: str, by: tuple, end, begin=_current) -> None:
        """Records a clip written on `node.prop` for `held`: the leaf it is written over,
        its authors, `end(current) -> components` (None where its end is not known at
        compile), and `begin(current)`, the value it starts from (the current value by
        default; a tween's under its rate; None where it is not known: an additive tween's)."""
        self.written.setdefault((id(node), prop), []).append((self.current, tuple(by) or (self.current,), end,
                                                              begin))

    # -- what an animation's hooks ask (`Animation._plan`, `Animation._check`) ------------
    def _hooks(self, name: str) -> None:
        """Asks every animation of the tree, each lagged group and each of its members, in
        authored order, its hook `name` with this compiler."""
        for it in self.items:
            if isinstance(it, Animation):
                if name == "_plan" and (it.__dict__.get("_deferred") or getattr(it, "_result_source", None) is not None):
                    self.lens.prepare(it)
                getattr(it, name)(self)

    def _updaters(self, name: str) -> None:
        """Hands the updater emitter every handle the scene and its timeline reach, in
        Manim's update order (`reachable`: the scene's handles in `scene.mobjects` order,
        each before its members), once per compile per phase, through the handle class's
        hook `name` (`Mobject._plan_updaters`, before the leaves' clips are written, where
        `stepped` and `live` are declared; `Mobject._emit_updaters`, after them, where
        `writers` is known). The SDK's hooks do nothing; the emitter fills them, so the
        timeline imports nothing of it."""
        from palladion.mobject.handle import Mobject
        from palladion.mobject.membership import reachable

        handles = self.__dict__.get("_reached")
        if handles is None:
            handles = self.__dict__["_reached"] = reachable(list(self.s._handles) + self.s._timeline_handles())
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
        """Whether `a` is proved to end no later than `b` starts by the timeline's structure
        alone (see `_before`): what an animation's check orders two items by. Both are
        items of this timeline."""
        return self._before(a, b)

    def clock(self, item: Item) -> Clock:
        """The clock `item`'s own clips run on (`Clock`): for a member of a lagged group
        that writes clips of its own (its `_write_clips` is handed its own interval), the
        outermost group's, with the member's exact window on it; else `item`'s own
        interval, with the window (0, 1). Pass it as `during` to `warp` and `tween`, and
        make a node that captures at its start (a `Morph`) `during=clock.interval`.

        Under `Scene(frame_clock="manim")` a play's leaf or lagged group answers its F1
        clock (`Clock`: its root child's frames, Manim's alpha), and a lagged group's member
        the group's, windowed."""
        got = self.member_clock.get(id(item))
        if got is not None:
            return got
        got = self.__dict__.get("_f1", {}).get(id(item))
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
        if any(_follows(x, prop) for x in chain for prop in ("translation", "rotation", "angle", "scale")):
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

    def recorded(self, node: Node, prop: str) -> bool:
        """Whether every clip on this property was recorded by the timeline,
        including clips written inside a group but not a raw core tween."""
        return len(node.clips(prop)) == len(self.written.get((id(node), prop), ()))

    def held(self, node: Node, prop: str, *, at: Item, base=_current,
             alongside: tuple = ()) -> tuple[float, ...] | None:
        """The components `node.prop` holds when `at` starts, read from the clips written
        (in `Animation._check`): the base, then the end of each clip the tree proves to end
        before `at` starts, in that order. None when that is not a number known at compile:
        an expression, a clip the tree does not order against `at` or against another one
        before it, a clip whose end is not a number (a spring, an additive tween, a value
        reading the engine's state), or a clip on the property this compile did not write.
        `at`'s own clips (and a group's clip `at` alone writes) are not before it, nor are
        those of the leaves `alongside`, which the tree proves start with `at`, when they
        last (a warp's capture leaves those out; one of no length it takes).
        A morph's terminal paint, not its node's authoring default, is the
        starting value of a later paint clip. Its caller passes that base."""
        recs = self.written.get((id(node), prop), [])
        p = getattr(type(node), prop)
        clips = node.clips(prop)
        if not self.recorded(node, prop):  # a clip this compile did not write
            return None
        value = _numbers(node.base(prop) if base is _current else base, p.components)
        if value is None:
            return None
        before = []
        own = (at, *alongside)
        for k, (leaf, by, end, _) in enumerate(recs):
            if alongside and clips[k].interval.max == 0 and (any(leaf is x for x in own) or
                                                             all(any(b is x for x in own) for b in by)):
                return None  # in force at the instant the capture is taken: not proved
            if leaf is at or by == (at,) or (alongside and (any(leaf is x for x in own) or
                                                            all(any(b is x for x in own) for b in by))):
                continue
            if self._before(leaf, at):
                before.append((k, leaf, end))
            elif not self._before(at, leaf):
                return None
        for i, (k, a, _) in enumerate(before):  # each pair ordered: a chain, in the tree's order
            for j, b, _ in before[i + 1:]:
                if a is not b and not self._before(a, b) and not self._before(b, a):
                    return None
        before.sort(key=lambda r: sum(1 for o in before if o[1] is not r[1] and self._before(o[1], r[1])))
        for _, _, end in before:
            if end is None:
                return None
            try:
                value = _numbers(end(value), p.components)
            except (TypeError, ValueError, AttributeError, ArithmeticError):
                return None  # a value that needs the engine's state, not numbers
            if value is None:
                return None
        return value

    def beside(self, node: Node, prop: str, *, at: Item) -> list[tuple[tuple, tuple | None, tuple | None]]:
        """The clips written on `node.prop` that the tree orders neither before nor after
        `at` (in `Animation._check`): each as `(authors, start, end)`, the components it
        starts from (`held` at its leaf) and those it ends on, each None where that is not
        a number known at compile: each end as the clip writes it (a tween's under its rate),
        from the value held when it starts where it reads that. `at`'s own clips are not
        among them."""
        out = []
        components = getattr(type(node), prop).components

        def known(f, cur):  # an end that does not read the current value is known without it
            if f is None:
                return None
            try:
                return _numbers(f(cur), components)
            except (TypeError, ValueError, AttributeError, ArithmeticError):
                return None  # a value that needs the engine's state, or the current value that is not known

        for leaf, by, end, begin in self.written.get((id(node), prop), []):
            if leaf is at or by == (at,) or self._before(leaf, at) or self._before(at, leaf):
                continue
            cur = self.held(node, prop, at=leaf)
            out.append((by, known(begin, cur), known(end, cur)))
        return out

    def _touch(self, node: Node) -> None:
        self.touched.setdefault(id(node), (node, self.current))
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

    def _wrote(self, node: Node, prop: str, stretches: bool = False, from_scene: bool = False,
               chain: object = None, planar: bool = False, deepens: bool = False, by: tuple = (),
               additive: bool = False) -> None:
        """Who writes a node's property, who turns a node and who stretches it: a stretch
        along the scene's axes of a node another animation turns is a shear, which its
        transform cannot hold. A clip on a read-only handle's node by any item but its
        owner is refused here (`handle.read_only`)."""
        self._refuse_read_only(node, prop, by or (self.current,))
        self.leaf_writers.setdefault((id(node), prop), []).append(self.current)
        if not additive:
            self.absolute_writers.setdefault((id(node), prop), []).append(self.current)
        self.authors.setdefault((id(node), prop), []).extend(by or (self.current,))
        for a in by or (self.current,):
            self.written_by.setdefault(id(a), {})[id(node)] = node
        if prop in ("angle", "rotation"):
            self.turners.setdefault(id(node), []).append(self.current)
        if prop == "rotation" and not planar:  # a writer not known to stay about OUT may tilt it
            self.tilters.setdefault(id(node), []).append((node, self.current, chain))
        if stretches:
            self.stretchers.setdefault(id(node), []).append((node, self.current))
        if prop in ("angle", "rotation"):
            self.frame_turners.setdefault(id(node), []).append((self.current, chain))
        if stretches:
            self.frame_stretchers.setdefault(id(node), []).append((node, self.current, chain))
        if from_scene:
            self.scene_turners.setdefault(id(node), []).append((self.current, chain))
        if deepens:
            self.deepeners.setdefault(id(node), []).append((self.current, chain))

    def _refuse_read_only(self, node: Node, prop: str, writers: tuple) -> None:
        """READ_ONLY_HANDLE, at the writer's line, when `node` is a read-only handle's
        (`handle.read_only`, marked on the node however the write reaches it) and a writer
        of its clip is not that handle's owner (`_owned_by`)."""
        from palladion.mobject.handle import read_only_by, read_only_node, refuse_read_only

        h = read_only_node(node)
        if h is None:
            return
        owner = read_only_by(h)[0]
        for w in writers:
            if w is not None and not self._owned_by(w, owner) and not self.lens.permits(w, node):
                refuse_read_only(h, f"{type(w).__name__}'s clip on {prop}", site=w.site)

    def _foreign_to(self, node: Node, item: Item) -> bool:
        """Whether `node` is read-only (`handle.read_only`) and `item` does not write as its owner."""
        from palladion.mobject.handle import read_only_by, read_only_node

        h = read_only_node(node)
        return h is not None and not self._owned_by(item, read_only_by(h)[0]) and not self.lens.permits(item, node)

    def _owned_by(self, w: Item, owner) -> bool:
        """Whether `w` writes as `owner`: it is the owner, a copy of it (`Item.copy`, the
        stand-in a wrapper plays, followed back through `_copy_of`), the stand-in played in
        the owner's place, or an item one of those holds."""
        x = w
        while x is not None:
            if x is self.stood.get(id(owner)):
                return True
            y = x
            while y is not None:
                if y is owner:
                    return True
                y = y.__dict__.get("_copy_of")
            place = self.places.get(id(x))
            x = place.parent if place is not None else None
        return False

    def _check_stretches(self) -> None:
        """Refuses an uneven stretch of a node another animation turns, unless the stretch
        is proved to come before every turn: the two in one Sequential or Succession, the
        stretch's branch listed first (a straight run of the timeline keeps its order;
        under any other parent the order is left to the solve, and refused)."""
        for nid, writers in self.stretchers.items():
            for node, a in writers:
                others = [t for t in self.turners.get(nid, ()) if t is not a and not self._before(a, t)]
                if others:
                    raise NotImplementedError(
                        f"{type(a).__name__} stretches {_name(node)} unevenly, and {type(others[0]).__name__} turns "
                        "it: along the scene's axes the stretch of a turned node is a shear, which a node's transform "
                        "cannot hold. Stretch it before the timeline (a base edit), or write the shear as a warp "
                        "(ApplyMatrix, V5)")
        self._check_member_turns()

    def _check_tilts(self) -> None:
        """Refuses a turn about OUT lowered from the scene's coordinates (an `angle` change
        with `from_scene`), or a scale uneven in depth alone (`deepens`), not proved to come
        before every writer of the `rotation` of its node, or of a node it is drawn inside,
        that is not known to stay about OUT: a node's transform is `T · R · Rz(angle) · S`,
        so once `R` above or at it is not about OUT, a change of `angle` turns the node
        about its own normal, not the scene's OUT, and a scale in depth stretches along a
        tilted axis. Writers are told apart by their chain, so two in one group, which run
        together, are weighed against each other. A clip of the node's own angle is what
        that transform draws, and is not refused."""
        from palladion.mobject.lowering import _chain

        changes = [(nid, a, a_chain, "turns {} about OUT") for nid, ws in self.scene_turners.items()
                   for a, a_chain in ws]
        changes += [(nid, a, a_chain, "stretches {} in depth") for nid, ws in self.deepeners.items()
                    for a, a_chain in ws]
        for nid, a, a_chain, what in changes:
            node = self.touched[nid][0]
            for n in (node, *_chain(node)):
                later = [t for _, t, t_chain in self.tilters.get(id(n), ())
                         if not _one_chain(a_chain, t_chain) and not self._before(a, t)]
                if later:
                    whose = "its rotation" if n is node else f"the rotation of {_name(n)}, which draws it"
                    raise NotImplementedError(
                        f"{type(a).__name__} {what.format(_name(node))}, and {type(later[0]).__name__} writes "
                        f"{whose}, which may turn it out of the plane, before it or beside it: that change of a "
                        "node turned out of the plane is not available yet (its angle would turn it about its own "
                        "normal, its depth scale stretch it along a tilted axis). Make the change before the "
                        "rotation is written")

    def _check_member_turns(self) -> None:
        """Refuses a member's turn taken from the scene's coordinates (`Change.from_scene`)
        while a node it is drawn inside is stretched unevenly, and a member's uneven stretch
        while one is turned, unless the member's change is proved to come first: its map is
        taken into that node's frame as it stands at its start, where it is the same map only
        while the frame does not turn or stretch the plane unevenly
        (`lowering._member_changes`). After it, the owner carries it as Manim's points are
        carried. A clip of a member's own angle asks nothing of the scene's coordinates, and
        one chain's edits of an owner and its member are ordered by its lowering
        (`lowering._in_start_frame`)."""
        from palladion.mobject.lowering import _chain

        def refuse(inner, node, outer, owner, what):
            raise NotImplementedError(
                f"{type(inner).__name__} {what[0].format(_name(node))}, drawn inside {_name(owner)}, and "
                f"{type(outer).__name__} {what[1].format(_name(owner))}: through the owner's transform the member's "
                "change is a shear, which its node cannot hold. Change the member first in a Sequential, or animate "
                "the owner")

        for nid, turns in self.scene_turners.items():
            node = self.touched[nid][0]
            for owner in _chain(node):
                for _, s, s_chain in self.frame_stretchers.get(id(owner), ()):
                    for t, t_chain in turns:
                        if not self._before(t, s) and not _one_chain(t_chain, s_chain):
                            refuse(t, node, s, owner, ("turns {}", "stretches {} unevenly"))
        for nid, writers in self.frame_stretchers.items():
            for node, a, a_chain in writers:
                for owner in _chain(node):
                    for t, t_chain in self.frame_turners.get(id(owner), ()):
                        if not self._before(a, t) and not _one_chain(a_chain, t_chain):
                            refuse(a, node, t, owner, ("stretches {} unevenly", "turns {}"))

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
        from palladion.expr import Expr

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
                               deepens=any(c.deepens for *_, c in ws),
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
        for a, iv in self.leaves:
            self.current = a
            a.emit(self, iv)
        changes = {id(a): a.changes() for *_, a, _ in self.remapped}  # each member asked once
        for *_, a, _ in self.remapped:
            self._record_changes(a, changes[id(a)])
        runs: dict[int, tuple] = {}
        for g, k, span, a, iv in self.remapped:
            if id(a) in self.fold_of:
                group, token, index = self.fold_of[id(a)]
                runs.setdefault(token, (group, []))[1].append((index, a, iv))
                continue
            self.current = a
            for c in changes[id(a)]:
                # it ends on its finish, not on the last sample of the group's clock
                self.change(Change(c.node, c.prop, g.member_value(k, span, c), finish=_finish_of(c),
                                   stretches=c.stretches, from_scene=c.from_scene, chain=c.chain,
                                   deepens=c.deepens, by=c.by), iv)
        for group, run in runs.values():
            self._emit_folded(group, run, changes)
        for a, iv in self.member_clips:  # a lagged group's member, on its own interval
            self.current = a
            a._write_clips(self, iv)
        self.current = None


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
    """Whether `clock`'s progress is the animation's own (no window, no F1 alpha)."""
    return (clock.start, clock.end) == (0, 1) and clock.scale is None


def _on(clock: Clock, fn):
    """`fn(p, x, y)` of the animation's progress, as a map of `clock`'s progress."""
    if _trivial(clock):
        return fn
    return lambda p, x, y: fn(clock.progress(p), x, y)


def _rate_on(clock: Clock, rate):
    """A tween's rate of the animation's progress (None: linear), as a rate of `clock`'s.
    Under F1 the progress runs past 1, so linear is Manim's, which clamps there."""
    if _trivial(clock):
        return rate
    if rate is None:
        if clock.scale is None:
            return clock.progress
        from palladion.rate import linear

        return lambda p: linear(clock.progress(p))
    return lambda p: rate(clock.progress(p))


def _draws_nothing(node: Node) -> bool:
    """Whether `node` draws nothing and holds nothing at any instant: a path of no control
    points (its points are fixed at build; a clip never adds one) with no children (a
    handle's `VMobject()` with no points, a Table's dummy corner). Manim interpolates such a
    mobject to no effect, so the compile writes nothing on it: no clip, and it is not an
    object the animation acts on (`never_on_screen`). A read of one of its properties sees
    its base (a named difference: Manim's colour of it changes, which draws nothing)."""
    from palladion.core.nodes import ExprPath, Path

    return isinstance(node, (Path, ExprPath)) and len(node.points) == 0 and not node.children


def _about_out(q) -> bool:
    """Whether a quaternion value is known to be a turn about OUT (x = y = 0)."""
    if hasattr(q, "tolist"):  # an array, as the core takes one
        q = q.tolist()
    return (isinstance(q, (tuple, list)) and len(q) == 4
            and all(isinstance(c, (int, float)) and c == 0 for c in q[:2]))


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
    from palladion.mobject.frame import unit_quaternion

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


def _follows(node: Node, prop: str) -> bool:
    """Whether `node.prop`'s authored value follows an expression of live state (`always`,
    a `live` read, the scene's time) or of a runtime input: what Manim keeps by an
    updater. A path's `geometry` follows one when its control points do (an expression
    path's points)."""
    from palladion.expr import Expr

    from .composition import _reads_live

    if prop == "geometry":
        v = getattr(node, "points", None)
        v = v if isinstance(v, tuple) else ()
    else:
        v = node.base(prop)
        v = v if isinstance(v, tuple) else (v,)
    exprs = [x for x in v if isinstance(x, Expr)]
    return bool(exprs) and (_reads_live(exprs) or any(x.has_runtime_input for x in exprs))


def _function_follows(node: Node) -> bool:
    """Whether `node` is drawn from a function (a traced curve, or a surface of one) whose
    components read live state or a runtime input: what Manim keeps by an updater that
    redraws it (`always_redraw`). Not a followed property (`_follows`): the freeze does not
    hold it, and its suspension is the following-function refusal's."""
    from palladion.core.nodes import ParametricCurve, Surface
    from palladion.expr import Expr

    from .composition import _reads_live

    if not isinstance(node, (ParametricCurve, Surface)) or getattr(node, "components", None) is None:
        return False
    exprs = [x for x in node.components if isinstance(x, Expr)]
    return bool(exprs) and (_reads_live(exprs) or any(x.has_runtime_input for x in exprs))


def _followed(node: Node) -> list[str]:
    """The animatable properties of `node` that follow an expression, by name; a path's
    points that follow one among them, as `geometry` (an expression path's), which the
    freeze holds by an identity warp (`_held_point`), so a frozen object is held whole."""
    from palladion.core.nodes import Prop

    names = [k for cls in type(node).__mro__ for k, v in vars(cls).items() if isinstance(v, Prop)]
    return [k for k in dict.fromkeys(names) if _follows(node, k)]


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


class PointsNotHeldWarning(UserWarning):
    """A path whose points follow an expression, left following under a play that animates
    it, where Manim keeps it frozen (`Compiler._frame_unproved` names why)."""


def _linear(rotation, angle, scale):
    """A node's local linear part, rows, as the engine makes it (scene.cpp `local_transform`):
    R(rotation, at unit length; the identity where it has none) Rz(angle) diag(scale)."""
    import math

    x, y, z, w = rotation
    n = math.sqrt(x * x + y * y + z * z + w * w)
    x, y, z, w = (x / n, y / n, z / n, w / n) if n > 0 and math.isfinite(n) else (0.0, 0.0, 0.0, 1.0)
    r = ((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
         (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
         (2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)))
    c, s = math.cos(angle[0]), math.sin(angle[0])
    rz = ((c, -s, 0.0), (s, c, 0.0), (0.0, 0.0, 1.0))
    return tuple(tuple(sum(r[i][k] * rz[k][j] for k in range(3)) * scale[j] for j in range(3)) for i in range(3))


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
# (`_moves_during`), and a morph's style its progress.
_TRANSFORM_PROPS = ("translation", "rotation", "angle", "scale")
_LINEAR_PROPS = ("rotation", "angle", "scale")
_GEOMETRY_PROPS = ("trim_start", "trim_end", "dash_offset", "morph_progress", "geometry")
_MORPH_STYLE_PROPS = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")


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


def _as_member(item) -> str:
    """How an item of a Sequential is written as a member of the Succession F2's remedy
    names: a Parallel as an AnimationGroup, a Sequential as a Succession, of their items in
    turn; an `.animate` by its subject; an animation by its class."""
    from palladion.mobject.animate import AnimationBuilder

    if isinstance(item, Parallel):
        return f"AnimationGroup({', '.join(_as_member(c) for c in item.items)})"
    if isinstance(item, Sequential):
        return f"Succession({', '.join(_as_member(c) for c in item.items)})"
    if isinstance(item, AnimationBuilder):
        subject = item.mobjects[0] if item.mobjects else None
        return f"{type(subject).__name__}.animate" if subject is not None else ".animate"
    return type(played(item)).__name__


def _manim_timings(g) -> tuple:
    """A group's timings as the pinned release builds them, in float64, under Manim's frame
    clock: `(starts, ends, max_end_time, run_time)`. `AnimationGroup.build_animations_with_timings`
    and `init_run_time`: each member's run time (a nested group's its own, in turn), the lags
    `run_times[:-1] * lag_ratio` summed left to right from 0 (`np.add.accumulate`), each end its
    start plus its run time, `max_end_time` the largest end, and the group's run time the one
    given, else that float. The default clock keeps the exact rationals (`_build_timings`)."""
    import numpy as np

    rts = np.array([_manim_run_time(a) for a in g.animations], dtype=np.float64)
    starts = np.zeros(len(rts), dtype=np.float64)
    if len(rts) > 1:
        starts[1:] = np.add.accumulate(rts[:-1] * g.lag_ratio)
    ends = starts + rts
    M = float(max(ends, default=0.0))
    R = float(g.run_time) if getattr(g, "_run_time_given", True) else M
    return [float(x) for x in starts], [float(x) for x in ends], M, R


def _manim_run_time(a) -> float:
    """An animation's run time as the release holds it: a group's from `_manim_timings` where
    none was given, else the float of the one it has."""
    a = played(a)
    if isinstance(a, AnimationGroup):
        return _manim_timings(a)[3]
    return float(a.run_time)


def _count_at(run_time: float, T: float) -> int:
    """Manim's frames of a play of `run_time` seconds at period `T` (B2): `len(np.arange(0,
    R, T))`, R raised to one frame where shorter (`validate_run_time`); 0 for no length."""
    import numpy as np

    if run_time == 0:
        return 0
    return len(np.arange(0, max(run_time, T), T))


def _handoffs(rate, M: float, ends: list, alpha_of, n: int, finish_in_loop: bool) -> list:
    """The frames at which Manim's `Succession.interpolate` hands off, over its frames
    `0 .. n-1`: `bounds[i]` the frame member i is set up at (0 for the first), and last the
    frame the last member finishes. The time at frame k is `rate(alpha_of(k)) · M`; a hand-off
    is at the first frame it reaches the active member's end (`ends`, every member's). With
    `finish_in_loop` (a play's own) the last member finishes at the first frame the time
    reaches its end, else at `n` (the play's clean-up); without, at `n` (the window around it
    ends there). A member never set up begins at `n`."""
    if not ends:
        return [0, n]
    last = len(ends) if finish_in_loop else len(ends) - 1
    bounds, active = [0], 0
    for k in range(n):
        if active == last:
            break
        tau = float(rate(alpha_of(k))) * M
        while active < last and tau >= ends[active]:
            active += 1
            bounds.append(k)
    return bounds + [n] * (len(ends) + 1 - len(bounds))


def _fps_text(fps) -> str:
    """A frame rate as a message prints it: `30`, or `(30000/1001)` where it is not whole."""
    f = Fraction(fps)
    return str(f.numerator) if f.denominator == 1 else f"({f})"


def _parts(x) -> int:
    """The parts the release lags in animation `x`: the family members of its handles that
    paint (the release zips `family_members_with_points`, and a group there has no points). A
    rigid carrier here holds points its members move by but paints nothing (`InWorld`), so it
    is no part; one that carries members and paints is (nested_frames.out, "rigid carrier")."""
    out = 0
    for m in x.mobjects:
        if not hasattr(m, "family_members_with_points"):
            continue
        members = m.family_members_with_points()
        carriers = set()
        for h in members:
            q = h.node.parent
            while q is not None:
                carriers.add(id(q))
                q = q.parent
        out += sum(1 for h in members if id(h.node) not in carriers or
                   any(hasattr(h.node, prop) for prop in ("fill_opacity", "stroke_opacity")))
    return out


def _played_leaves(item) -> list:
    """`item` and, through its groups, every member as it plays."""
    out, stack = [], [item]
    while stack:
        x = played(stack.pop(0))
        out.append(x)
        if isinstance(x, (AnimationGroup, Succession)):
            stack[:0] = list(x.animations)
    return out


def _suspending_leaves(item) -> list:
    """`item` and its members as they play, through groups but not into a `Succession` (whose
    members the release finishes, and so resumes, at its own hand-offs and end); none for a
    `Succession` itself."""
    out, stack = [], [item]
    while stack:
        x = played(stack.pop(0))
        if isinstance(x, Succession):
            continue
        out.append(x)
        if isinstance(x, AnimationGroup):
            stack[:0] = list(x.animations)
    return out


def _end_presence(item):
    """What `item` does at its end that can change a frame (the guard's G3), as `(what,
    handle)`, or None: an introduction or a placement at its end, or a removal of what its
    animation does not leave invisible (`_ends_invisible`); a group's members each as it
    plays (the group's clean-up runs them at its end)."""
    for x in _played_leaves(item):
        if isinstance(x, (AnimationGroup, Succession)):
            continue
        for h, _ in x.introduces_at_end():
            return "introduces", h
        for h, _ in x.places_at_end():
            return "places", h
        gone = list(x.removes())
        if gone and not x._ends_invisible():
            return "removes", gone[0]
    return None


def _line(item) -> str:
    """Where `item` was written, as a refusal names it."""
    site = getattr(item, "site", None)
    return f"{site[0]}:{site[1]}" if site is not None and site[1] > 0 else "an unknown line"


def _pinless(item) -> bool:
    """No placement (`.at`) and no end the solve meets (`.until`)."""
    return getattr(item, "_at", None) is None and getattr(item, "_until", None) is None


def _fixed(m) -> bool:
    """An animation of fixed length with no placement: the solve gives it no slack."""
    return isinstance(m, Animation) and m.length[0] == "fixed" and _pinless(m)


def _seconds_of(v) -> float:
    return float(v)


__all__ = ["Clock", "Compiler", "wire"]
_ = FROM_CURRENT, Hold

