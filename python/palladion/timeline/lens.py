"""What an authored handle stands for when a timeline item begins (AD15).

A replacement edits an owner's list; a persistent transform publishes
a drawing for an existing role. Later actions take the held result;
a live box follows the active drawing from the start of the transform.
Keep both keyed by identity, not by drawable node: an
empty collection can acquire drawables, and an object can be in two lists
when only one list is edited. Nothing here changes an authored handle.
"""

from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass

from palladion.mobject.collection import projection as _group
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import members_now


@dataclass(frozen=True, eq=False)
class ResultRecord:
    transform: object
    index: int
    node: object
    handle: Mobject | None = None
    faded_source: bool = False
    faded_target: bool = False
    final_progress: float = 1.

    def contributes(self, progress):
        """Only alignment padding drops out of a box, not arbitrary invisible ink."""
        if self.faded_source:
            return not self.faded_target and progress > 0.
        return not self.faded_target or progress < 1.


@dataclass(frozen=True, eq=False)
class Standing:
    handle: Mobject
    node: object | None
    result: ResultRecord | None


@dataclass(frozen=True, eq=False)
class Stands:
    tree: Mobject
    members: tuple[Standing, ...]
    nodes: tuple
    via: tuple
    retired: tuple


@dataclass(frozen=True, eq=False)
class _Version:
    play: object
    view: Mobject | None
    displayed: tuple[Mobject, ...]
    edits: int
    result: ResultRecord | None
    drawings: tuple[ResultRecord, ...]
    retired: tuple


class _Drawable(Mobject):
    _VECTOR = True


def _site(item):
    path, line = item.site[:2]
    return f"{type(item).__name__} at {path}:{line}"


def _family(root):
    seen, stack = set(), [root]
    while stack:
        h = stack.pop()
        if id(h) not in seen:
            seen.add(id(h))
            yield h
            stack.extend(reversed(members_now(h)))


