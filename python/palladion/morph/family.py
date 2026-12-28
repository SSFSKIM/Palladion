"""Which leaf morphs into which: Manim's family alignment (C3 AD8; V5 M3).

Ported from Manim CE 0.20.1 (MIT; licences and what changed in NOTICE.md beside this
file): `Mobject.align_data`, `null_point_align`, `push_self_into_submobjects`,
`align_submobjects`, `add_n_more_submobjects` and `get_point_mobject`
(`manim/mobject/mobject.py`, `manim/mobject/types/vectorized_mobject.py`), on a tree
read from the handles at the hand-over. Point alignment of each pair (subpaths, curve
counts) is the build's: the engine's morph aligns each pair by Manim's `align_points`.

`Transform.begin` aligns its subject with a copy of its target, then zips the two
families' members with points: the i-th of one morphs into the i-th of the other.
Aligning two families makes them the same shape, level by level:

- a member with points facing one without (a group) is pushed into a group of itself
  (`push_self_into_submobjects`: a copy of its own points becomes a member, and it keeps none);
- the side with fewer members repeats them by `add_n_more_submobjects`'s distribution
  (V6's `_distribute`, shared): each repeat is a faded copy of the member's whole
  family (`copy().fade(1)`), so it starts or ends at opacity 0;
- a side with no members at all, facing members, takes points of itself: Manim's
  `VectorizedPoint` at its centre in its style (`get_point_mobject`; an empty group's
  centre is the origin), which the engine morphs as a path of one null curve.

Two cases are not Manim's. What an object draws itself lies under its members, so once it is pushed it is
the first of them (Manim's last, where a filled box that a group turns into ends over its own label). And
an equation of one part holds a group that holds its glyphs, so facing a run of glyphs (a part of another
equation, a text, a number) Manim repeats that group for every glyph of the run, and each glyph turns into
all of them. Here the run faces the group's glyphs (`_same_depth`), one by one:
`TransformFromCopy(line[2], MathTex("10"))` is `TransformFromCopy(line[2], MathTex("10")[0])`.

Nor are two programs. A class that says how two of its kind pair (`_correspond`: a `Code`, by what the lines say) is asked,
and gives each pair its share of the play (`End.when`).

Nor is a plate. The rectangle `add_background_rectangle` puts behind an object is its first member, so
where the letters differ in number Manim pairs it with letters. Here a plate faces the other side's plate, or,
where that has none, a faded copy of itself, so it fades where it stands (`_plate`).

So each aligned pair has two ends (`End`), each a leaf handle's node, a faded copy of
it, or a point of it. V6's `_align` (`palladion.tex.matching`) aligns item trees for
`TransformMatchingTex` and keeps what it needs there (a pair faded at both ends is
dropped, an empty part is a faded point); this one keeps every pair, since Manim's lag
counts them all, and keeps a point in its owner's style.
"""

from __future__ import annotations

from dataclasses import dataclass, field, replace

from palladion.ir.diagnostics import DiagnosticError
from palladion.tex.matching import _distribute


@dataclass(frozen=True)
class End:
    """One end of an aligned pair. `handle` is the leaf whose own points the end is (for
    a point, the handle whose centre and style it takes, None for a group an animation
    makes); `faded`: a faded copy, at opacity 0 (Manim's repeated member); `point`:
    Manim's `get_point_mobject` of it. `when`: the share of the play its pair moves in, from
    and to, None for the whole of it. `shows`: whose outline the handle wears since a `Transform`
    of it, None for its own. `by`: of a faded copy or a point, the part that draws it, one that had become nothing with `handle`;
    `again`: it is one more of those, which has a drawing of its own."""

    handle: object
    faded: bool = False
    point: bool = False
    when: tuple[float, float] | None = None
    shows: object = None
    by: object = None
    again: bool = False


@dataclass
class _Mob:
    """A mobject of a family as `align_data` sees it: whose own points it draws, whether
    it has any, its members, and whether it is a faded copy or a point; `when`, `shows`: as its `End` has them. `opens`, of a
    text taken as one drawing: what gives its letters, which are asked for where the other side has members. `of`, of a part
    that an earlier change left as nothing: what it is a faded copy or a point of. `again`: a copy that the alignment made."""

    handle: object
    points: bool
    kids: list = field(default_factory=list)
    faded: bool = False
    point: bool = False
    when: tuple[float, float] | None = None
    shows: object = None
    opens: object = None
    of: object = None
    again: bool = False


class DuplicateMember(DiagnosticError, ValueError):
    """A drawable reached twice in a morph's family (MORPH_DUPLICATE_MEMBER), at the
    animation's line; a ValueError too, as Manim's zip of the families raises one."""


