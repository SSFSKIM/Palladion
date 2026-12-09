"""The scene: its content, its narration and its timeline tree, compiled to the core
scene when it is handed over (C3 AD5, AD12; owner V3).

`Scene(fps, background=BLACK, frame_height=8.0, aspect=16/9)` (the current theme's,
when not given) lowers to the core scene (`scene.core`). `scene.add(*mobjects)` puts
handles' nodes on screen from frame 0; `scene.timeline` is the root of the timeline tree. `to_wire()` compiles the tree into
the core's intervals, groups, constraints, cues and clips, emits the wire, and leaves
the scene as it was, so it can be emitted again. The solve stays the build's.

`Scene.remove` and `Scene.replace` are ported from `manim/scene/scene.py` of Manim CE
0.20.1 (MIT: the licences of 3Blue1Brown and of the Manim Community developers,
MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file). Changed from
Manim's code: they edit the handles the scene was given and settle its root, as one
edit that changes nothing when it fails; one renderer, so no OpenGL branch or
foreground list; and `remove` keeps an owner, taking what is removed out of its
family, where Manim dissolves a group.
"""

from __future__ import annotations

import os
import tempfile
from fractions import Fraction
from pathlib import Path

from palladion.compat import idioms
from palladion.core import Node
from palladion.core import Scene as CoreScene
from palladion.core import timing as T
from palladion.expr import call_site
from palladion.theme.colors import color
from palladion.theme.default import current_theme

from .animation import Animation, Item, Parallel, Sequential, TimePoint

INT64_MAX = T.INT64_MAX


