"""Manim's composition of animations (C3 AD5; owner V3): `AnimationGroup`, `LaggedStart`,
`LaggedStartMap` and `Succession`.

Ported from `manim/animation/composition.py` of Manim CE 0.20.1 (MIT: the licences of
3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; what changed is below): the members'
timings (`build_animations_with_timings`), the group's run time (`init_run_time`), its
progress through its rate function (`interpolate`), and the defaults as executed (a
`LaggedStartMap` gives its keywords to its members, not to itself).

On the native timeline a plain group whose members never overlap (lag at least one)
is a Succession with waits for any gaps. Instant edits at an ordinary parallel start
have their own intervals too. Both use the solver's release and capture order. The
remaining overlapping or remapped groups share one clip per channel and their
members capture at the group's start; two writers cannot share such a clip.
"""

from __future__ import annotations

import copy
import math
from dataclasses import replace
from fractions import Fraction

from palladion import expr as X
from palladion.core.nodes import one_frame
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear

from .animation import TRANSFORM, Animation, Change, Wait, played, refuse_passage


class LiveMemberRefused(DiagnosticError, NotImplementedError):
    """A member of an animation group that reads live state outside the group's whole
    window (MANIM_FORM_UNSUPPORTED), at the member's line."""


def _written(a) -> str:
    """How a refusal spells an animation as the author wrote it: `mob.animate...` for an
    `.animate` chain, the call for a line after a play, else its class with its arguments elided."""
    if (line := vars(a).get("_written_as")) is not None:
        return line
    name = type(a).__name__
    return "mob.animate..." if name == "AnimationBuilder" else f"{name}(...)"


def _called(a) -> str:
    """The name of the animation's class, or the call for a line after a play."""
    return vars(a).get("_written_as") or type(a).__name__


DEFAULT_LAGGED_START_LAG_RATIO = 0.05


def _flatten(animations) -> list:
    """Manim's `flatten_iterable_parameters`: an iterable among the arguments gives its items."""
    out = []
    for a in animations:
        if isinstance(a, Animation):
            out.append(a)
        elif isinstance(a, (list, tuple)) or (hasattr(a, "__iter__") and not isinstance(a, (str, bytes))):
            out.extend(a)
        else:
            out.append(a)
    return out


_KEPT = {"_native", "_clocks", "_exact_float"}  # what a group has worked out of itself