class Lens:
    """One compile's history. A plan publishes its aligned source with give;
    consumers may ask about any earlier point without rewinding the table."""

    def __init__(self, compiler):
        self.compiler = compiler
        self._restore: list[tuple] = []
        self._bound: list[tuple] = []
        self._versions: dict[int, list[_Version]] = {}
        self._asked: dict[tuple, tuple] = {}  # (item, handle) -> (item, versions there were, the one it reads)
        self._origins: dict[int, tuple] = {}
        self._strict: dict[int, list] = {}
        self._readers: dict[int, set] = {}
        self._permits: set[tuple[int, int]] = set()
        self._pending: dict[int, list] = {}
        self._published: set[int] = set()
        self._live_sources = {}
        # What a `set(placement=...)` puts back, and what goes beside a layout of those once its items are drawn apart.
        self._put_back = {id(h) for item in compiler.items for targets in vars(item).get("_placements", ()) for h, _ in targets}
        self._besides: dict[int, Mobject] = {}
        for item in compiler.items:
            source = getattr(item, "_result_source", None)
            if source is not None:
                for h in _family(source):
                    self._pending.setdefault(id(h), []).append(item)
                    if h.node is not None:
                        self._live_sources.setdefault(id(h.node), []).append(item)

    def _origin(self, h):
        return self._origins[id(h)][1] if id(h) in self._origins else h

    def _prior(self, item, play):
        c = self.compiler
        if play is item or c.before(item, play):
            return False
        if c.before(play, item):
            return True
        if c._holds(item, play) or c._holds(play, item):
            return False
        raise NotImplementedError(
            f"TRANSFORM_ORDER: {_site(item)} reaches the source of {_site(play)}, "
            "but the timeline does not order them. Put the two in a Sequential, "
            f"{type(item).__name__} first to use the original, or start the later one `.at(first.end)`.")

    def _version(self, item, h):
        waiting = self._pending.get(id(h))
        if waiting:
            for play in list(waiting):
                if id(play) in self._published or not self._prior(item, play):
                    continue
                self.compiler.plan(play)
                if id(play) not in self._published:
                    raise RuntimeError(f"{_site(play)} has not given results before {_site(item)}")
            self._pending[id(h)] = [play for play in waiting if id(play) not in self._published]
        versions = self._versions.get(id(h), ())
        key = (id(item), id(h))
        asked = self._asked.get(key)  # the same question of the same history
        if asked is not None and asked[1] == len(versions):
            return asked[2]
        found = next((v for v in reversed(versions) if self._prior(item, v.play)), None)
        self._asked[key] = item, len(versions), found
        return found

    def _stands(self, item, h) -> tuple:
        """`(version, None)` for what last drew `h` before `item`; where its members changed at a line since,
        `(version, the stand-in that was drawn)` (`timeline.regroup`)."""
        if (version := self._version(item, h)) is not None:
            return version, None
        for then in reversed(vars(h).get("_stood", ())):
            if (version := self._version(item, then)) is not None:
                return version, then
        return None, None

    def give(self, transform, tree, records, *, positional=True):
        """Publish an aligned tree atomically, in the same preorder as its pairs.

        The alignment kernel reuses a handle when pushing or padding. The
        original identity belongs to the first occurrence, never to a copy
        (nor to the pushed drawable beneath its now point-free parent).
        Only positional alignment makes an index ambiguous on resize;
        a structural pairing explicitly carries each source role forward.
        """
        if id(transform) in self._published:
            raise RuntimeError(f"{_site(transform)} gave results twice")
        records = tuple(records)
        versions, strict, origins = {}, [], {}
        count = 0

        def build(branch, copied=False):
            nonlocal count
            old = branch.handle
            original = self._origin(old)
            copied = copied or branch.faded or branch.point or id(original) in versions
            first = count
            record = None
            if branch.points:
                if count >= len(records):
                    raise RuntimeError(f"{_site(transform)} gave fewer results than aligned drawables")
                record = records[count]
                if record.transform is not transform or record.index != count:
                    raise RuntimeError(f"{_site(transform)} gave an out-of-order result at {count}")
                count += 1
            if not copied:
                versions[id(original)] = None  # reserve before visiting a pushed child
            # Live boxes see every aligned pair of this branch. Later
            # actions see only the family left at the final progress.
            parts = [build(k, copied) for k in branch.kids]
            displayed = tuple(role for role, _, _ in parts)
            children = tuple(child for _, child, _ in parts if child is not None)
            drawings = records[first:count]
            retired = tuple(n for _, _, gone in parts for n in gone)
            own = record is not None and record.contributes(record.final_progress)
            if record is not None and not own:
                retired += (record.node,)
            if not own:
                view = _group(old, children)
            else:
                view = record.handle if record.handle is not None else _Drawable(record.node)
                view._submobjects = list(children)
            origin = view if copied else original
            origins[id(view)] = (view, origin)
            held = self.compiler.owners.held(transform, origin)
            edits = len(held.edges) if held is not None else 0
            if drawings and not children and not own:
                view = None
            versions[id(origin)] = _Version(transform, view, displayed, edits, record, drawings, retired)
            if positional and not copied and not branch.by_role:
                before = members_now(old)
                if len(children) != len(before):
                    strict.extend(self._origin(k) for k in before)
            return origin, view, retired

        build(tree)
        if count != len(records):
            raise RuntimeError(f"{_site(transform)} gave {len(records)} results for {count} aligned drawables")
        for key, version in versions.items():
            self._versions.setdefault(key, []).append(version)
        for h in strict:
            self._strict.setdefault(id(h), []).append(transform)
        self._origins.update(origins)
        self._published.add(id(transform))

    def at(self, item, handle, *, kind="start"):
        """Resolve lists and members separately. Only a direct use names a
        strict member; another collection still holds its original identity."""
        root = self._origin(handle)
        for play in self._strict.get(id(root), ()):
            if self.compiler.before(play, item):
                raise NotImplementedError(
                    f"TRANSFORM_MEMBER: {_site(item)} names a member at a level "
                    f"whose alignment changed in {_site(play)}. Use ReplacementTransform "
                    "and name the member of its target.")
        via, answers, seen, retired = {}, {}, set(), []

        def resolve(h):
            origin = self._origin(h)
            key = id(origin)
            if key in answers:
                return answers[key]
            if key in seen:
                raise RuntimeError("a cycle in a substituted family")
            seen.add(key)
            version, then = self._stands(item, origin)
            base = origin if version is None else version.view
            if version is not None:
                via[id(version.play)] = version.play
                retired.extend(version.retired)
            back = id(origin) in self._put_back  # it says of what draws it by which play (`mobject.pose`)
            if then is not None:
                base, version = self._regrouped(item, origin, then, version, resolve), None
                if back and base is not origin:
                    vars(base)["_drawn_for"] = origin, None
                if base.node is not None:
                    answers[key] = base
                    seen.remove(key)
                    return base
            if base is None:
                # An independent selection can still contain the authored
                # handle of an arm pruned from the held parent's children.
                answers[key] = None
                seen.remove(key)
                return None
            from .owners import held_selection

            held = held_selection(origin, lambda h: self.compiler.owners.held(item, h, kind))
            old = tuple(members_now(base))
            children = old
            if held is not None and (version is None or len(held.edges) > version.edits):
                if origin.node is not None and held.changed and not stands_apart(origin, item):
                    raise NotImplementedError(
                        f"OWNER_REPLACED: {_site(item)} reads a changed owner with its own node. "
                        "Name a VGroup of the replacement target and the remaining members instead.")
                children = held.members
                via.update((id(e.item), e.item) for e in held.edges)
            now = tuple(v for k in children if (v := resolve(k)) is not None)
            if len(old) == len(now) and all(a is b for a, b in zip(old, now)):
                view = base
            elif base.node is None or stands_apart(base, item):
                view = _group(base, now)
                self._origins[id(view)] = (view, origin)
                if base.node is not None and back:
                    from palladion.mobject.pose import Beside

                    if id(origin) not in self._besides:
                        self._besides[id(origin)] = Beside(origin, self.compiler)
                    self._besides[id(origin)].stand_beside(view, item)
            elif getattr(item, "_layout_calls", None):
                raise NotImplementedError(
                    f"TRANSFORM_OWNER: {_site(item)} sets the slots of {origin!r} after a Transform of one of its "
                    "items, whose new shape is drawn where the target stood and has no slot. Play the pose before the "
                    "Transform, or move the items themselves (`item.animate.shift(...)`).")
            else:
                raise NotImplementedError(
                    f"TRANSFORM_OWNER: {_site(item)} reaches a changed member of {origin!r} "
                    "which has its own node. Transform the whole owner instead.")
            if back and view is not origin and (version is not None or then is not None):
                vars(view)["_drawn_for"] = origin, version
            answers[key] = view
            seen.remove(key)
            return view

        tree = resolve(root)
        if tree is None:
            tree = _group(root, ())
        members = []
        for h in _family(tree):
            version = self._stands(item, self._origin(h))[0]
            members.append(Standing(h, h.node, None if version is None else version.result))
            if version is not None and version.result is not None and h.node is version.result.node:
                self._readers.setdefault(id(version.play), set()).add(item)
                self._permits.add((id(item), id(version.result.node)))
        return Stands(tree, tuple(members), tuple(tree.family_nodes()), tuple(via.values()), tuple(dict.fromkeys(retired)))

    def _regrouped(self, item, origin, then, version, resolve):
        """`origin`, whose members changed at a line after `version` drew it as they were (`then`)."""
        if version.view is None or len(members_now(version.view)) != len(then._submobjects):
            raise NotImplementedError(
                f"TRANSFORM_MEMBER: the members of {origin!r} are changed at a line after {_site(version.play)}, which "
                "drew it with another number of parts than it has. Use ReplacementTransform there, and change the "
                "members of its target.")
        drawn = version.result
        if drawn is None or not drawn.contributes(drawn.final_progress):
            return origin
        view = _Drawable(drawn.node) if drawn.handle is None else type(drawn.handle)(
            drawn.transform, drawn.index, drawn.node)
        view._submobjects = [v for m in members_now(origin) if (v := resolve(m)) is not None]
        self._origins[id(view)] = (view, origin)
        return view

    def leaving(self, item, handle):
        """Remove the whole physical drawing, not just its surviving members.

        A faded alignment path does not participate in later actions, but
        it was introduced with the morph. It must not be left on stage
        when the drawing goes away.
        """
        stands = self.at(item, handle)
        return stands.nodes + stands.retired

    def view(self, item, handle, *, kind="start"):
        return self.at(item, handle, kind=kind).tree

    def readers(self, transform):
        return frozenset(self._readers.get(id(transform), ()))

    def permits(self, item, node):
        """A member read grants no rights over a sibling, its parent, or
        another item held by the same group."""
        return (id(item), id(node)) in self._permits

    def prepare(self, item):
        """Keep projected operands through planning, emission and checking.

        The list model must see authored handles, both before planning and
        at presence. Products of the preparation live until the transaction
        ends; projected operands are restored before the second model run.
        """
        from palladion.mobject.handle import settling

        producer = getattr(item, "_result_source", None) is not None
        if not producer and not item.__dict__.get("_deferred"):
            return
        old = vars(item).copy()
        self._restore.append((item, old))
        local = getattr(item, "_local_pairs", None)
        if local is not None:
            local()
        if producer:
            return

        views = {id(h): self.view(item, h) for h in _operands(item)}
        changed = any(id(v) != key for key, v in views.items())
        if not _can_prepare(item):
            if changed:
                raise NotImplementedError(
                    f"TRANSFORM_CONSUMER: {_site(item)} uses a prebuilt shape or copy of a transformed "
                    "source. Use ReplacementTransform for the earlier play and name its target here.")
            return

        if (check := getattr(item, "_check_view_operands", None)) is not None:
            check(views)
        if (check := getattr(item, "_check_view_defaults", None)) is not None:
            check(views[id(item.mobject)])
        with settling():
            replay = getattr(item, "_replay_views", None)
            if changed:
                if replay is not None:
                    replay(views)
                operands = {k: v for k, v in old.items() if id(v) in views and views[id(v)] is not v}
                self._bound.append((item, operands, old["mobjects"]))
                # Stage compile-local views, never author new operands on a played item.
                vars(item)["mobjects"] = tuple(views.get(id(h), h) for h in old["mobjects"])
                vars(item).update((k, views[id(v)]) for k, v in operands.items())
            if replay is None:
                item._prepare()

    def _box_versions(self, role):
        """Every drawing reachable through this list, never through a
        different parent of a shared member. Include copies and later
        versions of members introduced by an earlier alignment."""
        stack, seen = list(_family(role)), set()
        while stack:
            h = stack.pop()
            if id(h) in seen:
                continue
            seen.add(id(h))
            for version in self._versions.get(id(h), ()):
                yield version
                stack.extend(version.displayed)

    def box_drawings(self, read):
        """Potential sources for a live box before the framed reads are lowered."""
        from palladion.mobject.animate import RoleBox

        yield read.node
        if self._versions and isinstance(read, RoleBox):
            for version in self._box_versions(read.group):
                if version.result is not None and (read.then is None or read.then.found(version.play)):
                    yield version.result.node

    def versions(self) -> list:
        """Every version of every handle a Transform redraws."""
        return [v for vs in self._versions.values() for v in vs]

    def bind_live_boxes(self):
        """Lower live roles after camera framing, inside the compile transaction.

        One selector per referenced transform chooses its results from the
        start of the morph onwards. Progress can run backwards or return to
        zero, and visibility can change independently; neither identifies
        which version the handle addresses. The selection uses the morph's
        own interval, so there is no second schedule or per-frame recording.
        """
        if not self._versions:
            return
        from functools import cache

        from palladion import expr as X
        from palladion.core import Tracker
        from palladion.mobject.animate import RoleBox

        from .view import replace_reads

        core = self.compiler.core
        starts = {}

        def started(version):
            play = version.play
            if id(play) not in starts:
                flag = Tracker(type_name="TransformStart")
                flag.site = play.site
                flag.value = (0., 0.)
                flag.tween("value", start=(1., 0.), to=(1., 0.), during=version.drawings[0].node.during,
                           site=play.site)
                starts[id(play)] = flag
            return starts[id(play)].read("value") > 0

        @cache
        def authored_carriers(role):
            for h in _family(role):
                if h.node is not None and h.node.parent is not None and not self._versions.get(id(h)):
                    for then in vars(h).get("_stood", ()):
                        for version in self._versions.get(id(then), ()):
                            raise NotImplementedError(
                                f"TRANSFORM_LIVE: something follows the box of {h!r}, whose members changed at a line "
                                f"after {_site(version.play)} drew it. Follow the animation's .morph handle instead.")
            if not any(self._box_versions(role)):
                return None  # no substitutions: keep the original reads
            out, stack = set(), list(role._carriers())
            while stack:
                out.add(id(h := stack.pop()))
                if getattr(h, "LAYS_OUT", False):
                    stack += [c for m in h.submobjects for c in m._carriers()]
            return out

        @cache
        def projection(role, which, component, frame, attachment, then, captured):
            # All carrier reads in this reduction share one projection.
            # A role chooses its membership at its own cuts. Each member
            # independently chooses its drawing, including after a cut
            # that introduced alignment copies in a different branch.
            carriers = authored_carriers(role)
            if carriers is None:
                return None
            combine = X.minimum if component < 3 else X.maximum

            def edge(node):
                if then is not None:
                    node = then.copies.get(id(node), node)
                return node.read_box(which, component, frame=frame, captured=captured)

            def union(a, b):
                # A complete branch can be padding. Carry its presence to
                # the parent rather than substituting an arbitrary point.
                x, present = a
                y, other = b
                if present is False:
                    return b
                if other is False:
                    return a
                value = combine(x, y)
                if present is not True:
                    value = X.where(present, value, y)
                if other is not True:
                    value = X.where(other, value, x)
                return value, True if present is True or other is True else X.logical_or(present, other)

            @cache
            def branch(h, authored, guide=None):
                current = (0., False)
                if authored:
                    lays_out = getattr(h, "LAYS_OUT", False)
                    if id(h) in carriers and not lays_out:
                        current = edge(h.node), True
                    # An independent selection has no alignment of its
                    # own. Retiring children should converge on the live
                    # bounds of its survivors, regardless of list order.
                    fading = []
                    for child in h.submobjects if lays_out else h._geometry_children():
                        child_box = branch(child, True)
                        if attachment and child_box[1] is not True:
                            fading.append(child)
                        else:
                            current = union(current, child_box)
                    fallback = current[0] if current[1] is True else guide
                    for child in fading:
                        current = union(current, branch(child, True, fallback))
                for index, version in enumerate(self._versions.get(id(h), ())):
                    if not version.drawings or then is not None and not then.found(version.play):
                        continue
                    drawn = (0., False)
                    pair = version.result
                    # A padded branch grows from the nearest enclosing
                    # stable sibling, not the coordinate system's origin.
                    reference = guide
                    if attachment:
                        reference = next((edge(p.node) for p in version.drawings
                                          if not p.faded_source and not p.faded_target), guide)
                    if pair is not None:
                        progress = pair.node.read("morph_progress")
                        bound = edge(pair.node)
                        if reference is not None and pair.faded_source != pair.faded_target:
                            weight = progress if pair.faded_source else 1. - progress
                            weight = X.maximum(0., X.minimum(1., weight))
                            bound = reference * (1. - weight) + bound * weight
                        drawn = bound, pair.contributes(progress)
                    for child in version.displayed:
                        drawn = union(drawn, branch(child, False, reference))
                    if not authored and index == 0:
                        # The parent gates its child's first version, but
                        # not later ones (even if the first was empty).
                        current = drawn
                    else:
                        start = started(version)
                        active = current[1] if current[1] is drawn[1] else X.where(start, drawn[1], current[1])
                        current = X.where(start, drawn[0], current[0]), active
                return current

            value, present = branch(role, True)
            return value if present is True else X.where(present, value, 0.)

        def leaf(e):
            if e.op != X.Op.Read or not isinstance(e.owner, RoleBox):
                return None
            r = e.owner
            return projection(r.group, r.channel.removesuffix("_box"), r.component, r.frame, r.attachment,
                              r.then, r.captured)

        replace_reads(core.root, leaf)
        if starts:
            parent = core.view_group if core.view_group is not None else core.root
            parent.add(*starts.values())

    def check_live(self):
        """Do not silently use the hidden source for channels that have no
        live role projection. Native box reads are resolved after framing."""
        from palladion.ir.schema_fb import PropertyId

        from .owners import _desc
        from .presence import _read_targets, _stated_exprs, _subtree
        from .view import _exprs

        compiler = self.compiler
        affected = {}
        for edge in compiler.owners.edges:
            # A plain group's live box has already reduced to reads of its
            # members. Manim morphs the source itself, so another group
            # reading that same member would see it move too.
            if edge.index is not None:
                for h in _family(edge.source):
                    if h.node is not None:
                        affected.setdefault(id(h.node), []).append(edge)
            if edge.owner.node is not None:  # e.g. the equation draws its parts
                affected.setdefault(id(edge.owner.node), []).append(edge)
        if not self._live_sources and not affected:
            return

        candidates, consumers = {}, {}
        frames = compiler.model_frames() or {}
        paints = (PropertyId.FillOpacity, PropertyId.StrokeOpacity, PropertyId.StrokeWidth,
                  PropertyId.FillColor, PropertyId.StrokeColor)

        def before(item, play):
            if item is None:
                return False
            if compiler.before(item, play):
                return True
            # The tree alone cannot order siblings under Parallel.
            a, b = frames.get(id(item)), frames.get(id(play))
            return a is not None and b is not None and a[1] <= b[0]

        def check(node, exprs, item=None):
            for read in _read_targets(exprs):
                if affected:
                    consumers.setdefault(id(read.node), []).append((node, item))
                    paint = read.channel == "property" and read.property in paints
                    if not read.captured and (paint or read.channel in ("anchor_box", "points_box")):
                        for edge in affected.get(id(read.node), ()):
                            if paint and read.node is edge.owner.node or item is edge.item:
                                continue  # list edits do not change the owner's own paint
                            if not before(item, edge.item):
                                candidates[id(node), id(edge)] = (node, edge, paint)
                if not read.captured and read.channel in ("anchor_box", "points_box"):
                    continue  # role boxes are rebound after framing; raw boxes keep their authored node
                for play in self._live_sources.get(id(read.node), ()):
                    if item is not None and (item is play or compiler.before(item, play)):
                        continue
                    raise NotImplementedError(
                        f"TRANSFORM_LIVE: a {read.channel} read of a source of {_site(play)} can outlive "
                        "its original drawing. Follow the animation's .morph handle instead.")

        nodes = _subtree(compiler.core.root)
        if (view := compiler.s.__dict__.get("_view")) is not None:
            nodes += _subtree(view)
        # What a replacement draws itself shows while it plays, and reads its two ends for that.
        drawn_by = {id(n): it for it in compiler.items if getattr(it, "_own_changes", None) is not None
                    for n in _subtree(it.morph.node)} | compiler.__dict__.get("_kept_for", {})
        for node in nodes:
            if node.parent is not None and node.parent.type_name == "MorphPoints":
                continue  # an invisible point or a copy the bake samples
            if node.casts is not None or node.parent is not None and node.parent.casts is not None:
                continue  # an object's shadow, which leaves with the drawing it reads
            check(node, _stated_exprs(node), drawn_by.get(id(node)))
            for clip in node.clips():
                fields = (clip.start, clip.end, clip.rate, clip.expr, clip.spring)
                check(node, _exprs(fields, []), compiler.item_of.get(id(clip.interval)))

        def gone(follower, play):
            # Presence retains removed nodes. A leaf may go before the
            # replacement yet still feed another, visible follower.
            stack, seen = [follower], set()
            while stack:
                node = stack.pop()
                if id(node) in seen:
                    continue
                seen.add(id(node))
                if node.parent is not compiler.core.root or node.children:
                    return False
                departure = compiler.__dict__.get("_tree_departures", {}).get(id(node))
                if not before(departure, play):
                    handle = next((h for h in compiler._reached if h.node is node), None)
                    if handle is None:
                        return False
                    listed = compiler.on_lists(handle)
                    if listed.stop is not None or not listed.spans or any(
                            span.off is None or not before(span.off.item, play) for span in listed.spans):
                        return False
                stack.extend(n for n, item in consumers.get(id(node), ()) if not before(item, play))
            return True

        for node, edge, paint in candidates.values():
            if gone(node, edge.item):
                continue
            if paint:
                raise NotImplementedError(
                    f"LIVE_OWNER: {_site(edge.item)} changes a member of {_desc(edge.owner)}. "
                    "Manim morphs the member's paint during the play. This live read keeps the original paint. "
                    "To use the final paint from the start, read the replacement target directly, "
                    "giving up the in-flight colour change.")
            raise NotImplementedError(
                f"LIVE_OWNER: {_site(edge.item)} changes the members of {_desc(edge.owner)}. "
                "In Manim a live follower tracks the moving member through the hand-over, "
                "then the changed list. This build keeps reading the original list. "
                "To follow the final members from the start instead, read a fresh Group of those members.")

    @contextmanager
    def authored_operands(self):
        """A membership query reads the score, not a partially projected plan."""
        planned = []
        try:
            for item, operands, subjects in reversed(self._bound):
                state = vars(item)
                planned.append((state, {k: state[k] for k in (*operands, "mobjects")}))
                state.update(operands, mobjects=subjects)
            yield
        finally:
            for state, saved in reversed(planned):
                state.update(saved)

    def restore_operands(self):
        for item, operands, subjects in reversed(self._bound):
            vars(item)["mobjects"] = subjects
            vars(item).update(operands)
        self._bound.clear()

    def close(self):
        self.restore_operands()
        for item, old in reversed(self._restore):
            vars(item).clear()
            vars(item).update(old)
        self._restore.clear()


