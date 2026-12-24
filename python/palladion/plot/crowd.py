"""`Crowd`: so many marks for so many people, by group.

What is drawn is one path for each group that has no parts of its own (`Marks`), with its marks as
subpaths, always in one order: a subpath is one person all film long. Colour and opacity are the
path's, setting groups apart shifts it, and gathering morphs it into the same path with its marks
elsewhere (`Regroup`, a `Transform`: the object the author holds stays). So nothing exchanges an
object for another, and names, paint and order stay.

`_crowd_layout.py` has the rows and columns, `_crowd_moves.py` which mark goes where."""

from __future__ import annotations

import math
import numbers
from collections.abc import Mapping
from dataclasses import dataclass, replace

import numpy as np

from palladion.animation.fading import FadeIn, FadeOut
from palladion.ir import schema_fb as fb
from palladion.mobject import VGroup, VMobject
from palladion.morph.transform import Transform
from palladion.rate import smooth
from palladion.tex.matrix import KeyedGroup
from palladion.theme.constants import DOWN, RIGHT
from palladion.timeline.animation import Parallel, Sequential, Wait

from . import _crowd_layout as layout
from ._crowd_layout import FINE, PIXEL
from ._crowd_moves import meets, pairs

LEAST = 3              # pixels between two marks' centres, at the least: a mark two wide and one between
MOST = .5              # the largest spacing taken unasked
RADIUS = .33           # of the spacing: marks that pass at the least distance `pairs` allows do not touch
LEAVING, BACK = .3, .2  # of the time of a gathering: the rest fades before anyone moves, and comes back after
_HANDLE = .5523        # Manim's circle in four curves


def _ring() -> tuple[np.ndarray, np.ndarray]:
    """The control points of a circle of width 1 in four curves, which meet where it is widest and
    highest (a box is read from those points), and of a square of width 1 with its corners there."""
    a = np.exp(1j * np.pi / 2 * np.arange(4))
    b = a * 1j
    circle = np.stack([a, a * (1 + 1j * _HANDLE), b * (1 - 1j * _HANDLE), b], axis=1).reshape(-1)
    square = np.stack([a, (2 * a + b) / 3, (a + 2 * b) / 3, b], axis=1).reshape(-1) * (1 + 1j)
    return tuple(np.column_stack([z.real, z.imag]) / 2 for z in (circle, square))


CIRCLE, SQUARE = _ring()


@dataclass(frozen=True, eq=False)
class _Stand:
    """Where the marks of one group are, a row a person: their middles (n, 3) and the (column, row) of
    each; the spacing and the width they were laid out with, `fine` for squares; and `axes` (3, 2),
    what has become of a unit to the right and of one up since, 1 and 1 unless the author turned them,
    stretched them or made them larger."""

    at: np.ndarray
    cell: np.ndarray
    spacing: float
    width: float
    fine: bool
    axes: np.ndarray

    def points(self) -> np.ndarray:
        shape = self.width * (SQUARE if self.fine else CIRCLE) @ self.axes.T
        return (self.at[:, None] + shape).reshape(-1, 3)

    def read(self, member: "Marks") -> "_Stand":
        """This one as `member` has it at this line, from the first mark's own points."""
        p = member.points
        at = (p[0::16] + p[8::16]) / 2
        right, up = p[0] - at[0], p[4] - at[0]
        if self.fine:  # corners
            right, up = (right - up) / 2, (right + up) / 2
        return replace(self, at=at, axes=np.column_stack([right, up]) * 2 / self.width)

    def moved(self, way) -> "_Stand":
        return replace(self, at=self.at + self.way(way))

    def way(self, way) -> np.ndarray:
        """A way in the block as it was laid out, in the scene."""
        return self.axes @ np.asarray(way, float)

    def sizes(self) -> tuple[float, float]:
        """The least and the greatest that `axes` makes of a unit."""
        least, most = np.linalg.svd(self.axes, compute_uv=False)[::-1]
        return max(float(least), 1e-6), float(most)

    def upright(self) -> np.ndarray:
        """The marks in rows and columns, turned by the quarters nearest to how they stand."""
        (a, b), (c, d) = self.axes[:2]
        turned = np.diag(np.sign([a, d])) if abs(a) + abs(d) >= abs(b) + abs(c) else np.fliplr(np.diag(np.sign([b, c])))
        return self.cell * (self.spacing, -self.spacing) @ turned.T