def duplicate(handle, h, first: str, again: str, what: str | None, site=None) -> DuplicateMember:
    """The refusal of `h`, in the family of `handle` as its member `first` and as `again`: Manim's family counts it
    once, so its aligned families do not zip (the pinned release raises `ValueError: zip() argument ... is longer`),
    and expanded twice it would be drawn twice. A group given one member twice holds it once, as Manim's `add` does."""
    from palladion.expr import call_site

    file, line = site[:2] if site is not None and site[1] > 0 else call_site()
    return DuplicateMember(
        "MORPH_DUPLICATE_MEMBER",
        f"{what or 'a morph'}: {h!r} is in the family of {handle!r} twice (as its member {first} "
        f"and as {again}), which Manim's family counts once, so the aligned families do not pair (Manim's "
        "zip of them raises): put a copy of it in the second place (`.copy()`), building the group with "
        f"`x.copy()` where it holds x as {again} (x being {h!r}), or hold it once", file, line)


def tree(handle, what: str | None = None, site=None) -> _Mob:
    """The family of `handle` as Manim holds it: each member's own points and members (one reached twice is refused)."""
    seen: dict[int, object] = {}

    def walk(h, path: str) -> _Mob:
        points = bool(h._has_own_points())
        if points:
            if id(h) in seen:
                raise duplicate(handle, h, seen[id(h)], path, what, site)
            seen[id(h)] = path
        return _Mob(h, points, [walk(k, f"{path}[{i}]") for i, k in enumerate(h.submobjects)])

    return walk(handle, "")


def style_of(handle) -> dict:
    """The paint of a point of a collection that draws nothing (Manim's `match_style` of a group: its own style; of one an
    animation makes, `VGroup()`'s)."""
    from palladion.mobject import VGroup, VMobject

    scratch = VMobject()
    scratch.match_style(VGroup() if handle is None else handle)
    return {prop: scratch.node.base(prop) for prop in ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity",
                                                       "stroke_width")}


def group(*kids: _Mob) -> _Mob:
    """A group of no points of its own (Manim's `VGroup()` made by an animation)."""
    return _Mob(None, False, list(kids))


def _faded(m: _Mob) -> _Mob:
    """`m.copy().fade(1)`: the whole family at opacity 0."""
    return replace(m, kids=[_faded(k) for k in m.kids], faded=True, again=True)


def _push(m: _Mob) -> None:
    """`push_self_into_submobjects`: a copy of its own points, with no members, becomes its first
    member; it keeps no points."""
    m.kids.insert(0, replace(m, kids=[]))
    m.points = False


def _add_n_more(m: _Mob, n: int, what: str) -> None:
    if n == 0:
        return
    if not m.kids:
        # `get_point_mobject`: n points at its centre, in its style (a faded copy's faded);
        # a group with no points has its centre at the origin
        m.kids = [_Mob(m.handle, True, [], m.faded, True) for _ in range(n)]
        return
    out, seen = [], set()
    for k, repeat in _distribute([(k, False) for k in m.kids], n):
        out.append(_faded(k) if repeat and id(k) in seen else k)
        seen.add(id(k))
    m.kids = out


def _run(m: _Mob) -> bool:
    """Whether its members are two or more single drawings (a glyph, or a group of one)."""
    def one(k: _Mob) -> bool:
        while not k.points and len(k.kids) == 1:
            k = k.kids[0]
        return k.points and not k.kids

    return not m.points and len(m.kids) > 1 and all(map(one, m.kids))


def _one_part(m: _Mob) -> bool:
    """Whether it is an equation of one part of two or more glyphs."""
    from palladion.tex.mathtex import SingleStringMathTex

    return (isinstance(m.handle, SingleStringMathTex) and not m.points and len(m.kids) == 1
            and not m.kids[0].points and _run(m.kids[0]))


def _same_depth(source: _Mob, target: _Mob) -> None:
    """An equation of one part facing a run of glyphs faces it with its own (the module's
    docstring). The target takes the level or loses it: a source's tree is what later items read."""
    if _one_part(source) and _run(target):
        target.kids = [_Mob(None, False, target.kids)]
    elif _one_part(target) and _run(source):
        target.kids = target.kids[0].kids


def _plate(m: _Mob) -> _Mob | None:
    """Its background rectangle, where that is its first member and not its only one."""
    rect = getattr(m.handle, "__dict__", {}).get("background_rectangle")
    return m.kids[0] if rect is not None and len(m.kids) > 1 and m.kids[0].handle is rect else None