class AnimationGroup(Animation):
    """Plays its members as one animation: member k starts at Σ run_time[j] · lag_ratio
    over the members before it, in the group's own time, which the group's rate function
    maps its progress onto. Its run time is the latest member end unless given.
    Expressions stay live by default. Set suspend_mobject_updating=True to hold
    the group's subjects, or set it on individual animations to hold just theirs."""

    def __init__(self, *animations, group=None, run_time=None, rate_func=linear, lag_ratio: float = 0,
                 key: str | None = None, suspend_mobject_updating: bool | None = None):
        if suspend_mobject_updating is not None:
            if isinstance(self, Succession):
                raise TypeError("Succession: set suspend_mobject_updating on each member to hold it over its own clip")
            self.suspend_mobject_updating = suspend_mobject_updating
        anims = _flatten(animations)
        for a in anims:
            if not isinstance(a, Animation):
                refuse_passage(a)
                raise TypeError(f"{type(self).__name__} plays animations, not {type(a).__name__}: a Sequential or a "
                                "Parallel is a group of the timeline, and an animation group holds animations")
        self.animations = anims
        for a in anims:
            if a.length[0] != "fixed":
                raise ValueError(f"{type(self).__name__}: {type(a).__name__}'s run_time is elastic, and a member of "
                                 "an animation group has a fixed length: put elastic content in a Sequential")
        self.group = group
        self._build_timings(lag_ratio)
        if run_time is None:  # Manim's init_run_time
            run_time = self.max_end_time
        super().__init__(*self._mobjects(), run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new.animations = [a._copy_tree(made) for a in self.animations]
        new.timings = list(self.timings)
        return new

    def _mobjects(self) -> list:
        out = []
        for a in self.animations:
            for m in a.mobjects:
                if not any(m is x for x in out):
                    out.append(m)
        return out

    def _native_intervals(self):
        """Give member boundaries to the same interval compiler that handles
        explicit Successions. A shared progress clip cannot recapture at a
        hand-off, release a remover there, or apply an instant before the
        other members take their start state. Never edit the authored score.
        One for a group as it stands, for the script's walk and every compile.
        """
        of, was, group = vars(self).get("_native", (None, {}, None))
        said = {k: v for k, v in vars(self).items() if k not in _KEPT}
        if of is not self or said.keys() != was.keys() or was["animations"] != self.animations or any(
                v is not was[k] for k, v in said.items() if k != "animations"):
            group = self._made_native()
            said["animations"] = list(self.animations)  # one of them may be put in another's place (`played_again`)
            self.__dict__["_native"] = self, said, None if group is self else group
        return group or self

    def _made_native(self):
        if type(self) not in (AnimationGroup, LaggedStart, LaggedStartMap) or len(self.animations) < 2:
            return self
        # Updater and Do items have no playback interval. Their placement
        # check needs the authored container to give the root-only remedy.
        if any(getattr(a, "_no_play", False) for a in self.animations):
            return self
        if self.lag_ratio >= 1:
            # Clip-only hooks already own intervals and explicitly choose
            # between those and the enclosing clock (including subframes).
            if all(a._writes_own_clips() and type(a).changes is Animation.changes for a in self.animations):
                return self
            if self.length[0] != "fixed":
                raise NotImplementedError(
                    f"{type(self).__name__}: use a Sequential for an elastic group with separate member intervals")
            if self.__dict__.get("suspend_mobject_updating"):
                raise NotImplementedError(
                    f"{type(self).__name__} cannot hold across separate clips: set "
                    "suspend_mobject_updating=True on each member to hold it over its own clip instead")
            members = []
            end = 0
            for a, (start, stop) in zip(self.animations, self.timings, strict=True):
                if start > end:
                    gap = Wait(run_time=start - end, key=None)
                    gap.site = self.site
                    members.append(gap)
                members.append(a)
                end = stop
            group = Succession(*members, group=self.group, run_time=self.run_time,
                               rate_func=self.rate_func, lag_ratio=1, key=self.key)
            group._at, group._until, group.site = self._at, self._until, self.site
            for flag in ("introducer", "remover", "_authored_args"):
                if flag in vars(self):
                    setattr(group, flag, vars(self)[flag])
        elif self._linear() and self.length[0] == "fixed" and self.lag_ratio == 0 and any(
                a.run_time == 0 and not isinstance(a, Succession) for a in self.animations):
            group = copy.copy(self)
            for name in ("_play_site", *_KEPT):
                vars(group).pop(name, None)
            group.animations = []
            for a in self.animations:
                if a.run_time == 0 and not isinstance(a, Succession):
                    step = Succession(a, run_time=0, rate_func=linear, lag_ratio=1)
                    step.site = a.site
                    step._native_step = True
                    a = step
                group.animations.append(a)
        else:
            return self
        group._copy_of = self
        group._native_beat = True
        return group

    def _build_timings(self, lag_ratio) -> None:
        """Manim's `build_animations_with_timings`: (start, end) of each member in the
        group's own time, exactly (fractions when the run times are)."""
        run_times = [_exact(a.run_time) for a in self.animations]
        lag = _exact(lag_ratio)
        starts, t = [], 0
        for i, r in enumerate(run_times):
            starts.append(t)
            t = t + r * lag
        self.timings = [(s, s + r) for s, r in zip(starts, run_times, strict=True)]
        self.max_end_time = max((e for _, e in self.timings), default=0)

    # -- presence: at the group's start and end (Manim's _setup_scene, clean_up_from_scene)
    def introduces(self):
        return [m for a in self.animations for m in a.introduces()]

    def introduces_at_end(self):
        return [p for a in self.animations for p in a.introduces_at_end()]

    def removes(self):
        return [m for a in self.animations for m in a.removes()]

    def replaces(self):
        return [p for a in self.animations for p in a.replaces()]

    def places(self):
        return [p for a in self.animations for p in a.places()]

    def _handles(self) -> list:
        return [m for a in self.animations for m in a._handles()]

    def _played(self) -> list:
        """The members as the compile plays them (`played`: a wrapper's stand-in)."""
        return [played(a) for a in self.animations]

    def _groupable(self) -> bool:
        return all(a._groupable() for a in self._played() if not isinstance(a, Succession))

    def _expression_hold_roots(self) -> list:
        # No implicit hold from a group. A member's deliberate hold covers the
        # group's clip, except in Succession, where each member has its own clip.
        if self.__dict__.get("suspend_mobject_updating"):
            if any(isinstance(a, Succession) for a, _, _ in self._branches()):
                raise NotImplementedError(
                    f"{type(self).__name__} cannot hold across a Succession's separate clips: "
                    "set suspend_mobject_updating=True on each member to hold it over its own clip instead")
            return self._suspends_nodes()
        return [n for a in self._played() if not isinstance(a, Succession) for n in a._expression_hold_roots()]

    def _suspends_nodes(self) -> list:
        """The whole group's nodes (Manim's `AnimationGroup.begin` suspends its group):
        each member's own answer and the families of the members' handles, or with
        `group=` that group; with suspension off, the members' own. A `Succession` among the
        members at any depth is left out: its members are their own leaves, each
        suspending from its start to its hand-off."""
        from palladion.mobject.handle import family_nodes

        own = [n for a in self._played() if not isinstance(a, Succession) for n in a._suspends_nodes()]
        if not self.suspend_mobject_updating:
            return own
        if self.group is not None:
            return own + family_nodes([self.group], type(self).__name__)
        return own + family_nodes(_unsequenced(self), type(self).__name__)

    def _branches(self) -> list:
        """Every member this group plays on an interval of its own, through nested lagged
        groups, with its start and end in this group's own time: `(member, start, end)`.
        A `Succession` makes intervals of its own, and a member that writes clips of its
        own (`Animation._write_clips`, a warp; a nested group's own included) writes them
        on its own interval; the compile places both at their lag. A nested group retimed
        uniformly (a linear rate, a run time other than its members') scales its members'
        windows; a Succession inside one is refused (it runs at its own length). Nothing
        here may drop one."""
        out = []
        for (start, end), a in zip(self.timings, self._played(), strict=True):
            if isinstance(a, Succession):
                out.append((a, start, end))
                continue
            if isinstance(a, AnimationGroup):
                inner = a._branches()
                if inner:
                    k = _exact(a.run_time) / a.max_end_time if a.max_end_time else Fraction(0)
                    if not a._linear() or (k != 1 and _has_sequence(inner)):
                        raise NotImplementedError(
                            f"a Succession, or a member that writes clips of its own, inside a {type(a).__name__} "
                            "whose rate function is not linear (or a Succession inside one whose run time is not "
                            "its members') is left to Manim's frame sampling, which V5 registers: give that group "
                            "a linear rate (and, around a Succession, its members' run time)")
                    out.extend((x, start + s * k, start + e * k) for x, s, e in inner)
            if a._writes_own_clips():
                out.append((a, start, end))
        return out

    def branch_frames(self, frame_flicks: int, found: list, *, frames: int | None = None) -> tuple[int, list]:
        """What the group plays on intervals of its own, `found` (`_branches`), on the frame grid: how many frames the group's clock has, and
        `(member, first, end)`, the frames of it at which each begins and is over. `frames`: that many, where the whole group is one interval that
        the solve has given so many. Otherwise a `Succession` in it lasts as long as its own clock."""
        from palladion.core import timing as T

        f = frame_flicks
        if frames is not None:
            total = T.to_flicks(self.max_end_time)

            def at(t):
                return (2 * T.to_flicks(t) * frames + total) // (2 * total) if total else 0

            spans = []
            for a, s, e in found:
                if isinstance(a, Succession):
                    # An independent sequence owns its rounded duration. Only
                    # branches reaching the enclosing end follow its pin;
                    # rounding a longer sibling must not retime shorter ones.
                    start = min(frames, (2 * T.to_flicks(s) + f) // (2 * f))
                    end = frames if total and T.to_flicks(e) == total else min(frames, start + (2 * T.to_flicks(a.run_time) + f) // (2 * f))
                    spans.append((a, start, end))
                else:
                    spans.append((a, at(s), at(e)))  # a clip on the shared clock
            return frames, spans
        M, R = Fraction(self.max_end_time), Fraction(self.run_time)
        N = (2 * T.to_flicks(R) + f) // (2 * f)

        def frame_at(x) -> int:  # a time of the group's own, as a frame of its clock
            return min(N, (2 * T.to_flicks(Fraction(x) / M * R) + f) // (2 * f)) if M else 0

        spans = []
        for a, s, e in found:
            if isinstance(a, Succession):
                offset = float(s) / float(M) * float(R) if M else 0.0
                start = (2 * T.to_flicks(offset) + f) // (2 * f)
                spans.append((a, start, start + a.clock(f)[0]))
            else:
                spans.append((a, frame_at(s), frame_at(e)))
        return N, spans

    def share_at(self, t) -> float:
        """The share of the group's run time after which its own time first reaches `t`; the plain share where its rate gives no numbers that grow."""
        M = float(self.max_end_time)
        if not M:
            return 0.0
        share = min(max(float(t) / M, 0.0), 1.0)
        if self._linear():
            return share
        try:
            got = [float(self.rate_func(i / 256)) for i in range(257)]
        except (TypeError, ValueError, ZeroDivisionError):
            return share
        if any(b < a for a, b in zip(got, got[1:])):
            return share
        k = next((i for i, v in enumerate(got) if v >= share - 1e-9), 256)
        return 0.0 if not k else (k - 1 + min(max((share - got[k - 1]) / ((got[k] - got[k - 1]) or 1.0), 0.0), 1.0)) / 256

    def _linear(self) -> bool:
        return self.rate_func is linear

    def _part_of(self, member) -> tuple | None:
        """When `member` starts and ends, as shares of the group's own time; None where its rate bends that."""
        whole = float(self.max_end_time)
        if not self._linear() and whole:
            return None
        k = next(i for i, a in enumerate(self.animations) if a is member)
        return tuple(float(t) / whole if whole else 0.0 for t in self.timings[k])

    # -- change: one clip per node and property, piecewise in the group's progress --------
    def _float_timings(self) -> tuple:
        """`(starts, ends, max_end_time)` as floats, made once: the members' run times are fixed
        once the group is made."""
        got = self.__dict__.get("_exact_float")
        if got is None:
            got = self.__dict__["_exact_float"] = ([float(s) for s, _ in self.timings],
                                                   [float(e) for _, e in self.timings], float(self.max_end_time))
        return got

    def group_time(self, p):
        """The group's own time at its linear progress `p` (Manim: rate_func(alpha) · max_end_time)."""
        return self.rate_func(p) * self._float_timings()[2]

    def member_progress(self, k: int, tau):
        """Member k's linear progress at group time `tau`: clipped to [0, 1], as Manim's
        `interpolate` clips a begun member's sub-alpha (1 for a member of no length once begun),
        over `end - start` of its window."""
        starts, ends, _ = self._float_timings()
        s, e = starts[k], ends[k]
        if e == s:
            return _where(_ge(tau, s), 1.0, 0.0)
        return _clip01((tau - s) / (e - s))

    def _member_changes(self, k: int, a) -> list[Change]:
        """Member `a`'s (the `k`th) changes as the group composes them: its own. A group that
        adds to a member's (Flash's placement of each line) does it here, so each change it
        adds is that member's (`Change.by`)."""
        return a.changes()

    def changes(self) -> list[Change]:
        """The members' changes composed, per node and property, as a function of the
        group's progress. A `Succession` among the members makes intervals of its own,
        which the compile places; its changes are its own clips."""
        members = self._played()
        for a in members:
            if isinstance(a, Succession):
                continue
            if not a._groupable():
                raise TypeError(f"{type(a).__name__} cannot be a member of {type(self).__name__}: its motion is not "
                                "a value of its progress (a spring is baked at build); put it beside the group in a "
                                "Parallel")
        writers: dict[tuple, list] = {}
        order: list[tuple] = []
        for k, a in enumerate(members):
            if isinstance(a, Succession):
                continue
            changes = self._member_changes(k, a)
            if (len(members) > 1 and a.run_time == 0
                    and (changes or (a._handles() and not getattr(a, "_no_play", False)))):
                raise DiagnosticError(
                    "GROUP_INSTANT_JOIN",
                    f"{type(self).__name__}: the instant {_written(a)} has no separate interval on this "
                    "group's clock. Use Parallel for a shared start or Sequential for separate steps.",
                    *(a.site or (None, None)))
            for c in changes:
                key = (id(c.node), c.prop)
                if key not in writers:
                    writers[key] = []
                    order.append(key)
                writers[key].append((k, c))
        self._turns_after_stretch(writers)
        out = []
        for key in order:
            ws = writers[key]
            node, prop = ws[0][1].node, ws[0][1].prop
            if prop in TRANSFORM:  # moves that overlap are made one with every other of the node (`moves.py`)
                for k, c in ws:
                    self._holds(k, c)
                    out.append(replace(c, value=self._composed([(k, c)]), finish=_finish_of(c), tween=None, destination=None,
                                       by=c.by or (members[k],), window=self._window(k, c)))
                continue
            conflict = ws[0][1].conflict
            if len(ws) > 1:
                a, b = (self.animations[k] for k, _ in ws[:2])
                conflict = DiagnosticError(
                    "PROPERTY_CONFLICT",
                    f"{_node_name(node)}.{prop} has two writers sharing one clip in {type(self).__name__}: "
                    f"{_written(a)} and {_written(b)}; use a Succession to play them in turn",
                    *(b.site or (None, None)))
            if not one_frame():  # a refusal: the whole compile's
                for k, c in ws:
                    self._holds(k, c)
            by = tuple(dict.fromkeys(m for k, c in ws for m in (c.by or (members[k],))))
            out.append(Change(node, prop, self._composed(ws), finish=_finish_of(ws[-1][1]),
                              stretches=any(c.stretches for _, c in ws), from_scene=any(c.from_scene for _, c in ws),
                              deepens=any(c.deepens for _, c in ws), rigid=any(c.rigid for _, c in ws),
                              level=all(c.level for _, c in ws), places=ws[-1][1].places, keeps=ws[-1][1].keeps,
                              chain=_one_chain_of(ws), by=by, conflict=conflict, goes_on=self._goes_on(ws), takes=ws[0][1].takes and len(ws) == 1))
        return out

    def _goes_on(self, ws: list):
        """How a member's change goes on after the member, in the group and after it; None where the group's rate bends its time, which has no after."""
        (k, c), *more = ws
        starts, ends, M = self._float_timings()
        s, long = starts[k], ends[k] - starts[k]
        if c.goes_on is None or more or not self._linear() or not M or not long:
            return None
        return c.goes_on.on(lambda p: _from0((p * M - s) / long), (s + c.goes_on.until * long) / M)

    def _window(self, k: int, c: Change) -> tuple:
        """The part of the group's progress over which member `k` makes the change `c`."""
        from palladion.core import timing as T

        (start, end), total = map(_exact, self.timings[k]), T.to_flicks(_exact(self.max_end_time))
        return tuple(self._reaches(Fraction(T.to_flicks(start + w * (end - start)), total)) if total else w
                     for w in c.window)  # in flicks, as times are kept: .4 s is no binary fraction

    def _reaches(self, share):
        """The first progress at which `share` of the group's time is over."""
        if self._linear() or not 0 < share < 1:
            return share
        lo, hi = 0.0, 1.0
        for _ in range(50):
            mid = (lo + hi) / 2
            lo, hi = (lo, mid) if float(self.rate_func(mid)) >= share else (mid, hi)
        return hi

    def _turns_after_stretch(self, writers: dict) -> None:
        """Refuses one member stretching a node unevenly and another turning it: inside
        one group the windows interleave (a lag, a rate function), so the stretch is not
        proved to come before the turn, and a stretch along the scene's axes of a turned
        node is a shear."""
        stretch: dict[int, tuple] = {}
        turn: dict[int, set] = {}
        for (nid, prop), ws in writers.items():
            for k, c in ws:
                if c.stretches:
                    stretch.setdefault(nid, (k, c.node))
                if prop in ("angle", "rotation"):
                    turn.setdefault(nid, set()).add(k)
        for nid, (k, node) in stretch.items():
            if turn.get(nid, set()) - {k}:
                raise NotImplementedError(
                    f"{type(self.animations[k]).__name__}, a member of {type(self).__name__}, stretches a node "
                    "unevenly that another member turns: along the scene's axes the stretch of a turned node is a "
                    "shear, which a node's transform cannot hold. Stretch it in an earlier step of a Sequential, or "
                    "before the timeline")

    def _holds(self, k: int, c: Change) -> None:
        """Refuses a member whose value reads live state when the group would show it held:
        in Manim a member that has finished (or not begun) inside the group is not asked
        again, so it keeps what it last wrote, while a clip of the group evaluates its
        reads at every instant. Before its window it holds what its begin() wrote at the
        group's start, likewise. Only a member that begins and ends with the group (under
        a rate function that never turns back) is asked throughout. The scene's time is
        live state too."""
        s, e = (_exact(x) for x in self.timings[k])
        if (s == 0 and e == self.max_end_time and (self._linear() or self._keeps_inside())) or not _live(c):
            return
        from palladion.expr import call_site

        a = self.animations[k]
        member, group = _written(a), type(self).__name__
        others = ", ".join(_written(m) for i, m in enumerate(self.animations) if i != k)
        site = getattr(a, "site", None)
        file, line = site[:2] if site is not None and site[1] > 0 else call_site()
        why = (f"{type(a).__name__}, a member of {group}, writes {c.prop} from state it reads live, and the group "
               "holds what it wrote outside its window (before it begins, what it wrote at the group's start; after, "
               "what it wrote last), which one clip of the group cannot read back.")
        read = _live_nodes(c)
        if hasattr(type(a), "_families") and c.prop == "opacity" and read:
            # A morph reads its ends' opacity live where another animation changes one while the group
            # plays (a fade beside it); beside the group it would meet the morph's own refusal of an
            # end's opacity changing while it plays, so that animation is what moves, after the group.
            x = " and ".join(_node_name(n) for n in read)
            members = ", ".join(_written(m) for m in self.animations)
            ws = [w for n in read for w in _writers_beside(self, a, n)]
            w = ws[0] if ws else None
            if w is not None and type(w).__name__ == "FadeOut":
                form = (f"`Sequential({group}({members}), FadeOut(x))` in place of `Parallel(FadeOut(x), "
                        f"{group}({members}))`, x being {x} and each animation as written")
                who = "the FadeOut beside the group"
            elif w is not None:
                form = (f"`Sequential({group}({members}), {_written(w)})` in place of the two side by side, each as "
                        "written")
                shown = "`.animate`" if type(w).__name__ == "AnimationBuilder" else type(w).__name__
                who = f"the {shown} beside the group"
            else:
                form = (f"`Sequential({group}({members}), w)` in place of the two side by side, w being that "
                        "animation and each as written")
                who = "an animation beside the group"
            raise LiveMemberRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"{why} It reads the opacity of {x}, which {who} changes while the morph plays. Play that "
                f"animation after the group instead: {form}. That plays it as a play of its own after the group, "
                "where it overlapped the group, so the scene is longer by its run time", file, line)
        raise LiveMemberRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"{why} Put the member beside the group in a Parallel: `Parallel({group}({others}), {member})` in place "
            f"of the {group}, the member as written", file, line)

    def _keeps_inside(self) -> bool:
        """`_inside` of its rate function, asked for every change of every member."""
        known = self.__dict__.get("_inside_of")
        if known is None or known[0] is not self.rate_func:
            known = self.__dict__["_inside_of"] = self.rate_func, _inside(self.rate_func)
        return known[1]

    def _composed(self, ws: list):
        """A single writer on the group's clock: the compiler reports the conflict of
        two after checking for more specific errors."""
        k, c = ws[0]
        return lambda p, cur: tuple(c.value(self.member_progress(k, self.group_time(p)), cur))


# The engine's timing limit (cpp/eval timing.h): bounds and the solved timeline within
# +-2^48 Flicks.
ENGINE_FLICKS = 2**48


class LaggedStart(AnimationGroup):
    """An `AnimationGroup` whose members start `lag_ratio` of a member's run time apart
    (0.05 by default)."""

    def __init__(self, *animations, lag_ratio: float = DEFAULT_LAGGED_START_LAG_RATIO, **kwargs):
        super().__init__(*animations, lag_ratio=lag_ratio, **kwargs)


class LaggedStartMap(LaggedStart):
    """`animation_class` played on each part of `mobject`, lagged: Manim's arguments, and
    its keywords go to the members (the group keeps its linear rate and 2 s)."""

    def __init__(self, animation_class, mobject, arg_creator=None, run_time=2, lag_ratio: float = DEFAULT_LAGGED_START_LAG_RATIO,
                 **kwargs):
        if arg_creator is None:
            def arg_creator(mob):
                return mob
        args_list = [arg_creator(submob) for submob in mobject]
        anim_kwargs = dict(kwargs)
        anim_kwargs.pop("lag_ratio", None)
        key = anim_kwargs.pop("key", None)
        animations = [animation_class(*args, **anim_kwargs) for args in args_list]
        super().__init__(*animations, run_time=run_time, lag_ratio=lag_ratio, key=key)
        # what the author mapped over, which the members' handles are made from when this
        # is written (the owners' refusal reads it: `owners._operands`)
        self._authored_args = {"mobject": mobject}


class Succession(AnimationGroup):
    """Its members one after another (`lag_ratio=1`), as a `Sequential` of them: their
    run times scaled to the group's, the group's rate function across them, each member
    starting from what the one before it left. Hand-offs fall on the frame grid. Under a
    rate function that stops short of a member's end, the member it is in stays partial
    and those after it begin and finish at the play's end, in member order, as Manim's
    `finish()` does (`_unfinished`)."""

    def __init__(self, *animations, lag_ratio: float = 1, **kwargs):
        super().__init__(*animations, lag_ratio=lag_ratio, **kwargs)
        # Below 1 Manim still plays one member at a time: each begins when the one before
        # ends, at its own lagged progress (`member_value` on the group's clock).
        if self.lag_ratio > 1:
            raise NotImplementedError(
                f"Succession(lag_ratio={lag_ratio}): Manim begins each member when the one before ends and asks it "
                "for a progress below 0 until its lagged start, which a member's rate function may carry below 0 "
                "(linear extrapolates). Where each member's rate function holds 0 there (smooth, ...), the frames "
                "are a Succession with the gaps as waits: Succession(a, Wait((lag_ratio - 1) * a.run_time), b, ...) "
                "with the run time scaled as the group's")
        if self.lag_ratio < 0:
            raise NotImplementedError(f"Succession(lag_ratio={lag_ratio}): a member that starts before the one "
                                      "before it is not built; give it a lag_ratio in [0, 1]")

    def removes(self):
        return [m for a in self.animations for m in a.removes()]

    def replaces(self):
        return [p for a in self.animations for p in a.replaces()]

    def places(self):
        return [p for a in self.animations for p in a.places()]

    def _groupable(self) -> bool:
        return False

    def _suspends_nodes(self) -> list:
        """None of its own: Manim's `Succession.begin` begins only its first member, and
        each member suspends its own nodes from its start to its hand-off (its own leaf)."""
        return []

    def _unfinished(self) -> list[int]:
        """The members whose end the group's time never reaches (its rate function, never
        decreasing, ends below their end): Manim's Succession leaves the one it is in
        partial and never begins those after it while it plays, and its `finish()` begins
        and finishes each in member order when the play ends."""
        from palladion.core import timing as T

        M = T.to_flicks(_exact(self.max_end_time))
        try:
            reached = float(self.rate_func(1.0)) * M
        except TypeError:
            return []  # a rate function that does not take numbers: the compile says so
        return [k for k, (_, e) in enumerate(self.timings) if reached < T.to_flicks(_exact(e))]

    def clock(self, frame_flicks: int, *, frames: int | None = None) -> tuple[int, list[int]]:
        """The group on the frame grid of `frame_flicks`: `N`, its run time in whole frames,
        and the frame at which each member begins, `bounds[k]` (`bounds[-1] == N`): the
        first frame `i` whose group time, `rate_func(i / N) · max_end_time`, reaches the
        end of the member before (Manim moves on when the time is at or past it). Times
        are the emitter's Flicks. A run longer than the engine's timing holds (2^48 Flicks)
        is refused before anything is sampled; under a linear rate function the hand-offs
        are exact from the members' cumulative times, under another found by bisection
        over the frames (never a table of them). A member after one whose end the time
        never reaches begins at `N` (`_unfinished`). Worked out once for a group."""
        kept = self.__dict__.get("_clocks", {})
        if kept.get("of") != (id(self), self.length, self.rate_func):  # a copy may have been given another run time
            kept = self.__dict__["_clocks"] = {"of": (id(self), self.length, self.rate_func)}
        if (frame_flicks, frames) not in kept:
            kept[frame_flicks, frames] = self._clock(frame_flicks, frames)
        return kept[frame_flicks, frames]

    def _clock(self, frame_flicks: int, frames: int | None) -> tuple[int, list[int]]:
        from palladion.core import timing as T

        R = T.to_flicks(_exact(self.run_time))
        N = (2 * R + frame_flicks) // (2 * frame_flicks) if frames is None else frames
        if N * frame_flicks > ENGINE_FLICKS:
            raise ValueError(f"{type(self).__name__}: a run of {R / T.FLICKS_PER_SECOND:g} s is longer than the "
                             f"engine's timing holds (2^48 Flicks, about {ENGINE_FLICKS / T.FLICKS_PER_SECOND / 86400:.1f} "
                             "days): split it into several Successions")
        M = T.to_flicks(_exact(self.max_end_time))
        ends = [T.to_flicks(_exact(e)) for _, e in self.timings[:-1]]
        bounds = [0]
        if N == 0 or M == 0:
            return N, [0] * len(self.timings) + [N]
        if self._linear():  # i / N · M >= e  <=>  i >= e · N / M, in integers
            for e in ends:
                bounds.append(max(-((-e * N) // M), bounds[-1]))
            return N, bounds + [N]
        rate = self.rate_func
        samples = [float(rate(i / 1024)) for i in range(1025)]
        if any(b < a for a, b in zip(samples, samples[1:])):
            raise NotImplementedError(f"{type(self).__name__}: a rate function that decreases leaves the members' "
                                      "hand-offs to Manim's frame sampling, which V5 registers; write the members "
                                      "in a Sequential, each with its own rate function")
        for e in ends:
            lo, hi = bounds[-1], N
            if float(rate(hi / N)) * M < e:  # never reached: the member after begins at the play's end
                bounds.append(N)
                continue
            while lo < hi:  # the first frame at or past the member's end
                mid = (lo + hi) // 2
                if float(rate(mid / N)) * M >= e:
                    hi = mid
                else:
                    lo = mid + 1
            bounds.append(lo)
        return N, bounds + [N]

    def member_value(self, k: int, frames, change: Change):
        """Member k's change over its frames `(b0, b1, N)` of the group's clock: its linear
        progress there is the group's, then the group's time through the rate function,
        and the member's own progress is that time over its window."""
        b0, b1, N = frames
        starts, ends, M = self._float_timings()
        s, e = starts[k], ends[k]

        def value(p, cur):
            tau = self.rate_func((b0 + p * (b1 - b0)) / N if N else 1.0) * M
            q = _clip01((tau - s) / (e - s)) if e > s else 1.0
            return tuple(change.value(q, cur))

        return value

    def member_goes_on(self, k: int, frames, change: Change):
        """How member k's change goes on after its frames of the group's clock, at the group's pace; None as in `_goes_on`."""
        (b0, b1, N), (starts, ends, M) = frames, self._float_timings()
        s, long = starts[k], ends[k] - starts[k]
        if change.goes_on is None or not self._linear() or not N or not M or not long or b1 == b0:
            return None
        return change.goes_on.on(lambda p: _from0(((b0 + p * (b1 - b0)) / N * M - s) / long),
                                 ((s + change.goes_on.until * long) / M * N - b0) / (b1 - b0))


# Expression helpers that fold numbers: a nested group's member is asked for its value
# at progress 0 and 1, where everything is a number.
def _num(v) -> bool:
    return not isinstance(v, X.Expr)


def _where(c, a, b):
    if _num(c):
        return a if c else b
    return X.where(c, a, b)


def _ge(a, b):
    return a >= b if _num(a) and _num(b) else X.lift(a) >= b if _num(a) else a >= b


def _clip01(v):
    if _num(v):
        return min(max(float(v), 0.0), 1.0)
    return X.minimum(X.maximum(v, 0.0), 1.0)


def _from0(v):
    return max(float(v), 0.0) if _num(v) else X.maximum(v, 0.0)


def _exact(v):
    if isinstance(v, (int, Fraction)):
        return Fraction(v)
    return Fraction(v) if isinstance(v, float) and math.isfinite(v) else v


def _finish_of(c: Change):
    """What a member's `finish()` leaves: its own finish, else its value at progress 1."""
    if c.finish is not None:
        return c.finish
    return lambda cur: tuple(c.value(1.0, cur))


def _inside(rate) -> bool:
    """Whether a group's rate function keeps a member that spans the group inside its
    window until the end: it never turns back, starts at 0 and stays below 1 before
    progress 1 (where it reaches 1, Manim finishes the member and asks it no more)."""
    def holds(step: int) -> bool:
        ys = [float(rate(i / 1024)) for i in range(0, 1025, step)]
        return ys[0] >= 0 and all(y < 1 for y in ys[:-1]) and all(b >= a for a, b in zip(ys, ys[1:]))

    return holds(64) and holds(1)  # nearly every one that does not shows it at a few points


def _live(c: Change) -> bool:
    """Whether a change's value reads state live: a read not captured at the start, or the
    scene's time."""
    n = getattr(type(c.node), c.prop).components
    out = c.value(X.param(0), tuple(X.param(i + 1) for i in range(n)))
    return _reads_live([x for x in out if isinstance(x, X.Expr)])


def _live_nodes(c: Change) -> list:
    """The nodes whose properties a change's value reads live (not captured at the clip's
    start), in the order first met."""
    from palladion.ir.schema_fb import ExprOp

    n = getattr(type(c.node), c.prop).components
    stack = [x for x in c.value(X.param(0), tuple(X.param(i + 1) for i in range(n))) if isinstance(x, X.Expr)]
    seen, out = set(), []
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        if e.op == ExprOp.Read and not e.owner.captured and all(m is not e.owner.node for m in out):
            out.append(e.owner.node)
        stack.extend(e.args)
    return out


def _writers_beside(group, member, node) -> list:
    """The animations outside `group` that the timeline plays while it plays (none proved
    before or after it) and whose changes write `node`'s opacity: what a morph `member`
    reads live. Asked of the compile the member was planned in; leaves only, a morph left
    out (its changes are its hand-over's)."""
    compiler = getattr(member, "_compiler", None)
    if compiler is None:
        return []

    def inside(x, g) -> bool:
        while x is not None:
            if x is g:
                return True
            place = compiler.places.get(id(x))
            x = place.parent if place is not None else None
        return False

    out = []
    for w in compiler.items:
        if getattr(w, "items", None) or isinstance(w, AnimationGroup) or hasattr(type(w), "_families"):
            continue
        if inside(w, group) or inside(group, w) or compiler.before(w, group) or compiler.before(group, w):
            continue
        try:
            changes = w.changes()
        except Exception:  # noqa: BLE001 (one whose changes need its own compile step: not named)
            continue
        if any(c.node is node and c.prop == "opacity" for c in changes):
            out.append(w)
    return out


def _node_name(n) -> str:
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"


def _reads_live(exprs) -> bool:
    """Whether any of `exprs` reads live state: a read not captured at a clip's start, or
    the scene's time. A constant the compile finds (`Tracker.found_at_build`) is not live."""
    from palladion.ir.schema_fb import ExprOp

    stack, seen = list(exprs), set()
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        if e.op == ExprOp.Time or (
                e.op == ExprOp.Read and not e.owner.captured and not getattr(e.owner.node, "found_at_build", False)):
            return True
        stack.extend(e.args)
    return False


__all__ = ["AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession", "DEFAULT_LAGGED_START_LAG_RATIO"]


def _has_sequence(branches) -> bool:
    """A synthesized step has no clock of its own to rescale."""
    return any(isinstance(a, Succession) and not getattr(a, "_native_step", False) for a, _, _ in branches)


def _unsequenced(g: AnimationGroup) -> list:
    """The handles a group's members animate, less those of a Succession at any depth."""
    out = []
    for a in g._played():
        if isinstance(a, Succession):
            continue
        out.extend(_unsequenced(a) if isinstance(a, AnimationGroup) else a._grouped_mobjects())
    return out


def _one_chain_of(ws) -> object:
    """The chain every one of a node's merged changes came from, else None (several)."""
    chain = ws[0][1].chain
    return chain if all(c.chain is chain for _, c in ws) else None