@dataclass(frozen=True, eq=False)
class _Picture:
    """A crowd at rest: how those last gathered are laid out, `here` their leaves and `split` the
    groups that are open, and where everyone stands who has not left."""

    arrangement: layout.Arrangement
    split: frozenset
    here: tuple[int, ...]
    stands: dict[int, _Stand]


class _Score:
    """The picture that is drawn, and the one that each action not yet played leaves."""

    def __init__(self, picture: _Picture):
        self.steps = [(None, picture)]

    def drawn(self) -> _Picture:
        played = [k for k, (action, _) in enumerate(self.steps) if hasattr(action, "_play_site")]
        del self.steps[:max(played, default=0)]
        self.steps[0] = None, self.steps[0][1]
        return self.steps[0][1]


class Marks(VMobject):
    """The marks of one group of a `Crowd`, as one path: discs, or, a few pixels wide, squares, which no
    one can tell and which cost a third."""

    def __init__(self, stand: _Stand, **style):
        super().__init__(fill_opacity=1, stroke_width=0, **style)
        self.count = len(stand.at)
        self._set_points(stand.points())

    def centres(self) -> np.ndarray:
        """The middle of each mark where it stands, (n, 3)."""
        p = self.points
        return (p[0::16] + p[8::16]) / 2

    def _lower(self):
        verbs, points = super()._lower()
        p = self._pts
        if p.dtype == object or len(p) != 16 * self.count or len(verbs) != 5 * self.count \
                or np.abs(3 * p[1::4] - 2 * p[::4] - p[3::4]).max() > 1e-7:
            return verbs, points
        ends = points.reshape(self.count, 13, 2)[:, ::3]  # straight sides
        return np.tile(np.array([fb.PathVerb.MoveTo] + 4 * [fb.PathVerb.LineTo], dtype=np.uint8), self.count), \
            ends.reshape(-1)

    def __repr__(self) -> str:
        return f"<{self.count} marks>" if self.key is None else f"<{self.count} marks {self.key!r}>"


class Nobody(VMobject):
    """A group of a `Crowd` with nobody in it: a curve from a point to itself, which draws nothing and
    which a label may go beside. (A `VectorizedPoint` has no geometry for the engine, which takes it to
    be at the origin when the whole crowd is turned or made larger.)"""

    def __init__(self, at, **style):
        super().__init__(fill_opacity=0, stroke_width=0, **style)
        self._set_points(np.tile(np.asarray(at, float), (4, 1)))

    def __repr__(self) -> str:
        return "<nobody>" if self.key is None else f"<nobody {self.key!r}>"


# -- the counts ----------------------------------------------------------------------------
def _count(n, path) -> int:
    where = " in ".join(map(repr, reversed(path)))
    if isinstance(n, bool) or not isinstance(n, numbers.Real) or not math.isfinite(n) or n < 0 \
            or abs(n - round(n)) > 1e-6:
        shown = f"{float(n):g}" if isinstance(n, numbers.Real) else repr(n)
        raise ValueError(f"Crowd: {shown} for {where}: a group holds a whole number of marks. Choose a total that every "
                         "share divides, or round the count and say \"about\"")
    return round(n)


def _parts(counts, path=(), leaves=None, levels=None) -> layout.Part:
    leaves, levels = [] if leaves is None else leaves, {} if levels is None else levels
    name = path[-1] if path else None
    if not isinstance(counts, Mapping):
        part = layout.Part(name, _count(counts, path), len(path), [], len(leaves), path)
        leaves.append(part)
        return part
    if not counts:
        raise ValueError(f"Crowd: {name!r} is an empty dict" if path else "Crowd: counts of no group")
    parts = []
    for key, value in counts.items():
        if isinstance(key, tuple):
            raise TypeError(f"Crowd: {key!r} is a tuple, and crowd[a, b] takes two names: name a group by a word or a number")
        if levels.setdefault(key, len(path)) != len(path):
            raise ValueError(f"Crowd: {key!r} names groups of two levels, so crowd[{key!r}] would mean either: give one of "
                             "them another name")
        parts.append(_parts(value, (*path, key), leaves, levels))
    return layout.Part(name, sum(p.count for p in parts), len(path), parts, None, path)


