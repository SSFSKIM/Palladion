"""The scene: its content, its narration and its timeline tree, compiled to the core
scene when it is handed over (C3 AD5, AD12; owner V3).

`Scene(fps, background=BLACK, frame_height=8.0, aspect=16/9)` lowers to the core
scene (`scene.core`). `scene.add(*mobjects)` puts nodes on screen from frame 0;
`scene.timeline` is the root of the timeline tree. `to_wire()` compiles the tree into
the core's intervals, groups, constraints, cues and clips, emits the wire, and leaves
the scene as it was, so it can be emitted again. The solve stays the build's.
"""

from __future__ import annotations

from fractions import Fraction
from pathlib import Path

from palladion.core import Node
from palladion.core import Scene as CoreScene
from palladion.core import timing as T
from palladion.expr import call_site
from palladion.theme.colors import BLACK, color
from palladion_materializer.formats import lock_dir_for

from .animation import Animation, Item, Parallel, Sequential, TimePoint

INT64_MAX = T.INT64_MAX


class Scene:
    def __init__(self, fps=60, *, background=BLACK, frame_height: float = 8.0, aspect=Fraction(16, 9),
                 key: str | None = None):
        self.core = CoreScene(fps, background=color(background), frame_height=frame_height, aspect=aspect,
                              key=key)
        self.timeline: Item | None = None
        self.narrations: list = []
        file, _ = call_site()
        # The scene's lock directory, read when a narration is declared (C6: `<stem>.lock/`
        # beside the scene's script); set it before `narrate` to read another.
        self.lock_dir = lock_dir_for(file) if file != "<unknown>" else Path("scene.lock")

    @property
    def root(self) -> Node:
        return self.core.root

    @property
    def frame_rate(self) -> Fraction:
        return self.core.frame_rate

    def add(self, *mobjects: Node) -> Scene:
        """Puts `mobjects` on screen from frame 0, painted in this order after what is there."""
        self.core.add(*mobjects)
        return self

    def narrate(self, asset_id: str, text: str, **spec):
        """Declares a speech request and returns its `Narration`, a timeline leaf."""
        from palladion.narration.narration import Narration

        if any(n.asset_id == asset_id for n in self.narrations):
            raise ValueError(f"narration {asset_id!r} is declared twice")
        n = Narration(self, asset_id, text, spec)
        self.narrations.append(n)
        return n

    @property
    def speech_requests(self) -> list[dict]:
        """The scene's speech requests, for the request manifest (C1 FD3)."""
        return [n.request for n in self.narrations]

    @property
    def unbound(self) -> list[str]:
        """Ids of the speech requests the lock directory does not bind."""
        return [n.asset_id for n in self.narrations if not n.bound]

    def to_wire(self) -> bytes:
        from palladion.narration.narration import UnboundSpeech

        if self.unbound:
            raise UnboundSpeech(self.unbound)
        journal = _Journal(self.core)
        try:
            _Compiler(self, journal).compile()
            return self.core.to_wire()
        finally:
            journal.restore()

    def write_wire(self, path) -> None:
        data = self.to_wire()
        tmp = Path(f"{path}.tmp")
        tmp.write_bytes(data)
        tmp.replace(path)


class _Journal:
    """What the compile changes, put back after the wire is written."""

    def __init__(self, core: CoreScene):
        self.core = core
        self.lists = {k: list(getattr(core, k)) for k in ("_intervals", "_constraints", "_cues")}
        self.grouped = set(core._grouped)
        self.timeline = core.timeline
        self.nodes: dict[int, tuple] = {}
        self.root_children = list(core.root.children)

    def touch(self, node: Node) -> None:
        if id(node) not in self.nodes:
            self.nodes[id(node)] = (node, list(node._clips), dict(node._props), node.parent)

    def restore(self) -> None:
        for k, v in self.lists.items():
            setattr(self.core, k, v)
        self.core._grouped = self.grouped
        self.core.timeline = self.timeline
        for node, clips, props, parent in self.nodes.values():
            node._clips, node._props, node.parent = clips, props, parent
        self.core.root.children = self.root_children