class Scene:
    def __init__(self, fps=60, *, background=None, frame_height: float | None = None, aspect=None,
                 key: str | None = None):
        """`background`, `frame_height` and `aspect` not given are the current theme's
        (in the default theme BLACK, 8.0 and 16:9). The frame is the theme's, which
        placement reads (`to_edge`, ...): a frame given here must be the theme's, and
        another one is refused, naming how to set it on the theme."""
        theme = current_theme()
        theme_aspect = Fraction(theme.pixel_width, theme.pixel_height)
        if frame_height is not None and float(frame_height) != theme.frame_height:
            raise ValueError(f"Scene(frame_height={frame_height}): the frame is the theme's, which placement reads, "
                             f"and the current theme's is {theme.frame_height}: set it there first, "
                             f"set_theme(dataclasses.replace(current_theme(), frame_height={frame_height}))")
        if aspect is not None and abs(float(aspect) - float(theme_aspect)) > 1e-12 * float(theme_aspect):
            raise ValueError(f"Scene(aspect={aspect}): the frame is the theme's, which placement reads, and the "
                             f"current theme's aspect is {theme.pixel_width}:{theme.pixel_height}: set it there "
                             "first, set_theme(dataclasses.replace(current_theme(), pixel_width=..., "
                             "pixel_height=...))")
        background = theme.background if background is None else background
        frame_height = theme.frame_height
        aspect = theme_aspect
        self.core = CoreScene(fps, background=color(background), frame_height=frame_height, aspect=aspect,
                              key=key)
        self.timeline: Item | None = None
        self.narrations: list = []
        self._handles: list = []  # what `add` was given, in Manim's order of `scene.mobjects`
        self._placed: set[int] = set()  # the root's children those handles put there
        file, _ = call_site()
        # The scene's lock directory, read when a narration is declared (C6: `<stem>.lock/`
        # beside the scene's script); set it before `narrate` to read another.
        self._lock_read = False
        self.lock_dir = Path(file).with_name(Path(file).stem + ".lock") if file != "<unknown>" else Path("scene.lock")
        self._dir = Path(file).absolute().parent if file != "<unknown>" else Path.cwd()  # where lock paths are named from
        # Where a bound narration's audio must be (C6's local store); set it before `narrate`.
        # The materializer is imported only by a scene that narrates, so core-only callers
        # of `palladion` need nothing beyond `python/` on their path.
        self._blob_store = None

    @property
    def lock_dir(self):
        return self._lock_dir

    @lock_dir.setter
    def lock_dir(self, value) -> None:
        """Fixed once a narration has read it: every narration of a scene reads one lock
        directory, the one the runner checks (another directory set again after is refused
        at its line; the same one again is not a change)."""
        if self._lock_read:
            if os.path.realpath(value) == os.path.realpath(self._lock_dir):
                return  # the directory the narrations read, as they named it
            raise ValueError(f"scene.lock_dir = {os.fspath(value)!r}: a narration of this scene has read its lock "
                             f"directory, {os.fspath(self._lock_dir)!r}; every narration of a scene reads one: set "
                             "lock_dir before the first narrate")
        self._lock_dir = value

    def _lock_dir_read(self):
        """The lock directory, for a narration: fixed from now on, as an absolute path (a
        later change of the working directory does not move it)."""
        if not self._lock_read:
            self._lock_dir, self._lock_read = Path(self._lock_dir).absolute(), True  # `..` kept: looked up as written
        return self._lock_dir

    @property
    def blob_store(self):
        if self._blob_store is None:
            from palladion_materializer.blobstore.local import BlobStore

            self._blob_store = BlobStore.default()
        return self._blob_store

    @blob_store.setter
    def blob_store(self, store) -> None:
        self._blob_store = store

    @property
    def root(self) -> Node:
        return self.core.root

    @property
    def frame_rate(self) -> Fraction:
        return self.core.frame_rate

    def add(self, *mobjects) -> Scene:
        """Puts `mobjects` (each with its family; a collection's members) on screen from
        frame 0, painted in this order after what is there; a handle added again moves
        to the top, as in Manim. The scene keeps the handles, so its root's children
        follow their families (`expand`): now, and again at the hand-over."""
        from palladion.mobject.handle import family_nodes

        family_nodes(mobjects, "Scene.add")  # handles only, at the author's line
        return self._edit([h for h in self._handles if not any(h is m for m in mobjects)] + list(mobjects),
                          "Scene.add")

    def remove(self, *mobjects) -> Scene:
        """Takes `mobjects` and their families off, as Manim's `restructure_mobjects`
        does: a collection whose family holds one of them is dissolved into its other
        members, in its place. An owner is not dissolved (its node draws its members):
        it stays, and what is removed leaves its family (ported from Manim CE 0.20.1,
        `scene/scene.py`; licences and notice beside this file)."""
        gone = {id(f) for m in mobjects for f in m.get_family()}
        edits: list = []

        def take_out(owner) -> None:
            """Prunes the surviving graph's links to what is removed, following only links
            that survive, so a removed branch (reached through any alias) stays whole and
            reusable."""
            seen, stack = set(), [owner]
            while stack:
                h = stack.pop()
                if id(h) in seen:
                    continue
                seen.add(id(h))
                if any(id(m) in gone for m in h.submobjects):
                    edits.append((h, h.submobjects))
                stack.extend(m for m in h.submobjects if id(m) not in gone)

        def keep(handles) -> list:
            out = []
            for h in handles:
                if id(h) in gone:
                    continue
                if not any(id(f) in gone for f in h.get_family()):
                    out.append(h)
                elif h._owns_members():
                    take_out(h)
                    out.append(h)
                else:
                    out.extend(keep(h.submobjects))
            return out

        handles = keep(self._handles)
        new_members = [(h, [m for m in old if id(m) not in gone]) for h, old in edits]
        return self._edit(handles, "Scene.remove", new_members)

    def replace(self, old_mobject, new_mobject) -> None:
        """Puts `new_mobject` where `old_mobject` is: in the scene's order, or inside
        the first handle (breadth first) whose members hold it, which changes that
        handle's members as in Manim (ported from Manim CE 0.20.1, `scene/scene.py`;
        licences and notice beside this file). Nothing changes when it fails."""
        if old_mobject is None or new_mobject is None:
            raise ValueError("Specified mobjects cannot be None")
        if old_mobject is new_mobject:
            return
        handles = [h for h in self._handles if h is not new_mobject]
        for i, h in enumerate(handles):
            if h is old_mobject:
                handles[i] = new_mobject
                self._edit(handles, "Scene.replace")
                return
        layer = handles
        while layer:
            for h in layer:
                members = h.submobjects
                for i, m in enumerate(members):
                    if m is old_mobject:
                        self._edit(handles, "Scene.replace", [(h, members[:i] + [new_mobject] + members[i + 1:])])
                        return
            layer = [m for h in layer for m in h.submobjects]
        raise ValueError(f"Could not find {old_mobject} in scene")

    def clear(self) -> Scene:
        """Takes everything off the scene."""
        return self._edit([], "Scene.clear")

    def _edit(self, handles: list, what: str, members=()) -> Scene:
        """One edit of the scene: the handles' members (`members`, pairs of a handle and
        its new members) and the scene's own handles, applied together or not at all."""
        old_handles, done = self._handles, []
        try:
            for h, new in members:
                done.append((h, h.submobjects))
                h.submobjects = new
            self._handles = handles
            self._sync_root(what)
        except BaseException:
            self._handles = old_handles
            for h, old in reversed(done):
                h.submobjects = old
            raise
        return self

    def _sync_root(self, what: str = "Scene.add") -> None:
        from palladion.mobject.membership import settle

        self._placed = settle(self._handles, root=self.core.root, placed=self._placed, also=self._timeline_handles(),
                              what=what)

    def _timeline_handles(self) -> list:
        out, items = [], [self.timeline] if self.timeline is not None else []
        while items:
            it = items.pop()
            out.extend(getattr(it, "mobjects", ()))
            items.extend(getattr(it, "items", ()))
        return out

    def narrate(self, asset_id: str, text: str, *, key: str | None = None, **spec):
        """Declares a speech request (`spec` is the provider's: voice, model, ...) and
        returns its `Narration`, a timeline leaf. `key` labels it in the scene and is not
        part of the request."""
        from palladion.narration.narration import Narration

        if any(n.asset_id == asset_id for n in self.narrations):
            raise ValueError(f"narration {asset_id!r} is declared twice")
        n = Narration(self, asset_id, text, spec, key=key)
        self.narrations.append(n)
        return n

    @property
    def speech_requests(self) -> list[dict]:
        """The scene's speech requests, for the request manifest (C1 FD3)."""
        return [n.request for n in self.narrations]

    @property
    def unbound(self) -> list[str]:
        """Ids of the speech requests the lock directory does not bind, or binds to a
        blob that is not honoured (C6-D7: approval and local blob)."""
        return [n.asset_id for n in self.narrations if not n.bound]

    def to_wire(self) -> bytes:
        from palladion.narration.narration import MalformedLockEntry, UnboundSpeech

        # A Manim scene class handed over with its body in `construct`, empty: nothing added
        # and no timeline (a scene whose own code ran `construct` and added content is content).
        idioms.hook_in_use(self, "Scene", unless=lambda cls: (self.timeline is not None or bool(self._handles)
                                                              or bool(self.core.root.children)))
        malformed = [n for n in self.narrations if n.malformed is not None]
        if malformed:
            raise MalformedLockEntry(malformed)
        unbound = [n for n in self.narrations if not n.bound]
        if unbound:
            raise UnboundSpeech(unbound)
        self._hand_over()
        journal = _Journal(self.core)
        try:
            _Compiler(self, journal).compile()
            return self.core.to_wire()
        finally:
            journal.restore()

    def _hand_over(self) -> None:
        """Settles the scene's tree (every owner's members and the root's children, from
        the handles as they stand now), then what a handle leaves until it is needed (a
        typeset node's centring on its ink box), for every handle the scene was given
        or the timeline names."""
        from palladion.mobject.membership import reachable

        self._sync_root()
        for m in reachable(list(self._handles) + self._timeline_handles()):
            m._hand_over()

    def write_wire(self, path) -> None:
        data = self.to_wire()
        fd, tmp = tempfile.mkstemp(prefix=Path(path).name + ".", suffix=".tmp", dir=Path(path).parent)
        try:
            with os.fdopen(fd, "wb") as f:
                f.write(data)
            os.replace(tmp, path)
        except BaseException:
            Path(tmp).unlink(missing_ok=True)
            raise


