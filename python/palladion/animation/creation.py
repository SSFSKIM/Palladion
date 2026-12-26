"""Manim's creation animations (C3 V5): `Create`, `Uncreate`, `DrawBorderThenFill`,
`Write`, `Unwrite`, `SpiralIn`, `ShowIncreasingSubsets`, `ShowSubmobjectsOneByOne`.

Ported from `manim/animation/creation.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim replaces each drawn member's points, every
frame, by the part of them between two proportions of its curves
(`pointwise_become_partial`); here that part is the member's visible range (the engine's
trim, AD8), a function of progress, asked of the member (`reveal.py`). Where Manim also
sets a member's style (the outline of `DrawBorderThenFill`, the opacity of the reveals by
count) the style is written on the nodes that draw the member's paint
(`Mobject._paint_nodes`), each from its own value when the animation starts; where it
moves a member (`SpiralIn`) the move is the member's nodes' translation, from reads of the
state when the animation starts (AD7).

The drawn members are asked for at the hand-over (`_prepare`), never at the author's
line, and so are the defaults `Write` computes from their number.
"""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.compat import idioms
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import at_start
from palladion.mobject.style import STROKE_WIDTH_UNIT, _paint_color
from palladion.rate import double_smooth, linear, smooth
from palladion.theme import constants as C
from palladion.timeline.animation import _STAND_INS, Change, _handles_only

from . import dashed_reveal
from ._base import ManimAnimation, ScoreValue
from ._direct import placed
from .reveal import drawn_members, paint_nodes, refuse_typeset_items


class _Prepared(ManimAnimation):
    """An animation whose changes are built at the hand-over (`_set_up`, from its
    subjects' members as they stand then) and written at the progress of the instance
    that writes them.

    `_set_up` answers `(progress, changes)` pairs: each change's value is a function of
    what `progress(animation, p)` gives (a member's own progress, a count), never of the
    animation's linear progress, and `changes()` composes the two with the animation that
    emits. That is not always the one that set up: a wrapper's stand-in (a
    `ChangeSpeed`'s) is a copy of the held animation with the wrapper's rate function
    and length, which shares what the hand-over made, so a change that read the progress
    of the animation that set up would play the held rate under the wrapper's."""

    def changes(self) -> list[Change]:
        return [c.of(lambda p, cur, c=c, f=f: c.value(f(self, p), cur))
                for f, made in self._ready() for c in made]


def _member(i: int, n: int):
    """Member `i` of `n`'s own progress (`alpha`, rate function, lag and reversal applied)."""
    return lambda anim, p: anim.alpha(p, i, n)


def _revealed(m, start, end, what: str, site=None) -> list:
    """`m._reveal(start, end)`, refused for a dashed path: Manim reveals a
    `DashedVMobject` dash after dash (its dashes are its members), and here its dashes
    are one path node's pattern laid along the whole path, which the trim cuts, gaps
    included. `Create` draws one dash after another (`dashed_reveal.py`); the other
    reveals (`DrawBorderThenFill`, `Write`, `ShowPassingFlash`) draw or style several
    dashes at once, each its own way, which one path's trim and paint cannot hold."""
    if dashed_reveal.is_dashed(m):
        from palladion.expr import call_site

        file, line = site if site is not None and site[1] > 0 else call_site()  # the animation's line
        raise DashedRevealRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"{what} of {m!r}, a dashed path: Manim's {what} draws or styles its dashes, its members there, several "
            "at once each its own way, and here its dashes are one path's pattern, with one visible range and one "
            f"paint. Write `Create(...)` of the same subject in place of `{what}(...)` (Create draws the dashes one "
            "after another, as Manim's Create does), or `FadeIn(...)` of it", file, line)
    return m._reveal(start, end)


class DashedRevealRefused(DiagnosticError, NotImplementedError):
    """A reveal of a dashed path other than Create (MANIM_FORM_UNSUPPORTED)."""


