"""What a drawn figure does of what it feels.

`feels` says how somebody comes to a feeling, for figures of any kind: poses of the face's features at their moments, and what is added to head, chest, shoulders, breath
and lips for as long as the feeling lasts. A drawing has the first as it has any pose. The second comes here to what a drawing has: how its head is turned, its lids and its
look, how much of a shape its mouth has besides, and a chest and shoulders of joints in one plane.

These numbers are the face's own values (`FELT`), so an act moves them as it does all else of a figure; `head.Acting` puts them on the face, and `figure.Rig` on the body that
carries it (`body`)."""

from __future__ import annotations

import copy
import math
from typing import Mapping, Sequence

import numpy as np

from palladion import expr as X

from . import breath, feels
from .gaze import LIDS, Falls
from .pose import FELT, Pose, act
from .skeleton import Moves, Skeleton

#: What of a feeling goes to and fro by itself, and needs to know the time.
SHAKES = tuple((k,) for k in ("trembles", "laughs", "sobs"))
#: The corners of a mouth that go up by themselves (`face.CORNERS`), by the side they are on.
CORNERS = {"Right": "right corner", "Left": "left corner"}
#: How much of a mouth's shape that is pressed, that pouts and that turns down comes from what muscles round it do, and how much farther a mouth opens for its jaw.
PRESS, ROLL, POUT, FROWN, OPENS = .9, .5, .45, 1.0, 2.5
#: How far a shoulder goes up, or to the front, for a turn of its collarbone by a radian, in lengths of the trunk; and how much shorter that is seen from the front as the chest sinks by one.
COLLAR, SINKS = .35, .6
#: A drawing that takes another's place stays for so long at the least, in seconds: one that is seen for less is a flicker. And how much there has to be of a shape for it to be that one.
STAYS, SOME = .14, .28
#: How near to each other, in seconds, two blinks are one.
ONE_BLINK = .5


def shown(felt: Mapping, seconds, seed: int) -> dict:
    """What is added by what it feels, `{("head", "nod"): ..., ("face", "blink"): ..., ("chest", "nod"): ...}`. `felt`: the controls of `FELT` with their values; `seconds`: for what
    goes to and fro."""
    told = dict(felt)
    feels.given(told, seconds, seed)
    return {(part, what[-1] if isinstance(what, tuple) else what): v for (part, what), v in told.items()}


#: Which other drawing of a feature shows what it has none for, the nearest first; what isn't here or has none of them shows it as it is at rest.
NEAREST = {"smile": ("content", "grin", "happy"), "grin": ("happy", "smile", "laugh"), "laugh": ("open", "grin", "happy", "ah", "smile"), "frown": ("sad", "pout"), "smirk": ("sly", "smile"), "sly": ("smirk", "smile"),
           "pout": ("press", "frown", "sad"), "sneer": ("snarl", "frown", "angry"), "press": ("closed", "rest", "tight"), "snarl": ("angry", "sneer", "teeth", "frown"), "oh": ("o", "open", "ah", "gasp"),
           "wail": ("ah", "open", "oh", "sad", "frown"), "yawn": ("open", "ah", "oh"),
           "wide": ("open wide", "open"), "glad": ("shut", "closed", "smile"), "shut": ("closed", "blink", "glad"), "low": ("half", "sleepy", "narrow"), "narrow": ("low", "half"), "angry": ("narrow", "low"),
           "sad": ("low", "afraid"), "up": ("raised", "surprised"), "lazy": ("low",), "afraid": ("sad", "up")}


def nearest(shape: str, names: Sequence[str]) -> str:
    """Which of a feature's own drawings, called `names`, shows a shape."""
    if shape in names:
        return shape
    if shape in CORNERS.values():  # one corner of a mouth alone is no drawing
        return names[0]
    return next((n for n in NEAREST.get(shape, ()) if n in names), names[0])


def on_mouth(pose: Mapping, more: Mapping) -> dict:
    """The shapes of a face's features, `{(part, ("drawing", name)): how much}`, with what a feeling does to them besides."""
    get = lambda k: more.get(("face", k), 0.0)  # noqa: E731
    both = lambda k: .5 * (get(k + "Left") + get(k + "Right"))  # noqa: E731
    out = dict(pose)
    press = PRESS * both("mouthPress") + ROLL * .5 * (get("mouthRollLower") + get("mouthRollUpper"))
    add = lambda part, shape, v: out.__setitem__((part, ("drawing", shape)), out.get((part, ("drawing", shape)), 0.0) + v) if isinstance(v, X.Expr) or v else None  # noqa: E731
    if isinstance(press, X.Expr) or press:  # lips that close do so over whatever the mouth does
        press = X.clip(X.lift(press), 0.0, 1.0)
        out = {c: v * (1.0 - press) if c[0] == "mouth" else v for c, v in out.items()}
        add("mouth", "press", press)
    add("mouth", "pout", POUT * get("mouthShrugLower"))
    add("mouth", "frown", FROWN * both("mouthFrown"))
    for side, corner in CORNERS.items():
        add("mouth", corner, get("mouthSmile" + side))
        add(f"{side.lower()} eye", "narrow", get("eyeSquint" + side))
    return out


