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

**A glyph** of a typeset object (an equation's, a text's) has no points in Python: it is
keyed by its outline signature (`Signature`), which the daemon's `measure` reports as
`Item.shape` (a hash of the outline as the build writes it, a glyph's in its own em, a
rule's and a glyph assembly's at their size in em of the request). It is one key
exactly where Manim's is for: one letter at two sizes or in two places (Manim scales to
unit height and centres; the signature is free of both), two letters (two outlines),
a letter in a script position (the face's script-style alternate, another outline, as
Manim's script font gives another shape), and rules of one shape and size. A provider
that reports no signature (the library's tool, `TypesetToolProvider`; a stand-in)
leaves a glyph with no key: refused, naming `palladion.run` (the daemon's provider) and
`ReplacementTransform`. Refused because the two keys differ there: rules of one shape at
two sizes in the request (a fraction bar in a script and one outside, proportional),
which Manim's key makes one and the signature keeps apart, where such rules stand on
both sides (`_refuse_split_rules`; a rule's ink box is its outline, so the test is exact
for a rectangle and errs toward refusing for a stroke or a frame). Named differences,
which Python cannot see without the outlines: two glyphs of distinct outlines that are
one shape up to a shift or an even scale in their em (Manim's key one, the signature
two; identical outlines under two glyph ids share a signature, as they do Manim's key);
a stretched delimiter, radical or arrow drawn as one glyph assembly, keyed by its whole
outline at its size, where Manim's font draws it from pieces or a size variant, each
keyed on its own; Manim's own rounding, under which two copies of one glyph can key
apart when a normalized coordinate sits on a three-decimal boundary (the signature keys
them one); and a glyph and a path of the scene's own never share a key. The glyphs are
the typesetter's (V6's decomposition), so the pairs are Manim's rule over these outlines.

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
    as the measure provider reported it (`Signature`), None where it reported none."""
    if _is_glyph(mobject):
        shape = getattr(_glyph_item(mobject), "shape", None)
        return None if shape is None else Signature(shape)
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


class Signature(bytes):
    """A glyph's shape key: its outline signature (the daemon's `measure`, `Item.shape`:
    a hash of the outline in the glyph's own em, or a rule's in em of the request), one
    key with Manim's for the cases the module's docstring names. Never equal to a path's
    key (the bytes of rounded points)."""

    def __eq__(self, other) -> bool:
        return isinstance(other, Signature) and bytes.__eq__(self, other)

    def __ne__(self, other) -> bool:
        return not self == other

    def __hash__(self) -> int:
        return hash((Signature, bytes(self)))

    def __repr__(self) -> str:
        return f"Signature({bytes(self).hex()[:12]}...)"


def _is_glyph(mobject) -> bool:
    from palladion.core import Glyph

    return isinstance(getattr(mobject, "node", None), Glyph)


def _glyph_item(mobject):
    """The typeset item a glyph handle draws, None for any other handle."""
    return getattr(mobject, "item", None) if _is_glyph(mobject) else None


def _rule_width(item) -> float:
    """Manim's key of a rule drawn as a rectangle (a fraction bar, a radical's vinculum)
    is its corners centred and at unit height: half its width over its height, rounded to
    three decimals, decides it (its ink box is its outline)."""
    x0, y0, x1, y1 = item.ink
    return round((x1 - x0) / (2 * (y1 - y0)), 3) if y1 > y0 else float("inf")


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
        from palladion.mobject.typeset import current_measure_provider

        out: dict = {}
        for part in mobject.family_members_with_points():  # Manim's get_mobject_parts
            k = shape_key(part)  # Manim's get_mobject_key
            if k is None and _is_glyph(part):
                p = current_measure_provider()
                who = "no measure provider is set" if p is None else f"the measure provider {type(p).__name__}"
                raise NotImplementedError(
                    f"{type(self).__name__}: {part!r} has no shape key: its outline is the build's, keyed by the "
                    f"outline signature the daemon's measure reports, and {who} reported none for it. Build the "
                    "scene with palladion.run(scene), whose provider is the daemon's measure, or morph it with "
                    "ReplacementTransform")
            out.setdefault(_Unkeyed(part) if k is None else k, []).append(part)
        return out

    def _refuse_split_rules(self, source: dict, target: dict) -> None:
        """Refuses rules that Manim's key would put under one key and their signatures
        do not: rules of one shape at two sizes in the request (a fraction bar in a script
        and outside it), whose signatures differ (a rule's outline is at its size) while
        Manim's centred, unit-height key is one. Only where it changes the pairing: rules
        of one such shape on both sides, under two signatures or more."""
        classes: dict[float, list] = {}
        for side, shapes in ((0, source), (1, target)):
            for k, parts in shapes.items():
                for part in parts:
                    item = _glyph_item(part)
                    if isinstance(k, Signature) and getattr(item, "rule", False) and item.ink is not None:
                        classes.setdefault(_rule_width(item), []).append((side, k, part))
        for found in classes.values():
            if {side for side, _, _ in found} == {0, 1} and len({k for _, k, _ in found}) > 1:
                a, b = [next(p for _, k, p in found if k == key) for key in list(dict.fromkeys(k for _, k, _ in found))[:2]]
                raise NotImplementedError(
                    f"{type(self).__name__}: {a!r} and {b!r} are rules of one shape at two sizes: Manim's key "
                    "(centred, at unit height) is one for both, and the build's outline signatures, which keep a "
                    "rule's size, differ, so they would not be matched as Manim matches them. Morph the two "
                    "objects with ReplacementTransform, or set the rules at one size")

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
            k1, k2 = self._map_key(k1, source), self._map_key(k2, target)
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
                fade_in = FadeIn(_collection(*[p.copy() for p in tops]), **self._for(None))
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
