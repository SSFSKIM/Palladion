"""`ReplacementTransform` (C3 AD8; V5 M3), on the morph form of `morphing.py`.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

Manim's `Transform.begin` aligns the source with a copy of the target (`align_data`),
`interpolate_submobject` moves the source's points along `path_func` and its style
toward the copy's, and `ReplacementTransform.clean_up_from_scene` puts the target in
the source's place. Here the source never changes: the animation owns the morph nodes
of `morphing.py`, one per pair of Manim's family alignment (`family.py`):

- **Presence and slot** (AD5). At the start the morph's drawn node replaces the source:
  the source goes off screen and the drawn node comes on in its paint slot (the
  kernel's `replaces`). At the end the target comes on in that slot, and the drawn node
  goes off. So the source's slot passes to the target through the drawn node, which
  paints in the source's `z_index` band (its authored value, copied at the hand-over).
  A chain inside one `Succession` (`a` into `b`, then `b` into `c`) is refused by the
  kernel, naming the `Sequential` that plays it as Manim's two plays do: Manim cleans
  a group's members up at its end, so `b` would come back after the second morph.
- **Change.** Each pair's `morph_progress` is Manim's alpha of that member (the rate
  function of progress, lagged over the aligned members by `lag_ratio`), so frame `k`
  of `n` draws Manim's `interpolate(k / n)`.
- **In a lagged group** (`AnimationGroup`, `LaggedStart`) it is a member like any
  other, begun with the group as Manim begins every member: its ends are sampled on the
  group's interval and its progress runs over its own window (`morphing.py`).
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.theme.constants import OUT

from palladion.mobject.handle import family_nodes

from . import standing
from .family import End, align, tree
from .morphing import Morphing, arc_about_out, child_key


class ReplacementTransform(Morphing):
    """Morphs `mobject` into `target_mobject` and leaves the target in its place.

    Differences from Manim: the target is read where it stands at the morph's end, where
    Manim copies it at the start; the two differ only if the target moves during the
    morph. Something that follows the source (`always_next_to(source)`) does not follow
    the morph, since the source stays still, off screen: follow `t.morph`, the handle
    that draws it (`morphing.py`). Opacity that changes during the morph (a fade of
    either end beside it) is not supported yet, nor two ends of different node opacity
    whose fill and stroke opacities keep no one ratio (`morphing.py`)."""

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0,
                 path_arc_axis=OUT, path_arc_centers=None, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 reverse_rate_function: bool = False, name: str | None = None, remover: bool = False,
                 suspend_mobject_updating: bool = True, introducer: bool = False, key: str | None = None):
        if remover:  # Manim removes the source, then cannot find it to replace (Scene.replace)
            raise ValueError(f"{type(self).__name__}: remover=True takes the source off before the target replaces "
                             "it, which Manim refuses (Could not find it in scene)")
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)


class Transform(Morphing):
    """Morphs `mobject` into `target_mobject`; `mobject` then stands for the result (C3
    AD15): Manim's in-place update of a display that persists.

    Manim changes the source in place. Here nothing changes in place (AD2): the morph's own
    nodes are the results, one per aligned pair (`morphing.py`). At the start the drawn
    node replaces what the source stands for there (the source, or an earlier
    `Transform`'s results), in its paint slot; at the end nothing arrives and nothing
    leaves: the results stay on screen in the source's place, holding the aligned terminal
    geometry and paint (the rate function's final value; a padding copy on the target's
    side ends transparent by paint, `_FadedCopy`). The target is never shown by it and never becomes the
    source's. A later `Transform` of the same source, ordered after this one by the tree
    (a later leaf of a `Sequential`, a later member of a `Succession`), morphs from the
    results, pair by pair in the aligned tree, as Manim's second play aligns what the first
    left (`standing.py`).

    This first cut builds that chain and a plain `FadeOut` of the source, and refuses
    every other route to the source after it, or beside it, by one text naming
    `ReplacementTransform` (`standing.py`); also a target that changes while the play runs,
    and a source drawn inside an owner with a node of its own or following something.
    `remover=True` is refused, naming what to write;
    `replace_mobject_with_target_in_scene=True` makes the `ReplacementTransform` it is.
    The script's own reads of the source (`a.get_center()`) are the source as authored
    (AD15)."""

    def __new__(cls, *args, replace_mobject_with_target_in_scene: bool = False, **kwargs):
        if replace_mobject_with_target_in_scene:  # Manim's ReplacementTransform, which it is
            return ReplacementTransform(*args, **kwargs)
        return super().__new__(cls)

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0, path_arc_axis=OUT,
                 path_arc_centers=None, replace_mobject_with_target_in_scene: bool = False, run_time=1.0,
                 rate_func=smooth, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool = True,
                 introducer: bool = False, key: str | None = None):
        what = type(self).__name__
        if remover:
            raise NotImplementedError(f"{what}(remover=True), whose results go off at its end and which its source "
                                      "still stands for, is not built yet: write it without remover, then FadeOut "
                                      "the target of a ReplacementTransform (ReplacementTransform(a, b), FadeOut(b))")
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)

    def _fresh(self) -> None:
        super()._fresh()
        self._earlier = None  # the Transform whose results the source stands for at the start (`standing`)
        self._aligned = None  # the source's tree as the alignment left it, the results' shape

    def _why(self) -> str:
        return (f"it draws the results of {type(self).__name__}, which stand in its source's place; a later item "
                "reaches them through the source, and paint written on a result waits for the engine to keep paint "
                "written after a morph. Write ReplacementTransform(a, b) and paint b, its target")

    # -- the hand-over ---------------------------------------------------------------
    def _members_needed(self) -> list:
        standing.listed(self, transform=True)
        return super()._members_needed()

    def _set_up(self):
        standing.refuse_inner(self)
        standing.refuse_followers(self)
        self._earlier = standing.stands_for(self, self.mobject)
        pairs = super()._set_up()
        if any(_top(n).parent is None for n in family_nodes([self.target_mobject], type(self).__name__)):
            self._hidden()  # where `_keep_target` may keep the target, made before the compile's snapshot
        standing.prepared(self)
        return pairs

    def _families(self):
        what = type(self).__name__
        prior = self.__dict__.get("_earlier")
        source = standing.results_tree(prior) if prior is not None else tree(self.mobject, what)
        pairs = align(source, tree(self.target_mobject, what), what)
        self._aligned = source
        # a padding copy on the target's side ends transparent by paint, as Manim's fade(1)
        # leaves it: the result holds paint opacity 0 at node opacity 1 (`_FadedCopy`)
        return [(s, End(_FadedCopy(t.handle, self)) if t.faded else t) for s, t in pairs]

    def _end_node(self, end: End):
        if isinstance(end.handle, _FadedCopy):
            node = end.handle.node
            if node.parent is None:
                self._hidden().node.add(node)
            return node
        return super()._end_node(end)

    def _replaced(self):
        prior = self.__dict__.get("_earlier")
        return self.mobject if prior is None else prior._stand()

    # -- presence (AD5): the results stay ---------------------------------------------
    def introduces_at_end(self):
        return []

    def removes(self):
        return self._point_group()

    def _plan(self, compiler) -> None:
        super()._plan(compiler)
        standing.routes(self, compiler)
        self._mark_read_only(standing.writers_of_results(self, compiler))

    def changes(self):
        self._sampled_paint = self._paint_read()
        return super().changes()

    def _paint_read(self) -> list:
        """What this morph's opacity factor reads of each earlier result it starts from:
        its paint alphas and whether its stroke has no width (`standing.Result.paint`)."""
        from .morphing import _alphas, _unstroked

        return [(_alphas(pr.source), _unstroked(pr.source)) for pr in self._ready()
                if isinstance(pr.source.handle, standing.Result)]

    def _check(self, compiler) -> None:
        standing.hold_still(self, compiler)  # first: a writer of the target beside the play, whatever it writes
        self._refuse_reshaped_padding()
        read = self.__dict__.get("_sampled_paint")
        if read is not None and read != self._paint_read():
            raise NotImplementedError(
                f"{type(self).__name__}{standing._at(self)}: an animation the timeline orders before the "
                f"{type(self).__name__} it follows changes that one's target's paint, and is written after this "
                "morph read it (a member of a Succession under a rate function is written last): change the "
                "target's paint with a plain animation of the Sequential, before the first Transform")
        super()._check(compiler)
        standing.reads(self, compiler)
        self._keep_target(compiler)

    def _refuse_reshaped_padding(self) -> None:
        """A faded copy carries its member's authored outline under the member's evaluated
        placement and paint (`_FadedCopy`): a clip that changes the member's geometry (a
        warp, a reveal's trim, a dash's offset) would not reach it, so it is refused."""
        for pr in self._ready():
            copy = pr.target.handle
            if not isinstance(copy, _FadedCopy):
                continue
            node = copy.handle.node
            reshaped = [c for c in node.clips() if c.kind == "warp" or c.prop in _GEOMETRY]
            if reshaped:
                raise NotImplementedError(
                    f"{type(self).__name__}{standing._at(self)}: its target has fewer members than its source, so "
                    f"{copy.handle!r} is repeated as a faded copy of its outline, and an animation changes its "
                    "geometry (a warp, a reveal, a dash), which the copy would not carry: give the target as many "
                    "members as the source")

    def _keep_target(self, compiler) -> None:
        """The bake reads the target at the morph's end, and this morph never shows it:
        where a top node of it is on no scene and no item of the timeline puts it on screen
        (it, a member under it, or an owner over it), that top node is kept in the morph's
        hidden group, so the package holds it, never drawn
        (as presence keeps a source drawn inside an owner never on screen). This happens
        inside the compile, which puts every parent back when the wire is written, and only
        where nothing else places it; where an item shows it (`FadeIn(b)`, a replacement
        into it) or `scene.add` holds it, presence puts it on the scene and this leaves it,
        so the target never has two parents and stays the author's."""
        from palladion.mobject.handle import Mobject
        from palladion.timeline.animation import Animation

        what = type(self).__name__
        nodes = family_nodes([self.target_mobject], what)
        tops = list({id(t): t for t in map(_top, nodes) if t.parent is None and t.type_name != "Scene"}.values())
        if not tops:
            return
        shown = set()  # the tops of what an item puts on screen: presence adds those to the scene
        for it in compiler.items:
            if it is self or not isinstance(it, Animation) or getattr(it, "animations", None):
                continue
            on = [*it.introduces(), *(h for h, _ in it.introduces_at_end()), *(h for h, _ in it.replaces())]
            on = [h for h in on if isinstance(h, Mobject)]
            shown.update(id(_top(n)) for n in family_nodes(on, type(it).__name__))
        hidden = self._hidden()
        for top in tops:
            if id(top) not in shown:
                hidden.node.add(top)


