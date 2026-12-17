"""`ReplacementTransform` and `Transform` (C3 AD8, AD15), on the morph form of `morphing.py`.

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

from .family import End, align, tree
from .results import Result, at
from .morphing import Morphing, arc_about_out, child_key


class ReplacementTransform(Morphing):
    """Morphs `mobject` into `target_mobject` and leaves the target in its place.

    Differences from Manim: the target is read where it stands at the morph's end, where
    Manim copies it at the start; the two differ only if the target moves during the
    morph. Something that follows the source (`always_next_to(source)`) does not follow
    the morph, since the source stays still, off screen, until the `Transform` cut (AD15)
    makes the pair readable: an updater's read of the source that its write keeps, and
    any read after the play, are refused (`animation.updaters`). Opacity that changes during the morph (a fade of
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

    def drawn_elsewhere(self) -> list:
        """`(handle, partner, span)` for each handle this draws through another node, which an
        updater's read of the handle does not see (`animation.updaters`): `partner` the
        handle Manim's becomes (None where none is known), `span` "play" or
        "play_and_after". Here the source, turned into the target through the play, and
        wearing the target's place and style after it."""
        return [(self.mobject, self.target_mobject, "play_and_after")]


def _transform_options(mobject, target_mobject, path_func, path_arc, path_arc_axis, path_arc_centers, *,
                       introducer=False, _on_finish=None, use_override=True):
    from palladion.expr import call_site
    from palladion.ir.diagnostics import DiagnosticError

    def refuse(option, difference):
        raise DiagnosticError("MANIM_FORM_UNSUPPORTED", f"Transform: {option} is not supported in this build. "
                              f"Use Transform(a, b) instead; {difference}.", *call_site())

    if mobject is None or target_mobject is None:
        refuse("mobject=None" if mobject is None else "target_mobject=None",
               "supply two drawable objects rather than an empty endpoint")
    if path_func is not None:
        refuse("path_func", "the points travel straight instead of following the custom path")
    if path_arc_centers is not None:
        refuse("path_arc_centers", "the points travel straight instead of circling the supplied centres")
    if path_arc_axis is not OUT:
        try:
            arc_about_out(path_arc, path_arc_axis, "Transform")
        except NotImplementedError:
            refuse("path_arc_axis", "the points travel straight instead of swinging out of the plane")
    if introducer:
        refuse("introducer=True", "add a to the scene first instead of introducing it during the play")
    if _on_finish is not None:
        refuse("_on_finish", "no Python callback runs when the play finishes")
    if not use_override:
        refuse("use_override=False", "the picture is unchanged for objects without a custom Transform override")


class Transform(Morphing):
    """Morph a persistent display without replacing its Python handle.

    Later items see the aligned paths held at this animation's last progress.
    The target never comes on screen. Use ReplacementTransform when the next
    item should instead address the target's original family.
    """

    def __new__(cls, mobject=None, target_mobject=None, path_func=None, path_arc=0, path_arc_axis=OUT,
                path_arc_centers=None, replace_mobject_with_target_in_scene=False, **kwargs):
        if cls is Transform and replace_mobject_with_target_in_scene:
            _transform_options(mobject, target_mobject, path_func, path_arc, path_arc_axis, path_arc_centers,
                               _on_finish=kwargs.pop("_on_finish", None), use_override=kwargs.pop("use_override", True),
                               introducer=kwargs.get("introducer", False))
            return ReplacementTransform(mobject, target_mobject, path_arc=path_arc, path_arc_axis=path_arc_axis,
                                        **kwargs)
        return super().__new__(cls)

    def __init__(self, mobject, target_mobject=None, path_func=None, path_arc: float = 0, path_arc_axis=OUT,
                 path_arc_centers=None, replace_mobject_with_target_in_scene: bool = False, *, run_time=1.0,
                 rate_func=smooth, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool = True,
                 introducer: bool = False, _on_finish=None, use_override=True, key: str | None = None):
        _transform_options(mobject, target_mobject, path_func, path_arc, path_arc_axis, path_arc_centers,
                           introducer=introducer, _on_finish=_on_finish, use_override=use_override)
        if replace_mobject_with_target_in_scene:
            # Only plain Transform dispatches to ReplacementTransform in __new__.
            # CE 0.20.1: pose_replacements in tests/parity/generators/v12_transform_public.py.
            from palladion.expr import call_site
            from palladion.ir.diagnostics import DiagnosticError

            if isinstance(self, Restore):
                form = ("ReplacementTransform(a, a.saved_state). This puts the saved object itself "
                        "on screen, not the copy Manim creates when Restore begins.")
            elif isinstance(self, MoveToTarget):
                form = "ReplacementTransform(a, a.target). The target replaces a, as in Manim."
            else:
                form = "ReplacementTransform(a, b) to put b on screen instead of a."
            raise DiagnosticError(
                "MANIM_FORM_UNSUPPORTED", f"{type(self).__name__}: replace_mobject_with_target_in_scene=True "
                f"needs an explicit replacement. Write {form}", *call_site())
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)

    def drawn_elsewhere(self):
        return [(self.mobject, self.target_mobject, "play_and_after")]

    @property
    def _result_source(self):
        return self.mobject

    def _prepare(self):
        # The target, even if never placed, needs a parent in the package.
        # The transaction holds this shell before a plan can put anything in it.
        self._hidden()
        self.__dict__.pop("_prepared", None)

    def _plan(self, compiler):
        from palladion.timeline.lens import ResultRecord

        self._source = compiler.lens.at(self, self.mobject)
        self._target = compiler.lens.at(self, self.target_mobject)
        super()._prepare()
        compiler.core.enroll(self._stand().node)
        super()._plan(compiler)
        records = [ResultRecord(self, i, node, Result(self, i, node))
                   for i, node in enumerate(self._nodes)]
        compiler.lens.give(self, self._aligned, records)

    def _families(self):
        what = type(self).__name__
        source = tree(self._source.tree, what)
        target = tree(self._target.tree, what)
        self._refuse_inner(source)
        self._refuse_followers(source)
        self._aligned = source
        return [(s, End(_FadedCopy(t.handle, self)) if t.faded else t)
                for s, t in align(source, target, what)]

    def _end_node(self, end: End):
        from palladion.core import Group as CoreGroup

        if isinstance(end.handle, _FadedCopy):
            node = end.handle.node
            if node.parent is None:
                self._hidden().node.add(node)
            return node
        node = None if end.point or end.handle is None else end.handle.node
        if isinstance(node, CoreGroup) and node.type_name != "Morphs":
            raise self._owner_without_points(end.handle)
        return super()._end_node(end)

    def _refuse_no_points(self, bare):
        # The usual VGroup(*layout.submobjects) still has the layout as the
        # members' node parent, which cannot hold a persistent result (_refuse_inner).
        from palladion.core import Flex, Grid

        for _, handle in bare:
            if isinstance(handle.node, (Flex, Grid)):
                return self._owner_without_points(handle)
        return super()._refuse_no_points(bare)

    def _owner_without_points(self, owner):
        from palladion.ir.diagnostics import DiagnosticError

        return DiagnosticError(
            "SUBJECT_GEOMETRY_UNAVAILABLE",
            f"{type(self).__name__}: {owner!r} draws its members through its own node, which has "
            "no control points to morph. To morph the shapes without their owner's placement, use "
            "a VGroup of fresh shapes (for example VGroup(Square(), Circle())) instead of that owner "
            "from the outset.", *self.site)

    def _replaced(self):
        if not hasattr(self, "_source"):
            return self.mobject
        return self._source.tree

    def _refuse_inner(self, source) -> None:
        """A drawable of the source drawn inside an owner that has a node of its own (a
        part or letter of an equation or text, a member of a card, a layout container or
        axes) is refused: that node does not parent the results. A plain group has no node,
        so its members are the scene's; the source's own nodes (a text's, over its glyphs)
        are its own."""
        from palladion.ir.diagnostics import DiagnosticError
        from palladion.mobject.membership import _is_root

        nodes = [m.handle.node for m in _walk(source) if getattr(m.handle, "node", None) is not None]
        ids = {id(n) for n in nodes}
        for n in nodes:
            p = n.parent
            if p is not None and not _is_root(p) and id(p) not in ids and p.type_name != "Morphs":
                raise DiagnosticError(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{type(self).__name__}: {_name(n)}, of its source {self.mobject!r}, is drawn inside "
                    f"{_name(p)}, an owner with a node of its own (a part or letter of an equation or text, a member "
                    "of a card, a layout container or axes), which would not parent the results. For a letter "
                    "or part, morph the whole text or equation instead: every glyph then morphs, not just "
                    "the selection. No form keeps the result on just that member inside its owner yet.", *self.site)

    def _refuse_followers(self, source) -> None:
        """A drawable of the source, or a group of it with a node, that follows something
        (an `always` placement, a live read in its base) is refused: Manim resumes the
        source's updaters on its new shape, and a result does not inherit the binding. Each
        member the morph pairs is read, a glyph of a text among them."""
        from palladion.timeline.compile import _followed, _follows, _function_follows

        for m in _walk(source):
            n = getattr(m.handle, "node", None)
            if n is None:
                continue
            props = (_followed(n) + (["points"] if _follows(n, "geometry") else [])
                     + (["its function"] if _function_follows(n) else []))
            if props:
                raise NotImplementedError(
                    f"{type(self).__name__}{at(self)}: {_name(n)}, of its source {self.mobject!r}, follows something "
                    f"({', '.join(props)}: an always placement, or a live read in its base), which Manim keeps on the "
                    "source's new shape and a result does not inherit. Write ReplacementTransform(a, b) and put the "
                    "binding on b.")

    def _held_nodes(self, pairs) -> list:
        """The nodes that must hold still while the play runs: each drawable of the target
        the morph pairs (a faded copy's member, a point's owner; an owner's glyphs, never
        stopping at the owner), and every node that draws one, up to the scene or the
        morph's own hidden group."""
        from palladion.mobject.membership import _is_root

        out, seen = [], set()
        for pr in pairs:
            h = pr.target.handle
            h = h.handle if isinstance(h, _FadedCopy) else h
            n = getattr(h, "node", None)
            while n is not None and not _is_root(n) and n.type_name != "MorphPoints" and id(n) not in seen:
                seen.add(id(n))
                out.append(n)
                n = n.parent
        return out

    def _result_nodes(self) -> list:
        """The nodes that draw the results: each pair's, and the group that draws several."""
        return [*self._nodes, *([self._group.node] if self._group is not None else [])]

    # -- presence (AD5): the results stay, or go under `remover` --------------------------
    def introduces_at_end(self):
        return []

    def removes(self):
        return [self._stand(), *self._point_group()] if self.remover else self._point_group()

    # -- the compile ------------------------------------------------------------------

    def _check(self, compiler):
        self._hold_still(compiler)
        self._refuse_reshaped_padding(compiler)
        super()._check(compiler)
        for node in self._result_nodes():
            for prop in _clipped(node):
                if not compiler.recorded(node, prop):
                    raise NotImplementedError(
                        f"TRANSFORM_RESULT_CLIP: a clip written on {_name(node)} directly ({prop}) "
                        "changes the result. Write ReplacementTransform(a, b) and animate b, its target.")
        self._keep_target(compiler)

    def _hold_still(self, compiler):
        """The target holds still while the play runs: Manim copies it when the play begins
        and the build reads it where the play ends. Each node that must (`_held_nodes`) is
        read in the compile's record of its clips: a clip of an item the tree does not
        order before or after this one is refused, whatever it writes; so is a clip the
        author wrote on the node directly (no item records it, so the tree cannot order
        it), and the node following something (a live read in its base)."""
        from palladion.timeline.compile import _followed, _follows

        what = type(self).__name__
        held = self._held_nodes(self._ready())
        for n in held:
            props = _followed(n) + (["points"] if _follows(n, "geometry") else [])
            if props:
                raise NotImplementedError(
                    f"{what}{at(self)}: its target {self.target_mobject!r} follows something ({_name(n)}: "
                    f"{', '.join(props)}), so it may move while the play runs, and Manim copies it when the play "
                    "begins. Place the target once, with next_to before the timeline.")

            for prop in _clipped(n):
                if not compiler.recorded(n, prop):
                    raise NotImplementedError(
                        f"TRANSFORM_TARGET_CLIP: a clip written on {_name(n)} directly ({prop}) "
                        "changes the target. Write the change as an animation in a Sequential before the Transform.")
                for writer in compiler.writers(n, prop):
                    if writer is self or compiler.before(writer, self) or compiler.before(self, writer):
                        continue
                    raise NotImplementedError(
                        f"TRANSFORM_TARGET_MOVES: {type(writer).__name__}{at(writer)} changes {_name(n)} "
                        f"({prop}) while Transform{at(self)} plays. Manim copies its target "
                        f"{self.target_mobject!r} when the play begins. Change it before the Transform in a Sequential.")

    def _refuse_reshaped_padding(self, compiler):
        """A faded copy carries its member's authored outline under the member's evaluated
        placement and paint (`_FadedCopy`): geometry the outline does not hold (a warp, a
        reveal's trim, a dash, as authored or by a clip the tree does not order after the
        play, or by a clip no item records) would not reach it, so it is refused."""
        for pr in self._ready():
            copy = pr.target.handle
            if not isinstance(copy, _FadedCopy):
                continue
            node = copy.handle.node
            authored = _reshaped_as_authored(node)
            reshaped = False
            for prop in ("geometry", *(p for p in _GEOMETRY_NAMES)):
                if not compiler.recorded(node, prop) or any(
                        not compiler.before(self, w) for w in compiler.writers(node, prop)):
                    reshaped = True
            if reshaped or authored:
                how = (f"its authored {authored}" if authored and not reshaped else
                       "an animation that changes its geometry (a warp, a reveal, a dash)")
                raise NotImplementedError(
                    f"{type(self).__name__}{at(self)}: its target has fewer members than its source, so "
                    f"{copy.handle!r} is repeated as a faded copy of its outline, and {how} changes what it draws, "
                    "which the copy would not carry. Give the target as many members as the source.")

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

        nodes = self._target.nodes
        tops = list({id(t): t for t in map(_top, nodes) if t.parent is None and t.type_name != "Scene"}.values())
        if not tops:
            return
        shown = set()  # the tops of what an item puts on screen: presence adds those to the scene
        for it in compiler.items:
            if it is self or not isinstance(it, Animation) or getattr(it, "animations", None):
                continue
            # what each shows is read as that item reads it: a handle stands for what an earlier
            # transform left of it (the lens), and a replacement is the compile's one frozen answer
            on = [*it.introduces(), *(h for h, _ in it.introduces_at_end()),
                  *(h for h, _ in compiler.replacements.of(it))]
            shown.update(id(_top(n)) for h in on if isinstance(h, Mobject) for n in compiler.lens.at(it, h).nodes)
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


