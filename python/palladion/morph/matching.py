"""`TransformMatchingShapes` (C3 AD8; V5 M3).

Ported from `manim/animation/transform_matching_parts.py` of Manim CE 0.20.1 (MIT;
licences and what changed in NOTICE.md beside this file).

Manim keys each member with points of both objects by its shape (`get_mobject_key`: the
points centred, scaled to unit height, rounded to three decimals, so a move and an even
scale keep it), groups the members of each key, and plays as one `AnimationGroup`:

- a `Transform` of the keys both sides have, each key's members on one side into its
  members on the other (Manim's family alignment, `family.py`, repeats the side with
  fewer);
- for each `key_map` entry whose keys both sides have, a `FadeTransformPieces` of the
  first key's members onto the second's;
- what is left fades: the source's out toward the centre of what is left of the target
  (`FadeOut(target_position=...)`; the origin where nothing is), the target's in where it
  stands; or with `transform_mismatches` a `Transform` of the one into the other, or
  with `fade_transform_mismatches` a `FadeTransformPieces`.

The keyword arguments go to those animations (`run_time`, `rate_func`, `lag_ratio`,
`path_arc`); the group itself runs linearly, with no lag. At the end the source is taken
off and the target is put on screen at the top (a target drawn inside an owner as
`FadeTransform`'s is, `fade.py`).

Here the morphs are one animation's morph nodes (`morphing.py`), drawing the matched
members in the place of the source's first, brought to the top as Manim's play does; the
fades are `FadeOut` and `FadeIn` of the members themselves (Manim fades a copy of the
target's, which draws the same); the pieces are `FadeTransformPieces`'s.

**Keys** (AD8) are Manim's, of the base state (`shape_key`, which a `key_map` is written
with; Manim's `get_mobject_key` and `get_mobject_parts`, hooks a subclass overrides, are
its idioms): computed from the points Python holds for a shape when the hand-over runs,
so a member moved, turned or warped by a clip before the transform keys as it was
authored, where Manim keys the points as they then are. A member whose points Python
does not hold as numbers (an expression path) has no key: it pairs only by `key_map`,
which names it by its handle (a handle there names a keyed member's key too), and is
refused unpaired.

**A glyph** of a typeset object (an equation's, a text's) has no points in Python. Its key
(`Signature`) is its outline signature, which the daemon's `measure` reports as
`Item.shape` (a hash of the outline as the build writes it: a glyph's in its own em, a
rule's and a glyph assembly's at their size in em of the request, all free of where
they stand), with the linear map its frame and its owners' draw it with, brought to unit
height and rounded to a thousandth (`_grid`), so a stretch, a turn or a flip of the glyph
or of its equation is another key and a move or an even scale is not (but at a tie of
the grid: the named differences below), as Manim's key
(centred, at unit height, its aspect kept) has it. A key is a value of one glyph:
members are grouped by it in a dict, and no two are compared otherwise. Over one face, the key is one where Manim's is: one
glyph of the face at two sizes or in two places is one key; two letters, two; a math
letter in a script position takes the face's script-style alternate, another outline,
as Manim's script font gives another shape; a rule is keyed by its outline whatever
spells it (`\\frac`, `\\dfrac`, `{a\\over b}`, a macro: one bar, one signature) and
wherever it stands.

A provider that reports no signature leaves a glyph with no key: refused, naming the
cause, with one remedy, `ReplacementTransform` (it reads no key, so it builds on the very
objects refused; a glyph keeps the structure its object was measured with). Both of the
library's providers report one, the daemon's measure and `TypesetToolProvider` (which asks
`pld-measure`), so neither reaches this refusal: only a provider set by hand does, a
`RecordedStructure` whose items carry no `shape` (the tests' stand-in) or one of the
author's own. A frame or owner transform that varies in time, on the plane, is
refused with its own message (a scale in depth is not read: the outline has none); one
that follows a runtime input names making it independent of the input, or a fade.
A `key_map` entry resolves each key on its own side, and one that names no key of its
side is refused by name (a named difference, below).
Refused because the keys may differ: rules of one box as drawn (up to its size) under
two keys, which is one rule at two sizes (one key in Manim's: a rule's signature keeps
its size), two shapes of one box (two keys in both), or one outline stretched past what
this key distinguishes (one signature, two rounded maps, which Manim's rounding of the
points may key as one), where the grouping changes
the play, any lag included (a key's members take one slot of it, so whether Manim keys
them as one shows in the lag wherever they stand; this over-refuses two adjacent rules
Manim keys as two) (`_refuse_split_rules`): the outlines would tell, and Python has
none, so the remedy is `ReplacementTransform`, which keeps the lag. The library knows
which rules are rectangles; a flag of it in `measure`'s reply (C1's) would let a
rectangle be keyed by its box alone, as Manim's key of a rectangle is, and lift this
refusal for bars.

Named differences of the glyph key, which Python cannot see without the outlines: the
font. Manim's MathTex sets text in a script position (`\\text{k}^{\\text{k}}`) in
another optical design of its font (another shape, another key), where this face's text
glyph is one outline at every size (one signature: the raised k goes into a k instead of
fading out; the golden's case, asserted as this side's). Generally, which glyphs are one
key follows the face, which is the typesetter's and not Manim's Computer Modern. Two
distinct outlines that are one shape up to a shift or an even scale in their em are two
keys here and one in Manim's (identical outlines under two glyph ids share a
signature). A stretched delimiter, radical or arrow drawn as one glyph assembly is
keyed by its whole outline at its size, where Manim's font draws it from pieces or a
size variant, each keyed on its own. Manim's own rounding can key two copies of one
glyph apart when a normalized coordinate sits on a three-decimal boundary (the
signature keys them one). The grid here is of the glyph's map, not of its outline's
points, and the map is brought to the height its em square's image spans, which stands
in for Manim's unit height of the glyph's own outline (Python does not hold the
outline): two maps a stretch apart split at its boundaries, which are not Manim's (C3's
ruling, 2026-12-10), so near a boundary two glyphs Manim keys as one are two here, or
the other way. A move or an even scale leaves a key unchanged, for a nonzero image
height, except where a rounded
entry lies on a tie of the grid after float arithmetic: there the cell can change, as
Manim's own rounding of points can. The refusal of rules of one box under two keys
reads the box from positioned bounds, whose noise (about 4e-6) against a cell of 1e-3
puts roughly one rule in a few hundred where a move can enable or disable that refusal;
where a tie disables it, the play goes on as two fades. A `key_map` entry that names no key of its side is
refused here, where Manim skips it silently (C3's ruling). The typesetter
places a glyph by a move and an even scale (no stretch): its map here is its frame's and
its owners'. A glyph and a path of the
scene's own never share a key. The glyphs are the typesetter's (V6's decomposition).

Named differences: Manim takes the keys in the iteration order of a set of hashes, which
changes with `PYTHONHASHSEED`; here they are taken in the order their first member
appears in the source (then the target), which changes only the paint order among the
morphs and, under a `lag_ratio`, their lag. A `key_map` entry whose source key the two
sides share draws as a fade-transform of pieces: Manim's `Transform` of that key is
overridden by the later `FadeTransformPieces` of the same members each frame. A
`Transform` with nothing on one side grows (or shrinks) the other's members from points
at the origin, Manim's null form (`family.py`). Refused: a `path_arc` where members fade
out (Manim's `FadeOut` is a `Transform`, which carries them along the arc toward what is
left of the target; the fade's move is the kernel view's translation, which runs
straight).
"""