class ShowPartial(_Prepared):
    """The base of the reveals: of each drawn member (the subject's family members with
    points, in Manim's order) the part `_bounds(a)` shows at the member's own progress
    `a`, which is the animation's under its rate function and lag (`alpha`), as the
    member answers for that part (`Mobject._reveal`: a path its trim).

    The members are asked at the hand-over (`_prepare`), after it has declared the
    glyphs of the subject this names (`_members_needed`): a reveal of an equation is
    always per glyph, each with its own range under the lag, as Manim's is.

    Manim reveals the part of the member as it stands when the animation starts (a
    copy, `pointwise_become_partial` of it); here the part of the whole path. Where the
    path's visible range at the start is not provably all of it (an earlier reveal left
    it partial), the reveal is refused once the clips are written (`_check`); one that is
    still changing then is gone on with from where it is (`timeline.takeover`)."""

    def _members_needed(self) -> list:
        """The subject, drawn by its members: an equation's or a text's glyphs."""
        return [self.mobjects[0]]

    def _bounds(self, a) -> tuple:
        """`(start, end)` proportions at member progress `a`; None for an end that stays."""
        raise NotImplementedError

    _by_dash = False  # whether a dashed path is drawn dash after dash (Create), else refused

    def _set_up(self) -> list:
        members = drawn_members(self.mobjects[0])
        lo, hi = self._bounds(0.0)
        start = None if lo is None else (lambda a: self._bounds(a)[0])
        end = None if hi is None else (lambda a: self._bounds(a)[1])
        what = type(self).__name__
        if not (self._by_dash and any(dashed_reveal.is_dashed(m) for m in members)):
            n = len(members)
            return [(_member(i, n), _revealed(m, start, end, what, self.site)) for i, m in enumerate(members)]
        # Manim's drawn members: a dashed path stands for its dashes (none with no dash),
        # each with its own slot in the lag; the shape itself has no points there. One whose
        # dashes have no one place is drawn as a path is, by one visible range.
        plans = [dashed_reveal.plan(m, what, self.site) if dashed_reveal.is_dashed(m) and dashed_reveal.stand(m)
                 else None for m in members]
        if len(members) > 1 and self.lag_ratio < 1:  # the lag is over the shapes (`dashed_reveal._InTurn`)
            n = len(members)
            return [(_member(i, n), m._reveal(start, end)) if p is None else
                    (dashed_reveal._InTurn(m, p[0], i, n, p[1], p[2], what), m._reveal(None, lambda e: e))
                    for i, (m, p) in enumerate(zip(members, plans, strict=True)) if p is None or p[0]]
        total = sum(1 if p is None else len(p[0]) for p in plans)
        out, k = [], 0
        for m, p in zip(members, plans, strict=True):
            if p is None:
                out.append((_member(k, total), m._reveal(start, end)))
                k += 1
            elif p[0]:
                spans, offset, equal = p
                out.append((dashed_reveal._ByDash(m, spans, k, total, offset, equal, what),
                            m._reveal(None, lambda e: e)))
                k += len(spans)
        return out

    def _check(self, compiler) -> None:
        super()._check(compiler)
        _check_whole(self, compiler)
        _check_dashes(self, compiler)
        _check_warps(self, compiler)


# How far short of its side a range end may fall and still cover the path: the roundoff of
# Manim's member progress, which at its end is `p · full - index · lag` (0.9999999999999999
# for the last of three members at lag 0.2), kept as Manim computes it.
_ROUNDOFF = 1e-12


def _check_whole(anim, compiler) -> None:
    """Refuses a reveal of a path whose visible range an earlier animation left short of
    all of it: Manim reveals the part of the path as it stands when the reveal starts, and
    here the part of the whole path.

    What the author set is not refused: a forward reveal moves the end of the range and
    leaves a start the author set where it is. So an end is checked only where something
    before the reveal wrote it, and it covers the path where its value is known to reach
    past its side (`trim_start <= 0`, `trim_end >= 1`, each to within `_ROUNDOFF`:
    Manim's `pointwise_become_partial` and the engine's trim both give the whole path
    there, as a lagged reveal whose rate function overshoots leaves it)."""
    what = type(anim).__name__
    start, end = (lambda v: v <= _ROUNDOFF), (lambda v: v >= 1.0 - _ROUNDOFF)
    trim = (("trim_start", 0, "trim_start", start), ("trim_end", 0, "trim_end", end))
    seen = set()
    for _, made in anim._ready():
        for c in made:
            node = c.node
            ends = trim if c.prop in ("trim_start", "trim_end") else None
            if id(node) in seen or ends is None:
                continue
            seen.add(id(node))
            for prop, k, name, covers in ends:
                if not any(compiler.before(w, anim) for w in compiler.writers(node, prop) if w is not anim) or (
                        id(anim), id(node), prop) in compiler.properties.goes_on:
                    continue  # the author's value, or one it takes over from an animation that still changes it
                held = compiler.held(node, prop, at=anim)
                if held is not None and covers(held[k]):
                    continue
                why = (f"its {name} when it starts is "
                       f"{'not known at compile' if held is None else f'{held[k]:g}'}, left by an animation before it")
                raise NotImplementedError(
                    f"{what} at {anim.site[0]}:{anim.site[1]} reveals {node.type_name} {node.key or ''}".rstrip()
                    + f" whose visible range is not all of it ({why}): Manim reveals the part of the path as it "
                    "stands when the reveal starts, and here the reveal is of the whole path. Reveal a fresh path, "
                    "or a copy of this one taken before the earlier animation (`path.copy()`), whose range is whole")