def _few(names) -> str:
    names = list(map(repr, names))
    return ", ".join(names if len(names) < 9 else [*names[:7], "..."])


# -- the crowd -----------------------------------------------------------------------------
class Crowd(KeyedGroup):
    """One mark for each person, in rows and columns, by group.

        people = P.Crowd({"ill":  {"positive": 9,  "negative": 1},
                          "well": {"positive": 99, "negative": 891}}, within=page.area("field"))
        scene.play(P.FadeIn(people))                                       # 1,000 marks, one rectangle
        scene.play(people["ill"].animate.set_color(P.RED))
        scene.play(people.split())                                         # the ill apart from the well
        scene.play(people.split("ill", "well"))                            # in each, the positive from the negative
        scene.play(people["negative"].animate.set_opacity(.3))
        scene.play(people.gather("positive", within=page.area("blocks")))  # 9 beside 99, larger; the rest leaves

    **Counts.** A dict of counts by group; a group's value may be a dict again. The first level's
    groups stand side by side, their parts one above another, the next level's side by side, in the
    order of the dicts (`direction=P.DOWN` begins with groups one above another). All marks have one
    size, so areas are counts. Give the place: `within=` an area, or `width=` and `height=`. Rows
    and columns, the size of a mark and room for the gaps of `split` follow from both; a number of
    rows that every group fills with whole columns is preferred. Change any count, and nothing else
    in the script. Counts that would stand too close to be seen stop the build, which says how many
    fit. `spacing=` sets the distance between marks yourself, to show two crowds at one size.

    **Names.** `people["ill"]` is a group, `people["positive"]` everyone with that name in any
    group, `people["ill", "positive"]` those with both, and two names of one level mean either. Each
    is an ordinary object to colour, dim, fade, or put a label or a brace beside; `people.count(...)`
    is how many it has and `people.marks(...)` the middle of each of its marks, in an order that
    never changes. Mark 0 of the ill is one person all film long.

    **Actions**, each played as one animation (`.at(cue)`, `.until(cue)`, `run_time=`):

    - `split()` sets the first level's groups apart, and `split("ill")` the parts of a group. The
      rectangle they were cut from stays where it is.
    - `gather(names, within=area)` moves the groups named into the area, side by side, at the size
      that fits it, and the rest fades first. With `width=` and `height=` in place of an area they
      stay about the middle of the crowd. With `rest="stay"` the rest stays where it is, out of sight
      only while others have to pass it. All marks leave and arrive together, whatever their number,
      and those of groups set apart before pass without touching. Gather again to go on:
      `gather("positive", "again", ...)`.
    - Both know where they end before they are played: `move.target["ill"]` is the group there, for a
      label placed in the same play.

    An action starts from where the marks are at its line, so the crowd may be moved, turned or made
    larger between plays. Actions made ahead, for one `scene.timeline`, follow on each other in the
    order they are made. A group that shares a line of marks with the one beside it cannot be opened
    alone: `split("ill")` then sets the ill apart from the well as well."""

    ONE_OBJECT = True  # a layout container places it whole

    def __init__(self, counts, *, within=None, width: float | None = None, height: float | None = None,
                 spacing: float | None = None, direction=RIGHT, apart: bool = False, color=None, key: str | None = None):
        super().__init__(key=key)
        if not isinstance(counts, Mapping):
            raise TypeError(f'Crowd({counts!r}): counts by group, as {{"ill": 10, "well": 990}}; a group\'s value may be '
                            "such a dict again")
        self._levels: dict = {}  # a name's level
        self._root = _parts(counts, levels=self._levels)
        self._axis = next((i for i, d in enumerate((RIGHT, DOWN)) if np.array_equal(direction, d)), None)
        if self._axis is None:
            raise ValueError("Crowd(direction=...): P.RIGHT, the first groups side by side, or P.DOWN, one above another")
        leaves = self._root.leaves()
        if not self._root.count:
            raise ValueError("Crowd: every count is 0")
        a = _Place("Crowd", within, width, height, spacing).arrange(self._root, range(len(leaves)), apart, self._axis)
        split = frozenset({a.root.path} if apart else ())
        self._score = _Score(_Picture(a, split, tuple(range(len(leaves))),
                                      {i: self._stand(a, i, split, a.cells[i]) for i in a.cells}))
        self._draw(range(len(leaves)), color)

    @staticmethod
    def _stand(a: layout.Arrangement, leaf: int, split, cell) -> _Stand:
        """The marks of a leaf as `a` lays them out, each in its row of `cell`."""
        at = a.corner() + cell * a.spacing * (1, -1) + a.moved(split)[leaf]
        return _Stand(np.column_stack([at, np.zeros(len(at))]), cell, a.spacing,
                      a.side if a.fine else 2 * RADIUS * a.spacing, a.fine, np.eye(3)[:, :2])

    def _draw(self, leaves, color=None) -> None:
        names, picture = self._root.leaves(), self._score.steps[-1][1]
        self._place = {leaf: i for i, leaf in enumerate(leaves)}  # a leaf's place among the members
        self._groups: dict = {}
        for leaf in leaves:
            path = names[leaf].path
            style = {"key": self.child_key(".".join(map(str, path)))}
            if color is not None:
                named = [n for n in path if n in color] if isinstance(color, Mapping) else None
                if named is None or named:
                    style["color"] = color if named is None else color[named[-1]]
            self.add(Marks(picture.stands[leaf], **style) if leaf in picture.stands else
                     Nobody(self._edge(picture, leaf), **style))

    def _edge(self, picture: _Picture, leaf: int) -> np.ndarray:
        """Where a group with nobody in it would stand: the corner towards it of the nearest group of
        this picture with people in it, its own sister if it has one."""
        path = [p.path for p in self._root.leaves()]

        def far(i):
            return -next((k for k, (m, n) in enumerate(zip(path[i], path[leaf])) if m != n), 0), abs(i - leaf)

        at = min(picture.arrangement.cells, key=far)
        stand = picture.stands[at]
        corner = stand.cell.min(axis=0) if at > leaf else stand.cell.max(axis=0)
        return stand.at[0] + stand.way((corner - stand.cell[0]) * (stand.spacing, -stand.spacing))

    def _present(self) -> _Picture:
        """The crowd at this line: as the marks stand, or, while an action is made and not yet played, as
        the last one leaves them."""
        drawn = self._score.drawn()
        if len(self._score.steps) > 1:
            return self._score.steps[-1][1]
        return replace(drawn, stands={i: s.read(self.submobjects[self._place[i]]) for i, s in drawn.stands.items()})

    # -- by name ---------------------------------------------------------------------------
    def _leaves(self, names) -> list[int]:
        """The leaves of the groups `names`: of one level any of them, across levels all."""
        leaves = [p for p in self._root.leaves() if p.leaf in self._place]
        wanted: dict[int, set] = {}
        for n in names:
            if n not in self._levels:
                raise LookupError(f"crowd[{n!r}]: no group has that name; the names are {_few(self._levels)}")
            wanted.setdefault(self._levels[n], set()).add(n)
        found = [p.leaf for p in leaves if all(d < len(p.path) and p.path[d] in of for d, of in wanted.items())]
        if not found:
            raise LookupError(f"crowd[{', '.join(map(repr, names))}]: no group has these names together")
        return found

    def __getitem__(self, names):
        leaves = tuple(self._leaves(names if isinstance(names, tuple) else (names,)))
        if leaves not in self._groups:
            members = [self.submobjects[self._place[i]] for i in leaves]
            self._groups[leaves] = members[0] if len(members) == 1 else VGroup(*members)
        return self._groups[leaves]

    def count(self, *names) -> int:
        """How many marks the groups named have; with no name, the whole crowd."""
        parts = self._root.leaves()
        return sum(parts[i].count for i in self._leaves(names))

    def marks(self, *names) -> np.ndarray:
        """The middle of each mark of the groups named where it stands at this line, (n, 3): for an
        arrow to one of them, or a ring round it."""
        members = [self.submobjects[self._place[i]] for i in self._leaves(names)]
        return np.concatenate([np.zeros((0, 3)), *(m.centres() for m in members if isinstance(m, Marks))])

    def _copied(self) -> None:
        super()._copied()
        self._groups = {}
        self._score = _Score(self._score.drawn())  # what the original goes on to do is not the copy's

    # -- actions ---------------------------------------------------------------------------
    def split(self, *names, run_time=1., rate_func=smooth) -> Parallel:
        """Sets the groups of the first level apart, or with names the parts of each group named, and
        the groups round them that share a line of marks with them."""
        for n in names:
            self._leaves((n,))
        opened = [p for p in _all(self._root) if p.parts and (p.path and p.name in names if names else not p.path)]
        for n in names:
            if all(p.name != n for p in opened):
                raise ValueError(f"crowd.split({n!r}): this group has no parts. Give them with the counts, "
                                 f'{{{n!r}: {{"...": ..., "...": ...}}}}')
        old = self._present()
        a = old.arrangement
        for p in opened:
            if p.count and a.cells.keys().isdisjoint(x.leaf for x in p.leaves()):
                raise ValueError(f"crowd.split({p.name!r}): this group is not among those last gathered: split it before")
        split = a.opened(old.split | {p.path for p in opened})
        ways, after = a.moved(old.split), a.moved(split)
        new = replace(old, split=split, stands={**old.stands, **{i: old.stands[i].moved(after[i] - ways[i]) for i in after}})
        for i, j in ((i, j) for i in a.cells for j in new.stands if j not in a.cells):
            if (after[i] - ways[i]).any() and _crowds(new.stands[i], new.stands[j]):
                raise ValueError(f"crowd.split({', '.join(map(repr, names))}): {self._called(i)} would come on or too near "
                                 f"to {self._called(j)}, which stayed: gather with more room between them")
        steps = {i: new.stands[i].way(after[i] - ways[i]) if i in after else self._edge(new, i) - self._edge(old, i)
                 for i in old.here}
        moves = [self.submobjects[self._place[i]].animate(run_time=run_time, rate_func=rate_func).shift(step)
                 for i, step in steps.items() if step.any()]
        return self._scored(Split(self, new, moves or [Wait(run_time)]), new)

    def _scored(self, action, picture: _Picture):
        self._score.steps.append((action, picture))
        return action

    def gather(self, *names, within=None, width: float | None = None, height: float | None = None,
               spacing: float | None = None, rest: str = "leave", apart: bool = True, run_time=2.,
               rate_func=smooth) -> Sequential:
        """Moves the groups named, or everyone, into another place, in blocks of their own at the size
        that fits it. `rest` is what the others do: "leave", they fade first, or "stay", and are out of
        sight only while marks have to pass where they stand. All of it takes `run_time`. `apart=False`
        puts those who come into one rectangle, with no group in it open."""
        if rest not in ("leave", "stay"):
            raise ValueError(f'crowd.gather(rest={rest!r}): "leave" or "stay"')
        parts, chosen, old = self._root.leaves(), self._leaves(names), self._present()
        gone = [parts[i] for i in chosen if parts[i].count and i not in old.stands]
        if gone:
            raise ValueError(f"crowd.gather: {' '.join(map(str, gone[0].path))!r} left with an earlier gathering, so it is "
                             'not there to move: name those that stayed, or keep it then with rest="stay"')
        if not any(parts[i].count for i in chosen):
            raise ValueError(f"crowd.gather({', '.join(map(repr, names))}): nobody is in these groups")
        ends = [end(s.at[:, :2], axis=0) for s in old.stands.values() for end in (np.min, np.max)]
        a = _Place("crowd.gather", within, width, height, spacing, (np.min(ends, axis=0) + np.max(ends, axis=0)) / 2) \
            .arrange(self._root, chosen, apart, self._axis)
        split = a.opened(old.split | {a.root.path}) if apart else frozenset()
        come = {}
        for i, cell in a.cells.items():
            s, to = old.stands[i], self._stand(a, i, split, a.cells[i])
            row = pairs(s.at[:, :2], to.at[:, :2], (s.spacing * s.sizes()[0], a.spacing), s.upright())
            come[i] = replace(to, at=to.at[row], cell=cell[row])
        stay = {i: s for i, s in old.stands.items() if i not in come}
        if rest == "leave":
            new = _Picture(a, split, tuple(chosen), come)
            return self._scored(Gathering(self, new, tuple(stay), False, run_time, rate_func), new)
        for i, j in ((i, j) for i in come for j in stay):
            if _crowds(come[i], stay[j]):
                raise ValueError(f"crowd.gather({', '.join(map(repr, names))}, rest=\"stay\"): the new place of "
                                 f"{self._called(i)} is on {self._called(j)}, which stays, or nearer than their marks are to "
                                 'each other: give a place beside it, or let the rest leave, rest="leave"')
        hidden = any(_meets(old.stands[i], come[i], stay[j]) for i in come for j in stay)
        new = _Picture(a, split, tuple(chosen), {**stay, **come})
        return self._scored(Gathering(self, new, tuple(stay) if hidden else (), True, run_time, rate_func), new)

    def _called(self, leaf: int) -> str:
        return " ".join(map(str, self._root.leaves()[leaf].path)).join("''")