def body(of: Skeleton, more: Mapping, *, back: str, arms: Sequence[str]) -> Moves:
    """What the body does of it: the chest goes up or sinks, the shoulders come up and forward, and it breathes in and out (`breath`)."""
    from .stance import filled

    spine = [j for j in of.find(back) if of.parent[j]]
    trunk, out = math.hypot(*of.bone(spine[0])), Moves()
    nod, up, fore = more.get(("chest", "nod"), 0.0), *({s: more.get((f"{s} shoulder", k), 0.0) for s in ("left", "right")} for k in ("up", "forward"))
    if isinstance(nod, X.Expr) or nod:
        if of.profile:  # from the side it leans back as the chest goes up, half in the hips and half in the back
            out = out + Moves(swing={spine[0]: .5 * of.profile * nod}, turn={spine[0]: .5 * of.profile * nod} if len(spine) > 1 else {})
        else:
            out = out + Moves(stretch={spine[0]: 1.0 + SINKS * nod})
    shift = {}
    for c in arms:
        top, side = of.limb(c)[0], c.split(" ")[0]
        if top in of.own[c] and any(isinstance(v, X.Expr) or v for v in (up.get(side, 0.0), fore.get(side, 0.0))):
            x = of.profile or -.5 * of.side[of.limb(c)[2]]  # to the front, or in before the chest
            shift[top] = COLLAR * trunk * x * fore[side], COLLAR * trunk * up[side]
    out = out + Moves(shift=shift)
    if ("face", "breath") in more:
        out = out + filled(of, more["face", "breath"] / feels.FULL, back=back, arms=arms)
    return out