def _check_dashes(anim, compiler) -> None:
    """Refuses a dashed path drawn dash after dash whose dashes may not be where Manim's
    are when the reveal plays. Manim cuts its dashes when the shape is made, and every
    later edit moves the pieces it cut; the engine lays them again at each instant, on the
    path as it then is. So refused: a dash offset changed beside the reveal, or before it to
    another value; and a change of the path's points (a warp) beside it, or before it
    unless it is a map that cutting commutes with (`_keeps_cut`). A node's own transform
    (a shift, turn or scale, `.animate` or `Rotate`) is applied after the dashes are laid,
    as Manim applies it to its pieces, and is never refused."""
    what = type(anim).__name__
    for f, _ in anim._ready():
        if not isinstance(f, dashed_reveal._ByDash):
            continue
        node, why = f.node, None
        for w in compiler.writers(node, "dash_offset"):
            if w is anim or compiler.before(anim, w):
                continue
            if not compiler.before(w, anim):
                why = f"{type(w).__name__} changes its dash offset beside it"
            else:
                held = compiler.held(node, "dash_offset", at=anim)
                if held is None or held[0] != f.offset:
                    why = f"{type(w).__name__} changes its dash offset before it"
            if why:
                break
        for w in [] if why else compiler.writers(node, "geometry"):
            if w is anim or compiler.before(anim, w):
                continue
            if not compiler.before(w, anim):
                why = f"{type(w).__name__} changes its points beside it"
            else:
                why = _keeps_cut(w, f.equal_lengths)
            if why:
                break
        if why:
            raise NotImplementedError(
                f"{what} at {anim.site[0]}:{anim.site[1]} draws {node.type_name} {node.key or ''}".rstrip()
                + f" dash after dash, and {why}: Manim cuts the dashes when the shape is made and moves the "
                "pieces it cut, where the engine lays them on the path as it is. Change the dash offset or the "
                "points after the Create, move the shape by its own transform (shift, rotate, scale), or Create "
                "a shape made as it will be drawn")


# The one remedy for a reveal of a traced plot across a warp, as an author types it: a path of the
# plot's points (Manim's), styled as the plot, which the engine trims by Manim's curves through any
# warp. PLOT_TRIM_UNDER_WARP's fix (cpp/ir/diagnostics/c3.toml) names the same call; a test holds
# the two together.
_PLOT_WARP_REMEDY = "VMobject().add_subpath(plot.points).match_style(plot)"


def _check_warps(anim, compiler) -> None:
    """Refuses a reveal of a traced plot that a warp would hold partly revealed. A traced plot's
    trim is a position on its parameter range (package.fbs TrimMode), which the engine does not
    yet keep through a warp's capture: it refuses such a frame by name (PLOT_TRIM_UNDER_WARP),
    and this says so at build, with the remedy. Refused: a warp of the plot's node before the
    reveal or beside it; and a warp after it where the trim the reveal leaves when the warp starts
    is known and not whole. A warp after a reveal that leaves the plot whole (`Create`, then
    `ApplyMatrix`) is not refused; one whose trim is not known at compile builds, and the engine
    refuses what it draws.

    The writers of a node's geometry are its warps and nothing else (`compiler.warp` is the one
    place that records one), as the engine's geometry track holds only warp clips; a morph is a
    node of its own that reads the plot and writes nothing of it, so a morph before, beside or
    after a reveal is not refused, here or by the engine."""
    from palladion.core import ParametricCurve as TracedCurve
    from palladion.ir import schema_fb as fb

    what = type(anim).__name__
    seen = set()
    for _, made in anim._ready():
        for c in made:
            node = c.node
            if (c.prop not in ("trim_start", "trim_end") or not isinstance(node, TracedCurve) or id(node) in seen
                    or node.trim_mode != fb.TrimMode.Proportion):
                continue
            seen.add(id(node))
            for w in compiler.writers(node, "geometry"):
                if w is anim:
                    continue
                if compiler.before(anim, w):
                    held = [compiler.held(node, prop, at=w) for prop in ("trim_start", "trim_end")]
                    if None in held or (held[0][0] <= _ROUNDOFF and held[1][0] >= 1.0 - _ROUNDOFF):
                        continue  # whole when the warp starts, or not known at compile (the engine's)
                    order = f"{type(w).__name__} after it, which starts while the plot is partly revealed"
                else:
                    order = f"after {type(w).__name__}" if compiler.before(w, anim) else f"beside {type(w).__name__}"
                raise NotImplementedError(
                    f"{what} at {anim.site[0]}:{anim.site[1]} of {node.type_name} {node.key or ''}".rstrip()
                    + f" {order}: a plot is revealed by its parameter range, which this build does not yet keep "
                    "through a warp; warp and reveal a path made of the plot's points instead, whose curves are "
                    f"Manim's: {_PLOT_WARP_REMEDY}")


