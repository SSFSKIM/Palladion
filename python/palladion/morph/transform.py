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

from . import lens
from .family import End, align, tree
from .morphing import Morphing, arc_about_out, child_key
from .results import Result, at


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
    node replaces what the source stands for there, in its paint slot; at the end nothing
    arrives and nothing leaves: the results stay on screen in the source's place, holding
    the aligned terminal geometry and paint (the rate function's final value; a padding
    copy on the target's side ends transparent by paint, `_FadedCopy`). With
    `remover=True` they go off at the end, and the source still stands for them. The target
    is never shown by it and never becomes the source's.

    What a handle stands for after the play is V3's per-item table's to answer, through
    its one accessor (the lens). Each question this class asks of it is a seam of `lens.py`,
    which answers only where the table cannot change the answer and raises
    `lens.WaitsForLens` elsewhere: so a later item on the source (another `Transform` of it,
    which morphs from these results, `results.py`; a fade, an `.animate`, an `Indicate`),
    and anything beside the play that names a handle, wait for the lens. The refusals that
    read the morph alone are made here: a target that changes while the play runs, a source
    drawn inside an owner with a node of its own or following something, a padding copy of
    a target member whose geometry the copy would not carry, a raw clip on a result.
    `replace_mobject_with_target_in_scene=True` makes the `ReplacementTransform` it is. The
    script's own reads of the source (`a.get_center()`) are the source as authored (AD15)."""

    def __new__(cls, *args, replace_mobject_with_target_in_scene: bool = False, **kwargs):
        if replace_mobject_with_target_in_scene:  # Manim's ReplacementTransform, which it is
            return ReplacementTransform(*args, **kwargs)
        return super().__new__(cls)

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0, path_arc_axis=OUT,
                 path_arc_centers=None, replace_mobject_with_target_in_scene: bool = False, run_time=1.0,
                 rate_func=smooth, lag_ratio: float = 0.0, reverse_rate_function: bool = False,
                 name: str | None = None, remover: bool = False, suspend_mobject_updating: bool = True,
                 introducer: bool = False, key: str | None = None):
        super().__init__(mobject, target_mobject, path_func=path_func, path_arc=path_arc,
                         path_arc_axis=path_arc_axis, path_arc_centers=path_arc_centers, run_time=run_time,
                         rate_func=rate_func, lag_ratio=lag_ratio, reverse_rate_function=reverse_rate_function,
                         name=name, remover=remover, suspend_mobject_updating=suspend_mobject_updating,
                         introducer=introducer, key=key)

    def _fresh(self) -> None:
        super()._fresh()
        self._handed = None  # what the source and the target stand for at the start (`_asked`)
        self._groups = []  # the plain groups of both ends as the set-up read them (`_asked`)
        self._aligned = None  # the source's tree as the alignment left it, the results' shape
        self._authored = []  # (a node that holds still, its clips at the hand-over): the author's, no item's

    def _why(self) -> str:
        return (f"it draws the results of {type(self).__name__}, which stand in its source's place. Write "
                "ReplacementTransform(a, b) and animate b, its target")

    # -- the hand-over ---------------------------------------------------------------
    def _set_up(self):
        what = type(self).__name__
        # what each end stands for at the start: the table-free answer, the only one the
        # hand-over can give (it has no compile); `_plan` asks the lens to agree
        self._handed = ([self.mobject], [self.target_mobject])
        source = tree(self.mobject, what)
        self._refuse_inner(source)
        self._refuse_followers(source)
        pairs = super()._set_up()
        if any(_top(n).parent is None for n in family_nodes([self.target_mobject], what)):
            self._hidden()  # where `_keep_target` may keep the target, made before the compile's snapshot
        self._authored = [(n, n.clips()) for n in self._held_nodes(pairs)]
        return pairs

    def _families(self):
        what = type(self).__name__
        source, target = (self._tree(hs, what) for hs in self._handed)
        self._groups = [m.handle for t in (source, target) for m in _walk(t)
                        if m.kids and m.handle is not None and getattr(m.handle, "node", None) is None]
        pairs = align(source, target, what)
        self._aligned = source
        # a padding copy on the target's side ends transparent by paint, as Manim's fade(1)
        # leaves it: the result holds paint opacity 0 at node opacity 1 (`_FadedCopy`)
        return [(s, End(_FadedCopy(t.handle, self)) if t.faded else t) for s, t in pairs]

    def _tree(self, handed: list, what: str):
        """The alignment tree of what an end stands for: a handle's family, or an earlier
        `Transform`'s results (`results.results`), which `tree` reads as any family."""
        if len(handed) != 1:
            raise lens.WAITING["stands_for"](f"{what}: an end that stands for several handles waits for V3's lens "
                                             "(AD15)")
        return tree(handed[0], what)

    def _end_node(self, end: End):
        if isinstance(end.handle, _FadedCopy):
            node = end.handle.node
            if node.parent is None:
                self._hidden().node.add(node)
            return node
        return super()._end_node(end)

    def _replaced(self):
        h = self._handed[0][0] if self._handed is not None else self.mobject
        return h.transform._stand() if isinstance(h, Result) else h

    def _refuse_inner(self, source) -> None:
        """A drawable of the source drawn inside an owner that has a node of its own (a
        part or letter of an equation or text, a member of a card, a layout container or
        axes) is refused: that node does not parent the results. A plain group has no node,
        so its members are the scene's; the source's own nodes (a text's, over its glyphs)
        are its own."""
        from palladion.mobject.membership import _is_root

        nodes = [m.handle.node for m in _walk(source) if getattr(m.handle, "node", None) is not None]
        ids = {id(n) for n in nodes}
        for n in nodes:
            p = n.parent
            if p is not None and not _is_root(p) and id(p) not in ids:
                raise NotImplementedError(
                    f"{type(self).__name__}{at(self)}: {_name(n)}, of its source {self.mobject!r}, is drawn inside "
                    f"{_name(p)}, an owner with a node of its own (a part or letter of an equation or text, a member "
                    "of a card, a layout container or axes), which would not parent the results. Write "
                    "ReplacementTransform(a, b).")

    def _refuse_followers(self, source) -> None:
        """A drawable of the source, or a group of it with a node, that follows something
        (an `always` placement, a live read in its base) is refused: Manim resumes the
        source's updaters on its new shape, and a result does not inherit the binding. Each
        member the morph pairs is read, a glyph of a text among them."""
        from palladion.timeline.compile import _followed, _follows

        for m in _walk(source):
            n = getattr(m.handle, "node", None)
            if n is None:
                continue
            props = _followed(n) + (["points"] if _follows(n, "geometry") else [])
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
    def _plan(self, compiler) -> None:
        super()._plan(compiler)
        self._asked(compiler)

    def _asked(self, compiler) -> None:
        """Asks the lens what the set-up read: what each end stands for at the start
        (`lens.stands_for`), and what each plain group of the two ends holds then
        (`lens.members_at`). The hand-over set them up from the handles as authored, the
        table-free answer; an answer that differs is the lens's to hand to the set-up."""
        handed = tuple(lens.stands_for(compiler, self, h) for h in (self.mobject, self.target_mobject))
        groups = [(g, lens.members_at(compiler, self, g)) for g in self._groups]
        if handed != self._handed or any(got != list(g.submobjects) for g, got in groups):
            raise AssertionError(f"internal: {type(self).__name__}{at(self)} was set up from its ends as authored, "
                                 "and the lens answers otherwise: the hand-over asks the lens (V3)")

    def changes(self):
        self._sampled_paint = self._paint_read()
        return super().changes()

    def _paint_read(self) -> list:
        """What this morph's opacity factor reads of each earlier result it starts from:
        its paint alphas and whether its stroke has no width (`Result.paint`)."""
        from .morphing import _alphas, _unstroked

        return [(_alphas(pr.source), _unstroked(pr.source)) for pr in self._ready()
                if isinstance(pr.source.handle, Result)]

    def _check(self, compiler) -> None:
        self._hold_still(compiler)  # first: a writer of the target beside the play, whatever it writes
        self._refuse_reshaped_padding(compiler)
        read = self.__dict__.get("_sampled_paint")
        if read is not None and read != self._paint_read():
            what = type(self).__name__
            raise NotImplementedError(
                f"{what}{at(self)}: an animation the timeline orders before the {what} it follows changes that one's "
                "target's paint, and is written after this morph read it (a member of a Succession under a rate "
                "function is written last). Change the target's paint with a plain animation of the Sequential, "
                f"before the first {what}.")
        super()._check(compiler)
        self._refuse_raw_result_clips(compiler)
        self._readers(compiler)
        self._keep_target(compiler)

    def _hold_still(self, compiler) -> None:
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
        ids = {id(n): n for n in held}
        # LENS-HEAD: `compiler.authors` is the compiler's own; read `compiler.writers(n, prop)` per held node.
        for (nid, prop), writers in compiler.authors.items():
            if nid not in ids:
                continue
            for w in writers:
                if w is None or _related(compiler, w, self) or compiler.before(w, self) \
                        or compiler.before(self, w):
                    continue
                raise NotImplementedError(
                    f"{type(w).__name__}{at(w)} changes {_name(ids[nid])} ({prop}) while {what}{at(self)} plays, and "
                    f"that is its target {self.target_mobject!r}, which Manim copies when the play begins. Change it "
                    f"before the {what}, in a Sequential.")
        for n, clips in self._authored:
            if id(n) in ids and clips:
                names = type(n)._prop_names()
                raise NotImplementedError(
                    f"{what}{at(self)}: a clip written on {_name(n)} directly ({names[clips[0].prop.pid]}, at "
                    f"{clips[0].site[0]}:{clips[0].site[1]}), which no animation of the timeline records, so the "
                    f"timeline cannot order it against the play, changes its target {self.target_mobject!r}, which "
                    f"Manim copies when the play begins. Write that change as an animation the Sequential plays "
                    f"before the {what}.")

    def _refuse_raw_result_clips(self, compiler) -> None:
        """A result's node is this morph's own, written by it and by what reads the results
        through the source (the lens's): an item's clip on it is READ_ONLY_HANDLE's, and a
        clip the author wrote on it directly, which the compile's record does not list (more
        clips on the property than records), is refused here."""
        for n in self._result_nodes():
            for prop in dict.fromkeys(type(n)._prop_names().values()):
                # LENS-HEAD: `compiler.written` is the compiler's own; read `compiler.recorded(n, prop)`.
                if len(n.clips(prop)) > len(compiler.written.get((id(n), prop), [])):
                    raise NotImplementedError(
                        f"{type(self).__name__}{at(self)}: a clip written on {_name(n)} directly ({prop}), which no "
                        "animation of the timeline records, changes a result of it, which the morph writes. Write "
                        "ReplacementTransform(a, b) and animate b, its target.")

    def _readers(self, compiler) -> None:
        """What may read the results, asked of the lens: each handle an item after the play,
        or beside it, names stands for what the lens answers at that item (`lens.stands_for`,
        which the lens's `at` will answer for every item, refusing one the tree does not
        order against the play); a node that reads live state at every instant (a follow, a
        live read in its base, a clip no item recorded) reads what `lens.reads` answers.
        Until the lens answers, each waits for it: none builds on the source as authored."""
        from palladion.timeline.animation import Animation

        for it in compiler.items:
            if isinstance(it, Animation) and not _related(compiler, it, self) and not compiler.before(it, self):
                for h in _names(it):
                    lens.stands_for(compiler, it, h)
        for n in _live_readers(compiler):
            lens.reads(compiler, n, self)

    def _refuse_reshaped_padding(self, compiler) -> None:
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
                # LENS-HEAD: `compiler.written` is the compiler's own; read `compiler.recorded` and `compiler.writers`.
                recs = compiler.written.get((id(node), prop), [])
                if len(node.clips(prop)) > len(recs) or any(not compiler.before(self, leaf) for leaf, *_ in recs):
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