class Feels:
    """The part of a figure that comes to feel something, in an act and where a pose is set; of a figure without a face nothing."""

    def _says_of_face(self, says: Mapping) -> dict:
        """The controls of an expression, or of the shapes of its features as far as it has them (`feels.spelled`)."""
        c = self._controls
        out = {}
        for n, v in says.items():
            if n == "face":
                out[c.sees] = v
            else:
                there = c.drawings[c.pairs.get(n, (n,))[0]]
                out[n] = {k: x for k, x in v.items() if k in there} if not isinstance(v, str) else v if v in there else there[0]
        return c.told(out, lambda _, v: float(v))

    def get_pose(self) -> Pose:
        """The pose at this line, every control in numbers, and what it feels."""
        pose, said = super().get_pose(), [c for c in self._all_said() if c[0] == FELT]
        felt = self._pose_of(said) if said else {}
        return pose | Pose({c: v for c, v in felt.items() if c[0] == FELT}, pose.of, pose.figure) if any(felt.values()) else pose

    def _starts(self, poses: Sequence[Pose]) -> Pose:
        """Of an act that says what it feels all that this goes from; of any other what it still feels."""
        if self._looks() is not None:
            c, said = self._controls, self._all_said()
            felt = [k for k in said if k[0] == FELT]
            if felt or any(feels.says_any(p) for p in poses):
                all_ = [*felt, *((p, ("drawing", d)) for p in feels.FACE for d in c.drawings[p]), *((breath.RATE, breath.MUCH) if c._has_breath else ())]
                poses = [*(Pose({k: v for k, v in p.items() if k[0] != feels.FEELS}, p.of, p.figure) for p in poses), Pose(dict.fromkeys(all_, 0.0), c)]
        return super()._starts(poses)

    def _placed_whole(self, pose: Pose) -> Mapping:
        """Of a feeling, how somebody is once it is all there; and with another whole face on it is over."""
        if self._looks() is not None:
            had = [c for c in self._all_said() if c[0] == FELT]
            says = dict(pose)
            if feels.says_any(says):
                says = dict.fromkeys(had, 0.0) | feels.stood(says, self._says_of_face)
            elif had:
                says = feels.over(says, self._pose_of(had)) | says
                if breath.MUCH in says and breath.MUCH not in pose and self._controls._has_breath:
                    says[breath.MUCH] = self._at_rest(breath.MUCH)  # as much as it breathes by itself, which is not at all for one that isn't `alive`
            if says != dict(pose):
                pose = Pose({c: v for c, v in says.items() if c[0] != breath.BREATH or self._controls._has_breath}, self._controls, getattr(pose, "figure", None))
        return super()._placed_whole(pose)

    def _ways_through(self, keys: Mapping[float, Pose], start: Pose, *, begins: Mapping | None = None, overlap=.06, **how) -> dict:
        if self._looks() is None or not (any(feels.says_any(p) for p in keys.values()) or any(c[0] == FELT for c in start)):
            return super()._ways_through(keys, start, begins=begins, overlap=overlap, **how)
        c = self._controls
        late = overlap if isinstance(overlap, Mapping) else {}
        parts = {p: next((late[n] for n in (p, p.split(" ")[-1] + "s", c.sees) if n in late), 0.0) for p in feels.FACE}
        plain = {t: dict(p) for t, p in keys.items()}
        felt = feels.spelled(plain, {t: s for t, s in (begins or {}).items() if not isinstance(t, tuple)}, start, self._says_of_face, parts, self._looks()._itself._seed)
        if felt is None:
            return super()._ways_through(keys, start, begins=begins, overlap=overlap, **how)
        if not c._has_breath:
            plain = {t: {k: v for k, v in says.items() if k[0] != breath.BREATH} for t, says in plain.items()}
        out = super()._ways_through({t: Pose(says, p.of, p.figure) for (t, says), p in zip(plain.items(), keys.values())}, start, begins=begins, overlap=overlap, **how)
        moves, first = {t: {k: v for k, v in says.items() if k[0] != breath.BREATH or c._has_breath} for t, says in felt.keys.items()}, dict(felt.begins)
        for t, says in moves.items():  # with the feeling over it breathes as much as it does by itself
            if breath.MUCH in says and t in keys and breath.MUCH not in keys[t] and not feels.says_any(keys[t]):
                says[breath.MUCH] = self._at_rest(breath.MUCH)
        for part in [p for p in feels.FACE if how.get("drawn", {}).get(p) == 0]:
            _at_once(part, c.drawings[part], moves, first, start)
        moves = {t: Pose(says, c, start.figure) for t, says in moves.items() if says}
        if moves:
            out |= act(moves, start, begins=first, overlap=parts, push=how.get("push", 1.0), within=how.get("within"), drawn=how.get("drawn"))
        if (falls := out.get(LIDS)) is not None and (blink := felt.ways.get((FELT, ("face", "blink")))) is not None:
            out[LIDS] = _one_blink(falls, blink.times[blink.values > .9])
        return out | felt.ways


def _one_blink(falls: Falls, shut: np.ndarray) -> Falls:
    """The lids through several looks, but for those that fall just before or after a blink of what it feels: two so near each other are a flutter."""
    def alone(f):
        if len(shut) and np.abs(shut - f.down).min() < ONE_BLINK:
            f = copy.copy(f)
            f.deep = 0.0
        return f

    return Falls([alone(f) for f in falls.fits])


def _at_once(part: str, names: Sequence[str], moves: dict, begins: dict, start: Mapping) -> None:
    """Of a feature whose drawings take each other's places: which one is seen at each step of a feeling, in place of so much of each. What would show one for less than `STAYS`
    is left out, and what a face loses again by itself takes no drawing away."""
    controls = [(part, ("drawing", n)) for n in names]
    now = max(controls, key=lambda c: start.get(c, 0.0))
    steps = [(t, says) for t, says in sorted(moves.items()) if any(c in says for c in controls)]
    want = []
    for t, says in steps:
        some = {c: says.pop(c, 0.0) for c in controls}
        first = min((begins.pop((t, c)) for c in controls if (t, c) in begins), default=t)
        best = max(controls[1:], key=lambda c: some[c], default=controls[0])
        want.append((t, max(first, 0.0), best if some[best] >= SOME else controls[0]))
    for i, (t, first, which) in enumerate(want):
        # It changes in the middle of the way there.
        at = t if t == 0 else first + .5 * (t - first)
        then = next((b + .5 * (e - b) for e, b, w in want[i + 1:] if w != which), math.inf)
        if which == now or then - at < STAYS:
            continue
        now = which
        moves.setdefault(at, {}).update({c: float(c == which) for c in controls})
        begins.update({(at, c): at for c in controls} if at else {})


__all__ = ["CORNERS", "Feels", "body", "nearest", "on_mouth", "shown"]
