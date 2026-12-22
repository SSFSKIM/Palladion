"""Where the marks of a crowd stand: rows and columns for counts by group, on numbers alone.

A crowd is a tree of groups, `Part`s, whose leaves hold marks. The groups of the first level stand
side by side, the parts of each of them one above another, their parts side by side again, and so on:
the areas are the counts, as in a mosaic plot, since every mark has a square of one size.

- **Whole** (`apart=False`): all marks are one rectangle, filled column by column, and a group is the
  next run of marks in it. A group whose count does not fill its last column shares that column with
  the group after it, so the rectangle has no hole. Set apart, the two stand a column further from
  each other, so that nothing of one is under or over the other, where its label goes.
- **Apart**: each group of the first level is a rectangle of its own, all with as many rows. A column
  that its count does not fill stands on its outer side.

Two groups that share a line of marks can only be set apart from each other, not moved within it: parts
of one would come on the marks of the other. So opening a group opens every group round it that it
shares a line in (`Arrangement.opened`).

A group's parts take its marks in runs along the other direction, so a part is whole rows of the
group's columns as far as its count allows."""

from __future__ import annotations

from dataclasses import dataclass, field

import numpy as np

GAP = .15, .6          # between groups set apart: units, and spacings of the marks
PIXEL = 8 / 1080       # of a 1080p frame
FINE = 6               # pixels: a smaller spacing is whole pixels, or the rows beat with the frame's
UNEVEN = .3, .1        # of the spacing: what whole columns are worth, and whole rows for their parts
THIN = .5              # and what a block is worth that is no long strip
_TRIES = 12            # numbers of rows


@dataclass(eq=False)
class Part:
    """A group: its name, how many marks it holds, its parts, and, of one with none, its number
    among the crowd's leaves. `depth` 1 are the groups of the first level."""

    name: object
    count: int
    depth: int
    parts: list["Part"] = field(default_factory=list)
    leaf: int | None = None
    path: tuple = ()

    def leaves(self) -> list["Part"]:
        return [self] if self.leaf is not None else [x for p in self.parts for x in p.leaves()]


class NoRoom(Exception):
    """The gaps alone fill the place."""


@dataclass(eq=False)
class Arrangement:
    """Marks in rows and columns: for each leaf by its number the cells it takes, (column, row) with
    row 0 at the top; how many columns and rows there are; the spacing; the middle of the whole."""

    root: "_Block"
    cells: dict[int, np.ndarray]
    size: tuple[int, int]
    spacing: float
    middle: tuple[float, float]
    apart: bool

    @property
    def fine(self) -> bool:
        """Whether the marks are squares of whole pixels, their edges on those of a 1080p frame's."""
        return self.spacing < (FINE - 1e-6) * PIXEL

    @property
    def side(self) -> float:
        """Of a fine mark: a pixel or two between it and the next."""
        return round(self.spacing / PIXEL * .67) * PIXEL

    @property
    def gap(self) -> float:
        return GAP[0] + GAP[1] * self.spacing

    def corner(self) -> np.ndarray:
        """The centre of the cell (0, 0) while no group is set apart."""
        at = np.array(self.middle) + (np.array(self.size) - 1) * self.spacing / 2 * (-1, 1)
        if not self.fine:
            return at
        half = self.side / 2
        return np.round((at - half) / PIXEL) * PIXEL + half

    def moved(self, split) -> dict[int, np.ndarray]:
        """How far each leaf stands from its place in the undivided whole when the groups whose paths
        are in `split`, an `opened` set, have their parts set apart."""
        out: dict[int, np.ndarray] = {}
        _spread(self.root, split, (self.gap, self.spacing), np.zeros(2), out)
        # Whole pixels, one half of one always the same way: who is further stays so.
        return {i: np.floor(way / PIXEL + .5 + 1e-6) * PIXEL for i, way in out.items()} if self.fine else out

    def opened(self, split) -> frozenset:
        """`split` with the groups that have to open too: of one that is opened, the one it is a part of
        if it shares a line of marks there with the part before or after it, and so on outwards."""
        out = set(split)

        def walk(block):
            for i, p in enumerate(block.parts):
                walk(p)
                if p.parts and p.path in out and any(block.shared[max(i - 1, 0):i + 1]):
                    out.add(block.path)

        walk(self.root)
        return frozenset(out)

    def marks(self, leaf: int, split) -> np.ndarray:
        """The centres of a leaf's marks, (n, 2)."""
        return self.corner() + self.cells[leaf] * self.spacing * (1, -1) + self.moved(split)[leaf]


