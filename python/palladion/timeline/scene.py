"""The scene: its content, its narration and its timeline tree, compiled to the core
scene when it is handed over (C3 AD5, AD12; owner V3).

`Scene(fps, background=BLACK, frame_height=8.0, aspect=16/9)` (the current theme's,
when not given) lowers to the core scene (`scene.core`). `scene.add(*mobjects)` puts
handles' nodes on screen from frame 0; `scene.timeline` is the root of the timeline tree. `to_wire()` compiles the tree into
the core's intervals, groups, constraints, cues and clips, emits the wire, and leaves
the scene as it was, so it can be emitted again. The solve stays the build's.
"""

from __future__ import annotations

import os
import tempfile
from fractions import Fraction
from pathlib import Path

from palladion.core import Node
from palladion.core import Scene as CoreScene
from palladion.expr import call_site
from palladion.theme.colors import color
from palladion.theme.default import current_theme

from .animation import Item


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
        self._timeline: Item | None = None
        self.narrations: list = []
        self._handles: list = []  # what `add` was given, in Manim's order of `scene.mobjects`
        self._placed: set[int] = set()  # the root's children those handles put there
        file, _ = call_site()
        # The scene's lock directory, read when a narration is declared (C6: `<stem>.lock/`
        # beside the scene's script); set it before `narrate` to read another.
        self.lock_dir = Path(file).with_name(Path(file).stem + ".lock") if file != "<unknown>" else Path("scene.lock")
        # Where a bound narration's audio must be (C6's local store); set it before `narrate`.
        # The materializer is imported only by a scene that narrates, so core-only callers
        # of `palladion` need nothing beyond `python/` on their path.
        self._blob_store = None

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
    def timeline(self) -> Item | None:
        """The root of the timeline tree. Its handles' bases are the timeline's once it is
        set: an edit of one after that raises BASE_EDIT_AFTER_TIMELINE."""
        return self._timeline

    @timeline.setter
    def timeline(self, item) -> None:
        if item is not None and not isinstance(item, Item):
            raise TypeError(f"scene.timeline is a Sequential, Parallel or animation, not {type(item).__name__}")
        self._timeline = item
        if item is not None:
            from .animation import _take_tree

            _take_tree(item)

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
        old = self._handles
        self._handles = [h for h in old if not any(h is m for m in mobjects)] + list(mobjects)
        try:
            self._sync_root()
        except BaseException:
            self._handles = old
            raise
        return self

    def _sync_root(self) -> None:
        from palladion.mobject.membership import settle

        self._placed = settle(self._handles, root=self.core.root, placed=self._placed, also=self._timeline_handles(),
                              what="Scene.add")

    def _timeline_handles(self) -> list:
        return [m for it in self._timeline_items() for m in it._handles()]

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
        from palladion.narration.narration import UnboundSpeech

        unbound = [n for n in self.narrations if not n.bound]
        if unbound:
            raise UnboundSpeech(unbound)
        self._hand_over()
        from .compile import wire

        return wire(self)

    def _hand_over(self) -> None:
        """Settles the scene's tree (every owner's members and the root's children, from
        the handles as they stand now), then what a handle leaves until it is needed (a
        typeset node's centring on its ink box), for every handle the scene was given
        or the timeline names."""
        from palladion.mobject.handle import settling
        from palladion.mobject.membership import reachable

        with settling():
            on_scene = frozenset(id(h) for h in reachable(list(self._handles)))
            for item in self._timeline_items():
                adopt = getattr(item, "_adopt", None)
                if adopt is not None:
                    adopt(on_scene)
            self._sync_root()
            for m in reachable(list(self._handles) + self._timeline_handles()):
                m._hand_over()

    def _timeline_items(self) -> list:
        out, items = [], [self.timeline] if self.timeline is not None else []
        while items:
            it = items.pop()
            out.append(it)
            items.extend(getattr(it, "items", ()))
            items.extend(getattr(it, "animations", ()))
        return out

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


__all__ = ["Scene"]