_GEOMETRY_NAMES = ("trim_start", "trim_end", "dash_offset")  # a path's properties that change what it draws


def _reshaped_as_authored(node) -> str | None:
    """The authored geometry of a path that its outline does not hold, by name: a dash, a
    trim of its visible range; None where it draws its whole outline."""
    if getattr(node, "dash", None) is not None:
        return "dash"
    for prop, rest in (("trim_start", 0.0), ("trim_end", 1.0)):
        v = node.base(prop)
        if not (isinstance(v, (int, float)) and float(v) == rest):
            return prop
    return None


def _walk(m) -> list:
    """The members of an alignment tree (`family._Mob`), in pre-order."""
    out, stack = [], [m]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(reversed(x.kids))
    return out


def _name(n) -> str:
    return n.key or n.type_name or type(n).__name__


def _clipped(node) -> list[str]:
    """The names of the properties a clip is written on in `node`, each once, from its clips
    (`Node.clips`): every clip's property, whatever the node's class names it."""
    return list(dict.fromkeys(c.prop.name for c in node.clips()))


def _top(node):
    while node.parent is not None:
        node = node.parent
    return node


class MoveToTarget(Transform):
    """Morph to the target held at construction, even if a later call regenerates it."""

    def __init__(self, mobject, **kwargs):
        from palladion.expr import call_site
        from palladion.ir.diagnostics import DiagnosticError

        target = getattr(mobject, "target", None)
        if target is None:
            raise DiagnosticError(
                "MANIM_FORM_UNSUPPORTED", "MoveToTarget needs a target. Call a.generate_target(), edit "
                "a.target (for example a.target.shift(RIGHT)), then play MoveToTarget(a).", *call_site())
        super().__init__(mobject, target, **kwargs)


