"""Which letter of a program becomes which letter of another: what a morph of one `Code` into another pairs (C3).

Lines first, as a diff has them: those that say the same, however far they are indented, stay; one that is gone here and
there again elsewhere has moved. Lines that changed face the ones in their place that are most like them, word by
word, and first those that stand as far in and begin alike: the last `return` of a function is its last one again. What has no other half fades where it stands. Numbers pair by the number they show, and the card with the card.

The three things happen one after another, as an editor's hand would do them: what goes fades, what stays moves, and what is new
comes into the room that is made."""

from __future__ import annotations

import difflib
import re
from bisect import bisect_right

from palladion.morph.family import _Mob
from palladion.text.ranges import Bytes

_WORDS = re.compile(r"\w+|[^\w\s]")
_ALIKE = .5  # a changed line faces another it shares at least this much of, or that begins alike and is as far in
_AS_FAR_IN, _NEAR = .5, .05  # what the same indentation, and the same place, count beside what two lines share
# How much of the play each of the three takes, and how much of it runs into the next.
_TIMES, _INTO = {"out": .32, "stay": .5, "in": .36}, .1


# -- the words ------------------------------------------------------------------------------------
def pair_lines(old: list[str], new: list[str]) -> tuple[list[tuple[int, int]], list[tuple[int, int]]]:
    """`(same, changed)`: lines of `old` and `new`, by their indices, that say the same, and those that face each other
    changed."""
    a, b = [line.strip() for line in old], [line.strip() for line in new]
    same: list[tuple[int, int]] = []
    changed: list[tuple[int, int]] = []
    gone: list[int] = []
    come: list[int] = []
    for op, i0, i1, j0, j1 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if op == "equal":
            same += zip(range(i0, i1), range(j0, j1), strict=True)
            continue
        faced = _facing(old[i0:i1], new[j0:j1])
        changed += [(i0 + i, j0 + j) for i, j in faced]
        gone += [i for i in range(i0, i1) if a[i] and i - i0 not in {i for i, _ in faced}]
        come += [j for j in range(j0, j1) if b[j] and j - j0 not in {j for _, j in faced}]
    for i in gone:  # one that says enough to be known again, elsewhere
        there = [j for j in come if b[j] == a[i]] if len(_WORDS.findall(a[i])) > 1 else []
        if there:
            j = min(there, key=lambda j: (_indent(new[j]) != _indent(old[i]), abs(j - i)))
            same.append((i, j))
            come.remove(j)
    return same, changed


def _indent(line: str) -> int:
    return len(line) - len(line.lstrip())


def _facing(a: list[str], b: list[str]) -> list[tuple[int, int]]:
    """Lines most alike, in their order: the pairs whose likeness adds up to most."""
    if not a or not b or len(a) * len(b) > 40_000:
        return []
    said = [[(_WORDS.findall(line), _indent(line), i / len(side)) for i, line in enumerate(side)] for side in (a, b)]
    likeness = [[_alike(x, y) for y in said[1]] for x in said[0]]
    best = [[0.0] * (len(b) + 1) for _ in range(len(a) + 1)]
    for i in range(len(a) - 1, -1, -1):
        for j in range(len(b) - 1, -1, -1):
            best[i][j] = max(best[i + 1][j], best[i][j + 1], best[i + 1][j + 1] + likeness[i][j])
    out, i, j = [], 0, 0
    while i < len(a) and j < len(b):
        if likeness[i][j] and best[i][j] == best[i + 1][j + 1] + likeness[i][j]:
            out.append((i, j))
            i, j = i + 1, j + 1
        elif best[i][j] == best[i + 1][j]:
            i += 1
        else:
            j += 1
    return out


def _alike(one: tuple, other: tuple) -> float:
    """How much two lines are one line: each its words, its indentation, and its place among those that changed."""
    (a, far_a, at_a), (b, far_b, at_b) = one, other
    if not a or not b:
        return 0.0
    share, as_far = difflib.SequenceMatcher(None, a, b, autojunk=False).ratio(), far_a == far_b
    if share < _ALIKE and not (as_far and a[0] == b[0]):
        return 0.0
    return share + _AS_FAR_IN * as_far + _NEAR * (1 - abs(at_a - at_b))


def pair_letters(old: str, new: str) -> dict[tuple[int, int], tuple[int, int]]:
    """Where each letter of the program `old` that stays is in `new`: its line and its column, in both."""
    a, b = old.split("\n"), new.split("\n")
    same, changed = pair_lines(a, b)
    out = {}
    for i, j in same:
        x, y = (len(s) - len(s.lstrip()) for s in (a[i], b[j]))
        out.update({(i, x + k): (j, y + k) for k in range(len(a[i].strip()))})
    for i, j in changed:
        words = [list(_WORDS.finditer(line)) for line in (a[i], b[j])]
        said = [[w.group() for w in side] for side in words]
        for m in difflib.SequenceMatcher(None, *said, autojunk=False).get_matching_blocks():
            for k in range(m.size):
                p, q = words[0][m.a + k], words[1][m.b + k]
                out.update({(i, p.start() + n): (j, q.start() + n) for n in range(p.end() - p.start())})
    return out