@dataclass(eq=False)
class _Block:
    """A part of the tree with the empty groups left out and a group with one part made that part.
    `axis` is the direction its parts stand in, 0 side by side; `shared` says of each part but the last
    whether the line it ends in is also the first of the next."""

    path: tuple
    count: int
    axis: int
    parts: list["_Block"]
    leaf: int | None
    shared: list[bool] = field(default_factory=list)


def _block(part: Part, chosen, axis: int) -> _Block | None:
    if part.leaf is not None:
        return _Block(part.path, part.count, 0, [], part.leaf) if part.leaf in chosen and part.count else None
    parts = [b for p in part.parts if (b := _block(p, chosen, axis)) is not None]
    if len(parts) == 1:
        return parts[0]
    if not parts:
        return None
    return _Block(part.path, sum(b.count for b in parts), (part.depth + axis) % 2, parts, None)


def _gaps(block: _Block, axis: int) -> int:
    """The gaps in a line across `block` along `axis` with every group set apart."""
    inside = [_gaps(p, axis) for p in block.parts]
    if not inside:
        return 0
    return sum(inside) + len(inside) - 1 if block.axis == axis else max(inside)


def _spread(block: _Block, split, gap, at, out) -> None:
    """Writes each leaf's way from its place, `at` the way of the block's middle."""
    grown = _grown(block, split, gap)
    if block.leaf is not None:
        out[block.leaf] = np.array(at)
        return
    k = block.axis
    low = -grown[k] / 2
    for p, open_gap in zip(block.parts, [*_open(block, split, gap), 0.]):
        g = _grown(p, split, gap)
        step = np.zeros(2)
        step[k] = (low + g[k] / 2) * (1, -1)[k]
        _spread(p, split, gap, at + step, out)
        low += g[k] + open_gap


def _open(block: _Block, split, gap) -> list[float]:
    """The gaps between the parts of `block`; `gap` is what one is, and a line of marks."""
    return [gap[0] + gap[1] * s if block.path in split else 0. for s in block.shared]


def _grown(block: _Block, split, gap) -> np.ndarray:
    """How much wider and higher the gaps in it make the block."""
    if not block.parts:
        return np.zeros(2)
    inside = np.array([_grown(p, split, gap) for p in block.parts])
    out = inside.max(axis=0)
    out[block.axis] = inside[:, block.axis].sum() + sum(_open(block, split, gap))
    return out