def _keeps_cut(w, equal_lengths: bool) -> str | None:
    """Why a warp `w` before the reveal moves Manim's dashes off the engine's, None where it
    does not. An affine map takes the subcurve of an image to the image of the subcurve,
    so dashes placed by proportion of curves stay Manim's under any; dashes placed by
    equal lengths stay Manim's only under a similarity, which scales every length alike.
    The affine maps the compile can prove are `ApplyMatrix`'s whose matrix is numbers."""
    from .pointwise import ApplyMatrix

    name = type(w).__name__
    m = getattr(w, "matrix", None)
    if not isinstance(w, ApplyMatrix) or m is None or m.dtype == object:
        return (f"{name} changes its points before it by a map not proven affine (Manim maps each cut dash's "
                "anchors and handles)")
    if equal_lengths:
        a = np.asarray(m, dtype=float)[:2, :2]
        g = a.T @ a
        k = max(abs(g[0, 0]), abs(g[1, 1]), 1e-300)
        if abs(g[0, 0] - g[1, 1]) > 1e-12 * k or abs(g[0, 1]) > 1e-12 * k:
            return (f"{name} changes its points before it by a map that is not a similarity, and its dashes are "
                    "laid by equal lengths, which such a map makes unequal")
    return None


class Create(ShowPartial):
    """Draws `mobject` from the start of each of its paths to the end, one member after
    another (`lag_ratio` 1), and puts it on screen. A dashed path is drawn dash after
    dash, each dash a member of the lag as in Manim (`dashed_reveal.py`); in a group with
    a `lag_ratio` below 1 each dashed path is one member, `lag_ratio=0` drawing all of them
    together. One whose dashes move with a live value is drawn along its path, dashes and
    gaps, by one visible range. A text is drawn letter by letter, in a group too, where
    `FadeIn(group, lag_ratio=...)` takes each text whole."""

    _by_dash = True

    def __init__(self, mobject, lag_ratio: float = 1.0, introducer: bool = True, *, run_time=1.0, rate_func=smooth,
                 reverse_rate_function: bool = False, name: str | None = None, remover: bool = False,
                 suspend_mobject_updating: bool | None = None, key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)

    def _bounds(self, a) -> tuple:
        return (None, a)


class Uncreate(Create):
    """`Create` run backwards: each member is undrawn from its end to its start, the
    first member first (the rate function reversed per member, Manim's
    `reverse_rate_function`), and the subject is taken off screen at the end.

    As in Manim, what is left is the empty range: an object introduced again afterwards
    shows nothing until it is drawn again."""

    def __init__(self, mobject, reverse_rate_function: bool = True, remover: bool = True, *, lag_ratio: float = 1.0,
                 run_time=1.0, rate_func=smooth, name: str | None = None, suspend_mobject_updating: bool | None = None,
                 key: str | None = None):
        super().__init__(mobject, lag_ratio=lag_ratio, introducer=False, run_time=run_time, rate_func=rate_func,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, key=key)


# -- stroke, then fill --------------------------------------------------------------------


def _where(cond, then, otherwise):
    """`X.where`, or the branch itself where the condition is a number (a numeric
    progress, such as the end the compile folds into what a property holds next)."""
    if isinstance(cond, (bool, np.bool_)):
        return then if cond else otherwise
    return X.where(cond, then, otherwise)


def _halves(a):
    """Manim's `integer_interpolate(0, 2, a)` as `(second half, residue)`: the half of a
    member's progress `a` it is in, and the progress within it (0 at or below 0, 1 at or
    above 1)."""
    second = a >= 0.5
    residue = _where(a >= 1, 1.0, _where(a <= 0, 0.0, _where(second, 2 * a - 1, 2 * a)))
    return second, residue


def _lerp(start, end, t):
    """Manim's `interpolate`: `(1 - t) · start + t · end`."""
    return (1 - t) * start + t * end