def _operands(item):
    """Only operands consumed by this item. A group's children each have
    their own start, possibly after an earlier member of a Succession."""
    from .composition import AnimationGroup
    from .owners import _named

    if isinstance(item, AnimationGroup):
        yield from (h for h, _ in _named(item, AnimationGroup))
    else:
        yield from (h for h in item._handles() if isinstance(h, Mobject))
    if (source := item.__dict__.get("_copied_source")) is not None:
        yield source


def _can_prepare(item):
    from .composition import AnimationGroup, LaggedStart

    # A plain group's group= is a suspension operand, not a precomputed
    # family like LaggedStartMap's. Each member prepares its own operands.
    plain = type(item) in (AnimationGroup, LaggedStart) and item.group is not None
    return (plain or hasattr(item, "_replay_views") or getattr(item, "_can_defer", False)) and not getattr(
        item, "_requires_authored_family", False)


def stands_apart(h, item) -> bool:
    """Whether `item` may act member by member on `h`, a layout container whose items a morph
    changed: the container draws nothing, so each item faded, moved or turned with the others
    is the same picture. A key pose sets the slots of the items it was made with."""
    return getattr(h, "LAYS_OUT", False) and not getattr(item, "_layout_calls", None)


def can_project_slots(item):
    # A morph's drawing shell is already a presence operand. Do not
    # exchange it for new pairs after presence is indexed.
    from palladion.morph.morphing import Morphing

    return _can_prepare(item) and not isinstance(item, Morphing)