def _spoken(m: _Mob):
    """How the class of its object, or of what it stands for, pairs two of its kind, where that says it (a `Code`)."""
    h = getattr(m.handle, "__dict__", {}).get("_projected", type(m.handle))
    return getattr(h, "_correspond", None)


def _align(m1: _Mob, m2: _Mob, what: str) -> None:
    for a, b in ((m1, m2), (m2, m1)):
        if a.opens is not None and b.kids:
            a.points, a.kids, a.opens = False, a.opens(), None
    if (pairs := _spoken(m1)) is not None and _spoken(m2) is pairs and pairs(m1, m2, what):
        return
    p1, p2 = _plate(m1), _plate(m2)
    if p1 is not None or p2 is not None:
        for m, p in ((m1, p1), (m2, p2)):
            if p is not None:
                m.kids = m.kids[1:]
        _align(m1, m2, what)
        p1, p2 = p1 if p1 is not None else _faded(p2), p2 if p2 is not None else _faded(p1)
        _align(p1, p2, what)
        m1.kids, m2.kids = [p1, *m1.kids], [p2, *m2.kids]
        return
    _same_depth(m1, m2)
    for a, b in ((m1, m2), (m2, m1)):  # null_point_align
        if not a.points and b.points:
            _push(b)
    n1, n2 = len(m1.kids), len(m2.kids)  # align_submobjects
    _add_n_more(m1, max(0, n2 - n1), what)
    _add_n_more(m2, max(0, n1 - n2), what)
    for k1, k2 in zip(m1.kids, m2.kids, strict=True):
        _align(k1, k2, what)


def _with_points(m: _Mob, out: list) -> list:
    """`family_members_with_points`, in Manim's order (pre-order)."""
    if m.points:
        out.append(End(m.handle, m.faded, m.point, m.when, m.shows) if m.of is None else End(
            m.of, m.faded, m.point, m.when, m.shows, by=None if m.again else m.handle, again=m.again))
    for k in m.kids:
        _with_points(k, out)
    return out


def _leave_nothing(m1: _Mob, m2: _Mob) -> None:
    """A part that an earlier change left as nothing, and that has no partner now either, has no part in this one."""
    if m1.of is not None and (m2.faded or m2.point):
        m1.points = m2.points = False
    for a, b in zip(m1.kids, m2.kids, strict=True):
        _leave_nothing(a, b)


def align(mobject: _Mob, target: _Mob, what: str) -> list[tuple[End, End]]:
    """`mobject.align_data(target)` (both trees are changed), then the two families'
    members with points zipped: the aligned pairs, in Manim's order."""
    _align(mobject, target, what)
    _leave_nothing(mobject, target)
    a, b = _with_points(mobject, []), _with_points(target, [])
    if len(a) != len(b):  # each level leaves both sides with points or both without
        raise AssertionError(f"internal: {what}'s aligned families have {len(a)} and {len(b)} members with points")
    if not a:
        raise ValueError(f"{what}: neither family has a member with points, so nothing morphs")
    return list(zip(a, b, strict=True))


def walked(m: _Mob):
    """`m` and all that it holds, in Manim's order."""
    yield m
    for k in m.kids:
        yield from walked(k)


def copies(m: _Mob) -> set[int]:
    """The ids of those in the aligned family `m` that no object of the script's is: what the alignment repeated or made, with all
    that these hold. A handle stands for its first occurrence."""
    out, first = set(), set()

    def go(m, inside: bool) -> None:
        inside = inside or m.handle is None or (m.faded or m.point) and m.of is None or id(m.handle) in first
        (out.add(id(m)) if inside else first.add(id(m.handle)))
        for k in m.kids:
            go(k, inside)

    go(m, False)
    return out


def regrouped(kids, now, more) -> list:
    """What an object is made of once `now` are its members, of which a change of shape had made `kids`: the members of then and,
    each with `more(it)`, what it drew beside them, which stays. That lies after the member that it lay after, or where that
    was; and a member that comes in where another went takes its place."""
    out, runs = [], []  # `[a member of then, what lay after it]`
    for k in kids:
        if more(k):
            (runs[-1] if runs else out).append(k)
        else:
            runs.append([k])
    stays = {id(m) for m in now}
    for m in now:
        run = next((r for r in runs if r[0] is m), None)
        while runs and id(runs[0][0]) not in stays:
            gone = runs.pop(0)
            if run is None:  # it takes this one's place
                run = [m, *gone[1:]]
                break
            out += gone[1:]
        if run is None:
            run = [m]
        else:
            runs = [r for r in runs if r is not run]
        out += run
    return out + [k for r in runs for k in r[1:]]


__all__ = ["DuplicateMember", "End", "align", "copies", "duplicate", "group", "regrouped", "style_of", "tree", "walked"]