# Manim's `play`, `wait`, scene updaters and the rest of its stateful scene: each raises
# MANIM_IDIOM, naming the timeline form (compat/).
idioms.install(Scene, "Scene")


class _Journal:
    """What the compile changes, put back in place after the wire is written, so a
    caller holding any of these collections sees them as they were."""

    def __init__(self, core: CoreScene):
        self.core = core
        self.lists = [(getattr(core, k), list(getattr(core, k)))
                      for k in ("_intervals", "_constraints", "_cues", "_narrations")]
        self.blobs = (core._blobs, dict(core._blobs))
        self.lists.append((core.root.children, list(core.root.children)))
        self.grouped = set(core._grouped)
        self.timeline = core.timeline
        self.nodes: dict[int, tuple] = {}

    def touch(self, node: Node) -> None:
        if id(node) not in self.nodes:
            self.nodes[id(node)] = (node, list(node._clips), dict(node._props), node.parent)

    def restore(self) -> None:
        for live, saved in self.lists:
            live[:] = saved
        live, saved = self.blobs
        live.clear()
        live.update(saved)
        self.core._grouped.clear()
        self.core._grouped.update(self.grouped)
        self.core.timeline = self.timeline
        for node, clips, props, parent in self.nodes.values():
            node._clips[:] = clips
            node._props.clear()
            node._props.update(props)
            node.parent = parent