# -- the drawings ---------------------------------------------------------------------------------
class _Shown:
    """What a listing's drawings are, in a family's tree: the letters of its lines and numbers, its card."""

    def __init__(self, tree: _Mob):
        self.leaves: list[tuple[_Mob, tuple | None]] = []  # each drawing, and what it is of the listing
        self.program = ""
        self._places: dict[int, tuple] = {}
        self._walk(tree)

    def _walk(self, m: _Mob) -> None:
        if m.points:
            self.leaves.append((m, None if m.point or m.faded else self._role(_standing(m.handle))))
        for k in m.kids:
            self._walk(k)

    def _role(self, h) -> tuple | None:
        own = vars(h).get("_listed")
        if own is not None:
            return own
        paragraph = vars(h).get("_equation")
        part = None if paragraph is None else vars(paragraph).get("_listed")
        if part is None or h.item.source is None or h.item.rule:
            return None
        src, starts, words = self._places.get(id(paragraph)) or self._read(paragraph, part)
        at = src.char(h.item.source[0])
        line = bisect_right(starts, at) - 1
        return part[0], (line if part[0] == "lines" else words[line]), at - starts[line]

    def _read(self, paragraph, part) -> tuple:
        if part[0] == "lines":
            self.program = paragraph.text
        got = Bytes(paragraph.text), [a for a, _ in paragraph._lines_at], paragraph.text.split("\n")
        self._places[id(paragraph)] = got
        return got

    @property
    def whole(self) -> bool:
        """Whether some of it is known to be a listing's."""
        return any(role is not None for _, role in self.leaves)


def _standing(handle):
    """The drawing of a listing that `handle` shows: itself, or, after a `Transform` of the listing, the one it became."""
    from palladion.morph.results import Result
    from palladion.morph.transform import _FadedCopy

    while isinstance(handle, Result):
        t = handle.transform
        pairs = t._ready()
        pair = pairs[handle.index]
        handle = (pair.target if float(t._progress(1.0, handle.index, len(pairs))) >= .5 else pair.source).handle
        handle = handle.handle if isinstance(handle, _FadedCopy) else handle
    return handle


def correspond(old: _Mob, new: _Mob, what: str) -> bool:
    """Makes the two families face each other drawing by drawing, by what they say. False where one of them shows
    nothing of a listing any more."""
    a, b = _Shown(old), _Shown(new)
    if not (a.whole and b.whole):
        return False
    at = pair_letters(a.program, b.program)
    there = {role: m for m, role in b.leaves if role is not None}
    pairs: dict[int, _Mob] = {}
    met: set[int] = set()
    for m, role in a.leaves:
        if role is not None:
            to = ("lines", *at.get(role[1:], (None, None))) if role[0] == "lines" else role
            if (other := there.get(to)) is not None and id(other) not in met:
                pairs[id(m)] = other
                met.add(id(other))
    # What an author put beside the listing's own parts: one for one, where both have as many.
    rest = [[m for m, role in side.leaves if role is None] for side in (a, b)]
    if len(rest[0]) == len(rest[1]):
        for m, other in zip(*rest, strict=True):
            pairs[id(m)] = other
            met.add(id(other))
    come = [(m, role) for m, role in b.leaves if id(m) not in met]
    when = _times(len(pairs) < len(a.leaves), bool(pairs), bool(come))

    def face(m: _Mob) -> tuple[_Mob, _Mob]:
        if not m.points:
            kids = [face(k) for k in m.kids]
            return (_Mob(m.handle, False, [x for x, _ in kids], m.faded, m.point, by_role=True),
                    _Mob(None, False, [y for _, y in kids]))
        other = pairs.get(id(m))
        kids = [face(k) for k in m.kids]  # the buttons of a window's bar, which its card holds
        here = _Mob(m.handle, True, [x for x, _ in kids], m.faded, m.point, by_role=True, when=when["stay" if other else "out"])
        to = _Mob(m.handle, True, [], True, m.point) if other is None else _Mob(other.handle, True, [], other.faded, other.point)
        to.kids = [y for _, y in kids]
        return here, to

    mine, other = face(old)
    groups = {role[0]: (x, y) for x, y in zip(mine.kids, other.kids, strict=True)
              for m, role in _Shown(x).leaves if role is not None and not x.points}
    behind = [m for m, role in come if role is not None and role[0] == "card"]
    for m, role in come:
        x, y = groups.get(role[0] if role is not None else None, (mine, other))
        pair = _Mob(m.handle, True, [], True, when=when["in"]), _Mob(m.handle, True, [])
        if m in behind:
            mine.kids.insert(0, pair[0])
            other.kids.insert(0, pair[1])
        else:
            x.kids.append(pair[0])
            y.kids.append(pair[1])
    old.kids, new.kids = mine.kids, other.kids
    old.by_role = True
    return True


def _times(out: bool, stay: bool, come: bool) -> dict[str, tuple[float, float]]:
    """The share of the play in which each of the three happens."""
    there = [name for name, is_there in (("out", out), ("stay", stay), ("in", come)) if is_there]
    whole = sum(_TIMES[n] for n in there) - _INTO * (len(there) - 1)
    got, at = {}, 0.0
    for name in there:
        got[name] = (at / whole, min(1.0, (at + _TIMES[name]) / whole))
        at += _TIMES[name] - _INTO
    return got


__all__ = ["correspond", "pair_letters", "pair_lines"]