def _all(part):
    yield part
    for p in part.parts:
        yield from _all(p)


def _meets(old: _Stand, new: _Stand, still: _Stand) -> bool:
    """Whether marks on the way from `old` to `new` touch those of `still`."""
    return _within(old, new, still, *((still.width * still.sizes()[1] + s.width * s.sizes()[1]) / 2 for s in (old, new)))


def _crowds(one: _Stand, still: _Stand) -> bool:
    """Whether marks of the two are nearer to each other than those of the closer are among themselves."""
    return _within(one, one, still, min(s.spacing * s.sizes()[0] for s in (one, still)) * (1 - 1e-6))


def _within(old: _Stand, new: _Stand, still: _Stand, *reach) -> bool:
    """`meets`, asked in the rows of `still`, which may have been turned or stretched."""
    back = np.linalg.pinv(still.axes[:2]).T
    return meets(old.at[:, :2] @ back, new.at[:, :2] @ back, still.at[:, :2] @ back,
                 *(r * np.linalg.norm(back, 2) for r in reach))


def _there(crowd: Crowd, picture: _Picture, leaves) -> Crowd:
    """A crowd of its own on no scene: the groups `leaves` as `picture` has them."""
    there = object.__new__(Crowd)
    KeyedGroup.__init__(there)
    there._root, there._levels, there._axis = crowd._root, crowd._levels, crowd._axis
    there._score = _Score(replace(picture, stands={i: s for i, s in picture.stands.items() if i in leaves}))
    there._draw(leaves)
    return there


