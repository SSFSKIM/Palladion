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
off and the target is put on screen at the top.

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
they stand), with the linear map its frame and its owners' draw it with, up to a
positive even scale, so a stretch, a turn or a flip of the glyph or of its equation is
another key and a move or an even scale is not, as Manim's key (centred, at unit height,
its aspect kept) has it. Two maps are one within a tolerance (`_TOL`), not by rounding,
so no boundary splits one outline. Over one face, the key is one where Manim's is: one
glyph of the face at two sizes or in two places is one key; two letters, two; a math
letter in a script position takes the face's script-style alternate, another outline,
as Manim's script font gives another shape; a rule is keyed by its outline whatever
spells it (`\\frac`, `\\dfrac`, `{a\\over b}`, a macro: one bar, one signature) and
wherever it stands.

A provider that reports no signature (the library's tool, `TypesetToolProvider`; a
stand-in) leaves a glyph with no key: refused, naming the cause; a glyph keeps the
structure its object was measured with, so the remedy is the objects made again with no
provider set (`palladion.run` then measures them through the daemon) or
`ReplacementTransform`. A frame or owner transform that varies in time, on the plane, is
refused with its own message (a scale in depth is not read: the outline has none).
Refused because the keys may differ: rules of one box as drawn (up to its size) under
two signatures, which is one rule at two sizes (one key in Manim's: a rule's signature
keeps its size) or two shapes of one box (two keys in both), where the grouping changes
the play (`_refuse_split_rules`): the outlines would tell, and Python has none, so the
remedy is `ReplacementTransform`. The library knows which rules are rectangles; a flag
of it in `measure`'s reply (C1's) would let a rectangle be keyed by its box alone, as
Manim's key of a rectangle is, and lift this refusal for bars.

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
signature keys them one), and keys two maps apart that differ by more than its rounding
where the tolerance here may join them, or the other way, near `_TOL`. The typesetter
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

import numpy as np

from palladion.animation._base import ManimAnimation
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


def shape_key(mobject):
    """Manim's `TransformMatchingShapes.get_mobject_key` of `mobject` as it stands in
    Python (its base state): its own points after its family is centred (the middle of
    its anchors' box) and scaled to unit height about that centre (the height over every
    point), rounded to three decimals. The bytes of the rounded points (Manim hashes
    them). None where Python does not hold its points as numbers. A glyph of a typeset
    object (its outline is the build's, never Python's) is keyed by its outline signature
    as the measure provider reported it and how its frame and its owners' draw it
    (`Signature`), None where the provider reported none."""
    if _is_glyph(mobject):
        item = _glyph_item(mobject)
        if item is None or item.ink is None or item.shape is None:
            return None
        return Signature(item.shape, _rule_box(mobject))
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


# Two glyph keys of one outline are one where their maps differ by less than this in each
# entry (normalized): Manim's key rounds unit-height points to three decimals, so maps
# this close draw points it would mostly round alike; a tolerance, not a rounding, so one
# outline is never split by a rounding boundary (a fraction placed further along an
# equation reads its box a float's width apart).
_TOL = 5e-4


class Signature:
    """A glyph's shape key: its outline signature (the daemon's `measure`, `Item.shape`: a
    hash of the outline in the glyph's own em, a rule's in em of the request) and the
    linear map its frame and its owners' draw it with, up to a positive even scale
    (`plane`): a stretch, a turn or a flip is another key, a move or an even scale not, as
    Manim's key (centred, at unit height, its aspect kept) has it. One with another key of
    one signature whose map is within `_TOL`."""

    __slots__ = ("shape", "plane")

    def __init__(self, shape: bytes, plane):
        self.shape, self.plane = bytes(shape), np.asarray(plane, dtype=float)

    def __eq__(self, other) -> bool:
        return isinstance(other, Signature) and self.shape == other.shape and _close(self.plane, other.plane)

    def __ne__(self, other) -> bool:
        return not self == other

    def __hash__(self) -> int:
        return hash((Signature, self.shape))

    def __repr__(self) -> str:
        return f"Signature({self.shape.hex()[:12]}..., {np.round(self.plane, 4).tolist()})"