def arrange(root: Part, chosen, room: tuple[float, float], middle, *, apart: bool, axis: int = 0,
            spacing: float | None = None, least: float = 0., most: float = np.inf) -> Arrangement:
    """The marks of the leaves `chosen` (numbers) in `room`, (width, height), with place kept for a gap
    between all groups. `axis` 1 stands the first level's groups one above another. The spacing is the
    largest that fits, up to `most`; a little of it is given up for whole columns, never what would
    leave it under `least`. One that is given is kept wherever it fits, and else the largest that does
    is the answer's."""
    block = _block(root, chosen, axis)
    k = block.axis
    counts = np.array([p.count for p in block.parts] if apart and block.parts else [block.count])
    lines = np.arange(1, counts.max() + 1)                # rows, for groups that stand side by side
    across = sum(-(-n // lines) for n in counts)
    room_for = np.minimum(_fit(room[k], _gaps(block, k), across, apart),
                          _fit(room[1 - k], _gaps(block, 1 - k), lines, apart))
    if room_for.max() <= 0:
        raise NoRoom
    shape = 1 + .01 * room_for / room_for.max()  # of numbers of rows with one spacing, the one shaped as the room is
    fits = np.minimum(room_for, most if spacing is None else spacing)
    shape = shape * (1 - THIN * np.maximum(0, 1 - np.minimum(lines, across) / (np.sqrt(block.count) / 2)))
    worth = fits * shape * _evenness(block, counts, lines, apart)
    needed = min(least if spacing is None else spacing, fits.max())
    order = np.argsort(np.where(fits < needed - 1e-9, np.inf, -worth), kind="stable")
    best = None
    for at in (*order[:_TRIES], np.argmax(room_for)):
        n, size = int(lines[at]), (int(across[at]), int(lines[at]))
        block = _block(root, chosen, axis)
        cells = _cells(block, counts, n, apart)
        size = size if k == 0 else size[::-1]
        held = min(float(fits[at]), _held(block, size, room, float(fits[at])))
        if best is None or held > best.spacing + 1e-9:
            best = Arrangement(block, cells, size, held, tuple(middle), apart)
        if held >= fits[at] - 1e-9 and fits[at] >= needed - 1e-9:
            break
    return best


def _held(block: _Block, size, room, spacing: float) -> float:
    """`spacing`, or as much of it as leaves the block in the room with every group in it set apart: how
    many parts share a line is known once the marks have their cells."""
    every = {b.path for b in _within(block)}

    def extent(s):
        return np.array(size) * s + _grown(block, every, (GAP[0] + GAP[1] * s, s))

    full, none = extent(spacing), extent(0.)
    over = full > np.array(room) + 1e-9
    return spacing * float(((np.array(room) - none) / (full - none))[over].min()) if over.any() else spacing


def _within(block: _Block):
    yield block
    for p in block.parts:
        yield from _within(p)


def _fit(length: float, gaps: int, marks, apart: bool) -> np.ndarray:
    return (length - gaps * GAP[0]) / (marks + gaps * (GAP[1] + (not apart)))


def _evenness(block: _Block, counts, lines, apart: bool) -> np.ndarray:
    """1 for a number of rows that every group fills with whole columns and every part of one with whole
    rows, less for others."""
    ends = counts if apart else np.cumsum([p.count for p in block.parts] or [block.count])
    uneven = np.mean([e % lines != 0 for e in ends], axis=0)
    inner = [np.where(b.count % lines, True, c % np.maximum(b.count // lines, 1) != 0)
             for b in block.parts for c in np.cumsum([p.count for p in b.parts])[:-1]]
    return 1 - UNEVEN[0] * uneven - UNEVEN[1] * (np.mean(inner, axis=0) if inner else 0)


def _cells(block: _Block, counts, n: int, apart: bool) -> dict[int, np.ndarray]:
    out: dict[int, np.ndarray] = {}
    along = 0
    for j, count in enumerate(counts):
        i = np.arange(count)
        line, wide = i // n, -(-count // n)
        if apart and j == 0 and len(counts) > 1:
            line = wide - 1 - line
        cells = np.column_stack([along + line, i % n][::1 if block.axis == 0 else -1])
        along += wide
        if apart and j:
            block.shared.append(False)
        _share(block.parts[j] if apart and block.parts else block, cells, out)
    return out


def _share(block: _Block, cells, out) -> None:
    if block.leaf is not None:
        out[block.leaf] = cells[np.lexsort((cells[:, 1], cells[:, 0]))]
        return
    k = block.axis
    cells = cells[np.lexsort((cells[:, 1 - k], cells[:, k]))]
    at = 0
    for p in block.parts:
        if at:
            block.shared.append(bool(cells[at - 1, k] == cells[at, k]))
        _share(p, cells[at:at + p.count], out)
        at += p.count