class Split(Parallel):
    """`crowd.split(...)`. `target` is the crowd as it ends."""

    def __init__(self, crowd: Crowd, picture: _Picture, moves):
        super().__init__(*moves)
        self._made = crowd, picture
        self._target = None

    @property
    def target(self) -> Crowd:
        if self._target is None:  # drawn when it is first asked for
            crowd, picture = self._made
            self._target = _there(crowd, picture, sorted({*picture.here, *picture.stands}))
        return self._target


class Regroup(Transform):
    """A group's marks to their new places, in the paint they have when it starts."""

    def _set_up(self):
        from palladion.paint.node import PARTS, carry, join

        out = super()._set_up()
        for pair in out:
            s, t = pair.source_node, pair.target_node
            carry(s, t)
            for part in PARTS:
                join(pair.node, s, t, part, type(self).__name__, self._made_seq)
            for prop, size in (("fill_color", 3), ("fill_opacity", 1), ("stroke_color", 3), ("stroke_opacity", 1),
                               ("stroke_width", 1)):
                value = tuple(s.read(prop, i) for i in range(size))
                setattr(t, prop, value if size > 1 else value[0])
        return out

    def _hold_still(self, compiler) -> None:
        """Nothing but this animation has the target."""

    def _points_at_end(self):
        """For a read after the play (`ScriptState`): the subject's own points, which this places one by one."""
        return self.target_mobject._pts