from __future__ import annotations

from contextvars import ContextVar
from dataclasses import dataclass

import numpy as np

from palladion.animation._base import ManimAnimation, ScoreValue
from palladion.compat import idioms
from palladion.ir.diagnostics import DiagnosticError
from palladion.animation.fading import FadeIn, FadeOut
from palladion.rate import linear, smooth
from palladion.theme.constants import ORIGIN
from palladion.timeline.animation import _handles_only

from .fade import FadeTransformPieces, check_copied
from .family import align, group, tree
from .morphing import Morphing, child_key

_MEMBER_KEYWORDS = ("run_time", "rate_func", "lag_ratio", "path_arc", "path_arc_axis", "reverse_rate_function")


# The compile running now (`Scene._to_wire` sets a new token for each): a matching transform's shape
# maps are made once per compile and read by its hand-over and by the scene-list model alike.
COMPILE: ContextVar = ContextVar("palladion_matching_compile", default=None)


def shape_key(mobject):
    """Manim's `TransformMatchingShapes.get_mobject_key` of `mobject` as it stands in
    Python (its base state): its own points after its family is centred (the middle of
    its anchors' box) and scaled to unit height about that centre (the height over every
    point), rounded to three decimals. The bytes of the rounded points (Manim hashes
    them). None where Python does not hold its points as numbers. A glyph of a typeset
    object (its outline is the build's, never Python's) is keyed by its outline signature
    as the measure provider reported it and the rounded map its frame and its owners'
    draw it with (`Signature`), None where the provider reported none."""
    if _is_glyph(mobject):
        item = _glyph_item(mobject)
        if item is None or item.ink is None or item.shape is None:
            return None
        return Signature(item.shape, _grid(_plane_linear(mobject)))
    try:
        own = np.asarray(mobject.points, dtype=float).reshape(-1, 3)
        family = mobject.family_members_with_points()
        points = np.concatenate([np.asarray(m.points, dtype=float).reshape(-1, 3) for m in family])
        anchors = np.concatenate([np.asarray(m.get_anchors(), dtype=float).reshape(-1, 3) for m in family])
    except (TypeError, ValueError, AttributeError, DiagnosticError):  # points that are not numbers here
        return None
    c = (anchors.min(axis=0) + anchors.max(axis=0)) / 2
    shift = -c  # center(): every point of the family += -centre
    own, points, anchors = own + shift, points + shift, anchors + shift
    height = points[:, 1].max() - points[:, 1].min()
    if height != 0:  # set(height=1): scale(1 / height) about the centre of the anchors as they now are
        about = (anchors.min(axis=0) + anchors.max(axis=0)) / 2
        own = own - about
        own = (1 / height) * own
        own = own + about
    return (np.round(own, 3) + 0.0).tobytes()