def slot_sources(root, replaced):
    """Only an enclosing collection can address a changed slot. Naming
    the original member directly still names that member."""
    return (m for m in _family(root) if m is not root and id(m) in replaced)


def at_script_cut(item, slots):
    """Re-record a leaf against the projected operands without changing
    the actual animation or registering the projection as a parent."""
    import copy

    from palladion.mobject.handle import settling
    from palladion.mobject.plain_reads import Off

    if not can_project_slots(item) or getattr(item, "_layout_calls", None):
        return item  # a key pose sets the slots of the items the layout was made with: the build refuses it
    views = {id(h): slots.view(h) for h in _operands(item)}
    if not any(id(v) != k for k, v in views.items()):
        return item
    with settling(), Off():
        local = copy.copy(item)
        replay = getattr(local, "_replay_views", None)
        if replay is not None:
            replay(views)
        vars(local)["mobjects"] = tuple(views.get(id(h), h) for h in item.mobjects)
        vars(local).update((k, views[id(v)]) for k, v in vars(item).items() if id(v) in views)
        return local


def prepare_items(items):
    """A group still prepares its introducers at hand-over. It must not
    silently use a prebuilt shape after its input is transformed."""
    from palladion.morph.transform import ReplacementTransform

    from .animation import Animation

    # A named member stays itself. Only an enclosing collection may
    # instead address a slot changed by a replacement.
    replaced = {id(it.mobject) for it in items if isinstance(it, ReplacementTransform)}
    sources = [h for it in items if (h := getattr(it, "_result_source", None)) is not None]
    touched = {id(m) for h in sources for m in _family(h)}

    def drawn_anew(m) -> bool:  # by itself, or among the members it had until a line changed them
        return id(m) in touched or any(id(x) in touched for x in vars(m).get("_stood", ()))

    for item in items:
        item.__dict__.pop("_deferred", None)
        if (touched or replaced) and isinstance(item, Animation) and getattr(item, "_result_source", None) is None:
            slots = replaced and can_project_slots(item)
            if any((touched and any(map(drawn_anew, _family(h)))) or
                   (slots and next(slot_sources(h, replaced), None) is not None) for h in _operands(item)):
                item._deferred = True
                if _can_prepare(item):
                    item.__dict__.pop("_prepared", None)
                    item.__dict__.pop("_framed", None)
                    continue
        item._prepare()
