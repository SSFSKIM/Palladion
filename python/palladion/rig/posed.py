"""What a rig and a set of drawings share: named points to move and to follow, poses, and values that are theirs from when
something is first said of them.

**A `Posed` is a layer, and everything it does is an expression of its own values.** The author's moves change the values
(`ValueTracker`s it owns); its named points and its drawings follow. The expressions are made again when something new is
spoken of (`_settle`), before anything reads them."""

from __future__ import annotations

import weakref
from typing import Callable, Iterable, Mapping, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.mobject import stepping as _stepping
from palladion.mobject.copying import SHADOW, _copy_value
from palladion.mobject.handle import Mobject, _guard_edit, is_view, settling
from palladion.mobject.layer import Layer
from palladion.mobject.membership import about_to, one_edit
from palladion.mobject.stepping import CALL, TRACING
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold
from palladion.timeline.animation import Change

from .parts import as_it_goes
from .places import GROUND, Follow, is_place, is_rest
from .points import Place
from .pose import Controls, Pose, act
from .reads import Pair, all_captured, current_value, now, numbers, place_of, pose_known, taken
from .sheet import Laid, Nets, Sheet
from .skeleton import _list, _near

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


class Posable(Mobject):
    """What has controls (`_controls`) that poses speak of, each a value of its own from when something is first said of it. What it shows
    follows from them (`_write_out`); an act and `.animate` move the values."""

    #: What it keeps of what has been said of it, by the names of its attributes: a copy made after a play takes these of it, and
    #: their values as they then are.
    _KEPT: tuple = ("trackers", "_said")
    _SETS_VALUES = True  # what an `.animate` of it says may be of its values alone
    _unsettled = True
    #: How an act goes through its poses unless it says otherwise (`pose.act`).
    _ACTS = {"overlap": .06, "push": 1.0}

    def _on_its_way(self, act, state) -> frozenset:
        """What an act before this one is still about as this one begins, which `_ways_through` is told as `left`: an act is over with its last pose, and what it set going may
        come to rest after that."""
        return frozenset()

    def _change(self) -> dict:
        """How long the changes between the drawings of its parts take in an act that doesn't say it of that part, by the part's name: 0 where one takes
        another's place."""
        return {}

    def _speaks(self, controls: Controls) -> None:
        """Before it is made, which asks for its members."""
        self._controls = controls
        self._said: dict = {}  # a control's value, for those something has been said of

    @property
    def _itself(self) -> "Posable":
        """The object, of a view of it in an `.animate` chain: what it keeps is kept there."""
        return self.__dict__.get("_real", self)

    def _own(self, value: ValueTracker) -> ValueTracker:
        self.trackers = (*self.trackers, value)
        return value

    _relief = None  # how much higher it is, in light, at places of its drawing than its outline swelled: points x 2 to a number each

    def _copied_late(self, new: "Posable", memo: dict) -> None:
        """`new` was copied from the account of the film that the plays before this line keep, begun at the first of them: what
        has been said of this one since is this one's to tell. Its values are in `memo`, as they now are."""
        for name in self._KEPT:
            new.__dict__[name] = _copy_value(self.__dict__[name], memo)
        new._copied()

    def _before_edit(self, via: Mobject) -> None:
        """Asked before a line changes anything of it (`via`, what the line names; a view of it in an `.animate` chain changes
        nothing yet): after a play the line is a play of its own (`at_line`), and an updater can't make it."""
        if TRACING.traces or _IN_CALL and CALL.get() is not None:
            raise NotImplementedError(self._by_values(via))
        if is_view(via):
            about_to()  # before any of it is said, not at the first value that it makes for it
        else:
            _guard_edit(self._itself)

    def _by_values(self, via: Mobject) -> str:
        """Why an updater doesn't pose it, and what to write instead."""
        return (f"an updater can't pose {via.__dict__.get('_real', via)!r}: it goes by its values, not frame by frame. Say once what it follows: "
                f"{self._followed(via)}, with `v` a value that changes (`t.value`, `x.live.get_center()[0]`), or play `P.Act`; what an updater moves "
                "(a tracker, a dot) can be that value")

    def _followed(self, via: Mobject) -> str:
        """How a script has it follow something, for a message."""
        raise NotImplementedError

    def _settle(self) -> None:
        """Everything of it follows what has been said so far."""
        real = self._itself
        if real._unsettled:
            real._unsettled = False
            with settling():
                real._write_out()

    def _write_out(self) -> None:
        raise NotImplementedError

    def _hand_over(self) -> None:
        super()._hand_over()
        self._settle()
        self._outlined()

    def _outlined(self) -> None:
        """Has the outlines that it bends worked out, for who reads them and before a copy of it is made, which shares them."""

    def pose(self, says: Mapping | str | None = None, beside: Mapping | None = None, /, **more) -> Pose:
        return self._controls.pose(says, self._itself, beside, **more)

    @property
    def rest(self) -> Pose:
        """As it was drawn."""
        return Pose(self._controls.rest, self._controls, self._itself)

    def get_pose(self) -> Pose:
        """The pose at this line, every control in numbers."""
        return self._pose_of(dict.fromkeys((*self.rest, *self._all_said())))

    def _pose_of(self, controls) -> Pose:
        """What some of the controls are at this line."""
        at, all_said = self._at_rest, self._all_said()
        out, said = {c: at(c) for c in controls}, {c: v for c, v in all_said.items() if c in controls}
        if said:
            pose_known(self._itself)
            out |= dict(zip(said, now([current_value(v) for v in said.values()], "the pose").tolist()))
        return Pose(self._whole_pose(out), self._controls, self._itself)

    def _whole_pose(self, says: dict) -> dict:
        """The controls' values with those that follow from others."""
        return says

    def _all_said(self) -> dict:
        """The values of the controls that something has been said of."""
        return self._itself._said

    def set(self, **said):
        """Sets what any layer has, `visible`, `z_index`, `fill_color`. A name that isn't there is refused."""
        self._may_set(said)
        return super().set(**said)

    def _may_set(self, said: Iterable[str], controls: Iterable[str] = ()) -> None:
        """Refuses the names of what can't be set of it; `controls`: those of its values that `set` takes."""
        it, kind, c = self._itself, type(self._itself), self._controls
        has = lambda n: getattr(getattr(kind, n, None), "fset", None) is not None  # noqa: E731
        for n in said:
            if n in controls or has(n) or n in vars(it) and not n.startswith("_"):
                continue
            if callable(getattr(kind, f"set_{n}", None)):
                how = f"`set_{n}(...)` does"
            elif (posed := n.replace("_", " ")) in c.names():
                how = f"a pose does, `set_pose({{{posed!r}: ...}})`"
            else:
                how = _near(n, controls or c.names(), [k for k in dir(kind) if has(k)])
            raise KeyError(f"set({n}=...) changes nothing of {it!r}: {how}")

    def set_pose(self, pose: Pose | Mapping | str):
        """Goes to the pose; what it doesn't name stays. `girl.animate.set_pose(UP)` goes there over a time."""
        pose = pose if isinstance(pose, Pose) else self.pose(pose)
        self._mine(pose)
        return self._tell(pose)

    def _tell(self, says: Mapping):
        """Sets some of its controls, each to a number or to a value that it follows from here on."""
        self._before_edit(self)
        said, shoves = self._all_said(), tuple(getattr(self._itself, "_shoves", {}).values())
        for of in shoves:  # what goes along with a part of it has gone so far until now
            of.passes(())
        says = self._placed_whole(says if (named := getattr(self, "_on_its_sides", None)) is None else named(says))
        with one_edit():
            for c, v in says.items():
                if self._has(c) and (c in said or isinstance(v, X.Expr) or v != self._at_rest(c)):
                    self._edit(self, c, lambda _, v=v: v)
        if any(c[1] == "moves" for c in says):  # what it takes along from here on is known when its joints are written
            self._settle()
            shoves = tuple(getattr(self._itself, "_shoves", {}).values())
        for of in shoves:
            of.passes(())
        return self

    def _placed_whole(self, pose: Pose) -> Mapping:
        """The pose with all that follows from what it says for controls that it doesn't name."""
        return pose

    def _spelled(self, moments: list) -> list:
        """An act's poses at their moments with those that follow from one of them, a sigh's (`breath`)."""
        return moments

    # What an act asks of it.
    def _starts(self, poses: Sequence[Pose]) -> Pose:
        """Where it stands at this line, of all that an act of these poses may move."""
        hands = {c[0] for p in poses for c, v in p.items() if c[1] == "reach" and v}
        rests = {c[0] for p in poses for c in p if is_rest(c[1])}
        return self._pose_of(dict.fromkeys((*(c for p in poses for c in p), *(c for c in self._all_said() if c[0] in hands and is_place(c[1]) or c[0] in rests and is_rest(c[1])))))

    def _elsewhere(self, start: Pose, poses: Sequence[Pose]) -> Pose | None:
        """Where the script has come to the act and it stands elsewhere than at `start`: where it stands."""
        stands = self._starts(poses)
        return stands if any(abs(v - start.get(c, self._at_rest(c))) > 1e-9 for c, v in stands.items()) else None

    def _by_where(self, poses) -> bool:
        """Whether what these come to goes by where it stands when they do, more than by their goals."""
        return False

    def _ways_through(self, keys: Mapping[float, Pose], start: Pose, **how) -> dict:
        """Each control's way through the poses at their seconds (`pose.act`)."""
        return act(keys, start, **how)

    def _by_order(self) -> dict:
        """What an act keeps for `_ways_through` of when it is played beside others (`holding.When`)."""
        return {}

    def _bare(self, keys: dict) -> dict:
        """The poses of an act without what goes by what else the script does before it: those themselves where that is nothing."""
        return keys

    def _value_of(self, way, t) -> X.Expr | None:
        """What a way comes to at the second `t`, for one that says it as an expression."""
        return None

    def _round(self, name: str) -> tuple | None:
        """The place in the scene round which a hand goes in arcs; None for what hangs on no limb."""
        return None

    def _mine(self, pose: Pose) -> None:
        if pose.of is not self._controls:
            raise ValueError(f"the pose is another figure's: make it with this one's `pose({{...}})`, {self!r}")

    def _has(self, control) -> bool:
        """Whether the control has a value of its own, or what it says follows from the others."""
        return True

    def _at_rest(self, control) -> float:
        """What a control is before anything is said of it."""
        return self._controls.value_at_rest(control)

    def _may_have(self, control) -> None:
        """Raises where a control can't be said of it."""

    def _value(self, control) -> ValueTracker:
        """The value of a control, from the first time something is said of it."""
        self = self._itself
        got = self._said.get(control)
        if got is None:
            self._may_have(control)
            got = self._said[control] = self._own(ValueTracker(self._at_rest(control)))
            got.node._called = repr(self), " ".join(str(w) for w in (control[0], control[1] if isinstance(control[1], str) else control[1][-1]))
            self._unsettled = True
        return got

    def _seen(self, via: Mobject, t: ValueTracker) -> ValueTracker:
        """A value of it as an edit by `via` writes it: in a chain, the chain's view of it."""
        if not is_view(via):
            return t
        t.__dict__["_moves"] = True  # an animation moves it: an act's poses go by that (`acting.Act`)
        return via._vs.view(t)

    def _edit(self, via: Mobject, control, how) -> None:
        """Sets a control to `how(its value)`; `via` is the handle the author named, or its view in a chain."""
        self._before_edit(via)
        t = self._seen(via, self._value(control))
        if is_view(via):
            t.set_value(how(t.get_value()))
        else:
            t.set_value(how(fold(t.node.base("value")[0])) if not taken() else how(float(now([t.get_value()], "its value")[0])))