def _name(n: Node) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _earlier(a: tuple, b: tuple, node: Node) -> bool:
    """Whether the leaf at path `a` runs before the one at `b`; refused where a Parallel
    leaves their order to the solve."""
    for (ga, ka), (gb, kb) in zip(a, b):
        if ka != kb:
            if isinstance(ga, Parallel):
                raise ValueError(f"{_name(node)} could be introduced first by either of two parallel animations: "
                                 "add it with scene.add, or introduce it once")
            return ka < kb
    return False


def _tween(node: Node, prop: str, **kw):
    return Node.tween(node, prop, **kw)


class _Compiler:
    def __init__(self, scene: Scene, journal: _Journal):
        self.s, self.core, self.j = scene, scene.core, journal
        self.intervals: dict[int, T.Interval] = {}
        self.pins: list[tuple[Item, object]] = []
        self.cues: dict[tuple, T.Cue] = {}
        self.present: set[int] = set()
        stack = list(self.core.root.children)
        while stack:
            n = stack.pop()
            self.present.add(id(n))
            stack.extend(n.children)

    # -- time ----------------------------------------------------------------
    def compile(self) -> None:
        root = self.s.timeline
        if root is None:
            return
        if not isinstance(root, Item):
            raise TypeError(f"scene.timeline is a Sequential, Parallel or animation, not {type(root).__name__}")
        self.introductions(root)
        iv = self.item(root)
        if self.pinned(root):
            iv = self.at(root, self.core.seq(self.hold(root), iv, label="hold"))
        self.core.timeline = iv
        for item, point in self.pins:
            anchor, offset = self.point(point)
            self.at(item, self.core.constrain(anchor, self.intervals[id(item)].start, lo=offset, hi=offset,
                                              label=f"{type(item).__name__}.at"))

    @staticmethod
    def at(item: Item, made):
        """`made` (an interval or constraint the compile made for `item`) at the author's line of `item`."""
        made.site = item.site
        return made

    def introductions(self, root: Item) -> None:
        """Finds, for each node no `scene.add` put on screen, the animation that introduces it
        first. Children of a Sequential run in order; those of a Parallel have no order the
        compile can know before the solve, so a node two of them could each introduce first
        is refused until presence is placed in solved time (AD5's presence and paint slots)."""
        first: dict[int, tuple] = {}

        def walk(it: Item, path: tuple) -> None:
            if isinstance(it, (Sequential, Parallel)):
                for k, c in enumerate(it.items):
                    walk(c, path + ((it, k),))
            elif isinstance(it, Animation):
                for top in it.introduces():
                    stack = [top]  # introducing a node puts its whole subtree on screen
                    while stack:
                        n = stack.pop()
                        stack.extend(n.children)
                        if id(n) in self.present:
                            continue
                        if id(n) not in first or _earlier(path, first[id(n)][1], n):
                            first[id(n)] = (it, path)

        walk(root, ())
        self.first = {k: v[0] for k, v in first.items()}

    @staticmethod
    def pinned(item: Item) -> bool:
        return item._at is not None

    def hold(self, item: Item) -> T.Interval:
        """The implicit hold before a pinned `item`. Pinned at a cue or a time, it is an
        empty group, all of whose length is a group's hold, so the solve stretches elastic
        content anywhere before it first (K1.c ranks holds above weighted deviations).
        Pinned to another item's start or end, it is a free wait: the pin follows that item,
        and charging the wait as a hold would pull on the item's own length."""
        if isinstance(item._at, TimePoint):
            return self.at(item, self.core.beat(0, min=0, max=T.Flicks(INT64_MAX), weight=0, label="hold"))
        return self.at(item, self.core.seq(label="hold"))

    def item(self, item: Item) -> T.Interval:
        if id(item) in self.intervals:
            raise ValueError(f"a {type(item).__name__} appears twice in the timeline")
        from palladion.narration.narration import Narration

        if isinstance(item, Sequential):
            parts = []
            for c in item.items:
                ivc = self.item(c)
                if self.pinned(c):
                    parts.append(self.hold(c))
                parts.append(ivc)
            iv = self.core.seq(*parts, label="Sequential")
        elif isinstance(item, Parallel):
            parts = []
            for c in item.items:
                ivc = self.item(c)
                parts.append(self.at(c, self.core.seq(self.hold(c), ivc, label="hold")) if self.pinned(c) else ivc)
            iv = self.core.par(*parts, label="Parallel")
        elif isinstance(item, Narration):
            self.own(item)
            e = item.entry
            if e is None:
                from palladion.narration.narration import UnboundSpeech

                raise UnboundSpeech([item])
            iv = self.core.narration(e["blob"].removeprefix("sha256:"), size=e["size"],
                                     duration_flicks=e["media"]["duration_flicks"], key=item.key,
                                     label=item.key or item.asset_id)
        elif isinstance(item, Animation):
            iv = self.leaf(item)
        else:
            raise TypeError(f"{type(item).__name__} is not a timeline item")
        iv.site = item.site
        self.intervals[id(item)] = iv
        if self.pinned(item):
            self.pins.append((item, item._at))
        return iv

    def leaf(self, a: Animation) -> T.Interval:
        label = a.key or type(a).__name__
        if a.length[0] == "fixed":
            iv = self.core.beat(a.length[1], label=label)
        else:
            _, lo, hi = a.length
            iv = self.core.beat(lo, min=lo, max=T.Flicks(INT64_MAX) if hi is None else hi, weight=a.weight,
                                label=label)
        self.current = a
        for m in a.introduces():
            if self.first.get(id(m)) is a:
                self.introduce(m, iv)
        a.emit(self, iv)
        for m in a.subjects():
            if not self.on_screen(m):
                raise ValueError(f"{type(a).__name__} acts on {_name(m)}, which is never on screen: add it with "
                                 "scene.add, or introduce it first (FadeIn, ...)")
        return iv

    def on_screen(self, node: Node) -> bool:
        return id(node) in self.present or id(node) in self.first

    def own(self, narration):
        if narration.scene is not self.s:
            raise ValueError(f"narration {narration.asset_id!r} belongs to another scene: declare it with this "
                             "scene's narrate()")
        return narration

    def point(self, p):
        """The anchor a pin is written from and its offset in Flicks."""
        from palladion.narration.narration import NarrationCue

        if isinstance(p, TimePoint):
            iv = self.intervals.get(id(p.item))
            if iv is None:
                raise ValueError(f"{p!r}: anchored to an item that is not in this scene's timeline")
            return (iv.start if p.which == "start" else iv.end), T.Flicks(0)
        if isinstance(p, NarrationCue):
            n = self.own(p.narration)
            if id(n) not in self.intervals:
                raise ValueError(f"{p!r}: narration {n.asset_id!r} is not in this scene's timeline; add it, "
                                 "so the speech plays where its words are cued")
            # The word's offset on the frame grid, by the core's one rounding rule: the solve
            # never rounds a hard bound, so a fractional frame here would be GRID_INFEASIBLE.
            return self.intervals[id(n)].start, self.core.frame_offset(p.offset)
        return self.cue(f"t={p}", T.to_flicks(p)), T.Flicks(0)

    def cue(self, name: str, flicks: int) -> T.Cue:
        key = (name, flicks)
        if key not in self.cues:
            self.cues[key] = self.core.cue(name, T.Flicks(flicks))
        return self.cues[key]

    # -- content ---------------------------------------------------------------
    def node(self, node: Node) -> Node:
        """A node a clip is about to be written on, journaled so the scene is left as it was."""
        self.j.touch(node)
        return node

    def introduce(self, node: Node, interval: T.Interval) -> None:
        """Puts `node` on screen from the start of `interval` (AD5's presence): a node no
        `scene.add` put there joins the scene's root, hidden until then."""
        if id(node) in self.present:
            return
        if node.parent is not None:
            raise ValueError(f"{node.type_name} is inside a {node.parent.type_name} that is not in the scene: "
                             "add its container to the scene")
        self.node(node)
        self.core.root.add(node)
        # Presence is a constant step to 1 at the introduction. A constant authored base is
        # ANDed into it (exact); an authored expression is M3's live presence's to combine.
        authored = node.visible
        step = authored if isinstance(authored, float) else 1.0
        node.visible = 0.0
        self.tween(node, "visible", start=step, to=step, during=interval)
        stack = [node]
        while stack:
            n = stack.pop()
            self.present.add(id(n))
            stack.extend(n.children)

    def tween(self, node: Node, prop: str, **kw):
        """A tween on `node` for the animation being compiled, at its author's line."""
        return self.at(self.current, _tween(self.node(node), prop, **kw))

    def spring(self, node: Node, prop: str, **kw):
        return self.at(self.current, Node.spring(self.node(node), prop, **kw))


__all__ = ["Scene"]