class DrawBorderThenFill(_Prepared):
    """Draws each member's outline (`stroke_color`, or Manim's outline colour, at
    `stroke_width`, no fill) in the first half of the member's progress, then takes its
    style from the outline's to its own in the second (Manim's `interpolate_submobject`):
    the outline is the member's visible range, then its paint.

    Manim's outline is a copy of the subject whose members with points, in family order,
    each set the stroke of their whole family (`set_stroke(color, width)`, `family=True`)
    to the colour `get_stroke_color` gives of them as the walk leaves them; so with no
    `stroke_color` every member's outline colour is the stroke colour, at the start, of
    the outermost member with points that holds it (itself, for a member no other with
    points holds): a red square holding a blue circle outlines both in red."""

    stroke_color = ScoreValue()

    def __init__(self, vmobject, run_time=2, rate_func=double_smooth, stroke_width: float = 2, stroke_color=None,
                 introducer: bool = True, *, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool | None = None,
                 key: str | None = None):
        super().__init__(vmobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self.stroke_width, self.stroke_color = stroke_width, stroke_color

    def _members_needed(self) -> list:
        """The subject, drawn by its members: an equation's or a text's glyphs."""
        return [self.mobjects[0]]

    def _members(self) -> list:
        """The drawn members, in the order the lag takes them."""
        return drawn_members(self.mobjects[0])

    def _set_up(self) -> list:
        members = self._members()
        n = len(members)
        holder = _outline_holders(self.mobjects[0]) if self.stroke_color is None else {}
        what = type(self).__name__
        out = []
        for i, m in enumerate(members):
            if m._material():
                raise NotImplementedError(f"{what} of {m!r}, a solid, which has no outline to draw and no inside to fill: FadeIn(it) or "
                                          "GrowFromCenter(it) brings it in, and Create(it) draws on a curve or a formula's surface")
            made = list(_revealed(m, None, _border_end, what, self.site))
            source = holder.get(id(m), m)
            for node in m._paint_nodes():
                made.extend(self._paint(node, None if source is m else source._paint_nodes()[0]))
            out.append((_member(i, n), made))
        return out

    def _check(self, compiler) -> None:
        super()._check(compiler)
        _check_whole(self, compiler)
        _check_warps(self, compiler)

    def _paint(self, node, source) -> list[Change]:
        """The member's paint on `node`, at the member's progress `a`: the outline's (no
        fill, the outline's stroke) in the first half, interpolated to its own (`cur`,
        its value at the start) in the second. The outline keeps the fill's colour and
        the stroke's opacity, and takes `stroke_color` if given, else the stroke colour
        of `source`'s node at the start where another member's outline colours it
        (Manim's `get_stroke_color` of the outline, whose fill is already transparent,
        is the stroke's colour whatever its width), else its own, so only these change."""
        width = self.stroke_width * STROKE_WIDTH_UNIT

        def styled(outline):
            def value(a, cur):
                second, t = _halves(a)
                return tuple(_where(second, _lerp(o, c, t), o) for o, c in zip(outline(cur), cur, strict=True))
            return value

        out = [Change(node, "stroke_width", styled(lambda cur: (width,)))]
        if hasattr(type(node), "fill_opacity"):  # a line in space has no inside
            out.insert(0, Change(node, "fill_opacity", styled(lambda cur: (0.0,))))
        if self.stroke_color is not None:
            color = tuple(float(c) for c in _paint_color(self.stroke_color))
            out.append(Change(node, "stroke_color", styled(lambda cur: color)))
        elif source is not None:
            out.append(Change(node, "stroke_color", styled(
                lambda cur: tuple(source.read("stroke_color", k, captured=True) for k in range(len(cur))))))
        return out


def _border_end(a):
    """The outline's visible end at member progress `a`: drawn in the first half, whole in
    the second."""
    second, residue = _halves(a)
    return _where(second, 1.0, residue)


def _outline_holders(subject) -> dict:
    """`id(member) -> the member whose stroke colour its outline takes`: the outermost
    member with points that holds it (the class's docstring). Family order puts a holder
    before what it holds, so the first to claim a member is the outermost."""
    out: dict = {}
    for m in subject.family_members_with_points():
        for d in m.family_members_with_points():
            out.setdefault(id(d), m)
    return out


# Manim's `get_outline` builds the outline copy each frame reads: a per-frame hook (MANIM_IDIOM).
idioms.install(DrawBorderThenFill, "class:DrawBorderThenFill")


class Write(DrawBorderThenFill):
    """Hand-writes `vmobject`: `DrawBorderThenFill` over its drawn members one after
    another, linear. It takes 1 s, and 2 s for 15 letters or more; `run_time=` says otherwise.
    Manim's defaults come from the number of drawn members `n` (the letters of a text): a run
    time of 1 s below 15 members and 2 s from 15, a lag ratio of `min(4 / n, 0.2)`.

    Manim counts at `Write`'s own line. Here the count waits for the first reader of
    either default, and both are resolved together, once, from one walk, and held from
    then on (a copy holds them too): a group that holds the `Write` reads its run time
    when the group is built (its windows are fixed then, as Manim's are), else the
    compile reads it after the hand-over, where the members are settled. A family that
    grows after that read is drawn whole, at the defaults counted then.

    `reverse=True` writes the members in the opposite order (Manim inverts the family
    for the animation) and, unless `remover` says otherwise, takes the subject off
    screen at its end instead of putting it on at its start."""

    def __init__(self, vmobject, rate_func=linear, reverse: bool = False, *, run_time=None, lag_ratio=None,
                 remover=None, stroke_width: float = 2, stroke_color=None, reverse_rate_function: bool = False,
                 name: str | None = None, suspend_mobject_updating: bool | None = None, key: str | None = None):
        given = (run_time, lag_ratio)
        super().__init__(vmobject, run_time=1 if run_time is None else run_time, rate_func=rate_func,
                         stroke_width=stroke_width, stroke_color=stroke_color, introducer=not reverse,
                         lag_ratio=0.0 if lag_ratio is None else lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name,
                         remover=reverse if remover is None else remover,
                         suspend_mobject_updating=suspend_mobject_updating, key=key)
        self.reverse = reverse
        for attr, value in zip(("_length", "_lag_ratio"), given, strict=True):
            if value is None:  # the constructor's stand-in value: the default is counted when first read
                del self.__dict__[attr]

    @staticmethod
    def _defaults_for(length):
        return (1 if length < 15 else 2), min(4.0 / max(1.0, length), 0.2)

    def _held_write(self):
        """The Write whose settings are the author's: itself, or, where this is the stand-in a
        wrapper plays (a `ChangeSpeed`'s, which always carries the wrapper's length), the held
        Write it was copied from, whose run time and lag ratio are not scaled."""
        for held, stand in (_STAND_INS.get() or {}).values():
            if stand is self and isinstance(self.__dict__.get("_copy_of"), Write):
                return self.__dict__["_copy_of"]
        return self

    def _check_view_defaults(self, view):
        """Intervals already use the default read on the original family.
        A change of count alone is harmless if both defaults are unchanged."""
        held = self._held_write()
        if view is self.mobject or ("_length" in vars(held) and "_lag_ratio" in vars(held)):
            return
        run, lag = self._defaults_for(_drawn_count(view))
        if "_length" in vars(held):
            run = held.run_time
        if "_lag_ratio" in vars(held):
            lag = held.lag_ratio
        if (held.run_time, held.lag_ratio) != (run, lag):
            where = ""
            if held is not self:  # a ChangeSpeed's stand-in: the wrapper scales the held Write's own run time
                where = " to the Write the ChangeSpeed holds (the ChangeSpeed scales its run time)"
            raise NotImplementedError(
                f"TRANSFORM_DEFAULT: {type(self).__name__} counted the authored family, but its "
                "aligned members give different defaults. Supply both explicitly"
                f"{where}: run_time={run}, lag_ratio={lag}.")

    def _from_length(self) -> tuple:
        """Manim's `_set_default_config_from_length`, `(run_time, lag_ratio)`: counted at
        the first read and held."""
        held = self.__dict__.get("_defaults")
        if held is None:
            length = _drawn_count(self.mobjects[0])
            held = self.__dict__["_defaults"] = self._defaults_for(length)
        return held

    # Each of the two is the value given or assigned since (a wrapper's stand-in takes the
    # wrapper's length), else the default counted from the members.
    @property
    def length(self):
        if "_length" in self.__dict__:
            return self.__dict__["_length"]
        return ("fixed", self._from_length()[0])

    @length.setter
    def length(self, value) -> None:
        self.__dict__["_length"] = value

    @property
    def lag_ratio(self):
        if "_lag_ratio" in self.__dict__:
            return self.__dict__["_lag_ratio"]
        return self._from_length()[1]

    @lag_ratio.setter
    def lag_ratio(self, value) -> None:
        self.__dict__["_lag_ratio"] = value

    def _members(self) -> list:
        return drawn_members(self.mobjects[0], inverted=self.reverse)


def _drawn_count(subject) -> int:
    """`len(drawn_members(subject))` as it will be once the typesets in it are declared,
    declaring nothing (a read decides no declaration): the members with points of a
    family walk, each once, a typeset, a part or a glyph giving its glyphs as keys
    (`_drawn_keys`, V6) instead of being walked, so a glyph a whole and its part both
    reach counts once, as Manim's walk removes repeats."""
    seen, keys, stack, memo = set(), {}, [subject], {}  # memo: one count's provider answers (V6)
    while stack:
        m = stack.pop()
        if id(m) in seen:
            continue
        seen.add(id(m))
        own = getattr(m, "_drawn_keys", None)
        if callable(own):
            keys.update(dict.fromkeys(own(memo)))
            continue
        if m._has_own_points():
            keys[id(m)] = None
        stack.extend(reversed(m._submobjects))
    return len(keys)


class Unwrite(Write):
    """`Write` run backwards: the members are erased from the last (`reverse=True`) and
    the subject is taken off screen at the end. With `reverse=False` the first member
    goes first and, as in Manim, the subject stays on screen with nothing drawn."""

    def __init__(self, vmobject, rate_func=linear, reverse: bool = True, *, run_time=None, lag_ratio=None,
                 remover=None, stroke_width: float = 2, stroke_color=None, name: str | None = None,
                 suspend_mobject_updating: bool | None = None, key: str | None = None):
        super().__init__(vmobject, rate_func=rate_func, reverse=reverse, run_time=run_time, lag_ratio=lag_ratio,
                         remover=remover, stroke_width=stroke_width, stroke_color=stroke_color,
                         reverse_rate_function=True, name=name, suspend_mobject_updating=suspend_mobject_updating,
                         key=key)


# -- a spiral in ----------------------------------------------------------------------------


class SpiralIn(_Prepared):
    """Puts `shapes` on screen, each of its shapes (`for shape in shapes`) flying in
    from `scale_factor` times its distance from the group's centre on a spiral that
    turns once about that centre while its own orientation stays, and fading in over
    the first `fade_in_fraction` of the progress.

    Manim moves the shapes when the animation is constructed and restores them every
    frame; at progress `a` (under the rate function; no lag) a shape is displaced from
    where it stands by `R(τa)(m - c + k(1 - a)(f - c)) - (m - c)`, with `c` the group's
    centre, `f` the shape's centre, `m` its centre of mass, all as they are when the
    animation starts, `k` the scale factor and `R` the turn about OUT. Its fill and
    stroke opacity are `min(o, a · o / fade_in_fraction)` of its own opacity `o` then,
    set on its whole family as Manim's `set_fill` sets it.

    Named difference: Manim moves the shapes to their starting places at the author's
    line, so a shape already on screen before the animation shows there until it
    starts; here it stays where it is until then.

    A `lag_ratio` starts the shapes one after another (Manim's takes one and ignores it)."""

    def __init__(self, shapes, scale_factor: float = 8, fade_in_fraction=0.3, *, run_time=1.0, rate_func=smooth,
                 lag_ratio: float = 0.0, reverse_rate_function: bool = False, name: str | None = None,
                 remover: bool = False, suspend_mobject_updating: bool | None = None, key: str | None = None):
        super().__init__(shapes, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=True, key=key)
        self.scale_factor, self.fade_in_fraction = scale_factor, fade_in_fraction

    def _set_up(self) -> list:
        whole = self.mobjects[0]
        refuse_typeset_items(whole, type(self).__name__)
        c = at_start(whole).get_center()  # reads of the state when the animation starts
        out, shapes = [], list(whole)
        for i, shape in enumerate(shapes):
            view = at_start(shape)
            f, m = view.get_center(), _center_of_mass(shape)
            out.append((_rated(i, len(shapes)),
                        [*self._spiral(shape, m - c, (f - c) * self.scale_factor),
                         *self._fade(shape, view.get_fill_opacity(), view.get_stroke_opacity())]))
        return out

    def _spiral(self, shape, mc, fc) -> list[Change]:
        def offset(a):
            v = [mc[i] + fc[i] * (1 - a) for i in range(3)]
            cos, sin = X.cos(C.TAU * a), X.sin(C.TAU * a)
            return (v[0] * cos - v[1] * sin - mc[0], v[0] * sin + v[1] * cos - mc[1], v[2] - mc[2])

        def moved(frame):  # the shape's displacement, where the node is drawn
            return lambda a, cur: tuple(x + d for x, d in zip(cur, frame.vector(offset(a)), strict=True))

        return [Change(node, "translation", moved(frame)) for node, _, _, frame in placed(shape, "SpiralIn")]

    def _fade(self, shape, fill, stroke) -> list[Change]:
        def faded(o):
            def value(a, cur):
                b = a * o / self.fade_in_fraction
                return (_where(b < o, b, o),)  # Python's min(o, b)
            return value

        return [Change(node, prop, faded(o))
                for node in paint_nodes(shape)
                for prop, o in (("fill_opacity", fill), ("stroke_opacity", stroke))]


def _rated(index: int, count: int):
    """Shape `index`'s progress: the rate function of the animation's, at the shape's place in
    the lag. No reversal, which Manim's `SpiralIn.interpolate_mobject` does not apply."""
    def progress(anim, p):
        lag = anim.lag_ratio
        return anim.rate_func(p * ((count - 1) * lag + 1) - index * lag if lag and count > 1 else p)
    return progress


def _center_of_mass(shape):
    """Manim's `get_center_of_mass` of `shape` when the animation starts: the mean of
    its family's control points, each member's own points under its world transform
    then (captured reads, AD7)."""
    total, count = [0.0, 0.0, 0.0], 0
    for m in shape.family_members_with_points():  # what it holds now: no glyph is declared for it
        pts = getattr(m, "_pts", None)
        if pts is None or pts.dtype == object or not len(pts):
            raise NotImplementedError(f"SpiralIn turns each shape about its centre of mass, the mean of its control "
                                      f"points, and Python does not hold the points of {m!r}: spiral in paths")
        s, k = pts.sum(axis=0), len(pts)
        w = [m.node.read_world(e, captured=True) for e in range(16)]  # column-major
        for d in range(3):
            total[d] = total[d] + w[d] * s[0] + w[4 + d] * s[1] + w[8 + d] * s[2] + k * w[12 + d]
        count += k
    return np.array([t / count for t in total], dtype=object)


# -- shown by count -------------------------------------------------------------------------


def _trunc(x):
    """Python's `int()` of a number: toward zero."""
    return X.where(x < 0, X.ceil(x), X.floor(x))


class ShowIncreasingSubsets(_Prepared):
    """Shows the subject's submobjects by count: at each frame the first
    `int(int_func(rate(a) · n))` of the `n` submobjects at opacity 1 and the rest at
    opacity 0, as `set_opacity` does (fill and stroke, over each one's family). As in Manim
    it sets the opacity outright: a submobject shown is opaque, whatever its own opacity
    was, and so it stays after the animation. A plain shape without a fill stays without
    one, where Manim fills it in.

    The opacity is the paint of the nodes that draw each submobject's family; presence
    is untouched (the subject is on screen throughout, as in Manim). A typeset subject
    (a `Text`, an equation), whose submobjects in Manim are its letters or glyphs, is
    refused until those are members here."""

    _NO_LAG = ("it shows the members one after another already, by count, so a lag changes nothing; `run_time` sets how "
               "fast they come, `rate_func` how evenly")

    def __init__(self, group, suspend_mobject_updating: bool = False, int_func=np.floor,
                 reverse_rate_function: bool = False, *, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 name: str | None = None, introducer: bool = False, remover: bool = False, key: str | None = None):
        super().__init__(group, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self.int_func = int_func

    def _submobjects(self) -> list:
        return list(self.mobjects[0].submobjects)

    def _count(self, p, n: int):
        """How many of the `n` submobjects Manim's `update_submobject_list` is given
        (`all_submobs[:index]`, Python's slice: a negative index counts from the end)."""
        r = self.rate_func(p)
        value = 1 - r if self.reverse_rate_function else r
        index = _trunc(self.int_func(value * n))
        return X.where(index >= 0, index, n + index)

    def _opacity(self, p, i: int, n: int):
        return X.where(i < self._count(p, n), 1.0, 0.0)

    def _set_up(self) -> list:
        """The submobjects, counted here; the nodes that draw each one's paint are asked
        when the clips are written (`changes`), as `_paint_nodes` is meant to be asked:
        an equation among them that a later item declares at its own `_prepare` is then
        drawn by its glyph nodes in every export, not by its own node in the first."""
        refuse_typeset_items(self.mobjects[0], type(self).__name__)
        subs = self._submobjects()
        n = len(subs)
        return [(lambda anim, p, i=i: anim._opacity(p, i, n), s) for i, s in enumerate(subs)]

    def changes(self) -> list[Change]:
        from palladion.mobject.animate import fills

        shown: dict[tuple, tuple] = {}  # what draws two of the submobjects (an arrow and its tip) shows with either
        for f, s in self._ready():
            for m in s.family_members_with_points():
                for node in m._paint_nodes():
                    for prop in ("fill_opacity", "stroke_opacity"):
                        if prop != "fill_opacity" or fills(m, self._made_seq):
                            shown.setdefault((id(node), prop), (node, prop, []))[2].append(f)

        def value(p, cur, fs):
            opacity = fs[0](self, p)
            for f in fs[1:]:
                opacity = X.maximum(opacity, f(self, p))
            return _shown(opacity, cur)

        return [replace(Change(node, prop, _shown), value=lambda p, cur, fs=fs: value(p, cur, fs))
                for node, prop, fs in shown.values()]

    def _check(self, compiler) -> None:
        from palladion.mobject.animate import fills, refuse_filled_since

        super()._check(compiler)
        refuse_filled_since(compiler, self, [m for _, s in self._ready() for m in s.family_members_with_points()
                                             if not fills(m, self._made_seq)], type(self).__name__)


def _shown(opacity, cur):
    return (opacity,)


class ShowSubmobjectsOneByOne(ShowIncreasingSubsets):
    """Shows the subject's submobjects one at a time (`for mobject in group`): at each
    frame the last of the first `int(ceil(rate(a) · n))` at opacity 1, the others at 0.

    Manim sets only the first `count` each frame and leaves those past it as the last
    frame left them. While the count never decreases that is 0, which is what is written
    here. Where it decreases (a rate function that turns back, such as
    `there_and_back`, or `reverse_rate_function=True` with any), Manim's result depends
    on which counts its frames happened to reach: a submobject it showed and then
    counted back past stays opaque there, where here it is 0 (a named difference)."""

    def __init__(self, group, int_func=np.ceil, *, suspend_mobject_updating: bool = False,
                 reverse_rate_function: bool = False, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 name: str | None = None, introducer: bool = False, remover: bool = False, key: str | None = None):
        from palladion.mobject import Group
        from palladion.mobject.handle import Mobject

        if not isinstance(group, Mobject):  # Manim's `Group(*group)` of any iterable of mobjects
            group = list(group)
            _handles_only(group, type(self).__name__)
            group = Group(*group)
        super().__init__(group, suspend_mobject_updating=suspend_mobject_updating, int_func=int_func,
                         reverse_rate_function=reverse_rate_function, run_time=run_time, rate_func=rate_func,
                         lag_ratio=lag_ratio, name=name, introducer=introducer, remover=remover, key=key)

    def _submobjects(self) -> list:
        return list(self.mobjects[0])  # Manim's `Group(*group)`: the group as it iterates

    def _opacity(self, p, i: int, n: int):
        shown = X.minimum(X.maximum(self._count(p, n), 0.0), float(n))
        return X.where(X.eq(shown - 1, i), 1.0, 0.0)


__all__ = ["ShowPartial", "Create", "Uncreate", "DrawBorderThenFill", "Write", "Unwrite", "SpiralIn",
           "ShowIncreasingSubsets", "ShowSubmobjectsOneByOne"]