class Posed(Posable, Layer):
    """A layer with named points (`_places`) and controls (`_controls`)."""

    _KEPT = (*Posable._KEPT, "_hands", "_places")
    _TYPE = "Posed"
    _SAYS_ITS_SHAPE = True  # what it draws goes by its own values (`at_line`)

    #: Whether a side that was drawn as one curve bends much between its ends: then a script reads where it is by the columns that draw it (`parts.Bent.film`).
    _BENDS_FAR = False

    def _begin(self, controls: Controls) -> None:
        """Before the layer is made, which asks for its members."""
        self._speaks(controls)
        self._places: dict[str, Place] = {}
        #: A point's reach: how much, and its goals, each a place of the scene that follows something or None, its share, and the
        #: value that keeps a plain place.
        self._hands: dict[str, tuple] = {}
        self._nets = Nets()  # under what it bends

    def _made(self, key) -> GroupNode:
        node = GroupNode(key=key, type_name=self._TYPE)
        node.isolate = True
        return node

    def _swells(self, path) -> bool:
        """Whether a path of it is rounded by itself, in light, on the body it belongs to."""
        return True

    def _throws(self, path) -> bool:
        """Whether a path of it throws a shadow, in light. What throws none is a body by itself."""
        return True

    def _layer(self, path) -> Laid | None:
        """Of what is laid on one another on it and throws shadows there, in light: the layer that a path is of. None for what takes none and throws none."""
        return None

    def _overhang(self) -> float:
        """How high these layers lie over what they stand before, a head's chin over its neck, where they throw their outline."""
        return 0.0

    def _ridges(self, holds: Callable) -> list:
        """What stands out of its own drawing by itself and shades the rest of that, in light: each by places along it in the drawing, (x, y), how thick it is
        there, and how much higher than what the light has there. `holds`: whether that drawing covers a place, whatever is laid on it or lies behind."""
        return []

    def _lamp(self, how) -> Callable[[Sequence, bool], tuple] | None:
        """Where a lamp is for what is bent in the way `how` as that lay when it was drawn, if it is turned out of the plane it was drawn in; None where it is not. It is
        asked with where the lamp is now, or its direction where it is far, x, y and towards the viewer in the figure's own coordinates, and whether it is far, and
        gives that place and how much farther off it is than the lamp, by which a near one's reach is the larger."""
        return None

    def _side_of(self, how) -> object:
        """Which of several drawings that was, of something that turns: for each a lamp is at another place (`_lamp`)."""
        return None

    def _moved(self, path) -> np.ndarray | None:
        """How far each of the points a path was drawn by is now from there, in the path's own coordinates, where its place on the drawing does not say it
        (`_posed`); None where it does."""
        return None

    def _stuff(self, path) -> str | None:
        """What a path of it is, for light on it that isn't told: one of `light.STUFFS`."""
        return None

    # What bends the paths of it, for light and for paints on them (`sheet`).
    def _lies(self, how) -> tuple:
        """Of what is bent by `how` (`parts.Bent`): the body it belongs to, and the name of the way it is bent."""
        return how, how

    def _sheet(self, name) -> Sheet:
        raise NotImplementedError

    def _by_itself(self, how) -> Sequence | None:
        """None where what is bent by `how` goes as its sheet does to the last bit. What goes about so, or moves on what does, has here where it
        comes to in all that it does: a ring of places round it, as it lies on the sheet, for each of some poses of that. Empty: nobody knows."""
        return None

    def _bind(self) -> None:
        for j in self._places.values():
            j._rig = j._parents[id(self)] = j.node._figure = weakref.ref(self)

    def _as_it_goes(self, h, dst, src_side: tuple, dst_side: tuple) -> tuple:
        return as_it_goes(self, h, dst, src_side, dst_side)

    def _placed_members(self) -> list:
        return [*super()._placed_members(), *self.__dict__.get("_places", {}).values()]

    def _copied(self) -> None:
        super()._copied()
        if SHADOW[0]:  # it stands for the object where the script is, and what it says is read from the object's own values
            for j in self._places.values():
                j._parents[id(self)] = weakref.ref(self)
            return
        self._bind()
        self._unsettled = True

    # -- its pose ------------------------------------------------------------------------
    _goes: tuple = (0.0, 0.0)  # how far it has gone on its own feet

    def get_pose(self) -> Pose:
        """The pose at this line, every control in numbers, and of the hands that are at places where these are."""
        rest, said = self.rest, [c for c in self._all_said() if is_place(c[1]) and "has" not in (c[1], c[1][0]) and c[1] not in ("level", "tip x", "tip y")]
        points = [(n, on[1]) for n, on in said if on[0] == "on"]
        places = [*said, *((n, w) for n, what in said if what == "reach" for w in ("at x", "at y")), *((n, (w, p)) for n, p in points for w in ("by x", "by y"))]
        places += [c for c in self._all_said() if is_rest(c[1])]
        whole = self._pose_of(dict.fromkeys((*rest, *places)))
        return Pose({c: v for c, v in whole.items() if c in rest or whole.get((c[0], "rests" if is_rest(c[1]) else "reach"))}, self._controls, self._itself)

    def _placed_whole(self, pose: Pose) -> Mapping:
        """The pose with all that says where its hands are: on none of the points they have been on and it doesn't name."""
        hands = {c[0] for c, v in pose.items() if c[1] == "reach" and v}
        rests = {c[0] for c, v in pose.items() if c[1] == "rests" and v}
        return {**{c: 0.0 for c in self._all_said() if c[0] in hands and c[1][0] == "on" or c[0] in rests and (c[1][0] == "against" or c[1] == "moves")}, **pose}

    def _placing(self, name: str) -> tuple | None:
        """Where poses have a hand or a mark, in its own coordinates, and how much; None where none has said."""
        said = self._said
        if (name, "reach") not in said:
            return None

        def read(*what):
            c = name, what if len(what) > 1 else what[0]
            return said[c].node.read("value", 0) if c in said else 0.0

        to = plain = self._placed_at(name, None, (read("at x"), read("at y")), read)
        for on in (c[1][1] for c in said if c[0] == name and c[1][0] == "on"):
            there = self._placed_at(name, on, (read("by x", on), read("by y", on)), read)
            to = tuple(v + (b - a) * read("on", on) for v, a, b in zip(to, plain, there))  # the plain place has what the points leave of 1
        return to, read("reach")

    def _placed_at(self, name: str, on, by: tuple, read) -> tuple:
        """Where a hand that is put on something goes, in its own coordinates: so far `by` a point, or, `on` None, at that place of the scene."""
        if on is None:
            return self._told(name, self._inwards(by, captured=False, live=True))
        if on == GROUND:
            return self._stood(name, self._on_ground(name, tuple(a + b for a, b in zip(self._goes, by))))
        if isinstance(on, Follow):
            return self._told(name, self._inwards((on.point[0] + by[0], on.point[1] + by[1]), captured=False))
        node = self._places[on].node
        (x, y), (c, s) = (node.read("translation", i) for i in (0, 1)), self._way_of(on)
        return self._told(name, (x + c * by[0] - s * by[1], y + s * by[0] + c * by[1]))

    def _told(self, name: str, p) -> tuple:
        """A place that a point is told, for one that is posed otherwise than it is seen (`picture`)."""
        return p

    def _stood(self, name: str, p) -> tuple:
        """The same of a place on the ground under it."""
        return p

    def _gone_to(self, at) -> tuple:
        """Where another's hand goes that is put on one of its points."""
        return at.live.get_center()

    def _on_ground(self, name: str, at: tuple) -> tuple:
        """Where a foot is that is put at a place on the ground."""
        return at

    def _unknown(self, name):
        raise KeyError(f"{name!r} is none of its points; there are {_list(self._places)}")

    def _way_of(self, name: str) -> tuple:
        """The cosine and the sine of how what lies on one of its points is turned."""
        return 1.0, 0.0

    def _may_have(self, control) -> None:
        if control[1][0] == "against":
            self._face_to(control[0], control[1][1])
        elif control[1] == "reach":
            self._may_reach(control[0])
        elif control[1][0] == "on" and isinstance(control[1][1], str) and control[1][1] != GROUND:
            if control[1][1] not in self._places:
                self._unknown(control[1][1])
            self._may_be_on(control[0], control[1][1])

    def _may_be_on(self, name: str, on: str) -> None:
        """Raises where a point of it can't be put on another, which goes with it."""

    def _recorded(self, builder, changes: list) -> list:
        """`.animate.set_pose` of a hand at a place: one that was at none goes there from where its limb had it."""
        said = self._itself._said
        places = {id(t.node): c[0] for c, t in said.items() if is_place(c[1]) and c[1] != "reach"}
        for i, c in enumerate(changes):
            if name := places.get(id(c.node)):
                much = said[name, "reach"].node.read("value", 0, captured=True)
                changes[i] = Change(c.node, c.prop, lambda p, cur, end=c.destination, much=much: (X.where(much > 0.0, cur[0] + (end[0] - cur[0]) * builder.alpha(p), end[0]), 0.0),
                                    destination=c.destination)
        return changes

    # -- its named points ----------------------------------------------------------------
    def _rest(self, name: str) -> tuple[float, float]:
        """Where a point was drawn."""
        raise NotImplementedError

    def _hand(self, name: str) -> tuple:
        got = self._hands.get(name)
        if got is None:
            self._may_reach(name)
            got = self._hands[name] = self._own(ValueTracker(0.0)), []
            self._unsettled = True
        return got

    def _may_reach(self, name: str) -> None:
        """Raises where a point can't be put on another."""

    def _reach(self, via: Place, target) -> None:
        self._before_edit(via)
        much, goals = self._hand(via.name)
        p = target.get_center() if isinstance(target, Mobject) else as_point(target, "reach")
        share, there, at = self._own(ValueTracker(0.0)), None, None
        if any(isinstance(fold(v), X.Expr) and not all_captured(v) for v in p[:2]):  # it stays on what it has come to
            there = tuple(p[:2])
        else:
            at = self._own(Pair())
            self._seen(via, at).set_value(p)
        goals.append((there, share, at))
        self._unsettled = True
        self._seen(via, share).set_value(1.0)
        self._seen(via, much).set_value(1.0)

    def _release(self, via: Place) -> None:
        self._before_edit(via)
        much, _ = self._hand(via.name)
        self._seen(via, much).set_value(0.0)

    def _goals(self, name: str) -> list[tuple]:
        """What a point reaches for, one goal after another: where, in its own coordinates as they stand on every frame, and
        its share."""
        return [(self._told(name, self._inwards(there or tuple(at.node.read("value", i) for i in (0, 1)), captured=False)), share.node.read("value", 0))
                for there, share, at in self._hands[name][1]]

    def _reached(self, name: str, at: Sequence) -> tuple:
        """A point that stands at `at`, where poses have it and on what it reaches for, by how much it does."""
        if (put := self._placing(name)) is not None:
            to, much = put
            at = tuple(a + (b - a) * much for a, b in zip(at, to))
        if name not in self._hands:
            return tuple(at)
        much, to = self._hands[name][0].node.read("value", 0), self._rest(name)
        for there, share in self._goals(name):  # each over those before it
            to = tuple(a + (b - a) * share for a, b in zip(to, there))
        return tuple(a + (b - a) * much for a, b in zip(at, to))

    def _turned(self, name: str, captured: bool) -> tuple:
        """The cosine and the sine by which what a mark is on is turned: 1 and 0 where it is on nothing that turns."""
        return 1.0, 0.0

    def _shift_mark(self, via: Place, v) -> None:
        """Moves a mark by a way of the scene, told in what it is on as that is turned."""
        self._before_edit(via)
        captured = is_view(via)
        live = any(isinstance(fold(k), X.Expr) for k in v[:2])
        dx, dy = (a - b for a, b in zip(self._inwards(v, captured), self._inwards((0.0, 0.0), captured, live)))
        self._settle()
        c, s = self._turned(via.name, captured)
        size = c * c + s * s
        for k, by in (("x", (c * dx + s * dy) / size), ("y", (c * dy - s * dx) / size)):
            self._edit(via, (via.name, k), lambda at, by=by: at + by)

    def _inwards(self, p, captured: bool, live: bool = False) -> tuple:
        """A point of the scene in its own coordinates: a plain one as it stands where it is said, or as the animation that
        says it begins; one that follows something, or a `live` one, on every frame."""
        live = live or any(isinstance(fold(v), X.Expr) for v in p[:2])
        if not (live or captured):
            from palladion.mobject.membership import scene_affine

            M, t = place_of(self, "where the figure stands")
            above = scene_affine(self)
            if above is not None:
                A, b = above
                M, t = np.asarray(A, float)[:2, :2] @ M, np.asarray(A, float)[:2, :2] @ t + numbers(b[:2], "where the figure stands")
            return tuple(np.linalg.solve(M, np.asarray(p[:2], float) - t))
        a, b, c, d, x, y = (self.node.read_world(i, captured=captured) for i in (0, 1, 4, 5, 12, 13))
        dx, dy, det = p[0] - x, p[1] - y, a * d - b * c
        return (d * dx - c * dy) / det, (a * dy - b * dx) / det