@dataclass(frozen=True)
class Signature:
    """A glyph's shape key, a value: its outline signature (the daemon's `measure`,
    `Item.shape`: a hash of the outline in the glyph's own em, a rule's in em of the
    request, free of where it stands) and `grid`, the map its frame and its owners' draw
    it with, at unit scale and rounded (`_grid`). Never equal to a path's key (bytes)."""

    shape: bytes
    grid: tuple


def _grid(L: np.ndarray) -> tuple:
    """`L` (the 3 x 2 map of a glyph's plane into the scene) divided by the height its
    image of the unit em square spans, `|L[1,0]| + |L[1,1]|` (Manim's `set(height=1)`, which
    a positive even scale leaves unchanged; a map of no height is kept as it is, as
    `set(height=1)` leaves a flat shape), each entry rounded to a thousandth with numpy's
    round, half to even (Manim's grid), a negative zero taken as zero. A move or an even
    scale leaves it unchanged, for a nonzero image height, except where an entry lies on a
    tie of the grid after float
    arithmetic, where the cell can change, as Manim's own rounding of points can."""
    height = abs(float(L[1, 0])) + abs(float(L[1, 1]))
    unit = L / height if height > 0 else L
    return tuple(float(v) + 0.0 for v in np.round(unit, 3).ravel())