def _tween(node: Node, prop: str, **kw):
    # The core's tween is `Node.animate` until C1 renames it `Node.tween` (C3 AD1); it is
    # called through the class, so a handle's own `.animate` can never shadow it.
    return (getattr(Node, "tween", None) or Node.animate)(node, prop, **kw)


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
        iv = self.item(root)
        if self.pinned(root):
            iv = self.at(root, self.core.seq(self.hold(root), iv, label="hold"))
        self.core.timeline = iv
        for item, point in self.pins:
            self.at(item, self.core.constrain(self.point(point), self.intervals[id(item)].start, lo=0, hi=0,
                                              label=f"{type(item).__name__}.at"))

    @staticmethod
    def at(item: Item, made):
        """`made` (an interval or constraint the compile made for `item`) at the author's line of `item`."""
        made.site = item.site
        return made

    @staticmethod
    def pinned(item: Item) -> bool:
        return item._at is not None

    def hold(self, item: Item) -> T.Interval:
        """An implicit hold before `item`: free to be any length, at no cost."""
        return self.at(item, self.core.beat(0, min=0, max=T.Flicks(INT64_MAX), weight=0, label="hold"))

    def item(self, item: Item) -> T.Interval:
        if id(item) in self.intervals:
            raise ValueError(f"a {type(item).__name__} appears twice in the timeline")
        from palladion.narration.narration import Narration

        if isinstance(item, Sequential):
            iv = self.sequential(item)
        elif isinstance(item, Parallel):
            parts = []
            for c in item.items:
                ivc = self.item(c)
                parts.append(self.at(c, self.core.seq(self.hold(c), ivc, label="hold")) if self.pinned(c) else ivc)
            iv = self.core.par(*parts, label="Parallel")
        elif isinstance(item, Narration):
            iv = self.core.beat(T.Flicks(item.duration_flicks), label=item.asset_id)
        elif isinstance(item, Animation):
            iv = self.leaf(item)
        else:
            raise TypeError(f"{type(item).__name__} is not a timeline item")
        iv.site = item.site
        self.intervals[id(item)] = iv
        if self.pinned(item):
            self.pins.append((item, item._at))
        return iv

    def sequential(self, item: Sequential) -> T.Interval:
        # A child pinned with .at is preceded by a hold: the run of children since the
        # previous pin becomes a group of its own, which ends at the pin, so its elastic
        # content stretches first and its fixed content plays at its speed and holds
        # (K1.c: a group holds only after its children stretch). A pinned first child is
        # preceded by a free hold from the sequence's start.
        parts: list[T.Interval] = []
        run: list[T.Interval] = []
        for c in item.items:
            ivc = self.item(c)
            if self.pinned(c):
                if run:
                    parts.append(self.at(c, self.core.seq(*run, label="until pin")))
                else:
                    parts.append(self.hold(c))
                run = [ivc]
            else:
                run.append(ivc)
        parts.extend(run)
        return self.core.seq(*parts, label="Sequential")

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
            self.introduce(m, iv)
        a.emit(self, iv)
        return iv

    def point(self, p):
        from palladion.narration.narration import NarrationCue

        if isinstance(p, TimePoint):
            iv = self.intervals.get(id(p.item))
            if iv is None:
                raise ValueError(f"{p!r}: anchored to an item that is not in this scene's timeline")
            return iv.start if p.which == "start" else iv.end
        if isinstance(p, NarrationCue):
            n = p.narration
            t = T.to_flicks(n._at) + p.offset
            return self.cue(p.name, t)
        return self.cue(f"t={p}", T.to_flicks(p))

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
        node.visible = 0.0
        self.tween(node, "visible", start=1.0, to=1.0, during=interval)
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
