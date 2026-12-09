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
its idioms): computed from the points Python holds for
a shape when the hand-over runs, so a member moved, turned or warped by a clip before
the transform keys as it was authored, where Manim keys the points as they then are. A
member whose points Python does not hold (a glyph of an equation, an expression path)
has no key here: the producer's shape signature it would be keyed by is not reported
yet (`palladion.tex.structure`, `Item.shape`), so it is refused, naming that.

Named differences: Manim takes the keys in the iteration order of a set of hashes, which
changes with `PYTHONHASHSEED`; here they are taken in the order their first member
appears in the source (then the target), which changes only the paint order among the
morphs and, under a `lag_ratio`, their lag. A `key_map` entry whose source key the two
sides share draws as a fade-transform of pieces: Manim's `Transform` of that key is
overridden by the later `FadeTransformPieces` of the same members each frame. Refused: a
`path_arc` where members fade out (Manim's `FadeOut` carries them along the arc).
"""

from __future__ import annotations

import numpy as np

from palladion.animation._base import ManimAnimation
from palladion.compat import idioms
from palladion.animation.fading import FadeIn, FadeOut
from palladion.rate import linear, smooth
from palladion.theme.constants import ORIGIN, OUT
from palladion.timeline.animation import _handles_only

from .fade import FadeTransformPieces
from .family import align, group, tree
from .morphing import Morphing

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
    except (TypeError, ValueError, AttributeError):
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
    def _shape_map(self, mobject) -> dict:
        out: dict = {}
        for part in mobject.family_members_with_points():  # Manim's get_mobject_parts
            k = shape_key(part)  # Manim's get_mobject_key
            if k is None:
                raise NotImplementedError(
                    f"{type(self).__name__}: {part!r} has no shape key here: its points are not numbers Python holds "
                    "(a glyph's outline is the producer's, whose shape signature is not reported yet; an expression "
                    "path's points vary). Pair it with ReplacementTransform, or use TransformMatchingTex for an "
                    "equation")
            out.setdefault(k, []).append(part)
        return out

    def _set_up(self):
        from palladion.mobject import VGroup

        source, target = self._shape_map(self.mobject), self._shape_map(self.target_mobject)
        km_source, km_target = [], []
        for k1, k2 in self.key_map.items():
            if k1 in source and k2 in target:
                km_source.append(source.pop(k1))
                km_target.append(target.pop(k2))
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
        # the morphs: each Transform's families aligned, its pairs lagged among themselves
        what = type(self).__name__
        ends, slots, moved = [], [], []
        for ks, kt in morphs:
            if not ks and not kt:
                continue
            src = group(*[group(*[tree(p) for p in source[k]]) for k in ks])
            tgt = group(*[group(*[tree(p) for p in target[k]]) for k in kt])
            if not src.kids or not tgt.kids:  # Manim: an empty group facing parts grows them from the origin
                raise NotImplementedError(f"{what}: transform_mismatches with nothing left on one side grows or "
                                          "shrinks the other side's members to the origin in Manim, which is not "
                                          "available: leave transform_mismatches off")
            pairs = align(src, tgt, what)
            ends += pairs
            slots += [(i, len(pairs)) for i in range(len(pairs))]
            moved += [p for k in ks for p in source[k]]
        inner = []
        m = self._morph
        m.key, m.site = self.key, self.site
        if ends:
            m._ends, m._slots, m._from = ends, slots, VGroup(*moved)
            m._prepare()
        if km_source:
            inner.append(FadeTransformPieces(VGroup(*[VGroup(*g) for g in km_source]),
                                             VGroup(*[VGroup(*g) for g in km_target]), **self._for(None)))
        for kind, out_parts, in_parts in fades:
            if kind == "pieces":
                if out_parts or in_parts:
                    inner.append(FadeTransformPieces(VGroup(*[VGroup(*g) for g in out_parts]),
                                                     VGroup(*[VGroup(*g) for g in in_parts]), **self._for(None)))
                continue
            if out_parts:
                if self._member.get("path_arc", 0):
                    raise NotImplementedError(
                        f"{what}: a path_arc carries the members that fade out along an arc toward what is left of "
                        "the target (Manim's FadeOut is a Transform), which the fade's straight move does not draw: "
                        "give no path_arc, or transform_mismatches=True")
                toward = VGroup(*in_parts) if in_parts else ORIGIN
                inner.append(FadeOut(VGroup(*out_parts), target_position=toward, **self._for(None)))
            if in_parts:
                inner.append(FadeIn(VGroup(*in_parts), **self._for(None)))
        for a in inner:
            a.site = self.site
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
        _, inner = self._parts()
        out = []
        for a in inner:
            if isinstance(a, FadeIn):
                out.append(a.mobject)
            elif isinstance(a, FadeTransformPieces):
                out.append(a.target_mobject)
        return out

    def places(self):
        # Manim's play brings every member's subject to the top, in the group's order
        stand, inner = self._parts()
        out = [(stand, "front")] if stand is not None else []
        for a in inner:
            out.append((a.mobject, "front"))
            if isinstance(a, FadeTransformPieces):
                out.append((a.target_mobject, "front"))
        return out

    def introduces_at_end(self):
        return [(self.target_mobject, None)]  # Manim's clean-up adds the target at the top

    def removes(self):
        stand, _ = self._parts()
        return [*([stand] if stand is not None else []), self.mobject]

    def _handles(self) -> list:
        return [self.mobject, self.target_mobject, *self._morph._handles()[2:]]

    # -- change (AD7, AD8) -----------------------------------------------------------
    def _write_clips(self, compiler, interval) -> None:
        morphed, _ = self._ready()
        if morphed:
            self._morph._write_clips(compiler, interval)

    def changes(self):
        morphed, inner = self._ready()
        out = list(self._morph.changes()) if morphed else []
        for a in inner:
            out.extend(a.changes())
        return out

    def _check(self, compiler) -> None:
        morphed, _ = self._ready()
        if morphed:
            self._morph._check_as(compiler, self)


# Manim's hooks a subclass overrides (`get_mobject_parts`, `get_mobject_key`) raise their
# idiom (compat/); a `key_map` here is written with `shape_key`.
idioms.install(TransformMatchingShapes, "class:TransformMatchingShapes")

__all__ = ["TransformMatchingShapes", "shape_key"]
