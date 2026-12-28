"""A drawn figure that has eyes: what `gaze` of its poses does to it, in an act and in a chain, and how long the changes of its face take."""

from __future__ import annotations

from typing import Mapping, Sequence

import numpy as np

from palladion import expr as X
from palladion.mobject.handle import is_view
from palladion.rate import smooth
from palladion.timeline.animation import Change

from . import looks
from .far import kept, warn
from .gaze import AT, GAZE, LIDS, STEADY, Fit, apart, is_share, ways
from .pose import Pose, act
from .posed import Posed
from .setting_out import BY_HOW_FAR

#: How long the changes of a drawn face take in an act unless that says so, in seconds, by what they are of: before one it is still.
STILL = {"eyes": .16, "brows": .30, "mouth": .40, "look": .12}
#: How long a head takes to turn, to nod and to tilt.
TURNS = .60


class Start(Pose):
    """Where an act starts, and by what angles the eyes and the head go at each of its looks: found once, where the script has it."""

    __slots__ = ("angles",)


class Sees(Posed):
    """A posed drawing that looks at things: a face, or a figure that may have one on it."""

    def _looks(self) -> "Sees | None":
        """The face that looks at what its poses say, its own or one on it."""
        return None

    def _is_a_figure(self) -> bool:
        """Whether it has limbs and the body that carries them, which set out each at its time (`setting_out`)."""
        return bool(self._controls.skeleton.limbs())

    @property
    def _ACTS(self) -> dict:
        long = {...: BY_HOW_FAR} if self._is_a_figure() else {}
        if self._looks() is None:
            return {**Posed._ACTS, "within": long}
        whole = self._controls.sees
        return {**Posed._ACTS, "within": {**long, whole: TURNS, **{n: v for n, v in STILL.items() if n in self._controls.pairs or n in self._controls.drawings or n == "look"}}}

    def get_pose(self) -> Pose:
        """The pose at this line, every control in numbers, of the hands that are at places where these are, and what it looks at."""
        pose, said = super().get_pose(), [c for c in self._all_said() if is_share(c)]
        seen = self._pose_of(dict.fromkeys((AT, *said))) if said else {}
        return pose | Pose({c: v for c, v in seen.items() if c[0] == GAZE}, pose.of, pose.figure) if seen and seen[AT] else pose

    def _fits(self, poses: Sequence[Mapping]) -> list[Mapping]:
        """Poses with the head no farther round than it is drawn for; and what was asked beyond that is said (`far.TurnWarning`)."""
        face, whole = self._looks(), self._controls.sees
        if face is None:
            return list(poses)
        face, out, found = face._itself, [], []
        for p in poses:
            asked = {n: v for n in ("turn", "nod") if isinstance(v := p.get((whole, ("number", n))), (int, float))}
            if asked and (held := kept(face, asked)):
                found.append((asked, held))
                held = {(whole, ("number", n)): v for n, v in held.items()}
                p = p | Pose(held, p.of, p.figure) if isinstance(p, Pose) else {**p, **held}
            out.append(p)
        if found:
            warn(self._itself, face, found)
        return out

    def _spelled(self, moments: list) -> list:
        return super()._spelled([m._replace(pose=p) for m, p in zip(moments, self._fits([m.pose for m in moments]))])

    def _tell(self, says: Mapping):
        says, = self._fits([says])
        super()._tell(says)
        if is_view(self) and AT in says and not says.get(STEADY):  # its lids may fall on the way
            self._edit(self, LIDS, lambda _: 0.0)
        return self

    def _placed_whole(self, pose: Pose) -> Mapping:
        """Of what it looks at too: it looks at none of the things it has looked at and the pose doesn't name."""
        others = {c: 0.0 for c in self._all_said() if is_share(c)} if AT in pose else {}
        return {**others, **super()._placed_whole(pose)}

    # -- in an act -------------------------------------------------------------------------
    def _starts(self, poses: Sequence[Pose]) -> Pose:
        if any(AT in p for p in poses):
            poses = [*poses, Pose({c: 0.0 for c in self._all_said() if is_share(c)}, self._controls)]
        start = super()._starts(poses)
        out = Start(start, start.of, start.figure)
        out.angles = None
        return out

    def _ways_through(self, keys: Mapping[float, Pose], start: Pose, *, begins: Mapping[float, float] | None = None, overlap=.06, **how) -> dict:
        keys, says = apart(keys)
        out = act(keys, start, begins=begins, overlap=overlap, **how)
        if not says:
            return out
        angles = getattr(start, "angles", None)
        if angles is None:
            angles = self._goes_through(says, start, out)
            if isinstance(start, Start):
                start.angles = angles
        late = next((overlap[n] for n in (GAZE, "eyes", self._controls.sees) if n in overlap), 0.0) if isinstance(overlap, Mapping) else 0.0
        return out | ways(says, start, angles, begins or {}, late=late)

    def _goes_through(self, says: Mapping[float, Mapping], start: Pose, ways: Mapping) -> list[tuple]:
        """By what angles the eyes and the head go at each look of an act, from what it looks at before, with the head as the poses have it then."""
        out, was, whole = [], {c: v for c, v in start.items() if is_share(c)}, self._controls.sees
        for t, p in sorted(says.items(), key=lambda s: s[0]):
            comes = {c: v for c, v in p.items() if is_share(c)}
            head = {n: float(ways[c](t)) for n in ("turn", "nod") if (c := (whole, ("number", n))) in ways}
            out.append(self._looks()._goes(was, comes, head, t) if t else (0.0, 0.0))
            was = comes
        return out

    # -- in a chain ------------------------------------------------------------------------
    def _recorded(self, builder, changes: list) -> list:
        """`.animate.look_at(...)`, and any chain that says a gaze: it goes as people look, in the time there is. By a rate function of its own
        the head goes by that, and the eyes at once to the farthest that it still goes, and back as it goes back."""
        face = self._looks()
        said = {} if face is None else face._itself._said
        mine = {id(t.node): c for c, t in said.items() if c[0] == GAZE or c[1] in (("number", "look x"), ("number", "look y"))}
        others = iter(super()._recorded(builder, [c for c in changes if id(c.node) not in mine]))
        changes = [c if id(c.node) in mine else next(others) for c in changes]
        seconds = float(builder.run_time) if isinstance(builder.run_time, (int, float)) else 1.0
        if not seconds or not any(mine.get(id(c.node)) == AT for c in changes):  # a line that says it plainly takes no time
            return changes
        fit = builder.__dict__.get("_fit")
        if fit is None:
            views = builder._views.__dict__  # which the script has with the package: how far it goes is known at the script's line, where it is asked first
            if (angles := views.get("_looks_by")) is None:
                ends = {mine[id(c.node)]: c.destination[0] for c in changes if id(c.node) in mine}
                angles = views["_looks_by"] = face._goes({c: t.node.read("value", 0) for c, t in said.items() if is_share(c)}, {c: ends.get(c, 0.0) for c in said if is_share(c)})
            look = looks.Look(0.0, *angles)
            fit = builder.__dict__["_fit"] = Fit(looks.Look(look.dart, *angles), until=seconds)
        if builder.rate_func is smooth:
            eyes, head = (lambda p, goes=goes: goes(p * seconds) for goes in (fit.eyes, fit.head))
        else:
            eyes, head = _at_once(builder, fit.dart / seconds), builder.alpha
        out = []
        for c in changes:
            what = mine.get(id(c.node))
            if what == LIDS:
                c = Change(c.node, c.prop, lambda p, cur: (fit.lids(p * seconds), 0.0), destination=c.destination)
            elif what is not None:
                goes = head if what[1][0] == "head" else eyes
                c = Change(c.node, c.prop, lambda p, cur, end=c.destination, goes=goes: (cur[0] + (end[0] - cur[0]) * goes(p), 0.0), destination=c.destination)
            out.append(c)
        return out


def _at_once(builder, share: float):
    """How far eyes have gone at a progress of the play, that take such a `share` of it."""
    ahead = np.maximum.accumulate([float(builder.alpha(p)) for p in np.linspace(1, 0, 241)])[::-1]
    table = X.SampledTable(0.0, 1.0, ahead[:, None]) if np.ptp(ahead) > 0 else None

    def goes(p):
        far, there = float(ahead[0]) if table is None else X.sampled(table, p, 0), looks.smooth(p / share)
        return builder.alpha(p) * (1.0 - there) + far * there

    return goes


__all__ = ["STILL", "Sees", "TURNS"]
