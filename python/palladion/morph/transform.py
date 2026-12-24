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

from palladion.core import Glyph, Morph
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.handle import Mobject, family_nodes, is_view
from palladion.rate import smooth
from palladion.theme.constants import OUT

from .family import End, align, tree
from .results import Result, at
from .morphing import Morphing, arc_about_out, child_key


class FollowsRefused(DiagnosticError, NotImplementedError):
    """A `Transform` of, or onto, something that follows (MANIM_FORM_UNSUPPORTED)."""


def _wears_its_fill(item) -> None:
    """The lines after `item` that name its source mean the target's look, its fill or none among it
    (`animate.fills`), unless the rate brings the source back."""
    from palladion.mobject.animate import fills, say_fill
    from palladion.mobject.making_order import SEQ

    source, filled = item.mobject, fills(item.target_mobject)
    if filled and source._made_filled() and not source.__dict__.get("_fill_said"):
        return  # nothing it has said, or is made with, says otherwise
    try:
        back = float(item.alpha(1.0)) == 0
    except Exception:  # noqa: BLE001 - a rate that gives no number here: not known to come back
        back = False
    if not back:
        vars(item)["_fill_line"] = line = next(SEQ)
        say_fill(source, line, filled)


class ReplacementTransform(Morphing):
    """Morphs `mobject` into `target_mobject` and leaves the target in its place.

    Differences from Manim: the target is read where it stands at the morph's end, where
    Manim copies it at the start; the two differ only if the target moves during the
    morph. Something that follows the source (`always_next_to(source)`) does not follow
    the morph, since the source stays still, off screen, until the `Transform` cut (AD15)
    makes the pair readable: an updater's read of the source that its write keeps, and
    any read after the play, are refused (`animation.updaters`). Opacity that changes during the morph (a fade of
    either end beside it) is not supported yet, nor two ends of different node opacity
    whose fill and stroke opacities keep no one ratio (`morphing.py`).

    Between two sets of bars (`ax.plot_bars`) that differ in number, the bars split and join
    where they stand."""

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0,
                 path_arc_axis=OUT, path_arc_centers=None, run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0,
                 reverse_rate_function: bool = False, name: str | None = None, remover: bool = False,
                 suspend_mobject_updating: bool | None = None, introducer: bool = False, key: str | None = None):
        if remover:  # Manim removes the source, then cannot find it to replace (Scene.replace)
            raise ValueError(f"{type(self).__name__}: remover=True takes the source off before the target replaces "
                             "it, which Manim refuses (Could not find it in scene)")
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)
        _wears_its_fill(self)

    _own_changes = None  # set where the source draws the change itself

    def _set_up(self):
        draw = None if type(self) is not ReplacementTransform or is_view(self.mobject) else getattr(
            self.mobject, "_draw_change", None)
        self.__dict__["_own_changes"] = None if draw is None else draw(self)
        if self._own_changes is None:
            return super()._set_up()
        self._between = self._stands_between(family_nodes([self._replaced()], type(self).__name__))
        return []

    def changes(self) -> list:
        return super().changes() if self._own_changes is None else self._own_changes()

    def drawn_elsewhere(self) -> list:
        """`(handle, partner, span)` for each handle this draws through another node, which an
        updater's read of the handle does not see (`animation.updaters`): `partner` the
        handle Manim's becomes (None where none is known), `span` "play" or
        "play_and_after". Here the source, turned into the target through the play, and
        wearing the target's place and style after it."""
        return [(self.mobject, self.target_mobject, "play_and_after")]


