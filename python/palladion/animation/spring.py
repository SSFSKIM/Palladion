"""`SpringTo`: a node's translation follows a target with spring dynamics (C3 AD12).

The core's spring clip on translation, a stateful domain baked at build. Its length
is elastic by default: at least one second, stretching to a pinned successor; the
spring keeps the value it reached when its interval ends. It introduces nothing: its
subject is on screen already (`scene.add`, or an animation that introduces it).

A handle that is one node springs that node's translation to the target (AD12). A
collection, or a handle whose members have nodes of their own, moves every member by
one shared displacement, the spring of the collection's centre as it stands when the
spring starts (AD2: one about-point for all), so that the centre arrives at the target.
The engine bakes a spring's target without reads (`cpp/eval/src/bake.cpp`, the target's
program; `validate.cpp`'s `refuse_spring_reads`), so a member's own target, its start
plus the centre's displacement to the target, cannot be written as that node's spring.
What is written instead is the same motion by linearity: one spring of a number from 0
to 1 (a tracker of this compile, which nothing else reads), with the spring's stiffness,
damping and mass and a zero start velocity, and on each moved node a clip of its
translation, its value at the start plus `(target - centre) · s`, the centre read when
the spring starts (a captured read, AD7) and `s` the number's spring read live. A
spring is linear in its start and target, and so is the bake's integration and its
playback between samples, so each member moves exactly as its own spring to its own
target would, up to rounding, and the centre as one node sprung from it. The target is
constant numbers there (a product with a target that moves is not a spring toward it);
the tracker is keyed `<key>.spring` when the animation is keyed.

A node that a collection's spring moves cannot also be sprung alone in the same scene:
the build bakes a spring only on a translation track that reads no other node, and a
collection's clip reads its number. That is refused once the clips are written
(`_check`). Spring it as a collection both times (`SpringTo(VGroup(a), ...)`), which
starts from where the earlier spring left it and, like every spring here, from rest.

A member drawn inside an owner moves through its owner's frame, as the direct forms do
(`_direct.Frame`): its clip adds the displacement taken into the owner's coordinates as
they stand when the spring starts. Where the owner (or one above it) moves while the
spring plays, its motion would be added on top and the centre would not arrive at the
target: that is refused once the clips are written (`_check`), where a writer of the
owner's transform beside the spring, or a transform that follows an expression, says
it can (a change of its paint alone moves nothing; `compiler.may_change_during` is the
pre-filter). A handle that is one such node is refused: its translation is in its owner's
coordinates, and a spring's target is baked without reads, so the target cannot be
taken there; the collection of it, with a target of constant numbers, brings its centre
to the target.

The family, the frames and the centre are set up at the hand-over (`_base.HandOver`),
not when the spring is written: a family is live.

A node that follows a value in place, or that one turns or sizes about another point, has no
number to spring from: it is sprung as a collection, whose move is added to what the value does,
then and later, as a group's `.animate.move_to` is.
"""

from __future__ import annotations

import numbers

from palladion.mobject.frame import is_live
from palladion.mobject.handle import own_nodes
from palladion.theme import constants as C
from palladion.timeline.animation import Animation, Change, moved
from palladion.timeline.mapped import swings

from . import _direct as D
from ._base import HandOver
from .indication import child_key