class _FadedCopy:
    """Manim's `copy().fade(1)` of a target's member, as a morph's end under `Transform`:
    a hidden node of the morph's own, its points the member's in the scene and its paint
    the member's, both read as the engine evaluates them, with fill and stroke opacity 0.
    The bake interpolates toward it, so the result ends transparent by paint, at node
    opacity 1, where `ReplacementTransform`'s faded end is the member's node at opacity 0
    (its results never persist)."""

    def __init__(self, handle, owner):
        self.handle, self.owner = handle, owner
        self._node = None

    @property
    def submobjects(self) -> list:
        return []

    def _has_own_points(self) -> bool:
        return True

    @property
    def node(self):
        if self._node is None:
            self._node = _faded_node(self.handle, self.owner)
        return self._node

    def __repr__(self) -> str:
        return f"a faded copy of {self.handle!r}"


def _faded_node(handle, owner):
    from palladion.core import ExprPath, Path

    n = handle.node
    what = f"{type(owner).__name__} at {owner.site[0]}:{owner.site[1]}"
    if isinstance(n, Path):
        local = n.points.reshape(-1, 2).tolist()
    elif isinstance(n, ExprPath):
        local = [n.points[i:i + 2] for i in range(0, len(n.points), 2)]
    else:
        raise NotImplementedError(
            f"{what}: its target has fewer members than its source, so {handle!r} is repeated as a faded copy, "
            f"which Manim leaves transparent by paint; {handle!r} is drawn by a {type(n).__name__} node, whose "
            "outline the SDK cannot copy: give the target as many members as the source")
    w = [n.read_world(e) for e in (0, 1, 4, 5, 12, 13)]
    points = [(w[0] * x + w[2] * y + w[4], w[1] * x + w[3] * y + w[5]) for x, y in local]
    copy = ExprPath(n.verbs, points, type_name="MorphFaded")
    for prop in ("fill_color", "stroke_color"):
        setattr(copy, prop, tuple(n.read(prop, c) for c in range(3)))
    copy.stroke_width = n.read("stroke_width")
    copy.fill_opacity, copy.stroke_opacity = 0.0, 0.0
    for attr in ("fill_rule", "join", "cap", "miter_limit"):
        setattr(copy, attr, getattr(n, attr))
    return copy


def _geometry_props() -> tuple:
    from palladion.core.nodes import _Path2D

    return tuple(getattr(_Path2D, name) for name in ("trim_start", "trim_end", "dash_offset"))


_GEOMETRY = _geometry_props()


def _top(node):
    while node.parent is not None:
        node = node.parent
    return node


__all__ = ["ReplacementTransform", "Transform", "arc_about_out", "child_key"]