def _plane_linear(glyph) -> np.ndarray:
    """The map (3 x 2) of the glyph's plane into the scene: the linear part of its frame
    and its owners', read only where it acts on the plane, the glyph's points having no
    depth (a scale in depth that varies in time is not read). A part of it that varies in
    time is refused: Manim keys the points as they stand."""
    from palladion.mobject.frame import quaternion_matrix
    from palladion.mobject.membership import scene_linear

    node = glyph.node

    def read(what, f):
        try:
            return f()
        except (TypeError, ValueError, DiagnosticError) as e:
            remedy = ("give it a number before the play, or morph the two objects with ReplacementTransform"
                      if getattr(e, "code", None) != "RUNTIME_INPUT_READ" else  # no morph bakes one either
                      "make it independent of the runtime input (a number, as a morph's bake needs it too), or "
                      "fade the two objects (FadeOut of one, FadeIn of the other)")
            raise NotImplementedError(
                f"TransformMatchingShapes: the key of {glyph!r} is Manim's key of its outline as it is drawn, and "
                f"{what} is not a number Python holds ({e}): {remedy}") from e

    R = read("its node's rotation", lambda: quaternion_matrix(node.base("rotation")))
    a = read("its node's angle", lambda: float(node.base("angle")))
    sx, sy = read("its node's scale", lambda: [float(k) for k in list(node.base("scale"))[:2]])
    c, s = np.cos(a), np.sin(a)
    M = (np.asarray(R, dtype=float) @ np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]]))[:, :2] * [sx, sy]
    A = read("the transform of an owner that draws it", lambda: scene_linear(glyph))
    return M if A is None else np.asarray(A, dtype=float) @ M


def _cell(glyph) -> tuple:
    """A rule's box as drawn, on the key's grid (`_grid` of its edges): two rules of one
    box up to its size share a cell. Used only to refuse rules of one cell under two
    keys (`_refuse_split_rules`), never to key: a rule is keyed as any glyph is. The box
    is read from positioned bounds, so near a cell's boundary a move can enable or
    disable the refusal (the module's named difference)."""
    x0, y0, x1, y1 = glyph.item.ink
    return _grid(_plane_linear(glyph) @ np.diag([x1 - x0, y1 - y0]))


def _is_glyph(mobject) -> bool:
    from palladion.core import Glyph

    return isinstance(getattr(mobject, "node", None), Glyph)


def _glyph_item(mobject):
    """The typeset item a glyph handle draws, None for any other handle."""
    return getattr(mobject, "item", None) if _is_glyph(mobject) else None


class _Matched(Morphing):
    """The morphs of a `TransformMatchingShapes`: pairs aligned key by key, each
    `Transform` of Manim's group lagging its own members."""

    _player = None  # the TransformMatchingShapes that plays this and writes its clips

    def _families(self):
        return self._ends

    def _owner(self):
        return self._player if self._player is not None else self

    def _replaced(self):
        return self._from

    def _progress(self, p, index: int, count: int):
        i, n = self._slots[index]
        return self.alpha(p, i, n)


