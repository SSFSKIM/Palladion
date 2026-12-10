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
refused unpaired. A glyph of a typeset object is keyed by the build's outline signature,
which the daemon's `measure` does not return yet (K3.g, K9): it is refused, naming that.
An equation or a text that a `key_map` entry names by its handle pairs whole, as one
piece (its glyphs neither declared nor keyed), so that pairing needs no signature.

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
from .family import align, declare, group, tree
from .morphing import Morphing, child_key

_MEMBER_KEYWORDS = ("run_time", "rate_func", "lag_ratio", "path_arc", "path_arc_axis", "reverse_rate_function")


def shape_key(mobject):
    """Manim's `TransformMatchingShapes.get_mobject_key` of `mobject` as it stands in
    Python (its base state): its own points after its family is centred (the middle of
    its anchors' box) and scaled to unit height about that centre (the height over every
    point), rounded to three decimals. The bytes of the rounded points (Manim hashes
    them). None where Python does not hold its points as numbers."""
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
    def _whole(self) -> dict:
        """The typeset objects (equations, texts) a `key_map` entry names by handle, by id:
        each pairs whole, as one piece, so its glyphs, which only a signature keys, are
        neither declared nor keyed for it."""
        from palladion.mobject.handle import Mobject

        return {id(h): h for h in (*self.key_map, *self.key_map.values())
                if isinstance(h, Mobject) and hasattr(h, "_resolve_for_view")}

    def _shape_map(self, mobject, whole: dict) -> dict:
        """Manim's `get_shape_map`: each member with points under its shape key, or, for a
        member whose points Python does not hold, under itself (`_Unkeyed`), which only a
        `key_map` entry naming it pairs; a typeset object in `whole` is one member, under
        itself. A glyph is refused here."""
        from palladion.core import Glyph

        inside = {id(m) for h in whole.values() for m in h.get_family()[1:]}
        out: dict = {}
        for part in mobject.get_family():  # Manim's get_mobject_parts
            if id(part) in inside or not (id(part) in whole or part._has_own_points()):
                continue
            if id(part) in whole:
                out.setdefault(_Unkeyed(part), []).append(part)
                continue
            if isinstance(part.node, Glyph):
                raise NotImplementedError(
                    f"{type(self).__name__}: {part!r} is a glyph of a typeset object, whose shape key is the build's "
                    "outline signature, which the daemon's `measure` does not return yet (K3.g, K9): pair the "
                    "equation's parts with TransformMatchingTex, or with ReplacementTransform")
            k = shape_key(part)  # Manim's get_mobject_key
            out.setdefault(_Unkeyed(part) if k is None else k, []).append(part)
        return out

    def _map_key(self, k, shapes: dict):
        """A `key_map` key as the shape maps hold it: a shape key, or a member named by its
        handle (its shape key, or itself where it has none)."""
        from palladion.mobject.handle import Mobject

        if not isinstance(k, Mobject):
            return k
        own = shape_key(k)
        return _Unkeyed(k) if own is None or _Unkeyed(k) in shapes else own

    def _set_up(self):
        what = type(self).__name__
        whole = self._whole()
        declare(self.mobject, self.target_mobject, whole=whole.values())  # an equation's glyphs are its parts
        source, target = self._shape_map(self.mobject, whole), self._shape_map(self.target_mobject, whole)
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

__all__ = ["TransformMatchingShapes", "shape_key"]