class Transform(Morphing):
    """Morph a persistent display without replacing its Python handle.

    Later items see the aligned paths held at this animation's last progress.
    The target never comes on screen. Use ReplacementTransform when the next
    item should instead address the target's original family.

    `saved = m.copy()` after a play keeps `m` as that play leaves it, and `Transform(m, saved)`
    brings `m` back to it (Manim's `save_state` and `Restore`); the camera's frame too,
    `saved = frame.copy()` and `Transform(frame, saved)`.
    """

    _positional_alignment = True

    def __new__(cls, *args, replace_mobject_with_target_in_scene: bool = False, **kwargs):
        if len(args) == 2 and cls is Transform and not isinstance(args[0], Mobject):
            from palladion.plot.camera import CameraFrame, SavedFrame

            if isinstance(args[0], CameraFrame) and isinstance(args[1], SavedFrame):
                return args[0].animate(**kwargs).back_to(args[1])
        if replace_mobject_with_target_in_scene:  # Manim's ReplacementTransform, which it is
            return ReplacementTransform(*args, **kwargs)
        return super().__new__(cls)

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0, path_arc_axis=OUT,
                 path_arc_centers=None, replace_mobject_with_target_in_scene: bool = False, run_time=1.0,
                 rate_func=smooth, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool | None = None,
                 introducer: bool = False, key: str | None = None):
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)
        _wears_its_fill(self)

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
        self._refuse_followers(compiler)
        compiler.core.enroll(self._stand().node)
        if self._group is not None:
            # Result members move through this shell's placement, not
            # through the original owner (which now draws nothing).
            from palladion.mobject.membership import register_owner
            register_owner(self._group)
        super()._plan(compiler)
        # A glyph outline is defined only by its typeset owner. The morph
        # reads it there and fades the extra pair via node opacity. Either
        # end may be padding, and the rate may return to the source.
        records = []
        for i, pair in enumerate(self._ready()):
            source = pair.source.faded
            # Path padding fades by paint on an outline copy; glyph padding
            # fades by opacity on the pair. Both are transient.
            target = pair.target.faded or isinstance(pair.target.handle, _FadedCopy)
            final = self._progress(1., i, len(self._nodes)) if source or target else 1.
            records.append(ResultRecord(self, i, pair.node, Result(self, i, pair.node),
                                        faded_source=source, faded_target=target, final_progress=final))
        compiler.lens.give(self, self._aligned, records, positional=self._positional_alignment)

    def _families(self):
        what = type(self).__name__
        source = tree(self._source.tree, what)
        target = tree(self._target.tree, what)
        self._refuse_inner(source)
        self._aligned = source
        return self._pair_ends(source, target)

    def _pair_ends(self, source, target):
        # what an earlier morph draws has no outline to copy either
        return [(s, End(_FadedCopy(t.handle, self)) if t.faded and not isinstance(t.handle.node, (Glyph, Morph)) else t)
                for s, t in align(source, target, type(self).__name__)]

    def _end_node(self, end: End):
        from palladion.core import Group as CoreGroup

        if isinstance(end.handle, _FadedCopy):
            node = end.handle.node
            if node.parent is None:
                self._hidden().node.add(node)
            return node
        node = None if end.point or end.handle is None else end.handle.node
        if isinstance(node, CoreGroup) and node.type_name != "Morphs":
            raise DiagnosticError(
                "SUBJECT_GEOMETRY_UNAVAILABLE",
                f"Transform: {end.handle!r} places its members but has no outline of its own. "
                "Use FadeTransform(source, target) to crossfade the two groups instead.", *self.site)
        return super()._end_node(end)

    def _replaced(self):
        if not hasattr(self, "_source"):
            return self.mobject
        return self._source.tree

    def _refuse_inner(self, source) -> None:
        """A drawable of the source drawn inside an owner that has a node of its own (a
        part or letter of an equation or text, a member of a card or axes) is refused: that
        node does not parent the results. A plain group has no node, so its members are the
        scene's; the source's own nodes (a text's, over its glyphs) are its own. A layout
        container draws nothing, so an item's results stand on the scene, and what later names
        the container reaches them with its other items (the lens)."""
        from palladion.mobject.membership import _OWNER, _is_root

        nodes = [m.handle.node for m in _walk(source) if getattr(m.handle, "node", None) is not None]
        ids = {id(n) for n in nodes}
        for n in nodes:
            p = n.parent
            while p is not None and getattr(getattr(p, _OWNER, None), "LAYS_OUT", False):
                p = p.parent
            if p is not None and not _is_root(p) and id(p) not in ids and p.type_name != "Morphs":
                raise DiagnosticError(
                    "MORPH_OWNED_SOURCE",
                    f"Transform: {_name(n)}, part of {self.mobject!r}, is drawn inside {_name(p)}. "
                    "The new drawing would lose that placement.", *self.site)

    def _refuse_followers(self, compiler) -> None:
        """A drawable of the source, or a group of it with a node, that follows something
        (an `always` placement, a live read in its base) is refused: Manim resumes the
        source's updaters on its new shape, and a result does not inherit the binding. Each
        member the morph pairs is read, a glyph of a text among them."""
        from palladion.timeline.compile import _follows, _function_follows

        for m in _walk(self._aligned):
            n = getattr(m.handle, "node", None)
            if n is None:
                continue
            props = ([p for p in compiler.followed(n, self) if p != "visible"]  # presence carries that on
                     + (["points"] if _follows(n, "geometry") else []) + (["its function"] if _function_follows(n) else []))
            if props and (line := self.__dict__.get("_read_at_line")):  # an edit after a play, played as this
                raise FollowsRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{line}(...) draws {self.mobject!r} anew from this line on, and it follows something ({', '.join(props)}), "
                    f"which the new drawing would not keep. Write {line}(...) before the first play, or give a second object "
                    "that shape and what it follows, and put it in the place of this one here (`scene.replace(x, y)`)",
                    *self.site[:2])
            if props:
                raise FollowsRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{type(self).__name__}: {_name(n)}, of its source {self.mobject!r}, follows something "
                    f"({', '.join(props)}: an always placement, or a live read in its base), which Manim keeps on the "
                    "source's new shape and a result does not inherit. Write ReplacementTransform(a, b) and put the "
                    "binding on b, which takes the place of a and follows from there on.", *self.site)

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
        from palladion.timeline.compile import _follows

        what = type(self).__name__
        held = self._held_nodes(self._ready())
        for n in held:
            props = [p for p in compiler.followed(n, self) if p != "visible"] + (
                ["points"] if _follows(n, "geometry") else [])
            if props:
                raise FollowsRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{what}: its target {self.target_mobject!r} follows something ({_name(n)}: "
                    f"{', '.join(props)}), so it may move while the play runs, and Manim copies it when the play "
                    "begins. Write ReplacementTransform(a, b), after which b itself is on screen and follows on; "
                    "or, for a target that holds still, place it once, with next_to before the timeline.",
                    *self.site)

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
                        f"{self.target_mobject!r} when the play begins. Change it before the Transform: "
                        f"{compiler.put_in_order(writer, self)}")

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
        nodes = self._target.nodes
        tops = list({id(t): t for t in map(_top, nodes) if t.parent is None and t.type_name != "Scene"}.values())
        if not tops:
            return
        shown = _shown(compiler)
        hidden = self._hidden()
        for top in tops:
            if not any(it is not self for it in shown.get(id(top), ())):
                hidden.node.add(top)


def _shown(compiler) -> dict:
    """The top nodes of what the timeline's items put on screen, by id, each with the items that
    do: presence adds those to the scene. Read once a compile, when every plan is made."""
    from palladion.timeline.animation import Animation

    out = compiler.__dict__.get("_shown_tops")
    if out is None:
        out = compiler.__dict__["_shown_tops"] = {}
        for it in compiler.items:
            if not isinstance(it, Animation) or getattr(it, "animations", None):
                continue
            # what each shows is read as that item reads it: a handle stands for what an earlier
            # transform left of it (the lens), and a replacement is the compile's one frozen answer
            on = [*it.introduces(), *(h for h, _ in it.introduces_at_end()),
                  *(h for h, _ in compiler.replacements.of(it))]
            for top in {id(_top(n)) for h in on if isinstance(h, Mobject) for n in compiler.lens.at(it, h).nodes}:
                out.setdefault(top, []).append(it)
    return out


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
    from palladion.paint.node import carry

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
    carry(n, copy)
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


__all__ = ["ReplacementTransform", "Transform", "arc_about_out", "child_key"]
