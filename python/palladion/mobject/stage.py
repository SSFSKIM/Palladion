"""`P.Stage`: a set beside the scene, which only views show (C7; package.fbs Space, docs/doperpowers/specs/2026-12-25-views.md).

It is a grouping owner: its node, a group at the root, holds what stands on it and is hidden, and says that it is a Space, so
that a view which sees it has it as an ordinary group. A camera that it is seen by stands on it too."""

from __future__ import annotations

from palladion.core import Group as GroupNode
from palladion.core import Node
from palladion.core.nodes import Space

from . import at_line
from .handle import Mobject, settling
from .membership import _OWNER, everything
from .owner import Owner

_ANY = [False]  # whether this process has a stage: a scene of none pays nothing


class _NoFrame:
    """In the place of a stage's 2D camera."""

    def __getattr__(self, name: str):
        raise NotImplementedError("a stage's camera has no `frame`: a view shows a part of what is drawn on a stage through a window that "
                                  "stands on it, and moves as that does: `window = P.Rectangle(width=4, height=2)`, "
                                  "`cell.add(window)`, `P.View(window, width=6)`")


class Stage(Owner):
    """A set of its own beside the scene: the inside of a cell, a second case, the same machine in another light. What stands on it
    is not in the scene's picture and gives it no light and no shadow; `P.View(cell)` shows it.

        cell = P.Stage(membrane, pores, lamp)                      # with lamps of its own, or else lit as the scene is
        inside = P.View(cell, width=5).to_corner(P.UR)             # as `cell.camera` sees it
        scene.add(leaf, inside)
        scene.play(pores.animate.shift(P.UP), cell.camera.animate.orbit(40 * P.DEGREES))

    What stands on it is an ordinary object: played, moved, lit and read as any is, on the scene's timeline. `cell.add(x)` puts a
    thing there, after a play from that line on, and `scene.play(P.FadeIn(x))` brings one in. `sky=` and `background=` are as a scene's, and this
    stage's alone; without a background it has the scene's.

    What is flat on it is drawn over it as a scene's words are, in the frame that a scene has. A window that stands on it,
    `cell.add(window)`, `P.View(window)`, shows a part of that larger."""

    RIGID = False
    _BOUNDARY_ANCHORS = False

    def __init__(self, *mobjects, camera=None, sky=None, background=None, key: str | None = None):
        from palladion.theme.colors import color
        from palladion.three_d.sky import sky_of

        node = GroupNode(key=key, type_name="Stage")
        node.space = Space(None if background is None else color(background))
        _ANY[0] = True
        self._camera = None
        super().__init__(node)
        if sky is not None:
            self.add(sky_of(sky))
        if camera is not None:
            self._see_by(camera)
        self.add(*mobjects)

    def add(self, *mobjects) -> Stage:
        at_line.stop(self)
        for m in mobjects:
            if isinstance(m, Stage) or isinstance(m, Mobject) and any(isinstance(x, Stage) for x in everything([m])):
                raise ValueError(f"{self!r}: a stage stands beside the scene, on no other: show {m!r} there by a view of it, "
                                 "`cell.add(P.View(other))`")
        return super().add(*mobjects)

    def remove(self, *mobjects) -> Stage:
        if mine := [m for m in mobjects if of(m) is self]:  # what stands elsewhere stays there
            at_line.stop(self)
            super().remove(*mine)
        return self

    def _line_item(self, name: str, args=(), kwargs=None):
        """After a play: what is put on it stands there from that line on, and what is taken off it up to there."""
        from palladion.animation.add import Add
        from palladion.animation.remove import Remove

        if name == "add" and args:
            new = [m for m in args if of(m) is not self]
            self.add(*args)
            made = Add(*args)
            made._structural = lambda: new  # on it for the whole film, and seen from here on
            return made
        return Remove(*(m for m in args if of(m) is self)) if name == "remove" else None

    @property
    def camera(self):
        """What it is seen by where a view names no other, as `scene.camera` is for the scene."""
        if self._camera is None:
            from palladion.three_d.camera import Camera

            self._see_by(Camera())
        return self._camera

    def _see_by(self, camera) -> None:
        from palladion.three_d.camera import Camera

        if not isinstance(camera, Camera):
            raise TypeError(f"P.Stage(camera=): a P.Camera, not {type(camera).__name__}")
        self._holds(camera)
        self._camera = camera

    def _holds(self, camera) -> None:
        """`camera` stands on it, so that the scene knows it for one of this stage's."""
        if not any(m is camera for m in self._submobjects):
            camera.frame = _NoFrame()
            with settling():  # nothing that is seen changes, so a play before this holds nothing against it
                Owner.add(self, camera)

    def set_z_index(self, z_index_value, family: bool = True):
        raise ValueError(f"set_z_index: {self!r} is a stage, which no picture has among its things: say it of the view that shows it, "
                         "or of what stands on it")

    def _cameras(self) -> list:
        from palladion.three_d.camera import Camera

        return [m for m in self._submobjects if isinstance(m, Camera)]

    def _deep(self) -> bool:
        """Whether something on it is seen by a camera."""
        from palladion.timeline.view import in_world

        return self._camera is not None or in_world(self.node, cameras=False) is not None


def of(m) -> Stage | None:
    """The stage that an object stands on, or None for the scene."""
    if not _ANY[0]:
        return None
    if isinstance(m, Stage):
        return m
    if isinstance(m, Node):
        return getattr(m, _OWNER, None)
    for x in everything([m]):
        n = (x._equation if vars(x).get("_lazy") else x).node  # a part stands where its equation does
        while n is not None:
            if isinstance(owner := getattr(n, _OWNER, None), Stage):
                return owner
            n = n.parent
    return None


def in_film(m, shown) -> Stage | None:
    """The stage that `m` stands on, where the film shows it: one of the objects `shown` is a view of it."""
    from .inset import View

    if (stage := of(m)) is None:
        return None
    return stage if any(isinstance(v, View) and v._stage() is stage for v in shown) else None


def used(scene, views: list) -> list[Stage]:
    """The stages that a scene has something to do with: seen by one of its `views`, or with something on them that is played."""
    if not _ANY[0]:
        return []
    out: list[Stage] = []
    for stage in (*(v._stage() for v in views), *(of(m) for m in scene._timeline_handles())):
        if stage is not None and not any(x is stage for x in out):
            out.append(stage)
    return out


def spaces(root: Node) -> list[Node]:
    """The nodes of the stages on the scene."""
    return [c for c in root.children if isinstance(c, GroupNode) and c.space is not None] if _ANY[0] else []


def hide(root: Node) -> None:
    """As the package has them: hidden, and nothing else."""
    for n in spaces(root):
        for name in n.stated_properties():
            if name != "visible":
                raise ValueError(f"internal: a stage's node states {name}")
        n.visible = 0.0


__all__ = ["Stage"]