class TransformMatchingShapes(ManimAnimation):
    """Transforms the members of `mobject` into the members of `target_mobject` that have
    the same shape, and fades the rest (the module's docstring)."""

    # The inner morphs and copies declare their presence at hand-over.
    # An item-time re-key would leave that declaration on the old parts.
    _requires_authored_family = True

    key_map = ScoreValue()
    _member = ScoreValue()

    def __init__(self, mobject, target_mobject, transform_mismatches: bool = False,
                 fade_transform_mismatches: bool = False, key_map: dict | None = None, **kwargs):
        what = type(self).__name__
        _handles_only((target_mobject,), what)
        key = kwargs.pop("key", None)
        for k in ("remover", "introducer"):
            if kwargs.pop(k, False):
                raise TypeError(f"{what}: {k} is the group's clean-up here, as in Manim (it removes the source and "
                                "adds the target)")
        unknown = set(kwargs) - set(_MEMBER_KEYWORDS) - {"name", "suspend_mobject_updating", "path_func",
                                                         "path_arc_centers"}
        if unknown:
            raise TypeError(f"{what}: unexpected keyword argument(s) {sorted(unknown)}")
        member = {k: v for k, v in kwargs.items() if k in _MEMBER_KEYWORDS}
        run_time = member.get("run_time", 1.0)
        super().__init__(mobject, run_time=run_time, rate_func=linear, lag_ratio=0.0, key=key,
                         name=kwargs.get("name"), suspend_mobject_updating=kwargs.get("suspend_mobject_updating"))
        self.target_mobject = target_mobject
        self.transform_mismatches, self.fade_transform_mismatches = transform_mismatches, fade_transform_mismatches
        self.key_map = dict(key_map or {})
        self._member = member
        self._morph = _Matched(mobject, target_mobject, path_func=kwargs.get("path_func"),
                               path_arc_centers=kwargs.get("path_arc_centers"), **self._for(Morphing))

    def _for(self, cls) -> dict:
        out = {k: v for k, v in self._member.items() if k in ("run_time", "rate_func", "lag_ratio",
                                                                "reverse_rate_function")}
        out.setdefault("rate_func", smooth)
        if cls is Morphing:
            out.update({k: v for k, v in self._member.items() if k in ("path_arc", "path_arc_axis")})
        return out

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new._morph = self._morph._copy_tree({})
        return new

    # -- the hand-over ---------------------------------------------------------------
    def _shape_map(self, mobject) -> dict:
        """Manim's `get_shape_map`: each member with points under its shape key, or, for a
        member whose points Python does not hold, under itself (`_Unkeyed`), which only a
        `key_map` entry naming it pairs. A glyph whose provider reported no signature (one
        set by hand: the library's providers report one) is refused here. Made once per compile
        (`COMPILE`), which the scene-list model reads too (`scenelist._sdk_matching_keys`)."""
        token = COMPILE.get()
        held = self.__dict__.get("_shape_maps")
        if held is None or held[0] is not token or token is None:
            held = self.__dict__["_shape_maps"] = (token, {})
        made = held[1]
        got = made.get(id(mobject))
        if got is not None and got[0] is mobject:  # an id is reused once its object is gone: held with it
            return dict(got[1])  # a copy: `_set_up` pops a `key_map` pair's members from its maps
        out: dict = {}
        for part in mobject.family_members_with_points():  # Manim's get_mobject_parts
            k = shape_key(part)  # Manim's get_mobject_key
            if k is None and _is_glyph(part) and getattr(_glyph_item(part), "ink", None) is not None:
                raise NotImplementedError(
                    f"{type(self).__name__}: {part!r} has no shape key: its outline is the build's, keyed by the "
                    "outline signature the measure reports, and the provider its object was measured with "
                    "reported none (one set by hand, such as a RecordedStructure whose items carry no shape: the "
                    "daemon's measure and TypesetToolProvider report one), which the glyph keeps. Morph the two "
                    "objects with ReplacementTransform")
            out.setdefault(_Unkeyed(part) if k is None else k, []).append(part)
        made[id(mobject)] = (mobject, out)
        return dict(out)

    def _refuse_split_rules(self, source: dict, target: dict) -> None:
        """Refuses rules that Manim's key may put under one key where their signatures do
        not: rules of one box as drawn (one cell, `_cell`) under two keys, which is one
        rule at two sizes (a rule's signature keeps its size; Manim's key is one), two
        shapes of one box (two keys in both), or one outline stretched past what this key
        distinguishes (one signature; Manim's rounding of the points may key them one);
        the outlines, which Python does not hold, would tell. Only where the grouping changes the play: such rules on both
        sides; or on one side under `transform_mismatches`, `fade_transform_mismatches` or
        a `key_map` naming one of their keys (each groups a key's members), or under a lag
        (a key's members take one slot of it; wherever they stand)."""
        cells: dict = {}
        for side, shapes in enumerate((source, target)):
            for k, parts in shapes.items():
                if isinstance(k, Signature):
                    for part in parts:
                        if _glyph_item(part).rule:
                            cells.setdefault(_cell(part), {}).setdefault(k, set()).add(side)
        named = {self._map_key(k, shapes) for pair in self.key_map.items() for k, shapes in zip(pair, (source, target))}
        lag = self._member.get("lag_ratio", 0)
        lagged = not (isinstance(lag, (int, float)) and lag == 0)
        for by_key in cells.values():
            if len(by_key) < 2:
                continue
            sides = set().union(*by_key.values())
            if len(sides) == 2 or self.transform_mismatches or self.fade_transform_mismatches or lagged \
                    or named & set(by_key):
                k1 = next(iter(by_key))
                two = any(k.shape != k1.shape for k in by_key)
                k2 = next(k for k in by_key if k != k1 and (k.shape != k1.shape or not two))
                part, part2 = (next(p for p in source.get(k, target.get(k, ())) if _glyph_item(p).rule)
                               for k in (k1, k2))
                why = ("are rules of one box as drawn (up to its size) under two outline signatures: Manim's key, "
                       "of the outline centred and at unit height, is one for both if one is the other at another "
                       "size and two otherwise, which the outlines (the build's, not Python's) would tell"
                       if two else
                       "are one outline stretched past what this key distinguishes: this key rounds each one's "
                       "drawn map apart, where Manim's, of the outline's points centred and at unit height, may "
                       "round them to one, which the outlines (the build's, not Python's) would tell")
                raise NotImplementedError(f"{type(self).__name__}: {part!r} and {part2!r} {why}, and the grouping "
                                          "changes the play here. Morph the two objects with ReplacementTransform")

    def _map_key(self, k, shapes: dict):
        """A `key_map` key as the shape maps hold it: a shape key, or a member named by its
        handle (its shape key, or itself where it has none)."""
        from palladion.mobject.handle import Mobject

        if not isinstance(k, Mobject):
            return k
        own = shape_key(k)
        return _Unkeyed(k) if own is None or _Unkeyed(k) in shapes else own

    def _members_needed(self) -> list:
        """Both objects, drawn by their members: an equation's glyphs are its parts, as
        Manim's glyph paths are."""
        return [self.mobject, self.target_mobject]

    def _set_up(self):
        what = type(self).__name__
        source, target = self._shape_map(self.mobject), self._shape_map(self.target_mobject)
        self._refuse_split_rules(source, target)
        km_source, km_target = [], []
        for k1, k2 in self.key_map.items():  # an explicit pairing first: it may name a member with no key
            r1, r2 = self._map_key(k1, source), self._map_key(k2, target)  # each on its own side
            for r, shapes, side in ((r1, source, "source"), (r2, target, "target")):
                if r not in shapes:
                    raise NotImplementedError(
                        f"{what}: key_map pairs {k1!r} with {k2!r}, and the {side} has no member of that key (Manim "
                        "skips such an entry). Name a member, or a shape key, of the source on the left and of the "
                        "target on the right, or drop the entry")
            km_source.append(source.pop(r1))
            km_target.append(target.pop(r2))
        for shapes in (source, target):
            lone = next((k.handle for k in shapes if isinstance(k, _Unkeyed)), None)
            if lone is not None:
                raise NotImplementedError(
                    f"{what}: {lone!r} has no shape key: its points are not numbers Python holds ({_unread(lone)}). "
                    "Pair it in key_map by its handle (key_map={source_part: target_part}), or morph it with "
                    "ReplacementTransform")
        common = [k for k in source if k in target]
        left_s = [k for k in source if k not in target]
        left_t = [k for k in target if k not in source]
        morphs = [(common, common)]
        fades = []
        if self.transform_mismatches:
            morphs.append((left_s, left_t))
        elif self.fade_transform_mismatches:
            fades.append(("pieces", [source[k] for k in left_s], [target[k] for k in left_t]))
        else:
            fades.append(("fade", [p for k in left_s for p in source[k]], [p for k in left_t for p in target[k]]))
        # the morphs: each Transform's families aligned (an empty side grows Manim's points
        # at the origin), its pairs lagged among themselves
        ends, slots, moved = [], [], []
        for ks, kt in morphs:
            if not ks and not kt:
                continue
            src = group(*[group(*[tree(p) for p in source[k]]) for k in ks])
            tgt = group(*[group(*[tree(p) for p in target[k]]) for k in kt])
            pairs = align(src, tgt, what)
            ends += pairs
            slots += [(i, len(pairs)) for i in range(len(pairs))]
            moved += [p for k in ks for p in source[k]]
        # the matched parts, each drawn through the morph towards its partner where the
        # key pairs them in order (`drawn_elsewhere`)
        self._drawn = [(p, target[k][i] if len(target[k]) == len(source[k]) else None)
                       for k in common for i, p in enumerate(source[k])]
        self._drawn += [(p, None) for k in left_s for p in source[k]] if self.transform_mismatches else []
        inner = []
        m = self._morph
        m.key, m.site = self.key, self.site
        if ends:
            m._ends, m._slots, m._from, m._player = ends, slots, _collection(*moved), self
            m._prepare()
        pieces = bool(km_source) or any(kind == "pieces" and (o or i) for kind, o, i in fades)
        if pieces and m._arc:
            raise NotImplementedError(
                f"{what}: a path_arc carries the members a key_map pairs, or the mismatches with "
                "fade_transform_mismatches, along arcs (Manim's FadeTransformPieces is a Transform of each piece onto "
                "its partner's box), which no transform of a node holds: give no path_arc, or for the mismatches "
                "transform_mismatches=True (which morphs them along the arc)")
        if km_source:
            inner.append(FadeTransformPieces(_collection(*[_collection(*g) for g in km_source]),
                                             _collection(*[_collection(*g) for g in km_target]), **self._for(None)))
        for kind, out_parts, in_parts in fades:
            if kind == "pieces":
                if out_parts or in_parts:
                    inner.append(FadeTransformPieces(_collection(*[_collection(*g) for g in out_parts]),
                                                     _collection(*[_collection(*g) for g in in_parts]),
                                                     **self._for(None)))
                continue
            if out_parts:
                if m._arc:
                    raise NotImplementedError(
                        f"{what}: a path_arc carries the members that fade out along an arc toward what is left of "
                        "the target (Manim's FadeOut is a Transform: a move along an arc), and the fade's move is the "
                        "kernel view's translation, which runs straight: give no path_arc, or transform_mismatches="
                        "True (which morphs them along the arc)")
                toward = _collection(*in_parts) if in_parts else ORIGIN
                inner.append(FadeOut(_collection(*out_parts), target_position=toward, **self._for(None)))
            if in_parts:  # Manim fades in a copy (`fade_target.copy()`); the clean-up adds the target
                tops = _outermost(in_parts)  # a part's family is copied with it, once
                # one copy of the group (Manim's `fade_target.copy()`): glyphs of one typeset copy it once
                fade_in = FadeIn(_collection(*tops).copy(), **self._for(None))
                fade_in._target_copy, fade_in._originals = True, tops
                inner.append(fade_in)
        for j, a in enumerate(inner):
            a.site = self.site
            a.key = child_key(self.key, f"part.{j}")
            if getattr(a, "_target_copy", False):
                for i, m in enumerate(a.mobject.family_members_with_points()):
                    m.node.key = child_key(a.key, f"target.{i}")
            a._prepare()
        return (bool(ends), inner)

    # -- presence (AD5) --------------------------------------------------------------
    def _parts(self):
        morphed, inner = self._ready()
        return (self._morph._stand() if morphed else None), inner

    def replaces(self):
        stand, _ = self._parts()
        return [(stand, self._morph._from)] if stand is not None else []

    def introduces(self):
        stand, inner = self._parts()
        out = list(self._morph._point_group()) if stand is not None else []
        for a in inner:
            out.extend(a.introduces())
        return out

    def places(self):
        # Manim's play brings every member's subject to the top, in the group's order
        stand, inner = self._parts()
        out = [(stand, "front")] if stand is not None else []
        for a in inner:
            out.extend(a.places() if isinstance(a, FadeTransformPieces) else [(a.mobject, "front")])
        return out

    def introduces_at_end(self):
        return [(self.target_mobject, None)]  # Manim's clean-up adds the target at the top

    def places_at_end(self):
        # the clean-up's `scene.add(target)` re-adds a target already on screen at the top
        # (the kernel's `places_at_end`; one that lacks it leaves the target in its place)
        return [(self.target_mobject, "front")]

    def removes(self):
        stand, inner = self._parts()
        out = [stand, *self._morph._point_group()] if stand is not None else []
        for a in inner:
            if isinstance(a, FadeTransformPieces):  # its copy of the target's pieces
                out.extend(a._copies())
            elif getattr(a, "_target_copy", False):  # the copy of the target's unmatched parts
                out.append(a.mobject)
        return [*out, self.mobject]

    def _handles(self) -> list:
        return [self.mobject, self.target_mobject, *self._morph._handles()[2:]]

    def drawn_elsewhere(self) -> list:
        # `ReplacementTransform.drawn_elsewhere`: the matched parts, through the play
        self._ready()
        return [(p, q, "play") for p, q in self._drawn]

    # -- change (AD7, AD8) -----------------------------------------------------------
    def _write_clips(self, compiler, interval) -> None:
        morphed, _ = self._ready()
        if morphed:
            self._morph._write_clips_as(compiler, interval, self)

    def changes(self):
        morphed, inner = self._ready()
        out = list(self._morph.changes()) if morphed else []
        for a in inner:
            out.extend(a.changes())
        return out

    def _plan(self, compiler) -> None:
        self._morph._plan_as(compiler, self)

    def _check(self, compiler) -> None:
        morphed, inner = self._ready()
        if morphed:
            self._morph._check_as(compiler, self)
        for a in inner:  # the pieces' copies are of their targets as authored
            if isinstance(a, FadeTransformPieces):
                a._check_as(compiler, self)
            elif getattr(a, "_target_copy", False):  # so is the copy of what is left of the target
                check_copied(compiler, self, a._originals)

    def _check_placed(self, compiler) -> None:
        morphed, _ = self._ready()
        if morphed:
            self._morph._placed_as(compiler, self)


