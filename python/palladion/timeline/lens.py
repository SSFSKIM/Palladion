"""What an authored handle stands for when a timeline item begins (AD15).

There are two independent clocks. An owner's member list changes at play
clean-up (Owners); a Transform changes the meaning of its members at finish
(Compiler.before). Keep both keyed by identity, not by drawable node: an
empty collection can acquire drawables, and an object can be in two lists
when only one list is edited. Nothing here changes an authored handle.
"""

from __future__ import annotations

from dataclasses import dataclass

from palladion.mobject.collection import Group, VGroup
from palladion.mobject.handle import Mobject
from palladion.mobject.membership import members_now


@dataclass(frozen=True, eq=False)
class ResultRecord:
    transform: object
    index: int
    node: object
    handle: Mobject | None = None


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


@dataclass(frozen=True, eq=False)
class _Version:
    play: object
    view: Mobject
    children: tuple
    edits: int
    result: ResultRecord | None


class _Drawable(Mobject):
    _VECTOR = True


def _group(original, children):
    # A projection, not a newly authored group: do not register as a parent of
    # an original, which would change membership.follow on the next export.
    group = VGroup() if original._VECTOR else Group()
    group._submobjects = list(children)
    return group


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
        self._versions: dict[int, list[_Version]] = {}
        self._origins: dict[int, tuple] = {}
        self._strict: dict[int, list] = {}
        self._readers: dict[int, set] = {}
        self._permits: set[tuple[int, int]] = set()
        self._pending: dict[int, list] = {}
        self._published: set[int] = set()
        for item in compiler.items:
            source = getattr(item, "_result_source", None)
            if source is not None:
                for h in _family(source):
                    self._pending.setdefault(id(h), []).append(item)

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
            "the Transform first to use its result or second to use the original.")

    def _version(self, item, h):
        for play in self._pending.get(id(h), ()):
            if id(play) not in self._published and self._prior(item, play):
                raise RuntimeError(f"{_site(play)} has not given results before {_site(item)}")
        for version in reversed(self._versions.get(id(h), ())):
            if self._prior(item, version.play):
                return version
        return None

    def give(self, transform, tree, records):
        """Publish an aligned tree atomically, in the same preorder as its pairs.

        The alignment kernel reuses a handle when pushing or padding. The
        original identity belongs to the first occurrence, never to a copy
        (nor to the pushed drawable beneath its now point-free parent).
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
            children = tuple(build(k, copied) for k in branch.kids)
            if record is None:
                view = _group(old, children)
            else:
                view = record.handle if record.handle is not None else _Drawable(record.node)
                view._submobjects = list(children)
            origin = view if copied else original
            origins[id(view)] = (view, origin)
            held = self.compiler.owners.held(transform, origin)
            edits = len(held.edges) if held is not None else 0
            versions[id(origin)] = _Version(transform, view, children, edits, record)
            if not copied:
                before = members_now(old)
                if len(children) != len(before):
                    strict.extend(self._origin(k) for k in before)
            return view

        build(tree)
        if count != len(records):
            raise RuntimeError(f"{_site(transform)} gave {len(records)} results for {count} aligned drawables")
        for key, version in versions.items():
            self._versions.setdefault(key, []).append(version)
        for h in strict:
            self._strict.setdefault(id(h), []).append(transform)
        self._origins.update(origins)
        self._published.add(id(transform))
        self.compiler.__dict__.pop("_subject_ids", None)  # an earlier plan could not see these nodes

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
        via, answers, seen = {}, {}, set()

        def resolve(h):
            origin = self._origin(h)
            key = id(origin)
            if key in answers:
                return answers[key]
            if key in seen:
                raise RuntimeError("a cycle in a substituted family")
            seen.add(key)
            version = self._version(item, origin)
            base = origin if version is None else version.view
            if version is not None:
                via[id(version.play)] = version.play
            held = self.compiler.owners.held(item, origin, kind)
            old = tuple(members_now(base))
            children = old
            if held is not None and (version is None or len(held.edges) > version.edits):
                if origin.node is not None and held.changed:
                    raise NotImplementedError(
                        f"OWNER_REPLACED: {_site(item)} reads a changed owner with its own node. "
                        "Name a VGroup of the replacement target and the remaining members instead.")
                children = held.members
                via.update((id(e.item), e.item) for e in held.edges)
            now = tuple(resolve(k) for k in children)
            if len(old) == len(now) and all(a is b for a, b in zip(old, now)):
                view = base
            elif base.node is None:
                view = _group(base, now)
                self._origins[id(view)] = (view, origin)
            else:
                raise NotImplementedError(
                    f"TRANSFORM_OWNER: {_site(item)} reaches a changed member of {origin!r} "
                    "which has its own node. Transform the whole owner instead.")
            answers[key] = view
            seen.remove(key)
            return view

        tree = resolve(root)
        members = []
        for h in _family(tree):
            version = self._version(item, self._origin(h))
            members.append(Standing(h, h.node, None if version is None else version.result))
            if version is not None and version.result is not None:
                self._readers.setdefault(id(version.play), set()).add(item)
                self._permits.add((id(item), id(version.result.node)))
        return Stands(tree, tuple(members), tuple(tree.family_nodes()), tuple(via.values()))

    def view(self, item, handle, *, kind="start"):
        return self.at(item, handle, kind=kind).tree

    def possible_subjects(self, item):
        """A planning query, not a read through the lens.

        Lists are already known. A transform before another animation may
        still be pending in preorder. Include the authored node and results
        published so far; never force a later plan or grant writer access.
        """
        ids, seen = set(), set()
        stack = list(item.mobjects)
        while stack:
            h = stack.pop()
            if id(h) in seen:
                continue
            seen.add(id(h))
            if h.node is not None:
                ids.add(id(h.node))
            held = self.compiler.owners.held(item, h)
            stack.extend(held.members if held is not None else members_now(h))
            for v in self._versions.get(id(h), ()):
                if self.compiler.before(v.play, item):
                    stack.append(v.view)
        return ids

    def readers(self, transform):
        return frozenset(self._readers.get(id(transform), ()))

    def permits(self, item, node):
        """A member read grants no rights over a sibling, its parent, or
        another item held by the same group."""
        return (id(item), id(node)) in self._permits

    def prepare(self, item):
        """Finish an affected item's hand-over at its own point in preorder.

        Keep authoring identities for the list model. Only the preparation
        sees the substituted operands; its products, including any replayed
        chain, live until this compile unwinds.
        """
        from palladion.mobject.handle import setting_up, settling

        producer = getattr(item, "_result_source", None) is not None
        old = vars(item).copy()
        self._restore.append((item, old))
        if producer:
            # A wrapper is a shallow copy; pair buffers must be local too.
            item._nodes, item._marked, item._ghosts = [], [], {}
            return
        views = {id(h): self.view(item, h) for h in item._handles() if isinstance(h, Mobject)}
        if getattr(item, "_requires_authored_family", False):
            if any(id(v) != key for key, v in views.items()):
                raise NotImplementedError(
                    f"TRANSFORM_MATCHING_FAMILY: {_site(item)} builds its matches and copies before "
                    "the earlier transform's result is known. Use ReplacementTransform for "
                    "the earlier play and match its target instead.")
            return  # no substitution; retain the matches made at hand-over
        check = getattr(item, "_check_view_defaults", None)
        if check is not None:
            check(views[id(item.mobject)])
        with settling(), setting_up(item):
            replay = getattr(item, "_replay_views", None)
            if replay is not None:
                replay(views)
                return
            # A prepared copy (FadeTransform._copy) is itself among the
            # handles. Restore only rebound operands, not a fresh product
            # of _prepare: presence must introduce the copy the clips use.
            operands = {k: v for k, v in old.items() if id(v) in views and views[id(v)] is not v}
            try:
                item.mobjects = tuple(views.get(id(h), h) for h in old["mobjects"])
                for k, v in operands.items():
                    setattr(item, k, views[id(v)])
                item._prepare()
            finally:
                item.mobjects = old["mobjects"]
                vars(item).update(operands)

    def close(self):
        for item, old in reversed(self._restore):
            vars(item).clear()
            vars(item).update(old)
        self._restore.clear()


def prepare_items(items):
    """Decide which leaf preparations require a timeline point. Whole groups
    still prepare their introducers at hand-over, before planning begins."""
    from .animation import played
    from .scenelist import may_replace

    sources = [h for it in items if (h := getattr(it, "_result_source", None)) is not None]
    touched = {id(m) for h in sources for m in _family(h)}
    # A replacement can change the list that contains its source, and
    # every list searched along the way that holds its target. Neither
    # fact means an item on the individual member should be deferred.
    writes = [played(it) for it in items if may_replace(it)]
    slots = {id(h) for w in writes for h in (w.mobject, w.target_mobject)}

    def affected(h):
        return (id(h) in touched or
                (h.node is None and any(id(child) in slots for child in members_now(h))))

    for item in items:
        item.__dict__.pop("_deferred", None)
        if (touched or slots) and getattr(item, "_result_source", None) is None and (
                hasattr(item, "_replay_views") or getattr(item, "_can_defer", False)):
            if any(affected(m) for h in item._handles() if isinstance(h, Mobject) for m in _family(h)):
                if getattr(item, "_requires_authored_family", False):
                    item._prepare()  # declares the inner copies; validate substitution at plan
                else:
                    item.__dict__.pop("_prepared", None)
                    item.__dict__.pop("_framed", None)
                item._deferred = True
                continue
        item._prepare()