def _live_readers(compiler) -> list:
    """Every node the compile may emit (the scene's tree, and the trees outside it that the
    timeline names, `Compiler.outside`) that reads live state outside an item's record: in
    its base (a follow, a live read), or in a clip no item recorded. A morph's own ends (a
    point, a faded copy), which the build reads at the morph's ends, are not among them."""
    from palladion.expr import Expr
    from palladion.timeline.presence import _read_targets, _stated_exprs, _subtree

    out, seen = [], set()
    for top in [compiler.core.root, *compiler.outside()]:
        for n in _subtree(top):
            if id(n) in seen or n.type_name in ("MorphPoint", "MorphFaded"):
                continue
            seen.add(id(n))
            if _read_targets(_stated_exprs(n)):
                out.append(n)
                continue
            for prop in dict.fromkeys(type(n)._prop_names().values()):
                clips = n.clips(prop)
                # LENS-HEAD: `compiler.written` is the compiler's own; read `compiler.recorded(n, prop)`.
                if len(clips) <= len(compiler.written.get((id(n), prop), [])):
                    continue
                exprs = [x for c in clips for v in (c.start, c.end, c.expr, c.rate, c.spring)
                         for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr)]
                if _read_targets(exprs):
                    out.append(n)
                    break
    return out


def _names(item) -> list:
    """The handles `item` names: a leaf's own, a group's suspended `group`."""
    from palladion.mobject.handle import Mobject

    hs = [getattr(item, "group", None)] if getattr(item, "animations", None) is not None else item._handles()
    return [h for h in hs if isinstance(h, Mobject)]


def _related(compiler, x, play) -> bool:
    """Whether `x` is `play`, a copy of it (a wrapper's stand-in), or a group that holds it."""
    y = x
    while y is not None:
        if y is play:
            return True
        y = y.__dict__.get("_copy_of")
    place = compiler.places.get(id(play))
    while place is not None and place.parent is not None:
        if place.parent is x:
            return True
        place = compiler.places.get(id(place.parent))
    return False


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


def _top(node):
    while node.parent is not None:
        node = node.parent
    return node


__all__ = ["ReplacementTransform", "Transform", "arc_about_out", "child_key"]