class Gathering(Sequential):
    """`crowd.gather(...)`. `target` is a crowd of those who came, as it ends."""

    def __init__(self, crowd: Crowd, picture: _Picture, fading, back: bool, run_time, rate_func):
        chosen = picture.here
        self.target = _there(crowd, picture, chosen)
        members = {i: crowd.submobjects[crowd._place[i]] for i in (*chosen, *fading)}

        def share(of):
            return tuple(None if t is None else t * of for t in run_time) if isinstance(run_time, tuple) else run_time * of

        moving = share(1 - LEAVING - BACK * back) if fading else run_time
        moves = [Regroup(m, t, run_time=moving, rate_func=rate_func) if isinstance(m, Marks) else
                 m.animate(run_time=moving, rate_func=rate_func).move_to(t.get_center())
                 for m, t in ((members[i], self.target.submobjects[self.target._place[i]]) for i in chosen)]
        rest = VGroup(*(members[i] for i in fading))
        super().__init__(*([FadeOut(rest, run_time=share(LEAVING))] if fading else []), Parallel(*moves),
                         *([FadeIn(rest, run_time=share(BACK))] if fading and back else []))


class _Place:
    """The area or the size an author gives, with what it says when the marks do not fit it."""

    def __init__(self, says: str, within, width, height, spacing, middle=(0., 0.)):
        from palladion.layout.areas import Area

        if (within is None) == (width is None and height is None) or (width is None) != (height is None):
            raise TypeError(f'{says}: say where the marks go: within=page.area("field"), or width= and height=')
        if within is not None and not isinstance(within, Area):
            raise TypeError(f'{says}: within= takes an area of the frame, such as page.area("field") of a P.Grid, not '
                            f"{type(within).__name__}")
        for what, v in (("width", width), ("height", height), ("spacing", spacing)):
            if v is not None and not (isinstance(v, numbers.Real) and math.isfinite(v) and v > 0):
                raise ValueError(f"{says}({what}={v!r}): a length in units, above 0")
        self.says, self.spacing = says, spacing
        self.room = (within.width, within.height) if within is not None else (float(width), float(height))
        self.middle = ((within.x0 + within.x1) / 2, (within.y0 + within.y1) / 2) if within is not None else tuple(middle)
        self.name = within._label() if within is not None else f"a place {width:g} by {height:g}"

    def arrange(self, root, chosen, apart: bool, axis: int):
        chosen = set(chosen)
        count = sum(p.count for p in root.leaves() if p.leaf in chosen)
        try:
            out = layout.arrange(root, chosen, self.room, self.middle, apart=apart, axis=axis, spacing=self.spacing,
                                 least=LEAST * PIXEL, most=MOST)
        except layout.NoRoom:
            raise ValueError(f"{self.says}: the gaps between the groups alone fill {self.name}, {self._size()}: give it more "
                             "room, or fewer groups") from None
        pixels = out.spacing / PIXEL
        if self.spacing is not None and out.spacing < self.spacing - 1e-9:
            raise ValueError(f"{self.says}: {count:,} marks {self.spacing:g} apart do not fit {self.name}, {self._size()}; "
                             f"spacing={math.floor(out.spacing * 1000) / 1000:g} does")
        if pixels < LEAST - 1e-6:
            fit = math.floor(count * (pixels / LEAST) ** 2)
            fit = math.floor(fit / 10 ** (k := max(len(str(fit)) - 2, 0))) * 10 ** k
            raise ValueError(
                f"{self.says}: {count:,} marks in {self.name}, {self._size()}, would stand {pixels:.1f} pixels of a 1080p "
                f"frame apart and run into one grey; about {fit:,} can be told apart there. Let one mark stand for "
                f"{_round_up(count / fit):,} people, or give them more room")
        if self.spacing is None and pixels < FINE:
            out.spacing = math.floor(pixels + 1e-6) * PIXEL  # whole pixels
        return out

    def _size(self) -> str:
        return f"{self.room[0]:.1f} by {self.room[1]:.1f}"


def _round_up(x: float) -> int:
    """The next 2, 5 or 10 times a power of ten."""
    power = 10 ** math.floor(math.log10(max(x, 1)))
    return next(k * power for k in (1, 2, 5, 10) if k * power >= x)


__all__ = ["Crowd"]