def _normal(m) -> np.ndarray:
    """`m` up to a positive scale: divided by its norm (a map that draws nothing stays)."""
    m = np.asarray(m, dtype=float)
    n = float(np.linalg.norm(m))
    return m / n if n > 0 else m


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


def _rule_box(glyph) -> np.ndarray:
    """The glyph's ink box (its outline's extent) as it is drawn, at unit height (Manim's
    `set(height=1)`; up to a positive scale where it has no height): Manim's key of a
    rectangle is this, and of any glyph it is a part, so a long bar keeps its length."""
    x0, y0, x1, y1 = glyph.item.ink
    edges = _plane_linear(glyph) @ np.diag([x1 - x0, y1 - y0])
    height = float(np.abs(edges[1]).sum())
    return edges / height if height > 0 else _normal(edges)


def _close(a, b) -> bool:
    """Within `_TOL`, and a share of the value for the precision of the measured bounds."""
    return bool(np.all(np.abs(a - b) <= _TOL + 1e-4 * np.maximum(np.abs(a), np.abs(b))))


def _joined(source: dict, target: dict):
    """The two maps with the glyphs whose keys the tolerance joins, over both and
    transitively (a chain of near keys is one set: each glyph's own key is compared,
    not a map's first), under one exact key per set (`_Exact`): a key is in both maps
    exactly where its set has members in both. And the function that gives a key (a
    `key_map`'s) its set's exact key."""
    raw = [(shape_key(p), p) for shapes in (source, target) for k, parts in shapes.items()
           if isinstance(k, Signature) for p in parts]
    first = list(range(len(raw)))

    def root(i: int) -> int:
        while first[i] != i:
            i = first[i]
        return i

    for i in range(len(raw)):
        for j in range(i):
            if raw[i][0] == raw[j][0] and root(i) != root(j):
                first[max(root(i), root(j))] = min(root(i), root(j))
    group = {id(p): _Exact(raw[root(i)][0]) for i, (_, p) in enumerate(raw)}

    def exact(k):
        i = next((i for i, (r, _) in enumerate(raw) if r == k), None) if isinstance(k, Signature) else None
        return k if i is None else _Exact(raw[root(i)][0])

    out = ({}, {})
    for m, shapes in zip(out, (source, target)):
        for k, parts in shapes.items():
            for p in parts:
                m.setdefault(group.get(id(p), k), []).append(p)
    return (*out, exact)


class _Exact:
    """A key compared by identity of its set's first key: no tolerance in a lookup."""

    __slots__ = ("key",)

    def __init__(self, key):
        self.key = key

    def __eq__(self, other) -> bool:
        return isinstance(other, _Exact) and other.key is self.key

    def __hash__(self) -> int:
        return id(self.key)


def _is_glyph(mobject) -> bool:
    from palladion.core import Glyph

    return isinstance(getattr(mobject, "node", None), Glyph)


def _glyph_item(mobject):
    """The typeset item a glyph handle draws, None for any other handle."""
    return getattr(mobject, "item", None) if _is_glyph(mobject) else None


class _Matched(Morphing):
    """The morphs of a `TransformMatchingShapes`: pairs aligned key by key, each
    `Transform` of Manim's group lagging its own members."""

    def _families(self):
        return self._ends

    def _replaced(self):
        return self._from

    def _progress(self, p, index: int, count: int):
        i, n = self._slots[index]
        return self.alpha(p, i, n)