def _unread(h) -> str:
    """Why Python does not hold `h`'s points: the read's own refusal, else an expression
    path's, which vary."""
    try:
        np.asarray(h.points, dtype=float)
    except (TypeError, ValueError, AttributeError, DiagnosticError) as e:
        return str(e)
    return "an expression path's vary"


def _outermost(parts: list) -> list:
    """The parts no other of them holds (a tip is copied with its arrow)."""
    def family(h):
        out, stack = [], list(h.submobjects)
        while stack:
            x = stack.pop()
            out.append(x)
            stack.extend(x.submobjects)
        return out

    held = {id(x) for p in parts for x in family(p)}
    return [p for p in parts if id(p) not in held]


def _collection(*members):
    """Manim's `group_type()` of the members: a `VGroup` where each is a vectorized
    path, else a `Group`."""
    from palladion.mobject import Group, VGroup, VMobject

    return (VGroup if all(isinstance(m, VMobject) for m in members) else Group)(*members)


class _Unkeyed:
    """The key of a member with no shape key: the member itself (by identity)."""

    __slots__ = ("handle",)

    def __init__(self, handle):
        self.handle = handle

    def __eq__(self, other) -> bool:
        return isinstance(other, _Unkeyed) and other.handle is self.handle

    def __hash__(self) -> int:
        return id(self.handle)


# Manim's hooks a subclass overrides (`get_mobject_parts`, `get_mobject_key`) raise their
# idiom (compat/); a `key_map` here is written with `shape_key`.
idioms.install(TransformMatchingShapes, "class:TransformMatchingShapes")

__all__ = ["Signature", "TransformMatchingShapes", "shape_key"]