class SpringTo(HandOver, Animation):
    _mapped_props = ("translation",)

    def __init__(self, mobject, target, *, stiffness: float, damping: float, mass: float = 1.0,
                 run_time=(1.0, None), key: str | None = None):
        super().__init__(mobject, run_time=run_time, key=key)
        target = tuple(target)
        if len(target) == 2:
            target = (*target, 0.0)
        if len(target) != 3:
            raise ValueError(f"SpringTo: a target is a point of 2 or 3 numbers, got {len(target)}")
        self.target = target
        self.stiffness, self.damping, self.mass = stiffness, damping, mass

    def _set_up(self) -> dict:
        """For one node, nothing; for a collection, the nodes the shared displacement
        moves, each with its frame, and the centre read when the spring starts."""
        h = self.mobjects[0]
        where = "" if self.site is None else f" (the SpringTo at {self.site[0]}:{self.site[1]})"
        if h.node is not None and len(own_nodes([h], "SpringTo")) == 1:
            ((node, _, _, frame),) = D.placed(h, "SpringTo")
            from palladion.mobject.vmobject import VMobject

            group = "VGroup" if isinstance(h, VMobject) else "Group"
            if is_live(*node.base("translation")) or swings(node):
                raise NotImplementedError(
                    f"SpringTo of {h!r}{where}, whose place follows a value, and a spring on one node starts from "
                    f"a number. Spring the collection of it, `SpringTo({group}(x), target)`, which brings its centre to "
                    "the target and goes on with the value from there")
            if frame is not D.ROOT:
                raise NotImplementedError(
                    f"SpringTo of {h!r}{where}, a node drawn inside an owner: its translation is in the owner's "
                    "coordinates, and a spring's target is baked without reads, so a target in the scene's cannot be "
                    f"taken there. Spring the collection of it, `SpringTo({group}(m), target)` with a target of "
                    "constant numbers, which brings its centre to the target, or spring the owner")
            return {}
        if not all(isinstance(c, numbers.Real) for c in self.target):
            raise NotImplementedError(
                f"SpringTo of {h!r}{where} takes a target of constant numbers: a collection moves by one spring's "
                "response from 0 to 1 times the displacement from its centre to the target, and that product is a "
                "spring toward the target only while the target holds still. Give the target as numbers, or spring "
                "a single node")
        nodes = D.placed(h, "SpringTo")
        if not nodes:
            raise ValueError(f"SpringTo of {h!r}{where}: it has nothing to move, no member with a node of its own")
        chain = h.animate
        chain.site = self.site
        return {"centre": D.captured_point(chain, h, C.ORIGIN), "nodes": [(n, f) for n, _, _, f in nodes]}

    def _plan(self, compiler) -> None:
        """A collection's member drawn inside an owner that may move while the spring
        plays is kept for the check (`compiler.may_change_during`, the pre-filter)."""
        self._inside_moving = [node for node, frame in (self._ready() or {}).get("nodes", ())
                               if frame is not D.ROOT and compiler.may_change_during(node.parent, self)]

    def _check(self, compiler) -> None:
        """A node sprung alone and moved by a collection's spring in one scene is refused:
        the build bakes a spring only on a track that reads no other node, and the
        collection's clip reads its number. A collection's member drawn inside an owner
        whose transform can change while the spring plays is refused (a writer of it
        beside the spring, or one that follows an expression; paint moves nothing): its
        clip adds the displacement in the owner's coordinates as they stand when the
        spring starts, and the owner's motion would be added on top. So is one inside an
        owner a clip may collapse (`_direct.uncollapsed`, as the direct forms)."""
        super()._check(compiler)
        D.uncollapsed(self, compiler)
        for inside in self.__dict__.get("_inside_moving", ()):
            moving = D.owner_moving(compiler, inside, self)
            if moving is not None:
                raise NotImplementedError(
                    f"SpringTo at {self.site[0]}:{self.site[1]} moves {self.mobjects[0]!r}, whose member is drawn "
                    f"inside {moving[0].type_name}, which may move while it plays ({moving[1]}): the member moves in "
                    "its owner's coordinates as they stand when the spring starts, so the owner's motion would carry "
                    "the centre away from the target. Move the owner before or after the spring, or take the member "
                    "out of the owner")
        made = self._ready()
        nodes = [self.mobjects[0].node] if not made else [n for n, _ in made["nodes"]]
        for node in nodes:
            for w in compiler.writers(node, "translation"):
                if w is self or not isinstance(w, SpringTo) or bool(w._ready()) == bool(made):
                    continue
                alone, collection = (self, w) if not made else (w, self)
                raise NotImplementedError(
                    f"{node.type_name}" + (f" {node.key!r}" if node.key else "") + f" is sprung alone (the SpringTo at "
                    f"{alone.site[0]}:{alone.site[1]}) and moved by a collection's spring (the SpringTo at "
                    f"{collection.site[0]}:{collection.site[1]}), whose clip reads that spring's number: the build "
                    "bakes a spring only on a track that reads no other node. Spring it as a collection both times "
                    "(`SpringTo(VGroup(a), ...)`), which starts from where the earlier spring left it")

    def emit(self, compiler, interval) -> None:
        made = self._ready()
        spring = dict(stiffness=self.stiffness, damping=self.damping, mass=self.mass)
        if not made:
            compiler.spring(self.mobjects[0].node, "translation", target=self.target, during=interval, **spring)
            return
        from palladion.core import Tracker

        share = Tracker(key=child_key(self.key, "spring"))  # the spring's progress, 0 to 1: nothing else reads it
        share.found_at_build = True  # and nothing changes it later: what it has moved follows nothing by it
        compiler.spring(share, "value", target=(1.0, 0.0), during=interval, **spring)
        s = share.read("value", 0)
        d = [t - c for t, c in zip(self.target, made["centre"], strict=True)]
        changes = [Change(node, "translation", lambda p, cur, local=frame.vector(d): tuple(
            c + x * s for c, x in zip(cur, local, strict=True))) for node, frame in made["nodes"]]
        self._moved = moved(changes)
        for c in changes:
            compiler.change(c, interval)