class TransformMatchingShapes(ManimAnimation):
    """Transforms the members of `mobject` into the members of `target_mobject` that have
    the same shape, and fades the rest (the module's docstring)."""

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
                         name=kwargs.get("name"), suspend_mobject_updating=kwargs.get("suspend_mobject_updating", True))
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
        `key_map` entry naming it pairs. A glyph whose provider reported no signature is
        refused here."""
        out: dict = {}
        for part in mobject.family_members_with_points():  # Manim's get_mobject_parts
            k = shape_key(part)  # Manim's get_mobject_key
            if k is None and _is_glyph(part) and getattr(_glyph_item(part), "ink", None) is not None:
                raise NotImplementedError(
                    f"{type(self).__name__}: {part!r} has no shape key: its outline is the build's, keyed by the "
                    "outline signature the daemon's measure reports, and the provider its object was measured "
                    "with reported none (the library's tool and a stand-in report none; a glyph keeps the "
                    "structure its object was measured with). Make the two objects again with no measure "
                    "provider set, so that palladion.run(scene) measures them through the daemon, or morph them "
                    "with ReplacementTransform")
            out.setdefault(_Unkeyed(part) if k is None else k, []).append(part)
        return out

    def _refuse_split_rules(self, source: dict, target: dict) -> None:
        """Refuses rules that Manim's key may put under one key where their signatures do
        not: two of one box as drawn (up to a move and an even scale) under two signatures,
        which is one rule at two sizes (a rule's signature keeps its size; Manim's key is
        one) or two shapes of one box (two keys in both); the outlines, which Python does
        not hold, would tell. Only where the grouping changes the play: one on each side,
        or both on one side under `transform_mismatches`, `fade_transform_mismatches` or a
        `key_map` that names one (each groups a key's members); fading, a key's members
        fade alike."""
        rules = [(side, k, part) for side, shapes in ((0, source), (1, target)) for k, parts in shapes.items()
                 if isinstance(k, Signature) for part in parts if _glyph_item(part).rule]
        if not rules:
            return
        named = [self._map_key(k, shapes) for pair in self.key_map.items() for k, shapes in zip(pair, (source, target))]
        lag = self._member.get("lag_ratio", 0)  # a key's members take one slot of a lag
        grouped = self.transform_mismatches or self.fade_transform_mismatches or not (
            isinstance(lag, (int, float)) and lag == 0)
        boxes = [_rule_box(part) for _, _, part in rules]
        for i, (side, k, part) in enumerate(rules):
            for j in range(i):
                side2, k2, part2 = rules[j]
                if k2.shape == k.shape or not _close(boxes[i], boxes[j]):
                    continue
                if side != side2 or grouped or any(x == k or x == k2 for x in named):
                    raise NotImplementedError(
                        f"{type(self).__name__}: {part2!r} and {part!r} are rules of one box as drawn (up to its size) "
                        "under two outline signatures: Manim's key, of the outline centred and at unit height, is one "
                        "for both if one is the other at another size and two otherwise, which the outlines (the "
                        "build's, not Python's) would tell, and the grouping changes the play here. Morph the two "
                        "objects with ReplacementTransform")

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
        source, target, exact = _joined(source, target)
        km_source, km_target = [], []
        for k1, k2 in self.key_map.items():  # an explicit pairing first: it may name a member with no key
            k1, k2 = exact(self._map_key(k1, source)), exact(self._map_key(k2, target))
            if k1 in source and k2 in target:
                km_source.append(source.pop(k1))
                km_target.append(target.pop(k2))
        for shapes in (source, target):
            lone = next((k.handle for k in shapes if isinstance(k, _Unkeyed)), None)
            if lone is not None:
                raise NotImplementedError(
                    f"{what}: {lone!r} has no shape key: its points are not numbers Python holds (an expression "
                    "path's vary). Pair it in key_map by its handle (key_map={source_part: target_part}), or morph "
                    "it with ReplacementTransform")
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
        inner = []
        m = self._morph
        m.key, m.site = self.key, self.site
        if ends:
            m._ends, m._slots, m._from = ends, slots, _collection(*moved)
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