class Restore(Transform):
    """Morph back to the pose a prior save_state kept for this object."""

    def __init__(self, mobject, **kwargs):
        from palladion.expr import call_site
        from palladion.ir.diagnostics import DiagnosticError

        if isinstance(text := getattr(type(mobject), "_idiom_restore", None), str):
            raise DiagnosticError("MANIM_IDIOM", text, *call_site())
        saved = getattr(mobject, "saved_state", None)
        if saved is None:
            raise DiagnosticError(
                "MANIM_FORM_UNSUPPORTED", "Restore needs a saved pose. Call a.save_state() before changing "
                "a (for example a.shift(RIGHT)), then play Restore(a).", *call_site())
        super().__init__(mobject, saved, **kwargs)

    def _prepare(self):
        # Manim builds its target at begin. The SDK declares the target at
        # hand-over, so a new save must not silently leave a stale target.
        if self.mobject.saved_state is not self.target_mobject:
            from palladion.ir.diagnostics import DiagnosticError

            raise DiagnosticError(
                "MANIM_FORM_UNSUPPORTED", "Restore: another save_state replaced the saved pose. "
                "Construct Restore(a) after the last a.save_state() to restore the latest pose, "
                "which is what Manim draws.", *self.site)
        super()._prepare()


__all__ = ["ReplacementTransform", "Transform", "MoveToTarget", "Restore", "arc_about_out", "child_key"]
