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

import numpy as np

from palladion.animation.fading import FadeIn, FadeOut
from palladion.ir import schema_fb as fb
from palladion.mobject import VGroup, VMobject
from palladion.mobject.vmobject import VectorizedPoint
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


class Marks(VMobject):
    """The marks of one group of a `Crowd`, as one path: discs, or, a few pixels wide, squares, which no
    one can tell and which cost a third."""

    def __init__(self, centres, width: float, square: bool = False, **style):
        super().__init__(fill_opacity=1, stroke_width=0, **style)
        self.count = len(centres)
        self._straight = square
        points = np.zeros((16 * self.count, 3))
        points[:, :2] = (np.asarray(centres)[:, None, :2] + width * (SQUARE if square else CIRCLE)).reshape(-1, 2)
        self._set_points(points)

    def centres(self) -> np.ndarray:
        """The middle of each mark where it stands, (n, 3)."""
        p = self.points
        return (p[0::16] + p[8::16]) / 2

    def _lower(self):
        verbs, points = super()._lower()
        if not self._straight or len(verbs) != 5 * self.count:
            return verbs, points
        ends = points.reshape(self.count, 13, 2)[:, ::3]
        return np.tile(np.array([fb.PathVerb.MoveTo] + 4 * [fb.PathVerb.LineTo], dtype=np.uint8), self.count), \
            ends.reshape(-1)

    def __repr__(self) -> str:
        return f"<{self.count} marks>" if self.key is None else f"<{self.count} marks {self.key!r}>"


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
      that fits it, and the rest fades first. With `rest="stay"` it stays where it is, out of sight
      only while others have to pass it. All marks leave and arrive together, whatever their number,
      and those of groups set apart before pass without touching. Gather again to go on:
      `gather("positive", "again", ...)`.
    - Both know where they end before they are played: `move.target["ill"]` is the group there, for a
      label placed in the same play.

    Each action follows on the one made before it, so make them in the order they are played."""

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
        place = _Place("Crowd", within, width, height, spacing)
        self._stand(place.arrange(self._root, range(len(leaves)), apart, self._axis), {()} if apart else ())
        self._draw(range(len(leaves)), color)

    def _stand(self, arrangement, split) -> None:
        self._arrangement, self._split = arrangement, frozenset(split)
        self._stands = {i: arrangement.marks(i, self._split) for i in arrangement.cells}
        a = arrangement
        self._sizes = {i: (a.spacing, a.side if a.fine else 2 * RADIUS * a.spacing, a.fine) for i in a.cells}

    def _draw(self, leaves, color=None) -> None:
        names = self._root.leaves()
        self._place = {leaf: i for i, leaf in enumerate(leaves)}  # a leaf's place among the members
        self._groups: dict = {}
        for leaf in leaves:
            path = names[leaf].path
            style = {"key": self.child_key(".".join(map(str, path)))}
            if color is not None:
                named = [n for n in path if n in color] if isinstance(color, Mapping) else None
                if named is None or named:
                    style["color"] = color if named is None else color[named[-1]]
            at = self._stands.get(leaf)
            self.add(self._nobody(leaf, **style) if at is None else Marks(at, *self._sizes[leaf][1:], **style))

    def _nobody(self, leaf: int, **style):
        """A point where a group with nobody in it would stand: a label may still go beside it."""
        return VectorizedPoint((*self._edge(leaf), 0), **style)

    def _edge(self, leaf: int) -> np.ndarray:
        """The corner towards it of the nearest group with people in it, its own sister if it has one."""
        path = [p.path for p in self._root.leaves()]

        def far(i):
            return -next((k for k, (m, n) in enumerate(zip(path[i], path[leaf])) if m != n), 0), abs(i - leaf)

        at = min(self._stands, key=far)
        low, high = self._stands[at].min(axis=0), self._stands[at].max(axis=0)
        return np.array([low[0], high[1]] if at > leaf else [high[0], low[1]])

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

    # -- actions ---------------------------------------------------------------------------
    def split(self, *names, run_time=1., rate_func=smooth) -> Parallel:
        """Sets the groups of the first level apart, or with names the parts of each group named."""
        if names:
            self._leaves(names)
        opened = [p for p in _all(self._root) if p.parts and (p.path and p.name in names if names else not p.path)]
        for n in names:
            if all(p.name != n for p in opened):
                raise ValueError(f"crowd.split({n!r}): this group has no parts. Give them with the counts, "
                                 f'{{{n!r}: {{"...": ..., "...": ...}}}}')
        here = self._arrangement.cells.keys()
        for p in opened:
            if p.count and here.isdisjoint(x.leaf for x in p.leaves()):
                raise ValueError(f"crowd.split({p.name!r}): this group is not among those last gathered: split it before")
        before, stands = self._stands, dict(self._stands)
        ways = self._arrangement.moved(self._split)
        self._split |= {p.path for p in opened}
        after = self._arrangement.moved(self._split)
        stands.update({leaf: before[leaf] + way - ways[leaf] for leaf, way in after.items()})
        nobody = {i: self._edge(i) for i in self._place if not self._root.leaves()[i].count}
        self._stands = stands
        steps = {**{i: after[i] - ways[i] for i in after}, **{i: self._edge(i) - at for i, at in nobody.items()}}
        moves = [self.submobjects[self._place[i]].animate(run_time=run_time, rate_func=rate_func).shift((*step, 0))
                 for i, step in steps.items() if step.any()]
        return Split(self, moves or [Wait(run_time)])

    def gather(self, *names, within=None, width: float | None = None, height: float | None = None,
               spacing: float | None = None, rest: str = "leave", apart: bool = True, run_time=2.,
               rate_func=smooth) -> Sequential:
        """Moves the groups named, or everyone, into another place, in blocks of their own at the size
        that fits it. `rest` is what the others do: "leave", they fade first, or "stay", and are out of
        sight only while marks have to pass where they stand. All of it takes `run_time`. `apart=False`
        puts those who come into one rectangle."""
        if rest not in ("leave", "stay"):
            raise ValueError(f'crowd.gather(rest={rest!r}): "leave" or "stay"')
        parts = self._root.leaves()
        chosen = self._leaves(names)
        gone = [parts[i] for i in chosen if parts[i].count and i not in self._stands]
        if gone:
            raise ValueError(f"crowd.gather: {' '.join(map(str, gone[0].path))!r} left with an earlier gathering, so it is "
                             'not there to move: name those that stayed, or keep it then with rest="stay"')
        if not any(parts[i].count for i in chosen):
            raise ValueError(f"crowd.gather({', '.join(map(repr, names))}): nobody is in these groups")
        place = _Place("crowd.gather", within, width, height, spacing)
        others = [i for i in self._stands if i not in chosen]
        old, sizes = self._stands, self._sizes
        new = place.arrange(self._root, chosen, apart, self._axis)
        self._stand(new, (self._split - {new.root.path}) | ({new.root.path} if apart else set()))
        moved = {i: self._stands[i][pairs(old[i], self._stands[i], (sizes[i][0], new.spacing))] for i in self._stands}
        self._stands = moved
        if rest == "leave":
            return Gathering(self, chosen, others, False, run_time, rate_func)
        hidden = False
        for i, j in ((i, j) for i in moved for j in others):
            half = sizes[j][1] / 2
            if meets(moved[i], moved[i], old[j], half + self._sizes[i][1] / 2):
                raise ValueError(f"crowd.gather({', '.join(map(repr, names))}, rest=\"stay\"): the new place of "
                                 f"{self._called(i)} covers {self._called(j)}, which stays: give a place beside it, or let "
                                 'the rest leave, rest="leave"')
            hidden = hidden or meets(old[i], moved[i], old[j], half + sizes[i][1] / 2)
        self._stands = {**{i: old[i] for i in others}, **moved}
        self._sizes = {**sizes, **self._sizes}
        return Gathering(self, chosen, others if hidden else [], True, run_time, rate_func)

    def _called(self, leaf: int) -> str:
        return " ".join(map(str, self._root.leaves()[leaf].path)).join("''")


def _all(part):
    yield part
    for p in part.parts:
        yield from _all(p)


class _After:
    """The groups `leaves` as the action just made leaves them."""

    def __init__(self, crowd: Crowd, leaves):
        self.leaves, self.crowd = leaves, None
        self.state = {name: getattr(crowd, name) for name in (
            "_root", "_axis", "_arrangement", "_split", "_stands", "_sizes", "_levels")}

    def drawn(self) -> Crowd:
        """A crowd of them, on no scene, made when it is first asked for."""
        if self.crowd is None:
            self.crowd = there = object.__new__(Crowd)
            KeyedGroup.__init__(there)
            vars(there).update(self.state)
            there._draw(self.leaves)
        return self.crowd


class Split(Parallel):
    """`crowd.split(...)`. `target` is the crowd as it ends."""

    def __init__(self, crowd: Crowd, moves):
        super().__init__(*moves)
        parts = crowd._root.leaves()
        self._after = _After(crowd, [i for i in crowd._place if i in crowd._stands or not parts[i].count])

    @property
    def target(self) -> Crowd:
        return self._after.drawn()


class Regroup(Transform):
    """A group's marks to their new places, in the paint they have when it starts."""

    def _set_up(self):
        out = super()._set_up()
        for pair in out:
            s, t = pair.source_node, pair.target_node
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

    def __init__(self, crowd: Crowd, chosen, fading, back: bool, run_time, rate_func):
        self.target = _After(crowd, chosen).drawn()
        members = {i: crowd.submobjects[crowd._place[i]] for i in (*chosen, *fading)}

        def share(of):
            return tuple(None if t is None else t * of for t in run_time) if isinstance(run_time, tuple) else run_time * of

        moving = share(1 - LEAVING - BACK * back) if fading else run_time
        moves = [Regroup(m, t, run_time=moving, rate_func=rate_func) if isinstance(m, Marks) else
                 m.animate(run_time=moving, rate_func=rate_func).move_to(t.get_location())
                 for m, t in ((members[i], self.target.submobjects[self.target._place[i]]) for i in chosen)]
        rest = VGroup(*(members[i] for i in fading))
        super().__init__(*([FadeOut(rest, run_time=share(LEAVING))] if fading else []), Parallel(*moves),
                         *([FadeIn(rest, run_time=share(BACK))] if fading and back else []))


class _Place:
    """The area or the size an author gives, with what it says when the marks do not fit it."""

    def __init__(self, says: str, within, width, height, spacing):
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
        self.middle = ((within.x0 + within.x1) / 2, (within.y0 + within.y1) / 2) if within is not None else (0., 0.)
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
